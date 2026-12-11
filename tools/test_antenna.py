"""Exercise the linked base10 antenna view with synthetic S11 and a simulated LCD."""
import argparse
import math
import struct
from pathlib import Path

from test_storage import Firmware, FIRST_SLOT, RETURN, SRAM, SRAM_SIZE
from unicorn.arm_const import (UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_R0,
                              UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_PC)


def check_frequency_axis(elf):
    fw=Firmware(elf)
    for name in ('si5351_enable_output','nt35510_bulk','menu_text_at'):
        fw.hooks[fw.address(name)&~1]=lambda:0
    for mode in (0,2):
        fw.call('menu_measurement_cb',mode)
        for lo,hi,first,last in [
            (50_000,1_000_000_000,'0.050','1000'),
            (50_001,999_999_999,'0.050 001','999.999 999'),
            (14_000_000,14_350_000,'14.00','14.35'),
            (999_999_900,1_000_000_000,'999.999 90','1000')]:
            assert fw.call('antenna_set_grid',lo,hi,101)
            fw.call('antenna_invalidate')
            fw.call('antenna_draw',instruction_limit=30000000)
            ticks=[v.rstrip(bytes(1)).decode() for _,y,_,_,v in fw.chart_labels() if y==438 and v[0]]
            assert ticks and (ticks[0],ticks[-1])==(first,last), (mode,lo,hi,ticks)
    print('Passed compact MHz axis labels and exact off-grid endpoints.')


def check_marker_regrid(elf):
    fw=Firmware(elf)
    fw.set_field('antenna_auto_count',0,'B',2)
    fw.set_field('antenna_auto_kind',0,'B',2)
    fw.cpu.mem_write(fw.call('antenna_marker_bank'),bytes(7*8))
    for step,(n,start) in enumerate([(501,1),(501,2),(101,3),(101,4),(501,5)]):
        lo=start*1_000_000
        assert fw.call('antenna_set_grid',lo,lo+10_000_000,n)
        bank=fw.call('antenna_marker_bank')
        if not step:
            assert fw.call('antenna_fix_marker',6,8_000_000)
        entries=lambda: list(struct.iter_unpack('<BxHI',fw.read(bank,56)))
        assert [i for i,(on,_,_) in enumerate(entries()) if on]==[6],entries()
        assert entries()[6][2]==8_000_000
        assert fw.read_symbol('antenna_auto_count')==bytes([2])
        assert fw.read_symbol('antenna_auto_kind')==bytes([2])
        dip=n//5+step
        peak=n*4//5-step
        values=[.4-.25*math.exp(-((i-dip)/4)**2)+.25*math.exp(-((i-peak)/4)**2) for i in range(n)]
        dense=n>101
        fw.cpu.mem_write(fw.address('plot_workspace' if dense else 'measured'),
                         b''.join(struct.pack('<ee' if dense else '<ff',v,0) for v in values))
        fw.call('antenna_complete',1000,instruction_limit=10000000)
        found={idx:hz for m,(on,idx,hz) in enumerate(entries()) if on and fw.call('antenna_marker_is_auto',m)}
        assert found=={i:fw.call('antenna_frequency',i) for i in (dip,peak)},found
        assert sum(on for on,_,_ in entries())==3
        assert entries()[6][2]==8_000_000
    print('Passed automatic dips, peaks and a manual pin across repeated range and density changes.')


