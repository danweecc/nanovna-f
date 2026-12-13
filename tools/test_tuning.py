"""Compare the programmed RF registers with and without redundant writes."""
import argparse
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3

def simulate(elf, optimized, frequencies=None):
    fw = Firmware(elf)
    regs = {}
    writes = []
    snapshots = []
    def write(bulk):
        addr, reg, value, count = (fw.cpu.reg_read(r) for r in
            (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3))
        data = fw.read(value, count) if bulk else bytes([value & 255])
        writes.append((addr, reg, data))
        for i, byte in enumerate(data):
            regs[addr, reg+i] = byte
        return 1
    fw.hooks[fw.address('i2c_write_regs') & ~1] = lambda: write(True)
    fw.hooks[fw.address('i2c_write_reg') & ~1] = lambda: write(False)
    fw.hooks[fw.address('osDelay') & ~1] = lambda: 0
    fw.set_field('rf_skip_redundant', 0, 'B', optimized)
    if frequencies is None:
        frequencies = [mhz*1_000_000 for mhz in (1, 2, 7, 100, 101, 124, 149, 150, 205, 270, 271, 499, 540,
                541, 750, 810, 811, 999, 1000, 1)]
    for hz in frequencies:
        fw.call('set_frequency', hz)
        snapshots.append(dict(regs))
    tuning_writes = len(writes)
    for port in (3, 3, 3, 1, 1, 3):
        fw.call(f'tlv320aic3204_select_in{port}')
        snapshots.append(dict(regs))
    return snapshots, tuning_writes, len(writes)-tuning_writes

def check_extended(elf):
    # Decode the I2C transactions independently of the driver's PLL arithmetic.
    from bisect import bisect_left
    limits = [100,130,180,280,460,600,840,1200,1400,1800,1960,2400,2520,2700]
    limits = [m*1_000_000 for m in limits]
    edges = [500000,4000000,2147483648] + limits[:-1]
    grid = sorted({edge+i for edge in edges for i in (-1,0,1)} |
                  {10000+2699990000*i//500 for i in range(501)})
    states = simulate(elf, 1, grid + [10000])[0]
    worst = 0
    for hz, state in zip(grid+[10000], states):
        def ratio(reg):
            a,b,c,d,e,f,g,h = [state[96,reg+i] for i in range(8)]
            if c&12 == 12:
                return 4
            p1 = ((c&3)<<16) + (d<<8) + e
            p2 = ((f&15)<<16) + (g<<8) + h
            p3 = ((f>>4)<<16) + (a<<8) + b
            return (p1+512+p2/p3)/128
        i = bisect_left(limits,hz)
        gain = [0,0,0,0,40,40,50,70,70,85,85,90,90,95][i]
        assert all(state.get((24,r),0)==gain for r in (59,60)), hz
        tx,lo = ([(1,1)]*4+[(3,5)]*3+[(5,7)]*2+[(7,9)]*2+[(9,11)]*2+[(11,12)])[i]
        q = {7:252,9:396,11:528}.get(tx,1)
        for ch,harm in enumerate((lo,tx)):
            ctrl = state[96,16+ch]
            assert ctrl&3 == (2 if not ch and tx==3 else 3), hz
            pll = ratio(34 if ctrl&32 else 26)*26e6
            ms = 42+8*ch
            div = ratio(ms)
            if i:
                expected = [(0,0),(8,8),(6,6),(4,4),(8,6),(6,4),(6,4),(6,4)]
                assert div == (expected[i][ch] if i<len(expected) else 4), hz
            r = 1<<((state[96,ms+2]>>4)&7)
            actual = pll/div/r*harm
            target = hz-hz%q+(0 if ch else 5000)
            err = abs(actual-target)
            assert err < 100, (hz,ch,actual,target)
            worst = max(worst,err)
    print(f'{len(grid)} RF settings, max modeled harmonic error {worst:.3f} Hz after rounding.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    elf = parser.parse_args().elf
    check_extended(elf)
    old, tune, codec = simulate(elf, 0)
    new, fast_tune, fast_codec = simulate(elf, 1)
    assert new == old and fast_tune < tune and fast_codec == 15 and codec == 30
    print(f'Identical register states. Tuning transactions {tune} -> {fast_tune}, mux {codec} -> {fast_codec}.')
