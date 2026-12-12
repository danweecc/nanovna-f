"""Exercise complete preset commands through the linked ARM CLI."""
import struct
import sys

from marker_sets import encode, decode
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP

f = Firmware(sys.argv[1])
def hook(name, fn):
    key = next(k for k in f.symbols if k.split(".")[0] == name)
    f.hooks[f.address(key) & ~1] = fn

def reg(n):
    return f.cpu.reg_read(n)

reply = bytearray()
hook("CDC_Transmit_FS", lambda: reply.extend(f.read(reg(UC_ARM_REG_R0),reg(UC_ARM_REG_R1))) or 0)
for name in ("osRecursiveMutexWait","osRecursiveMutexRelease"):
    hook(name, lambda: 0)
files = {}
fail = False
def reference():
    _,copy,addr,n = map(reg,(UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3))
    if int.from_bytes(f.read(reg(UC_ARM_REG_SP),4),"little"):
        if fail: return 0
        files[copy] = f.read(addr,n)
    elif len(files.get(copy,b"")) == n:
        f.cpu.mem_write(addr, files[copy])
    else: return 0
    return 1
hook("reference_file", reference)
f.set_field("session_ready",0,"B",1)
assert f.call("antenna_set_grid", 50000, 1000000000, 101)
f.call("update_frequencies")
f.cpu.mem_write(f.address("xRegisteredCommands"),struct.pack("<II",f.address("x_cmd_mset"),0))
scratch = 0x2000ea00
def cmd(s):
    assert len(s)<128
    f.cpu.mem_write(scratch,s.encode()+b"\0")
    reply.clear()
    f.call("FreeRTOS_CLIProcessCommand",scratch,f.address("cOutputBuffer"),384,instruction_limit=5_000_000)
    return reply.decode().strip()

payload = "16354 50000 0 1000000000 17000123 0 0 0 1000000000"
assert encode(decode("MSET1 "+payload)) == list(map(int,payload.split()))
assert cmd("mset 1") == "EMPTY"
original = f.read_symbol("current_props")
menu = f.address("marker_sets_items")
f.set_field("ui_mode",0,"B",1)
f.set_field("menu_stack",0,"<I",menu)
painted = []
hook("draw_menu_button", lambda: painted.append((reg(UC_ARM_REG_R0),reg(UC_ARM_REG_R1))) or 0)
assert f.call("menu_disabled",menu,1)
assert cmd("mset 2 "+payload+" !") == "OK"
assert painted == [(menu,1)] and not f.call("menu_disabled",menu,1)
assert cmd("mset 2") == "MSET1 "+payload and files
assert cmd("mset 1") == cmd("mset 3") == "EMPTY"
for bad in (payload.replace("16354","16355"), payload.replace("50000","49999"),
            payload.replace("1000000000","1000000001"),payload.replace("17000123","-20")):
    assert cmd("mset 2 "+bad+" !") == "ERR"
assert cmd("mset 2 "+payload) == "ERR"
assert cmd("mset 4") == "ERR"
fail = True
assert cmd("mset 2 "+payload.replace("17000123","17000124")+" !") == "ERR"
assert cmd("mset 2") == "MSET1 "+payload
assert cmd("mset 1 "+payload+" !") == "ERR"
assert painted == [(menu,1)] and f.call("menu_disabled",menu,0)
assert f.read_symbol("current_props")==original
print("Passed preset export, verified import, slot isolation, invalid records and storage-write failure.")
