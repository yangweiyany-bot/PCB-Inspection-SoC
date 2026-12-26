"""Prepared formal PCB8 workflow; real serial is touched only with --live."""
import os,argparse,dataclasses,datetime,hashlib,json,struct,sys,time,zlib
from pathlib import Path
from PIL import Image
from transport import Client,P,L,Failure,packet_dict,TZ
from visualize import render
from residency import prepare,Resident
def durable(path,data):
 path=Path(path)
 staging=path.with_name(path.name+'.tmp')
 with staging.open('wb') as stream:
  stream.write(data)
  stream.flush()
  os.fsync(stream.fileno())
 os.replace(staging,path)
def save(path,value):
 durable(path,(json.dumps(value,ensure_ascii=False,indent=2)+'\n').encode('utf-8'))
def consume(client,request,snapshot,directory,test_image,source='DEMO_FROM_FIXTURE',execution='OFFLINE_TRUSTED_REPLAY',wait_seconds=40,poll_interval=.05):
 directory=Path(directory)
 timing=client.wire.timings
 begin=client.clock()
 raw,report,status=client.get_report(request,snapshot,wait_seconds,poll_interval)
 timing['poll_download_parse_s']=client.clock()-begin
 timing['report_transactions_s']=client.wire.stats['0/18']['seconds']
 timing['firmware_task_s']=report['time']['elapsed_ticks']/report['time']['ticks_per_second']
 timing['fpga_only_s']='NOT_MEASURED'
 durable(directory/'report.json',raw)
 save(directory/'report_receipt.json',{'request_id':request.transfer,'task_id':status['task_id'],'bytes':len(raw),'crc32':f'{status["report_crc"]:08X}','sha256':hashlib.sha256(raw).hexdigest(),'test_pixels_crc32':f'{L.REQUEST.unpack(request.payload)[4]:08X}','source':source,'execution':execution})
 begin=client.clock()
 visualization=render(test_image,raw,directory/'visualization',source) if report['results_valid'] else None
 # ACK is deliberately after full CRC, identity/schema/bbox validation and durable local files.
 timing['render_s']=client.clock()-begin
 begin=client.clock()
 acknowledged=client.acknowledge(request.transfer,status['report_crc'])
 final=client.snapshot(P.Packet(17,0,request.transfer,sequence=0xfffffffd))
 if (final['locked'] or not final['acknowledged'] or final['cleanup_pending'] or final['request_id']!=request.transfer or final['task_id']!=status['task_id'] or final['report_crc']!=status['report_crc']):raise Failure('ACK_OWNERSHIP_ERROR','Report acknowledgement/release identity mismatch')
 timing['ack_and_final_s']=client.clock()-begin
 timing['first_status_to_final_s']=client.clock()-client.wire.started
 summary={'timing':timing,'flow_result':'SUCCESS' if report['results_valid'] else 'TASK_FAILED','source':source,'execution':execution,'request_id':request.transfer,'task_id':status['task_id'],'report_status':report['status'],'report_bytes':len(raw),'report_crc32':f'{status["report_crc"]:08X}','candidate_count':report['defect_count'],'acknowledged':acknowledged,'final_snapshot':final,'visualization':visualization,'serial_retries':0}
 save(directory/'summary.json',summary)
 if client.extension==0x53360700:
  stats=client.uart_stats(request.transfer)
  summary['uart_since_boot']=stats
  timing['resident_rescan_ms']=stats['resident_scan_ms']
  save(directory/'summary.json',summary)
 return summary
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--live',action='store_true');p.add_argument('--port',required=True);p.add_argument('--golden',type=Path);p.add_argument('--test',type=Path);p.add_argument('--resume',type=Path);p.add_argument('--output',type=Path,required=True);p.add_argument('--threshold',type=int,default=32,choices=[32]);p.add_argument('--mode',choices=['dilation'],default='dilation');p.add_argument('--timeout-ms',type=int,default=30000);p.add_argument('--min-area',type=int);p.add_argument('--max-area',type=int,default=0);p.add_argument('--allowed-count',type=int);p.add_argument('--profile',choices=['production','acceptance'],default='acceptance');p.add_argument('--next-test',type=Path,action='append',default=[]);p.add_argument('--reuse-golden',action='store_true');p.add_argument('--template-id');p.add_argument('--template-version');a=p.parse_args()
 if a.reuse_golden and not (a.template_id and a.template_version):p.error('Reuse requires template ID and version')
 if a.resume and (a.next_test or a.reuse_golden):p.error('Resume never reuses a template')
 if not a.live:p.error('Real serial requires explicit --live; help/import do not contact hardware')
 if a.resume and (a.golden or a.test):p.error('--resume uses the saved immutable image binding')
 if not a.resume and (not a.golden or not a.test):p.error('Specify --golden and --test, or --resume')
 a.output.mkdir(parents=True,exist_ok=False);port=client=None
 try:
  from serial.tools import list_ports
  import serial
  devices=[d for d in list_ports.comports() if d.device.casefold()==a.port.casefold()]
  if len(devices)!=1 or (devices[0].vid,devices[0].pid)!=(0x1a86,0x7523):raise Failure('DEVICE_IDENTITY_ERROR','Explicit port must enumerate as CH340 1A86:7523')
  save(a.output/'device.json',{'port':devices[0].device,'vid':devices[0].vid,'pid':devices[0].pid,'hwid':devices[0].hwid,'location':devices[0].location,'pyserial':serial.__version__})
  port=serial.Serial(port=None,baudrate=115200,bytesize=8,parity='N',stopbits=1,timeout=0,write_timeout=1,xonxoff=False,rtscts=False,dsrdtr=False,exclusive=True);port.dtr=False;port.rts=False;port.port=devices[0].device;port.open()
  if not a.resume:
   resident=None
   for i,test in enumerate([a.test]+a.next_test):
    directory=a.output if not i else a.output/f'frame_{i:04d}'
    directory.mkdir(exist_ok=(i==0))
    client=Client(port,directory/'uart',compact=a.profile=='production')
    initial=client.negotiate(a.profile=='production')
    prep=time.monotonic()
    inputs=[]
    for name,path in [('Golden',a.golden),('Test',test)]:
     with Image.open(path) as image:
      gray=image.convert('L')
      width,height=gray.size
      pixels=gray.tobytes()
      if name=='Test' or not client.fast:
       gray.save(directory/(name+'_input.png'))
     P.validate_image(width,height,pixels)
     inputs.append((width,height,pixels))
    if inputs[0][:2]!=inputs[1][:2]:raise ValueError('Golden/Test dimensions must match')
    client.wire.timings['image_prepare_s']=time.monotonic()-prep
    test_path=(directory/'Test_input.png').resolve()
    def persist(req,state):
     state.update(profile='production' if client.fast else 'acceptance',request=packet_dict(req),
                  dimensions=list(inputs[1][:2]),test_image=str(test_path),
                  test_image_sha256=hashlib.sha256(test_path.read_bytes()).hexdigest())
     save(directory/'session.json',state)
    settings=(a.threshold,1,a.timeout_ms,a.min_area,a.max_area,a.allowed_count)
    request,snapshot,state=prepare(client,initial,inputs,(a.template_id,a.template_version),resident,settings,persist)
    result=consume(client,request,snapshot,directory,test_path,'REPORT_FROM_PCB8','REAL_WINDOWS_SERIAL',a.timeout_ms/1000+10)
    print(json.dumps(result,ensure_ascii=False))
    if result['flow_result']!='SUCCESS':return 1
    if a.reuse_golden:
     resident=Resident(port,tuple(state['template']),state['Golden'],request.transfer,
                       snapshot['task_id'],result['final_snapshot']['report_crc'])
    client.wire.finish()
    client=None
   return 0
  client=Client(port,a.output/'uart',compact=a.profile=='production');initial=client.negotiate(a.profile=='production')
  if a.resume:
   state=json.loads(a.resume.read_text(encoding='utf-8'));values=state['request'].copy();values['payload']=bytes.fromhex(values.pop('payload_hex'));request=P.Packet(**values)
   if initial['request_id']!=request.transfer:raise Failure('TASK_OWNERSHIP_ERROR','Saved report belongs to a different current request')
   client.expected_dimensions={request.payload:tuple(state['dimensions'])};test_path=Path(state['test_image'])
   if hashlib.sha256(test_path.read_bytes()).hexdigest()!=state['test_image_sha256']:raise Failure('IMAGE_BINDING_ERROR','Saved Test image changed')
   fields=L.REQUEST.unpack(request.payload)
   with Image.open(test_path) as saved:
    if saved.size!=tuple(state['dimensions']) or zlib.crc32(saved.convert('L').tobytes())!=fields[4]:raise Failure('IMAGE_BINDING_ERROR','Saved Test pixels do not match the original BEGIN fingerprint')
   wait_ms=fields[8]
   snapshot=client.snapshot(P.Packet(17,0,request.transfer,sequence=2))
   if state.get('task_id') and state['task_id']!=snapshot['task_id']:raise Failure('TASK_OWNERSHIP_ERROR','Saved internal task ID differs from current report')
  result=consume(client,request,snapshot,a.output,test_path,'REPORT_FROM_PCB8','REAL_WINDOWS_SERIAL',wait_ms/1000+10)
  print(json.dumps(result,ensure_ascii=False));return 0 if result['flow_result']=='SUCCESS' else 1
 except Exception as ex:
  save(a.output/'failure.json',{'type':type(ex).__name__,'classification':getattr(ex,'kind','PROCESS_ERROR'),'error':str(ex),'report_ack_sent_only_if_validated':'Inspect uart logs; no failure cleanup ACK/ABORT or retry is performed','resume':'Use a new explicit --live session with --resume session.json after checking task identity'})
  print(str(ex),file=sys.stderr);return 1
 finally:
  if client is not None:client.wire.finish()
  if port is not None:port.close()
if __name__=='__main__':raise SystemExit(main())
