"""Replay raw HW3.1 samples through the linked 1 MHz standard guard."""
import struct
import sys
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0

fw = Firmware(sys.argv[1])
def tune():
    assert fw.cpu.reg_read(UC_ARM_REG_R0) == 1_000_000
    return 0

def acquire():
    z = samples.pop(0)
    fw.cpu.mem_write(fw.cpu.reg_read(UC_ARM_REG_R0), struct.pack("<ff", z.real, z.imag))
    return 0

fw.hooks[fw.address("set_frequency") & ~1] = tune
for name in ("tlv320aic3204_select_in3", "wait_dsp"):
    fw.hooks[fw.address(name) & ~1] = lambda: 0
fw.hooks[fw.address("calculate_gamma") & ~1] = acquire
load, opened, short = .00054-.00005j, .6282-.00059j, -.83737+.00194j
for typ, actual in enumerate((load, opened, short)):
    for source in (load, opened, short):
        samples = [source]*3
        result = fw.call("check_port1_standard", typ)
        assert result == (1 if source == actual else 2+(load, opened, short).index(source)), (typ, source, result)
        assert not samples
    for suspect in (.25, -.38, 1j, float("nan"), float("inf")):
        samples = [suspect]*3
        assert fw.call("check_port1_standard", typ) == 5
    samples = [actual, actual, (opened, short, load)[typ]]
    assert fw.call("check_port1_standard", typ) == 5
    radius = (.14,.27,.34)[typ]
    for direction in (1,-1,1j,-1j):
        samples = [actual+direction*radius*.95]*3
        assert fw.call("check_port1_standard", typ) == 1
        samples = [actual+direction*radius*1.05]*3
        assert fw.call("check_port1_standard", typ) != 1
print("Passed measured standards, mismatches, tolerance, unstable and invalid inputs.")

# Replay the user's 501-point HF setup through CAL and verify a failed
# SHORT attempt preserves the captured OPEN and leaves SHORT selected.
from unicorn.arm_const import UC_ARM_REG_R3, UC_ARM_REG_SP
for name in ("draw_menu","menu_move_back"):
    fw.hooks[fw.address(name)&~1] = lambda: 0
def point():
    grid.append(fw.cpu.reg_read(UC_ARM_REG_R0))
    fw.cpu.mem_write(fw.cpu.reg_read(UC_ARM_REG_R3), struct.pack("<ff", z.real,z.imag))
    through, = struct.unpack("<I", fw.read(fw.cpu.reg_read(UC_ARM_REG_SP),4))
    if through:
        fw.cpu.mem_write(through, struct.pack("<ff", 1.0 if step==4 else .01, 0.0))
    return 0
fw.hooks[fw.address("acquire_point")&~1] = point
assert fw.call("antenna_set_grid",1000000,30000000,501)
for z,step,mask,rejected in [(opened,1,2,False),(opened,1,2,True),(short,2,6,False),(load,2,7,False)]:
    samples=[z]*3
    grid=[]
    before=fw.read_symbol("current_props")
    fw.call("menu_capture_standard",0,instruction_limit=5000000)
    assert not samples
    assert int.from_bytes(fw.read_symbol("cal_step"),"little")==step
    assert int.from_bytes(fw.read_symbol("cal_captured"),"little")==mask
    status = struct.unpack_from("<H",fw.read_symbol("current_props"),14)[0]
    assert bool(status & 256) == (mask==7)
    if rejected:
        assert not grid and before==fw.read_symbol("current_props")
    else:
        assert grid==[1000000+58000*i for i in range(501)]
print("Passed 501-point guided OPEN, swapped-standard rejection, SHORT retry and LOAD.")

for mode, count, order in ((0,101,[0,1,2]), (1,501,[2,0,1]), (1,101,[1,2,0]),
                           (2,101,[0,1,2,3,4]), (2,101,[4,3,1,0,2])):
    fw.set_field("instrument_mode",0,"B",mode)
    assert fw.call("antenna_set_grid",10000,2700000000,count)
    for i,step in enumerate(order):
        fw.set_field("cal_step",0,"<I",step)
        z = (opened,short,load,load,load)[step]
        samples = [z]*3 if step!=4 else []
        grid = []
        fw.call("menu_capture_standard",0,instruction_limit=5000000)
        assert not samples and len(grid)==count
        status = struct.unpack_from("<H",fw.read_symbol("current_props"),14)[0]
        complete = i+1==len(order)
        assert bool(status & 256)==complete, (mode,step,status)
        if complete:
            assert status>>10 == (31 if mode==2 else 7)
            assert status & 0x60 == 0x60
            for raw, expected in ((opened,1), (short,1), (load,0)):
                scratch = 0x2000ea00
                fw.cpu.mem_write(scratch,struct.pack("<ff",raw.real,raw.imag))
                fw.call("sweep_correct_s11",count-1,scratch)
                value = complex(*struct.unpack("<ff",fw.read(scratch,8)))
                assert abs(abs(value)-expected)<.002, (count,mode,raw,value)
            if mode==2:
                assert status & 0x80
print("Passed automatic SWR, Smith and Transmission correction, including reordered standards.")
