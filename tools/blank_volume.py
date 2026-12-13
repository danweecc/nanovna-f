"""Create a disposable FAT16 image with an empty FILE directory."""
def blank_volume():
    import struct
    b=bytearray(16777216)
    b[:11]=b'\xeb<\x90MSDOS5.0'
    struct.pack_into('<HBHBHHBHHH',b,11,512,1,2,2,512,32768,248,127,63,255)
    b[54:62]=b'FAT16   '
    b[510:512]=bytes([85,170])
    for fat in (2,129):
        struct.pack_into('<HHH',b,fat*512,65528,65535,65535)
    for addr,name,cluster in [(256*512,b'FILE',2),(288*512,b'.',2),(288*512+32,b'..',0)]:
        b[addr:addr+12]=name.ljust(11)+bytes([16])
        struct.pack_into('<H',b,addr+26,cluster)
    return b

if __name__=="__main__":
    import sys
    with open(sys.argv[1],"xb") as out:out.write(blank_volume())
