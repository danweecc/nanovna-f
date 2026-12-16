"""Create FILE/MASTER.CAL via hostscan s11. Requires pyserial. No device writes."""
import argparse
import math
from pathlib import Path
import re
import struct
import serial


SWITCHES = (500_000, 4_000_000) + tuple(
    mhz * 1_000_000 for mhz in (100, 130, 180, 280, 460, 600, 840, 1200, 1400, 1960, 2520)
)
UPPER = {hz + 1000 for hz in SWITCHES}
BANDS = ((10_000, 1_000_000, 10_000), (1_000_000, 30_000_000, 250_000),
         (30_000_000, 300_000_000, 2_000_000), (300_000_000, 1_000_000_000, 5_000_000),
         (1_000_000_000, 2_700_000_000, 1_000_000))


def grid():
    points = set(SWITCHES) | UPPER
    for start, stop, step in BANDS:
        points.update(range(start, stop + 1, step))
    return sorted(points)


def batches(points):
    """Group only exact uniform runs, including isolated transition pairs."""
    i = 0
    while i < len(points):
        j = min(i + 2, len(points))
        while (j < min(i + 64, len(points)) and
               points[j] - points[j - 1] == points[i + 1] - points[i]):
            j += 1
        yield points[i:j]
        i = j


def command(port, text):
    port.write((text + '\r').encode())
    reply = port.read_until(b'ch> ', 8192)
    if not reply.endswith(b'ch> '):
        raise IOError('Incomplete response to ' + text)
    return reply


def scan(port, freqs):
    args = str(freqs[0]) if len(freqs) == 1 else f'{freqs[0]} {freqs[-1]} {len(freqs)}'
    reply = command(port, 'hostscan s11 ' + args)
    data = re.findall(rb'(?m)^(\d+) ([\da-fA-F]{8}) ([\da-fA-F]{8})\r', reply)
    if [int(row[0]) for row in data] != freqs:
        raise IOError('Check analyzer mode and hostscan support')
    values = [complex(*struct.unpack('>ff', bytes.fromhex((a + b).decode()))) for _, a, b in data]
    if not all(math.isfinite(abs(z)) for z in values):
        raise ValueError('Non-finite reading')
    return values


def check_standard(name, probes, prior):
    v = sum(probes) / len(probes)
    if max(abs(a - b) for a in probes for b in probes) > .05 or abs(v) > 2:
        raise ValueError('Unstable standard at 1 MHz')
    if ((name == 'OPEN' and v.real < .2) or (name == 'SHORT' and v.real > -.2)
            or (name == 'LOAD' and abs(v) > .35)):
        raise ValueError('Check the ' + name + ' connection')
    if name == 'SHORT' and (v * prior['OPEN'].conjugate()).real >= 0:
        raise ValueError('OPEN and SHORT conflict')
    if name == 'LOAD' and 2 * abs(v) >= min(map(abs, prior.values())):
        raise ValueError('LOAD reflection too large relative to OPEN and SHORT')
    return v


def half(z):
    return complex(*struct.unpack('<ee', struct.pack('<ee', z.real, z.imag)))


def encode(points, opened, shorted, loaded):
    if points != grid() or any(len(a) != len(points) for a in (opened, shorted, loaded)):
        raise ValueError('Incomplete calibration')
    records = bytearray()
    for hz, op, sh, load in zip(points, opened, shorted, loaded):
        d = half(load)
        a, b = half(op) - d, half(sh) - d
        z = 6.2832j * hz * 50e-15 * 50
        if a == b:
            raise ValueError(f'Indistinguishable OPEN and SHORT at {hz} Hz')
        es = (a * (1 + z) / (1 - z) + b) / (a - b)
        er = -b * (1 + es)
        if not all(math.isfinite(abs(v)) for v in (d, es, er)) or half(er) == 0:
            raise ValueError(f'Invalid calibration at {hz} Hz')
        records.extend(struct.pack('<I6e', hz | int(hz in UPPER), d.real, d.imag,
                                   es.real, es.imag, er.real, er.imag))
    checksum = 2166136261
    for byte in records:
        checksum = ((checksum ^ byte) * 16777619) & 0xffffffff
    return struct.pack('<4I', 0x314c4143, len(points), 0, checksum) + records


def acquire(port):
    if b'limits 1 10000 2700000000' not in command(port, 'hostscan limits'):
        raise ValueError('Requires full-range hostscan support')
    state = re.search(rb'enabled=([01]) ', command(port, 'rfdiag'))
    if not state:
        raise ValueError('Cannot determine local sweep state')
    points, readings, probes = grid(), [], {}
    try:
        command(port, 'pause')
        for name, instruction in [('OPEN', 'Leave Port 1 open'), ('SHORT', 'Fit SHORT to Port 1'),
                                  ('LOAD', 'Fit the 50 ohm LOAD to Port 1')]:
            while True:
                input(instruction + ' and press Enter. ')
                try:
                    probes[name] = check_standard(name, [scan(port, [1_000_000])[0]
                                                          for _ in range(3)], probes)
                    break
                except ValueError as error:
                    print(error)
            samples = []
            for batch in batches(points):
                samples.extend(scan(port, batch))
                print(f'\r{name} {len(samples)}/{len(points)}', end='', flush=True)
            print()
            if abs(samples[points.index(1_000_000)] - probes[name]) > .05:
                raise ValueError(name + ' changed during capture')
            readings.append(samples)
    finally:
        if state[1] == b'1':
            command(port, 'resume')
    return encode(points, *readings)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('port')
    parser.add_argument('output', nargs='?', type=Path, default=Path('MASTER.CAL'))
    args = parser.parse_args()
    if args.output.exists():
        parser.error('Choose a fresh output path or archive the old file first')
    with serial.Serial(args.port, 115200, timeout=15) as device:
        payload = acquire(device)
    with args.output.open('xb') as out:
        out.write(payload)
    print(f'Saved {len(payload)} bytes to {args.output}. Install as FILE/MASTER.CAL.')
