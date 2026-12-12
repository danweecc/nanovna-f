"""Exercise remote panel commands and input on the linked Cortex-M3 firmware."""
import struct
import sys
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1

fw=Firmware(sys.argv[1])
base=fw.address("lcd_buffer")
wire=bytearray()
def hook(name,handler):
    addr=next(fw.address(k) for k in fw.symbols if k.split(".")[0]==name)
    fw.hooks[addr&~1]=handler
def tx():
    wire.extend(fw.read(fw.cpu.reg_read(UC_ARM_REG_R0),fw.cpu.reg_read(UC_ARM_REG_R1)))
    return 0
hook("CDC_Transmit_FS",tx)
def command(*args):
    wire.clear()
    for i,arg in enumerate(args):
        text=base+32+i*32
        fw.cpu.mem_write(text,str(arg).encode()+bytes(1))
        fw.cpu.mem_write(base+4*i,struct.pack("<I",text))
    fw.call("cmd_capture",fw.address("cOutputBuffer"),len(args),base)
    return wire.decode().strip()

assert command("panel")=="panel 1"
for portrait,w,h in [(0,800,480),(1,480,800)]:
    fw.set_field("panel_portrait",0,"B",portrait)
    assert command(w,0)=="Busy" and command(0,h)=="Busy"
    assert command(w-1,h-1)=="OK" and command(0,0)=="Busy"
    assert fw.call("touch_check")==2
    fw.call("touch_position",base,base+4)
    assert struct.unpack("<ii",fw.read(base,8))==(w//2-1,h//2-1)
    assert fw.call("touch_check")==3

for key,event in [(-1,16),(-2,32),(-3,1),(-4,1)]:
    assert command(key,0)=="OK"
    assert fw.call("btn_check")==event
    if key==-4: assert fw.call("btn_wait_release")==4
assert command(-5,0)=="Busy"
# A pending frame can run inside a keypad's touch poll without taking the UI mutex.
# Abort the transmission at its header, as on disconnect, and check ownership cleanup.
hook("CDC_Transmit_FS",lambda:1)
fw.set_field("panel_frame",0,"I",fw.address("cOutputBuffer"))
fw.call("panel_frame_poll")
assert not any(fw.read_symbol("panel_frame")) and not any(fw.read_symbol("panel_streaming"))
print("ARM panel probe, bounds, portrait/landscape coordinates, press/release, lever keys and frame cleanup passed")
