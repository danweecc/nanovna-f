"""Compare the programmed RF registers with and without redundant writes."""
import argparse
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3

def simulate(elf, optimized):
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
    for mhz in (1, 2, 7, 100, 101, 124, 149, 150, 205, 270, 271, 499, 540,
                541, 750, 810, 811, 999, 1000, 1):
        fw.call('set_frequency', mhz * 1_000_000)
        snapshots.append(dict(regs))
    tuning_writes = len(writes)
    for port in (3, 3, 3, 1, 1, 3):
        fw.call(f'tlv320aic3204_select_in{port}')
        snapshots.append(dict(regs))
    return snapshots, tuning_writes, len(writes)-tuning_writes

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    elf = parser.parse_args().elf
    old, tune, codec = simulate(elf, 0)
    new, fast_tune, fast_codec = simulate(elf, 1)
    assert new == old and fast_tune < tune and fast_codec == 15 and codec == 30
    print(f'Identical register states. Tuning transactions {tune} -> {fast_tune}, mux {codec} -> {fast_codec}.')
