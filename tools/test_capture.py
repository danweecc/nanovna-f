"""Test RGB565 USB framing, PNG compression and physical screenshot actions."""
import io
import struct
from PIL import Image
from unicorn import UC_HOOK_CODE, UC_HOOK_MEM_READ
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
from flash_fixture import fw, hook, reg, base, disk
from capture_usb import read_frame

cpu=fw.cpu
for addr in (0x60000000,0x60020000,0xa0000000):
    cpu.mem_map(addr,4096)
timing=0xa0000004
cpu.mem_write(timing,b'\x02\x05\x00\x10')
fw.set_field('mutex',0,'I',1)
# Test actual LCD address, dummy read and RGB packing before substituting pixels.
reads=[0xabcd,0xcd91,0x479a]
def bus(cpu,access,addr,size,value,data):
    cpu.mem_write(addr,struct.pack('<H',reads.pop(0)))
watch=cpu.hook_add(UC_HOOK_MEM_READ,bus,begin=0x60020000,end=0x60020001)
assert fw.call('get_point',799,479)==(0xc800|(0x90<<3)|8) and not reads
cpu.hook_del(watch)

pixels=0
def pixel():
    global pixels
    x,y=reg(UC_ARM_REG_R0),reg(UC_ARM_REG_R1)
    assert y*width+x==pixels and x<width
    pixels+=1
    return pattern[x] if y%16==0 else (0xffff if y%2 else 0)
def expected(x,y):
    return pattern[x] if y%16==0 else (0xffff if y%2 else 0)
def rgb(c):
    r,g,b=c>>11,c>>5&63,c&31
    return bytes([(r<<3)|(r>>2),(g<<2)|(g>>4),(b<<3)|(b>>2)])
pattern=[0xf800,0x07e0,0x001f,0xffff,0]+[(x*33793)&65535 for x in range(795)]
# Include every possible run length, including the full 258 byte code.
for i in range(86):
    pattern[i+6]=0xc618
wire=bytearray()
events=[]
def transmit():
    wire.extend(fw.read(reg(UC_ARM_REG_R0),reg(UC_ARM_REG_R1)))
    return 0
hook('get_point',pixel)
hook('CDC_Transmit_FS',transmit)
hook('osRecursiveMutexWait',lambda:events.append('lock') or 0)
hook('osRecursiveMutexRelease',lambda:events.append('release') or 0)
if 'beep_open' in fw.symbols:
    hook('beep_open',lambda:events.append(reg(UC_ARM_REG_R0)) or 0)
else:
    # Inlined beep_open stores the duration before driving either PWM.
    hook('HAL_TIM_PWM_Start',lambda:0)
    from unicorn import UC_HOOK_MEM_WRITE
    cpu.mem_map(0x40000000,4096)
    at=fw.address('g_BeepMs')
    cpu.hook_add(UC_HOOK_MEM_WRITE,lambda cpu,access,addr,size,val,data:events.append(val),begin=at,end=at+3)
hook('osDelay',lambda:0)
hook('vTaskDelay',lambda:0)
hook('btn_wait_release',lambda:4)
# Only trap intercepted function entries, not every instruction of DEFLATE.
cpu.hook_del(fw.dispatch_handle)
for addr in fw.hooks:
    cpu.hook_add(UC_HOOK_CODE,fw.dispatch,begin=addr,end=addr)
def saved(i):
    # Read the FAT16 cluster chain independently of any inlined FatFs calls.
    sector,spc,reserved,fats,entries=struct.unpack_from('<HBHBH',disk,11)
    first=reserved+fats*struct.unpack_from('<H',disk,22)[0]+(entries*32+sector-1)//sector
    offset=disk.index(f'SC{i:04}  PNG'.encode())
    cluster,size=struct.unpack_from('<HI',disk,offset+26)
    data=bytearray()
    seen=set()
    while cluster<0xfff8:
        assert 2<=cluster<0xfff0 and cluster not in seen
        seen.add(cluster)
        start=(first+(cluster-2)*spc)*sector
        assert start+spc*sector<=len(disk)
        data.extend(disk[start:start+spc*sector])
        cluster=struct.unpack_from('<H',disk,reserved*sector+2*cluster)[0]
    assert len(data)>=size
    return bytes(data[:size])

for index,(width,height) in enumerate([(800,480),(480,800)],1):
    fw.set_field('panel_portrait',0,'B',index-1)
    wire.clear()
    events.clear()
    pixels=0
    fw.call('cmd_capture',fw.address('cOutputBuffer'),0,0,instruction_limit=50_000_000)
    assert events==['lock','release'] and pixels==384000
    assert fw.read(timing,4)==b'\x02\x05\x00\x10'
    img=read_frame(io.BytesIO(b'capture\r\n'+wire+b'ch> '))
    assert img.size==(width,height)
    assert list(img.getdata())[:3]==[(255,0,0),(0,255,0),(0,0,255)]
    wire[201]^=1
    try:read_frame(io.BytesIO(wire+b'ch> '))
    except ValueError:pass
    else:raise AssertionError('accepted corrupted frame')
    events.clear()
    pixels=0
    assert fw.call('screenshot_press',instruction_limit=250_000_000)==1
    assert pixels==384000 and events==[85],(pixels,events)
    assert fw.read(timing,4)==b'\x02\x05\x00\x10'
    data=saved(index)
    if 'clock32_read' in fw.symbols:
        off=disk.index(f'SC{index:04}  PNG'.encode())
        assert struct.unpack_from('<I',disk,off+22)[0]==(46<<25|12<<21|13<<16|1<<11|1<<5)
    if index==1:original=data
    else:assert saved(1)==original
    Image.open(io.BytesIO(data)).verify()
    image=Image.open(io.BytesIO(data))
    assert image.size==(width,height)
    assert image.tobytes()==b''.join(rgb(expected(x,y)) for y in range(height) for x in range(width))
    print('Passed',img.size,'USB and lossless PNG',len(data),'bytes')
hook('CDC_Transmit_FS',lambda:1 if pixels else 0)
events.clear()
pixels=0
fw.call('cmd_capture',fw.address('cOutputBuffer'),0,0)
assert pixels==192 and events==['lock','release']
assert fw.read(timing,4)==b'\x02\x05\x00\x10'
events.clear()
disk[:512]=bytes(512)
assert fw.call('screenshot_press')==1 and events==[65,85],events
print('Passed failed transmission cleanup and storage failure beeps.')
