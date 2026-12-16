"""Check automatic calibration with the linked ARM code and simulated flash."""
import struct
import sys
from test_storage import Firmware, FIRST_SLOT, SLOT_SIZE, COEFFICIENTS
from unicorn import UC_HOOK_CODE

def boot(old=None):
    global fw
    fw = Firmware(sys.argv[1])
    if old:
        fw.cpu.mem_write(0x0806f000, old.read(0x0806f000,0x11000))
    for name,fn in [('draw_menu',lambda:0),('trace_mount',lambda:3),('trace_unmount',lambda:0),
                    ('HAL_GetTick',lambda:2000),('si5351_enable_output',lambda:0)]:
        fw.hooks[fw.address(name)&~1]=fn
    for name in ('menu_text_at','nt35510_bulk'):
        fw.hooks[fw.address(name)&~1]=lambda:0
    for a in (0x60000000,0x60020000):
        fw.cpu.mem_map(a,4096)
    fw.cpu.hook_del(fw.dispatch_handle)
    for addr in fw.hooks:
        fw.cpu.hook_add(UC_HOOK_CODE,fw.dispatch,begin=addr,end=addr)
    call('update_frequencies')
    call('session_restore')

def call(fn,*args):
    return fw.call(fn,*args,instruction_limit=16000000)

def byte(name):
    return fw.read_symbol(name)[0]

def status():
    return struct.unpack_from('<H',fw.read_symbol('current_props'),14)[0]

def location(n,k,i):
    if n>101:
        p=fw.address('tracking') if k==2 else fw.address('current_props')+COEFFICIENTS+2004*k
        return p+4*i,'<ee'
    return fw.address('current_props')+COEFFICIENTS+8*(101*k+i),'<ff'

def coeff(n,k,i):
    p,fmt=location(n,k,i)
    return complex(*struct.unpack(fmt,fw.read(p,struct.calcsize(fmt))))

def model(slot,k,t):
    return complex(slot+1+k/8+t/4,-k/4-t/8)

def save(slot,lo,hi,n,flags,invalid=False):
    fw.set_field('instrument_mode',0,'B',0)
    fw.set_field('cal_auto_interpolate',0,'B',0)
    assert call('antenna_set_grid',lo,hi,n)
    for k in range(3 if n>101 else 5):
        for i in range(n):
            p,fmt=location(n,k,i)
            v=model(slot,k,i/(n-1))
            fw.cpu.mem_write(p,struct.pack(fmt,float('nan') if invalid and not k else v.real,v.imag))
    fw.set_field('current_props',14,'<H',flags)
    assert call('caldata_save',slot)==0
    fw.set_field('cal_auto_interpolate',0,'B',1)

def check(lo,hi,n,slot,exact=False,mode=0):
    fw.set_field('instrument_mode',0,'B',mode)
    before=fw.read(FIRST_SLOT,7*SLOT_SIZE)
    assert call('antenna_set_grid',lo,hi,n)
    assert fw.read(FIRST_SLOT,7*SLOT_SIZE)==before
    assert call('antenna_points')==n
    assert call('antenna_frequency',0)==lo and call('antenna_frequency',n-1)==hi
    assert byte('cal_source')==slot+1,(lo,hi,n,slot,byte('cal_source'),hex(status()))
    call('antenna_draw')
    caption='UNCAL' if slot<0 else f'CAL {slot}'+('' if exact else ' INT')
    color=0xf986 if slot<0 else 0x67d2 if exact else 0xfe8a
    assert any(x==456 and c==color and s.rstrip(bytes(1))==caption.encode()
               for x,y,c,large,s in fw.chart_labels()), caption
    if slot<0:
        assert status()==0
        return
    assert status()&256 and bool(status()&512)!=exact
    low,high=limits[slot]
    for i in (0,1,n//2,n-1):
        t=(call('antenna_frequency',i)-low)/(high-low)
        for k in range(5 if mode==2 else 3):
            assert abs(coeff(n,k,i)-model(slot,k,t))<.005,(slot,n,k,i,coeff(n,k,i))

boot()
sol=0x161|(7<<10)
full=0x1f1|(31<<10)
limits=[(10000,2700000000),(1000000,30000000),(14000000,14350000),
        (14000000,14350000),(1000000,30000000),(14000000,14350000),(14000000,14350000)]
check(*limits[1],501,-1)
for i,(n,flags) in enumerate([(501,sol),(501,sol),(101,sol),(501,sol),
                              (101,full),(51,sol|512),(51,sol)]):
    save(i,*limits[i],n,flags,i==6)
assert call("antenna_fix_marker",6,14175001)
fw.set_field("antenna_tags_hidden",0,"B",1)
check(*limits[2],101,2,True)  # exact beats finer
assert byte("antenna_tags_hidden")
assert struct.unpack("<BHI",fw.read(call("antenna_marker_bank")+42,7))[2]==14175001
check(*limits[2],501,3,True,1)
assert struct.unpack("<BHI",fw.read(call("antenna_marker_bank")+42,7))[2]==14175001
check(*limits[2],51,3)        # ignore NaN and interpolated copies
check(7000000,7300000,101,1)
check(50000000,2000000000,501,0)
check(14000000,14350001,201,1)
check(*limits[1],101,4,True,2)
check(14000000,14350000,51,4,False,2)
check(999999,14350000,51,-1,False,2)
print("Passed ranking, coverage, finite terms, complex interpolation and S21 eligibility.")
save(3,*limits[3],501,0x107)  # incomplete
check(14100000,14200000,501,2)
check(*limits[2],101,2,True)
call('session_poll',1)
boot(fw)
assert byte('cal_source')==3 and byte('cal_auto_interpolate')==1 and status()==sol
call('select_cal_source',0)
assert not byte('cal_auto_interpolate')
check(14100000,14200000,501,-1)
call('session_poll',1)
boot(fw)
assert not byte('cal_auto_interpolate') and not byte('cal_source')
assert call('caldata_recall',1)==0
call('update_frequencies')
assert call('antenna_points')==501 and status()==sol and byte('cal_source')==2
call('select_cal_source',1)
check(*limits[2],101,2,True)
call('menu_measurement_cb',2)
assert byte('cal_source')==5 and status()&512
call('menu_measurement_cb',0)
assert byte('cal_source')==3 and status()==sol
p=FIRST_SLOT+2*SLOT_SIZE+COEFFICIENTS
fw.cpu.mem_write(p,bytes([fw.read(p,1)[0]^1]))
check(*limits[2],101,1)
limits[0]=limits[1]
save(0,*limits[0],501,sol)
check(7100000,7200000,101,0)  # tie, prefer lower slot
call("session_poll",1)
boot(fw)
assert byte("cal_source")==1 and status()&512
print("Passed cross-format selection, incomplete and damaged slots, manual recall, modes and reboot.")
