"""Strict stop-and-wait wrapper around the legacy-compatible PCB8 framing and client."""
import os,dataclasses,datetime,hashlib,importlib.util,json,struct,sys,time,uuid,zlib
from pathlib import Path
sys.dont_write_bytecode=True
HERE=Path(__file__).resolve().parent
def load_legacy():
 modules=[];alias='_stage6_'+uuid.uuid4().hex;previous=sys.modules.get('protocol')
 try:
  for name in ['protocol','inspection_client']:
   spec=importlib.util.spec_from_file_location(alias+'_'+name,HERE/'legacy'/(name+'.py'));module=importlib.util.module_from_spec(spec);sys.modules[spec.name]=module;spec.loader.exec_module(module);modules.append(module)
   if name=='protocol':sys.modules['protocol']=module
 finally:
  if previous is None:sys.modules.pop('protocol',None)
  else:sys.modules['protocol']=previous
 return modules
P,L=load_legacy();TZ=datetime.timezone(datetime.timedelta(hours=8))
def packet_dict(p):
 d=dataclasses.asdict(p);d['payload_hex']=d.pop('payload').hex();return d
class Failure(RuntimeError):
 def __init__(self,kind,message,**details):super().__init__(message);self.kind=kind;self.details=details
def response_timeout(request, baud=115200, frame=None):
 """Fixed deadline chosen before write; large END verifies every SDRAM byte.

 B2 board evidence: 64KiB END=1.56..1.72s; 400KiB Golden=9.697s.
 Budget 3s/64KiB plus2s fixed processing margin, with legacy10s floor.
 Wire budget includes actual escaped TX and worst-case escaped response.
 This is a host safety bound, not a firmware performance guarantee.
 """
 if baud!=115200:raise ValueError('Only verified115200 baud is supported')
 payload=48 if request.opcode==21 else 256 if request.opcode in (P.READ,18) else (32 if request.opcode in (16,17,19,20) else 16)
 wire_seconds=(len(frame if frame is not None else P.encode(request))+2*(P.HEADER.size+payload+4)+2)*10.0/baud
 if request.opcode==16 and request.payload[-2:] in (b'\x02\xb0',b'\x03\xb0'):
  return 30.0,dict(policy='locked_golden_rescan')
 if request.opcode!=P.END:return 5.0,dict(policy='ordinary5s_v1',wire_budget_seconds=wire_seconds)
 if not (7<=request.width<=640 and 7<=request.height<=640 and request.total==request.width*request.height and request.offset==request.total and not request.payload):
  raise ValueError('END timeout requires valid native image dimensions/total/offset')
 processing_seconds=2.0+request.total*(3.0/65536)
 return max(10.0,processing_seconds+wire_seconds),dict(policy='b2_end_sdram_crc_v1',baud=baud,image_bytes=request.total,processing_budget_seconds=processing_seconds,wire_budget_seconds=wire_seconds)

