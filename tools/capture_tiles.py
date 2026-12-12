"""Read lossless incremental LCD captures over USB. Optionally save the last frame."""
import argparse
import re
import struct
import time
from pathlib import Path


class TileFrame:
    def __init__(self):
        self.seq = 0
        self.palette = []
        self.pixels = bytearray()
        self.size = None

    def read(self, port):
        base, self.seq = self.seq, 0  # Any error forces a key frame on retry.
        line = port.readline(96)
        if line.strip() == f"capture tiles {base}".encode():
            line = port.readline(96)
        match = re.fullmatch(rb"TILES 1 (\d+) (\d+) (\d+) ([01])\r\n", line)
        if not match:
            raise ValueError(f"Unexpected tile header {line!r}")
        w,h,seq,key = map(int, match.groups())
        if (w,h) not in ((800,480),(480,800)) or not seq:
            raise ValueError("Invalid tile frame dimensions or sequence")
        if key:
            palette, pixels = [], bytearray(w*h*2)
        else:
            if not base or seq != base+1 or (w,h) != self.size:
                raise ValueError("Missing base frame")
            palette, pixels = self.palette.copy(), self.pixels.copy()
        seen = set()
        wire = bytearray()
        while True:
            record = port.read(6)
            if len(record) != 6:
                raise EOFError("Incomplete tile record")
            tile, added, size = struct.unpack("<HHH", record)
            if tile == 65535:
                checksum = 2166136261
                for byte in wire:
                    checksum = ((checksum ^ byte)*16777619)&0xffffffff
                if checksum != added+(size<<16) or port.read(4)!=b"ch> ":
                    raise ValueError("Tile frame checksum or prompt mismatch")
                break
            if (tile in seen or tile>=375 or len(palette)+added>256 or
                    size not in (1024,2048) and not (0<size<1024 and size%2==0)):
                raise ValueError("Invalid tile record")
            seen.add(tile)
            data=port.read(added*2+size)
            if len(data)!=added*2+size:
                raise EOFError("Incomplete tile payload")
            wire.extend(record+data)
            palette.extend(data[i:i+2] for i in range(0,added*2,2))
            data=data[added*2:]
            if size<1024:
                data=b"".join(bytes([v])*(n+1) for n,v in zip(data[::2],data[1::2]))
                if len(data)!=1024:
                    raise ValueError("Invalid tile run lengths")
            if size!=2048:
                data=b"".join(palette[i] for i in data)
            y,x=divmod(tile,w//32)
            for row in range(32):
                pos=((y*32+row)*w+x*32)*2
                pixels[pos:pos+64]=data[row*64:row*64+64]
        if key and len(seen)!=375:
            raise ValueError("Incomplete key frame")
        self.seq,self.palette,self.pixels,self.size=seq,palette,pixels,(w,h)
        return len(seen),len(line)+len(wire)+10

    def request(self, port):
        port.write(f"capture tiles {self.seq}\r".encode())
        return self.read(port)


if __name__ == "__main__":
    import serial
    from PIL import Image
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port",default="COM10")
    parser.add_argument("--count",type=int,default=1)
    parser.add_argument("--interval",type=float,default=0)
    parser.add_argument("--output",type=Path)
    args=parser.parse_args()
    frame=TileFrame()
    with serial.Serial(args.port,115200,timeout=15) as port:
        port.write(b"capture codecs\r")
        if b"tiles 1\r\n" not in port.read_until(b"ch> ",128):
            raise SystemExit("This firmware does not advertise tile capture")
        for i in range(args.count):
            if i: time.sleep(args.interval)
            start=time.monotonic()
            tiles,n=frame.request(port)
            print(f"Frame {frame.seq}: {tiles} tiles, {n} bytes, {time.monotonic()-start:.3f} s")
    if args.output:
        Image.frombytes("RGB",frame.size,bytes(frame.pixels),"raw","BGR;16").save(args.output)
