"""Exercise the tile encoder and the host decoder with Cortex-M3 machine code."""
import io
import struct
import sys
from test_storage import Firmware
from capture_tiles import TileFrame
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1

fw=Firmware(sys.argv[1])
for address in (0x60000000,0x60020000,0xa0000000):
    fw.cpu.mem_map(address,4096)
def hook(name,callback):
    fw.hooks[fw.address(name)&~1]=callback
def reg(n):
    return fw.cpu.reg_read(n)
def color(x,y):
    if x<32 and y<32:return (x+y)&1  # indexed literals
    if 32<=x<64 and y<32:return x+y*32  # raw fallback
    return 0x07e0 if x>=96 else alternate
alternate=0
wire=bytearray()
def transmit():
    wire.extend(fw.read(reg(UC_ARM_REG_R0),reg(UC_ARM_REG_R1)))
    return 0
hook('get_point',lambda:color(reg(UC_ARM_REG_R0),reg(UC_ARM_REG_R1)))
hook('CDC_Transmit_FS',transmit)
frame=TileFrame()
def capture(base):
    wire.clear()
    fw.set_field('tile_base',0,'I',base)
    fw.set_field('tile_request',0,'I',1)
    fw.set_field('panel_frame',0,'I',fw.address('cOutputBuffer'))
    fw.call('panel_frame_poll',instruction_limit=150_000_000)
    return frame.read(io.BytesIO(wire+b'ch> '))
assert capture(0)[0]==375
expected=b''.join(struct.pack('<H',color(x,y)) for y in range(480) for x in range(800))
assert frame.pixels==expected
assert capture(frame.seq)[0]==0
alternate=1
fw.set_field('capture_dirty',0,'I',4)
assert capture(frame.seq)[0]==1
assert frame.pixels[128:192]==b'\x01\x00'*32
bad=bytearray(wire)
bad[-1]^=1
try:
    frame.seq-=1
    frame.read(io.BytesIO(bad+b'ch> '))
except ValueError: pass
else:raise AssertionError('Checksum error accepted')
assert frame.seq==0
print("Verified raw fallback, indexed literals, key frame, empty and changed deltas, checksum recovery")
