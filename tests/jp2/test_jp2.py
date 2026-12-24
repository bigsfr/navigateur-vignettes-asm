#!/usr/bin/env python3
"""Validation decodeur JP2 v46 (jp2.inc) contre oracle PIL/OpenJPEG.

Usage :
  python3 test_jp2.py                 corpus complet (guard, thumb plein)
  python3 test_jp2.py --only tiles    sous-ensemble (sous-chaine du nom)
  python3 test_jp2.py --samples       + sample.jp2/sample1.jp2 de Jerome
  python3 test_jp2.py --fuzz 600      + fuzz mutations/troncatures (guard)
  python3 test_jp2.py --stub          prouve harnais+realloc sans jp2.inc
  python3 test_jp2.py --no-guard      buffers mmap simples (debug OOB)
  python3 test_jp2.py --thumb 160     thumb impose (dims <= boite verifiees,
                                      pas de comparaison pixel pleine)

Contrat teste : DecodeJp2Native(rcx,rdx,r8d=thumb,r9=info) -> 1/0/2/3/4.
rc=2 : relance avec outCap=outW*outH*4 ; rc=3 : workCap=workNeeded
(max 6 relances, caps plafonnes 512 Mio). Comparaison BGRA vs oracle
RGBA : lossless (expect=exact) max=0 exige ; lossy (tol) MAE<=1,0 et
max<=3 (arrondis 9/7) ; maybe (LA, gris 16 bits) rc=1 compare ou rc=4
accepte. Fuzz : rc quelconque 0..4 accepte, crash/timeout/dims
incoherentes = echec. Timeout 10 s par appel (5 s en fuzz).
"""
import argparse, csv, os, random, struct, subprocess, sys, tempfile
from PIL import Image, ImageChops

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
CORPUS = os.path.join(HERE, 'corpus')
HDR = 160
INFO = {  # nom -> (offset dans info, format)
    'srcW': (0, 'i'), 'srcH': (4, 'i'), 'outW': (8, 'i'), 'outH': (12, 'i'),
    'scale': (40, 'i'), 'fmt': (44, 'i'), 'workNeeded': (56, 'q'),
    'detail': (64, 'I'), 'budget': (72, 'q'), 'diag0': (88, 'q'),
    'diag1': (96, 'q')}

def build(stub=False):
    nasm = os.path.expanduser('~/workspace/tools/nasm/nasm')
    if not os.path.exists(nasm):
        nasm = 'nasm'
    jp2 = os.path.join(ROOT, 'jp2.inc')
    if not stub and not os.path.exists(jp2):
        print('jp2.inc absent (%s) : decodeur pas encore livre.\n'
              'Corpus + harnais prets ; prouver le harnais : '
              'python3 test_jp2.py --stub' % jp2)
        sys.exit(2)
    cmd = [nasm, '-f', 'elf64', 'harness_jp2.asm', '-o', 'harness_jp2.o']
    if stub:
        cmd.insert(3, '-DJP2_PATH="stub_jp2.inc"')
    subprocess.run(cmd, cwd=HERE, check=True)
    subprocess.run(['ld', 'harness_jp2.o', '-o', 'harness_jp2'],
                   cwd=HERE, check=True)

def run_once(data, thumb, outcap, workcap, guard=True, timeout=10):
    """Un appel harnais. Retourne (rc, info dict, bgra) ou (None, err, b'')."""
    with tempfile.NamedTemporaryFile(suffix='.jp2', delete=False) as fh:
        fh.write(data)
        inp = fh.name
    out = inp + '.out'
    args = [os.path.join(HERE, 'harness_jp2'), inp, out, str(thumb),
            str(outcap), str(workcap)] + (['guard'] if guard else [])
    try:
        r = subprocess.run(args, capture_output=True, timeout=timeout)
        if r.returncode != 0:
            return None, 'harnais exit %d (crash signal %s ?)' % (
                r.returncode, -r.returncode if r.returncode < 0 else '-'), b''
        dump = open(out, 'rb').read()
    except subprocess.TimeoutExpired:
        return None, 'timeout %ss' % timeout, b''
    finally:
        for p in (inp, out):
            if os.path.exists(p):
                os.unlink(p)
    if len(dump) < HDR:
        return None, 'sortie courte %d o' % len(dump), b''
    rc = struct.unpack_from('<q', dump, 0)[0]
    info = {k: struct.unpack_from('<' + f, dump, 8 + o)[0]
            for k, (o, f) in INFO.items()}
    return rc, info, dump[HDR:]

