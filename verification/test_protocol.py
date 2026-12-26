"""Exercise production Python framing against the native C controller."""
from pathlib import Path
import os,sys,subprocess as sp,dataclasses,struct,zlib
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'host/pcb8'))
from transport import Client,Failure,P
u=root/'software/nios2/s5'
tmp=root/'runtime'
tmp.mkdir(exist_ok=True)
cc=os.environ.get('TCC','tcc')
names='pcb8_protocol image_receiver image_manager image_pair_dma hardware_io image_stage5 hardware_controller result_manager task_manager inspection_report integration_controller image_crc_compat'
exe=tmp/'mock.exe'
sp.run([cc,'-DSTAGE04_HOST','-I'+str(u/'include'),'-o',exe,root/'verification/mock.c',*[u/'app'/(n+'.c') for n in names.split()]],check=True,cwd=tmp)

class Link:
 def __init__(self):
  self.p=sp.Popen([exe],stdin=sp.PIPE,stdout=sp.PIPE,cwd=tmp)
  self.pending=b''
  self.is_open=True
 def command(self,data):
  self.p.stdin.write(data+b'\n')
  self.p.stdin.flush()
  s=self.p.stdout.readline()
  assert s
  return s.strip()
 def write(self,data):
  self.pending=bytes.fromhex(self.command(data.hex().encode()).decode())
  return len(data)
 def read(self,n):
  result,self.pending=self.pending[:n],self.pending[n:]
  return result
 def close(self):
  self.p.stdin.close()
  assert self.p.wait(timeout=3)==0
  self.is_open=False

def reject(call,code):
 try:call()
 except Failure as ex:
  assert ex.kind=='NACK' and ex.details['code']==code,(ex.kind,ex.details,code)
 else:raise AssertionError('expected rejection')
pixels=bytes(range(255))
def upload(c,i,n):
 return c.upload(i,15,17,pixels,n)
def begin(c,n,g,t):
 return c.make_request(n,g,t,32,1)
def finish(c,p,s):
 raw,rep,st=c.get_report(p,s,poll_interval=0)
 assert rep['results_valid'] and rep['defect_count']==0
 c.acknowledge(p.transfer,st['report_crc'])
 assert c.snapshot(P.Packet(17,0))['acknowledged']

for fast in [False,True]:
 link=Link()
 c=Client(link)
 if fast:c.negotiate(True)
 g,t=upload(c,1,1),upload(c,2,2)
 assert (g['byte_equal'] is True)==(not fast)
 p=begin(c,3,g,t)
 if fast:
  # Reverting to full mode must fail without READ coverage.
  reject(lambda:c.snapshot(dataclasses.replace(p,payload=p.payload[:-2]+bytes(2))),5)
 s=c.snapshot(p)
 assert s['locked']
 reject(lambda:upload(c,2,4),10)
 reject(lambda:c.acknowledge(3,0),3)
 finish(c,p,s)
 link.close()
print('PASS full v1, negotiated fast, coverage, lock, report and ACK')
c=Client(None)
for tag in (0,0x12340000):
 c.snapshot=lambda p:dict(extension=tag)
 c.negotiate(True)
 assert not c.fast
