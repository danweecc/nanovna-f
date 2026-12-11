"""Check routing, independent saved baselines and display arithmetic in the ARM image."""
import math
import struct
import sys

from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R3, UC_ARM_REG_SP
from test_storage import Firmware


def check(elf):
    fw = Firmware(elf)
    fw.cpu.mem_map(0x60000000,4096)
    fw.cpu.mem_map(0x60020000,4096)
    calls = []
    transmission = .25 + 0j

    def intercept(name, handler):
        fw.hooks[fw.address(name) & ~1] = handler

    def acquire():
        through, = struct.unpack('<I', fw.read(fw.cpu.reg_read(UC_ARM_REG_SP), 4))
        fw.cpu.mem_write(fw.cpu.reg_read(UC_ARM_REG_R3), struct.pack('<ff', .2, 0))
        if through:
            fw.cpu.mem_write(through, struct.pack('<ff', transmission.real, transmission.imag))
        calls.append('through' if through else 'reflection')
        return 0

    for name in ('ui_process', 'HAL_GPIO_WritePin', 'si5351_enable_output',
                 'tlv320aic3204_set_gain', 'tlv320aic3204_select_in1', 'osDelay'):
        intercept(name, lambda: 0)
    intercept('acquire_point', acquire)
    intercept('set_frequency', lambda: calls.append(fw.cpu.reg_read(UC_ARM_REG_R0)) or 0)

    def sweep(expected, level=None):
        calls.clear()
        fw.call('sweep')
        assert calls == expected, calls
        if level is not None:
            actual, = struct.unpack('<e', fw.read(fw.address('ratios'), 2))
            assert math.isclose(actual, level, abs_tol=.03), (actual, level)

    assert fw.call('antenna_set_grid', 10_000_000, 11_000_000, 3)
    fw.call('menu_measurement_cb', 1)
    sweep(['reflection'] * 3, .2)
    fw.call('menu_measurement_cb', 2)
    sweep(['through'] * 3, -12.041)
    assert fw.call('mode_ref_save')
    fw.call('mode_ref_toggle')
    transmission = .5j
    sweep(['through'] * 3, 6.021)
    fw.call('set_vna_view', 1)
    sweep(['through'] * 3, 90)

    grid = [10_000_000, 10_500_000, 11_000_000]
    assert fw.call('antenna_set_grid', grid[0], grid[-1], 4)
    assert not fw.call('mode_ref_matches')
    assert fw.call('antenna_set_grid', grid[0], grid[-1], 3)
    for item, expected in ((0, grid[:1]), (1, grid)):
        fw.call('menu_utility_cb', item)
        assert fw.read_symbol('rf_output_mask') == bytes([0xff])
        assert fw.read_symbol('sweep_enabled')==bytes([0])
        name='generator_top' if item else 'cw_top'
        top=fw.address(name)
        assert len(fw.read_symbol(name))==5*12
        for index,label in enumerate((b'MODE',b'SWEEP' if item else b'FREQUENCY',b'OUTPUT',b'BACK')):
            ptr,=struct.unpack('<I',fw.read(top+12*index+4,4))
            assert fw.read(ptr,16).split(bytes(1))[0].endswith(label)
        fw.set_field('menu_stack',0,'<I',top)
        fw.set_field('menu_current_level',0,'B',0)
        fw.set_field('ui_mode',0,'B',1)
        for mask in (0xfd,0xff,0xfd):
            fw.call('menu_invoke',2,instruction_limit=5_000_000)
            assert fw.read_symbol('rf_output_mask')==bytes([mask])
            assert fw.read_symbol('ui_mode')[0]==1
        fw.call('menu_invoke',3,instruction_limit=5_000_000)
        assert not fw.read_symbol('ui_mode')[0]
        assert fw.read_symbol('rf_output_mask')==bytes([0xfd])
        sweep(expected)

    # A 3 ms retune counts toward each 37 ms step.
    tick=[0]
    waits=[]
    def delay():
        ms=fw.cpu.reg_read(UC_ARM_REG_R0)
        waits.append(ms)
        tick[0]+=ms
        return 0
    def tune():
        calls.append(fw.cpu.reg_read(UC_ARM_REG_R0))
        tick[0]+=3
        return 0
    intercept('HAL_GetTick',lambda:tick[0])
    intercept('osDelay',delay)
    intercept('set_frequency',tune)
    for k in ('draw_keypad','draw_numeric_input'):
        intercept(k,lambda:0)
    fw.call('ui_mode_keypad',18)
    for val in (b'1',b'1001',b'2.5',b'37'):
        fw.cpu.mem_write(fw.address('kp_buf'),val+bytes(1))
        assert fw.call('keypad_click',11)==int(val==b'37')
    fw.set_field('ui_mode',0,'B',0)
    sweep(grid)
    assert tick[0]==3*37 and max(waits)<=10,(tick,waits)
    fw.call('menu_utility_cb',1)
    assert fw.read_symbol('rf_output_mask')==bytes([0xff])
    fw.call('menu_measurement_cb',0)
    assert fw.read_symbol('sweep_enabled')==bytes([1])
    assert fw.read_symbol('rf_output_mask')==bytes([0xfc])
    # Observe RF register writes in order, not just the final analyser state.
    events=[]
    intercept('si5351_enable_output',lambda:events.append(fw.read_symbol('rf_output_mask')[0]) or 0)
    intercept('set_frequency',lambda:events.append(fw.cpu.reg_read(UC_ARM_REG_R0)) or 0)
    for source in (4,5):
        for target in (0,1,2,4,5):
            fw.call('menu_measurement_cb',source)
            fw.call('toggle_sweep')
            assert events[-1]==0xfd
            events.clear()
            fw.call('menu_measurement_cb',target)
            if target<4:
                assert events==[0xff,grid[0],0xfc], events
            else:
                assert events and all(m==0xff for m in events), events
            assert fw.read_symbol('sweep_enabled')[0]==(target<4)
    fw.call('menu_measurement_cb',0)
    print('Passed generator mute before every mode transition.')
    reboot = Firmware(elf)
    pages = 0x0806D000
    reboot.cpu.mem_write(pages, fw.read(pages, 8192))
    reboot.hooks[reboot.address('reference_file') & ~1] = lambda: 0
    reboot.call('antenna_restore_refs')
    reboot.set_field('instrument_mode',0,'B',2)
    assert reboot.call('antenna_set_grid',grid[0],grid[-1],3)
    assert reboot.call('mode_ref_matches')
    # Use real touch calibration with an exactly representable scale. Exercise
    # screen edges and center in both orientations without changing calibration.
    fw.cpu.mem_write(fw.address('config')+20,struct.pack('<4h',1000,1000,16,16))
    scratch=fw.address('lcd_buffer')
    fw.call('menu_measurement_cb',1)
    for portrait in (1,0):
        fw.call('set_smith_orientation',portrait)
        for x,y in ((0,0),(399,0),(0,239),(399,239),(202,118)):
            fw.set_field('last_touch_x',0,'<h',x+969)
            fw.set_field('last_touch_y',0,'<h',y+969)
            fw.call('touch_position',scratch,scratch+4)
            assert struct.unpack('<ii',fw.read(scratch,8))==((239-y,x) if portrait else (x,y))
    fw.call('set_smith_orientation',1)
    fw.call('menu_measurement_cb',0)
    assert fw.read_symbol('panel_portrait')==bytes([0])
    fw.call('menu_measurement_cb',1)
    assert fw.read_symbol('panel_portrait')==bytes([1])
    print('Passed mode routing, generator grids, portrait touch, phase and the saved transmission baseline.')


if __name__ == '__main__':
    check(sys.argv[1])
