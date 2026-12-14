"""Run the linked SAVE / LOAD workflow with a simulated empty FAT16 FILE folder."""
import math
from pathlib import Path
import sys
import tempfile

from blank_volume import blank_volume

with tempfile.TemporaryDirectory() as folder:
    image=Path(folder)/'empty.img'
    image.write_bytes(blank_volume())
    sys.argv.insert(2,str(image))
    from flash_fixture import fw, disk, hook, rows, writes, base, struct, reg

def call(name,*args):
    return fw.call(name,*args,instruction_limit=65000000)

def word(name):
    return int.from_bytes(fw.read_symbol(name),'little')
def menu():
    return struct.unpack_from('<I',fw.read_symbol('menu_stack'),4*word('menu_current_level'))[0]

if len(sys.argv)>3:
    from PIL import Image
    panel=bytearray(800*480*2)
    from unicorn import UC_HOOK_MEM_WRITE
    registers = {}
    command = 0
    def bus(cpu, access, addr, size, value, _):
        global command,index,x,y,width
        if addr==0x60000000:
            command=value
            if command==0x2c00:
                x,right,y,bottom=(registers[r]*256+registers[r+1] for r in (0x2a00,0x2a02,0x2b00,0x2b02))
                assert 0<=x<=right<800 and 0<=y<=bottom<480
                width=right-x+1
                index=0
        elif command==0x2c00:
            struct.pack_into('<H',panel,2*((y+index//width)*800+x+index%width),value)
            index+=1
        else:
            registers[command]=value&255
    for addr in (0x60000000,0x60020000):
        fw.cpu.mem_map(addr,4096)
        fw.cpu.hook_add(UC_HOOK_MEM_WRITE,bus,begin=addr,end=addr+1)
    def shot(name):
        Image.frombytes("RGB",(800,480),bytes(panel),"raw","BGR;16").save(sys.argv[3]+name+".png")
else:
    hook('draw_menu',lambda:0)
fw.set_field('ui_mode',0,'B',1)
fw.set_field('menu_stack',0,'<I',fw.address('antenna_sweep_items'))
call('browse_files',4)
assert not word('file_count')
assert call('menu_disabled',menu(),0)
for mode,n in ((0,501),(1,101),(2,101)):
    fw.set_field('instrument_mode',0,'B',mode)
    assert call('antenna_set_grid',10000,2700000000,n)
    samples=b''.join(struct.pack('<ee',.75-.68*math.exp(-((i/n-.43)*7)**2),-.125) for i in range(n))
    data=struct.pack('<IIHH',10000,2700000000,n,0)+samples
    fw.cpu.mem_write(fw.address('live'),data)
    assert fw.read(call('trace_save'),5)==b'FILE/'
    assert call('antenna_set_grid',14000000,14350000,101)
    untouched={s:fw.read_symbol(s) for s in ('live','current_props','refs','sweep_enabled')}
    snapshot=disk[:]
    fw.set_field('menu_current_level',0,'B',0)
    call('browse_files',4)
    assert word('file_count')==(2 if mode==1 else 1)
    assert not call('menu_disabled',menu(),0)
    if len(sys.argv)>3:shot('list'+str(mode))
    # A previous inspection at the dip must not leak into a newly opened file.
    fw.set_field('view_selected',0,'B',1)
    fw.set_field('view_cursor',0,'I',int(.43*n))
    call('view_file',word('file_count')-1)
    if len(sys.argv)>3:shot('plot'+str(mode))
    assert menu()==fw.address('view_items'),fw.read_symbol('setup_error')
    assert fw.read_symbol('saved_view')[:len(data)]==data
    assert not word('view_selected') and not word('view_cursor')
    if len(sys.argv)>3:
        def plot_colors(y0,y1):
            return {pixel for y in range(y0,y1) for pixel, in
                    struct.iter_unpack('<H',panel[1600*y:1600*y+1360])}
        assert 0x5dff not in plot_colors(48,445)  # no cursor
        if mode!=1:
            labels=plot_colors(428,443)
            assert 0xb618 in labels and 0xfe8a not in labels  # no trace over digits
    assert call('menu_disabled',menu(),0)
    call('move_sample',1)
    assert word('view_cursor')==1 and word('view_selected')
    if len(sys.argv)>3:
        assert 0x5dff in plot_colors(45,448)
        shot('selected'+str(mode))
    assert all(fw.read_symbol(s)==before for s,before in untouched.items())
    assert disk==snapshot
    print('Loaded',mode,n,'points without changing live state or disk',flush=True)

# Keep the true FatFs reader and UI actions, but skip painting for negative tests.
hook("draw_menu",lambda:0)
fw.set_field("instrument_mode",0,"B",0)
fw.set_field("menu_current_level",0,"B",0)
assert call("antenna_set_grid",10000,2700000000,2)
fw.cpu.mem_write(fw.address("live"),struct.pack("<IIHH",10000,2700000000,2,0)+struct.pack("<ee",.5,-.25)*2)
for _ in range(4):
    assert fw.read(call("trace_save"),5)==b"FILE/"
call("browse_files",4)
assert word("file_count")==6 and not call("menu_disabled",menu(),6)
call("browse_files",6)
assert word("file_count")==1 and call("menu_disabled",menu(),6)
assert fw.read_symbol("trace_names").startswith(b"TR0006.S1P")
call("browse_files",5)
assert word("file_count")==6
original=disk[:]
offset=disk.find(b"# HZ S RI R 50")
assert offset>=0
for rel,damage in [(2,b"KH"),(16,b"-"),(28,b"nan"),(60,b"e9999")]:
    disk[:]=original
    disk[offset+rel:offset+rel+len(damage)]=damage
    call("view_file",0)
    assert menu()==fw.address("file_items")
    assert not struct.unpack_from("<H",fw.read_symbol("saved_view"),8)[0]
    assert fw.read_symbol("setup_error").startswith(b"Cannot read")
print("Passed paging, mode filtering and damaged-file rejection.")
