"""Replay raw HW3.1 samples through the linked 1 MHz standard guard."""
import struct
import sys
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R3

fw = Firmware(sys.argv[1])
def acquire():
    assert fw.cpu.reg_read(UC_ARM_REG_R0) == 1_000_000
    z = samples.pop(0)
    fw.cpu.mem_write(fw.cpu.reg_read(UC_ARM_REG_R3), struct.pack("<ff", z.real, z.imag))
    return 0

fw.hooks[fw.address("acquire_point") & ~1] = acquire
def probe(typ):
    return fw.call("guarded_probe", typ, fw.address("probes"), 0)

load, opened, short = .00054-.00005j, .6282-.00059j, -.83737+.00194j
for typ, actual in enumerate((load, opened, short)):
    for source in (load, opened, short):
        samples = [source]*3
        result = probe(typ)
        assert result == (1 if source == actual else 2+(load, opened, short).index(source)), (typ, source, result)
        assert not samples
    for suspect in (.25, -.38, 1j, float("nan"), float("inf")):
        samples = [suspect]*3
        warning = (suspect == .25 and typ != 2) or (suspect == -.38 and typ == 2)
        assert probe(typ) == (6 if warning else 5)
    samples = [actual, actual, (opened, short, load)[typ]]
    assert probe(typ) == 5
    radius = (.14,.27,.34)[typ]
    for direction in (1,-1,1j,-1j):
        samples = [actual+direction*radius*.95]*3
        assert probe(typ) == 1
        samples = [actual+direction*radius*1.05]*3
        assert probe(typ) != 1
print("Passed measured standards, mismatches, tolerance, unstable and invalid inputs.")

# A conflicting pair must be blocked in either capture order, even
# during an explicit override.
for a,b,x,y in [(0,1,.135,.25),(0,2,.16,-.3),(1,2,.3+.5j,-.4+.5j)]:
    for first,second,u,v in [(a,b,x,y),(b,a,y,x)]:
        fw.set_field("probes",4*first,"<h",round(u.real*1000))
        fw.set_field("probes",4*first+2,"<h",round(u.imag*1000))
        samples = [v]*3
        fw.set_field("cal_accept_once",0,"B",1)
        assert fw.call("guarded_probe",second,fw.address("probes"),1<<first)==7
        fw.set_field("cal_accept_once",0,"B",0)
print("Passed relative checks on all three pairs in both orders.")

# Replay the user's 501-point HF setup through CAL and verify a failed
# SHORT attempt preserves the captured OPEN and leaves SHORT selected.
from unicorn.arm_const import UC_ARM_REG_SP
for name in ("draw_menu","menu_move_back"):
    fw.hooks[fw.address(name)&~1] = lambda: 0
def point():
    if samples:
        return acquire()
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

# Exercise both menus, including a fresh probe on each decision.
def decisions(hz):
    f = Firmware(sys.argv[1])
    f.hooks[f.address("draw_menu")&~1] = lambda: 0
    if "session_poll" in f.symbols:  # omitted in read-only builds
        f.hooks[f.address("session_poll")&~1] = lambda: 0
    assert f.call("antenna_set_grid", 1000000, 30000000, 101)
    f.set_field("ui_mode",0,"B",1)
    f.set_field("menu_current_level",0,"B",1)
    f.set_field("menu_stack",0,"<I",f.address("lcr_items" if hz else "menu_calop"))
    f.set_field("menu_stack",4,"<I",f.address("lcr_cal_items" if hz else "menu_cal_step"))
    f.set_field("lcr_running",0,"<I",1)
    f.set_field("lcr_hz",0,"<I",hz or 1000000)

    def sample():
        freq = f.cpu.reg_read(UC_ARM_REG_R0)
        if len(calls)<3:
            assert freq == 1000000
        elif hz:
            assert freq == hz
        calls.append(freq)
        f.cpu.mem_write(f.cpu.reg_read(UC_ARM_REG_R3),struct.pack("<ff",value.real,value.imag))
        return 0
    f.hooks[f.address("acquire_point")&~1] = sample
    def snapshot():
        return tuple(f.read_symbol(k) for k in ("fixture","fixture_bank","fixture_mask",
                                                "current_props","cal_captured","probes"))

    def press(row, reading, mask, warning=False, commit=False):
        nonlocal value
        value = reading
        calls.clear()
        before = snapshot()
        f.call("menu_invoke",row,instruction_limit=5000000)
        assert f.read_symbol("menu_current_level")[0] == (2 if warning else 0 if not hz and mask==7 else 1), (hz,row,value)
        assert f.read_symbol("fixture_mask" if hz else "cal_captured")[0] == mask
        assert not f.read_symbol("cal_accept_once")[0]
        if warning:
            assert f.read(f.address("menu_stack")+8,4)==struct.pack("<I",f.address("guard_items"))
        if commit:
            assert len(calls)==3+(8 if hz else 101), len(calls)
        else:
            assert before==snapshot()
            assert len(calls)==(0 if reading is None else 3)
    value, calls = None, []
    press(0,.25,0,True)
    press(2,None,0)                  # Back
    press(0,.25,0,True)
    press(0,.25,0,True)              # Retry still needs a decision
    press(1,.34,0,True)              # changed reading cannot inherit consent
    press(1,short,0)                 # wrong standard cannot be forced
    press(0,.25,0,True)
    press(1,.26,2,commit=True)
    press(1 if hz else 0,short,6,commit=True)
    press(2 if hz else 0,.135,6)     # nominal LOAD too close to weak OPEN
    press(2 if hz else 0,load,7,commit=True)
    if not hz:
        assert struct.unpack_from("<H",f.read_symbol("current_props"),14)[0]&256
    else:
        press(0,.25,7,True)
        press(2,None,7)              # keep the complete fixture
        press(0,.3+.5j,7,True)
        press(1,.3+.5j,2,commit=True)
        press(1,-.4+.5j,2)           # reflections in the same direction
        press(1,short,6,commit=True)
        press(2,.16,6,True)
        press(1,.16,7,commit=True)

for hz in (0,100000,1000000,10000000):
    decisions(hz)
print("Passed warning decisions, relative checks and preservation in both guides.")
