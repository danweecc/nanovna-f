"""Exercise preferences and physical menu/keypad events in the linked writable ARM image."""
import struct
import sys
from test_storage import Firmware
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_R3, UC_ARM_REG_SP)

files = {}
def boot(settings=None):
    f = Firmware(sys.argv[1])
    if settings is not None:
        f.cpu.mem_write(0x08075000,settings)
    def io():
        slot, copy, addr, size, sp = [f.cpu.reg_read(r) for r in
            (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)]
        assert slot == 2
        if int.from_bytes(f.read(sp, 4), 'little'):
            files[copy] = f.read(addr, size)
        elif len(files.get(copy, b'')) == size:
            f.cpu.mem_write(addr, files[copy])
        else:
            return 0
        return 1
    f.hooks[f.address('reference_file') & ~1] = io
    f.call('update_frequencies')
    f.call('session_restore')
    return f

f = boot()
f.set_field('config', 31, 'B', 2)
f.set_field('smith_portrait',0,'B',1)
f.set_field('highlight_ham',0,'B',1)
f.set_field('generator_step_ms',0,'I',37)
f.call('antenna_set_grid', 1000000, 30000000, 501)
f.set_field('antenna_auto_count', 0, 'B', 7)
f.set_field('sweep_enabled', 0, 'B', 0)
f.call('session_poll', 1)
assert len(files) == 1
# Restore all four combinations of the legacy highlight switches.
saved = files[1]
tags = 8 + len(f.read_symbol('config')) + 12 + 2 + 2 + 7
assert saved[tags] & 12 == 4
for flags in (0, 4, 8, 12):
    record = bytearray(saved)
    record[tags] = (record[tags] & ~12) | flags
    checksum = 2166136261
    for byte in record[:-4]:
        checksum = ((checksum ^ byte) * 16777619) & 0xffffffff
    struct.pack_into('<I', record, len(record)-4, checksum)
    files[1] = bytes(record)
    assert boot().read_symbol('highlight_ham') == bytes([bool(flags)])
files[1] = saved
f = boot()
assert f.call('antenna_points') == 501 and f.call('antenna_frequency', 500) == 30000000
assert f.read_symbol('antenna_auto_count') == bytes([7]) and f.read_symbol('sweep_enabled') == bytes([1])
assert f.read_symbol('config')[31] == 2
assert f.read_symbol('smith_portrait')==bytes([1])
assert f.read_symbol('highlight_ham')==bytes([1])
assert f.read_symbol('generator_step_ms')==struct.pack('<I',37)
f.call('session_poll', 1)
assert len(files) == 1
f.set_field('sweep_enabled', 0, 'B', 0)
f.call('session_poll', 1)
assert len(files) == 1
f.call('antenna_set_grid', 7000000, 7300000, 71)
f.set_field('config', 31, 'B', 3)
f.call('session_poll', 1)
f = boot()
assert f.call('antenna_points') == 71 and f.call('antenna_frequency', 0) == 7000000
assert f.read_symbol('config')[31] == 3
files[0] = files[0][:150]
f = boot()
assert f.call('antenna_points') == 501 and f.read_symbol('config')[31] == 2
assert f.call('session_clear')
assert boot().read_symbol('config')[31] == 0

# A hardware reset retains internal flash even when the FAT session is absent.
def limits(f):
    return tuple(int.from_bytes(f.read_symbol(name),'little') for name in
                 ('antenna_scale','antenna_low','antenna_high'))
def reset_scale(f):
    return boot(f.read(0x08075000,2048))
f=boot()
f.hooks[f.address('ui_mode_normal')&~1]=lambda:0
f.call('swr_scale',4)
f=reset_scale(f)
assert limits(f)==(1,10,100)
# Enter 2.5 and 5.2 through the custom keypad, then switch to Auto.
for symbol in ('nt35510_drawstring','menu_text','nt35510_fill'):
    f.hooks[f.address(symbol)&~1]=lambda:0
for mode,keys in ((14,(3,0,6)),(15,(6,0,3))):
    f.set_field('ui_mode',0,'B',1)
    f.call('ui_mode_keypad',mode)
    for key in keys:
        assert f.call('keypad_click',key)==0
    assert f.call('keypad_click',11)==1
