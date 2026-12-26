#!/usr/bin/env python3
"""Une commande pour les tests, clone neuf compris.

    python3 tests/run_tests.py           suite par defaut (sans corpus)
    python3 tests/run_tests.py --all     tous les tests trouves (rapport)
    python3 tests/run_tests.py --list    liste seulement

Environnement :
    NASM=/chemin/nasm        assembleur (defaut : nasm du PATH)
    NAV_CORPUS=/dossier      corpus de reference externe optionnel
                             (fichiers de Jerome ; defaut relatif
                             tests/corpus-local, absent d'un clone)
    NAV_WORKSPACE=/dossier   idem pour les tests GRA historiques

La suite par defaut ne depend d'aucun chemin absolu ni corpus :
securite (fonction ASM executee), GIF entrelace pixel-exact,
capture molette, drag OLE,
pixelisation, plus assemblage NASM win64 de main.asm.
--all lance aussi les tests de decodeurs : ceux qui exigent le
corpus externe ou un corpus genere (tests/png/corpus, regenere
par tests/png/gen_png.py) echouent proprement sans lui ; le
rapport distingue OK / ECHEC, code de sortie non nul si echec
dans la suite demandee.
"""
import os
import pathlib
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT = ["tests/test_securite.py", "tests/test_gif_decode.py", "tests/test_capture_molette_v44.py",
           "tests/test_drag_v38.py", "tests/test_pixel_v40.py",
           "tests/test_webp_alph_reserved.py", "tests/test_retro_amiga.py",
           "tests/test_retro_atari_c64.py", "tests/test_retro_misc.py", "tests/test_xcf.py", "tests/jxl/test_v56.py", "tests/vn/test.py", "tests/vn/test_more.py", "tests/vn/test_tlg.py", "tests/vn/test_hg.py"]

def run_one(rel):
    print(f"\n=== {rel}")
    r = subprocess.run([sys.executable, str(ROOT / rel)], cwd=ROOT)
    print(f"--- {rel} : {'OK' if r.returncode == 0 else 'ECHEC rc=' + str(r.returncode)}")
    return r.returncode == 0

def main():
    args = sys.argv[1:]
    if "--list" in args:
        print("defaut :"); [print(" ", t) for t in DEFAULT]
        print("tous :")
        for p in sorted((ROOT / "tests").rglob("test_*.py")):
            print(" ", p.relative_to(ROOT))
        return 0
    tests = DEFAULT
    if "--all" in args:
        tests = [str(p.relative_to(ROOT))
                 for p in sorted((ROOT / "tests").rglob("test_*.py"))]
    ok = [run_one(t) for t in tests]
    # Assemblage complet win64 (preuve clone neuf, sans GoLink).
    nasm = os.environ.get("NASM", "nasm")
    with tempfile.TemporaryDirectory() as td:
        obj = pathlib.Path(td) / "main.obj"
        r = subprocess.run([nasm, "-f", "win64", "main.asm", "-o", str(obj)],
                           cwd=ROOT, capture_output=True, text=True)
        asm_ok = r.returncode == 0 and obj.exists()
        print(f"\n=== nasm -f win64 main.asm : "
              f"{'OK (' + str(obj.stat().st_size) + ' octets)' if asm_ok else 'ECHEC'}")
        if not asm_ok:
            print(r.stderr[-2000:])
    print(f"\nBilan : {sum(ok)}/{len(tests)} tests OK, "
          f"assemblage {'OK' if asm_ok else 'ECHEC'}")
    return 0 if all(ok) and asm_ok else 1

if __name__ == "__main__":
    sys.exit(main())
