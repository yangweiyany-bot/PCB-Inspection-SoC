import sys,time
from pathlib import Path
from PySide6.QtCore import *
from PySide6.QtWidgets import *
from PySide6.QtGui import *
import engine as E

STYLE="""
*{font-family:'Microsoft YaHei UI';font-size:13px;color:#dae4f1}
QMainWindow,QWidget#root{background:#0d121a}
QFrame#panel,QFrame#header{background:#171f2b;border:1px solid #293442;border-radius:4px}
QFrame#header{background:#151d28}
QDialog,QMessageBox,QInputDialog{background:#171f2b}
QLabel{background:transparent}
QLabel#title{font-size:18px;font-weight:bold;color:#f1f6ff}
QLabel#muted{color:#95a9bf;font-size:12px}
QLabel#section{color:#e5edff;font-size:14px;font-weight:bold}
QLabel#count{font-size:32px;font-weight:bold;color:#ff7777}
QLabel#code{font-family:Consolas;font-size:13px;color:#b1c8e1}
QPushButton,QComboBox{background:#233044;border:1px solid #35465c;border-radius:3px;padding:5px 9px;min-height:18px}
QComboBox QAbstractItemView{background:#192536;selection-background-color:#205499}
QPushButton:hover{background:#304867;border-color:#6691d0}
QPushButton:checked{color:#87c7ff;border-color:#438deb;background:#183654}
QPushButton#primary{background:#216ddd;color:white;font-weight:bold;border:1px solid #3685fa}
QPushButton#primary:hover{background:#3484f9}
QPushButton:disabled,QComboBox:disabled{color:#78899f;background:#1b2636;border-color:#293647}
QTableWidget,QPlainTextEdit{background:#101823;border:0;selection-background-color:#204c7e;alternate-background-color:#151f2b}
QHeaderView::section{background:#222e3e;color:#a7bbd3;padding:5px;border:0}
QPlainTextEdit{font:12px 'Microsoft YaHei UI';padding:3px}
QProgressBar{border:0;background:#2b384c;max-height:6px} QProgressBar::chunk{background:#398afa}
QScrollBar:vertical{background:#15202d;width:8px} QScrollBar::handle:vertical{background:#405776;min-height:22px}
QToolTip{background:#25354b;color:white}
"""
def label(txt='',name=''):
    w=QLabel(txt);w.setObjectName(name);w.setTextFormat(Qt.PlainText);return w
def btn(t,fn,name=''):
    w=QPushButton(t);w.setObjectName(name);w.clicked.connect(fn);w.setCursor(Qt.PointingHandCursor);return w
def box(parent=None,h=False,pad=0,gap=7):
    x=(QHBoxLayout if h else QVBoxLayout)(parent);x.setContentsMargins(pad,pad,pad,pad);x.setSpacing(gap);return x
def row(layout,*items):
    x=box(h=True);layout.addLayout(x)
    for i in items:
        if i is None:x.addStretch()
        else:x.addWidget(i)
    return x
def panel(layout,stretch=0,h=False,pad=12,name='panel'):
    f=QFrame();f.setObjectName(name);layout.addWidget(f,stretch);return box(f,h,pad)
def section(l,t):
    w=label(t,'section');l.addWidget(w);return w
def status(w,t,col='#51d6a2'):
    w.setText(t);w.setStyleSheet(f'color:{col};font-weight:bold')
def pix(p):
    w,h,b=E.frame(p)
    return QPixmap.fromImage(QImage(b,w,h,w,QImage.Format_Grayscale8).copy())

