"""Check marker movement and delayed session storage. Pass a writable ELF and optionally --hw32."""
import struct
import sys
from test_storage import Firmware
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
                               UC_ARM_REG_R3, UC_ARM_REG_SP)

files = {}
writes=[]
def boot(settings=None):
    f = Firmware(sys.argv[1])
    for addr in (0x60000000,0x60020000):f.cpu.mem_map(addr,4096)
    if settings is not None:
        f.cpu.mem_write(0x08075000,settings)
    def io():
        slot, copy, addr, size, sp = [f.cpu.reg_read(r) for r in
            (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_SP)]
        assert slot == 2
        if int.from_bytes(f.read(sp, 4), 'little'):
            writes.append(tick)
            files[copy] = f.read(addr, size)
        elif len(files.get(copy, b'')) == size:
            f.cpu.mem_write(addr, files[copy])
        else:
            return 0
        return 1
    f.hooks[f.address('reference_file') & ~1] = io
    f.call('update_frequencies')
    f.call('session_restore')
    return f

tick=0
f=boot()
f.hooks[f.address('HAL_GetTick')&~1]=lambda:tick
f.hooks[f.address('antenna_draw')&~1]=lambda:0
f.call('antenna_set_grid',1000000,11000000,101)
assert f.call('antenna_fix_marker',0,6000000)
bank=f.call('antenna_marker_bank')
f.cpu.mem_map(0x40011000,4096)
for i in range(12):
    tick=2000+i*150
    phases=(2,0,1,3) if '--hw32' in sys.argv else (2,0)
    for phase in phases:
        f.cpu.mem_write(0x40011008,struct.pack('<I',((phase&1)<<7)|((phase&2)<<8)))
        f.call('HAL_GPIO_EXTI_Callback',128 if '--hw32' in sys.argv else 512)
    f.call('ui_process')
    assert struct.unpack('<BHI',f.read(bank,7))[2]==6100000+i*100000
    f.call('ui_process')
assert not writes, writes
tick+=1499
f.call('ui_process')
assert not writes, writes
tick+=1
f.call('ui_process')
assert writes==[tick], writes
f=boot()
assert struct.unpack('<BHI',f.read(f.call('antenna_marker_bank'),7))[2]==7200000
print('Restored final marker.')
