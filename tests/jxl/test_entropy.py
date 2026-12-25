#!/usr/bin/env python3
"""Tests chantier JXL A : headers + entropie (jxl_entropy.inc).

Reference Python independante (encodeurs ANS/Huffman/HybridUint/context
map/LZ77/permutation + headers synthetiques) confrontee a l'ASM via le
harness C ms_abi. Corpus reel genere par ffmpeg/libjxl (oracle) et
dimensions comparees a ffprobe. Fuzz mutations en guard-page.

Usage : python3 tests/jxl/test_entropy.py [--quick]
Sortie : lignes PASS/FAIL, code retour non nul si echec.
"""
import os, random, shutil, struct, subprocess, sys, tempfile, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
HARNESS_ASM = os.path.join(ROOT, "tests/jxl/harness_jxl_entropy.asm")
HARNESS_C = os.path.join(ROOT, "tests/jxl/harness_jxl_entropy.c")
CORPUS = os.path.join(ROOT, "tests/jxl/corpus_entropy")
QUICK = "--quick" in sys.argv

FAILURES = []
PASSES = 0

def check(name, cond, detail=""):
    global PASSES
    if cond:
        PASSES += 1
        print(f"PASS {name}")
    else:
        FAILURES.append(name)
        print(f"FAIL {name} {detail}")

# ---------------------------------------------------------------------
# Bit writer LSB-first + codages de base (reference independante)
# ---------------------------------------------------------------------
class BW:
    def __init__(self):
        self.bits = []
    def w(self, value, n):
        for i in range(n):
            self.bits.append((value >> i) & 1)
    def bool(self, v):
        self.w(1 if v else 0, 1)
    def align(self):
        while len(self.bits) % 8:
            self.bits.append(0)
    def bytes(self):
        self.align()
        out = bytearray()
        for i in range(0, len(self.bits), 8):
            b = 0
            for j, bit in enumerate(self.bits[i:i+8]):
                b |= bit << j
            out.append(b)
        return bytes(out)
    def u32(self, dist, value):
        for sel, (n, off) in enumerate(dist):
            if n == 0 and value == off:
                self.w(sel, 2); return
            if n and off <= value < off + (1 << n):
                self.w(sel, 2); self.w(value - off, n); return
        raise ValueError(f"u32 {value} hors distribution {dist}")
    def enum(self, value):
        self.u32([(0,0),(0,1),(4,2),(6,18)], value)
    def u64(self, value):
        if value == 0:
            self.w(0, 2)
        elif value < 17:
            self.w(1, 2); self.w(value - 1, 4)
        elif value < 273:
            self.w(2, 2); self.w(value - 17, 8)
        else:
            self.w(3, 2); self.w(value & 0xFFF, 12)
            v = value >> 12; shift = 12
            while v:
                self.bool(1)
                if shift == 60:
                    self.w(v & 0xF, 4); v >>= 4
                else:
                    self.w(v & 0xFF, 8); v >>= 8
                shift += 8
            self.bool(0)
    def extensions(self, mask=0):
        self.u64(mask)
    def name(self, s=b""):
        self.u32([(0,0),(4,0),(5,16),(10,48)], len(s))
        for c in s:
            self.w(c, 8)
    def varlen8(self, v):
        if v == 0:
            self.bool(0)
        elif v == 1:
            self.bool(1); self.w(0, 3)
        else:
            n = v.bit_length() - 1
            self.bool(1); self.w(n, 3); self.w(v - (1 << n), n)
    def varlen16(self, v):
        if v == 0:
            self.bool(0)
        elif v == 1:
            self.bool(1); self.w(0, 4)
        else:
            n = v.bit_length() - 1
            self.bool(1); self.w(n, 4); self.w(v - (1 << n), n)

def bitlen(x):
    return x.bit_length()

# ---------------------------------------------------------------------
# HybridUint
# ---------------------------------------------------------------------
def hybrid_encode(cfg, value):
    split, msb, lsb = cfg
    if value < (1 << split):
        return value, 0, 0
    n = value.bit_length() - 1
    m = value - (1 << n)
    token = (1 << split) + ((n - split) << (msb + lsb)) \
        + ((m >> (n - msb)) << lsb if msb else 0) \
        + (m & ((1 << lsb) - 1) if lsb else 0)
    extra_bits = n - msb - lsb
    extra = (value >> lsb) & ((1 << extra_bits) - 1) if extra_bits else 0
    return token, extra, extra_bits

def write_hybrid_config(bw, cfg, log_alpha):
    split, msb, lsb = cfg
    bw.w(split, bitlen(log_alpha))
    if split == log_alpha:
        assert msb == 0 and lsb == 0
        return
    if split:
        bw.w(msb, bitlen(split))
    if split - msb:
        bw.w(lsb, bitlen(split - msb))

# ---------------------------------------------------------------------
# ANS : alias, distribution, rANS encode
# ---------------------------------------------------------------------
def build_alias(freq, log_alpha):
    size = 1 << log_alpha
    bucket = 4096 // size
    remaining = [freq[i] if i < len(freq) else 0 for i in range(size)]
    entries = []
    for i in range(size):
        entries.append([bucket, i, -i * bucket,
                        remaining[i], remaining[i]])
    under = [i for i in range(size) if remaining[i] < bucket]
    over = [i for i in range(size) if remaining[i] > bucket]
    while under:
        u = under.pop(); o = over.pop()
        entries[u][1] = o
        entries[u][0] = remaining[u]
        entries[u][2] = remaining[o] - bucket - u * bucket
        entries[u][4] = freq[o] if o < len(freq) else 0
        remaining[o] -= bucket - remaining[u]
        if remaining[o] < bucket:
            under.append(o)
        elif remaining[o] > bucket:
            over.append(o)
    return entries

def alias_reverse_map(freq, log_alpha):
    """(symbole, offset) -> slot, via la propriete de la table alias."""
    entries = build_alias(freq, log_alpha)
    size = 1 << log_alpha
    bucket = 4096 // size
    rev = {}
    for slot in range(4096):
        b = slot >> (12 - log_alpha)
        pos = slot & (bucket - 1)
        cutoff, sym, off, f0, f1 = entries[b]
        if pos < cutoff:
            s, o = b, pos
        else:
            s, o = sym, slot + off
        rev[(s, o)] = slot
    return rev

LOGCOUNT_CODES = [17,11,15,3,9,7,4,2,5,6,0,33,1,65]
LOGCOUNT_LENS = [5,4,4,4,4,4,3,3,3,3,3,6,7,7]

