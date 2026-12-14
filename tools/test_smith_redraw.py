"""Measure linked full-frame Smith rendering with LCD writes stubbed."""
import struct
import sys
from collections import Counter
from test_storage import Firmware
from unicorn import UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2


def measure(elf):
    fw = Firmware(elf)
    transfers = []
    for name in ('nt35510_bulk', 'menu_text_at', 'si5351_enable_output'):
        fw.hooks[fw.address(name) & ~1] = lambda: 0
    fw.call('menu_measurement_cb', 1)
    blocks = Counter()
    def count(cpu, address, size, _):
        blocks[address, size] += 1
    # Count basic-block visits, independent of host speed.
    handle = fw.cpu.hook_add(UC_HOOK_BLOCK, count)
    grid_pixels = set()
    def lcd_write():
        x, y, width = (fw.cpu.reg_read(reg) for reg in
                       (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2))
        data = fw.read(fw.address('lcd_buffer'), 2*width*32)
        for i, (color,) in enumerate(struct.iter_unpack('<H', data)):
            if color == 0x4aeb:
                grid_pixels.add((x+i%width, y+i//width))
        transfers.append((x,y))
        return 0
    fw.hooks[fw.address('nt35510_bulk') & ~1] = lcd_write
    fw.call('antenna_draw', instruction_limit=100_000_000)
    width,height=(800,480)
    assert len(transfers) == 375
    assert set(transfers)=={(x,y) for x in range(0,width,32) for y in range(0,height,32)}
    # Check every grid pixel except the rectangles occupied by opaque labels.
    # This reproduces the displayed impedance circle equations on an independent host.
    radius,cx,cy=(199,400,236)
    def ring(u, v, r):
        return abs(u*u+v*v-r*r) <= r
    expected = set()
    for x in range(cx-radius, cx+radius+1):
        for y in range(cy-radius, cy+radius+1):
            u, v = x-cx, y-cy
            if u*u+v*v > radius*radius+radius:
                continue
            if v==0 or ring(u,v,radius):
                expected.add((x,y))
                continue
            for j in (1,2,4):
                a,b=radius*j//2,radius*2//(j+2)
                if ring(u-radius+b,v,b) or ring(u-radius,v+a,a) or ring(u-radius,v-a,a):
                    expected.add((x,y))
                    break
    for x,y,_,large,string in fw.chart_labels():
        width = len(string.split(bytes(1))[0])*(12 if large else 8)
        for ly in range(y,y+(24 if large else 15)):
            for lx in range(x,x+width):
                expected.discard((lx,ly))
    assert expected == grid_pixels, len(expected ^ grid_pixels)
    total = sum(blocks.values())
    print(f'{elf}: {total:,} ARM basic-block visits, {len(transfers)} LCD tiles')
    fw.cpu.hook_del(handle)
    transfers.clear()
    fw.call('antenna_draw')
    assert not transfers
    return total


if __name__ == '__main__':
    counts = [measure(path) for path in sys.argv[1:]]
    if len(counts) == 2:
        assert counts[1] < counts[0]
