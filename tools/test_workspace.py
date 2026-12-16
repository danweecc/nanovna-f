"""Exercise delay compensation and dense/legacy workspace ownership on the ARM ELF."""
import hashlib
import math
import random
import struct
import sys
from test_storage import Firmware

f = Firmware(sys.argv[1])
# Packed ARM output with the base14.70 omega and infinity glyphs, including character 127 fallback.
for name, digest in [('font_06x13','f15a77103735'),('font_08x15','2ca58f8cec22'),
                     ('font_10x20','d6adbe4e847b'),('font_12x24','9bf6a8a29239')]:
    height = f.read_symbol(name)[1]
    rows = [f.call('font_row',f.address(name),ch,y) for ch in range(128) for y in range(height)]
    assert hashlib.sha256(struct.pack(f'<{len(rows)}H',*rows)).hexdigest().startswith(digest), name
print('All 9216 font rows match, including omega.')
buf = f.address('lcd_buffer')
rng = random.Random(1427)
cases = [(hz, ps) for hz in (50_000, 14_123_456, 437_000_000, 999_999_999, 10**9)
         for ps in (0, 1e-8, 125, -250, 500, -999, 1023.999, 1024, 1125, -3750.125,
                    1e6, -1e9, 1e12, 1e25, -3.4e38)]
cases += [(rng.randint(50_000,10**9), rng.uniform(-1,1)*2**rng.randrange(-14,128))
          for _ in range(500)]
worst = 0
for hz, ps in cases:
    bits, = struct.unpack('<I',struct.pack('<f',ps))
    ps, = struct.unpack('<f',struct.pack('<I',bits))
    num, den = ps.as_integer_ratio()
    angle = math.tau*((hz*num) % (10**12*den))/(10**12*den)
    f.call('delay_rotation',hz,bits,buf,buf+4)
    c,s = struct.unpack('<ff',f.read(buf,8))
    err = max(abs(c-math.cos(angle)),abs(s-math.sin(angle)))
    assert err < 3.1e-8,(hz,ps,c,s,err)
    worst = max(worst,err)
print(f'{len(cases)} delay rotations, maximum component error {worst:.3g}')
assert f.call('antenna_set_grid',1_000_000,30_000_000,501)
f.cpu.mem_write(buf,struct.pack('<ff',-.5,.125))
for i in (0,1,250,405,500):
    f.call('antenna_store_sample',i,buf)
workspace = f.read_symbol('plot_workspace')
assert workspace[-4:]==struct.pack('<ee',-.5,.125)
f.call('plot_into_index',f.address('measured'))
assert workspace==f.read_symbol('plot_workspace')
f.call('antenna_leave_dense')
assert not any(f.read_symbol('plot_workspace'))
f.call('plot_into_index',f.address('measured'))
assert any(f.read_symbol('plot_workspace'))
print('Dense samples survived legacy plot requests and were cleared on exit.')
