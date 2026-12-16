"""Replay synthetic standards through the desktop master wizard without a serial port."""
from contextlib import redirect_stdout
from io import StringIO
import struct
from unittest.mock import patch
import master_cal as m


class Port:
    def __init__(self, running, fail=False):
        self.running = running
        self.fail = fail
        self.stage = -1
        self.calls = []

    def prompt(self, text):
        self.stage += 1
        assert self.stage < 3

    def write(self, data):
        self.calls.append(data.decode().strip())

    def read_until(self, *args):
        text = self.calls[-1]
        if text == 'hostscan limits':
            return b'limits 1 10000 2700000000\r\nch> '
        if text == 'rfdiag':
            return f'enabled={int(self.running)} sweeps=2\r\nch> '.encode()
        if text in ('pause', 'resume'):
            return b'ch> '
        args = list(map(int, text.split()[2:]))
        if len(args) == 3:
            a, b, n = args
            assert 2 <= n <= 64
            args = [a+(b-a)*i//(n-1) for i in range(n)]
            if self.fail:
                return b'Incomplete'
        rows = []
        for f in args:
            z = 6.2832j*f*50e-15*50
            v = [(1-z)/(1+z), -1+0j, 0j][self.stage]
            rows.append('%d %08x %08x\r\n' % (f, *struct.unpack('>II', struct.pack('>ff', v.real, v.imag))))
        return (text+'\r\n'+''.join(rows)+'ch> ').encode()


for running in (True, False):
    for fail in (True, False):
        port = Port(running, fail)
        with patch('builtins.input', port.prompt), redirect_stdout(StringIO()):
            try:
                data = m.acquire(port)
                assert not fail
            except IOError:
                assert fail
        assert ('resume' in port.calls) == running
        if not fail:
            assert len(data) == 35280
            for hz, *v in struct.iter_unpack('<I6e', data[16:]):
                assert max(abs(a-b) for a,b in zip(v,[0,0,0,0,1,0])) < .001
                assert bool(hz&1) == ((hz&~1) in m.UPPER)
for name,value,prior in [('OPEN',-1,{}),('SHORT',1,{}),('LOAD',.3,{'OPEN':.5,'SHORT':-.5})]:
    try:
        m.check_standard(name, [value]*3, prior)
    except ValueError:
        continue
    raise AssertionError(name)
print('Passed grid, OSL solve, switch flags, standard checks and pause recovery.')
