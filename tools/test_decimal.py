"""Exercise the linked nano printf formats used in charts, trace files and USB."""
import math
import random
import struct
import sys
from test_storage import Firmware

f = Firmware(sys.argv[1])
scratch = f.address("lcd_buffer")
def formatted(fmt, x):
    f.cpu.mem_write(scratch+256,fmt.encode()+bytes(1))
    words=struct.unpack("<II", struct.pack("<d",x))
    n=f.call("snprintf",scratch,256,scratch+256,0,*words)
    return f.read(scratch,n).decode("ascii")

rng=random.Random(149)
cases=[0.,-0.,1.,-1.,.5,.125,.25,1.25,9.9999999,1e-7,-1.1e-17,14.074,
       0.000001,0.0000005,4.99999999,10000.,999.999999,2700000000.,-65504.,5e-324,1e-300,1.25e-100,1e110]
for i in range(80):
    x,=struct.unpack("<f",rng.randbytes(4))
    if math.isfinite(x):cases.append(x)
for fmt in ("%.1f","%+.0f","%.2f","%9.6f","%.7g","%.3g","%.1e","%f"):
    for x in cases:
        actual=formatted(fmt,x)
        assert actual==fmt%x,(fmt,x,actual,fmt%x)
print("Passed",len(cases)*8,"decimal conversions, including rounding and scientific notation.")
