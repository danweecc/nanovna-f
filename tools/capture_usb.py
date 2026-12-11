"""Save one native NanoVNA-F display frame. Requires pyserial and Pillow."""
import argparse
from pathlib import Path
import re
import time
from PIL import Image


def read_frame(port):
    # Ignore only the command echo and blank lines. Binary pixels may contain
    # the shell prompt, newline or any other byte sequence.
    for _ in range(4):
        line = port.readline(96).strip()
        if line not in (b'', b'capture'):
            break
    match = re.fullmatch(rb'CAPTURE 1 (\d+) (\d+) RGB565LE 768000', line)
    if not match:
        raise ValueError(f'Unexpected capture response: {line!r}')
    size = tuple(map(int, match.groups()))
    if size not in ((800, 480), (480, 800)):
        raise ValueError(f'Invalid dimensions: {size}')
    frame = port.read(768000)
    if len(frame) != 768000:
        raise ValueError(f'Short capture: {len(frame)} of 768000 bytes')
    checksum = 2166136261
    for byte in frame:
        checksum = ((checksum ^ byte) * 16777619) & 0xffffffff
    trailer = f'\r\nEND {checksum:08x}\r\nch> '.encode('ascii')
    if port.read(len(trailer)) != trailer:
        raise ValueError('Missing prompt or capture checksum mismatch')
    return Image.frombytes('RGB', size, frame, 'raw', 'BGR;16')


def main():
    import serial
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('destination', type=Path)
    parser.add_argument('--port', default='COM10')
    args = parser.parse_args()
    if args.destination.exists():
        parser.error('Choose a new PNG filename')
    start = time.monotonic()
    with serial.Serial(args.port, 115200, timeout=20, write_timeout=3) as port:
        port.reset_input_buffer()
        port.write(b'capture\r')
        frame = read_frame(port)
    elapsed = time.monotonic()-start
    with args.destination.open('xb') as out:
        frame.save(out, format='PNG')
    print(f'{frame.width}x{frame.height}, checksum OK, {elapsed:.2f} s, {args.destination}')


if __name__ == '__main__':
    main()
