"""Render the linked Sweep menu on the simulated panel in both themes."""
import argparse
from functools import cache
from pathlib import Path
from PIL import Image
from unicorn import UC_HOOK_MEM_WRITE
from test_storage import Firmware
import struct


def render(elf, light, markers=False, sampling=False, reference=False, calibration=None):
    fw = Firmware(elf)
    scratch=fw.address('lcd_buffer')
    for raw,expected in [('999','999'),('1000000000','1 000 000 000'),
                         ('-1000.123456','-1 000.123 456'),('1.25','1.25'),
                         ('S11 +1234.5j','S11 +1 234.5j')]:
        fw.cpu.mem_write(scratch,raw.encode()+bytes(32))
        fw.call('group_readout',scratch,32)
        assert fw.read(scratch,32).split(bytes(1))[0].decode()==expected
    fw.set_field('config',31,'B',int(light))
    if markers:
        assert fw.call('antenna_set_grid',1_000_000,151_000_000,101)
        samples=[struct.pack('<ff',abs(i%20-10)/15,0) for i in range(101)]
        fw.set_field('antenna_auto_kind',0,'B',2)
        fw.set_field('antenna_auto_count',0,'B',4)
        fw.cpu.mem_write(fw.address('measured'),b''.join(samples))
        fw.call('antenna_complete',2000)
        bank=fw.call('antenna_marker_bank')
        for i,idx in enumerate((70,80),start=5):
            fw.cpu.mem_write(bank+8*i,struct.pack('<BxHI',1,idx,fw.call('antenna_frequency',idx)))
    fw.set_field('ui_mode',0,'B',1)
    fw.set_field('menu_stack',0,'<I',fw.address('antenna_ref_actions' if reference else 'antenna_marker_items' if markers else 'antenna_density_items' if sampling else 'antenna_sweep_items'))
    if calibration is not None:
        menu='menu_cal_step' if calibration>=0 else 'menu_calop'
        fw.set_field('menu_stack',0,'<I',fw.address(menu))
        fw.set_field('cal_step',0,'<I',max(0,calibration))
        fw.hooks[fw.address('HAL_GetTick')&~1]=lambda:125000
    fw.cpu.mem_write(fw.address('draft'),struct.pack('<III',1_000_000,30_000_000,501))
    underlay = (255, 0, 255)
    image = Image.new('RGB',(800,480),underlay)
    pixels = image.load()
    @cache
    def rgb(c):
        return ((c>>11)*255//31,((c>>5)&63)*255//63,(c&31)*255//31)
    command = index = writes = 0
    focus_only = False
    registers = {}
    box = (0,0,0,0)
    def bus(cpu, access, addr, size, value, _):
        nonlocal command,index,box,writes
        if addr==0x60000000:
            command=value
            if command==0x2c00:
                box=tuple(registers[r]*256+registers[r+1] for r in (0x2a00,0x2a02,0x2b00,0x2b02))
                assert 0<=box[0]<=box[1]<800 and 0<=box[2]<=box[3]<480
                if focus_only:
                    assert box[0]>=680 and box[3]<116, box
                index=0
        elif command==0x2c00:
            x,right,y,bottom=box
            width=right-x+1
            assert index<width*(bottom-y+1)
            pixels[x+index%width,y+index//width]=rgb(value)
            index+=1
            writes+=1
        else:registers[command]=value&255
    for addr in (0x60000000,0x60020000):
        fw.cpu.mem_map(addr,4096)
        fw.cpu.hook_add(UC_HOOK_MEM_WRITE,bus,begin=addr,end=addr+1)
    fw.call('draw_menu',instruction_limit=25_000_000)
    for bounds in [(0,15,200,50),(680,0,800,58)]:
        crop=image.crop(bounds)
        assert len(crop.getcolors())>=5
    assert underlay not in image.crop((680, 460, 800, 480)).getdata()
    if calibration is not None:
        assert fw.call('cal_handle_frame')==1
        if calibration>=0:
            assert len(image.crop((0,90,50,126)).getcolors())>=2
            assert (len(image.crop((0,337,50,373)).getcolors())>=2)==(calibration>=3)
        else:
            fw.set_field('cal_age_known',0,'<i',1)
            fw.call('cal_handle_frame',instruction_limit=5_000_000)
            assert int.from_bytes(fw.read_symbol('cal_minutes'),'little')==2
            assert len(image.crop((15,100,450,139)).getcolors())>=3
            from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
            labels=[]
            def panel_text():
                if fw.cpu.reg_read(UC_ARM_REG_R0)==64:
                    labels.append(fw.read(fw.cpu.reg_read(UC_ARM_REG_R1),32).split(b'\0')[0])
                return 0
            fw.hooks[fw.address('panel_text')&~1]=panel_text
            fw.hooks[fw.address('antenna_active')&~1]=lambda:1
            # No calibration, capture in progress, recalled partial, full S11, toggled off.
            for mask,status,label in [(0,0,b'off'),(2,2,b'partial'),(0,(2<<10)|256,b'partial'),
                                      (0,(7<<10)|256,b'on'),(0,7<<10,b'off')]:
                fw.set_field('cal_captured',0,'<I',mask)
                fw.set_field('cal_age_known',0,'<i',0)
                fw.set_field('current_props',14,'<H',status)
                fw.call('draw_menu',instruction_limit=25_000_000)
                assert labels[-1]==b'Correction '+label,labels[-1]
        return image
    if reference:
        empty_rows=[image.crop((315,y,385,y+36)) for y in (183,226,269)]
        assert len(empty_rows[0].getcolors())>=2
        assert all(row.tobytes()==empty_rows[0].tobytes() for row in empty_rows)
        before=image.tobytes()
        for action in range(5):
            assert not fw.call('antenna_ref_action_ready',0,action)
            fw.call('menu_invoke',action)
        assert fw.read_symbol('ui_mode')[0]==1 and image.tobytes()==before
        assert fw.call('antenna_set_grid',1_000_000,30_000_000,101)
        fw.call('antenna_complete',1200,instruction_limit=25_000_000)
        assert fw.call('antenna_ref_action_ready',0,0)
        # Unwritable storage still yields a visible, usable session reference.
        fw.hooks[fw.address('reference_file')&~1]=lambda:0
        fw.call('menu_invoke',0,instruction_limit=25_000_000)
        assert fw.call('antenna_ref_visible',0)
        for y in (183,226,269):
            label_inks={c for _,c in image.crop((16,y,126,y+36)).getcolors()}
            value_inks={c for _,c in image.crop((155,y,385,y+36)).getcolors()}
            assert value_inks-label_inks
        for y in (183,226,269,321,395):
            assert len(image.crop((16,y,670,y+36)).getcolors())>=3
        visible_status=image.crop((0,75,680,120)).tobytes()
        fw.call('menu_invoke',1,instruction_limit=25_000_000)  # Save fails, trace remains available.
        assert fw.call('antenna_ref_visible',0) and fw.call('antenna_ref_action_ready',0,4)
        title=image.crop((0,15,230,58)).tobytes()
        fw.call('menu_invoke',3,instruction_limit=25_000_000)
        assert title!=image.crop((0,15,230,58)).tobytes()
        details=image.crop((0,183,680,360)).tobytes()
        assert fw.call('antenna_set_grid',2_000_000,10_000_000,51,instruction_limit=25_000_000)
        visible_button=image.crop((682,118,798,174)).tobytes()
        fw.call('menu_invoke',2,instruction_limit=25_000_000)
        assert visible_button!=image.crop((682,118,798,174)).tobytes()
        assert image.crop((0,75,680,120)).tobytes()!=visible_status
        assert not fw.call('antenna_ref_visible',0)
        assert image.crop((0,183,680,360)).tobytes()==details
        return image
    if sampling:
        assert len(image.crop((18,425,680,460)).getcolors()) >= 3
    if light==0 and not markers and not sampling:
        original=image.copy()
        full_writes=writes
        writes=0
        focus_only=True
        fw.hooks[fw.address('btn_check') & ~1]=lambda: 0x10
        fw.hooks[fw.address('btn_wait_release') & ~1]=lambda: 0
        fw.call('ui_process_menu',instruction_limit=5_000_000)
        partial=image.tobytes()
        partial_writes=writes
        assert partial != original.tobytes() and 0 < writes < full_writes
        focus_only=False
        fw.call('draw_menu',instruction_limit=25_000_000)
        assert image.tobytes()==partial
        print(f'Sweep arrow move: {partial_writes} pixel writes vs {full_writes} for full redraw.')
        for running in (True,False):
            fw.set_field('sweep_enabled',0,'B',int(running))
            fw.call('draw_menu_button',fw.address('menu_stimulus'),5)
            icon=rgb(0xfca0 if running else 0x67d2)
            assert pixels[729,317]==pixels[751,317]==icon
            assert (pixels[740,317]==icon) == (not running)
            assert (pixels[751,306]==icon) == running
        return original
    return image


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('directory',type=Path)
    args=p.parse_args()
    args.directory.mkdir(parents=True,exist_ok=True)
    for light,theme in enumerate(("dark","light","slate","amber")):
        for name in ("sweep","markers","sampling","reference"):
            img=render(args.elf,light,name=="markers",name=="sampling",name=="reference")
            img.save(args.directory/f'{name}-{theme}.png')