def write_ans_distribution(bw, freq, log_alpha, kind="general"):
    size = 1 << log_alpha
    assert len(freq) <= size and sum(freq) == 4096
    nz = [i for i, f in enumerate(freq) if f]
    if kind == "simple":
        assert 1 <= len(nz) <= 2
        bw.bool(1)
        bw.w(len(nz) - 1, 1)
        bw.varlen8(nz[0])
        if len(nz) == 2:
            bw.varlen8(nz[1])
            bw.w(freq[nz[0]], 12)
        return
    bw.bool(0)
    if kind == "flat":
        bw.bool(1)
        bw.varlen8(len(freq) - 1)
        return
    bw.bool(0)
    # general, shift=13 : precision exacte
    shift = 13
    # unaire tronque : log = bitlen(shift+1)-1
    log = bitlen(shift + 1) - 1
    for _ in range(log):
        bw.bool(1)
    if log < 3:
        bw.bool(0)
    bw.w((shift + 1) & ((1 << log) - 1), log)
    alphabet = len(freq)
    bw.varlen8(alphabet - 3)
    logcounts = [0 if f == 0 else bitlen(f - 1) + 1 if f > 1 else 1
                 for f in freq]
    # logcount = floor(log2(f))+1
    logcounts = [0 if f == 0 else f.bit_length() for f in freq]
    omit = max(range(alphabet), key=lambda i: (logcounts[i], -i))
    assert logcounts[omit] == max(logcounts)
    assert all(logcounts[i] < logcounts[omit] or i == omit
               for i in range(alphabet) if i < omit)
    # ecriture logcounts avec RLE simple (runs >= 4 du meme precedent)
    i = 0
    while i < alphabet:
        run = 1
        while i + run < alphabet and logcounts[i + run] == logcounts[i]:
            run += 1
        # premier symbole toujours direct
        bw.w(LOGCOUNT_CODES[logcounts[i]], LOGCOUNT_LENS[logcounts[i]])
        i += 1; run -= 1
        while run >= 3:
            take = min(run, 6)
            bw.w(LOGCOUNT_CODES[13], LOGCOUNT_LENS[13])
            bw.w(take - 3, 2)
            i += take; run -= take
        while run:
            bw.w(LOGCOUNT_CODES[logcounts[i]], LOGCOUNT_LENS[logcounts[i]])
            i += 1; run -= 1
    for s in range(alphabet):
        if s == omit or freq[s] == 0:
            continue
        c = logcounts[s]
        lm1 = c - 1
        bitcount = max(0, min(lm1, shift - ((12 - lm1) >> 1)))
        bits = (freq[s] - (1 << lm1)) >> (lm1 - bitcount)
        assert (1 << lm1) + (bits << (lm1 - bitcount)) == freq[s], \
            f"freq {freq[s]} non representable shift={shift}"
        bw.w(bits, bitcount)