f=reset_scale(f)
assert limits(f)==(1,25,52)
f.hooks[f.address('ui_mode_normal')&~1]=lambda:0
f.call('swr_scale',0)
f=reset_scale(f)
assert limits(f)==(0,25,52)

def hook(name, fn):
    f.hooks[f.address(name) & ~1] = fn
hook('draw_menu', lambda: 0)
hook('draw_menu_button', lambda: 0)
hook('btn_wait_release', lambda: 0)
f.set_field('menu_stack', 0, '<I', f.address('theme_items'))
def move(event, start, expected):
    addr, size = f.symbols['selection']
    f.cpu.mem_write(addr, start.to_bytes(size,'little', signed=True))
    hook('btn_check', lambda: event)
    f.call('ui_process_menu')
    assert int.from_bytes(f.read_symbol('selection'),'little', signed=True) == expected
move(0x20,0,4)
move(0x10,4,0)
move(0x20,-1,4)
# Centre-button actions keep the active submenu and focus. The ninth
# Auto Count button participates in wraparound and exits a direct menu.
f.set_field('ui_mode',0,'B',1)
f.set_field('menu_stack',0,'<I',f.address('antenna_kind_items'))
move(1,1,1)
assert f.read_symbol('ui_mode')[0]==1 and f.read_symbol('antenna_auto_kind')[0]==1
f.set_field('menu_stack',0,'<I',f.address('antenna_count_items'))
move(0x20,0,8)
move(0x10,8,0)
move(1,7,7)
assert f.read_symbol('ui_mode')[0]==1 and f.read_symbol('antenna_auto_count')[0]==7
f.set_field('menu_stack',0,'<I',f.address('antenna_marker_items'))
move(1,5,5)
assert f.read_symbol('ui_mode')[0]==1 and not f.call('antenna_has_markers')
assert f.call('antenna_fix_marker',0,f.call('antenna_frequency',0))
f.set_field('menu_stack',0,'<I',f.address('antenna_remove_items'))
move(1,0,7)
assert f.read_symbol('ui_mode')[0]==1 and not f.call('antenna_has_markers')
assert f.call('antenna_fix_marker',0,f.call('antenna_frequency',0))
releases = []
hook('touch_wait_release',lambda: releases.append(1) or 0)
f.set_field('keypads',0,'<I',f.address('keypads_freq'))
def hit(x,y):
    def position():
        for reg,val in [(UC_ARM_REG_R0,x),(UC_ARM_REG_R1,y)]:
            f.cpu.mem_write(f.cpu.reg_read(reg), struct.pack('<i',val))
        return 0
    hook('touch_position',position)
    return f.call('keypad_apply_touch')
for point in [(250,100),(394,100),(300,38),(300,201)]:
    assert hit(*point)==-2
assert hit(251,39)==-1 and len(releases)==4
# A held footer press must paint the marker list before release, once.
events = []
f.cpu.mem_map(0x40010000, 0x1000)
hook('touch_check', lambda: 2)
hook('touch_start_watchdog', lambda: 0)
footer_xy = [380,235]
def footer_position():
    for reg, value in zip((UC_ARM_REG_R0,UC_ARM_REG_R1), footer_xy):
        f.cpu.mem_write(f.cpu.reg_read(reg), struct.pack('<i', value))
    return 0
hook('touch_position', footer_position)
def visible_menu():
    level = f.read_symbol('menu_current_level')[0]
    addr = struct.unpack('<I',f.read(f.address('menu_stack') + level*4,4))[0]
    assert addr == f.address('antenna_marker_items')
    events.append('marker list')
    return 0
hook('draw_menu', visible_menu)
hook('touch_wait_release',lambda: events.append('release') or 0)
hook('touch_wait_stable_release',lambda: events.append('release') or 0)
f.set_field('ui_mode',0,'B',0)
f.call('ui_process_touch')
assert events == ['marker list','release'], events
hook('antenna_draw',lambda: events.append('tags') or 0)
for x,y,action in [(300,222,'tags'),(351,239,'tags'),(352,222,'marker list')]:
    footer_xy[:] = [x,y]
    events.clear()
    f.set_field('ui_mode',0,'B',0)
    f.call('ui_process_touch')
    assert events == [action,'release'], (x,y,events)