class Wire:
 def __init__(self,port,directory=None,clock=time.monotonic,sleep=time.sleep,compact=False):
  self.port=port;self.clock=clock;self.sleep=sleep;self.records=[];self.directory=Path(directory) if directory else None;self.absolute_deadline=None
  self.compact=compact
  self.stats={}
  self.count=0
  self.timings={}
  self.started=self.clock()
  self._finished=False;self._logs=[]
  if self.directory:
   self.directory.mkdir(parents=True,exist_ok=False)
   if compact:return
   self._tx=(self.directory/'tx.bin').open('xb');self._rx=(self.directory/'rx.bin').open('xb');self._journal=(self.directory/'transactions.jsonl').open('x',encoding='utf-8')
   self._logs=[self._tx,self._rx,self._journal]
 def check(self):
  if self.clock()>=self.record['deadline_monotonic']:
   kind='RX_ZERO' if not self.received else ('PARTIAL_RX' if self.decoder.buffer or self.decoder.escaped else 'TIMEOUT')
   raise Failure(kind,'Fixed PCB8 response deadline reached')
 def write(self,data):
  if self.record['write_calls']:raise Failure('RETRANSMISSION_REFUSED','Exactly one write is allowed per request')
  self.record.update(tx_hex=None if self.compact else data.hex(),write_calls=1)
  self.check();n=self.port.write(data);self.record['tx_accepted']=n
  if n!=len(data):raise Failure('SHORT_WRITE','Incomplete PCB8 write',accepted=n)
  self.check();return n
 def read(self,n):
  self.check();data=self.port.read(n)
  if data:self.received.extend(data)
  self.check()
  if not data:self.sleep(min(.001,max(0,self.record['deadline_monotonic']-self.clock())))
  return data
 def exchange(self,client,request):
  start=self.clock();frame=P.encode(request);timeout,timeout_basis=response_timeout(request,frame=frame)
  if not self.count:self.started=start
  self.record=r={'index':self.count+1,'request':None if self.compact else packet_dict(request),'started_at':datetime.datetime.now(TZ).isoformat(),'start_monotonic':start,'deadline_monotonic':min(start+timeout,self.absolute_deadline) if self.absolute_deadline else start+timeout,'timeout_seconds':timeout,'timeout_basis':timeout_basis,'write_calls':0,'tx_hex':'','crc':'NOT_CHECKED','classification':'IN_PROGRESS'}
  self.received=bytearray();decode=P.decode;owner=self
  def strict_decode(raw):
   try:value=decode(raw)
   except P.ProtocolError as ex:
    r['invalid_raw_hex']=bytes(raw).hex();r['crc']='INVALID' if 'CRC' in str(ex) else 'NOT_CHECKED'
    raise Failure('CRC_ERROR' if 'CRC' in str(ex) else 'FRAME_ERROR',str(ex)) from ex
   r['crc']='VALID';return value
  class Decoder(P.Decoder):
   done=False
   def feed(self,data):
    packets=[]
    for byte in data:
     if self.done and byte!=0x7e:raise Failure('EXTRA_RX','Unexpected additional response bytes')
     if not self.active and byte!=0x7e:raise Failure('FRAME_ERROR','Bytes outside PCB8 delimiters')
     if byte==0x7e and self.escaped:raise Failure('FRAME_ERROR','Dangling PCB8 escape')
     for response in super().feed(bytes([byte])):
      self.done=True;r['response']=None if owner.compact else packet_dict(response)
      for field in ['image','sequence']+([] if request.opcode==P.STATUS else ['transfer']):
       if getattr(response,field)!=getattr(request,field):raise Failure('MATCH_ERROR','Response '+field+' mismatch')
      if response.opcode==P.NACK:raise Failure('NACK',f'FPGA rejected request {response.status}',code=response.status,name=P.ERRORS[response.status] if response.status<len(P.ERRORS) else 'UNKNOWN')
      expected=P.READ_DATA if request.opcode in [P.READ,18] else P.ACK
      if response.opcode!=expected or response.status:raise Failure('RESPONSE_ERROR','Unexpected opcode/status')
      fields=[] if request.opcode==P.STATUS else (['width','height','offset'] if request.opcode==18 else ['width','height','offset','total','image_crc'])
      for field in fields:
       if getattr(response,field)!=getattr(request,field):raise Failure('MATCH_ERROR','Response '+field+' mismatch')
      packets.append(response)
     if self.dropping:raise Failure('FRAME_ERROR','PCB8 frame too large')
    return packets
  self.decoder=Decoder();client.decoder=self.decoder;client.timeout=timeout;P.decode=strict_decode
  try:
   response=L.InspectionClient.exchange(client,request,frame=frame);self.check();r['classification']='OK';return response
  except Exception as ex:
   mapped=ex
   if isinstance(ex,P.ProtocolError) and str(ex).startswith('ACK timeout/retry limit'):
    kind='RX_ZERO' if not self.received else ('PARTIAL_RX' if self.decoder.buffer or self.decoder.escaped else 'TIMEOUT')
    mapped=Failure(kind,'Fixed PCB8 response deadline reached')
   r.update(classification=getattr(mapped,'kind','PROTOCOL_ERROR'),error=str(mapped),details=getattr(mapped,'details',{}))
   if mapped is not ex:raise mapped from ex
   raise
  finally:
   P.decode=decode
   self.count+=1
   r.update(elapsed_seconds=self.clock()-start,finished_at=datetime.datetime.now(TZ).isoformat())
   key=f'{request.image}/{request.opcode}'
   entry=self.stats.setdefault(key,dict(count=0,tx=0,rx=0,seconds=0,errors=0))
   entry['count']+=1
   entry['tx']+=r.get('tx_accepted',0)
   entry['rx']+=len(self.received)
   entry['seconds']+=r['elapsed_seconds']
   entry['errors']+=int(r['classification']!='OK')
   if not self.compact or r['classification']!='OK':
    r.update(rx_hex=self.received.hex(),tx_hex=frame.hex(),request=packet_dict(request))
    self.records.append(r)
   if self.directory and not self.compact:
    self._tx.write(frame);self._rx.write(self.received);self._journal.write(json.dumps(r,ensure_ascii=False)+'\n')
    for stream in self._logs:stream.flush();os.fsync(stream.fileno())
 def finish(self):
  if self._finished:return
  self._finished=True
  if self.directory:
   for stream in self._logs:
    if not stream.closed:stream.flush();os.fsync(stream.fileno());stream.close()
   with (self.directory/'totals.json').open('x',encoding='utf-8') as out:
    json.dump(dict(transactions=self.count,by_image_opcode=self.stats,timings=self.timings),out,indent=2)
   if self.compact and not self.records:return
   with (self.directory/('errors.json' if self.compact else 'transactions.json')).open('x',encoding='utf-8') as f:json.dump(self.records,f,ensure_ascii=False,indent=2)
