"""Exercise base11 acquisition, SOL, both references and slot I/O in the linked image."""
import argparse
import math
import struct
from test_storage import Firmware, FIRST_SLOT, SLOT_SIZE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R3

def check_channels(elf):
    from unicorn.arm_const import UC_ARM_REG_SP, UC_ARM_REG_R1, UC_ARM_REG_R2
    fw=Firmware(elf)
    fw.hooks[fw.address('si5351_enable_output')&~1]=lambda:0
    for name in ('HAL_GPIO_WritePin','ui_process','osRecursiveMutexWait','osRecursiveMutexRelease'):
        if name not in fw.symbols:
            name, = [key for key in fw.symbols if key.startswith(name+'.')]
        fw.hooks[fw.address(name)&~1]=lambda:0
    calls=[]
    reflection=.2+0j
    def acquire():
        ptr=struct.unpack('<I',fw.read(fw.cpu.reg_read(UC_ARM_REG_SP),4))[0]
        r,t=(fw.cpu.reg_read(reg) for reg in (UC_ARM_REG_R1,UC_ARM_REG_R2))
        calls.append((r,t,bool(ptr)))
        fw.cpu.mem_write(fw.cpu.reg_read(UC_ARM_REG_R3),struct.pack('<ff',reflection.real,reflection.imag))
        if ptr: fw.cpu.mem_write(ptr,struct.pack('<ff',.4,-.125))
        return 0
    fw.hooks[fw.address('acquire_point')&~1]=acquire
    for count in (2,100,101,102,501,101):
        assert fw.call('antenna_set_grid',50_000,1_000_000_000,count)
        calls.clear()
        fw.call('sweep')
        assert calls==[(4,0,False)]*count
    # A point-count edit and a pending redraw arrive in the same input event.
    # The current sweep must yield to app_loop before requesting any new-grid sample.
    def change_points():
        fw.set_field('antenna_dense_count',0,'<H',501)
        fw.set_field('redraw_requested',0,'B',1)
        return 0
    calls.clear()
    fw.hooks[fw.address('ui_process')&~1]=change_points
    fw.call('sweep')
    assert len(calls)==1
    fw.set_field('antenna_dense_count',0,'<H',0)
    fw.hooks[fw.address('ui_process')&~1]=lambda:0
    fw.set_field('sweep_enabled',0,'B',0)
    for standard in (3,4):
        calls.clear()
        fw.call('cal_collect',standard)
        assert calls==[(4,5,True)]*101
        start=fw.address('current_props')+16+101*4+standard*101*8
        assert fw.read(start,101*8)==struct.pack('<ff',.4,-.125)*101
    # Guided capture waits for CAL and acquires the connected standard while paused.
    fw.hooks[fw.address('draw_menu')&~1]=lambda:0
    fw.set_field('ui_mode',0,'B',1)
    fw.set_field('menu_stack',0,'<I',fw.address('menu_calop'))
    fw.call('menu_calop_cb',0)
    assert fw.call('cal_guide_open')
    # Accept ordinary magnitude and phase spread, refuse values in the gaps.
    for standard,center,radius in ((0,.0,.14),(1,.63,.27),(2,-.84,.34)):
        for direction in (-1,1,1j,-1j):
            reflection=center+.98*radius*direction
            assert fw.call('cal_capture_guided',standard,1)==1
            before=fw.read_symbol('current_props')
            reflection=center+1.02*radius*direction
            assert fw.call('cal_capture_guided',standard,1)!=1
            assert fw.read_symbol('current_props')==before
    for step,standard in enumerate((1,2,0)):
        calls.clear()
        assert int.from_bytes(fw.read_symbol('cal_step'),'little')==step
        previous=fw.read_symbol('current_props')
        mask=fw.read_symbol('cal_captured')
        for wrong in ({.00145,.6282,-.8374,.25}-{(.00145,.6282,-.8374)[standard]}):
            depth=fw.read_symbol('menu_current_level')
            reflection=wrong
            fw.call('menu_capture_standard',0)
            assert fw.read_symbol('current_props')==previous
            if fw.read_symbol('menu_current_level')!=depth:
                assert wrong==.25
                fw.call('menu_invoke',2)  # dismiss the outlier warning
            assert fw.read_symbol('cal_captured')==mask
            assert int.from_bytes(fw.read_symbol('cal_step'),'little')==step
        calls.clear()
        reflection=(.00145,.6282,-.8374)[standard]
        fw.call('menu_capture_standard',0)
        assert calls==[(4,0,False)]*104
        start=fw.address('current_props')+16+101*4+standard*101*8
        assert fw.read(start,101*8)==struct.pack('<ff',reflection.real,reflection.imag)*101
    assert int.from_bytes(fw.read_symbol('cal_captured'),'little')==7
    assert struct.unpack_from('<H',fw.read_symbol('current_props'),14)[0] & 256
    # test_cal_guard.py exercises all five guided steps in Transmission mode.
    fw.set_field('ui_mode',0,'B',0)
    fw.set_field('sweep_enabled',0,'B',1)
    fw.call('menu_measurement_cb',2)
    calls.clear()
    fw.call('sweep')
    assert calls==[(4,5,True)]*101
    assert fw.read_symbol('through_data_ready')==bytes([1])