# Feed real EXTI callbacks before servicing the menu. All buttons are up by
# the time btn_check runs. Contact bounce and a pending touch must coexist.
del f.hooks[f.address('btn_check') & ~1]
del f.hooks[f.address('btn_wait_release') & ~1]
f.cpu.mem_map(0x40011000,0x1000)
tick = 0
hook('HAL_GetTick',lambda: tick)
def edge(pin, down, at):
    global tick
    tick = at
    f.cpu.mem_write(0x40011008,struct.pack('<I',pin if down else 0))
    f.call('HAL_GPIO_EXTI_Callback',pin)
for pin,at in [(128,100),(256,109),(512,120),(128,160)]:
    edge(pin, True, at)
    edge(pin, False, at+2)
    edge(pin, True, at+3)
    edge(pin, False, at+4)
f.call('HAL_GPIO_EXTI_Callback',64)
assert f.read_symbol('operation_requested') == bytes([3])
for expected in [0x20,1,0x10,0x20]:
    assert f.call('btn_check') == expected
    assert f.call('btn_wait_release') == (1 if expected==1 else 0)
assert f.read_symbol('operation_requested') == bytes([2])
assert f.call('btn_check') == 0
# A duplicate high-level callback and a bouncing release cannot rearm a key.
for pin,expected in [(128,0x20),(256,1),(512,0x10)]:
    edge(pin, True, 1000)
    assert f.call('btn_check') == expected
    edge(pin, True, 1800)
    assert f.call('btn_wait_release') == (4 if pin==256 else 0)
    assert f.call('btn_check') == 0
    edge(pin, False, 1810)
    edge(pin, True, 1829)
    edge(pin, True, 1900)
    assert f.call('btn_check') == 0
    edge(pin, False, 1910)
    edge(pin, True, 1930)
    assert f.call('btn_check') == expected
    edge(pin, False, 1935)
    assert f.call('btn_check') == 0
print('Passed held keys, stable release, bounce, queued presses, touch and session recovery.')

# A retired receive-only setup must keep the transmitter disabled on restart.
files.clear()
f=boot()
f.call('antenna_set_grid',1_000_000,30_000_000,501)
f.set_field('instrument_mode',0,'B',3)
f.set_field('sweep_enabled',0,'B',1)
f.call('session_poll',1)
f=boot()
assert f.call('antenna_points')==501 and f.read_symbol('instrument_mode')==bytes([4])
assert f.read_symbol('sweep_enabled')==bytes([0])
f.hooks[f.address('si5351_enable_output') & ~1]=lambda:0
f.call('mode_output')
assert f.read_symbol('rf_output_mask')==bytes([255])

# Old records persisted active generator output. Even a valid, checksummed
# enabled record must restore its frequency and speed with RF disabled.
for mode in (4,5):
    files.clear()
    f=boot()
    f.set_field('instrument_mode',0,'B',mode)
    f.set_field('generator_step_ms',0,'I',43)
    f.set_field('sweep_enabled',0,'B',1)
    assert f.call('antenna_set_grid',7_000_000,7_300_000,101)
    f.call('session_poll',1)
    record=bytearray(files[1])
    enable=8+len(f.read_symbol('config'))+12+2+2+1
    assert record[enable]==0
    record[enable]=1
    check=2166136261
    for byte in record[:-4]:check=((check^byte)*16777619)&0xffffffff
    struct.pack_into('<I',record,len(record)-4,check)
    files[1]=bytes(record)
    f=boot()
    assert f.read_symbol('instrument_mode')[0]==mode
    assert f.call('antenna_frequency',0)==7_000_000
    assert f.read_symbol('generator_step_ms')==struct.pack('<I',43)
    assert not f.read_symbol('sweep_enabled')[0]
    f.hooks[f.address('si5351_enable_output')&~1]=lambda:0
    f.call('mode_output')
    assert f.read_symbol('rf_output_mask')==bytes([255])
