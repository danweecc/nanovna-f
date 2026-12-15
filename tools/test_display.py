"""Check the linked native drawing routines against a simulated NT35510 bus."""
import struct
import sys

from unicorn import UC_HOOK_MEM_WRITE
from test_storage import Firmware


def check(elf):
    fw = Firmware(elf)
    command_port, data_port = 0x60000000, 0x60020000
    for port in (command_port, data_port):
        fw.cpu.mem_map(port, 4096)
    registers = {}
    pixels = []
    command = 0
    index = 0

    def write(cpu, access, address, size, value, user_data):
        nonlocal command, index
        if address == command_port:
            command = value
            index = 0
        elif command != 0x2c00:
            registers[command] = value & 255
        else:
            x, right, y, bottom = [
                256 * registers[r] + registers[r+1]
                for r in (0x2a00, 0x2a02, 0x2b00, 0x2b02)
            ]
            assert 0 <= x <= right < 800 and 0 <= y <= bottom < 480
            width = right-x+1
            assert index < width*(bottom-y+1)
            pixels.append((x + index % width, y + index // width, value))
            index += 1

    for port in (command_port, data_port):
        fw.cpu.hook_add(UC_HOOK_MEM_WRITE, write, begin=port, end=port+1)
    fw.call('nt35510_line', 797, 477, 799, 479, 123)
    assert pixels == [(797, 477, 123), (798, 478, 123), (799, 479, 123)]
    pixels.clear()
    fw.call('nt35510_fill', -1, 479, 3, 4, 7)
    assert pixels == [(0, 479, 7), (1, 479, 7)]
    pixels.clear()
    fw.cpu.mem_write(fw.address('lcd_buffer'), struct.pack('<6H', *range(6)))
    fw.call('nt35510_bulk', -1, -1, 3, 2)
    assert pixels == [(0, 0, 4), (1, 0, 5)]

    start = len(fw.read_symbol('current_props')) - 64 - 4*12

    def enabled():
        props = fw.read_symbol('current_props')
        return [tuple(props[i:i+3]) for i in range(start, start+48, 12) if props[i]]

    assert enabled() == [(1, 6, 0)]
    fw.hooks[fw.address("si5351_enable_output") & ~1]=lambda:0
    for item, expected in [(2, (1, 0, 1)), (1, (1, 3, 0)), (0, (1, 6, 0))]:
        fw.call('menu_measurement_cb', item)
        assert enabled() == [expected]

    # Render a horizontal REAL trace halfway between two logical pixel rows.
    fw.call('set_trace_type', 0, 8)
    for t in range(1, 4):
        fw.call('set_trace_type', t, 7)
    fw.cpu.mem_write(fw.address('measured'), struct.pack('<ff', 0.003, 0)*101)
    for mode in (0, 0x4e):
        fw.set_field('config', 29, '<B', mode)
        fw.call('plot_into_index', fw.address('measured'))
        pixels.clear()
        fw.call('draw_cell', 4, 3)
        assert len(pixels) == 64*64
        color = struct.unpack_from('<H', fw.read_symbol('config'), 12)[0]
        ys = {y for x, y, c in pixels if x == pixels[0][0]+20 and c == color}
        assert len(ys) == (1 if mode else 2), ys
        if mode:
            assert next(iter(ys)) % 2 == 1
        # Check the outer grid columns and the final partial tile. Menus start at x=680.
        for column, width_limit, edge in [(0, 400, 0), (12, 400, 799), (10, 340, None)]:
            fw.set_field('area_width', 0, '<I', width_limit)
            pixels.clear()
            fw.call('draw_cell', column, 2)
            if edge is not None:
                assert any(x == edge and c for x, y, c in pixels)
            else:
                assert max(x for x, y, c in pixels) == 679
            if column == 12:
                assert max(x for x, y, c in pixels) == 799
        fw.set_field('area_width', 0, '<I', 400)
    # Measure the filled pixels in the gauge interior as the battery changes.
    fw.call('menu_measurement_cb',0)
    gauge={}
    def capture_tile():
        from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2
        x,y,w=(fw.cpu.reg_read(reg) for reg in (UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2))
        if y==0 and x<455 and x+w>400:
            row=fw.read(fw.address('lcd_buffer')+2*w*18,2*w)
            gauge.update((x+i,color[0]) for i,color in enumerate(struct.iter_unpack('<H',row)))
        return 0
    fw.hooks[fw.address('nt35510_bulk')&~1]=capture_tile
    fw.hooks[fw.address('menu_text_at')&~1]=lambda:0
    for mv,fill,ink in ((3100,0,0xf986),(3400,8,0xf986),(3650,16,0xfca0),(3900,24,0x67d2),(4180,32,0x67d2)):
        fw.set_field('vbat',0,'<h',mv)
        fw.call('antenna_draw',instruction_limit=100_000_000)
        assert gauge[408]==(0xf986 if not fill else 0xb618)
        assert [gauge[x]==ink for x in range(411,443)]==[True]*fill+[False]*(32-fill)
    # Exercise pause, both blink edges, and resume on the emulated LCD bus.
    del fw.hooks[fw.address('nt35510_bulk')&~1]
    def status_frame(tick, running):
        fw.set_field('uwTick',0,'<I',tick)
        fw.set_field('sweep_enabled',0,'B',running)
        pixels.clear()
        fw.call('antenna_draw',instruction_limit=100_000_000)
        return {(x,y):c for x,y,c in pixels if 666<=x<714 and 11<=y<27}
    visible=status_frame(0,0)
    assert 0xf986 in visible.values()
    assert not status_frame(599,0) and not pixels
    hidden=status_frame(600,0)
    assert len(set(hidden.values()))==1 and max(y for x,y,c in pixels)<64
    assert status_frame(1000,0)==visible
    assert 0x67d2 in status_frame(1030,1).values()
    assert not status_frame(1800,1) and not pixels
    fw.set_field('config',31,'B',1)
    for running,ink,width in ((0,0x78c3,72),(1,0x01e4,84)):
        status_frame(100,running)
        glyphs=[(x,y) for x,y,c in pixels if 714-width<=x<714 and 6<=y<30 and c==ink]
        assert glyphs and max(y for _,y in glyphs)-min(y for _,y in glyphs)>=15
    for theme,edge in enumerate((0xb618,0x39e7,0xa5fc,0xe5ec)):
        fw.set_field('config',31,'B',theme)
        for running in (0,1):
            status_frame(100,running)
            frame={(x,y):c for x,y,c in pixels}
            assert all(frame[p]==edge for p in ((722,18),(795,18),(750,3),(750,32)))
            assert frame[721,18]==(0x0000,0xdeda,0x10e5,0x1880)[theme]
            assert frame[723,18]!=edge
    # The USB callbacks must paint even if no app_loop iteration runs between commands.
    fw.set_field('config',31,'B',0)
    for fn in ('osRecursiveMutexWait','osRecursiveMutexRelease'):
        fw.hooks[fw.address(fn)&~1]=lambda:0
    fw.set_field('uwTick',0,'<I',1890)
    for command,color in (('cmd_pause',0xf986),('cmd_resume',0x67d2)):
        pixels.clear()
        fw.call(command,0,0,0,instruction_limit=100_000_000)
        assert any(c==color and 666<=x<714 and 11<=y<27 for x,y,c in pixels)
    # Send the gauge colours through the actual themed LCD transfer.
    colors=(0xf986,0xfca0,0x67d2)
    for theme in range(4):
        fw.set_field('config',31,'B',theme)
        fw.cpu.mem_write(fw.address('lcd_buffer'),struct.pack('<3H',*colors))
        pixels.clear()
        fw.call('nt35510_bulk',0,0,3,1)
        assert tuple(c for _,_,c in pixels)==((0x78c3,0x69c0,0x01e4) if theme==1 else colors)
    # The current brightness must remain identifiable as focus moves away.
    from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R3
    captions={}
    def capture_caption():
        addr=fw.cpu.reg_read(UC_ARM_REG_R0)
        captions[fw.read(addr,20).split(bytes(1))[0]]=fw.cpu.reg_read(UC_ARM_REG_R3)
        return 0
    fw.hooks[fw.address('menu_text_at')&~1]=capture_caption
    fw.hooks[fw.address('nt35510_fill')&~1]=lambda:0
    fw.set_field('ui_mode',0,'B',1)
    fw.set_field('menu_stack',0,'<I',fw.address('menu_brightness'))
    for theme in range(4):
        fw.set_field('config',31,'B',theme)
        for level in (10,25,50,75,100,37):
            fw.set_field('config',30,'B',level)
            fw.set_field('selection',0,'<b',1)
            captions.clear()
            fw.call('draw_menu')
            for value in (10,25,50,75,100):
                assert captions[f'{value}%'.encode()]==(0xfe8a if value==level else 0xffff)
            assert (b'Current 37%' in captions)==(level==37)
    print('Passed native pixel addressing, clipping and both live trace modes')


if __name__ == '__main__':
    check(sys.argv[1])
