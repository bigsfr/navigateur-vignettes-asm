#!/usr/bin/env python3
"""Fuzz SCT : mutations d'octets + troncatures, aucun crash/timeout,
codes propres seulement (en-tete harnais)."""
import glob, os, random, struct, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_avif_sct as test_sct
from collections import Counter

def main():
    here = os.path.dirname(os.path.abspath(__file__))
    seeds = sorted(glob.glob(os.path.join(sys.argv[1] if len(sys.argv)>1 else '/tmp/sctcorpus','*.avif'))) + \
        [os.path.join(here,'corpus',n) for n in
         ('real_128x96_avis.avif','real_333x257_denoise.avif',
          'real_64x48_gbr.avif')]
    rng = random.Random(20261225)
    codes = Counter(); bad = []; n = 0
    with tempfile.TemporaryDirectory() as tmp:
        exe = test_sct.build(tmp)
        mut = os.path.join(tmp, 'mut.avif'); out = os.path.join(tmp, 'o.bin')
        for seed in seeds:
            data = open(seed, 'rb').read()
            cases = []
            for _ in range(120):
                b = bytearray(data)
                for _ in range(rng.randint(1, 8)):
                    b[rng.randrange(len(b))] = rng.randrange(256)
                cases.append(bytes(b))
            for frac in (0.1,0.3,0.5,0.7,0.9,0.99):
                cases.append(data[:max(1,int(len(data)*frac))])
            for c in cases:
                open(mut,'wb').write(c)
                n += 1
                try:
                    r = subprocess.run([exe,mut,out], capture_output=True,
                                       timeout=5)
                except subprocess.TimeoutExpired:
                    bad.append((seed,'timeout')); continue
                if r.returncode != 0:
                    bad.append((seed,f'rc={r.returncode}')); continue
                d = open(out,'rb').read()
                if len(d) < 32:
                    bad.append((seed,'sortie courte')); continue
                code = struct.unpack('<I', d[:4])[0]
                codes[code] += 1
                if code not in (0,1,2,3) and code < 100:
                    bad.append((seed,f'code={code}'))
    print(f'fuzz: {n} cas, codes={dict(codes)}, anomalies={bad[:10]} '
          f'({len(bad)})')
    assert not bad

if __name__ == '__main__':
    main()