def check_dips(elf):
    fw = Firmware(elf)
    def detect(values, count=2):
        assert fw.call('antenna_set_grid', 1000000, 2000000, len(values))
        r = [1.0 if math.isinf(v) else (v-1)/(v+1) for v in values]
        fw.cpu.mem_write(fw.address('measured'), b''.join(struct.pack('<ff', x, 0) for x in r))
        fw.set_field('antenna_auto_count', 0, '<B', count)
        fw.set_field('current_props', len(fw.read_symbol('current_props'))-64, '<B', 0)
        fw.call('antenna_complete', 1000)
        p = fw.read_symbol('current_props')
        slots = [struct.unpack_from('<BxH', p, len(p)-64+8*i) for i in range(7)]
        return sorted(index for enabled,index in slots if enabled)

    def marker_type(slot):
        return fw.read(fw.call('antenna_marker_type',slot),16).split(bytes(1))[0].decode()
    # A broad valley, a small ripple on the slope and a single bad sample.
    # Mirror the same test for peaks and vary the scale without moving markers.
    for kind in (0,1):
        fw.set_field('antenna_auto_kind',0,'B',kind)
        for scale in (.5,1):
            values=[1+scale*abs(i-60)*.05 for i in range(101)]
            values[19:23]=[3.05*scale+1-scale, 3.12*scale+1-scale,
                           3.12*scale+1-scale, 2.9*scale+1-scale]
            values[80]=1.01
            if kind: values=[6-v for v in values]
            assert detect(values,7)==[60]
            assert not fw.call('antenna_find_marker',1,kind)
            assert not fw.call('antenna_find_marker',-1,kind)
        # One-point glitches alone must not produce markers of either polarity.
        values=[3.0]*101
        values[30]=1.1
        values[70]=4.5
        assert detect(values,7)==[]
    fw.set_field('antenna_auto_kind',0,'B',0)
    # On a span of 4, an otherwise identical flat-bottomed notch must
    # recover by at least 0.2 on both sides (test away from half rounding).
    for depth,expected in ((.16,[]),(.24,[41])):
        values=[1+i*.05 for i in range(38)]+[3]*2+[3-depth]*3+[3]*4+[5]*54
        assert detect(values,7)==expected
    # Very high SWR used to mask resonances elsewhere on the same sweep.
    # Verify the useful extrema win limited slots over off-scale ripple.
    values=[160]*8+[90,85,90]+[160]*6+[6]*9+[3,2,3]+[6]*8+[7,8,7]+[4]*10+[2.5,1.8,2.5]+[4]*12
    assert detect(values,2)==[27,51]
    fw.set_field('antenna_auto_kind',0,'B',1)
    assert detect(values,1)==[38]
    fw.set_field('antenna_auto_kind',0,'B',0)
    # A smaller absolute value near an edge need not be the dominant valley.
    assert detect([1.6]*8+[1.3,1.1,1.3]+[4]*9+[3,2,3]+[4]*8,1)==[21]
    # Minor reversals on both shoulders previously hid the deepest minimum.
    assert detect([4, 2, 1.11, 1.115, 1.10, 1.115, 1.11, 3, 2, 3]) == [4, 8]
    auto_slot=next(m for m in range(7) if marker_type(m)=='Auto dip')
    point=fw.call('antenna_marker_bank')+auto_slot*8
    original=fw.read(point,8)
    # The PIN action is enabled, but editing a frequency directly is still locked.
    assert not fw.call('menu_disabled',fw.address('antenna_manual_items'),auto_slot)
    assert not fw.call('antenna_fix_marker',auto_slot,1_200_000)
    assert fw.read(point,8)==original and marker_type(auto_slot)=='Auto dip'
    fw.call('select_manual',auto_slot)
    assert fw.read_symbol('antenna_auto_count')[0]==1 and not fw.call('antenna_marker_is_auto',auto_slot)
    fw.call('antenna_unpin',auto_slot)
    assert fw.read_symbol('antenna_auto_count')[0]==2 and marker_type(auto_slot)=='Auto dip'
    assert fw.read(point,8)==original
    fw.call('antenna_unpin',auto_slot)
    assert fw.read_symbol('antenna_auto_count')[0]==2
    fw.call('antenna_remove_marker',auto_slot)
    fw.call('antenna_complete',1000)
    assert marker_type(auto_slot)=='Off'
    assert fw.read_symbol('antenna_auto_count')==bytes([1])
    fw.call('antenna_allow_auto_slots')
    assert detect([3, 2, 1.2, 1.2, 1.2, 2, 3]) == [3]
    assert detect([4, 1.5, 4, 1.2, 4], 1) == [3]
    assert detect([math.inf, 1.2, math.inf]) == [1]
    assert detect([2, 1.99, 2, 1.99, 2]) == []
    assert detect([4, 3, 2, 1]) == []
    detect([4, 2, 2, 4, 6, 2, 5])
    assert marker_type(0)=='Auto dip'
    assert marker_type(6)=='Off'
    fw.set_field('antenna_auto_kind',0,'B',2)
    fw.call('antenna_auto')
    assert {marker_type(m) for m in range(7)} >= {'Auto dip','Auto peak'}
    bank=fw.call('antenna_marker_bank')
    fw.set_field('current_props',len(fw.read_symbol('current_props'))-8,'<i',0)
    fw.cpu.mem_write(bank,struct.pack('<BxHI',1,0,1_000_000))
    assert not fw.call('antenna_find_marker',1,0)
    fw.call('antenna_manual',0)
    for direction,kind,index in [(1,0,1),(1,0,5),(-1,1,4),(-1,0,1)]:
        assert fw.call('antenna_find_marker',direction,kind)
        assert marker_type(0)==('Manual peak' if kind else 'Manual dip')
        assert struct.unpack('<BxHI',fw.read(bank,8))==(1,index,fw.call('antenna_frequency',index))
    assert not fw.call('antenna_find_marker',-1,0)
    assert fw.call('antenna_set_grid',1_000_000,30_000_000,501)
    fw.set_field('antenna_auto_count',0,'B',0)
    for i in range(501):
        fw.cpu.mem_write(fw.address('lcd_buffer'),struct.pack('<ff',.1 if i in (350,475) else .3 if abs(i-475)==1 else .5,0))
        fw.call('antenna_store_sample',i,fw.address('lcd_buffer'))
    fw.call('antenna_complete',1000)
    bank=fw.call('antenna_marker_bank')
    fw.cpu.mem_write(bank,struct.pack('<BxHI',1,250,fw.call('antenna_frequency',250)))
    assert fw.call('antenna_find_marker',1,0)
    assert struct.unpack('<BxHI',fw.read(bank,8))==(1,475,fw.call('antenna_frequency',475))
    fw.set_field('antenna_auto_count',0,'B',7)
    for m in range(7):
        fw.cpu.mem_write(bank+8*m,struct.pack('<BxHI',1,m,fw.call('antenna_frequency',m)))
    fw.set_field('menu_stack',0,'<I',fw.address('antenna_marker_items'))
    row=5
    label=struct.unpack('<I',fw.read(fw.address('antenna_marker_items')+12*row+4,4))[0]
    assert fw.read(label,8)==b'ALL OFF'+bytes(1)
    fw.call('menu_invoke',row)
    fw.call('antenna_complete',1000)
    assert fw.read_symbol('antenna_auto_count')==bytes(1)
    assert all(fw.read(bank+8*m,1)==bytes(1) for m in range(7))
    assert struct.unpack_from('<i',fw.read_symbol('current_props'),len(fw.read_symbol('current_props'))-8)[0]==-1



