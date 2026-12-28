#!/usr/bin/env python3
"""Revue securite : garde double-clic anti-executable (securite.inc).

Statique + executable : la vraie fonction IsBlockedExtension est
assemblee en elf64 (NASM env ou PATH) et appelee via ctypes sur
des chemins bloques/autorises (casse, dernier point, separateurs,
points/espaces finaux Windows, flux ADS).
Usage : python3 tests/test_securite.py
"""
import ctypes
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
CHECKS = 0

def check(cond, msg):
    global CHECKS
    CHECKS += 1
    if not cond:
        raise AssertionError(msg)

main = (ROOT / "main.asm").read_text(encoding="utf-8")
formats = (ROOT / "formats.inc").read_text(encoding="utf-8")
secu = (ROOT / "securite.inc").read_text(encoding="utf-8")
build = (ROOT / "build.bat").read_text(encoding="utf-8")

exts = re.findall(r'db "([a-z0-9]+)",0', formats)
blocked = re.findall(r'db "([a-z0-9-]+)",0', secu.split("blockedExtTable:")[1])
check("scr" not in exts, ".scr retire de formats.inc")
check("nc" not in exts, ".nc retire de formats.inc (G-code CNC, v53)")
check("grp" in exts, ".grp ajoute v53 (GRP SZDD)")
check(len(exts) == 516 and len(set(exts)) == 516, f"516 extensions uniques reconnues ({len(exts)})")
check({"emf","emz"} <= set(exts), "EMF/EMZ inventoriees")
check({"qnt", "pms", "gga", "ggs", "vrs", "pdt", "rc8", "tlg", "tlg5", "hg2", "hg3"} <= set(exts), "extensions VN standalone ajoutees")
check(not (set(exts) & set(blocked)),
      f"aucune extension reconnue bloquee : {set(exts) & set(blocked)}")
for must in "scr exe com bat cmd ps1 msi dll vbs js jse wsf wsh hta cpl jar lnk reg inf scf url".split():
    check(must in blocked, f".{must} dans la liste bloquee")
check(len(blocked) >= 100, f"liste bloquee documentee ({len(blocked)})")

dbl = main[main.index(".dbl:"):main.index(".vscroll:")]
check(dbl.index("call IsBlockedExtension") < dbl.index("call ShellExecuteA"),
      "garde avant ShellExecuteA au double-clic")
check("jnz .blockedopen" in dbl, "refus branche avant ShellExecute")
check("szFmtBlockedOpen" in dbl and "call LogFmt2" in dbl,
      "refus journalise")
check(main.count("call ShellExecuteA") == 1, "un seul ShellExecuteA, garde")
check('%include "securite.inc"' in main, "securite.inc inclus")

# build.bat : ren verifie, exit codes, cible supprimee avant
for pat in ["if errorlevel 1 goto :errren", "exit /b 1", "exit /b 0",
            'del /q "%TARGET%"', "if not defined NASM"]:
    check(pat in build, f"build.bat contient {pat!r}")
check(build.index('del /q "%TARGET%"') < build.index('"%NASM%" -f win64'),
      "build.bat supprime la cible avant compilation")
check(build.index("ren main.exe") < build.index("echo OK"),
      "build.bat : OK seulement apres ren reussi")

# cache : regle documentee, pas de bump sans changement de pixels
check(re.search(r"%define RENDER_VERSION \d+", main), "RENDER_VERSION defini")
check("REGLE CACHE" in main and "bumper RENDER_VERSION" in main,
      "regle de bump RENDER_VERSION documentee")
check((ROOT / "LICENSE").exists(), "LICENSE present")
check((ROOT / ".gitignore").exists(), ".gitignore present")

# --- executable : vraie fonction assemblee -------------------------------
BLOCKED = [r"C:\photos\ecran.scr", "PHOTO.SCR", "a.b.exe", r"C:\x\y.BAT",
           "evil.exe.", "evil.exe ", "evil.ps1:flux", "x.tar.jar",
           "raccourci.lnk", "page.url", "script.cmd", "setup.msi",
           "lib.dll", "a.vbs", "a.js", "a.hta", "a.cpl", "a.reg",
           "a.inf", "a.scf", "a.com", "a.jse", "a.wsf", "a.wsh",
           "dossier/photo.Scr", "a.settingcontent-ms"]
ALLOWED = ["photo.jpg", "archive.tar.gz", "sans-extension",
           r"C:\dossier.exe\photo.jpg", "photo.exe.jpg", ".hidden",
           "fichier.", "dossier.avec.points/fichier", "image.mag",
           "image.mat", "image.pcd", "image.psd", "image.svg", "image.emf", "image.emz",
           "exe", "a.exee", "a.scrx", "photo.PNG", "a.tar.bz2"]
nasm = os.environ.get("NASM", "nasm")
with tempfile.TemporaryDirectory() as td:
    src = pathlib.Path(td) / "h.asm"
    if os.name == 'nt':
        # Same NASM implementation, native Win64 ABI, no external code.
        src.write_text('BITS 64\ndefault rel\nglobal IsBlockedExtensionSysV\nsection .text\nIsBlockedExtensionSysV:\n    jmp IsBlockedExtension\n'+f'%include "{ROOT.as_posix()}/securite.inc"\n',encoding='utf-8')
        obj=pathlib.Path(td)/'h.obj';so=pathlib.Path(td)/'h.dll'
        subprocess.run([nasm,'-f','win64',str(src),'-o',str(obj)],check=True,capture_output=True,text=True)
        link=os.environ.get('MSVC_LINK','link')
        subprocess.run([link,'/NOLOGO','/MACHINE:X64','/DLL','/NOENTRY','/NODEFAULTLIB','/EXPORT:IsBlockedExtensionSysV','/OUT:'+str(so),str(obj)],check=True,capture_output=True,text=True)
        lib=ctypes.WinDLL(str(so))
    else:
        # Wrapper SysV (rdi) -> Win64 (rcx) : la fonction vise Windows.
        src.write_text("BITS 64\ndefault rel\nglobal IsBlockedExtensionSysV\n"
                       "section .text\nIsBlockedExtensionSysV:\n"
                       "    mov rcx,rdi\n    jmp IsBlockedExtension\n"
                       f'%include "{ROOT}/securite.inc"\n')
        obj = pathlib.Path(td) / "h.o"; so = pathlib.Path(td) / "h.so"
        subprocess.run([nasm, "-f", "elf64", str(src), "-o", str(obj)],
                       check=True, capture_output=True, text=True)
        subprocess.run(["gcc", "-shared", str(obj), "-o", str(so)],
                       check=True, capture_output=True, text=True)
        lib = ctypes.CDLL(str(so))
    try:
        lib.IsBlockedExtensionSysV.restype = ctypes.c_int
        lib.IsBlockedExtensionSysV.argtypes = [ctypes.c_char_p]
        for path in BLOCKED:
            check(lib.IsBlockedExtensionSysV(path.encode()) == 1, f"bloque : {path}")
        for path in ALLOWED:
            check(lib.IsBlockedExtensionSysV(path.encode()) == 0, f"autorise : {path}")
    finally:
        if os.name == "nt":
            import _ctypes
            _ctypes.FreeLibrary(lib._handle)

print(f"OK {CHECKS} checks securite : .scr retire, {len(blocked)} extensions "
      f"bloquees au double-clic (casse/dernier point/ADS), refus journalise, "
      f"build.bat verifie, regle cache documentee")
sys.exit(0)