link=Link()
c=Client(link)
packet=P.Packet(P.BEGIN,1,1,width=15,height=17,total=255,image_crc=zlib.crc32(pixels))
c.exchange(packet)
data=dataclasses.replace(packet,opcode=P.DATA,sequence=1,payload=pixels)
end=dataclasses.replace(packet,opcode=P.END,sequence=2,offset=255)
reject(lambda:c.exchange(end),4)
reject(lambda:c.exchange(dataclasses.replace(data,offset=1,payload=pixels[:-1])),4)
c.exchange(data)
c.exchange(data)
reject(lambda:c.exchange(dataclasses.replace(data,payload=bytes(255))),4)
link.command(b'!')
reject(lambda:c.exchange(end),8)
bad=bytearray(P.encode(packet))
bad[12]^=1
reply=link.command(bad.hex().encode())
assert list(P.Decoder().feed(bytes.fromhex(reply.decode())))[0].status==3
link.close()
print('PASS fallback, missing/duplicate/conflicting/out-of-order, memory fault, packet CRC')
from residency import prepare,Resident,eligible
from transport import response_timeout
frames=[(15,17,pixels),(15,17,pixels[::-1])]
for fast in [False,True]:
 link=Link()
 cache=None
 for case in ['cold','reuse','corrupt','version','changed','reset','ack_loss']:
  if case=='corrupt':link.command(b'!')
  if case=='reset':
   link.close()
   link=Link()
  c=Client(link)
  ini=c.negotiate(fast)
  tpl=('alpha','v1' if case in ['cold','reuse','corrupt'] else 'v2')
  if case=='changed':frames[0]=(15,17,pixels[1:]+pixels[:1])
  p,s,state=prepare(c,ini,frames,tpl,cache,(32,1),lambda *a:None)
  assert state['resident']==(case in ['reuse','ack_loss']),(case,state)
  assert state['reuploaded']==(case=='corrupt')
  if state['resident']:
   assert response_timeout(p)[0]==30 and state['Test']['transfer_id']!=cache.golden['transfer_id']
   assert not any(x['request']['image']==1 and x['request']['opcode']==1 for x in c.wire.records)
  if case=='ack_loss':
   raw,rep,status=c.get_report(p,s,poll_interval=0)
   # Deliver ACK, deliberately discard the reply, recover from owned STATUS only.
   link.write(P.encode(P.Packet(19,0,p.transfer,sequence=0xfffffffe,payload=struct.pack('<I',status['report_crc']))))
   link.pending=b''
   check=c.snapshot(P.Packet(17,0,p.transfer))
   assert check['acknowledged'] and not check['locked'] and check['task_id']==s['task_id']
  else:finish(c,p,s)
  final=c.snapshot(P.Packet(17,0,p.transfer))
  cache=Resident(link,tuple(state['template']),state['Golden'],p.transfer,s['task_id'],final['report_crc'])
  slot=c.exchange(P.Packet(P.STATUS,1))
  assert not eligible(c,cache,cache.key,dict(final,locked=True),slot)
  assert not eligible(c,cache,cache.key,final,dataclasses.replace(slot,transfer=0))
  link.is_open=False
  assert not eligible(c,cache,cache.key,final,slot)
  link.is_open=True
  if case=='reset':assert s['task_id']==1
 link.close()
 frames[0]=(15,17,pixels)
print('PASS independent profiles, resident rescan, corruption recovery, identity, version, reset, closed link and lost ACK')
# Simulated CLI using a stand-in serial module. The real serial package is never imported.
import tempfile,types,json,contextlib,io
from PIL import Image
import run_inspection as cli
from unittest.mock import patch
class SimPort(Link):
 def __init__(self,*args,**kwargs):
  super().__init__()
  self.is_open=False
 def open(self):
  self.is_open=True

def simulated_cli(profile):
 with tempfile.TemporaryDirectory(dir=tmp) as path:
  path=Path(path)
  im=path/'input.png'
  Image.frombytes('L',(15,17),pixels).save(im)
  out=path/'output'
  driver=types.ModuleType('serial')
  driver.Serial=SimPort
  driver.__version__='mock'
  tools=types.ModuleType('serial.tools')
  tools.list_ports=types.SimpleNamespace(comports=lambda:[types.SimpleNamespace(
     device='FAKE',vid=0x1a86,pid=0x7523,hwid='mock',location='mock')])
  args=['offline','--live','--port','FAKE','--golden',str(im),'--test',str(im),'--next-test',str(im),
        '--profile',profile,'--output',str(out),'--reuse-golden','--template-id','A','--template-version','1']
  with patch.dict(sys.modules,{'serial':driver,'serial.tools':tools}),patch.object(sys,'argv',args),contextlib.redirect_stdout(io.StringIO()):
   assert cli.main()==0,(out/'failure.json').read_text()
  for folder in [out,out/'frame_0001']:
   summary=json.loads((folder/'summary.json').read_bytes())
   state=json.loads((folder/'session.json').read_bytes())
   assert state['resident']==(folder!=out)
   assert summary['uart_since_boot']['high_water']==42
   assert summary['timing']['fpga_only_s']=='NOT_MEASURED'
   assert summary['final_snapshot']['acknowledged']
   assert (folder/'visualization/candidates.png').is_file()
   assert (folder/'report_receipt.json').is_file()
   assert (folder/'uart/transactions.json').exists()==(profile=='acceptance')
   ops=json.loads((folder/'uart/totals.json').read_bytes())['by_image_opcode']
   assert ('2/5' in ops)==(profile=='acceptance')
   assert ('1/2' in ops)==(folder==out)
for profile in ('production','acceptance'):simulated_cli(profile)
print('PASS offline CLI, both logging profiles, two frames, receipts, drawing, stats')
link=Link()
c=Client(link)
bad=dataclasses.replace(packet,image_crc=packet.image_crc^1)
c.exchange(bad)
c.exchange(dataclasses.replace(data,image_crc=bad.image_crc))
reject(lambda:c.exchange(dataclasses.replace(end,image_crc=bad.image_crc)),3)
link.close()
print('PASS independent whole-image stream CRC rejection')