def check_touch_shortcuts(elf):
    fw = Firmware(elf)
    def hook(name, fn):
        fw.hooks[fw.address(name) & ~1] = fn
    fw.cpu.mem_map(0x40010000, 0x1000)
    for name in ('touch_start_watchdog', 'touch_wait_release', 'HAL_NVIC_DisableIRQ',
                 'draw_menu', 'erase_menu_buttons', 'leave_ui_mode', 'nt35510_fill'):
        hook(name, lambda: 0)
    hook('touch_check', lambda: 2)
    now = 100
    hook('HAL_GetTick', lambda: now)
    def tap(x, y, down=2, drag=None):
        contacts = iter((down, 1, 3, 2, 3, 0))
        def contact():
            nonlocal x,y
            event=next(contacts,0)
            if event==1 and drag: x,y=drag
            return event
        hook('touch_check',contact)
        def position():
            for reg, value in [(UC_ARM_REG_R0, x//2), (UC_ARM_REG_R1, y//2)]:
                fw.cpu.mem_write(fw.cpu.reg_read(reg), struct.pack('<i', value))
            return 0
        hook('touch_position', position)
        fw.call('ui_process_touch')
    def current_menu():
        level = fw.read_symbol('menu_current_level')[0]
        return struct.unpack_from('<I', fw.read_symbol('menu_stack'), level*4)[0]
    paints = []
    hook('draw_menu',lambda: paints.append(current_menu()) or 0)
    hook('draw_menu_button',lambda: 0)
    hook("antenna_draw",lambda:0)
    running=fw.read_symbol("sweep_enabled")
    tap(758,18)
    assert fw.read_symbol("sweep_enabled")!=running
    tap(758,18)
    assert fw.read_symbol("sweep_enabled")==running
    fw.call('antenna_complete',1000)
    for slot in (0,1):
        assert fw.call('antenna_reference',slot,0)
    for slot,x in enumerate((548,604)):
        tap(x,18)
        assert not fw.call('antenna_ref_visible',slot) and fw.call('antenna_ref_visible',1-slot)
        tap(x,18)
        assert fw.call('antenna_ref_visible',slot)
    assert fw.read_symbol("sweep_enabled")==running
    # Chart shortcuts are independent menu roots. Back, through the same
    # activation path as the front-panel button, returns to the chart.
    for x,y,destination in ((90,20,'menu_display'),(18,200,'antenna_scale_items'),
                            (300,444,'antenna_range_items'),(755,466,'antenna_marker_items'),
                            (410,18,'version_items')):
        tap(x,y)
        assert current_menu()==fw.address(destination)
        count=len(fw.read_symbol(destination))//12
        fw.call('menu_invoke',count-2)
        assert fw.read_symbol('ui_mode')[0]==0
    paints.clear()
    tap(90, 20)
    assert paints == [fw.address('menu_display')]
    def link(menu, row):
        return struct.unpack('<I',fw.read(fw.address(menu)+row*12+8,4))[0]
    def children(menu):
        data=fw.read_symbol(menu)
        return [link(menu,i) for i in range(len(data)//12) if data[i*12]]
    for root in ('antenna_top','menu_top'):
        assert link(root,0)==fw.address('menu_display')
        assert fw.address('menu_system') in children(root)
    assert fw.address('version_items') in children('menu_system')
    assert fw.address('version_items') not in children('menu_config')
    assert link('antenna_top',3)==fw.address('antenna_style_items')
    assert children('menu_display')==[fw.address('menu_measurement_cb')]*3+[fw.address('menu_utilities'),0]
    assert fw.address('menu_display') not in children('menu_system')
    assert fw.address('menu_utilities') not in children('menu_system')
    assert fw.address('menu_utility_cb') in children('menu_utilities')
    assert fw.address('menu_amateur_bands') in children('menu_stimulus')
    assert fw.address('menu_format') not in children('menu_system')
    assert fw.address('menu_format') not in children('antenna_style_items')
    assert fw.address('menu_format') in children('menu_trace_style')
    assert children('antenna_style_items')==[fw.address(name) for name in ('antenna_line_items','antenna_scale_items','theme_items','toggle_ham','toggle_mars')]+[0]
    assert fw.address('menu_scale') in children('menu_trace_style')
    assert fw.address('menu_native_plot_cb') in children('menu_trace_style')
    assert fw.address('antenna_marker_items') in children('antenna_sweep_items')
    assert fw.address('antenna_find_items') in children('antenna_marker_items')
    assert fw.address('menu_marker_operations') not in children('antenna_marker_items')
    assert fw.address('antenna_remove_items') in children('antenna_marker_items')
    assert fw.address('menu_marker') not in children('antenna_marker_items')
    assert link('antenna_top',1)==fw.address('open_sweep')
    assert link('menu_top',1)==fw.address('menu_trace_sweep')
    caption=struct.unpack('<I',fw.read(fw.address('menu_display')+4,4))[0]
    assert fw.read(caption,13)==bytes([2])+b'SWR'+bytes([0])+b'Analyzer'
    tap(740,28)  # First mode is SWR Analyzer.
    assert fw.call('antenna_active') and fw.read_symbol('ui_mode')[0]==0
    # Portrait uses two columns below the chart. Exercise actual touch activation
    # and ensure the frequency shortcut still returns directly to the chart.
    fw.cpu.mem_map(0x60000000,4096)
    fw.cpu.mem_map(0x60020000,4096)
    hook('si5351_enable_output',lambda:0)
    fw.call('menu_measurement_cb',1)
    fw.call('ui_mode_menu')
    tap(740,2*58+28)  # Style
    tap(740,2*58+28)  # Orientation
    tap(740,58+28)    # Portrait
    assert fw.read_symbol('panel_portrait')==bytes([1])
    assert current_menu()==fw.address('orientation_items') and fw.read_symbol('ui_mode')[0]==1
    tap(120,544+58+28) # Back to Style
    assert current_menu()==fw.address('smith_style_items')
    tap(120,200) # Dismiss the side menu.
    fw.call('ui_mode_menu')
    fw.call('menu_push_submenu',fw.address('antenna_count_items'))
    tap(360,544+3*50+25)
    assert fw.read_symbol('antenna_auto_count')==bytes([7])
    tap(120,544+4*50+25)
    assert current_menu()==fw.address('smith_top')
    fw.call('ui_mode_normal')
    tap(180,560)
    assert current_menu()==fw.address('antenna_range_items')
    tap(120,544+3*58+28)  # Range row 6, Back
    assert fw.read_symbol('ui_mode')==bytes([0])
    fw.call('ui_mode_menu')
    tap(120,544+58+28)  # Style
    tap(120,544+58+28)  # Orientation
    tap(120,544+28)     # Landscape
    assert fw.read_symbol('panel_portrait')==bytes([0])
    fw.call('menu_measurement_cb',0)
    # Select either attribute repeatedly without leaving the combined menu.
    fw.call('ui_mode_menu')
    fw.call('menu_push_submenu',fw.address('antenna_style_items'))
    tap(740,28)
    assert current_menu()==fw.address('antenna_line_items')
    for row,kind,thin in [(1,1,0),(3,1,1),(0,0,1),(2,0,0)]:
        tap(740,row*58+28)
        assert current_menu()==fw.address('antenna_line_items')
        assert fw.read_symbol('antenna_sinc')==bytes([kind])
        assert fw.read_symbol('antenna_thin')==bytes([thin])
    fw.call('ui_mode_normal')
    paints.clear()
    tap(18, 200)
    assert paints == [fw.address('antenna_scale_items')]
    paints.clear()
    assert current_menu() == fw.address('antenna_scale_items')
    fw.call('ui_mode_normal')
    tap(300, 444)
    assert current_menu() == fw.address('antenna_range_items')
    assert struct.unpack('<III', fw.read_symbol('draft')) == (
        fw.call('antenna_frequency', 0), fw.call('antenna_frequency', 100), 101)
    tap(740, 318)  # Bands
    assert paints == [fw.address('antenna_range_items'), fw.address('antenna_draft_bands')]
    assert current_menu() == fw.address('antenna_draft_bands')
    paints = []
    hook('draw_menu', lambda: paints.append(now) or 0)
    initial = fw.read_symbol('draft')
    tap(740, 28)
    now += 150
    tap(740, 376)  # Change the preview to HF, row 6.
    assert not paints
    assert current_menu() == fw.address('antenna_draft_bands') and fw.read_symbol('ui_mode')[0]
    now += 900
    fw.call('ui_process')
    tap(740, 376, down=1)  # Held contact cannot confirm.
    assert not paints and fw.read_symbol('draft') == initial
    assert current_menu() == fw.address('antenna_draft_bands')
    tap(740, 376)  # A slower confirmation still applies the selected HF preset.
    assert fw.read_symbol('ui_mode')[0] == 1 and current_menu()==fw.address('antenna_draft_bands')
    tap(740,434)
    assert current_menu()==fw.address('antenna_range_items')
    tap(740,376)
    assert fw.read_symbol('ui_mode')[0]==0
    assert fw.call('antenna_frequency', 0) == 1_000_000
    assert fw.call('antenna_frequency', 100) == 30_000_000
    tap(300, 444)
    tap(740, 318)
    tap(740, 376)
    assert fw.read_symbol('ui_mode')[0]  # Re-entering Bands requires a fresh selection.
    now += 80
    tap(740, 376)
    assert fw.read_symbol('ui_mode')[0]==1 and current_menu()==fw.address('antenna_draft_bands')
    fw.call('ui_mode_normal')
    for count in (101, 501):
        assert fw.call('antenna_set_grid', 1_000_000, 30_000_000, count)
        tap(300, 444)
        tap(740, 260)  # Max Range commits on selection.
        assert fw.read_symbol('ui_mode')[0]==1 and current_menu()==fw.address('antenna_range_items')
        tap(740,376)
        assert fw.read_symbol('ui_mode')[0]==0
        assert fw.call('antenna_points') == count
        for i in (0, 1, count-1):
            assert fw.call('antenna_frequency', i) == 50_000 + i * 999_950_000 // (count-1)

    # Selecting an automatic marker for its readout does not make it editable.
    auto_bank=fw.call('antenna_marker_bank')
    fw.cpu.mem_write(auto_bank+8*2,struct.pack('<BxHI',1,0,50_000))
    fw.set_field('auto_mask',0,'B',1<<2)
    fw.set_field('antenna_auto_count',0,'B',1)
    def drag_tag():
        stride=len(fw.read_symbol('flags'))//7
        fw.cpu.mem_write(fw.address('flags')+2*stride,struct.pack('<hhhhBBB',200,222,190,200,0,1,1))
        tap(200,208,drag=(600,208))
        return struct.unpack('<BxHI',fw.read(auto_bank+16,8))
    assert drag_tag()==(1,0,50_000) and fw.call('antenna_marker_is_auto',2)
    hook('btn_check',lambda:0x10)
    hook('btn_wait_release',lambda:0)
    fw.call('ui_process_normal')
    assert fw.call('antenna_marker_is_auto',2) and fw.read(auto_bank+16,8)==struct.pack('<BxHI',1,0,50_000)
    hook('btn_check',lambda:0)
    tap(755,466)
    tap(100,60+48*2)
    assert fw.read_symbol('ui_mode')[0]==1 and fw.call('antenna_marker_is_auto',2)
    assert current_menu()==fw.address('antenna_marker_items')
    tap(740,28)
    assert current_menu()==fw.address('antenna_manual_items')
    tap(740,2*58+28)
    assert current_menu()==fw.address('antenna_manual_items') and not fw.call('antenna_marker_is_auto',2)
    assert fw.read_symbol('antenna_auto_count')[0]==0
    fw.call('ui_mode_normal')
    assert drag_tag()==(1,375,fw.call('antenna_frequency',375))
    tap(755,466)
    tap(740,6*58+28)
    assert current_menu()==fw.address('marker_sets_items')
    tap(740,3*58+28)
    assert fw.call('marker_set_used',0)
    fw.cpu.mem_write(auto_bank+16,bytes(8))
    tap(740,28)
    assert struct.unpack('<BxHI',fw.read(auto_bank+16,8))[1]==375
    tap(740,6*58+28)  # Back from Sets
    tap(740,28)
    tap(740,2*58+28)  # Manual M3
    assert current_menu()==fw.address('marker_edit_items')
    for name in ('draw_keypad','draw_numeric_input','redraw_frame','request_to_redraw_grid'):
        hook(name,lambda:0)
    tap(740,28)  # Frequency keeps the chosen marker's exact value.
    assert int(fw.read_symbol('kp_buf').split(bytes(1))[0])==fw.call('antenna_frequency',375)
    hook('keypad_apply_touch',lambda:-2)
    hook('touch_check',lambda:2)
    fw.call('ui_process_keypad')
    assert current_menu()==fw.address('marker_edit_items') and not fw.call('antenna_marker_is_auto',2)
    tap(740,86)  # AUTO M3, no live matching sweep yet
    assert current_menu()==fw.address('antenna_manual_items')
    assert fw.read_symbol('antenna_auto_count')[0]==1 and not fw.read(auto_bank+16,1)[0]
    fw.call('ui_mode_normal')
    # The direct Markers shortcut keeps its own Back path after edits.
    tap(755,466)
    tap(740,5*58+28)
    assert current_menu()==fw.address('antenna_marker_items') and fw.read_symbol('ui_mode')[0]==1
    assert not fw.call('antenna_has_markers')
    tap(740,86)
    for kind in (1,0,2):
        tap(740,kind*58+28)
        assert fw.read_symbol('antenna_auto_kind')==bytes([kind])
        assert current_menu()==fw.address('antenna_kind_items') and fw.read_symbol('ui_mode')[0]==1
    tap(740,3*58+28)
    tap(740,2*58+28)
    for n in (0,7,3):
        tap(740,n*52+26)
        assert fw.read_symbol('antenna_auto_count')==bytes([n])
        assert current_menu()==fw.address('antenna_count_items') and fw.read_symbol('ui_mode')[0]==1
    tap(740,8*52+26)
    assert current_menu()==fw.address('antenna_marker_items')
    tap(740,7*58+28)
    assert fw.read_symbol('ui_mode')[0]==0
    # Both Sampling editors dismiss to their caller, preserving the Back path.
    fw.call('ui_mode_menu')
    tap(740, 88)  # Sweep
    tap(740, 88)
    assert current_menu()==fw.address('antenna_density_items')
    for name in ('btn_check','redraw_frame','request_to_redraw_grid','draw_keypad','draw_numeric_input'):
        hook(name,lambda:0)
    hook('keypad_apply_touch',lambda:-2)
    for mode in (12,13):
        before=fw.read_symbol('draft')
        fw.call('ui_mode_keypad',mode)
        hook('touch_check',lambda:2)
        fw.call('ui_process_keypad')
        assert current_menu()==fw.address('antenna_density_items') and fw.read_symbol('ui_mode')[0]==1
        assert fw.read_symbol('draft')==before
    fw.call('ui_mode_keypad',12)
    fw.cpu.mem_write(fw.address('kp_buf'),b'101'+bytes(1))
    hook('keypad_apply_touch',lambda:11)
    hook('touch_check',lambda:2)
    fw.call('ui_process_keypad')
    assert fw.call('antenna_points')==101
    assert current_menu()==fw.address('antenna_density_items') and fw.read_symbol('ui_mode')[0]==1
    tap(740,144)  # Back from Sampling.
    assert current_menu()==fw.address('antenna_sweep_items')
    fw.call('ui_mode_normal')
    fw.call('antenna_manual',0)
    bank=fw.call('antenna_marker_bank')
    assert fw.call('antenna_fix_marker',0,50_000)
    # Use the firmware's calibrated ADC conversion, including an edge reading
    # just outside the nominal panel. Exercise a split contact before release.
    fw.hooks.pop(fw.address('touch_position') & ~1)
    for side_menu,raw_x,raw_y in [(False,100,3940),(False,1800,3790),(True,350,4000)]:
        if side_menu: fw.call('ui_mode_menu')
        fw.set_field('last_touch_x',0,'<h',raw_x)
        fw.set_field('last_touch_y',0,'<h',raw_y)
        events=iter((2,1,3,2,1,3,0))
        hook('touch_check',lambda:next(events,0))
        fw.call('ui_process_touch')
        assert current_menu()==fw.address('antenna_marker_items')
        assert list(events)==[]
        fw.call('ui_mode_normal')

    # The general-purpose Bands menu follows the same confirmation rule.
    fw.set_field('menu_current_level',0,'B',0)
    fw.set_field('ui_mode',0,'B',1)
    fw.set_field('menu_stack',0,'<I',fw.address('menu_amateur_bands'))
    calls=[]
    hook('menu_amateur_band_cb',lambda: calls.append(fw.cpu.reg_read(UC_ARM_REG_R0)) or 0)
    tap(740,28)
    tap(740,88)
    tap(740,88,down=1)
    assert calls==[]
    tap(740,88)
    assert calls==[1]


def check(elf, screenshot):
    check_touch_shortcuts(elf)
    check_dips(elf)
    check_marker_regrid(elf)
    fw = Firmware(elf)
    assert fw.call('antenna_active')
    assert fw.call('antenna_set_grid', 14_000_000, 14_350_000, 101)
    assert not fw.call('antenna_set_grid', 14_000_000, 14_000_010, 101)
    assert not fw.call('antenna_set_grid', 14_000_000, 14_350_000, 502)

    def capture(shift):
        samples = []
        for i in range(101):
            swr = 3.7 - 2.4*math.exp(-((i-43-shift)/18)**2) + 0.19*math.sin(i/3.2)
            samples.append(struct.pack('<ff', (swr-1)/(swr+1), 0))
        fw.cpu.mem_write(fw.address('measured'), b''.join(samples))
        fw.call('antenna_complete', 1984)

    capture(8)
    fw.hooks[fw.address('reference_file') & ~1] = lambda: 1
    assert fw.call('antenna_reference', 0, 0)
    assert fw.call('antenna_reference', 1, 0)
    capture(0)
    fw.set_field('antenna_auto_kind', 0, '<B', 2)
    fw.set_field('antenna_auto_count', 0, '<B', 6)
    fw.call('antenna_auto')
    props = fw.read_symbol('current_props')
    start = len(props) - 64
    slots = [struct.unpack_from('<BxH', props, start+8*m) for m in range(7)]
    assert slots[0][0] and sum(s[0] for s in slots) >= 3, slots
    assert len({i for enabled, i in slots if enabled}) == sum(e for e, i in slots)

    # Keep an exact LCD image and verify visibility at x=799 and menu clipping.
    panel = bytearray(800*480*2)
    transfers = []
    def bulk():
        x,y,w,h = (fw.cpu.reg_read(r) for r in (UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_R2,UC_ARM_REG_R3))
        assert 0 <= x < x+w <= 800 and 0 <= y < y+h <= 480
        transfers.append((x,y,w,h))
        pixels = fw.read(fw.address('lcd_buffer'), 2*w*h)
        for row in range(h):
            off = 2*((y+row)*800+x)
            panel[off:off+2*w] = pixels[2*w*row:2*w*(row+1)]
        return 0
    fw.hooks[fw.address('nt35510_bulk') & ~1] = bulk
    fw.hooks[fw.address('menu_text_at')&~1]=lambda:0

    def render():
        transfers.clear()
        fw.cpu.reg_write(UC_ARM_REG_SP, SRAM+SRAM_SIZE-32)
        fw.cpu.reg_write(UC_ARM_REG_LR, RETURN|1)
        fw.cpu.emu_start(fw.address('antenna_draw')|1, RETURN, count=45_000_000)
        assert fw.cpu.reg_read(UC_ARM_REG_PC) == RETURN
    fw.set_field('antenna_scale',0,'<B',1)
    fw.set_field('antenna_low',0,'<I',10)
    fw.set_field('antenna_high',0,'<I',50)
    render()
    assert max(x+w for x,y,w,h in transfers)==800
    linear = bytes(panel)
    if screenshot:
        from PIL import Image
        rgb = bytearray()
        for (p,) in struct.iter_unpack('<H', panel):
            rgb.extend(((p>>11)*255//31, ((p>>5)&63)*255//63, (p&31)*255//31))
        Image.frombytes('RGB',(800,480),bytes(rgb)).save(screenshot)
    def chart_pixel(x,y):
        return struct.unpack_from('<H',panel,2*(800*y+x))[0]
    flags=fw.read_symbol('flags')
    colors=struct.unpack('<7H',fw.read_symbol('antenna_marker_colors'))
    seen=set()
    for m in range(7):
        x,y,_,visible,auto=struct.unpack_from('<hhBBB',flags,m*(len(flags)//7)+4)
        if not visible: continue
        assert auto==fw.call('antenna_marker_is_auto',m)
        assert chart_pixel(x+1,y+1)==(0x10c4 if auto else colors[m])
        seen.add(auto)
    assert seen=={0,1}
    def header_x(text):
        return next(x for x,_,_,_,s in fw.chart_labels() if s==text.encode()+bytes(1))
    assert header_x('- A')+32 <= header_x('- B')
    assert header_x('- B')+32 <= header_x('RUNNING')
    fw.call('antenna_reference',0,1)
    render()
    assert any(chart_pixel(x,y)==0x8410 for x in range(header_x('- A'),header_x('- A')+24) for y in range(11,26))
    fw.call('antenna_reference',0,1)
    render()
    assert bytes(panel)==linear
    assert header_x('RUNNING')+7*8 == 722-8
    assert chart_pixel(751,18)==0xfca0 and chart_pixel(759,18)!=0xfca0
    assert chart_pixel(767,18)==0xfca0
    fw.call('toggle_sweep')
    render()
    assert header_x('PAUSED')+6*8 == 722-8
    assert chart_pixel(759,18)==chart_pixel(767,18)==0x67d2
    assert chart_pixel(767,10)!=0x67d2
    fw.call('toggle_sweep')
    render()
    assert bytes(panel)==linear
    fw.call('antenna_toggle_tags')
    render()
    hidden = bytes(panel)
    assert hidden[37*1600:437*1600] != linear[37*1600:437*1600]
    assert fw.read_symbol('current_props') == props
    assert not any(fw.read_symbol('flags'))
    fw.call('antenna_toggle_tags')
    render()
    assert bytes(panel) == linear
    bank=fw.call('antenna_marker_bank')
    saved=fw.read(bank,7*8)
    for m in range(7): fw.cpu.mem_write(bank+8*m,bytes(1))
    render()
    background=struct.pack('<H',0x10c4)
    for y in range(455,478):
        for left,right in [(0,450),(612,700)]:
            assert panel[2*(800*y+left):2*(800*y+right)]==background*(right-left)
        assert panel[2*(800*y+708):2*(800*y+796)]==linear[2*(800*y+708):2*(800*y+796)]
    fw.cpu.mem_write(bank,saved)
    render()
    assert bytes(panel)==linear
    render()
    assert not transfers
    fw.set_field('antenna_sinc', 0, '<B', 1)
    fw.call('antenna_invalidate')
    render()
    assert bytes(panel) != linear
    fw.set_field('ui_mode',0,'<B',1)
    render()
    assert max(x+w for x,y,w,h in transfers)==680
    fw.set_field('ui_mode',0,'<B',0)
    render()
    assert max(x+w for x,y,w,h in transfers)==800
    # A trapezoid spans tile edges on the plateau and along both steep sides.
    fw.call('clear_markers',0)
    fw.set_field('antenna_sinc',0,'B',0)
    fw.call('antenna_reference',1,1)
    samples=b''.join(struct.pack('<ff',.55 if 40<=i<=60 else .15,0) for i in range(101))
    fw.cpu.mem_write(fw.address('measured'),samples)
    fw.call('antenna_complete',1000)
    assert fw.call('antenna_reference',0,0)
    fw.cpu.mem_write(fw.address('measured'),bytes(101*8))
    fw.call('antenna_complete',1000)
    render()
    curve=struct.unpack_from('<800h',fw.read_symbol('geometry'),800*2)
    phase=0
    slopes=set()
    for x in range(1,800):
        prev,y=curve[x-1:x+1]
        rise=abs(y-prev)
        length=round(16*math.hypot(1,rise))
        if rise>5: slopes.add(y>prev)
        for step in range(1,max(1,rise)+1):
            row=prev+step*(1 if y>prev else -1) if rise else y
            distance=(length*step+rise//2)//rise if rise else length
            # Either tie rounding gives the same spot to within one raster pixel.
            position=(phase+distance)%128
            if x>40 and position not in (0,31,32,127):
                assert (chart_pixel(x,row)==0x663b)==(position<32),(x,row,position)
        phase=(phase+length)%128
    assert slopes=={True,False}
    assert fw.call('antenna_set_grid', 1_000_000, 30_000_000, 51)
    assert not fw.call('antenna_reference', 1, 0)  # No completed sweep of the new grid yet.
    fw.call('toggle_ham',0)
    render()
    assert chart_pixel(73,125)==0x21c9 and chart_pixel(90,125)==0x10c4
    assert chart_pixel(251,125)==0x10c4
    fw.call('toggle_mars',0)
    render()
    for center in (24,73,168,251,363,471,558,659,767):
        assert any(chart_pixel(x,y)==0xef7d for x in range(center-8,center+8) for y in range(55,70)),center
    # A filesystem sector write borrows cached coordinates, never live samples.
    shaded=bytes(panel)
    work=fw.call('antenna_sector_buffer')
    fw.cpu.mem_write(work,b'\xa5'*4096)
    render()
    assert bytes(panel)==shaded
    for x in (251,471,659):
        assert chart_pixel(x,125)==0x5a50,x
    for x in (23,73,168,363,558,767):
        assert chart_pixel(x,125)==0x21c9,x
    fw.call('toggle_ham',0)
    render()
    assert chart_pixel(73,125)==0x10c4 and chart_pixel(251,125)==0x5a50
    fw.call('toggle_mars',0)
    render()
    assert chart_pixel(251,125)==0x10c4
    grid=struct.unpack_from('<51I', fw.read_symbol('current_props'),16)
    assert grid[0]==1_000_000 and grid[-1]==30_000_000
    for name in ('nt35510_drawstring','menu_text','nt35510_fill'):
        fw.hooks[fw.address(name)&~1]=lambda:0
    fw.call('ui_mode_keypad',14)  # lower SWR
    assert fw.call('keypad_click',3)==0  # 2
    assert fw.call('keypad_click',0)==0  # decimal point
    assert fw.call('keypad_click',6)==0  # 5
    assert fw.call('keypad_click',13)==0  # up to 2.6
    assert fw.call('keypad_click',11)==1  # OK
    assert struct.unpack_from('<I',fw.read_symbol('antenna_low'))[0]==26
    fw.set_field('ui_mode',0,'<B',0)
    fw.call('init_sweep_draft')  # Enter Sweep with the current grid.
    fw.call('ui_mode_keypad',8)  # start frequency
    for key in (3,0,5,4): fw.call('keypad_click',key)  # 2.43
    assert fw.call('keypad_click',11)==0  # GHz exceeds hardware range
    assert fw.call('keypad_click',12)==1  # MHz
    assert fw.call('antenna_frequency',0)==2_430_000
    fw.set_field('ui_mode',0,'<B',0)
    fw.set_field('draft',8,'<I',101)
    fw.call('ui_mode_keypad',12)  # points
    for key in (6,1,3): fw.call('keypad_click',key)  # 502
    assert fw.call('keypad_click',11)==0
    assert b'2 to 501' in fw.read_symbol('entry_error')
    assert struct.unpack_from('<I',fw.read_symbol('draft'),8)[0]==101
    for key in (6,2): fw.call('keypad_click',key)  # replace with 51
    assert fw.call('keypad_click',11)==1
    assert struct.unpack_from('<I',fw.read_symbol('draft'),8)[0]==51
    assert fw.call('antenna_points')==51
    for points in (101,501):
        assert fw.call('antenna_set_grid',1_000_000,2_000_000,points)
        fw.set_field('marker_edit_slot',0,'<i',6)
        fw.set_field('ui_mode',0,'B',0)
        fw.call('ui_mode_keypad',16)
        bank=fw.call('antenna_marker_bank')
        before=fw.read(bank,7*8)
        fw.call('keypad_click',4)  # 3 MHz, above stop
        assert fw.call('keypad_click',12)==0 and fw.read(bank,7*8)==before
        for digit in '1523': fw.call('keypad_click',int(digit)+1)
        assert fw.call('keypad_click',13)==1  # 1523 kHz
        enabled,idx,hz=struct.unpack('<BxHI',fw.read(bank+6*8,8))
        assert enabled and hz==1_523_000 and idx==(52 if points==101 else 261)
        assert fw.read(bank,6*8)==before[:6*8]
        assert fw.call('antenna_points')==points and fw.call('antenna_frequency',points-1)==2_000_000
        fw.call('antenna_remove_marker',6)
        fw.call('antenna_auto')
        assert not fw.read(bank+6*8,1)[0]
    # Enter STEP through the frequency keypad and verify every applied interval.
    for step_khz, stop, count in [(100,30_000_000,291),(10,6_000_000,501),
                                  (300,29_800_000,97),(29_000,30_000_000,2),
                                  (30_000,None,None),(0,None,None)]:
        initial=struct.pack('<III',1_000_000,30_000_000,101)
        fw.cpu.mem_write(fw.address('draft'),initial)
        fw.set_field('ui_mode',0,'B',0)
        fw.call('ui_mode_keypad',13)
        for digit in str(step_khz): fw.call('keypad_click',int(digit)+1)
        result=fw.call('keypad_click',13)  # kHz
        if stop is None:
            assert result==0 and fw.read_symbol('draft')==initial
            continue
        assert result==1 and struct.unpack('<III',fw.read_symbol('draft'))==(1_000_000,stop,count)
        fw.set_field('ui_mode',0,'B',0)
        assert fw.call('antenna_points')==count
        assert [fw.call('antenna_frequency',i) for i in range(count)]==list(range(1_000_000,stop+1,step_khz*1000))
    # Migrate an actual four-marker layout, including the differently placed active ID.
    p=fw.read_symbol('current_props')
    old=bytearray(p[:len(p)-64+32])
    old.extend(struct.pack('<iI', 2, 0))
    struct.pack_into('<I',old,0,0x4e460201)
    checksum=0
    for v, in struct.iter_unpack('<I',old): checksum ^= v
    struct.pack_into('<I',old,len(old)-4,checksum)
    fw.cpu.mem_write(FIRST_SLOT,bytes(old))
    assert fw.call('caldata_recall',0)==0
    p=fw.read_symbol('current_props')
    assert p[-32:-8]==bytes(24) and struct.unpack_from('<i',p,len(p)-8)[0]==2
    print('Passed antenna sweep, reference, markers, rendering, menu clipping and legacy recall.')


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--screenshot',type=Path)
    args=parser.parse_args()
    check_frequency_axis(args.elf)
    check(args.elf,args.screenshot)
