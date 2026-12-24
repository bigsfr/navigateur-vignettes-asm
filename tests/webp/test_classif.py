#!/usr/bin/env python3
"""Classification WebP : rc 1 = VP8L decode, rc 4 = lossy/anime sans
decodeur (raison=7 cote navigateur), rc 0 = refus (raison=3).
Deux voies navigateur verifiees par simulation du dispatch main.asm :
extension .webp (formats.inc route S -> DecodeNativeAll signature) et
.jpg deguise WebP (DecodeJpegEntry) : premier chunk VP8 ou VP8X anime
= raison=7 immediat detail 27, sinon DecodeWebpNative voie 'W',
retour 4 -> raison=7, retour 0 -> raison=3, retour 1 -> decode.
detail sous-code et src (canvas VP8X) verifies quand le manifest les
donne."""
import json, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
NASM = os.path.expanduser("~/workspace/tools/nasm/nasm")
if not os.path.exists(NASM):
    NASM = "nasm"

def dispatch_raison(path, rc):
    """Simule les deux dispatchs main.asm (identiques pour WebP)."""
    data = open(path, "rb").read()
    if len(data) >= 16 and data[12:16] == b"VP8 ":
        return 7
    if len(data) >= 21 and data[12:16] == b"VP8X" and data[20] & 2:
        return 7
    return {1: 0, 4: 7}.get(rc, 3)

def main():
    subprocess.run([NASM, "-f", "elf64", "harness.asm", "-o", "harness.o"],
                   cwd=HERE, check=True)
    subprocess.run(["gcc", "-O2", "harness.c", "harness.o", "-o", "harness"],
                   cwd=HERE, check=True)
    cases = json.load(open(os.path.join(HERE, "corpus_classif", "manifest.json")))
    ok = 0
    for c in cases:
        path = os.path.join(HERE, "corpus_classif", c["file"])
        r = subprocess.run([os.path.join(HERE, "harness"), path],
                           capture_output=True, text=True, timeout=60)
        m = dict(re.findall(r"(\w+)=([0-9x]+)", r.stdout))
        rc = int(m.get("rc", -1)); detail = int(m.get("detail", 0))
        src = m.get("src", "?")
        raison = dispatch_raison(path, rc)
        expected_raison = {1: 0, 4: 7, 0: 3}[c["expected_rc"]]
        problems = []
        if rc != c["expected_rc"]:
            problems.append(f"rc={rc} attendu {c['expected_rc']}")
        if raison != expected_raison:
            problems.append(f"raison={raison} attendue {expected_raison}")
        if c.get("detail_low") is not None and (detail & 0xFF) != c["detail_low"]:
            problems.append(f"detail sous-code={detail & 0xFF} attendu {c['detail_low']}")
        if c.get("src") and src != c["src"]:
            problems.append(f"src={src} attendu {c['src']}")
        status = "OK " if not problems else "ECHEC"
        if not problems:
            ok += 1
        print(f"{status} {c['file']} chunks={c['chunks']} rc={rc} raison={raison} "
              f"src={src} detail={detail} (sous-code={detail & 0xFF}) "
              f"{'; '.join(problems)}")
    print(f"classification WebP : {ok}/{len(cases)}")
    return 0 if ok == len(cases) else 1

if __name__ == "__main__":
    sys.exit(main())
