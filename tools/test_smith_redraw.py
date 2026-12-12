"""Measure linked full-frame Smith rendering with LCD writes stubbed."""
import struct
import sys
from collections import Counter
from test_storage import Firmware
from unicorn import UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2


def measure(elf, portrait=False):
    fw = Firmware(elf)
    transfers = []
    for name in ('nt35510_bulk', 'menu_text_at', 'si5351_enable_output'):
        fw.hooks[fw.address(name) & ~1] = lambda: 0
    fw.call('menu_measurement_cb', 1)
    if portrait:
        fw.cpu.mem_map(0x60000000,4096)
        fw.cpu.mem_map(0x60020000,4096)
        fw.call('set_smith_orientation',1)
        assert fw.read_symbol('panel_portrait') == bytes([1])
        assert fw.read(0x60000000,2)==bytes([0,0x36])
        assert fw.read(0x60020000,2)==bytes(2)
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
    width,height=(480,800) if portrait else (800,480)
    assert len(transfers) == 375
    assert set(transfers)=={(x,y) for x in range(0,width,32) for y in range(0,height,32)}
    # Check every grid pixel except the rectangles occupied by opaque labels.
    # This reproduces the displayed impedance circle equations on an independent host.
    radius,cx,cy=(210,240,300) if portrait else (199,400,236)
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
    if portrait:
        assert fw.call('antenna_set_grid', 50_000, 1_000_000_000, 101)
        bank=fw.call('antenna_marker_bank')
        samples=[(.5,-.5)]*100+[(1.,0.)]
        fw.cpu.mem_write(fw.address('measured'),b''.join(struct.pack('<ff',*z) for z in samples))
        fw.call('antenna_complete',700)
        for m,index in enumerate((0,10,20,30,40,50,60,100)):
            fw.cpu.mem_write(bank+7*m,struct.pack('<BHI',1,index,fw.call('antenna_frequency',index)))
        fw.call('antenna_draw',instruction_limit=100_000_000)
        def read_rows():
            return [(y,color,text.split(bytes(1))[0].decode()) for _,y,color,large,text in
                    fw.chart_labels() if large and 576<=y<768 and text[0]]
        rows=read_rows()
        colors=struct.unpack('<8H',fw.read_symbol('antenna_marker_colors'))
        assert len(rows)==8
        for m,(y,color,line) in enumerate(rows):
            assert y==576+24*m and color==colors[m] and len(line)*12+6<=480
            assert line[1:3]==f'M{m+1}' and line.rstrip().endswith('Open' if m==7 else '50.0 -j100.0')
        assert '1 000.000 000' in rows[-1][2]
        fw.cpu.mem_write(bank+14,bytes(1))
        fw.call('antenna_draw',instruction_limit=100_000_000)
        rows=read_rows()
        assert [row[2][1:3] for row in rows]==['M1','M2','M4','M5','M6','M7','M8']
        assert fw.call('marker_footer_hit',100,576+2*24+12)
        assert not fw.call('marker_footer_hit',100,576+7*24+12)
    return total


if __name__ == '__main__':
    counts = [measure(path, "--portrait" in sys.argv) for path in sys.argv[1:] if path!="--portrait"]
    if len(counts) == 2:
        assert counts[1] < counts[0]
