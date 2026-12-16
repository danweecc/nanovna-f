"""Check linked S11 averaging and unchanged two-port timing with synthetic DSP blocks."""
import struct
import sys
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0

fw = Firmware(sys.argv[1])
buf = fw.address('lcd_buffer')

def wait():
    waits.append(fw.cpu.reg_read(UC_ARM_REG_R0))
    fw.set_field('acc_ref_c', 0, 'i', 8)
    fw.set_field('acc_ref_s', 0, 'i', 0)
    fw.set_field('acc_samp_c', 0, 'i', len(waits))
    fw.set_field('acc_samp_s', 0, 'i', -len(waits))
    return 0

def tune():
    tunes.append(fw.cpu.reg_read(UC_ARM_REG_R0))
    return 0

for name in ('tlv320aic3204_select_in1', 'tlv320aic3204_select_in3'):
    fw.hooks[fw.address(name) & ~1] = lambda: 0
fw.hooks[fw.address('set_frequency') & ~1] = tune
fw.hooks[fw.address('wait_dsp') & ~1] = wait
for hz, live, master in [(10000, 1, 1), (1400000000, 1, 1), (1400000001, 2, 2),
                         (1960000000, 2, 2), (1960000001, 4, 8), (2520000000, 4, 8),
                         (2520000001, 4, 16), (2700000000, 4, 16)]:
    for thru, creating, count in [(0, 0, live), (1, 0, 1), (0, 1, master)]:
        waits, tunes = [], []
        fw.call('acquire_point', hz, 4, 5 if thru else 0, buf, buf+8 if thru else 0, 0, creating)
        assert tunes == [hz]
        assert waits == [4]+[1]*(count-1)+[5]*thru, (hz, waits)
        v = struct.unpack('<ff', fw.read(buf, 8))
        assert v == ((count+1)/16, -(count+1)/16), (hz, v)
        if thru:
            assert struct.unpack('<ff', fw.read(buf+8, 8)) == (.25, -.25)
print('Passed complex averages, frequency boundaries, single tuning and two-port timing.')