def run_decoder(data, thumb, guard=True, timeout=10,
                outcap=4 << 20, workcap=16 << 20):
    """Boucle realloc rc=2/3 comme DecodeViaDecoder de main.asm."""
    tries = []
    for _ in range(7):
        rc, info, bgra = run_once(data, thumb, outcap, workcap, guard,
                                  timeout)
        if rc is None:
            return None, info, b'', tries
        tries.append(rc)
        if rc == 2:
            need = max(info['outW'], 0) * max(info['outH'], 0) * 4
            if need <= outcap or need > (512 << 20):
                return rc, info, bgra, tries
            outcap = need
        elif rc == 3:
            need = info['workNeeded']
            if need <= workcap or need > (512 << 20):
                return rc, info, bgra, tries
            workcap = need
        else:
            return rc, info, bgra, tries
    return rc, info, bgra, tries

def compare(bgra, oracle_rgba, w, h):
    """MAE/max BGRA vs oracle RGBA (PIL, sans numpy)."""
    got = Image.frombytes('RGBA', (w, h), bgra)
    b, g, r, a = got.split()
    got = Image.merge('RGBA', (r, g, b, a))
    diff = ImageChops.difference(got, oracle_rgba)
    mx = max(e[1] for e in diff.getextrema())
    hist = diff.histogram()          # 4 x 256
    total = sum(i % 256 * n for i, n in enumerate(hist))
    mae = total / (w * h * 4)
    return mae, mx

def check_case(row, guard, thumb_override):
    name = row['file']
    data = open(os.path.join(CORPUS, name), 'rb').read()
    w, h = int(row['width']), int(row['height'])
    thumb = thumb_override or max(w, h)      # pleine resolution
    rc, info, bgra, tries = run_decoder(data, thumb, guard)
    if rc is None:
        return '%s: %s' % (name, info), None
    stat = '%s rc=%d tries=%s detail=%d/0x%X src=%dx%d out=%dx%d' % (
        name, rc, tries, info['detail'] & 0xFF, info['detail'],
        info['srcW'], info['srcH'], info['outW'], info['outH'])
    if rc == 4 and row['expect'] == 'maybe':
        return None, stat + ' (sans decodeur, accepte)'
    if rc != 1:
        return '%s: rc=%d attendu 1 (%s)' % (name, rc, stat), stat
    if (info['srcW'], info['srcH']) != (w, h):
        return '%s: src %dx%d != %dx%d' % (name, info['srcW'],
                                           info['srcH'], w, h), stat
    if thumb_override:
        if max(info['outW'], info['outH']) > thumb_override:
            return '%s: out %dx%d > thumb %d' % (
                name, info['outW'], info['outH'], thumb_override), stat
        return None, stat + ' (thumb, pas de comparaison pixel)'
    if (info['outW'], info['outH']) != (w, h):
        return '%s: out %dx%d != pleine %dx%d (thumb=%d)' % (
            name, info['outW'], info['outH'], w, h, thumb), stat
    if len(bgra) != w * h * 4:
        return '%s: BGRA %d o != %d' % (name, len(bgra), w * h * 4), stat
    oracle = Image.open(os.path.join(CORPUS, row['oracle']))
    oracle.load()
    if oracle.mode in ('I;16', 'I'):  # compare octet haut, tolerance 1
        hi = oracle.point(lambda v: v / 256).convert('L').convert('RGBA')
        mae, mx = compare(bgra, hi, w, h)
        ok = mx <= 1
        return (None if ok else '%s: 16 bits max=%d' % (name, mx)), \
            stat + ' MAE=%.4f max=%d (16 bits, octet haut)' % (mae, mx)
    mae, mx = compare(bgra, oracle.convert('RGBA'), w, h)
    stat += ' MAE=%.4f max=%d' % (mae, mx)
    if row['expect'] == 'exact' and mx != 0:
        return '%s: lossless non exact max=%d MAE=%.4f' % (name, mx, mae), stat
    if row['expect'] == 'tol' and (mae > 1.0 or mx > 3):
        return '%s: lossy hors tolerance MAE=%.4f max=%d' % (name, mae, mx), stat
    if row['expect'] == 'maybe' and mx != 0:
        return '%s: maybe non exact max=%d' % (name, mx), stat
    return None, stat

def check_samples(guard):
    fails, stats = [], []
    for base in ('sample', 'sample1'):
        path = os.path.expanduser('~/workspace/user/files/%s.jp2' % base)
        data = open(path, 'rb').read()
        oracle = Image.open(path)
        oracle.load()
        w, h = oracle.size
        rc, info, bgra, tries = run_decoder(data, max(w, h), guard,
                                            timeout=30)
        if rc is None:
            fails.append('%s: %s' % (base, info))
            continue
        stat = '%s rc=%d tries=%s detail=%d src=%dx%d out=%dx%d' % (
            base, rc, tries, info['detail'] & 0xFF, info['srcW'],
            info['srcH'], info['outW'], info['outH'])
        if rc != 1 or (info['outW'], info['outH']) != (w, h):
            fails.append(stat + ' (rc/dims inattendus)')
            stats.append(stat)
            continue
        mae, mx = compare(bgra, oracle.convert('RGBA'), w, h)
        stat += ' MAE=%.4f max=%d' % (mae, mx)
        # sample = 5/3 lossless -> exact ; sample1 = 9/7 -> tolerance
        if base == 'sample' and mx != 0:
            fails.append(stat + ' lossless non exact')
        if base == 'sample1' and (mae > 1.0 or mx > 3):
            fails.append(stat + ' hors tolerance')
        stats.append(stat)
    return fails, stats

