"""Run LCR utility with a simulated one-port fixture and real ARM UI callbacks."""
import math
import struct
import sys
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP

fw=Firmware(sys.argv[1])
def hook(name, callback):
    fw.hooks[fw.address(name)&~1]=callback
def stub():
    return 0
def word(name):
    return int.from_bytes(fw.read_symbol(name),'little')
def pack(z):
    return struct.pack('<ff',z.real,z.imag)
def gamma(z):
    return (z-50)/(z+50)
def cache():
    return [fw.read_symbol('meter_cache')[i:i+28].split(b'\0')[0].decode() for i in range(0,140,28)]
def distorted(g):
    # A non-ideal tracking gain, directivity and source match.
    return .02+.01j+1.2*g/(1+.12*g)
now=10000
calls=[]
source=lambda hz:gamma(2+1j*math.tau*hz*10e-6)
def acquire():
    hz=fw.cpu.reg_read(UC_ARM_REG_R0)
    assert not fw.cpu.reg_read(UC_ARM_REG_R2)
    assert fw.read(fw.cpu.reg_read(UC_ARM_REG_SP),4)==bytes(4)
    calls.append(hz)
    fw.cpu.mem_write(fw.cpu.reg_read(UC_ARM_REG_R3),pack(source(hz)))
    return 0
hook('acquire_point',acquire)
hook('HAL_GetTick',lambda: now)
for k in ('nt35510_fill','meter_digit','menu_text','menu_text_at','draw_menu_button','osDelay',
          'si5351_enable_output','HAL_GPIO_WritePin'):
    hook(k,stub)
def poll():
    global now
    now+=210
    fw.call('lcr_poll',instruction_limit=10_000_000)
def press(row):
    fw.call('menu_invoke',row,instruction_limit=10_000_000)
assert fw.call('antenna_set_grid',100_000,10_100_000,501)
state=fw.read_symbol('current_props')
fw.set_field('ui_mode',0,'B',1)
fw.set_field('menu_stack',0,'<I',fw.address('menu_utilities'))
press(2)
assert fw.call('lcr_open')
poll()
assert calls==[1_000_000]*4
v=cache()
print(v)
assert v[0].startswith('Inductance') and 'uH' in v[0] and abs(float(v[0].split()[1])-10)<.001
assert abs(float(v[1])-2)<.001 and abs(float(v[2])-62.832)<.002 and abs(float(v[3])-31.416)<.002
# Follow actual cells through digit carries, erasure and unit changes.
from unicorn.arm_const import UC_ARM_REG_R1
cells={}
def glyph():
    x=fw.cpu.reg_read(UC_ARM_REG_R1)
    cells[x]=chr(fw.cpu.reg_read(UC_ARM_REG_R0))
    return 0
def erase():
    x=fw.cpu.reg_read(UC_ARM_REG_R0)
    if fw.cpu.reg_read(UC_ARM_REG_R1)<180:
        for pos in list(cells):
            if x<=pos<x+fw.cpu.reg_read(UC_ARM_REG_R2):del cells[pos]
    return 0
hook('meter_digit',glyph)
hook('nt35510_fill',erase)
for portrait in (1,0):
    fw.set_field('panel_portrait',0,'B',portrait)
    fw.cpu.mem_write(fw.address('meter_cache'),bytes(140))
    decimal=None
    for u in (9.99,10.01,99.99,100.01,1.001,.999,.95,9):
        source=lambda hz:gamma(2+1j*math.tau*hz*u*1e-6)
        poll()
        reading=cache()[0].split()
        assert reading[2]==('nH' if u==.95 else 'uH'),reading
        assert ''.join(cells[k] for k in sorted(cells))==reading[1],(cells,reading)
        assert len(reading[1].split('.')[1])==4
        pos=next(k for k in cells if cells[k]=='.')
        if decimal is None:decimal=pos
        assert pos==decimal and min(cells)>=(26 if portrait else 226) and max(cells)+46<=(372 if portrait else 572)
