"""USB trace manager for NanoVNA-F base14.19 and later. Requires pyserial."""
import argparse
from pathlib import Path
import re
import serial


def request(port, command):
    port.reset_input_buffer()
    port.write(('fs '+command+'\r').encode('ascii'))
    reply = port.read_until(b'ch> ')
    if not reply.endswith(b'ch> '):
        raise RuntimeError('Incomplete response or timeout')
    lines = reply[:-4].decode('ascii').strip().splitlines()
    if lines and lines[0].strip() == 'fs '+command:
        lines.pop(0)
    lines = [line.rstrip() for line in lines if line.strip()]
    if not lines or not (lines[-1]=='OK' or lines[-1].startswith('OK FILE/')):
        raise RuntimeError(' '.join(lines) or 'No response')
    return lines


def download(lines):
    data = bytes.fromhex(''.join(lines[1:-2]))
    checksum = 2166136261
    for b in data:
        checksum = ((checksum ^ b)*16777619) & 0xffffffff
    if lines[0] != f'bytes {len(data)}' or lines[-2] != f'fnv1a {checksum:08x}':
        raise RuntimeError('Length or checksum mismatch')
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', default='COM10')
    sub = parser.add_subparsers(dest='action', required=True)
    for action in ('info','list','save','live','get','delete'):
        cmd = sub.add_parser(action)
        if action in ('get','delete'):
            cmd.add_argument('name',type=str.upper)
        if action=='live':
            cmd.add_argument('output',type=Path)
        if action=='get':
            cmd.add_argument('--output',type=Path)
        if action=='delete':
            cmd.add_argument('--confirm',action='store_true',required=True)
    args = parser.parse_args()
    command = args.action
    if hasattr(args,'name'):
        if not re.fullmatch(r'[A-Z0-9_-]{1,8}\.(S1P|CSV)',args.name):
            parser.error('Use a trace name from list')
        command += ' '+args.name
    with serial.Serial(args.port,115200,timeout=30,write_timeout=3) as port:
        lines = request(port, command)
    if args.action in ('live','get'):
        path = args.output or Path(args.name)
        if args.action=='live':
            kind,count = lines[0].split()
            if path.suffix.upper()!='.'+kind or len(lines)!=int(count)+(4 if kind=='S1P' else 3):
                raise RuntimeError(f'Expected {count} points and a .{kind} destination')
            data = ('\r\n'.join(lines[1:-1])+'\r\n').encode('ascii')
        else:
            data = download(lines)
        with path.open('xb') as out:
            out.write(data)
        print(f'{path} ({len(data)} bytes verified)')
    else:
        print('\n'.join(lines))


if __name__=='__main__':
    main()
