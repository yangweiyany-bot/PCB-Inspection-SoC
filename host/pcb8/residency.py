"""Same-open-port residency. Nothing here authorizes reuse after reconnect."""
from dataclasses import dataclass
import hashlib
import time
from transport import P,Failure

@dataclass(frozen=True)
class Resident:
    port: object
    key: tuple
    golden: dict
    request_id: int
    task_id: int
    report_crc: int

def identity(template_id,version,frame):
    w,h,gray=frame
    return (template_id,version,w,h,hashlib.sha256(gray).hexdigest())

def eligible(c,cache,key,initial,status):
    if not cache or c.extension not in (0x53360300,0x53360700) or not all(key[:2]):
        return False
    if cache.port is not c.wire.port or not cache.port.is_open or key!=cache.key:
        return False
    if (initial['request_id'],initial['task_id'],initial['report_crc'])!=(
            cache.request_id,cache.task_id,cache.report_crc):
        return False
    if (not initial['acknowledged'] or initial['state']!='SUCCESS' or
            initial['locked'] or initial['cleanup_pending'] or initial['report_error']):
        return False
    g=cache.golden
    w,h=key[2:4]
    crc=int(g['sdram_crc32'],16)
    return (status.image==1 and status.transfer==g['transfer_id'] and
            (status.width,status.height,status.total)==(w,h,w*h) and
            status.image_crc==crc and g['crc32']==g['sdram_crc32'] and
            tuple(c.ack_fields(status)[:3])==(w*h,P.VALID,crc) and
            (c.fast or g['byte_equal'] is True))

def prepare(c,initial,frames,template,cache,settings,persist):
    """Return a locked task, or fail closed. Never retry an ambiguous BEGIN."""
    if initial['locked'] or initial['cleanup_pending']:
        raise Failure('TASK_LOCKED','Recover the existing report before another upload')
    c.capabilities()
    slots=[c.exchange(P.Packet(P.STATUS,i,sequence=0xf0000000+i)) for i in (1,2)]
    maximum=max(initial['request_id'],int(time.time()),*(x.transfer for x in slots))
    key=identity(*template,frames[0])
    reuse=eligible(c,cache,key,initial,slots[0])
    for attempt in range(2):
        if maximum>0xfffffffc:
            raise Failure('IDENTITY_EXHAUSTED','Transfer ID exhausted')
        if reuse:
            golden=dict(cache.golden,resident=True)
        else:
            golden=c.upload(1,*frames[0],transfer=maximum+1)
        test=c.upload(2,*frames[1],transfer=maximum+2)
        if not test['pair_ready']:
            raise Failure('PAIR_NOT_READY','Missing valid image pair')
        request=c.make_request(maximum+3,golden,test,*settings)
        state=dict(template=key,Golden={k:v for k,v in golden.items() if k!='readback'},
                   Test={k:v for k,v in test.items() if k!='readback'},
                   test_sha256=hashlib.sha256(frames[1][2]).hexdigest(),
                   resident=bool(reuse),reuploaded=bool(attempt))
        persist(request,state)
        start=time.monotonic()
        try:
            snap=c.snapshot(request)
        except Failure as exc:
            # Only explicit, CRC-checked pre-start rejections allow a fresh pair.
            if not reuse or exc.kind!='NACK' or exc.details.get('code') not in (3,5,8):
                raise
            current=c.negotiate(c.fast)
            if current['locked'] or current['cleanup_pending'] or current['request_id']!=initial['request_id']:
                raise
            maximum+=3
            reuse=False
            continue
        c.wire.timings['begin_with_rescan_s' if reuse else 'begin_s']=time.monotonic()-start
        if snap['request_id']!=request.transfer or not snap['locked']:
            raise Failure('TASK_OWNERSHIP_ERROR','Unexpected task identity')
        state['task_id']=snap['task_id']
        persist(request,state)
        return request,snap,state
    raise Failure('REUSE_ERROR','Could not establish a verified pair')
