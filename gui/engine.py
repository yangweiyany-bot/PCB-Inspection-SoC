"""Adapter for the bundled PCB8 host. Serial access belongs to one worker only."""
import sys,time,json,zlib,hashlib,shutil,datetime as dt
from pathlib import Path
import serial
from serial.tools.list_ports import comports
from PIL import Image
from PySide6.QtCore import QObject,Signal,Slot
ROOT=Path(__file__).resolve().parent
DEV=ROOT.parent
sys.path.insert(0,str(DEV/'host/pcb8'))
from run_inspection import Client,P,packet_dict,save,prepare,consume,Resident
from visualize import parse_report,verify_receipt
BAUD=115200
RUNS=ROOT/'runs'
DEMO=[ROOT/'sample'/f'00041000_{i}.png' for i in ('Golden','Test')]
def sha(x):return hashlib.sha256(x).hexdigest()
def read(p):return json.loads(p.read_bytes())
def ports():return [d for d in comports() if (d.vid,d.pid)==(0x1a86,0x7523)]
def demo():
    if not all(p.is_file() for p in DEMO):
        raise FileNotFoundError('请分别选择 Golden 和 Test，或自行准备 sample 目录中的图片。')
    return DEMO
def frame(p):
    with Image.open(p) as im:
        w,h=im.size
        if not(7<=w<=640 and 7<=h<=640):raise ValueError('尺寸须在 7 至 640 像素内，不执行缩放')
        b=im.convert('L').tobytes()
    P.validate_image(w,h,b)
    return w,h,b
def check(ok):
    if not ok:raise ValueError('报告 CRC、图像身份或任务状态不一致')
def result(d):
    raw=(d/'report.json').read_bytes()
    verify_receipt(raw,read(d/'report_receipt.json'),d/'Test_input.png','REPORT_FROM_PCB8')
    r=parse_report(raw)
    s=read(d/'summary.json'); a=read(d/'session.json'); f=s['final_snapshot']
    crc=zlib.crc32(raw)
    check(s['execution']=='REAL_WINDOWS_SERIAL' and s['flow_result']=='SUCCESS' and
          s['candidate_count']==len(r['defects']) and s['report_crc32']==f'{crc:08X}' and
          f['report_crc']==crc and f['acknowledged'] and not f['locked'] and not f['cleanup_pending'] and
          r['task_id']==s['task_id']==f['task_id']==a['task_id'] and s['request_id']==f['request_id']==a['request']['transfer'])
    paths=[d/'Golden_input.png',d/'Test_input.png']
    for p,name,h in zip(paths,['Golden','Test'],[a['template'][-1],a['test_sha256']]):
        w,y,b=frame(p)
        check([w,y]==a['dimensions']==[r['image']['width'],r['image']['height']] and sha(b)==h and
              f'{zlib.crc32(b):08X}'==a[name]['crc32']==a[name]['sdram_crc32'])
    return r,s,a,paths
def metrics(s,a):
    t=s['timing']
    def sec(k):return f'{t[k]:.3f} s' if isinstance(t.get(k),(float,int)) else '未测量'
    return [('Golden 上传',sec('golden_upload_including_end_s') if not a['resident'] else '驻留复验通过'),
            ('Test 上传',sec('test_upload_including_end_s')),('固件检测任务',f"{t['firmware_task_s']*1000:.1f} ms"),
            ('纯 FPGA 运算',sec('fpga_only_s')),('端到端',sec('first_status_to_final_s')),
            ('串口重传',str(s['serial_retries'])),('报告 CRC32',s['report_crc32']),('ACK / 任务锁','通过 / 已释放')]
def export(d,parent):
    r,s,a,_=result(d)
    out=parent/('AOI_'+str(s['request_id'])+'_'+dt.datetime.now().strftime('%H%M%S_%f'))
    out.mkdir()
    for p in ['report.json','summary.json','visualization/candidates.png','visualization/candidates.csv']:
        shutil.copyfile(d/p,out/Path(p).name)
    lines=['PCB Inspection SoC  |  检测报告',f"记录 {d.name}    请求 {s['request_id']}    任务 {r['task_id']}",
           f"来源  AC620 实板记录   S5_64   {a['dimensions']}   候选区域 {len(r['defects'])} 个",
           '候选编号不代表缺陷分类。端到端为首次状态查询至 ACK 后状态确认。']
    (out/'检测报告.txt').write_text('\n'.join(lines+[k+'  '+v for k,v in metrics(s,a)]),encoding='utf-8-sig')
    return out