class View(QGraphicsView):
    zoom=Signal(str)
    auto=True
    def __init__(self):
        super().__init__();self.setScene(QGraphicsScene(self))
        self.setBackgroundBrush(QColor('#090e15'));self.setFrameShape(QFrame.NoFrame)
        self.setDragMode(QGraphicsView.ScrollHandDrag);self.setTransformationAnchor(QGraphicsView.AnchorUnderMouse)
        self.setRenderHint(QPainter.SmoothPixmapTransform)
    def showImage(self,p,boxes,focus=-1):
        sc=self.scene();sc.clear();sc.addPixmap(p)
        self.setSceneRect(QRectF(p.rect()))
        for i,b in enumerate(boxes):
            x,y,w,h=rect(b)
            c=QColor('#ffd14c' if i==focus else '#ff343f')
            pen=QPen(c,2);pen.setCosmetic(True);sc.addRect(x,y,w,h,pen)
            num=sc.addSimpleText(str(i+1),QFont('Consolas',9,QFont.Bold))
            num.setBrush(Qt.black if focus==i else Qt.white)
            num.setPos(min(x,p.width()-20),y-16 if y>=16 else y+h)
            bg=sc.addRect(num.mapRectToScene(num.boundingRect()).adjusted(-2,0,2,0),QPen(Qt.NoPen),QBrush(c))
            num.setZValue(2);bg.setZValue(1)
        if focus>=0:
            x,y,w,h=rect(boxes[focus]);self.factor(min(6,self.viewport().width()/(w+80),self.viewport().height()/(h+80)))
            self.centerOn(x+w/2,y+h/2)
        else:self.fit()
    def updateZoom(self):self.zoom.emit(f'{self.transform().m11()*100:.0f}%')
    def fit(self):
        self.auto=True;self.fitInView(self.sceneRect(),Qt.KeepAspectRatio);self.updateZoom()
    def factor(self,z):
        self.auto=False;self.resetTransform();z=max(.08,min(24,z));self.scale(z,z);self.updateZoom()
    def step(self,a):self.factor(self.transform().m11()*a)
    def wheelEvent(self,e):self.step(1.18 if e.angleDelta().y()>0 else 1/1.18)
    def resizeEvent(self,e):
        super().resizeEvent(e)
        if self.auto:self.fit()
def rect(b):return b['x_min'],b['y_min'],b['x_max']-b['x_min']+1,b['y_max']-b['y_min']+1

