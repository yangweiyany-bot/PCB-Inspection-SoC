"""Read-only benchmark viewer. No serial access."""
import csv
from pathlib import Path
from PySide6.QtCore import Qt
from PySide6.QtWidgets import (QDialog, QWidget, QVBoxLayout, QHBoxLayout,
    QLabel, QPushButton, QFrame, QProgressBar, QScrollArea)
import engine as E

def rows(path):
    with path.open(encoding='utf-8-sig', newline='') as f:
        return list(csv.DictReader(f))

def dataset():
    files=[E.ROOT/name for name in ('008B.csv','008C.csv','resources.csv','benchmarks.json')]
    sw,hw,res=map(rows,files[:3])
    def col(data, field):
        return {r['metric']:float(r[field]) for r in data}
    a,b,c = col(sw,'008A_board'),col(hw,'008B_mean'),col(hw,'008C_mean')
    resources = col(res,'008C')
    archive=E.read(files[-1])
    linked=archive['linked']
    first=archive['first_ms']
    local = [('007C2-C   自主',first/1000),('008A   监测版',a['local_total']/1000),
             ('008B   软件优化',b['local_total']/1000),('008C   DMA 优化',c['local_total']/1000)]
    return a,b,c,resources,local,linked,files

def text(layout, value, color='#dae4f1', size=13, bold=False):
    w=QLabel(value)
    w.setTextFormat(Qt.PlainText)
    w.setStyleSheet(f'color:{color};font-size:{size}px;font-weight:{600 if bold else 400}')
    layout.addWidget(w)
    return w

def line(parent):
    l=QHBoxLayout()
    l.setSpacing(10)
    parent.addLayout(l)
    return l

def panel(parent):
    w=QFrame()
    w.setStyleSheet('QFrame#tile{background:#171f2b;border:1px solid #2a394e;border-radius:3px}')
    w.setObjectName('tile')
    parent.addWidget(w,1 if isinstance(parent,QHBoxLayout) else 0)
    l=QVBoxLayout(w)
    l.setContentsMargins(16,12,16,12)
    l.setSpacing(6)
    return l

MUTED='#9dadc4'
BLUE='#76b9ff'
OK='#55d8ad'

def chart(parent, title, items, note):
    p=panel(parent)
    text(p,title,size=15,bold=True)
    text(p,note,MUTED,12)
    high=max(v for _,v in items)
    for i,(name,v) in enumerate(items):
        l=line(p)
        text(l,name).setFixedWidth(122)
        bar=QProgressBar()
        bar.setTextVisible(False)
        bar.setRange(0,10000)
        bar.setValue(round(v/high*10000))
        color='#39be99' if i==len(items)-1 else '#418be8'
        bar.setStyleSheet('QProgressBar{background:#26364b;border:0;min-height:9px;max-height:9px}QProgressBar::chunk{background:'+color+'}')
        l.addWidget(bar,1)
        label=text(l,f'{v:.3f} s',OK if i==len(items)-1 else '#dae4f1',13,True)
        label.setFixedWidth(91)
        label.setAlignment(Qt.AlignRight|Qt.AlignVCenter)


def compare(parent,title,items):
    p=panel(parent)
    text(p,title,size=15,bold=True)
    for name,old,new in items:
        l=line(p)
        text(l,name,MUTED)
        l.addStretch()
        text(l,old)
        text(l,'→',MUTED)
        text(l,new,OK,13,True).setAlignment(Qt.AlignRight)


