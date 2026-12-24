#!/usr/bin/env python3
"""JPEG via harnais capacites reelles (tests/png/harness_caps mode j) :
rc, detail sous-code, src verifies contre le manifest."""
import json, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HERE = os.path.dirname(os.path.abspath(__file__))
NASM = os.path.expanduser("~/workspace/tools/nasm/nasm")
if not os.path.exists(NASM):
    NASM = "nasm"

def main():
    subprocess.run([NASM, "-f", "elf64", "tests/png/harness_lib.asm",
                    "-o", "tests/png/harness_lib.o"], cwd=ROOT, check=True)
    subprocess.run(["gcc", "-O2", "tests/png/harness_caps.c",
                    "tests/png/harness_lib.o", "-o", "tests/png/harness_caps"],
                   cwd=ROOT, check=True)
    cases = json.load(open(os.path.join(HERE, "corpus", "manifest.json")))
    ok = 0
    for c in cases:
        path = os.path.join(HERE, "corpus", c["file"])
        r = subprocess.run([os.path.join(ROOT, "tests/png/harness_caps"), "j", path],
                           capture_output=True, text=True, timeout=60)
        m = dict(re.findall(r"(\w+)=([0-9x]+)", r.stdout))
        rc = int(m.get("rc", -1)); detail = int(m.get("detail", 0))
        src = m.get("src", "?")
        problems = []
        if rc != c["expected_rc"]:
            problems.append(f"rc={rc} attendu {c['expected_rc']}")
        if c["detail_low"] is not None and (detail & 0xFF) != c["detail_low"]:
            problems.append(f"detail sous-code={detail & 0xFF} attendu {c['detail_low']}")
        if src != c["src"]:
            problems.append(f"src={src} attendu {c['src']}")
        status = "OK " if not problems else "ECHEC"
        if not problems:
            ok += 1
        print(f"{status} {c['file']} rc={rc} src={src} out={m.get('out')} "
              f"detail={detail}/0x{detail:08X} (sous-code={detail & 0xFF}) "
              f"{c['note']} {'; '.join(problems)}")
    print(f"JPEG v28 : {ok}/{len(cases)}")
    return 0 if ok == len(cases) else 1

if __name__ == "__main__":
    sys.exit(main())
