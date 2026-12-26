"""Independent build runner: no programmer/JTAG/serial actions."""
import sys
sys.dont_write_bytecode=True
import os,subprocess,json,datetime,argparse
from pathlib import Path
R=Path(__file__).resolve().parents[1];H=R/'hardware/quartus/s5';S=R/'software/nios2/s5'
Q=Path(os.environ['ALTERA_13'])/'quartus'
def cyg(p):return '/cygdrive/'+p.drive[0].lower()+p.as_posix()[2:]
EDS=Q.parent/'nios2eds'
def run(name,args,cwd,timeout=1500):
    assert Path(cwd).resolve().is_relative_to(R)
    folder=R/'logs';folder.mkdir(exist_ok=True);stamp=datetime.datetime.now().strftime('%Y%m%d_%H%M%S_%f');log=folder/(stamp+'_'+name+'.log')
    env=dict(os.environ);comspec=next((v for k,v in env.items() if k.lower()=='comspec'),'cmd.exe');env={k:v for k,v in env.items() if k.lower()!='comspec'};env['COMSPEC']=comspec
    env['PATH']=os.pathsep.join(map(str,[Q/'bin',Q/'bin/cygwin/bin',EDS/'bin',EDS/'sdk2/bin',EDS/'bin/gnu/H-i686-mingw32/bin']))+os.pathsep+env.get('PATH','')
    env.update(PYTHONDONTWRITEBYTECODE='1',SHELLOPTS='igncr',SOPC_KIT_NIOS2=cyg(EDS),QUARTUS_ROOTDIR=cyg(Q),TEMP=str(R/'runtime/tmp'),TMP=str(R/'runtime/tmp'))
    record=dict(name=name,args=list(map(str,args)),cwd=str(cwd),log=str(log),board_access=False)
    print(json.dumps(record),flush=True)
    with log.open('x',encoding='utf-8') as f:
        f.write(json.dumps(record)+'\n');f.flush()
        try:record['exit_code']=subprocess.run(record['args'],cwd=cwd,env=env,stdout=f,stderr=subprocess.STDOUT,timeout=timeout).returncode
        except Exception as e:record.update(exit_code=-1,error=str(e));f.write(str(e))
    with (folder/'commands.jsonl').open('a',encoding='utf-8') as f:f.write(json.dumps(record)+'\n')
    print(json.dumps(record),flush=True)
    if record['exit_code']:raise SystemExit(record['exit_code'])
    return log
def boot_image():
    import struct
    elf=S/'app/s5.elf'
    target=H/'qsys/generated/synthesis/submodules/stage_06_report_soc_ram.hex'
    tmp=R/'runtime/tmp/boot.hex'
    raw=elf.read_bytes()
    def check(ok):
        if not ok: raise ValueError('Invalid boot image or stack')
    check(raw[:6]==b'\x7fELF\x01\x01')
    entry,ph=struct.unpack_from('<II',raw,24)
    size,count=struct.unpack_from('<HH',raw,42)
    expected=bytearray(32768)
    end=0
    starts=[]
    for i in range(count):
        kind,off,v,a,n,m=struct.unpack_from('<6I',raw,ph+i*size)
        if kind!=1 or not n: continue
        check(v==a and end<=a and n<=m and a+m<=0x6c00 and off+n<=len(raw))
        expected[a:a+n]=raw[off:off+n]
        starts.append(a)
        end=a+m
    check(starts[:2]==[0,32] and entry==0x17c and all(any(expected[a:a+4]) for a in (0,32,entry)))
    run('elf2hex',[Q/'bin64/jre64/bin/java.exe','-jar',EDS/'bin/elf2hex.jar',
        '--input='+str(elf),'--output='+str(tmp),'--base=0','--end=0x7fff',
        '--width=32','--record=4','--little-endian-mem'],H)
    data=bytearray()
    eof=False
    for line in tmp.read_text().splitlines():
        b=bytes.fromhex(line[1:])
        check(not eof and line.startswith(':') and len(b)==5+b[0] and sum(b)%256==0)
        if b[3]==2: check(b[4:-1]==bytes(2))
        elif b[3]==1: eof=True
        else:
            check(b[3]==0 and int.from_bytes(b[1:3],'big')*4==len(data) and b[0]==4)
            for j in range(4,4+b[0],4): data.extend(b[j:j+4][::-1])
    check(eof and data==expected)
    print('ELF/HEX PASS',len(data),'stack',0x7c00-end,'reset',data[:12].hex(),'exception',data[32:44].hex())
    target.write_bytes(tmp.read_bytes())

if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('step',choices=['hardware','bsp','app']);a=a.parse_args()
    (R/'runtime/tmp').mkdir(parents=True,exist_ok=True)
    if a.step=='hardware':
        run('app',[Q/'bin/cygwin/bin/bash.exe','--noprofile','--norc','-o','igncr','-c','make -j2 all'],S/'app')
        boot_image()
        run('quartus_compile',[Q/'bin64/quartus_sh.exe','--flow','compile','s5'],H)
    else:run(a.step,[Q/'bin/cygwin/bin/bash.exe','--noprofile','--norc','-o','igncr','-c','make -j2 all'],S/('bsp' if a.step=='bsp' else 'app'))