def rans_encode(token_freqs):
    """token_freqs : liste (symbole, freq, rev_map) dans l'ordre decode.
    Retourne (etat_initial, mots_renorm_par_token)."""
    state = 0x130000
    words = [[] for _ in token_freqs]
    for i in range(len(token_freqs) - 1, -1, -1):
        sym, freq, rev = token_freqs[i]
        if freq == 4096:
            continue  # cluster degenere : aucun etat consomme
        # renormalisation encodeur
        x_max = ((1 << 32) // 4096) * freq
        while state >= x_max:
            words[i].append(state & 0xFFFF)
            state >>= 16
        slot = rev[(sym, state % freq)]
        state = ((state // freq) << 12) + slot
        assert state < (1 << 32)
    # les mots d'un token sont lus par le decodeur dans l'ordre inverse
    # de leur emission encodeur (le premier lu est le plus significatif)
    words = [list(reversed(w)) for w in words]
    return state, words

# ---------------------------------------------------------------------
# Huffman / prefix code
# ---------------------------------------------------------------------
def canonical_codes(lengths):
    """symbole -> (code, longueur), codes canoniques MSB d'abord."""
    codes = {}
    code = 0
    for length in range(1, 16):
        for sym in sorted(s for s, l in enumerate(lengths) if l == length):
            codes[sym] = (code, length)
            code += 1
        code <<= 1
    return codes

def write_huff_code(bw, code, length):
    for i in range(length - 1, -1, -1):
        bw.bool((code >> i) & 1)

CL_ORDER = [1,2,3,4,0,5,17,6,16,7,8,9,10,11,12,13,14,15]
# valeur longueur-du-code -> (code bits LSB, nbits)
CL_VALUE_CODE = {0:(0,2), 4:(1,2), 3:(2,2), 2:(3,3), 1:(7,4), 5:(15,4)}

def write_prefix_distribution(bw, lengths, kind="complex", hskip=0,
                              repeat_plan=None):
    alphabet = len(lengths)
    bw.varlen16(alphabet - 1)
    if alphabet == 1:
        return
    if kind == "simple":
        syms = [s for s, l in enumerate(lengths) if l or alphabet == 1]
        # cas 1 symbole : longueur 0 dans lengths
        if len(syms) == 1:
            syms = [s for s in range(alphabet)]
            syms = [syms[0]] if False else syms
        bw.w(1, 2)                      # kind simple
        bw.w(len(syms) - 1, 2)
        width = bitlen(alphabet - 1)
        for s in syms:
            bw.w(s, width)
        if len(syms) == 4:
            ls = [lengths[s] for s in syms]
            bw.bool(1 if ls == [1,2,3,3] else 0)
        return
    # complexe
    bw.w(hskip, 2)
    # longueurs du code des longueurs : choisir un code valide simple.
    # On code les symboles de longueur effectivement utilises + repeats.
    used = sorted(set(lengths) | {16, 17})
    # attribuer des longueurs de cl-code completes (Kraft=1 sur 32)
    # strategie : longueurs egales puissance de deux, ajuste dernier.
    cl_lengths = [0] * 18
    n = len(used)
    if n == 1:
        cl_lengths[used[0]] = 1
        # espace 32-16=16 restant : ajouter un symbole fictif longueur1
        # non utilise mais present dans l'ordre apres hskip
        for s in CL_ORDER[hskip:]:
            if cl_lengths[s] == 0 and s != used[0]:
                cl_lengths[s] = 1
                break
    else:
        L = bitlen(n - 1)
        for s in used:
            cl_lengths[s] = L
        # Kraft : n * 2^-L <= 1 ; completer en raccourcissant
        space = 32 - n * (32 >> L)
        idx = 0
        while space > 0:
            s = used[idx % n]
            if cl_lengths[s] > 1:
                gain = (32 >> (cl_lengths[s] - 1)) - (32 >> cl_lengths[s])
                if gain <= space:
                    cl_lengths[s] -= 1
                    space -= gain
            idx += 1
            if idx > 1000:
                raise ValueError("cl code incomplet")
    space = 32
    for oi in range(hskip, 18):
        if space == 0:
            break
        s = CL_ORDER[oi]
        v = cl_lengths[s]
        code, nb = CL_VALUE_CODE[v]
        bw.w(code, nb)
        if v:
            space -= 32 >> v
    assert space == 0, f"espace cl {space}"
    cl_codes = canonical_codes(cl_lengths)
    if repeat_plan is None:
        # plan direct : chaque longueur, avec repeats 16/17 pour runs
        repeat_plan = []
        i = 0; prev = 8
        while i < alphabet:
            run = 1
            while i + run < alphabet and lengths[i + run] == lengths[i]:
                run += 1
            if lengths[i] == 0 and run >= 3:
                take = min(run, 10)
                repeat_plan.append((17, take - 3))
                i += take
                if i < alphabet and lengths[i] == 0:
                    # direct zero entre repeats (semantique cumulative)
                    repeat_plan.append((0, None))
                    i += 1
            elif lengths[i] != 0 and lengths[i] == prev and run >= 3:
                take = min(run, 6)
                repeat_plan.append((16, take - 3))
                i += take
                if i < alphabet and lengths[i] == prev:
                    repeat_plan.append((lengths[i], None))
                    i += 1
            else:
                repeat_plan.append((lengths[i], None))
                if lengths[i]:
                    prev = lengths[i]
                i += 1
    # tronquer le plan quand l'espace Kraft est epuise (le decodeur
    # s'arrete et remplit le reste de zeros)
    space = 32768; prev = 8; truncated = []
    for sym, extra in repeat_plan:
        if space == 0:
            break
        truncated.append((sym, extra))
        if sym < 16:
            if sym:
                prev = sym
                space -= 32768 >> sym
        elif sym == 16:
            space -= (extra + 3) << (15 - prev)
    repeat_plan = truncated
    for sym, extra in repeat_plan:
        code, ln = cl_codes[sym]
        write_huff_code(bw, code, ln)
        if sym == 16:
            bw.w(extra, 2)
        elif sym == 17:
            bw.w(extra, 3)

# ---------------------------------------------------------------------
# Context map + entropy stream builder
# ---------------------------------------------------------------------
def mtf_encode(values):
    mtf = list(range(256))
    out = []
    for v in values:
        i = mtf.index(v)
        out.append(i)
        mtf.pop(i); mtf.insert(0, v)
    return out

SPECIAL_DIST = [
    (0,1),(1,0),(1,1),(-1,1),(0,2),(2,0),(1,2),(-1,2),(2,1),(-2,1),
    (2,2),(-2,2),(0,3),(3,0),(1,3),(-1,3),(3,1),(-3,1),(2,3),(-2,3),
    (3,2),(-3,2),(0,4),(4,0),(1,4),(-1,4),(4,1),(-4,1),(3,3),(-3,3),
]

class Cluster:
    def __init__(self, cfg, freq=None, lengths=None, dist_kind="general",
                 hskip=0, repeat_plan=None):
        self.cfg = cfg
        self.freq = freq
        self.lengths = lengths
        self.dist_kind = dist_kind
        self.hskip = hskip
        self.repeat_plan = repeat_plan

def build_entropy_stream(num_contexts, context_map, clusters, ops,
                         use_prefix=False, log_alpha=7, lz77=None,
                         cmap_kind="simple", cmap_mtf=False,
                         dist_mult=0):
    """ops : liste de ('v', contexte, valeur) ou
             ('copy', contexte, longueur, distance).
    lz77 : (min_symbol, min_length, length_cfg) ou None.
    context_map : cluster par contexte utilisateur (+ distance en dernier
    si lz77, fourni par l'appelant dans la map complete)."""
    total_ctx = num_contexts + (1 if lz77 else 0)
    assert len(context_map) == total_ctx
    bw = BW()
    if lz77:
        bw.bool(1)
        bw.u32([(0,224),(0,512),(0,4096),(15,8)], lz77[0])
        bw.u32([(0,3),(0,4),(2,5),(8,9)], lz77[1])
        write_hybrid_config(bw, lz77[2], 8)
    else:
        bw.bool(0)
    # context map
    if total_ctx == 1:
        pass
    elif cmap_kind == "simple":
        bw.bool(1)
        maxv = max(context_map)
        bpe = bitlen(maxv)
        bw.w(bpe, 2)
        if bpe:
            for v in context_map:
                bw.w(v, bpe)
    elif cmap_kind == "entropy":
        bw.bool(0)
        bw.bool(cmap_mtf)
        values = mtf_encode(context_map) if cmap_mtf else list(context_map)
        # flux imbrique : 1 contexte, 1 cluster ANS large
        freq = [0] * 256
        # frequences proportionnelles aux occurrences, somme 4096
        counts = {}
        for v in values:
            counts[v] = counts.get(v, 0) + 1
        # tokens hybrides cfg (4,2,0) : valeurs < 16 directes
        assert all(v < 16 for v in values)
        for v, c in counts.items():
            freq[v] = max(1, round(4096 * c / len(values)))
        # ajuster somme sur le plus frequent
        diff = 4096 - sum(freq)
        top = max(counts, key=lambda v: counts[v])
        freq[top] += diff
        assert freq[top] > 0
        nested = build_entropy_stream(
            1, [0], [Cluster((4,2,0), freq=freq, dist_kind="general")],
            [('v', 0, v) for v in values], log_alpha=8)
        # recopier les bits du flux imbrique
        bw.bits.extend(nested[1])
    else:
        raise ValueError(cmap_kind)
    bw.bool(use_prefix)
    if not use_prefix:
        bw.w(log_alpha - 5, 2)
    eff_log_alpha = 15 if use_prefix else log_alpha
    for cl in clusters:
        write_hybrid_config(bw, cl.cfg, eff_log_alpha)
        if use_prefix:
            write_prefix_distribution(bw, cl.lengths, cl.dist_kind,
                                      cl.hskip, cl.repeat_plan)
        else:
            write_ans_distribution(bw, cl.freq, log_alpha, cl.dist_kind)
    # tokenisation
    # evenements decodeur : (cluster, token, extra, extra_bits)
    events = []
    produced = []
    for op in ops:
        if op[0] == 'v':
            _, ctx, value = op
            cluster = context_map[ctx]
            token, extra, eb = hybrid_encode(clusters[cluster].cfg, value)
            events.append((cluster, token, extra, eb))
            produced.append(value)
        else:
            _, ctx, length, distance = op
            assert lz77
            min_symbol, min_length, len_cfg = lz77
            cluster = context_map[ctx]
            ltoken, lextra, leb = hybrid_encode(len_cfg, length - min_length)
            events.append((cluster, min_symbol + ltoken, lextra, leb))
            # distance codee
            if dist_mult:
                code = None
                for i, (dx, dy) in enumerate(SPECIAL_DIST):
                    if max(1, dx + dist_mult * dy) == distance:
                        code = i; break
                if code is None:
                    code = 120 + distance - 1
            else:
                code = distance - 1
            dcluster = context_map[-1]
            dtoken, dextra, deb = hybrid_encode(clusters[dcluster].cfg, code)
            events.append((dcluster, dtoken, dextra, deb))
            for _ in range(length):
                produced.append(produced[-distance])
    if use_prefix:
        codes = [canonical_codes(cl.lengths) for cl in clusters]
        for cluster, token, extra, eb in events:
            cl = clusters[cluster]
            if len(cl.lengths) == 1:
                pass
            elif sum(1 for l in cl.lengths if l) == 1:
                pass  # single symbol : aucun bit
            else:
                code, ln = codes[cluster][token]
                write_huff_code(bw, code, ln)
            if eb:
                bw.w(extra, eb)
    else:
        revs = [alias_reverse_map(cl.freq, log_alpha) for cl in clusters]
        token_freqs = []
        for cluster, token, extra, eb in events:
            freq = clusters[cluster].freq[token] \
                if token < len(clusters[cluster].freq) else 0
            assert freq > 0, f"token {token} freq 0 cluster {cluster}"
            token_freqs.append((token, freq, revs[cluster]))
        degenerate = all(
            sum(1 for f in cl.freq if f) == 1 for cl in clusters)
        init_state, words = rans_encode(token_freqs)
        if not degenerate:
            bw.w(init_state, 32)
        for i, (cluster, token, extra, eb) in enumerate(events):
            for w in words[i]:
                bw.w(w, 16)
            if eb:
                bw.w(extra, eb)
    return produced, bw.bits

def stream_bytes(num_contexts, context_map, clusters, ops, **kw):
    produced, bits = build_entropy_stream(num_contexts, context_map,
                                          clusters, ops, **kw)
    bw = BW(); bw.bits = bits
    return produced, bw.bytes()

# ---------------------------------------------------------------------
# Harness driver
# ---------------------------------------------------------------------
TMP = tempfile.mkdtemp(prefix="jxle-test-")
HARNESS = os.path.join(TMP, "harness_jxl_entropy")

def build_harness():
    obj = os.path.join(TMP, "harness.o")
    r = subprocess.run(["nasm", "-f", "elf64", "-o", obj, HARNESS_ASM],
                       cwd=ROOT, capture_output=True, text=True)
    if r.returncode:
        print(r.stdout, r.stderr); return False
    r = subprocess.run(["gcc", "-O2", "-o", HARNESS, HARNESS_C, obj],
                       capture_output=True, text=True)
    if r.returncode:
        print(r.stdout, r.stderr); return False
    return True

def run_harness(args, timeout=10):
    r = subprocess.run([HARNESS] + args, capture_output=True, text=True,
                       timeout=timeout)
    out = {}
    for line in r.stdout.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            out[k] = v
    return r.returncode, out, r.stdout

def write_tmp(name, data):
    p = os.path.join(TMP, name)
    with open(p, "wb") as f:
        f.write(data)
    return p

def entropy_case(name, num_contexts, context_map, clusters, ops,
                 expect_code=0, expect_finish=0, **kw):
    produced, data = stream_bytes(num_contexts, context_map, clusters,
                                  ops, **kw)
    p = write_tmp(name + ".bin", data)
    ctxs = []
    for op in ops:
        ctxs.append(op[1])
    # nombre de valeurs produites : copies comptent longueur fois,
    # contexte repete pour les valeurs copiees (ignore par le decodeur
    # tant qu'une copie est en attente, mais doit etre < num_contexts)
    nval = len(produced)
    ctx_expanded = []
    for op in ops:
        if op[0] == 'v':
            ctx_expanded.append(op[1])
        else:
            ctx_expanded.extend([op[1]] * op[2])
    ctxp = write_tmp(name + ".ctx",
                     b"".join(struct.pack("<H", c) for c in ctx_expanded))
    mult = kw.get("dist_mult", 0)
    rc, out, raw = run_harness(["entropy", p, str(num_contexts),
                                str(nval), ctxp, str(mult)])
    ok = rc == 0 and out.get("header_code") == "0" \
        and out.get("decode_code") == str(expect_code)
    if expect_code == 0:
        vals = [int(x) for x in out.get("values", "").split(",") if x != ""]
        ok = ok and vals == produced \
            and out.get("finish_code") == str(expect_finish)
    check(name, ok, raw[-500:] if not ok else "")
    return out

def headers_of(path):
    rc, out, raw = run_harness(["headers", path])
    return rc, out, raw

# ---------------------------------------------------------------------
# Tests entropie synthetiques
# ---------------------------------------------------------------------
def freq_from_counts(counts, alphabet):
    freq = [0] * alphabet
    total = sum(counts.values())
    for s, c in counts.items():
        freq[s] = max(1, round(4096 * c / total))
    diff = 4096 - sum(freq)
    top = max(counts, key=lambda s: counts[s])
    freq[top] += diff
    assert all(freq[s] > 0 for s in counts) and sum(freq) == 4096
    return freq

def test_entropy_synthetic():
    rng = random.Random(20261225)
    # ANS general, 1 contexte, HybridUint (4,2,0)
    values = [rng.choice([0,1,2,3,5,8,13,21,50,100,300]) for _ in range(200)]
    counts = {}
    for v in values:
        tok, _, _ = hybrid_encode((4,2,0), v)
        counts[tok] = counts.get(tok, 0) + 1
    freq = freq_from_counts(counts, 128)
    entropy_case("ans_general", 1, [0],
                 [Cluster((4,2,0), freq=freq)],
                 [('v',0,v) for v in values], log_alpha=7)
    # ANS simple 2 symboles
    values = [rng.choice([3,7]) for _ in range(100)]
    freq = [0]*32; freq[3] = 3000; freq[7] = 1096
    entropy_case("ans_simple2", 1, [0],
                 [Cluster((5,0,0), freq=freq, dist_kind="simple")],
                 [('v',0,v) for v in values], log_alpha=5)
    # ANS degenere 1 symbole (pas d'etat initial)
    freq = [0]*32; freq[9] = 4096
    entropy_case("ans_degenerate", 1, [0],
                 [Cluster((5,0,0), freq=freq, dist_kind="simple")],
                 [('v',0,9)]*50, log_alpha=5)
    # ANS flat
    values = [rng.randrange(10) for _ in range(150)]
    freq = [410]*6 + [409]*4
    assert sum(freq) == 4096
    entropy_case("ans_flat", 1, [0],
                 [Cluster((4,2,0), freq=freq, dist_kind="flat")],
                 [('v',0,v) for v in values], log_alpha=5)
    # HybridUint configs variees, grandes valeurs
    for cfg in [(0,0,0),(1,0,1),(2,1,1),(3,1,1),(5,2,2),(7,3,2)]:
        values = [v for v in [0,1,2,3,7,15,16,31,100,1000,65535,1<<20,123456]
                      if hybrid_encode(cfg, v)[0] < 256]
        counts = {}
        for v in values:
            tok, _, _ = hybrid_encode(cfg, v)
            assert tok < 256, (cfg, v, tok)
            counts[tok] = counts.get(tok, 0) + 1
        freq = freq_from_counts(counts, 256)
        entropy_case(f"hybrid_{cfg[0]}_{cfg[1]}_{cfg[2]}", 1, [0],
                     [Cluster(cfg, freq=freq)],
                     [('v',0,v) for v in values], log_alpha=8)
    # context map simple, 4 contextes, 2 clusters
    values = [(i % 4, rng.choice([0,1,2,9,40])) for i in range(160)]
    clusters = []
    for cl in range(2):
        counts = {}
        for ctx, v in values:
            if [0,1,0,1][ctx] == cl:
                tok, _, _ = hybrid_encode((3,1,1), v)
                counts[tok] = counts.get(tok, 0) + 1
        clusters.append(Cluster((3,1,1),
                                freq=freq_from_counts(counts, 64)))
    entropy_case("cmap_simple", 4, [0,1,0,1], clusters,
                 [('v',c,v) for c,v in values], log_alpha=6)
    # context map entropy-coded + MTF, 16 contextes, 3 clusters
    cmap = [0,0,1,1,2,2,0,1,2,0,0,1,1,2,2,0]
    values = [(i % 16, rng.choice([0,1,4,20])) for i in range(128)]
    clusters = []
    for cl in range(3):
        counts = {}
        for ctx, v in values:
            if cmap[ctx] == cl:
                tok, _, _ = hybrid_encode((2,1,0), v)
                counts[tok] = counts.get(tok, 0) + 1
        clusters.append(Cluster((2,1,0),
                                freq=freq_from_counts(counts, 64)))
    entropy_case("cmap_entropy", 16, cmap, clusters,
                 [('v',c,v) for c,v in values], log_alpha=6,
                 cmap_kind="entropy")
    entropy_case("cmap_entropy_mtf", 16, cmap, clusters,
                 [('v',c,v) for c,v in values], log_alpha=6,
                 cmap_kind="entropy", cmap_mtf=True)
    # Huffman simple 2/3/4 symboles
    for name, lengths, vals in [
        ("huff_simple2", [1,1,0,0], [0,1,1,0,1,0,0,1]*10),
        ("huff_simple3", [1,2,2,0], [0,1,2,0,2,1,0,0]*10),
        ("huff_simple4a", [2,2,2,2], [0,1,2,3,3,2,1,0]*10),
        ("huff_simple4b", [1,2,3,3], [0,1,2,3,0,0,1,2]*10),
    ]:
        entropy_case(name, 1, [0],
                     [Cluster((2,0,0), lengths=lengths,
                              dist_kind="simple")],
                     [('v',0,v) for v in vals], use_prefix=True)
    # Huffman alphabet 1
    entropy_case("huff_alpha1", 1, [0],
                 [Cluster((0,0,0), lengths=[0],
                          dist_kind="simple")],
                 [('v',0,0)]*20, use_prefix=True)
    # Huffman complexe avec repeats 16/17
    lengths = [0]*10 + [3,3,3,3,3,3,3,3] + [0]*12 + [4,4,4,4] \
        + [5,5,5,5,5,5,5,5]
    # Kraft : 8/8=1 deja plein ; ajuster
    lengths = [2,2,3,3,3,3] + [0]*10 + [4,4,4,4] + [0]*6 + [5,5,5,5]
    # Kraft: 2/4+4/8+4/16+4/32 = .5+.5+.25+.125 >1 ; corriger
    lengths = [3,3,3,3,3,3,3,3] + [0]*20 + [4,4] + [0]*4
    # Kraft: 8/8 + 2/16 >1 ; version finale simple et complete :
    lengths = [2,3,3,3,3] + [0]*11 + [4,4,4,4] + [0]*8
    # Kraft: 1/4+4/8+4/16 = 1.0
    vals = [rng.choice([0,1,2,3,4,16,17,18,19]) for _ in range(150)]
    entropy_case("huff_complex", 1, [0],
                 [Cluster((5,2,1), lengths=lengths,
                          dist_kind="complex")],
                 [('v',0,v) for v in vals], use_prefix=True)
    # Huffman complexe hskip=2 (premieres entrees ordre sautees si zero)
    lengths2 = [3,3,3,3,3,3,3,3] + [0]*8
    entropy_case("huff_complex_hskip", 1, [0],
                 [Cluster((3,1,1), lengths=lengths2,
                          dist_kind="complex", hskip=2)],
                 [('v',0,rng.choice([0,1,2,3,4,5,6,7]))
                  for _ in range(80)],
                 use_prefix=True)
    # LZ77 plain (multiplicateur 0), ANS
    ops = [('v',0,v) for v in [10,20,30,40,50,60,70,80]]
    ops += [('copy',0,8,8), ('v',0,99), ('copy',0,12,9),
            ('copy',0,5,1), ('v',0,7), ('copy',0,20,27)]
    # cluster valeurs : tokens < 224 directs cfg (8,0,0) split=8
    counts = {}
    for op in ops:
        if op[0] == 'v':
            counts[op[2]] = counts.get(op[2], 0) + 1
        else:
            tok, _, _ = hybrid_encode((2,1,0), op[2] - 3)
            counts[224 + tok] = counts.get(224 + tok, 0) + 1
    freq_v = freq_from_counts(counts, 256)
    # cluster distance : codes distance-1
    dcounts = {}
    for op in ops:
        if op[0] == 'copy':
            tok, _, _ = hybrid_encode((3,1,1), op[3] - 1)
            dcounts[tok] = dcounts.get(tok, 0) + 1
    freq_d = freq_from_counts(dcounts, 256)
    entropy_case("lz77_plain", 1, [0,1],
                 [Cluster((8,0,0), freq=freq_v),
                  Cluster((3,1,1), freq=freq_d)],
                 ops, log_alpha=8, lz77=(224,3,(2,1,0)))
    # LZ77 distances speciales, multiplicateur 8 (largeur)
    ops = [('v',0,v) for v in range(24)]
    ops += [('copy',0,8,8),      # (0,1) -> 8
            ('copy',0,4,1),      # (1,0) -> 1
            ('copy',0,6,9),      # (1,1) -> 9
            ('copy',0,6,7),      # (-1,1) -> 7
            ('copy',0,10,16)]    # (0,2) -> 16
    counts = {}
    for op in ops:
        if op[0] == 'v':
            counts[op[2]] = counts.get(op[2], 0) + 1
        else:
            tok, _, _ = hybrid_encode((2,1,0), op[2] - 3)
            counts[224 + tok] = counts.get(224 + tok, 0) + 1
    freq_v = freq_from_counts(counts, 256)
    dcounts = {}
    for op in ops:
        if op[0] == 'copy':
            code = next(i for i,(dx,dy) in enumerate(SPECIAL_DIST)
                        if max(1, dx + 8*dy) == op[3])
            tok, _, _ = hybrid_encode((3,1,1), code)
            dcounts[tok] = dcounts.get(tok, 0) + 1
    freq_d = freq_from_counts(dcounts, 256)
    entropy_case("lz77_special", 1, [0,1],
                 [Cluster((8,0,0), freq=freq_v),
                  Cluster((3,1,1), freq=freq_d)],
                 ops, log_alpha=8, lz77=(224,3,(2,1,0)), dist_mult=8)
    # LZ77 + Huffman
    ops = [('v',0,v) for v in [1,2,3,4,5,6]]
    ops += [('copy',0,6,6), ('v',0,9), ('copy',0,9,13)]
    # tokens valeurs : 1..6,9 et 224+ltoken ; alphabet prefix 256
    lengths = [0]*256
    # longueurs completes sur les tokens utilises
    used = [1,2,3,4,5,6,9]
    ltokens = []
    for op in ops:
        if op[0] == 'copy':
            tok, _, _ = hybrid_encode((2,1,0), op[2] - 3)
            ltokens.append(224 + tok)
    used += sorted(set(ltokens))
    # code complet : 7 symboles longueur 3, 2 longueur 4
    assert len(used) == 9, used
    for s in used[:7]:
        lengths[s] = 3
    for s in used[7:]:
        lengths[s] = 4
    dlengths = [4]*16
    entropy_case("lz77_huffman", 1, [0,1],
                 [Cluster((8,0,0), lengths=lengths,
                          dist_kind="complex"),
                  Cluster((3,1,1), lengths=dlengths,
                          dist_kind="complex")],
                 ops, use_prefix=True, lz77=(224,3,(2,1,0)))

def test_alias_perm():
    rng = random.Random(7)
    for log_alpha in (5, 6, 7, 8):
        size = 1 << log_alpha
        weights = [rng.choice([0,0,1,5,20,100]) for _ in range(size)]
        if sum(weights) == 0:
            weights[0] = 1
        freq = [0]*size
        for i, w in enumerate(weights):
            freq[i] = w * 4096 // sum(weights)
        diff = 4096 - sum(freq)
        top = max(range(size), key=lambda i: weights[i])
        freq[top] += diff
        p = write_tmp(f"alias{log_alpha}.bin",
                      b"".join(struct.pack("<H", f) for f in freq))
        rc, out, raw = run_harness(["alias", p, str(log_alpha)])
        expect = build_alias(freq, log_alpha)
        ok = rc == 0 and out.get("code") == "0"
        for i, e in enumerate(expect):
            want = f"{e[0]},{e[1]},{e[2]},{e[3]},{e[4]}"
            if out.get(f"entry{i}") != want:
                ok = False
        # propriete : chaque symbole freq fois, offsets 0..freq-1
        rev = alias_reverse_map(freq, log_alpha)
        for s in range(size):
            offs = sorted(o for (ss, o) in rev if ss == s)
            if offs != list(range(freq[s])):
                ok = False
        check(f"alias_log{log_alpha}", ok, raw[-300:])
    for n in (1, 2, 5, 15, 64):
        perm = list(range(n)); rng.shuffle(perm)
        # lehmer depuis perm
        rest = list(range(n)); lehmer = []
        for v in perm:
            lehmer.append(rest.index(v)); rest.remove(v)
        p = write_tmp(f"perm{n}.bin",
                      b"".join(struct.pack("<I", x) for x in lehmer))
        rc, out, raw = run_harness(["perm", p])
        got = [int(x) for x in out.get("perm","").split(",") if x != ""]
        check(f"perm_{n}", rc == 0 and got == perm, raw[-200:])

# ---------------------------------------------------------------------
# Headers synthetiques
# ---------------------------------------------------------------------
SIZE_DIST = [(9,1),(13,1),(18,1),(30,1)]

def synth_codestream(width=64, height=48, meta="default", frame="vardct",
                     toc_sizes=(10,), permuted=False, extra=b"\x00"*64,
                     tone_default=True, want_icc=False, animation=False,
                     crop=None, passes=1, name=b"", grey=False,
                     alpha=False, group_shift=1, preview=False,
                     spot=False, restoration_custom=False):
    bw = BW()
    bw.w(0xFF, 8); bw.w(0x0A, 8)
    # SizeHeader non-small, ratio 0
    bw.bool(0)
    bw.u32(SIZE_DIST, height)
    bw.w(0, 3)
    bw.u32(SIZE_DIST, width)
    if meta == "default":
        bw.bool(1)
    else:
        bw.bool(0)
        bw.bool(animation or preview)   # extra_fields
        if animation or preview:
            bw.w(0, 3)                  # orientation 1
            bw.bool(0)                  # intrinsic
            bw.bool(preview)            # preview
            if preview:
                bw.bool(1)              # div8
                bw.u32([(0,16),(0,32),(5,1),(9,33)], 2)
                bw.w(1, 3)              # ratio 1:1
            bw.bool(animation)          # animation
            if animation:
                bw.u32([(0,100),(0,1000),(10,1),(30,1)], 10)
                bw.u32([(0,1),(0,1001),(8,1),(10,1)], 1)
                bw.u32([(0,0),(3,0),(16,0),(32,0)], 0)
                bw.bool(0)              # timecodes
        bw.bool(0)                      # bit depth entier
        bw.u32([(0,8),(0,10),(0,12),(6,1)], 8)
        bw.bool(1)                      # modular16
        bw.u32([(0,0),(0,1),(4,2),(12,1)], 1 if (alpha or spot) else 0)
        if spot:
            bw.bool(0)                  # extra channel explicit
            bw.enum(2)                  # spot colour
            bw.bool(0)
            bw.u32([(0,8),(0,10),(0,12),(6,1)], 8)
            bw.u32([(0,0),(0,3),(0,4),(3,1)], 0)
            bw.name(b"spot")
            for _ in range(4):
                bw.w(0x3800, 16)        # F16 0.5
        elif alpha:
            bw.bool(1)                  # extra channel all_default
        bw.bool(0 if (grey or alpha or spot) else 1)   # xyb
        if want_icc:
            bw.bool(0)                  # colour all_default ? non
            bw.bool(1)                  # want_icc
        elif grey:
            bw.bool(0); bw.bool(0)      # colour explicit, no icc
            bw.enum(1)                  # grey
            bw.enum(1)                  # D65
            bw.bool(0)                  # gamma
            bw.enum(13)                 # sRGB transfer
            bw.enum(1)                  # intent
        else:
            bw.bool(1)                  # colour sRGB default
        if animation or preview:
            bw.bool(tone_default)
            if not tone_default:
                bw.w(0x5C00, 16)        # intensity 256.0 approx F16
                bw.w(0, 16)
                bw.bool(0)
                bw.w(0, 16)
        bw.extensions(0)
    bw.bool(1)                          # custom transform default
    bw.align()
    # FrameHeader
    if frame == "all_default":
        bw.bool(1)
    else:
        bw.bool(0)
        bw.u32([(0,0),(0,1),(0,2),(0,3)], 0)   # regular
        bw.bool(1 if frame == "modular" else 0)
        bw.u64(0)                       # flags
        if grey or alpha or spot:
            bw.bool(0)                  # do_YCbCr
        bw.u32([(0,1),(0,2),(0,4),(0,8)], 1)   # upsampling
        if alpha or spot:
            bw.u32([(0,1),(0,2),(0,4),(0,8)], 1)
        if frame == "modular":
            bw.w(group_shift, 2)
        elif not (grey or alpha or spot):
            bw.w(2, 3); bw.w(2, 3)      # x/b qm (XYB VarDCT)
        bw.u32([(0,1),(0,2),(0,3),(3,4)], passes)
        if passes > 1:
            bw.u32([(0,0),(0,1),(0,2),(1,3)], 1)   # num_ds
            for _ in range(passes - 1):
                bw.w(0, 2)              # shift
            bw.u32([(0,1),(0,2),(0,4),(0,8)], 2)   # downsample
            bw.u32([(0,0),(0,1),(0,2),(3,0)], 0)   # last_pass
        if crop:
            bw.bool(1)
            for v in crop:              # x0,y0 signes puis w,h
                bw.u32([(8,0),(11,256),(14,2304),(30,18688)], v)
        else:
            bw.bool(0)
        bw.u32([(0,0),(0,1),(0,2),(2,3)], 0)   # blending replace
        if crop:
            bw.u32([(0,0),(0,1),(0,2),(0,3)], 0)  # source
        if alpha or spot:
            bw.u32([(0,0),(0,1),(0,2),(2,3)], 0)
            if crop:
                bw.u32([(0,0),(0,1),(0,2),(0,3)], 0)
        if animation:
            bw.u32([(0,0),(0,1),(8,0),(32,0)], 1)  # duration
        bw.bool(1)                      # is_last
        bw.name(name)
        if restoration_custom:
            bw.bool(0)                  # restoration explicit
            bw.bool(1)                  # gab
            bw.bool(1)                  # gab_custom
            for _ in range(6):
                bw.w(0x3800, 16)
            bw.w(1, 2)                  # epf_iters
            if frame != "modular":
                bw.bool(1)              # epf_sharp_custom
                for _ in range(8):
                    bw.w(0x3800, 16)
            bw.bool(1)                  # epf_weight_custom
            for _ in range(5):
                bw.w(0x3800, 16)
            bw.bool(1)                  # epf_sigma_custom
            for _ in range(3 if frame == "modular" else 4):
                bw.w(0x3800, 16)
            if frame == "modular":
                bw.w(0x3800, 16)        # epf_sigma_for_modular
            bw.extensions(0)
        else:
            bw.bool(1)                  # restoration default
        bw.extensions(0)
    # TOC
    entries = len(toc_sizes)
    if permuted:
        bw.bool(1)
        # permutation inverse : lehmer choisi
        lehmer = [entries - 1 - i if i < entries - 1 else 0
                  for i in range(entries)]
        # rendre valide : lehmer[i] < entries-i
        lehmer = [min(lehmer[i], entries - 1 - i) for i in range(entries)]
        nctx = bitlen(entries - 1) + 1
        cmap = [0] * nctx
        ops = []
        for i in range(entries - 1):
            ctx = bitlen(entries - i - 1)
            ops.append(('v', ctx, lehmer[i]))
        counts = {}
        for _, _, v in ops:
            tok, _, _ = hybrid_encode((3,1,1), v)
            counts[tok] = counts.get(tok, 0) + 1
        freq = freq_from_counts(counts, 64)
        _, bits = build_entropy_stream(
            nctx, cmap, [Cluster((3,1,1), freq=freq)], ops, log_alpha=6)
        bw.bits.extend(bits)
        synth_codestream.last_lehmer = lehmer
    else:
        bw.bool(0)
    bw.align()
    for s in toc_sizes:
        bw.u32([(10,0),(14,1024),(22,17408),(30,4211712)], s)
    bw.align()
    data = bw.bytes() + extra[:sum(toc_sizes)]
    return data

def test_headers_synthetic():
    cases = [
        ("synth_vardct", synth_codestream(), {"width":"64","height":"48",
         "frame0_encoding":"0","frame0_toc_entries":"1"}),
        ("synth_modular", synth_codestream(meta="explicit", frame="modular"),
         {"frame0_encoding":"1","xyb":"1"}),
        ("synth_grey", synth_codestream(meta="explicit", frame="modular",
                                        grey=True),
         {"colour_space":"1","xyb":"0"}),
        ("synth_alpha", synth_codestream(meta="explicit", frame="modular",
                                         alpha=True),
         {"num_extra":"1","ec0_type":"0","ec0_bps":"8"}),
        ("synth_anim", synth_codestream(meta="explicit", animation=True),
         {"have_animation":"1","tps_num":"10","frame0_duration":"1"}),
        ("synth_crop", synth_codestream(meta="explicit", frame="modular",
                                        crop=[2,4,32,24]),
         {"frame0_crop":"1","frame0_x0":"1","frame0_y0":"2",
          "frame0_w":"32","frame0_h":"24"}),
        ("synth_name", synth_codestream(name=b"test-frame"),
         {"frame0_name":"test-frame","frame0_name_len":"10"}),
        ("synth_all_default_frame", synth_codestream(frame="all_default"),
         {"frame0_type":"0","frame0_is_last":"1"}),
    ]
    for name, data, expect in cases:
        p = write_tmp(name + ".jxl", data)
        rc, out, raw = headers_of(p)
        ok = rc == 0 and out.get("header_code") == "0" \
            and out.get("frame0_toc_code") == "0"
        for k, v in expect.items():
            ok = ok and out.get(k) == v
        check(name, ok, raw[-400:])
    # passes multiples : TOC 5 entrees
    data = synth_codestream(meta="explicit", frame="modular", passes=2,
                            toc_sizes=(3,3,3,3,3), extra=b"\x00"*32)
    p = write_tmp("synth_passes.jxl", data)
    rc, out, raw = headers_of(p)
    check("synth_passes", out.get("frame0_passes") == "2"
          and out.get("frame0_toc_entries") == "5"
          and out.get("frame0_toc_code") == "0", raw[-300:])
    # preview : refus UNSUPPORTED, dimensions lues
    data = synth_codestream(meta="explicit", preview=True)
    p = write_tmp("synth_preview.jxl", data)
    rc, out, raw = headers_of(p)
    check("synth_preview_refus", out.get("header_code") == "3"
          and out.get("preview_w") == "16"
          and out.get("preview_h") == "16", raw[-300:])
    # spot colour + restauration custom
    data = synth_codestream(meta="explicit", frame="modular", spot=True,
                            restoration_custom=True)
    p = write_tmp("synth_spot_restoration.jxl", data)
    rc, out, raw = headers_of(p)
    check("synth_spot_restoration", out.get("header_code") == "0"
          and out.get("ec0_type") == "2"
          and out.get("frame0_toc_code") == "0", raw[-300:])
    # tone mapping non defaut : refus UNSUPPORTED (3)
    data = synth_codestream(meta="explicit", animation=True,
                            tone_default=False)
    p = write_tmp("synth_tone.jxl", data)
    rc, out, raw = headers_of(p)
    check("synth_tone_refus", out.get("header_code") == "3"
          and out.get("tone_default") == "0", raw[-300:])
    # ICC : refus UNSUPPORTED (3)
    data = synth_codestream(meta="explicit", want_icc=True)
    p = write_tmp("synth_icc.jxl", data)
    rc, out, raw = headers_of(p)
    check("synth_icc_refus", out.get("header_code") == "3"
          and out.get("want_icc") == "1", raw[-300:])
    # TOC permute synthetique, 5 entrees (320x240 VarDCT = 2 groupes)
    sizes = (5, 6, 7, 8, 9)
    data = synth_codestream(width=320, height=240, toc_sizes=sizes,
                            permuted=True, extra=b"\xAB"*64)
    lehmer = synth_codestream.last_lehmer
    rest = list(range(5)); perm = []
    for v in lehmer:
        perm.append(rest.pop(v))
    p = write_tmp("synth_toc_perm.jxl", data)
    rc, out, raw = headers_of(p)
    ok = out.get("frame0_toc_code") == "0" \
        and out.get("frame0_toc_permuted") == "1" \
        and out.get("frame0_sizes") == ",".join(map(str, sizes)) \
        and out.get("frame0_perm") == ",".join(map(str, perm))
    check("synth_toc_perm", ok, raw[-400:])
    # conteneur ISOBMFF synthetique jxlc + refus jxlp
    codestream = synth_codestream()
    def box(typ, payload):
        return struct.pack(">I", len(payload) + 8) + typ + payload
    container = box(b"JXL ", b"\x0d\x0a\x87\x0a") \
        + box(b"ftyp", b"jxl " + struct.pack(">I", 0) + b"jxl ") \
        + box(b"jxlc", codestream)
    p = write_tmp("synth_container.jxl", container)
    rc, out, raw = headers_of(p)
    check("synth_container", out.get("find_code") == "0"
          and out.get("width") == "64"
          and out.get("frame0_toc_code") == "0", raw[-300:])
    container_p = box(b"JXL ", b"\x0d\x0a\x87\x0a") \
        + box(b"ftyp", b"jxl " + struct.pack(">I", 0) + b"jxl ") \
        + box(b"jxlp", struct.pack(">I", 0x80000000) + codestream)
    p = write_tmp("synth_container_jxlp.jxl", container_p)
    rc, out, raw = headers_of(p)
    check("synth_container_jxlp_refus", out.get("find_code") == "3",
          raw[-200:])

# ---------------------------------------------------------------------
# Corpus reel ffmpeg/libjxl + ffprobe
# ---------------------------------------------------------------------
EXPECTED = {
    # fichier: (width, height, encoding frame0, xyb, num_extra)
    "rgblossy.jxl": (64, 48, 0, 1, 0),
    "rgbmod.jxl": (64, 48, 1, 0, 0),
    "mod64.jxl": (64, 48, 1, 0, 1),
    "lossy64.jxl": (64, 48, 0, 1, 1),
    "gray.jxl": (37, 23, 1, 0, 0),
    "modlossy64.jxl": (64, 48, 1, 1, 0),
    "lossy320.jxl": (320, 240, 0, 1, 0),
    "mod320e5.jxl": (320, 240, 1, 0, 0),
    "rgb16mod.jxl": (64, 48, 1, 0, 0),
    "c8x8-mod.jxl": (8, 8, 1, 0, 0),
}

def ffprobe_dims(path):
    if not shutil.which("ffprobe"):
        return None
    r = subprocess.run(["ffprobe", "-v", "error", "-show_entries",
                        "stream=width,height", "-of", "csv=p=0", path],
                       capture_output=True, text=True)
    if r.returncode:
        return None
    parts = r.stdout.strip().split(",")
    return int(parts[0]), int(parts[1])

def test_corpus():
    for fn, (w, h, enc, xyb, extra) in EXPECTED.items():
        path = os.path.join(CORPUS, fn)
        if not os.path.exists(path):
            check(f"corpus_{fn}", False, "absent")
            continue
        rc, out, raw = headers_of(path)
        ok = rc == 0 and out.get("header_code") == "0" \
            and out.get("width") == str(w) and out.get("height") == str(h) \
            and out.get("frame0_encoding") == str(enc) \
            and out.get("xyb") == str(xyb) \
            and out.get("num_extra") == str(extra)
        # derniere frame : fin des sections == fin du codestream
        frames = [k for k in out if k.endswith("_end_bitpos")]
        last = max(frames, key=lambda k: int(k[5]))
        ok = ok and out[last] == out[last.replace("end_bitpos", "file_bits")]
        dims = ffprobe_dims(path)
        if dims is not None:
            ok = ok and dims == (w, h)
        check(f"corpus_{fn}", ok, raw[-400:])
    # regeneration fraiche via ffmpeg si disponible
    if shutil.which("ffmpeg") and not QUICK:
        src = os.path.join(TMP, "src.png")
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i",
                        "testsrc2=s=96x64", "-frames:v", "1", "-pix_fmt",
                        "rgba", src, "-y"], check=False)
        for name, args, enc in [
            ("fresh_modular", ["-distance", "0", "-modular", "1"], "1"),
            ("fresh_lossy", ["-distance", "1"], "0"),
        ]:
            outp = os.path.join(TMP, name + ".jxl")
            r = subprocess.run(["ffmpeg", "-v", "error", "-i", src,
                                "-c:v", "libjxl"] + args + [outp, "-y"],
                               capture_output=True, text=True)
            if r.returncode:
                check(name, False, r.stderr[-300:])
                continue
            rc, out, raw = headers_of(outp)
            dims = ffprobe_dims(outp)
            ok = out.get("width") == "96" and out.get("height") == "64" \
                and out.get("frame0_encoding") == enc \
                and dims == (96, 64) \
                and out.get("frame0_end_bitpos") == out.get("frame0_file_bits")
            check(name, ok, raw[-400:])

# ---------------------------------------------------------------------
# Fuzz mutations guard-page
# ---------------------------------------------------------------------
def test_fuzz():
    rng = random.Random(1234)
    seeds = []
    for fn in ("rgblossy.jxl", "mod320e5.jxl", "rgb16mod.jxl"):
        with open(os.path.join(CORPUS, fn), "rb") as f:
            seeds.append(f.read())
    # flux entropie synthetique comme graine
    values = [rng.choice([0,1,2,5,20,100]) for _ in range(80)]
    counts = {}
    for v in values:
        tok, _, _ = hybrid_encode((4,2,0), v)
        counts[tok] = counts.get(tok, 0) + 1
    _, ent = stream_bytes(1, [0],
                          [Cluster((4,2,0),
                                   freq=freq_from_counts(counts, 128))],
                          [('v',0,v) for v in values], log_alpha=7)
    n = 60 if QUICK else 300
    crashes = 0
    for i in range(n):
        data = bytearray(rng.choice(seeds))
        for _ in range(rng.randrange(1, 8)):
            if data:
                data[rng.randrange(len(data))] = rng.randrange(256)
        if rng.random() < 0.3 and data:
            data = data[:rng.randrange(len(data) + 1)]
        p = write_tmp("fuzz.jxl", bytes(data))
        try:
            rc, out, raw = run_harness(["fuzz-headers", p], timeout=5)
            if rc < 0:
                crashes += 1
                print(f"  crash headers iter {i} rc={rc}")
        except subprocess.TimeoutExpired:
            crashes += 1
            print(f"  timeout headers iter {i}")
    check(f"fuzz_headers_{n}", crashes == 0)
    crashes = 0
    for i in range(n):
        data = bytearray(ent)
        for _ in range(rng.randrange(1, 6)):
            data[rng.randrange(len(data))] = rng.randrange(256)
        if rng.random() < 0.3:
            data = data[:rng.randrange(len(data) + 1)]
        p = write_tmp("fuzz-ent.bin", bytes(data))
        try:
            rc, out, raw = run_harness(["fuzz-entropy", p, "1"], timeout=5)
            if rc < 0:
                crashes += 1
                print(f"  crash entropy iter {i} rc={rc}")
        except subprocess.TimeoutExpired:
            crashes += 1
            print(f"  timeout entropy iter {i}")
    check(f"fuzz_entropy_{n}", crashes == 0)
    # truncations systematiques (guard-page)
    crashes = 0; total = 0
    for length in range(0, len(seeds[0]) + 1, 7):
        p = write_tmp("trunc.jxl", seeds[0][:length])
        total += 1
        try:
            rc, out, raw = run_harness(["fuzz-headers", p], timeout=5)
            if rc < 0:
                crashes += 1
        except subprocess.TimeoutExpired:
            crashes += 1
    for length in range(0, len(ent) + 1):
        p = write_tmp("trunc-ent.bin", ent[:length])
        total += 1
        try:
            rc, out, raw = run_harness(["fuzz-entropy", p, "1"], timeout=5)
            if rc < 0:
                crashes += 1
        except subprocess.TimeoutExpired:
            crashes += 1
    check(f"fuzz_truncations_{total}", crashes == 0)

def test_win64():
    obj = os.path.join(TMP, "harness_win64.obj")
    r = subprocess.run(["nasm", "-f", "win64", "-o", obj, HARNESS_ASM],
                       cwd=ROOT, capture_output=True, text=True)
    check("win64_assembly", r.returncode == 0 and os.path.getsize(obj) > 0,
          r.stderr[-300:])

def main():
    t0 = time.time()
    if not build_harness():
        print("FAIL build_harness")
        return 1
    check("build_harness", True)
    test_alias_perm()
    test_entropy_synthetic()
    test_headers_synthetic()
    test_corpus()
    test_fuzz()
    test_win64()
    print(f"\n{PASSES} PASS, {len(FAILURES)} FAIL, "
          f"{time.time()-t0:.1f}s")
    if FAILURES:
        print("echecs :", ", ".join(FAILURES))
    return 1 if FAILURES else 0

if __name__ == "__main__":
    sys.exit(main())
