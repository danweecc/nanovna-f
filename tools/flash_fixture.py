"""Simulated SPI flash and real linked FatFs for storage regression tests."""
import sys
import struct
from pathlib import Path
from test_storage import Firmware
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_PC

fw = Firmware(sys.argv[1])
if 'clock32_read' in fw.symbols:
    for addr in (0x40002000,0x40006000,0x40021000):
        fw.cpu.mem_map(addr,4096)
    for addr,value in [(0x40021020,0x8103),(0x40002804,0x28),(0x4000281c,3661),
                       (0x40006c04,0x32f2),(0x40006c08,26),(0x40006c0c,12),(0x40006c10,13)]:
        fw.cpu.mem_write(addr,struct.pack('<I',value))

disk = bytearray(Path(sys.argv[2]).read_bytes())
rows = []
reg = fw.cpu.reg_read
def hook(name, handler):
    for k in fw.symbols:
        if k.split('.')[0] == name:
            fw.hooks[fw.address(k)&~1] = handler

writes = []
def flash(write):
    addr,offset,size = map(reg,(UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2))
    assert offset+size <= len(disk)
    if write:
        writes.append((offset//512,size//512))
        disk[offset:offset+size]=fw.read(addr,size)
    else:
        fw.cpu.mem_write(addr,bytes(disk[offset:offset+size]))
    return 1

def transmit():
    rows.append(fw.read(reg(UC_ARM_REG_R0),reg(UC_ARM_REG_R1)).decode().rstrip())
    return 0

hook('CDC_Transmit_FS',transmit)
for name in ('HAL_SPI_DeInit','MX_SPI1_Init','MX_SPI1_Init_SF','osRecursiveMutexWait',
             'osRecursiveMutexRelease','disk_initialize','disk_status','vQueueDelete'):
    hook(name,lambda:0)
for name in ('xQueueCreateMutex','xQueueSemaphoreTake','xQueueGenericSend'):
    hook(name,lambda:1)
# Exercise the physical sector-zero retry separately from the FatFs hooks.
attempts = []
def first_read():
    attempts.append(reg(UC_ARM_REG_R1))
    payload = bytes(512) if len(attempts)==1 else bytes(disk[:512])
    fw.cpu.mem_write(reg(UC_ARM_REG_R0),payload)
    return 1

hook('W25QXX_Read', first_read)
scratch=fw.address('lcd_buffer')
assert fw.call('USER_read',0,scratch,0,1)==0
assert attempts==[0,0] and fw.read(scratch,512)==disk[:512]
assert fw.call('USER_read',0,scratch,0,1)==0 and len(attempts)==3
# Pass actual FatFs traffic through the firmware sector cache.
fw.set_field('disk',4,'<I',fw.address('USER_Driver'))
fw.set_field('Stat',0,'B',0)
hook('W25QXX_Read',lambda:flash(False))
def erase():
    offset=reg(UC_ARM_REG_R0)*4096
    disk[offset:offset+4096]=b'\xff'*4096
    return 1

# Keep the read/modify/write and verification code linked. Only mock the chip.
hook('W25QXX_Erase_Sector',erase)
hook('W25QXX_Write_NoCheck',lambda:flash(True))
base = fw.address('lcd_buffer')
fw.cpu.mem_write(fw.address('USERPath'),b'0:/\0')
