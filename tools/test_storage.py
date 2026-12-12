
"""Exercise the linked ARM storage code with a simulated STM32 flash HAL.

Usage: python tools/test_storage.py build/nanovna-f.elf [--read-only]
Requires pyelftools and unicorn. Run writable and read-only builds separately.
"""
import argparse
import struct

from elftools.elf.elffile import ELFFile
from unicorn import UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_MCLASS, UC_MODE_THUMB, Uc
from unicorn.arm_const import (
    UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
    UC_ARM_REG_SP,
)

FLASH = 0x08000000
FLASH_SIZE = 0x80000
SRAM = 0x20000000
SRAM_SIZE = 0x10000
SETTINGS = 0x08075000
PAGE_SIZE = 0x800
FIRST_SLOT = SETTINGS + PAGE_SIZE
SLOT_SIZE = 0x1800
SLOTS = 7
RETURN = SRAM + 0xF000
# Field offsets in the ARM settings and calibration records.
BOOT_SLOT = 28
BRIGHTNESS = 30
FREQUENCIES = 16
COEFFICIENTS = FREQUENCIES + 101 * 4


class Firmware:
    def __init__(self, elf_path):
        self.cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        self.cpu.mem_map(FLASH, FLASH_SIZE)
        self.cpu.mem_map(SRAM, SRAM_SIZE)
        self.cpu.mem_write(FLASH, b'\xff' * FLASH_SIZE)
        with open(elf_path, 'rb') as file:
            elf = ELFFile(file)
            self.symbols = {
                symbol.name: (symbol['st_value'], symbol['st_size'])
                for symbol in elf.get_section_by_name('.symtab').iter_symbols()
            }
            # LTO gives file-local symbols a private suffix when it partitions
            # the image. Only expose an alias when the original is unambiguous.
            private = {}
            for name, location in self.symbols.items():
                if ".lto_priv." in name:
                    private.setdefault(name.split(".lto_priv.")[0], []).append(location)
            for name, matches in private.items():
                if len(matches) == 1:
                    self.symbols.setdefault(name, matches[0])
            for segment in elf.iter_segments():
                if segment['p_type'] == 'PT_LOAD' and segment['p_filesz']:
                    self.cpu.mem_write(segment['p_vaddr'], segment.data())
        self.initial_config = self.read_symbol('config')

        self.initial_flash = self.read(FLASH, SETTINGS - FLASH)
        self.locked = True
        self.fail = None
        self.corrupt = None
        self.writes = []
        stubs = {
            'HAL_FLASH_Unlock': self.unlock,
            'HAL_FLASH_Lock': self.lock,
            'HAL_FLASHEx_Erase': self.erase,
            'HAL_FLASH_Program': self.program,
            'draw_frequencies': lambda: 0,
        }
        self.hooks = {
            self.address(name) & ~1: handler
            for name, handler in stubs.items() if name in self.symbols
        }
        self.dispatch_handle = self.cpu.hook_add(UC_HOOK_CODE, self.dispatch)
        if "init_measurement_defaults" in self.symbols:
            self.call("init_measurement_defaults")
        self.initial_props = self.read_symbol("current_props")

    def address(self, name):
        return self.symbols[name][0]

    def read(self, address, length):
        return bytes(self.cpu.mem_read(address, length))

    def read_symbol(self, name):
        return self.read(*self.symbols[name])

    def set_field(self, name, offset, fmt, value):
        self.cpu.mem_write(self.address(name) + offset, struct.pack(fmt, value))

    def chart_labels(self):
        if 'label_text' not in self.symbols:  # base14.26 and earlier
            yield from struct.iter_unpack('<hhHB44sx', self.read_symbol('labels'))
            return
        strings = self.read_symbol('label_text')
        for x,y,color,large,length,offset in struct.iter_unpack('<hhHBBH', self.read_symbol('labels')):
            assert offset + length < len(strings) and not strings[offset+length]
            yield x,y,color,large,strings[offset:offset+length]+bytes(1)

    def dispatch(self, cpu, address, size, user_data):
        handler = self.hooks.get(address)
        if handler is not None:
            cpu.reg_write(UC_ARM_REG_R0, handler())
            cpu.reg_write(UC_ARM_REG_PC, cpu.reg_read(UC_ARM_REG_LR))

    def unlock(self):
        if self.fail == 'unlock':
            return 1
        self.locked = False
        return 0

    def lock(self):
        self.locked = True
        return 0

    def erase(self):
        params = self.cpu.reg_read(UC_ARM_REG_R0)
        _, _, address, pages = struct.unpack('<4I', self.read(params, 16))
        assert not self.locked and pages == 1 and address % PAGE_SIZE == 0
        assert SETTINGS-16*PAGE_SIZE <= address < FLASH + FLASH_SIZE
        self.writes.append(('erase', address))
        if self.fail == ('erase', address):
            return 1
        self.cpu.mem_write(address, b'\xff' * PAGE_SIZE)
        return 0

    def program(self):
        address = self.cpu.reg_read(UC_ARM_REG_R1)
        data = self.cpu.reg_read(UC_ARM_REG_R2)
        assert not self.locked and address % 2 == 0
        assert SETTINGS-16*PAGE_SIZE <= address <= FLASH + FLASH_SIZE - 2
        self.writes.append(('program', address))
        if self.fail == ('program', address):
            return 1
        old, = struct.unpack('<H', self.read(address, 2))
        assert old & data == data, 'program without erase'
        self.cpu.mem_write(address, struct.pack('<H', data ^ (address == self.corrupt)))
        return 0

    def call(self, name, *arguments, instruction_limit=2000000):
        words = tuple(arg & 0xffffffff for arg in arguments)
        stack_args = words[4:]
        stack = SRAM + SRAM_SIZE - (4 * len(stack_args) + 7) // 8 * 8
        if stack_args:
            self.cpu.mem_write(stack, struct.pack(f'<{len(stack_args)}I', *stack_args))
        self.cpu.reg_write(UC_ARM_REG_SP, stack)
        self.cpu.reg_write(UC_ARM_REG_LR, RETURN | 1)
        for register, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), words):
            self.cpu.reg_write(register, value)
        self.cpu.emu_start(self.address(name) | 1, RETURN, count=instruction_limit)
        assert self.cpu.reg_read(UC_ARM_REG_PC) == RETURN, name
        assert self.locked, name
        result = self.cpu.reg_read(UC_ARM_REG_R0)
        return result if result < 2**31 else result - 2**32

    def reset_ram(self):
        self.cpu.mem_write(self.address('config'), self.initial_config)
        self.cpu.mem_write(self.address('current_props'), self.initial_props)
        self.set_field('active_props', 0, '<I', self.address('current_props'))
        self.set_field('lastsaveid', 0, '<H', 0)


