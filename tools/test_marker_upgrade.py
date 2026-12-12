"""Check eight-marker sessions and calibration slots using a previous build as a fixture writer."""
import math
import struct
import sys

from test_storage import FIRST_SLOT, SLOT_SIZE, Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP


def boot(elf, files):
    fw = Firmware(elf)
    def io():
        slot, copy, addr, size, sp = [fw.cpu.reg_read(r) for r in
            (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)]
        if slot != 2:
            return 0
        if int.from_bytes(fw.read(sp, 4), 'little'):
            files[copy] = fw.read(addr, size)
        elif len(files.get(copy, b'')) == size:
            fw.cpu.mem_write(addr, files[copy])
        else:
            return 0
        return 1
    fw.hooks[fw.address('reference_file') & ~1] = io
    for symbol in ('refresh_setting','panel_text','menu_text_at','nt35510_fill'):
        if symbol in fw.symbols: fw.hooks[fw.address(symbol) & ~1] = lambda: 0
    fw.call('update_frequencies')
    fw.call('session_restore')
    return fw


def check(writer, reader, count, points):
    files = {}
    f = boot(writer, files)
    assert f.call('antenna_set_grid', 1000000, 30000000, points)
    hz = [2000000 + 1000003*i for i in range(count)]
    for i, freq in enumerate(hz):
        assert f.call('antenna_fix_marker', i, freq)
    f.set_field('antenna_auto_count', 0, 'B', count)
    for i in range(3):
        assert f.call('antenna_fix_marker', count-1, hz[-1]+i)
        f.call('use_marker_set', 3+i)
    assert f.call('caldata_save', 2) == 0
    cal = f.read(FIRST_SLOT + 2*SLOT_SIZE, SLOT_SIZE)
    f.call('session_poll', 1)
    f = boot(reader, files)
    def check_bank(offset):
        bank = f.read(f.call('antenna_marker_bank'), 56)
        entries = list(struct.iter_unpack('<BHI', bank))
        assert [v for on, _, v in entries if on] == hz[:-1]+[hz[-1]+offset], entries
        if count == 7:
            assert entries[-1] == (0,0,0)
    assert f.call('antenna_points') == points
    check_bank(2)
    assert f.read_symbol('antenna_auto_count') == bytes([count])
    for i in range(3):
        f.call('use_marker_set', i)
        check_bank(i)
    f.cpu.mem_write(FIRST_SLOT + 2*SLOT_SIZE, cal)
    assert f.call('caldata_recall', 2) == 0
    check_bank(2)


if __name__ == '__main__':
    old, new = sys.argv[1:]
    for points in (101, 501):
        check(old, new, 7, points)
        check(new, new, 8, points)
    f = Firmware(new)
    assert f.call('antenna_set_grid', 1000000, 30000000, 101)
    f.cpu.mem_write(f.call('antenna_marker_bank'), bytes(56))
    f.set_field('antenna_auto_count', 0, 'B', 8)
    f.set_field('antenna_auto_kind', 0, 'B', 0)
    z = [(.45 + .3*math.cos(i*math.tau/12),0.) for i in range(101)]
    f.cpu.mem_write(f.address('measured'), b''.join(struct.pack('<ff', *p) for p in z))
    f.call('antenna_complete', 1000)
    assert f.read_symbol('auto_mask') == bytes([255])
    assert len(set(struct.unpack('<8H',f.read_symbol('antenna_marker_colors')))) == 8
    print('Passed eight automatic dips, eight unique colours, and seven/eight-marker persistence on both grids.')
