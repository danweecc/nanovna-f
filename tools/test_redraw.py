"""Compare incremental redraws with a full reference render on the linked ARM code."""
import argparse
import struct
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3
from test_storage import Firmware


def measure(elf, native):
    fw = Firmware(elf)
    dirty = []
    panel = {}
    regs = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)

    def tile():
        dirty.append(tuple(fw.cpu.reg_read(r) for r in regs[:2]))
        return 0

    tile_addr = fw.address('draw_cell') & ~1
    fw.hooks[tile_addr] = tile
    def capture(scale):
        x, y, w, h = (fw.cpu.reg_read(r) for r in regs)
        panel[(x*scale, y*scale)] = fw.read(fw.address('lcd_buffer'), 2*w*h)
        return 0

    fw.hooks[fw.address('nt35510_bulk') & ~1] = lambda: capture(1)
    fw.hooks[fw.address('nt35510_bulk_x2') & ~1] = lambda: capture(2)
    fw.set_field('config', 29, '<B', 0x4e if native else 0)
    for t in range(4):
        fw.call('set_trace_type', t, 8 if t == 0 else 7)
    samples = fw.address('measured')
    fw.cpu.mem_write(samples, b''.join(struct.pack('<ff', (i-50)/100, 0) for i in range(101)))

    def frame():
        dirty.clear()
        fw.call('plot_into_index', samples)
        fw.call('draw_all_cells')
        del fw.hooks[tile_addr]
        for m, n in dirty:
            fw.call('draw_cell', m, n)
        fw.hooks[tile_addr] = tile
        return len(dirty)

    frame()
    frame()
    steady = frame()
    fw.cpu.mem_write(samples+8*56, struct.pack('<ff', 0.32, 0))
    changed = frame()
    incremental = panel.copy()
    fw.call('force_set_markmap')
    frame()
    assert incremental == panel, 'incremental image differs from full render'
    # A rounded marker label changes across this threshold even though the
    # trace stays on the same pixel in both resolutions.
    props = fw.read_symbol('current_props')
    marker = struct.unpack_from('<h', props, len(props)-62)[0]
    fw.cpu.mem_write(samples+8*marker, struct.pack('<ff', 0.0049, 0))
    frame()
    frame()
    frame()
    header_before = panel.copy()
    fw.cpu.mem_write(samples+8*marker, struct.pack('<ff', 0.0051, 0))
    frame()
    assert header_before != panel
    incremental = panel.copy()
    fw.call('force_set_markmap')
    frame()
    assert incremental == panel
    # Long Smith segments can cross multiple tile rows and columns.
    fw.call('set_trace_type', 0, 3)
    frame()
    frame()
    fw.cpu.mem_write(samples+8*56, struct.pack('<ff', -0.6, 0.85))
    frame()
    incremental = panel.copy()
    fw.call('force_set_markmap')
    frame()
    assert incremental == panel
    return steady, changed


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline', action='store_true', help='report counts for older firmware')
    args = parser.parse_args()
    for mode in (False, True):
        steady, changed = measure(args.elf, mode)
        if not args.baseline:
            # Sample 56 straddles a tile boundary on the 390-column grid.
            # Its two segments touch four tiles, in addition to the marker tiles.
            assert steady <= 2 and changed <= 6, (steady, changed)
        print(f"{'Native' if mode else 'Standard'}: {steady} steady tiles, {changed} changed tiles")