def test_writable(fw):
    assert fw.call('config_recall') == -1
    assert fw.call('caldata_recall', 6) == -1
    for invalid in (-1, SLOTS):
        assert fw.call('caldata_save', invalid) == -1
        assert fw.call('caldata_recall', invalid) == -1
    assert not fw.writes

    fw.set_field('config', BRIGHTNESS, '<H', 0)
    assert fw.call('config_save') == -1
    assert not fw.writes
    fw.set_field('config', BRIGHTNESS, '<H', 25)
    fw.set_field('config', BOOT_SLOT, '<b', 6)
    assert fw.call('config_save') == 0

    traces = len(fw.initial_props) - 64 - 4*12
    for slot in range(SLOTS):
        # Simulate a legacy overlay in slot 0.
        fw.set_field('current_props', traces+24, '<B', int(slot == 0))
        fw.set_field('current_props', 4, '<I', 1000000 + slot * 1000000)
        fw.set_field('active_props', 0, '<I', fw.address('current_props'))
        fw.call('update_frequencies')
        fw.set_field('current_props', COEFFICIENTS, '<f', slot + 0.5)
        assert fw.call('caldata_save', slot) == 0
        address = FIRST_SLOT + slot * SLOT_SIZE
        assert fw.writes[-2:] == [('program', address), ('program', address + 2)]

    fw.reset_ram()
    assert fw.call('config_recall') == 0
    assert fw.read_symbol('config')[BOOT_SLOT] == 6
    assert struct.unpack_from('<H', fw.read_symbol('config'), BRIGHTNESS)[0] == 25
    for slot in range(SLOTS):
        assert fw.call('caldata_recall', slot) == 0
        fw.call('update_frequencies')
        props = fw.read_symbol('current_props')
        assert [props[traces+i*12] for i in range(4)] == [1, 0, 0, 0]
        assert struct.unpack_from('<I', props, FREQUENCIES)[0] == (slot + 1) * 1000000
        assert struct.unpack_from('<f', props, COEFFICIENTS)[0] == slot + 0.5

    last_slot = FIRST_SLOT + 6 * SLOT_SIZE
    neighbor = fw.read(last_slot - SLOT_SIZE, SLOT_SIZE)
    expected = fw.read(last_slot, fw.symbols['current_props'][1])
    # Prove saving a recalled slot stages its coefficients before erasing it.
    fw.set_field('current_props', COEFFICIENTS, '<f', 99.0)
    assert fw.call('caldata_save', 6) == 0
    assert fw.read(last_slot, len(expected)) == expected

    fw.fail = 'unlock'
    assert fw.call('caldata_save', 6) == -1
    assert fw.read(last_slot, len(expected)) == expected
    assert fw.read_symbol('active_props') == struct.pack('<I', fw.address('current_props'))

    for failure in (
        ('erase', last_slot + PAGE_SIZE),
        ('program', last_slot + 4),
        ('program', last_slot + 2),
    ):
        fw.fail = failure
        assert fw.call('caldata_save', 6) == -1
        assert fw.call('caldata_ref', 6) == 0
        assert fw.read(last_slot - SLOT_SIZE, SLOT_SIZE) == neighbor
        assert struct.unpack_from('<f', fw.read_symbol('current_props'), COEFFICIENTS)[0] == 6.5
        fw.fail = None
        assert fw.call('caldata_save', 6) == 0

    fw.corrupt = last_slot + 4
    assert fw.call('caldata_save', 6) == -1
    assert fw.call('caldata_ref', 6) == 0
    assert fw.read(last_slot, 4) == b'\xff' * 4
    fw.corrupt = None
    assert fw.call('caldata_save', 6) == 0
    assert fw.call('clear_all_config_prop_data') == 0
    assert fw.read(SETTINGS, FLASH + FLASH_SIZE - SETTINGS) == b'\xff' * (FLASH + FLASH_SIZE - SETTINGS)
    assert fw.read(FLASH, SETTINGS - FLASH) == fw.initial_flash


