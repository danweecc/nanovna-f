"""Run linked FatFs and USB trace commands against an in-memory FAT image."""
from trace_usb import download, request
from flash_fixture import fw, disk, hook, rows, writes, base, struct, reg, UC_ARM_REG_PC

def command(*args):
    rows.clear()
    for i,arg in enumerate(args):
        p = base+32+32*i
        fw.cpu.mem_write(p,arg.encode()+b'\0')
        fw.cpu.mem_write(base+4*i,struct.pack('<I',p))
    try:
        fw.call('cmd_fs',0,len(args),base,instruction_limit=60_000_000)
    except Exception:
        print('PC',hex(reg(UC_ARM_REG_PC)))
        raise
    print(args,rows[:3],rows[-1:])
    return rows.copy()

space = command('info')
assert space[-1]=='OK' and '16629760' in space[0]
original = command('list')
before = disk[:]
for name in ('../X.S1P','PREFS0.BIN','UPDATE.BIN','A/B.S1P','*',''):
    assert command('delete',name)[0].startswith('ERR')
assert before==disk
assert command('save')[0].startswith('ERR')
for mode,count in ((0,501),(1,101),(2,101)):
    fw.set_field('instrument_mode',0,'B',mode)
    assert fw.call('antenna_set_grid',50000,1000000000,count)
    fw.cpu.mem_write(fw.address('live'),struct.pack('<IIHH',50000,1000000000,count,0)+struct.pack('<ee',.5,-.25)*count)
    live = command('live')
    writes.clear()
    saved = command('save')[0]
    print('Flash writes',count,len(writes),writes[:14])
    assert 0<len(writes)<16
    assert saved.startswith('OK FILE/')
    name = saved.split('/')[-1]
    result = command('get',name)
    class Port:
        def reset_input_buffer(self):
            pass

        def write(self, query):
            self.query = query

        def read_until(self, prompt):
            return self.query + b'\n' + ('\r\n'.join(result)+'\r\n').encode() + prompt

    assert download(request(Port(),'get '+name))==download(result)
    data = bytes.fromhex(''.join(result[1:-2]))
    assert result[-1]=='OK' and len(data)==int(result[0].split()[1])
    h=2166136261
    for b in data:
        h=((h^b)*16777619)&0xffffffff
    assert result[-2]==f"fnv1a {h:08x}"
    assert '\r\n'.join(live[1:-1])+'\r\n'==data.decode()
    assert len(data.splitlines())==count+(1 if mode==2 else 2)
    assert data.splitlines()[-1].startswith(b'1000000000')
    assert command('delete',name)==['OK']
    assert command('list')==original
assert command('info')==space
snapshot = disk[:]
hook('W25QXX_Write',lambda:0)
assert command('save')[0].startswith('ERR')
assert disk==snapshot
disk[:512]=bytes(512)
assert command('info')[0].startswith('ERR')
print('Trace files passed')