class ProgressClient(Client):
    def exchange(self,p):
        if p.image in (1,2):
            name=['Golden','Test'][p.image-1]
            if p.opcode==P.BEGIN:self.notify('上传 '+name,0,p.total)
            if p.opcode==P.END:self.notify(name+' · SDRAM CRC 复核',p.total,p.total)
            if p.opcode==P.READ:self.notify(name+' · 全量回读',p.offset,p.total)
        elif p.opcode in (16,18,19):
            self.notify({16:'启动检测 / 驻留复验',18:'回传检测报告',19:'确认报告 / 释放任务锁'}[p.opcode],0,0)
        v=super().exchange(p)
        if p.image in (1,2) and p.opcode==P.DATA:
            n=p.offset+len(p.payload)
            if self.ack_fields(v)[0]==n:self.notify('上传 '+name,n,p.total)
        return v

class Device(QObject):
    progress=Signal(str,int,int)
    done=Signal(str,object)
    port=None
    cache=None
    def close(self):
        self.cache=None
        if self.port:self.port.close()
        self.port=None
    @Slot(str,object)
    def action(self,op,arg):
        try:
            if op=='connect':
                self.close()
                dev=next((p for p in ports() if p.device==arg),None)
                if not dev:raise ValueError('未找到 CH340，请检查串口线')
                self.port=p=serial.Serial(None,baudrate=BAUD,timeout=0,write_timeout=1,exclusive=True)
                p.dtr=p.rts=False
                p.port=dev.device;p.open()
                c=Client(p)
                c.capabilities()
                f=c.negotiate(True)
                if c.extension!=0x53360700:raise ValueError('固件扩展身份不匹配')
                if f['locked'] or f['cleanup_pending']:raise ValueError('设备存在未释放任务，请先恢复报告')
                self.done.emit(op,dev.device)
            elif op=='disconnect':
                self.close();self.done.emit(op,None)
            elif op=='run':
                self.done.emit(op,self.inspect(*arg))
        except Exception as e:
            self.close()
            self.done.emit('error',str(e))
    def inspect(self,paths,reuse):
        if not self.port or not self.port.is_open:raise ValueError('设备未连接')
        d=RUNS/dt.datetime.now().strftime('%Y%m%d_%H%M%S_%f')
        d.mkdir(parents=True)
        save(d/'device.json',dict(port=self.port.port,baud=self.port.baudrate,inputs=list(map(str,paths))))
        c=ProgressClient(self.port,d/'uart',compact=True)
        c.notify=self.progress.emit
        try:
            initial=c.negotiate(True)
            start=time.monotonic()
            inputs=[frame(p) for p in paths]
            if inputs[0][:2]!=inputs[1][:2]:raise ValueError('两幅图像尺寸不同')
            for (w,h,b),n in zip(inputs,['Golden','Test']):
                Image.frombytes('L',(w,h),b).save(d/(n+'_input.png'))
            c.wire.timings['image_prepare_s']=time.monotonic()-start
            test=d/'Test_input.png'
            def persist(req,state):
                state.update(profile='production' if c.fast else 'acceptance',request=packet_dict(req),
                    dimensions=list(inputs[1][:2]),test_image=str(test),test_image_sha256=sha(test.read_bytes()))
                save(d/'session.json',state)
            key=(str(paths[0].resolve()),str(paths[0].stat().st_mtime_ns))
            req,snap,state=prepare(c,initial,inputs,key,self.cache if reuse else None,(32,1,30000,None,0,None),persist)
            self.progress.emit('固件检测 / 等待报告',0,0)
            s=consume(c,req,snap,d,test,'REPORT_FROM_PCB8','REAL_WINDOWS_SERIAL',40)
            if s['flow_result']!='SUCCESS':raise ValueError(s['report_status'])
            self.cache=Resident(self.port,tuple(state['template']),state['Golden'],req.transfer,snap['task_id'],s['final_snapshot']['report_crc']) if reuse else None
            return d
        except Exception as e:
            save(d/'failure.json',dict(error=str(e),kind=getattr(e,'kind','ERROR')))
            raise
        finally:c.wire.finish()

