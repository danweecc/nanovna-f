"""Summarize wideband tuning trials, including the first samples at band changes."""
import argparse
import json
import math
from pathlib import Path
from statistics import median

def band_state(hz):
    # HW3.1 tuning plan with the default +5 kHz receiver offset.
    gain = sum(hz > threshold for threshold in (270e6, 540e6, 810e6))
    lo, rf = hz + 5000, hz
    if gain:
        lo //= 7 if gain == 3 else 5
        rf //= 5 if gain == 3 else 3
    def band(f):
        return 0 if f <= 100e6 else 1 if f < 150e6 else 2
    return (band(lo) if band(rf) else 0, band(rf), gain)

def p95(seq):
    return sorted(seq)[math.ceil(.95 * len(seq))-1]

def analyze(path):
    record = json.loads(path.read_text(encoding='utf-8-sig'))
    for p in record['passes']:
        before, trial, after = [p[k] for k in ('before', 'trial', 'after')]
        freq = [s['Hz'] for s in trial['samples']]
        edges = [i for i, hz in enumerate(freq) if band_state(hz) != band_state(freq[i-1])]
        def values(run):
            assert [s['Hz'] for s in run['samples']] == freq
            return [complex(s['R'], s['I']) for s in run['samples']]
        a, b, c = map(values, (before, trial, after))
        baseline = [abs(x-z) for x,z in zip(a,c)]
        error = [abs(y-(x+z)*.5) for x,y,z in zip(a,b,c)]
        worst = max(edges, key=error.__getitem__)
        print(p['candidate'], 'ms', trial['ms'], 'before/after', before['ms'], after['ms'],
              'tune/mux/dsp', trial['tune_ms'], trial['mux_ms'], trial['dsp_ms'],
              'lock', trial['lock'], 'p95 trial/repeat', round(p95(error),4), round(p95(baseline),4),
              'boundary median/max/repeat max', round(median(error[i] for i in edges),4),
              round(error[worst],4), round(max(baseline[i] for i in edges),4), 'worst Hz', freq[worst])
        print('boundary Hz, trial deviation, reference spread',
              [(freq[i],round(error[i],3),round(baseline[i],3)) for i in edges])

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    analyze(parser.parse_args().capture)
