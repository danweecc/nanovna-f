"""Check the optional marker overlay using the linked renderer."""
import math
import struct
import sys
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3

f = Firmware(sys.argv[1])
panel = bytearray(800*480*2)
def bulk():
    x,y,w,h = (f.cpu.reg_read(r) for r in (UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3))
    assert 0<=x<x+w<=800 and 0<=y<y+h<=480
    pixels=f.read(f.address('lcd_buffer'),2*w*h)
    for j in range(h):
        offset=2*((y+j)*800+x)
        panel[offset:offset+w*2]=pixels[j*w*2:(j+1)*w*2]
    return 0

f.hooks[f.address('nt35510_bulk')&~1]=bulk
# The title is streamed directly to the LCD independently of chart tiles.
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
    f.cpu.mem_map(addr,4096)
    f.cpu.hook_add(UC_HOOK_MEM_WRITE,bus,begin=addr,end=addr+1)
f.hooks[f.address('si5351_enable_output')&~1]=lambda:0
assert not f.read_symbol('marker_table')[0]
assert f.call('antenna_set_grid',14_000_000,14_350_000,101)
for i in range(101):
    swr=4.6-3.45*math.exp(-((i-43)/26)**2)
    f.set_field('measured',8*i,'<f',(swr-1)/(swr+1))
f.call('antenna_complete',1000)
bank=f.call('antenna_marker_bank')
for m,i in enumerate((6,17,29,43,58,72,88,100)):
    f.cpu.mem_write(bank+m*7,struct.pack('<BHI',1,i,14000000+i*3500+(m==1)))
f.set_field('antenna_scale',0,'B',1)
f.set_field('antenna_low',0,'<I',10)
f.set_field('antenna_high',0,'<I',50)
f.call('toggle_table',0)
def render():
    f.call('antenna_draw',instruction_limit=45000000)
    return [(y,c,s.rstrip(bytes(1))) for x,y,c,large,s in f.chart_labels() if x==606 and s[0]]
rows=render()
print(rows,flush=True)
assert rows[0][0]==42 and len(rows)==9 and rows[0][2].endswith(b'SWR')
assert rows[2][2].startswith(b'M2   14.060') and b'~' in rows[2][2]
assert len({c for y,c,s in rows[1:]})==8
assert all(len(s)==19 for y,c,s in rows)
assert all(large==2 for x,y,c,large,s in f.chart_labels() if x==606 and s[0])
assert [r[0] for r in rows]==list(range(42,222,20))
for x,y,selected,visible,auto in (struct.unpack_from('<hhBBB',f.read_symbol('flags'),i*12+4) for i in range(8)):
    assert visible and (x+22<=606 or y>=rows[-1][0]+20 or y+16<=rows[0][0])
# The rising trace crosses the table from left to right. Compare every
# visible trace pixel to the same sweep rendered without the overlay.
def line_pixels():
    return {i for i in range(42*800,222*800) if 606<=i%800<796
            and struct.unpack_from("<H",panel,2*i)[0]==0xfe8a}
with_table=line_pixels()
if len(sys.argv)>2:
    from PIL import Image
    Image.frombytes('RGB',(800,480),bytes(panel),'raw','BGR;16').save(sys.argv[2])
f.set_field('antenna_tags_hidden',0,'B',1)
assert not render()
assert len(line_pixels())>350 and line_pixels() <= with_table
f.set_field('antenna_tags_hidden',0,'B',0)
assert render()==rows
f.call('toggle_table',0)
assert not render()
print("Passed eight rows, edge tags, rounded MHz, nearest-sample flag, hide/show and opt-out.")

f.call("toggle_table",0)
for mode,unit in ((1,b"|G|"),(2,b"dB")):
    f.call("menu_measurement_cb",mode)
    f.call("antenna_complete",1000)
    rows=render()
    assert len(rows)==9 and rows[0][2].endswith(unit), rows
print("Passed Smith and Transmission table units.")
