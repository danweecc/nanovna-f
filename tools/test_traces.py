
"""Check compiled trace math and marker search with synthetic sweeps."""
import argparse
import math
import struct

from test_storage import Firmware, FREQUENCIES

LOGMAG, PHASE, DELAY = 0, 1, 2
REAL, IMAG, R, X, Z, Q = range(8, 14)


def check_traces(fw):
    samples = fw.address('measured')
    grid = fw.address('current_props') + FREQUENCIES
    frequencies = (1000000, 2000000, 3000000, 4000000, 5000000)
    fw.cpu.mem_write(grid, struct.pack('<5I', *frequencies))

    def trace_value(trace_type, index=0):
        bits = fw.call('trace_value', trace_type, samples, grid, len(frequencies), index)
        return struct.unpack('<f', struct.pack('<i', bits))[0]

    # Five phase samples from a 300 ns line. The two-step phase interval
    # crosses more than 180 degrees, so unwrap each adjacent step first.
    values = []
    for f in frequencies:
        angle = -2 * math.pi * f * 300e-9
        values.extend((math.cos(angle), math.sin(angle)))
    fw.cpu.mem_write(samples, struct.pack('<10f', *values))
    for i in range(len(frequencies)):
        assert math.isclose(trace_value(DELAY, i), 300, abs_tol=0.01), i
    fw.cpu.mem_write(grid, struct.pack('<5I', *([frequencies[0]] * 5)))
    assert math.isnan(trace_value(DELAY, 2))
    fw.cpu.mem_write(grid, struct.pack('<5I', *frequencies))
    fw.cpu.mem_write(samples, bytes(8))
    assert math.isnan(trace_value(DELAY, 0))

    # Gamma 0.25+0.25j corresponds to 70+40j ohms at 50-ohm Z0.
    fw.cpu.mem_write(samples, struct.pack('<2f', 0.25, 0.25))
    for trace_type, expected in [
        (REAL, 0.25), (IMAG, 0.25), (R, 70), (X, 40), (Z, math.hypot(70, 40)),
        (Q, 40/70), (LOGMAG, 10*math.log10(0.125)), (PHASE, 45),
    ]:
        assert math.isclose(trace_value(trace_type), expected, abs_tol=1e-4), trace_type
    fw.cpu.mem_write(samples, bytes(8))
    assert trace_value(R) == 50
    assert trace_value(X) == trace_value(Q) == 0
    fw.cpu.mem_write(samples, struct.pack('<2f', 1, 0))
    assert math.isinf(trace_value(Z))


def check_markers(fw):
    # Select REAL for trace 0 and populate a series with two peaks and a plateau.
    fw.call('set_trace_type', 0, REAL)
    points = [0, 2, 5, 5, 2, 1, 7, 2, -2] + [float('nan')] * (101 - 9)
    fw.cpu.mem_write(fw.address('measured'), b''.join(struct.pack('<ff', value, 0) for value in points))
    for start, direction, minimum, expected in [
        (0, 0, 0, 6), (0, 0, 1, 8), (0, 1, 0, 2), (8, -1, 0, 6),
        (5, -1, 0, 3), (6, -1, 1, 5), (6, 1, 0, -1),
    ]:
        assert fw.call('trace_find_extremum', 0, start, direction, minimum) == expected

    fw.call('update_frequencies')
    fw.hooks[fw.address('draw_menu') & ~1] = lambda: 0
    fw.call('menu_marker_search_cb', 4)  # Enable tracking.
    fw.call('marker_update_after_sweep')
    # Eight 7-byte marker records precede the active marker and checksum.
    props = fw.read_symbol('current_props')
    first_marker = len(props) - 64
    assert struct.unpack_from('<h', props, first_marker + 1)[0] == 6
    # Save, reset, and recall a record containing a newly supported trace type.
    assert fw.call('caldata_save', 0) == 0
    fw.reset_ram()
    assert fw.call('caldata_recall', 0) == 0
    assert fw.read_symbol('current_props')[first_marker - 47] == REAL


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    args = parser.parse_args()
    check_traces(Firmware(args.elf))
    check_markers(Firmware(args.elf))
    print('Passed trace math, group delay and marker search checks')