class Performance(QDialog):
    def __init__(self, owner):
        super().__init__(owner)
        self.setWindowTitle('性能分析  |  PCB Inspection SoC')
        self.resize(min(1140,owner.width()-24),min(740,owner.screen().availableGeometry().height()-70))
        layout=QVBoxLayout(self)
        area=QScrollArea()
        area.setWidgetResizable(True)
        area.setFrameShape(QFrame.NoFrame)
        content=QWidget()
        content.setObjectName('root')
        area.setWidget(content)
        layout.addWidget(area)
        main=QVBoxLayout(content)
        main.setSpacing(8)
        title=line(main)
        text(title,'性能分析',size=21,bold=True)
        text(title,'AC620    /    S5_64',MUTED)
        title.addStretch()
        close=QPushButton('返回检测')
        close.clicked.connect(self.accept)
        title.addWidget(close)
        current=panel(main)
        if owner.current and not owner.busy:
            _,s,state,_=E.result(owner.current)
            t=s['timing']
            hist=owner.badge.text().startswith('历史')
            l=line(current)
            text(l,('历史回放' if hist else '本次联机实测')+'   ·   '+owner.current.name, '#ffc666' if hist else OK,14,True)
            l.addStretch()
            text(l,('Golden 复用' if state['resident'] else '双图上传')+f"    端到端  {t['first_status_to_final_s']:.3f} s    固件任务  {t['firmware_task_s']*1000:.1f} ms",size=14,bold=True)
            if (owner.current/'test_context.txt').is_file():
                text(current,(owner.current/'test_context.txt').read_text(encoding='utf-8-sig').strip(),'#ffbf65',12).setWordWrap(True)
            text(current,'首次状态查询至 ACK 后确认    /    联机报告未提供纯硬件计数，固件任务包含控制开销。',MUTED,12)
        else:
            text(current,'本次联机    /    尚无检测结果。下方为历史验收数据，未读取实时硬件计数器。',BLUE)
        try:
            a,b,c,r,local,linked,files=dataset()
        except Exception as ex:
            text(main,'历史记录不可用，请检查数据文件。','#ff8585')
            text(main,str(ex),MUTED).setWordWrap(True)
            main.addStretch()
            return
        l=line(main)
        text(l,'历史实测    /    00041000    ·    640 × 640',BLUE,14,True)
        l.addStretch()
        text(l,'008B、008C 取两次均值    ·    加速比仅比较同一硬件窗口',MUTED,12)
        tiles=line(main)
        for name,value,hint in [
            ('008C 自主检测',f"{c['local_total']/1000:.3f} s",'Flash 双图 · S0 触发'),
            ('最新联机验收',f"{linked[-1][1]:.3f} s",'008C · UART 双图'),
            ('硬件检测窗口',f"{c['hw_total_ms']:.3f} ms",'DMA 启动至 CCL 完成'),
            ('DMA 硬件加速比',f"{b['hw_total_ms']/c['hw_total_ms']:.2f} ×",'008B → 008C'),
            ('逻辑资源  LE',f"{int(r['LE'])} / {int(r['LE']+r['LE_free'])}",f"M9K    {int(r['M9K'])} / 46")]:
            p=panel(tiles)
            text(p,name,MUTED)
            text(p,value,OK if '加速' in name else '#f1f6ff',20,True)
            text(p,hint,BLUE,12)
        charts=line(main)
        main.setStretchFactor(charts,6)
        chart(charts,'板载自主检测    /    端到端',local,'S0 消抖通过至任务释放，含 Flash 读取与 CRC')
        chart(charts,'通信优化    /    UART 联机端到端',linked,'首次状态查询至 ACK 后确认，包含串口传输')
        tables=line(main)
        main.setStretchFactor(tables,4)
        compare(tables,'嵌入式软件优化    008A  →  008B',[(n,f'{a[k]/1000:.3f} s',f'{b[k]/1000:.3f} s')
                for n,k in [('SDRAM 写入','pair_write_path_ms'),('流 CRC','pair_crc_ms'),('独立复扫','pair_rescan_ms'),('自主检测总计','local_total')]])
        compare(tables,'DMA 硬件加速    008B  →  008C',[
            ('硬件窗口',f"{b['hw_total_ms']:.3f} ms",f"{c['hw_total_ms']:.3f} ms"),
            ('流水线利用率',f"{b['s5_use']:.2f}%",f"{c['s5_use']:.2f}%"),
            ('在途读 · 原上限 / 实测峰值',f"{b['peak_inflight']:.0f} 笔",f"{c['peak_inflight']:.0f} 笔"),
            ('吞吐量',f"{b['throughput']:.2f} Mpair/s",f"{c['throughput']:.2f} Mpair/s")])
        foot=text(main,'两图刻度独立，输入路径不同。资源来自 Quartus，耗时均为实测。    悬停查看数据来源',MUTED,12)
        foot.setToolTip('\n'.join(str(p) for p in files))