def test_reference_fallback(fw,readonly):
    for name in ('HAL_SPI_DeInit','HAL_SPI_Init','MX_SPI1_Init','MX_SPI1_Init_SF'):
        if name in fw.symbols:fw.hooks[fw.address(name)&~1]=lambda:0
    fw.hooks[fw.address(next(k for k in fw.symbols if k.split('.')[0]=='f_mount'))&~1]=lambda:13
    addr=fw.address('lcd_buffer')
    size=2032
    start=SETTINGS-4*PAGE_SIZE
    before=fw.read(SETTINGS,FLASH+FLASH_SIZE-SETTINGS)
    fw.cpu.mem_write(start+100,b'occupied')
    assert not fw.call('reference_file',0,0,addr,size,1)
    assert fw.read(start+100,8)==b'occupied'
    for slot,copy in ((0,1),(1,0),(1,1)):
        data=bytes([slot+2,copy+3,7,9])*(size//4)
        fw.cpu.mem_write(addr,data)
        ok=fw.call('reference_file',slot,copy,addr,size,1)
        assert bool(ok)!=readonly
        if readonly:continue
        fw.cpu.mem_write(addr,bytes(size))
        assert fw.call('reference_file',slot,copy,addr,size,0)
        assert fw.read(addr,size)==data
    assert fw.read(SETTINGS,FLASH+FLASH_SIZE-SETTINGS)==before

def test_marker_restart(elf,count):
    def boot(image=None):
        f=Firmware(elf)
        if image:f.cpu.mem_write(SETTINGS-12*PAGE_SIZE,image)
        for symbol in ('HAL_SPI_Init','HAL_SPI_DeInit','MX_SPI1_Init','MX_SPI1_Init_SF'):
            if symbol in f.symbols:f.hooks[f.address(symbol)&~1]=lambda:0
        f.hooks[f.address(next(k for k in f.symbols if k.split('.')[0]=='f_mount'))&~1]=lambda:13
        f.call('session_restore')
        return f
    f=boot()
    assert f.call('antenna_set_grid',1_000_000,30_000_000,count)
    hz=14_234_567
    assert f.call('antenna_fix_marker',6,hz)
    f.set_field('antenna_auto_count',0,'B',3)
    f.set_field('antenna_auto_kind',0,'B',2)
    f.set_field('antenna_tags_hidden',0,'B',1)
    # Model a detected dip in M2; that position must be recomputed on boot.
    bank=f.call('antenna_marker_bank')
    f.cpu.mem_write(bank+8,struct.pack('<BxHI',1,5,1_500_000))
    f.set_field('auto_mask',0,'B',2)
    f.call('session_poll',1)
    assert int.from_bytes(f.read_symbol('session_generation'),'little')==1
    f=boot(f.read(SETTINGS-12*PAGE_SIZE,12*PAGE_SIZE))
    assert f.call('antenna_points')==count
    bank=f.call('antenna_marker_bank')
    assert f.read(bank+8,1)==bytes(1)
    enabled,index,stored=struct.unpack('<BxHI',f.read(bank+48,8))
    assert enabled and stored==hz and abs(f.call('antenna_frequency',index)-hz)<=29_000_000/(count-1)/2
    for key,expected in [('antenna_auto_kind',2),('antenna_auto_count',3),('antenna_tags_hidden',1)]:
        assert f.read_symbol(key)==bytes([expected])
    f.call('session_poll',1)
    assert not f.writes

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--read-only', action='store_true')
    args = parser.parse_args()
    fw = Firmware(args.elf)
    if args.read_only:
        assert fw.call('config_save') == -1
        assert fw.call('caldata_save', 0) == -1
        assert fw.call('clear_all_config_prop_data') == -1
        assert not fw.writes
    else:
        test_writable(fw)
        for count in (101,501):test_marker_restart(args.elf,count)
    test_reference_fallback(fw,args.read_only)
    print('Passed read-only storage checks' if args.read_only else 'Passed writable storage checks')


if __name__ == '__main__':
    main()
