"""Pass a writable ELF, blank_volume.py image and a generated master file."""
from flash_fixture import fw, disk, writes, sys, Path, struct, hook
from unicorn import UC_HOOK_CODE
import numpy as np
payload=Path(sys.argv[3]).read_bytes()
count=(len(payload)+511)//512
for fat in (2,129):
 for i in range(count):struct.pack_into('<H',disk,512*fat+2*(3+i),4+i if i+1<count else 65535)
ptr=288*512+64
disk[ptr:ptr+12]=b'MASTER  CAL '
struct.pack_into('<HI',disk,ptr+26,3,len(payload))
disk[289*512:289*512+len(payload)]=payload
hook('draw_menu',lambda:0)
hook('nt35510_bulk',lambda:0)
hook('menu_text_at',lambda:0)
hook('si5351_enable_output',lambda:0)
fw.cpu.hook_del(fw.dispatch_handle)
for addr in fw.hooks:fw.cpu.hook_add(UC_HOOK_CODE,fw.dispatch,begin=addr,end=addr)
for addr in (0x60000000,0x60020000):fw.cpu.mem_map(addr,4096)
def call(name,*args):
    return fw.call(name,*args,instruction_limit=80000000)
def select(item):
    fw.set_field('ui_mode',0,'B',1)
    fw.cpu.mem_write(fw.address('menu_stack'),struct.pack('<II',fw.address('menu_cal'),fw.address('cal_sources')))
    fw.set_field('menu_current_level',0,'B',1)
    call('select_cal_source',item)
    fw.set_field('ui_mode',0,'B',0)
def byte(k):return fw.read_symbol(k)[0]
def status():return struct.unpack_from('<H',fw.read_symbol('current_props'),14)[0]
def check():
    assert byte('cal_auto_interpolate')==2 and byte('cal_source')==8 and status()==0x1f61,hex(status())
call('update_frequencies')
call('session_restore')
assert byte('cal_auto_interpolate')==1
select(2)
check()
from test_storage import COEFFICIENTS
t=np.frombuffer(payload[16:],dtype=[('hz','<u4'),('v','<f2',(3,2))])
t=t.copy(); jump=t['hz']&1; t['hz'] &= np.uint32(0xfffffffe)
for lo,hi,n in [(279999000,280001000,101),(10000,2700000000,501),(14000000,14350000,101),(430000000,440000000,501)]:
 assert call('antenna_set_grid',lo,hi,n)
 check()
 for i in range(n):
  hz=fw.call('antenna_frequency',i)&0xffffffff
  pos=np.searchsorted(t["hz"],hz)
  if jump[pos]:hz=t["hz"][pos]
  for k in range(3):
   if n>101:
    p=fw.address('tracking') if k==2 else fw.address('current_props')+COEFFICIENTS+2004*k
    v=struct.unpack('<ee',fw.read(p+4*i,4))
   else:v=struct.unpack('<ff',fw.read(fw.address('current_props')+COEFFICIENTS+8*(101*k+i),8))
   for j in range(2):assert abs(v[j]-np.interp(hz,t['hz'],t['v'][:,k,j]))<0.001,(i,k,j,v)
 print('Verified',lo,hi,n,flush=True)
assert not writes
call('antenna_draw')
assert any(449<=x and x+80<=534 and s.rstrip(bytes(1))==b'CAL MASTER' for x,y,c,large,s in fw.chart_labels())
call('session_poll',1)
assert byte('session_generation')
fw.set_field('cal_auto_interpolate',0,'B',0)
fw.set_field('cal_source',0,'B',0)
fw.set_field('session_generation',0,'I',0)
call('session_restore')
check()
call('menu_measurement_cb',1)
check()
call('menu_measurement_cb',2)
assert byte('cal_source')==0 and status()==0
assert not call('master_load')
call('menu_measurement_cb',0)
check()
select(0)
assert not byte('cal_auto_interpolate')
before=fw.read_symbol('current_props')
disk[289*512+len(payload)-4]^=1
select(2)
assert not byte('cal_auto_interpolate') and fw.read_symbol('current_props')==before
assert any(fw.read_symbol('cal_feedback'))
fw.set_field('cal_auto_interpolate',0,'B',2)
assert call('antenna_set_grid',10000,100000000,101)
assert not status() and not byte('cal_source')
disk[289*512+len(payload)-4]^=1
call('cal_grid_changed')
check()
disk[ptr]=229
fw.set_field('session_generation',0,'I',0)
call('session_restore')
assert byte('cal_auto_interpolate')==2 and not status() and not byte('cal_source')
select(1)
assert byte('cal_auto_interpolate')==1
print('Menu, labels, reboot, modes, corruption, missing file and slot selection passed.')