def fuzz(n, guard):
    """Mutations/troncatures deterministes, guard + timeout 5 s."""
    rows = list(csv.DictReader(open(os.path.join(CORPUS, 'manifest.csv'))))
    seeds = [open(os.path.join(CORPUS, r['file']), 'rb').read()
             for r in rows if int(r['width']) <= 256]
    rnd = random.Random(46)
    fails = []
    for i in range(n):
        data = bytearray(rnd.choice(seeds))
        kind = rnd.randrange(4)
        if kind == 0 and len(data) > 8:          # troncature
            data = data[:rnd.randrange(1, len(data))]
        elif kind == 1:                          # flips en-tete
            for _ in range(rnd.randint(1, 8)):
                data[rnd.randrange(min(len(data), 512))] ^= \
                    1 << rnd.randrange(8)
        elif kind == 2:                          # flips partout
            for _ in range(rnd.randint(1, 32)):
                data[rnd.randrange(len(data))] ^= 1 << rnd.randrange(8)
        else:                                    # octets aleatoires tete
            for _ in range(rnd.randint(1, 16)):
                data[rnd.randrange(min(len(data), 256))] = rnd.randrange(256)
        rc, info, bgra, tries = run_decoder(bytes(data), 160, guard,
                                            timeout=5,
                                            outcap=1 << 20,
                                            workcap=4 << 20)
        if rc is None:
            fails.append('fuzz %d kind=%d: %s' % (i, kind, info))
        elif rc not in (0, 1, 2, 3, 4):
            fails.append('fuzz %d: rc=%d hors contrat' % (i, rc))
        elif rc == 1 and (info['outW'] <= 0 or info['outH'] <= 0 or
                          info['outW'] > 65535 or info['outH'] > 65535 or
                          len(bgra) != info['outW'] * info['outH'] * 4):
            fails.append('fuzz %d: rc=1 dims/BGRA incoherents %s %d o'
                         % (i, info, len(bgra)))
        if len(fails) >= 10:
            break
    return fails

def stub_selftest(guard):
    """Prouve harnais + realloc 3 puis 2 puis 1 avec le faux decodeur."""
    rc, info, bgra, tries = run_decoder(b'\x00' * 64, 160, guard,
                                        outcap=16, workcap=1024)
    assert tries == [3, 2, 1], tries
    assert (info['outW'], info['outH']) == (4, 3), info
    assert len(bgra) == 48 and bgra[:4] == bytes([0, 0, 200, 255]), bgra[:4]
    # guard : entree collee a la garde, stub ne lit pas buf -> pas de crash
    print('stub OK : realloc tries=%s out=4x3 BGRA[0]=%s guard=%s'
          % (tries, list(bgra[:4]), guard))

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--only', default='')
    ap.add_argument('--samples', action='store_true')
    ap.add_argument('--fuzz', type=int, default=0)
    ap.add_argument('--stub', action='store_true')
    ap.add_argument('--no-guard', action='store_true')
    ap.add_argument('--thumb', type=int, default=0)
    a = ap.parse_args()
    guard = not a.no_guard
    build(stub=a.stub)
    if a.stub:
        stub_selftest(guard)
        return
    rows = list(csv.DictReader(open(os.path.join(CORPUS, 'manifest.csv'))))
    if a.only:
        rows = [r for r in rows if a.only in r['file']]
    fails, n_ok = [], 0
    for row in rows:
        err, stat = check_case(row, guard, a.thumb)
        print(('FAIL ' if err else 'ok   ') + (stat or err))
        if err:
            fails.append(err)
        else:
            n_ok += 1
    if a.samples:
        f, s = check_samples(guard)
        for line in s:
            print('sample ' + line)
        fails += f
        n_ok += 2 - len(f)
    if a.fuzz:
        f = fuzz(a.fuzz, guard)
        print('fuzz %d : %d echec(s)' % (a.fuzz, len(f)))
        fails += f
    print('== %d ok, %d echec(s)' % (n_ok, len(fails)))
    for f in fails:
        print('ECHEC:', f)
    sys.exit(1 if fails else 0)

if __name__ == '__main__':
    main()
