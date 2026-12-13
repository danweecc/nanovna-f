"""Exercise the built-in desktop acquisition commands in the linked ARM firmware."""
import struct
import sys

from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP

fw = Firmware(sys.argv[1])
rows = []
tuned = []


def hook(prefix, handler):
    name = next(k for k in fw.symbols if k.split(".")[0] == prefix)
    fw.hooks[fw.address(name) & ~1] = handler


def transmit():
    rows.append(fw.read(fw.cpu.reg_read(UC_ARM_REG_R0), fw.cpu.reg_read(UC_ARM_REG_R1)).decode())
    return 0


def sample():
    tuned.append(fw.cpu.reg_read(UC_ARM_REG_R0))
    fw.cpu.mem_write(fw.cpu.reg_read(UC_ARM_REG_R3), struct.pack("<II", 0x3f800001, 0x80000000))
    through, = struct.unpack("<I", fw.read(fw.cpu.reg_read(UC_ARM_REG_SP), 4))
    assert fw.cpu.reg_read(UC_ARM_REG_R1) == 4
    assert fw.cpu.reg_read(UC_ARM_REG_R2) == (5 if through else 0)
    if not through:
        return 0
    fw.cpu.mem_write(through, struct.pack("<II", 0x3e9abcde, 0xbebfffff))
    return 0


hook("CDC_Transmit_FS", transmit)
hook("acquire_point", sample)
for name in ["osRecursiveMutexWait", "osRecursiveMutexRelease", "set_frequency"]:
    hook(name, lambda: 0)

# Borrow the display transfer buffer while the emulated renderer is idle.
base = fw.address("lcd_buffer")
fw.cpu.mem_write(base, b"50000\x0050011\x004\x00")
fw.cpu.mem_write(base + 32, struct.pack("<III", base, base + 6, base + 12))
fw.call("cmd_hostscan", 0, 0, base + 32)
fw.call("cmd_hostscan", 0, 3, base + 32)
assert rows == ["hostscan 1\r\n"] + [
    f"{hz} 3f800001 80000000 3e9abcde bebfffff\r\n"
    for hz in [50000, 50003, 50007, 50011]
], rows
print("ARM hostscan capability probe, grid and exact IEEE-754 output passed")

rows.clear()
tuned.clear()
fw.cpu.mem_write(base, b"point\0")
fw.call("cmd_hostscan", 0, 1, base + 32)
for hz in (7140000, 50000, 1000000000):
    fw.cpu.mem_write(base, str(hz).encode() + b"\0")
    fw.call("cmd_hostscan", 0, 1, base + 32)
assert tuned == [7140000, 50000, 1000000000], tuned
assert rows == ["point 1\r\n"] + [
    f"{hz} 3f800001 80000000 3e9abcde bebfffff\r\n" for hz in tuned
], rows
print("ARM independent single-frequency reads passed")


def command(name, *args):
    rows.clear()
    for i, arg in enumerate(args):
        addr = base + 64 + 16*i
        fw.cpu.mem_write(addr, str(arg).encode() + b"\0")
        fw.cpu.mem_write(base + 4*i, struct.pack("<I", addr))
    fw.call("cmd_" + name, 0, len(args), base, instruction_limit=18000000)
    return "".join(rows).splitlines()


tuned.clear()
assert command("hostscan", "limits") == ["limits 1 10000 2700000000"] and not tuned
assert command("hostscan", "s11") == ["s11 1"] and not tuned
assert command("hostscan", "s11", 50000) == ["50000 3f800001 80000000"]
tuned.clear()
grid = [50000 + 999950000*i//63 for i in range(64)]
assert command("hostscan", "s11", 50000, 1000000000, 64) == [
    f"{hz} 3f800001 80000000" for hz in grid]
assert tuned == grid and fw.read_symbol("current_props") == fw.initial_props
assert command("hostscan", "s11", 50000, 1000000000, 65) == ["Invalid grid or mode"]
print("ARM S11-only probe, channel selection, point and batch passed")

tuned.clear()
assert command("hostscan","s11",2147483647,2700000000,3) == [
    f"{hz} 3f800001 80000000" for hz in (2147483647,2423741823,2700000000)]
assert tuned == [2147483647,2423741823,2700000000]

# Saver uses the same three read commands for every segment.
fw.set_field("antenna_dense_count", 0, "<H", 501)
for n, running in [(11, 0), (51, 1), (101, 1)]:
    fw.set_field("sweep_enabled", 0, "B", running)
    lo, hi = (10000, 2700000000) if n == 101 else (50000, 999999999)
    grid = [lo + (hi-lo)*i//(n-1) for i in range(n)]
    tuned.clear()
    assert not command("scan", lo, hi, n)
    assert command("hostscan","limits") == ["limits 1 10000 2700000000"]
    assert tuned == grid
    assert list(map(int, command("frequencies"))) == grid
    for channel, bits in enumerate([(0x3f800001, 0x80000000), (0x3e9abcde, 0xbebfffff)]):
        expected = struct.unpack("<ff", struct.pack("<II", *bits))
        samples = command("data", channel)
        assert len(samples) == n
        for line in samples:
            pair = list(map(float, line.split()))
            assert len(pair) == 2 and all(abs(x-y)<1e-6 for x,y in zip(pair, expected)), line
    assert tuned == grid
    assert fw.read_symbol("current_props") == fw.initial_props
    assert fw.read_symbol("sweep_enabled") == bytes([running])
    assert command("data", 1) == ["S11 only"]
    assert len(command("frequencies")) == 501

assert not command("scan", 50000, 51000, 11)
fw.set_field("uwTick", 0, "<I", 10001)
assert command("data", 1) == ["S11 only"]
for args in [(50000, 51000, 102), (9999, 51000, 11), (50000, 2700000001, 11),
             (50000, 50009, 11), (51000, 50000, 11), (50000, 51000, 1)]:
    tuned.clear()
    assert command("scan", *args) == ["Invalid grid or mode"] and not tuned
print("ARM Saver scans passed for 11, 51 and 101 points, both channels, expiry and range checks")