print('Passed generator startup from legacy output-on sessions.')

# Three independent presets retain exact manual Hz and auto rules, never live peaks.
files.clear()
f=boot()
assert f.call('antenna_set_grid',1_000_000,30_000_000,501)
for slot in range(3):
    assert not f.call('marker_set_used',slot)
    assert f.call('antenna_fix_marker',1,7_111_111+slot)
    assert f.call('antenna_fix_marker',5,21_000_000)
    f.set_field('antenna_auto_kind',0,'B',slot)
    f.set_field('antenna_auto_count',0,'B',slot+1)
    f.call('antenna_fix_marker',3,7_100_000)
    f.set_field('auto_mask',0,'B',8)
    f.call('marker_set_action',3+slot)
f=boot()
for points,stop in [(101,7_300_000),(501,30_000_000)]:
    assert f.call('antenna_set_grid',7_000_000,stop,points)
    for slot in range(3):
        assert f.call('marker_set_used',slot)
        f.call('marker_set_action',slot)
        assert f.call('antenna_points')==points and f.call('antenna_frequency',points-1)==stop
        bank=f.call('antenna_marker_bank')
        assert struct.unpack('<BHI',f.read(bank+7,7))[2]==7_111_111+slot
        assert not f.read(bank+21,1)[0]
        assert bool(f.read(bank+35,1)[0])==(stop>=21_000_000)
        assert f.read_symbol('antenna_auto_kind')[0]==slot
        assert f.read_symbol('antenna_auto_count')[0]==slot+1
# All older formats retain their grid. v2 adds markers and v3 adds fixtures.
current=bytearray(files[1])
# Reconstruct the older dense calibration and three 32-byte marker sets.
grid=current.index(struct.pack('<I',0x414e5402))
end=grid+6144
start=end-64
records=list(struct.iter_unpack('<BHI',current[start:end-8]))
current[start:end-8]=b''.join(struct.pack('<BxHI',*row) for row in records[:7])
struct.pack_into('<I',current,grid,0x414e5401)
checksum=2166136261
for byte in current[grid:end-4]: checksum=((checksum^byte)*16777619)&0xffffffff
struct.pack_into('<I',current,end-4,checksum)
for i in (2,1,0):
    del current[end+36*i+28:end+36*i+32]
for version,removed in [(3,8),(2,84),(1,84+96)]:
    old=bytearray(current[:-(removed+4)])
    if version==3:
        struct.pack_into('<6f',old,len(old)-76+24,0,0,1,0,-1,0)
        struct.pack_into('<I',old,len(old)-4,2)
    struct.pack_into('<I',old,0,0x564e4100+version)
    checksum=2166136261
    for byte in old: checksum=((checksum^byte)*16777619)&0xffffffff
    files.clear()
    files[1]=bytes(old)+struct.pack('<I',checksum)
    f=boot()
    assert f.call('antenna_points')==501 and bool(f.call('marker_set_used',0))==(version>=2)
    assert f.call('antenna_frequency',0)==1_000_000
    assert f.read_symbol('fixture_mask')[0]==(7 if version==3 else 0)
    assert f.read_symbol('generator_step_ms')==struct.pack('<I',2)
    assert not f.call('lcr_open')
f.call('marker_set_action',3)
assert boot().call('marker_set_used',0)
print('Passed marker sets, range filtering and legacy session migration.')

# Stock HW3.1 uses two divider ranges. Do not publish invalid ADC results.
f=Firmware(sys.argv[1])
for fn in ('HAL_ADC_Start','HAL_ADC_PollForConversion'):
    f.hooks[f.address(fn)&~1]=lambda:0
for reference,sense,expected in ((1500,420,4183),(1500,2500,4000),(0,400,0),(1500,50,0)):
    f.hooks[f.address('HAL_ADC_GetValue')&~1]=lambda: reference if f.cpu.reg_read(UC_ARM_REG_R0)==f.address('hadc1') else sense
    assert f.call('bat_adc_display')==expected
f.hooks[f.address('HAL_ADC_PollForConversion')&~1]=lambda:1
assert not f.call('bat_adc_display')
print('Passed both battery divider conversions and unavailable readings.')
