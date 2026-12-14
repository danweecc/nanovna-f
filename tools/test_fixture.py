"""Reboot the linked firmware with only the simulated flash retained."""
import struct
import sys
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2

def boot(previous=None):
    f=Firmware(sys.argv[1])
    if previous:
        f.cpu.mem_write(0x0806f000,previous.read(0x0806f000,0x4000))
    def standard():
        k,hz,dst=[f.cpu.reg_read(r) for r in (UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2)]
        f.cpu.mem_write(dst,struct.pack('<ff',k+.01,hz/1e8))
        return 1
    for name,fn in [('trace_mount',lambda:3),('trace_unmount',lambda:0),
                    ('draw_menu',lambda:0),('lcr_standard',standard),('HAL_GetTick',lambda:2000)]:
        f.hooks[f.address(name)&~1]=fn
    f.call('update_frequencies')
    f.call('session_restore')
    f.set_field('lcr_running',0,'I',1)
    return f

def capture(i):
    f.call('lcr_capture',i,instruction_limit=12_000_000)

def mask():
    return f.read_symbol('fixture_mask')[0]

f=boot()
saved={}
for i in (1,2,3):
    f.call('lcr_action',i)
    assert not mask()
    before=len(f.writes)
    capture(0)
    capture(1)
    assert len(f.writes)==before
    capture(2)
    assert mask()==7 and len(f.writes)>before and not f.read_symbol('session_io_error')[0]
    saved[i]=f.read_symbol('fixture')
assert len(set(saved.values()))==3
f=boot(f)
assert mask()==7 and f.read_symbol('fixture')==saved[3]
for i in (3,1,2):
    f.call('lcr_action',i)
    assert mask()==7 and f.read_symbol('fixture')==saved[i]
f.call('session_poll',1,instruction_limit=12_000_000)
before=len(f.writes)
capture(0)
assert mask()!=7 and len(f.writes)==before
f=boot(f)
assert mask()==7 and f.read_symbol('fixture')==saved[2]
f.set_field('lcr_hz',0,'<I',2430000)
f.call('fixture_recall')
assert not mask()
for i in range(3):capture(i)
assert mask()==7 and not f.writes
f.call('lcr_action',2)
assert f.read_symbol('fixture')==saved[2]
f.fail='unlock'
capture(3)
assert f.read_symbol('session_io_error')[0]
f=boot(f)
assert mask()==7
capture(3)
f=boot(f)
assert mask()==0
for i in (1,3):
    f.call('lcr_action',i)
    assert mask()==7 and f.read_symbol('fixture')==saved[i]
print('Passed independent fixture presets, flash reboot, incomplete replacement, custom Hz, failed write and selective reset.')

# Restore the meter from CW or a legacy generator session, including its calibration page.
for mode in (4,5):
    f.set_field('instrument_mode',0,'B',mode)
    f.set_field('sweep_enabled',0,'B',1)
    f.set_field('ui_mode',0,'B',1)
    f.set_field('menu_current_level',0,'B',0)
    f.set_field('menu_stack',0,'I',f.address('menu_utilities'))
    events=[]
    f.hooks[f.address('si5351_enable_output')&~1]=lambda:events.append(f.read_symbol('rf_output_mask')[0]) or 0
    f.hooks[f.address('set_frequency')&~1]=lambda:events.append(f.cpu.reg_read(UC_ARM_REG_R0)) or 0
    f.call('menu_invoke',1)
    assert events==[0xff,int.from_bytes(f.read_symbol('lcr_hz'),'little')], events
    assert not f.read_symbol('sweep_enabled')[0]
    f.call('lcr_action',1)
    if mode==5:f.call('menu_invoke',4)
    f.call('session_poll',1,instruction_limit=12_000_000)
    f=boot(f)
    assert f.call('lcr_open') and f.read_symbol('lcr_running')[0]
    assert f.read_symbol('lcr_hz')==struct.pack('<I',100000)
    assert mask()==7 and f.read_symbol('fixture')==saved[1]
    assert f.read(f.address('menu_stack')+8,4)==struct.pack('<I',f.address('lcr_items'))
    f.hooks[f.address('si5351_enable_output')&~1]=lambda:0
    f.call('mode_output')
    assert f.read_symbol('rf_output_mask')==bytes([0xfc])
    f.call('menu_invoke',7)
    f.call('mode_output')
    assert f.read_symbol('rf_output_mask')==bytes([0xff])
    assert not f.call('lcr_open')
    f.call('session_poll',1,instruction_limit=12_000_000)
    f=boot(f)
    assert not f.call('lcr_open')
print('Passed meter startup, frequency, fixture and Back from ordinary and legacy sessions.')
