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
assert f.call("antenna_set_grid", 10000, 2700000000, 501)
f.call("update_frequencies")
f.cpu.mem_write(f.address("xRegisteredCommands"),struct.pack("<II",f.address("x_cmd_mset"),0))
scratch = 0x2000ea00
def cmd(s):
    assert len(s)<128
    f.cpu.mem_write(scratch,s.encode()+b"\0")
    reply.clear()
    f.call("FreeRTOS_CLIProcessCommand",scratch,f.address("cOutputBuffer"),384,instruction_limit=5_000_000)
    return reply.decode().strip()

payload = "16354 10000 0 2700000000 17000123 0 0 0 2147483648"
assert encode(decode("MSET1 "+payload)) == list(map(int,payload.split()))
assert cmd("mset 1") == "EMPTY"
original = f.read_symbol("current_props")
menu = f.address("marker_sets_items")
f.set_field("ui_mode",0,"B",1)
f.set_field("menu_stack",0,"<I",menu)
painted = []
hook("draw_menu_button", lambda: painted.append((reg(UC_ARM_REG_R0),reg(UC_ARM_REG_R1))) or 0)
assert f.call("menu_disabled",menu,1)
f.set_field("marker_table",0,"B",1)
assert cmd("mset 2 "+payload+" !") == "OK"
assert painted == [(menu,1)] and not f.call("menu_disabled",menu,1)
assert cmd("mset 2") == "MSET1 "+payload and files
assert cmd("mset 1") == cmd("mset 3") == "EMPTY"
for bad in (payload.replace("16354","16355"), payload.replace("10000","9999"),
            payload.replace("2700000000","2700000001"),payload.replace("17000123","-20")):
    assert cmd("mset 2 "+bad+" !") == "ERR"
assert cmd("mset 2 "+payload) == "ERR"
assert cmd("mset 4") == "ERR"
fail = True
assert cmd("mset 2 "+payload.replace("17000123","17000124")+" !") == "ERR"
assert cmd("mset 2") == "MSET1 "+payload
assert cmd("mset 1 "+payload+" !") == "ERR"
assert painted == [(menu,1)] and f.call("menu_disabled",menu,0)
assert f.read_symbol("current_props")==original

# Retry immediately after a storage failure with Studio's eight manual pins.
fail = False
pins = "0 3573000 7074000 10136000 14074000 18100000 21074000 24915000 28074000"
assert cmd("mset 1 "+pins+" !") == "OK"
assert painted == [(menu,1),(menu,0)] and not f.call("menu_disabled",menu,0)
assert cmd("mset 1") == "MSET1 "+pins
assert f.read_symbol("current_props")==original
f = Firmware(sys.argv[1])
hook("reference_file", reference)
hook("CDC_Transmit_FS", lambda: reply.extend(f.read(reg(UC_ARM_REG_R0),reg(UC_ARM_REG_R1))) or 0)
for name in ("osRecursiveMutexWait","osRecursiveMutexRelease"):
    hook(name, lambda: 0)
f.cpu.mem_write(f.address("xRegisteredCommands"),struct.pack("<II",f.address("x_cmd_mset"),0))
f.call("update_frequencies")
f.call("session_restore")
assert f.read_symbol("marker_table")[0]==1
assert f.call("antenna_points")==501
for i in range(501):
    # Firmware.call interprets R0 as signed by default.
    assert (f.call("antenna_frequency",i)&0xffffffff)==10000+2699990000*i//500
assert cmd("mset 1") == "MSET1 "+pins
assert cmd("mset 2") == "MSET1 "+payload
assert cmd("mset 3") == "EMPTY"
print("Passed preset export, verified import, slot isolation, invalid records and storage-write failure.")


# The Marker Sets page must show the preset frequencies even on a coarse sweep.
for name in ("nt35510_fill", "nt35510_bulk", "menu_text_at"):
    hook(name, lambda: 0)
numbers = []
def record_number():
    numbers.append(f.read(reg(UC_ARM_REG_R2), 16).split(b"\0")[0].decode())
    return 0
hook("number_at", record_number)
f.set_field("ui_mode",0,"B",1)
f.set_field("menu_stack",0,"I",f.address("marker_sets_items"))
for count in (101,501):
    assert f.call("antenna_set_grid",50000,1000000000,count)
    if count==101:
        f.call("use_marker_set",0)
    f.call("antenna_complete",1000,instruction_limit=10000000)
    numbers.clear()
    f.call("draw_marker_rows",1)
    assert numbers[::2] == [f"{int(hz)/1e6:.6f}" for hz in pins.split()[1:]], numbers
    assert all(value.startswith("~") for value in numbers[1::2]), numbers
    if count==101:
        continue
    assert f.call("antenna_set_grid",3573000,30000000,count)
    f.call("antenna_complete",1000,instruction_limit=10000000)
    numbers.clear()
    f.call("draw_marker_rows",1)
    assert numbers[0]=="3.573000" and not numbers[1].startswith("~"), numbers
print("Passed FT8 marker labels and nearest-sample indicators at 101 and 501 points.")

# M2 is between samples. Infinity must occupy its own full-width column.
f.cpu.mem_write(f.address("ratios"),struct.pack("<e",float("inf"))*501)
symbols = []
def record_column():
    if f.read(reg(UC_ARM_REG_R0),2)==b"\x19\0":
        symbols.append(reg(UC_ARM_REG_R1))
    return 0
hook("marker_column",record_column)
f.call("draw_marker_rows",1)
assert len(symbols)==8 and len(set(symbols))==1
f.call("antenna_marker_readout",1,scratch,12)
assert f.read(scratch,2)==b"\x19\0"
print("Passed standalone infinity in all eight rows and the chart readout.")