class Client(L.InspectionClient):
 def __init__(self,port,directory=None,clock=time.monotonic,sleep=time.sleep,compact=False):
  self.wire=Wire(port,directory,clock,sleep,compact);super().__init__(self.wire,timeout=5,retries=0,chunk_size=256,clock=clock);self.report_chunks=None
 def exchange(self,request):
  response=self.wire.exchange(self,request)
  if request.opcode==18 and self.report_chunks is not None:self.report_chunks.append(response.payload)
  return response
 fast=False
 extension=0
 def negotiate(self,production):
  snapshot=self.snapshot(P.Packet(17,0,sequence=0x53360001))
  self.extension=snapshot.get('extension',0)
  self.fast=bool(production and self.extension in (0x53360100,0x53360300,0x53360700))
  return snapshot
 def make_request(self,request_id,golden,test,*args,**kwargs):
  pkt=super().make_request(request_id,golden,test,*args,**kwargs)
  if self.fast or golden.get("resident"):
   flags=int(self.fast) | (2 if golden.get("resident") else 0)
   payload=pkt.payload[:-2]+struct.pack('<H',0xb000|flags)
   self.expected_dimensions[payload]=self.expected_dimensions.pop(pkt.payload)
   pkt=dataclasses.replace(pkt,payload=payload)
  return pkt
 def uart_stats(self,transfer):
  if self.extension!=0x53360700:return None
  r=self.exchange(P.Packet(21,0,transfer,sequence=0xfffffff0))
  keys='high_water ring_drop dropped_bytes gaps roe fe pe brk toe budget_exhaustions fault resident_scan_ms'.split()
  return dict(zip(keys,struct.unpack('<12I',r.payload)))
 def capabilities(self):
  response=self.exchange(P.Packet(20,0))
  if len(response.payload)!=32:raise Failure('CAPABILITY_ERROR','Invalid capability payload length')
  values=struct.unpack('<8I',response.payload)
  expected=(0x53353031,1,640,640,409600,65536,512,256)
  if values!=expected:raise Failure('CAPABILITY_ERROR','Hardware/firmware profile mismatch',observed=values,expected=expected)
  self.largeframe_capabilities_verified=True
  return dict(zip(('hardware_id','interface_version','max_width','max_height','slot_bytes','report_capacity','max_runs','max_results'),values))
 def upload(self,image,width,height,pixels,transfer=None):
  """Legacy upload semantics, without the old exception-triggered ABORT."""
  P.validate_image(width,height,pixels)
  if not getattr(self,'largeframe_capabilities_verified',False):self.capabilities()
  if image not in (1,2) or not transfer:raise ValueError('Explicit nonzero image transfer ID required')
  begin=self.clock()
  crc=zlib.crc32(pixels)
  prefix='golden' if image==1 else 'test'
  self.wire.timings[prefix+'_pc_crc_s']=self.clock()-begin
  packet=P.Packet(P.BEGIN,image,transfer,width=width,height=height,total=len(pixels),image_crc=crc)
  def ack(p,received,state,end=False):
   a=self.ack_fields(self.exchange(p))
   if a[0]!=received or a[1]!=state or (end and a[2]!=crc):raise Failure('IMAGE_ACK_ERROR','Upload count/state/CRC mismatch')
   return a
  begin=self.clock()
  ack(packet,0,P.RECEIVING);seq=1
  for offset in range(0,len(pixels),self.chunk_size):
   chunk=pixels[offset:offset+self.chunk_size];ack(dataclasses.replace(packet,opcode=P.DATA,sequence=seq,offset=offset,payload=chunk),offset+len(chunk),P.RECEIVING);seq+=1
  end_start=self.clock()
  ended=ack(dataclasses.replace(packet,opcode=P.END,sequence=seq,offset=len(pixels)),len(pixels),P.VALID,True);seq+=1
  read_start=self.clock()
  self.wire.timings[prefix+'_upload_including_end_s']=read_start-begin
  self.wire.timings[prefix+'_end_s']=read_start-end_start
  for offset in range(0,0 if self.fast else len(pixels),self.chunk_size):
   size=min(self.chunk_size,len(pixels)-offset);p=dataclasses.replace(packet,opcode=P.READ,sequence=seq,offset=offset,payload=struct.pack('<H',size));response=self.exchange(p)
   if response.payload!=pixels[offset:offset+size]:raise Failure('SDRAM_MISMATCH','Readback bytes/length mismatch')
   seq+=1
  self.wire.timings[prefix+"_readback_s"]=None if self.fast else self.clock()-read_start
  return dict(image=image,transfer_id=transfer,width=width,height=height,bytes=len(pixels),crc32=f'{crc:08X}',sdram_crc32=f'{ended[2]:08X}',byte_equal=None if self.fast else True,pair_ready=bool(ended[3]))
 def get_report(self,request,snapshot,wait_seconds=40,poll_interval=.05):
  from visualize import parse_report
  self.report_chunks=[];old=self.wire.absolute_deadline;self.wire.absolute_deadline=self.clock()+wait_seconds
  try:
   report,status=super().retrieve(request,snapshot,wait_seconds,poll_interval)
   raw=b''.join(self.report_chunks)
   parsed=parse_report(raw,require_success=False)
   if parsed!=report:raise Failure('REPORT_PARSE_ERROR','Report parsing disagreement')
   return raw,report,status
  finally:self.report_chunks=None;self.wire.absolute_deadline=old
