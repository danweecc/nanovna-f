"""HW3.2 linked ARM tests. Pass ELF and a disposable FAT16 fixture.
The disk is read into memory only. Simulate the HW3.2 clock registers.
"""
from flash_fixture import fw, disk, rows, base, struct, hook

cpu=fw.cpu
RTC,BKP,PWR,BDCR,IDR=0x40002800,0x40006c00,0x40007000,0x40021020,0x40011008
for p in (PWR,IDR):
    cpu.mem_map(p&~4095,4096)

def put(addr,v):
    cpu.mem_write(addr,struct.pack('<I',v))

def get(addr):
    return int.from_bytes(fw.read(addr,4),'little')

def cli(name,*args):
    rows.clear()
    for i,arg in enumerate(args):
        p=base+64+32*i
        cpu.mem_write(p,arg.encode()+b'\0')
        put(base+4*i,p)
    fw.call('cmd_'+name,0,len(args),base)
    return '\n'.join(rows)

def clock(*args):
    return cli('time',*args)

def counter(t):
    put(RTC+24,t>>16)
    put(RTC+28,t&65535)

info=cli('development_info')
readonly='target=HW3.2 rtc=read' in info
assert readonly or 'target=HW3.2 rtc=write' in info,info
put(BKP+4,0)
assert clock()=='UNSET'
if not readonly:assert fw.call('get_fattime')==0
put(BDCR,0x8103)
put(RTC+4,0x28)
for i,n in enumerate([0x32f2,24,2,28],1):
    put(BKP+4*i,n)
counter(86400+3661)
assert clock()=='20240229 010101',clock()
assert get(BKP+16)==28 and get(RTC+24)==1
counter(172800)
assert clock()=='20240301 000000'
put(BKP+12,12)
put(BKP+16,31)
counter(86400)
assert clock()=='20250101 000000'
for args in [('20230229','110000'),('20250001','120000'),('21000101','110000'),
             ('20260101','240000'),('20260101','006000'),('20260101','000060'),
             ('20260101','1200'),('2026010x','123456'),('20260101',)]:
    assert clock(*args)=='ERR time',args
assert clock()=='20250101 000000'
# Encoder detents in either direction, with contact bounce.
for mode,expected in [(0,(0x10,0x20)), (1,(0x20,0x10))]:
    fw.set_field('ui_mode',0,'B',mode)
    for phases in ((2,3,2,0,1,3),(1,0,2,3)):
        for phase in phases:
            put(IDR,((phase&1)<<7)|((phase&2)<<8))
            fw.call('HAL_GPIO_EXTI_Callback',128)
    assert tuple(fw.call('btn_check') for _ in range(3))==expected+(0,)
fw.set_field('ui_mode',0,'B',0)
print('Passed target, unset, leap day, rollover, invalid dates and encoder.')
if readonly:
    assert clock('20261213','135759')=='ERR time'
    assert clock()=='20250101 000000'
    print('Read-only clock unchanged.')
    raise SystemExit
put(BDCR,0x8203)
assert clock('20261213','135759')=='ERR time'
assert get(BDCR)==0x8203
put(BDCR,0x8103)
assert clock('20261213','135759')=='20261213 135759'
assert get(PWR)&256==0
assert [get(BKP+4*i) for i in range(1,5)]==[0x32f2,26,12,13]
stamp=((2026-1980)<<25)|(12<<21)|(13<<16)|(13<<11)|(57<<5)|29
assert fw.call('get_fattime')==stamp
for mode,ext in [(0,b'S1P'),(2,b'CSV')]:
    fw.set_field('instrument_mode',0,'B',mode)
    assert fw.call('antenna_set_grid',50000,1000000000,101)
    cpu.mem_write(fw.address('live'),struct.pack('<IIHH',50000,1000000000,101,0)+struct.pack('<ee',.5,-.25)*101)
    path=fw.read(fw.call('trace_save',instruction_limit=30000000),15)
    assert path.startswith(b'FILE/'),path
    off=disk.index(path[5:11]+b'  '+ext)
    assert struct.unpack_from('<I',disk,off+22)[0]==stamp
print('USB clock set and actual S1P and CSV FAT directory timestamps passed.')

# Navigate into the real clock editor and feed its decimal keys.
hook('draw_menu',lambda:0)
for addr in (0x60000000,0x60020000):cpu.mem_map(addr,4096)
fw.set_field('ui_mode',0,'B',1)
fw.set_field('menu_current_level',0,'B',0)
put(fw.address('menu_stack'),fw.address('menu_system'))
fw.call('clock_action',1)
assert get(fw.address('clock_edit'))==20261213
for mode,value in [(18,'20280229'),(19,'080705')]:
    fw.set_field('ui_mode',0,'B',1)
    fw.call('ui_mode_keypad',mode,instruction_limit=6000000)
    for digit in value:fw.call('keypad_click',int(digit)+1)
    fw.call('keypad_click',11)
assert clock()=='20261213 135759'
fw.call('clock_action',2)
assert clock()=='20280229 080705',clock()
print('Front-panel date and time keypad and explicit SET CLOCK passed.')
