"""Run the front-panel wizard against simulated SPI and synthetic or recorded S11.
Arguments: firmware.elf blank_volume.img [directory with open/short/load.npy]
"""
from flash_fixture import fw, disk, writes, sys, Path, struct, hook, reg, UC_ARM_REG_R0, UC_ARM_REG_R3
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_SP
import master_cal
import numpy as np

points = master_cal.grid()
if len(sys.argv)>3:
    samples = []
    for standard in ('open','short','load'):
        rows=np.load(Path(sys.argv[3])/(standard+'.npy'))
        data={int(hz):complex(x,y) for hz,x,y in reversed(rows)}
        samples.append([data[f] for f in points])
else:
    samples=[[z+0.015j*(f/2.7e9) for f in points] for z in (.63,-.84,.002)]
expected=master_cal.encode(points,*samples)
old=master_cal.encode(points,*[[z]*len(points) for z in (.67,-.81,.01)])
if len(sys.argv)==3:
    old=None
for fat in (2,129) if old else ():
    for i in range(69):
        struct.pack_into('<H',disk,512*fat+2*(3+i),4+i if i<68 else 65535)
directory=288*512
ptr=directory+64
if old:
    disk[ptr:ptr+12]=b'MASTER  CAL '
    struct.pack_into('<HI',disk,ptr+26,3,len(old))
    disk[289*512:289*512+len(old)]=old

def file(name):
    for p in range(directory+64,directory+512,32):
        if disk[p:p+11]==name:
            cluster,size=struct.unpack_from('<HI',disk,p+26)
            data=bytearray()
            while 2<=cluster<65528:
                start=(286+cluster)*512
                data.extend(disk[start:start+512])
                cluster=struct.unpack_from('<H',disk,1024+2*cluster)[0]
                assert len(data)<size+512
            assert len(data)>=size
            return data[:size]

def point():
    hz=reg(UC_ARM_REG_R0)
    i=len(grid)-3
    assert struct.unpack("<I",fw.read(reg(UC_ARM_REG_SP)+8,4))[0]==int(i>=0)
    if i<0:
        assert hz==1000000
        z=samples[standard][points.index(hz)]
    else:
        assert points[i]==hz,(i,hz)
        z=samples[standard][i]
    if stop=='disconnect' and i>=0 and hz==1000000:
        z=0j
    grid.append(hz)
    fw.cpu.mem_write(reg(UC_ARM_REG_R3),struct.pack('<ff',z.real,z.imag))
    if i==stop:
        fw.set_field('press_queue',0,'H',256)
        fw.set_field('press_write',0,'B',1)
    return 0

hook('acquire_point',point)
for name in ('draw_menu','nt35510_fill','nt35510_bulk','menu_text_at','si5351_enable_output'):
    hook(name,lambda:0)
fw.cpu.hook_del(fw.dispatch_handle)
for addr in fw.hooks:
    fw.cpu.hook_add(UC_HOOK_CODE,fw.dispatch,begin=addr,end=addr)
def call(name,*args):
    return fw.call(name,*args,instruction_limit=180000000)
def field(name):
    return int.from_bytes(fw.read_symbol(name),'little')

call('update_frequencies')
assert bool(call('master_load'))==bool(old)
before=fw.read_symbol('current_props')
fw.set_field('ui_mode',0,'B',1)
fw.set_field('menu_stack',0,'<I',fw.address('menu_cal'))
call('menu_calop_cb',6)
assert field('creating_master')
for standard,stop,step in [(1,None,0),(0,'disconnect',0),(0,None,1),(1,None,2),(2,120,2),(2,None,3)]:
    grid=[]
    call('menu_capture_standard',0)
    print('standard',standard,'readings',len(grid),'writes',len(writes),'step',field('cal_step'),flush=True)
    assert len(grid)==(4+points.index(1000000) if stop=='disconnect' else 3 if not step else 124 if stop else 2207)
    if step<3:
        assert field('cal_step')==step
        assert file(b'MASTER  CAL')==old
        assert fw.read_symbol('current_props')==before
assert field('cal_auto_interpolate')==2 and field('cal_source')==8
assert not field('menu_current_level')
assert not any(file(n) for n in (b'MCAL1   TMP',b'MCAL2   TMP',b'MCAL    BAK'))
saved=fw.read_symbol('current_props')
assert call('master_load')
assert saved==fw.read_symbol('current_props')
actual=file(b'MASTER  CAL')
assert len(actual)==len(expected) and actual[:12]==expected[:12]
diff=0
for a,b in zip(struct.iter_unpack('<I6e',actual[16:]),struct.iter_unpack('<I6e',expected[16:])):
    assert a[0]==b[0]
    diff=max(diff,max(abs(x-y) for x,y in zip(a[1:],b[1:])))
assert diff<.002,diff
print('Master wizard, mismatch, middle button, retry, replacement and reload passed. Max coefficient delta',diff)
# Abandon a new draft from the second screen and preserve the verified master.
call('menu_calop_cb',6)
standard,stop,grid=0,None,[]
call('menu_capture_standard',0)
assert field('cal_step')==1 and file(b'MCAL1   TMP')
call('menu_invoke',1)
assert not file(b'MCAL1   TMP') and file(b'MASTER  CAL')==actual
print('Back removed the draft and preserved the previous master.')