def check(elf, writable):
    check_channels(elf)
    fw=Firmware(elf)
    fw.hooks[fw.address('si5351_enable_output')&~1]=lambda:0
    for name in ('HAL_GPIO_WritePin','ui_process'):
        fw.hooks[fw.address(name)&~1]=lambda:0
    lo,hi=50000,1000000000
    n=501
    assert fw.call('antenna_set_grid',lo,hi,n)
    grid=[lo+(hi-lo)*i//(n-1) for i in range(n)]
    seen=[]
    model=lambda i:0j
    def acquire():
        i=len(seen)
        hz=fw.cpu.reg_read(UC_ARM_REG_R0)
        if hz==1_000_000:
            z=(.00145-.0001j,.6282+.0004j,-.8374+.0006j)[standard]
            fw.cpu.mem_write(fw.cpu.reg_read(UC_ARM_REG_R3),struct.pack('<ff',z.real,z.imag))
            return 0
        assert hz==grid[i]
        seen.append(hz)
        z=model(i)
        fw.cpu.mem_write(fw.cpu.reg_read(UC_ARM_REG_R3),struct.pack('<ff',z.real,z.imag))
        return 0
    fw.hooks[fw.address('acquire_point')&~1]=acquire
    def run(fn):
        nonlocal model
        model=fn
        seen.clear()
        fw.call('sweep')
        assert seen==grid
    # A touch during a USB sweep must release the lock and leave the event pending.
    events=[]
    def interrupt():
        events.append('sample')
        fw.set_field('operation_requested',0,'B',2)
        return 0
    def record(event):
        def callback():
            events.append(event)
            return 0
        return callback
    for symbol,event in [('osRecursiveMutexWait','lock'),('osRecursiveMutexRelease','unlock'),('CDC_Transmit_FS','report')]:
        if symbol not in fw.symbols:
            symbol, = [key for key in fw.symbols if key.startswith(symbol+'.')]
        fw.hooks[fw.address(symbol)&~1]=record(event)
    fw.hooks[fw.address('acquire_point')&~1]=interrupt
    argv=fw.address('lcd_buffer')+4096-16
    fw.cpu.mem_write(argv,struct.pack('<II',argv+8,argv+10)+b'4\x000\x00')
    fw.set_field('sweep_enabled',0,'B',0)
    fw.call('cmd_settletest',0,2,argv)
    assert fw.read_symbol('sweep_enabled')==bytes([0])
    fw.set_field('sweep_enabled',0,'B',1)
    assert events==['lock','sample','unlock','report'],events
    assert fw.read_symbol('operation_requested')==b'\x02'
    fw.set_field('operation_requested',0,'B',0)
    fw.hooks[fw.address('acquire_point')&~1]=acquire
    # Independently model the three standards and a DUT at every RF point.
    ed=.03+.01j
    es=.06-.03j
    er=.85+.06j
    def raw(g):return ed+er*g/(1-es*g)
    def open_std(i):
        z=2*math.pi*grid[i]*50e-15*50
        return (1-1j*z)/(1+1j*z)
    for standard,fn in [(0,lambda i:0),(1,open_std),(2,lambda i:-1)]:
        run(lambda i:raw(fn(i)))
        assert fw.call('antenna_collect',standard)
        seen.clear()
        assert fw.call('cal_capture_guided',standard,standard==0)==1
        assert seen==grid
    assert fw.call('antenna_finish_cal',instruction_limit=12_000_000)
    run(lambda i:raw(.1+.4*i/500+.1j))
    addr=fw.address('lcd_buffer')
    for i in (0,100,101,250,499,500):
        fw.call('antenna_read_sample',i,addr)
        z=complex(*struct.unpack('<ff',fw.read(addr,8)))
        assert abs(z-(.1+.4*i/500+.1j))<.002,(i,z)
    files={}
    from unicorn.arm_const import UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_SP
    def file_io():
        slot,copy,buf,size=[fw.cpu.reg_read(r) for r in (UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3)]
        write,=struct.unpack('<I',fw.read(fw.cpu.reg_read(UC_ARM_REG_SP),4))
        if write:files[slot,copy]=fw.read(buf,size)
        elif len(files.get((slot,copy),b''))==size:fw.cpu.mem_write(buf,files[slot,copy])
        else:return 0
        return 1
    fw.hooks[fw.address('reference_file')&~1]=file_io
    assert fw.call('antenna_reference',0,0)
    run(lambda i:raw(.4-.25*i/500+.02j))
    assert fw.call('antenna_reference',1,0)
    assert not files  # Capture only takes a snapshot in RAM.
    if writable:
        for slot in (0,1):
            assert fw.call('antenna_ref_action_ready',slot,4)
            fw.hooks[fw.address('reference_file')&~1]=lambda:0
            assert not fw.call('antenna_reference',slot,4)
            assert fw.call('antenna_ref_visible',slot)
            def damaged_readback():
                result=file_io()
                write,=struct.unpack('<I',fw.read(fw.cpu.reg_read(UC_ARM_REG_SP),4))
                if not write and result:
                    fw.cpu.mem_write(fw.cpu.reg_read(UC_ARM_REG_R2),bytes(4))
                return result
            fw.hooks[fw.address('reference_file')&~1]=damaged_readback
            assert not fw.call('antenna_reference',slot,4)
            assert fw.call('antenna_ref_action_ready',slot,4)
            fw.hooks[fw.address('reference_file')&~1]=file_io
            assert fw.call('antenna_reference',slot,4)
            assert not fw.call('antenna_ref_action_ready',slot,4)
    refdata=fw.read_symbol('refs')
    assert fw.call('antenna_ref_visible',0) and fw.call('antenna_ref_visible',1)
    if writable:
        fw.cpu.mem_write(fw.address('refs'),bytes(len(refdata)))
        fw.call('antenna_restore_refs')
        assert refdata==fw.read_symbol('refs')
        assert fw.call('caldata_save',3)==0
        assert fw.read(FIRST_SLOT+3*SLOT_SIZE,SLOT_SIZE)[:4]==struct.pack('<I',0x414e5402)
        assert fw.call('antenna_set_grid',lo,hi,101)
        assert fw.call('caldata_recall',3)==0
        fw.call('update_frequencies')
        assert fw.call('antenna_points')==501
        run(lambda i:raw(.33+.12j))
        fw.call('antenna_read_sample',500,addr)
        assert abs(complex(*struct.unpack('<ff',fw.read(addr,8)))-(.33+.12j))<.002
    else:assert fw.call('caldata_save',3)==-1
    fw.call('menu_measurement_cb',2)
    assert fw.call('antenna_points')==101 and fw.call('antenna_active')==1
    print('Passed 501 hardware-frequency requests, SOL correction, both reference captures, slot handling and mode exit.')
if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('elf');p.add_argument('--writable',action='store_true')
    a=p.parse_args();check(a.elf,a.writable)
