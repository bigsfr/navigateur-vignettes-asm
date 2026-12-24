#!/usr/bin/env python3
"""v38 drag and drop OLE : harnais ELF (logique) + controles statiques."""
import os, pathlib, re, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
NASM = os.environ.get("NASM", "nasm")

def main():
    fails = []
    # --- controles statiques sur les sources ---
    main_asm = (ROOT / "main.asm").read_text()
    drag = (ROOT / "dragdrop.inc").read_text()
    build = (ROOT / "build.bat").read_text()
    checks = {
        "APP_VERSION defini (dynamique)": re.search(r'%define APP_VERSION "v\d+"' , main_asm) is not None,
        "include dragdrop": '%include "dragdrop.inc"' in main_asm,
        "OleInitialize": "call OleInitialize" in main_asm,
        "seuil avant drag": "call DragThresholdExceeded" in main_asm,
        "lbuttonup desarme": "WM_LBUTTONUP" in main_asm,
        "CF_HDROP 15": "%define CF_HDROP_ID 15" in drag,
        "copie uniquement": "DROPEFFECT_COPY_ID" in drag and "DROPEFFECT_MOVE" not in drag,
        "Echap annule": "DRAGDROP_S_CANCEL_ID" in drag,
        "curseurs defaut": "DRAGDROP_S_USEDEFAULTCURSORS_ID" in drag,
        "fWide UTF-16": "mov dword [rax+16],1" in drag,
        "ole32 au link": "ole32.dll" in build,
        "exe versionne build (dynamique)": re.search(r"navigateur-vignettes-v\d+\.exe", build) is not None,
    }
    for name, ok in checks.items():
        print(("OK  " if ok else "FAIL"), name)
        if not ok:
            fails.append(name)
    # --- harnais ELF : seuil, QueryContinueDrag, HDROP, GetData, enum ---
    with tempfile.TemporaryDirectory() as td:
        obj = f"{td}/h.o"; exe = f"{td}/h"
        subprocess.run([str(NASM), "-f", "elf64", "-I", str(ROOT) + "/",
                        str(ROOT / "tests/harness_drag_v38.asm"), "-o", obj],
                       check=True)
        subprocess.run(["ld", "-o", exe, obj], check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
        print(r.stdout.strip(), "exit", r.returncode)
        if r.returncode != 0 or "PASS" not in r.stdout:
            fails.append("harnais ELF")
    print("ECHECS:", fails if fails else "aucun")
    return 1 if fails else 0

if __name__ == "__main__":
    sys.exit(main())