class Window(QMainWindow):
    command=Signal(str,object)
    def __init__(self):
        super().__init__()
        self.busy=False;self.connected='';self.current=None;self.boxes=[];self.selected=0
        self.phase='';self.paths=[];self.images=[];self.startTime=None;self.lastbytes=''
        self.setWindowTitle('PCB Inspection SoC  |  基于 FPGA SoC 软硬件协同的 PCB 缺陷检测系统')
        self.resize(1480,900);self.setMinimumSize(1030,610)
        root=QWidget();root.setObjectName('root');self.setCentralWidget(root);layout=box(root,pad=9,gap=8)
        top=panel(layout,h=True,pad=10,name='header')
        mark=label(' AOI ');mark.setStyleSheet('background:#216ddd;color:white;font:bold 17px Consolas;padding:6px')
        top.addWidget(mark);top.addWidget(label('基于 FPGA SoC 软硬件协同的 PCB 缺陷检测系统','title'))
        self.perf=btn('性能分析',self.performance)
        top.addWidget(self.perf)
        top.addStretch();self.badge=label();self.portState=label()
        self.conn=btn('连接设备',self.link,'primary')
        for w in [self.badge,label('   AC620   ','code'),self.portState,self.conn]:top.addWidget(w)
        body=box(h=True,gap=8);layout.addLayout(body,1)
        left=panel(body);left.setSpacing(5);left.parentWidget().setFixedWidth(228)
        section(left,'设备管理')
        self.port=QComboBox();self.port.setMinimumWidth(125);self.scanBtn=btn('刷新',self.scan)
        row(left,self.port,self.scanBtn);self.identity=label('等待连接','muted');left.addWidget(self.identity)
        section(left,'图像输入')
        self.pickers=[]
        for i,t in enumerate(['Golden  ·  标准图','Test  ·  待检图']):
            left.addWidget(label(t,'muted'));p=btn('',lambda _,n=i:self.pick(n));self.pickers.append(p);left.addWidget(p)
        self.sample=btn('载入演示样本',self.loadDemo);left.addWidget(self.sample)
        section(left,'检测参数')
        for k,v in [('算法','S5_64'),('残差 / 支持','> 32  /  ≥ 5'),('面积 / 短边','≥ 64  /  ≥ 6')]:
            row(left,label(k,'muted'),None,label(v,'code'))
        self.reuse=QCheckBox('安全复用 Golden');self.reuse.setChecked(True);left.addWidget(self.reuse)
        left.addStretch()
        self.go=btn('▶   开始实板检测',self.run,'primary');self.go.setMinimumHeight(29);left.addWidget(self.go)
        self.hist=btn('历史记录',self.history);self.exp=btn('导出结果',self.export)
        row(left,self.hist,self.exp)
        center=panel(body,1,pad=8)
        tabs=row(center);self.tabs=[]
        for i,t in enumerate(['Golden  标准图','Test  待检图','检测结果']):
            b=btn(t,lambda _,n=i:self.display(n));b.setCheckable(True);tabs.addWidget(b,1);self.tabs.append(b)
        self.view=View();center.addWidget(self.view,1)
        self.dim=label('','code');self.percent=label('','code');self.view.zoom.connect(self.percent.setText)
        row(center,self.dim,None,btn('−',lambda:self.view.step(.8)),self.percent,btn('＋',lambda:self.view.step(1.25)),btn('1:1',lambda:self.view.factor(1)),btn('适应',self.view.fit))
        right=panel(body);right.parentWidget().setFixedWidth(292)
        self.count=label('—','count');self.state=label('待检测')
        row(right,label('候选区域','section'),self.count,None,self.state)
        self.vals=[]
        section(right,'性能与校验')
        for i in range(8):
            k=label('','muted');v=label('—','code');self.vals.append((k,v));row(right,k,None,v)
        section(right,'候选列表')
        self.table=QTableWidget(0,4);self.table.setHorizontalHeaderLabels(['序号','X, Y','宽 × 高','面积'])
        self.table.verticalHeader().hide();self.table.verticalHeader().setDefaultSectionSize(24)
        self.table.horizontalHeader().setSectionResizeMode(QHeaderView.Stretch)
        self.table.horizontalHeader().setSectionResizeMode(0,QHeaderView.ResizeToContents)
        self.table.setSelectionBehavior(QAbstractItemView.SelectRows);self.table.setSelectionMode(QAbstractItemView.SingleSelection)
        self.table.setAlternatingRowColors(True);self.table.setShowGrid(False);self.table.setEditTriggers(QAbstractItemView.NoEditTriggers)
        self.table.cellClicked.connect(lambda i,j:self.display(2,i))
        right.addWidget(self.table,1);right.addWidget(label('点击定位  ·  编号不代表缺陷类型','muted'))
        foot=panel(layout,pad=8)
        self.stage=label();self.stage.setSizePolicy(QSizePolicy.Ignored,QSizePolicy.Preferred);self.volume=label('','code');self.elapsed=label('','code')
        row(foot,self.stage,self.volume,self.elapsed).setStretch(0,1)
        self.bar=QProgressBar();self.bar.setTextVisible(False);foot.addWidget(self.bar)
        self.logs=QPlainTextEdit();self.logs.setReadOnly(True);self.logs.setMaximumBlockCount(120);self.logs.setFixedHeight(48);foot.addWidget(self.logs)
        self.thread=QThread(self);self.device=E.Device();self.device.moveToThread(self.thread)
        self.command.connect(self.device.action);self.device.done.connect(self.finish);self.device.progress.connect(self.progress)
        self.thread.finished.connect(self.device.close);self.thread.start()
        self.timer=QTimer(self);self.timer.timeout.connect(self.tick);self.timer.start(200)
        self.scan()
        if all(p.is_file() for p in E.DEMO):
            self.loadDemo()
        else:
            self.paths=[None,None]
            for p,t in zip(self.pickers,['选择 Golden','选择 Test']):p.setText(t)
            self.clear()
        self.controls()
    def log(self,t):self.logs.appendPlainText(time.strftime('%H:%M:%S')+'    '+t)
    def scan(self):
        self.port.clear();self.port.addItems([p.device for p in E.ports()])
        if not self.port.count():self.port.setPlaceholderText('未发现 CH340')
    def controls(self):
        for w in [*self.pickers,self.go,self.hist,self.sample,self.reuse]:w.setEnabled(not self.busy)
        self.port.setEnabled(not self.busy and not self.connected);self.scanBtn.setEnabled(self.port.isEnabled())
        self.conn.setEnabled(not self.busy);self.conn.setText('断开连接' if self.connected else '连接设备')
        status(self.portState,self.connected+' 在线' if self.connected else '未连接','#51d6a2' if self.connected else '#a6b4c9')
        self.identity.setText(f'S501   /   {E.BAUD} bps   /   8N1' if self.connected else 'CH340  ·  等待连接')
        self.perf.setEnabled(not self.busy)
        self.exp.setEnabled(bool(self.current) and not self.busy)
        self.tabs[2].setEnabled(bool(self.current))
    def warn(self,t):
        status(self.stage,t[:80],'#ff797c');self.stage.setToolTip(t);self.log(t)
    def setImages(self,paths):
        images=[pix(p) for p in paths]
        self.paths=list(paths);self.images=images
        for p,b in zip(paths,self.pickers):
            b.setToolTip(str(p));b.setText(b.fontMetrics().elidedText(p.name,Qt.ElideMiddle,170))
    def loadDemo(self):
        try:self.setImages(E.demo());self.clear();self.log('已加载 00041000  ·  仅预览，未启动检测')
        except Exception as e:self.warn(str(e))
    def pick(self,i):
        p=QFileDialog.getOpenFileName(self,'选择图像','','图像 (*.jpg *.jpeg *.png *.bmp *.tif *.tiff)')[0]
        if p:
            paths=self.paths.copy();paths[i]=Path(p)
            if not all(paths):
                self.paths=paths;self.pickers[i].setText(Path(p).name);return
            try:self.setImages(paths);self.clear();self.display(i)
            except Exception as e:self.warn(str(e))
    def clear(self):
        self.current=None;self.boxes=[];self.table.setRowCount(0);self.count.setText('—')
        status(self.badge,'●  实板模式','#65b2ff');status(self.state,'待检测','#9db2c8')
        status(self.stage,'就绪  ·  等待启动','#b4c4d7');self.bar.setValue(0);self.elapsed.clear();self.volume.clear()
        for (k,v),name in zip(self.vals,['Golden 上传','Test 上传','固件检测任务','纯 FPGA 运算','端到端','串口重传','报告 CRC32','ACK / 任务锁']):
            k.setText(name);v.setText('—')
        self.display(1);self.controls()
    def display(self,n,focus=-1):
        if not self.images:return
        self.selected=n
        for i,b in enumerate(self.tabs):b.setChecked(i==n)
        p=self.images[min(n,1)];self.dim.setText(f'{p.width()} × {p.height()}  ·  Gray8')
        self.view.showImage(p,self.boxes if n==2 else [],focus)
    def send(self,op,arg):
        if self.busy:return
        self.busy=True;self.controls();self.command.emit(op,arg)
    def link(self):
        if self.busy:return
        if self.connected:self.send('disconnect',None)
        elif self.port.currentText():self.log('核对设备身份…');self.send('connect',self.port.currentText())
        else:self.warn('未发现 CH340，请连接 USB-UART 后刷新')
    def run(self):
        if self.busy:return
        if not self.connected:return self.warn('请先连接 AC620 设备')
        if not self.paths or not all(p and p.is_file() for p in self.paths):return self.warn('输入图像不存在')
        if self.images[0].size()!=self.images[1].size():return self.warn('Golden 与 Test 尺寸必须相同')
        if self.current and self.badge.text().startswith('历史'):
            if QMessageBox.question(self,'切换到实板','使用此历史记录的两幅原图发起新的实板检测？')!=QMessageBox.Yes:return
        self.clear();self.startTime=time.monotonic();self.phase='';self.lastbytes=''
        status(self.state,'检测中','#6fbaff');self.progress('协商设备能力',0,0)
        self.send('run',(self.paths.copy(),self.reuse.isChecked()))
    def tick(self):
        if self.startTime is not None:self.elapsed.setText(f'    {time.monotonic()-self.startTime:.1f} s')
    def progress(self,t,n,total):
        if self.phase!=t:
            self.phase=t;self.log(t);status(self.stage,t,'#6db8ff')
        if total:
            self.lastbytes=f'{n:,} / {total:,} B    {n/total:.1%}'
            self.bar.setValue(int(n*100/total))
        self.volume.setText(self.lastbytes if total else '')
    def finish(self,op,arg):
        self.busy=False;self.startTime=None
        if op=='error':
            self.connected='';self.warn('操作失败 · '+arg)
            if not self.current:status(self.state,'异常','#ff7676')
        elif op=='run':self.openResult(arg,False)
        else:
            self.connected=arg or '';self.log('S501 身份通过，串口已连接' if arg else '串口已断开')
        self.controls()
    def openResult(self,d,hist=True):
        try:
            r,s,a,paths=E.result(d);self.setImages(paths)
            self.current=d;self.boxes=r['defects'];self.count.setText(str(len(self.boxes)))
            status(self.badge,'历史回放  ·  非实时' if hist else '●  实板结果','#ffc666' if hist else '#51d6a2')
            status(self.state,'检测成功')
            self.table.clearSelection();self.table.setRowCount(len(self.boxes))
            for i,b in enumerate(self.boxes):
                x,y,w,h=rect(b)
                for j,v in enumerate([f'{i+1:02}',f'{x}, {y}',f'{w} × {h}',str(b['area'])]):
                    it=QTableWidgetItem(v);it.setTextAlignment(Qt.AlignCenter);self.table.setItem(i,j,it)
            for (k,v),(a1,b1) in zip(self.vals,E.metrics(s,a)):k.setText(a1);v.setText(b1)
            self.display(2);self.controls();self.bar.setValue(100)
            self.elapsed.setText('');self.volume.setText('TASK  '+str(s['task_id']))
            status(self.stage,('历史记录  ·  ' if hist else '实板完成  ·  ')+d.name,'#ffc666' if hist else '#51d6a2')
            self.log(self.stage.text()+'    报告 CRC 校验通过    ACK 已确认    任务锁已释放')
        except Exception as e:self.warn('记录读取失败 · '+str(e))
    def performance(self):
        try:
            from performance import Performance
            Performance(self).exec()
        except Exception as e:
            self.warn('性能记录读取失败 · '+str(e))
    def history(self):
        dirs=[p.parent for p in sorted(E.RUNS.glob('*/summary.json'),reverse=True)]
        if not dirs:return self.warn('暂无本地检测记录')
        names=[p.name for p in dirs];n,ok=QInputDialog.getItem(self,'历史记录 · 非实时','选择本地记录',names,0,False)
        if ok:self.openResult(dirs[names.index(n)])
    def export(self):
        p=QFileDialog.getExistingDirectory(self,'选择导出位置')
        if p:
            try:self.log('导出成功  '+str(E.export(self.current,Path(p))))
            except Exception as e:self.warn(str(e))
    def closeEvent(self,e):
        if self.busy:self.log('事务进行中，请等待完成后退出');e.ignore();return
        self.thread.quit();self.thread.wait();e.accept()

if __name__=='__main__':
    if sys.platform == 'win32':
        import ctypes
        ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID('AC620.PCBInspectionSoC.AOI')
    app=QApplication(sys.argv);app.setStyle('Fusion');app.setStyleSheet(STYLE)
    app.setWindowIcon(QIcon(str(Path(__file__).resolve().parent / 'assets' / 'pcb-aoi.ico')))
    win=Window();win.showMaximized();sys.exit(app.exec())