hook('meter_digit',stub)
hook('nt35510_fill',stub)
source=lambda hz: gamma(3-1j/(math.tau*hz*100e-12))
poll()
v=cache()
assert 'pF' in v[0] and abs(float(v[0].split()[1])-100)<.01,v
source=lambda hz: 0j
poll()
assert cache()[0].startswith('R') and float(cache()[1])==50
assert cache()[0].endswith('\x1e')
source=lambda hz: gamma(1250+0j)
poll()
assert cache()[0].endswith('k\x1e')
source=lambda hz: gamma(1250000+0j)
poll()
assert cache()[0].endswith('M\x1e')
source=lambda hz: 1+0j
poll()
assert cache()[0]=='Open or invalid' and cache()[1:4]==['---']*3
press(6)
calls.clear()
poll()
assert not calls and word("sweep_enabled")==1 and cache()[0]=="Open or invalid"
press(6)
press(4)
source=lambda hz:distorted(-1)
press(0)
assert not word('fixture_mask')
for i,g in enumerate((1,-1,0)):
    source=lambda hz:distorted(g)
    press(i)
assert word('fixture_mask')==7
press(4)
source=lambda hz:distorted(gamma(2+1j*math.tau*hz*10e-6))
poll()
v=cache()
assert v[4]=='Fixture OSL' and abs(float(v[1])-2)<.001 and abs(float(v[2])-62.832)<.002,v
press(3)
assert word('lcr_hz')==10_000_000 and not word('fixture_mask')
source=lambda hz: gamma(10+1j*(hz-5_100_000)/10000)
calls.clear()
press(5)
for i in range(501):poll()
assert calls[0]==100_000 and calls[-1]==5_140_000,calls[-3:]
assert struct.unpack_from('<I',fw.read_symbol('resonance'),20)[0]==5_100_000
source=lambda hz:gamma(10+1j*(-30 if hz==1_000_000 else 30))
press(0)
for i in range(501):poll()
assert not struct.unpack_from('<I',fw.read_symbol('resonance'),20)[0]
press(1)
press(7)
assert not fw.call('lcr_open') and fw.call('antenna_points')==501
assert fw.read_symbol('current_props')==state
# The frequency editor must use the component frequency and leave chart bounds alone.
press(2)
for k in ('draw_keypad','draw_numeric_input','redraw_frame','request_to_redraw_grid','touch_start_watchdog'):
    hook(k,stub)
fw.call('ui_mode_keypad',17)
fw.cpu.mem_write(fw.address('kp_buf'),b'2.43\0')
fw.call('keypad_click',12)
assert word('lcr_hz')==2_430_000
fw.cpu.mem_write(fw.address('kp_buf'),b'10\0')
fw.call('keypad_click',13)
assert word('lcr_hz')==2_430_000
assert fw.read_symbol('current_props')==state

# Exact grid only, with known source match, tracking and directivity.
scratch=fw.address('lcd_buffer')
# The fixture uses the shared one-port solve with an ideal open. Check
# non-real errors at the standards and at arbitrary points on the chart.
def fixture_response(g):
    return (.02-.03j)+(1.15+.17j)*g/(1-(.12-.09j)*g)
fw.cpu.mem_write(scratch+16,b''.join(pack(fixture_response(g)) for g in (0,1,-1)))
for target in (0,1,-1,.4-.25j,-.7+.2j,.95j):
    fw.cpu.mem_write(scratch,pack(fixture_response(target)))
    assert fw.call('lcr_correct',1_000_000,scratch,scratch+16)==2
    assert abs(complex(*struct.unpack('<ff',fw.read(scratch,8)))-target)<1e-6
for count in (101,501):
    assert fw.call('antenna_set_grid',100_000,10_100_000,count)
    i=count//2
    for k,z in enumerate([.02+.01j,-.12+0j,1.2+0j]):
        if count==101: fw.cpu.mem_write(fw.address('current_props')+420+8*(k*101+i),pack(z))
        else:
            p=fw.address('tracking') if k==2 else fw.address('current_props')+420+2004*k
            fw.cpu.mem_write(p+i*4,struct.pack('<ee',z.real,z.imag))
    fw.set_field('current_props',14,'<H',0x161)
    target=.4-.25j
    fw.cpu.mem_write(scratch,pack(distorted(target)))
    assert not fw.call('lcr_correct',5_100_001,scratch,0)
    assert fw.read(scratch,8)==pack(distorted(target))
    assert fw.call('lcr_correct',5_100_000,scratch,0)==1
    actual=complex(*struct.unpack('<ff',fw.read(scratch,8)))
    assert abs(actual-target)<.0003,(count,actual)
print('Passed L, C, R, Q, open, pause, fixture guard, OSL, keypad, sweep correction and grid isolation.')
