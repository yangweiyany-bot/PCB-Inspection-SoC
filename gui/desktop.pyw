"""Console-free entry. Keep diagnostic output in the GUI directory."""
import os, sys, runpy, faulthandler, traceback, ctypes
from pathlib import Path
from datetime import datetime

root = Path(__file__).resolve().parent
try:
    os.chdir(root)
    logdir = root / 'logs'
    logdir.mkdir(exist_ok=True)
    log = (logdir / 'desktop.log').open('a', encoding='utf-8', buffering=1)
    sys.stdout = sys.stderr = log
    faulthandler.enable(log)
    print(datetime.now().isoformat(timespec='seconds'), 'start', os.getpid(), sys.executable)
    runpy.run_path(str(root / 'app.py'), run_name='__main__')
except SystemExit as e:
    print(datetime.now().isoformat(timespec='seconds'), 'exit', e.code)
    raise
except Exception:
    traceback.print_exc()
    ctypes.windll.user32.MessageBoxW(None, '启动失败，请检查日志及 Python 环境。\n' + str(root / 'logs/desktop.log'), 'PCB 缺陷检测系统', 16)
    sys.exit(1)

