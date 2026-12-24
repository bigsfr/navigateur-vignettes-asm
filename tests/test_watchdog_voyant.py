#!/usr/bin/env python3
"""Voyant, affichage en cours w0-w3, watchdog BLOQUE, fermeture.

Revue statique de main.asm + simulation des machines a etats avec les
constantes extraites de main.asm (pas de valeurs recopiees) + NASM win64.
APP_VERSION est lu dynamiquement dans main.asm (aucune version codee
en dur ici) et le nom d'exe de build.bat doit lui etre synchronise.
Lancer : python3 tests/test_watchdog_voyant.py
"""
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
ASM = (ROOT / "main.asm").read_text()
BUILD = (ROOT / "build.bat").read_text()
CHECKS = 0


def check(cond, msg):
    global CHECKS
    CHECKS += 1
    if not cond:
        raise AssertionError(msg)


def define(name):
    m = re.search(rf"^%define {name} (\S+)", ASM, re.M)
    assert m, f"define {name} absent"
    return int(m.group(1), 0)


def block(start, end):
    i = ASM.index(start)
    j = ASM.index(end, i)
    return ASM[i:j]


BLOCKED_AFTER = define("BLOCKED_AFTER_MS")
REMINDER = define("BLOCKED_REMINDER_MS")
BLINK_MS = define("PROGRESS_BLINK_MS")
CLOSE_WD = define("CLOSE_WATCHDOG_WAIT_MS")
CLOSE_GRACE = define("CLOSE_WORKER_GRACE_MS")
check(BLOCKED_AFTER == 10000, "seuil blocage 10 s")
check(REMINDER == 60000, "rappel blocage 60 s")
check(BLINK_MS == 3000, "fenetre progres voyant 3 s")
check(0 < CLOSE_GRACE <= CLOSE_WD <= 1000, "attentes fermeture bornees <= 1 s")
# Version dynamique : source unique APP_VERSION dans main.asm, aucune
# version codee en dur dans ce test. Seules des coherences sont exigees :
# titre/log construits depuis APP_VERSION, et exe de build.bat synchronise.
versions = re.findall(r'^%define APP_VERSION "(v\d+)"', ASM, re.M)
check(len(versions) == 1, f"APP_VERSION defini une seule fois : {versions}")
APP_VERSION = versions[0]
EXE = f"navigateur-vignettes-{APP_VERSION}.exe"
check('szTitle db "Navigateur de vignettes ",APP_VERSION' in ASM,
      "titre construit depuis APP_VERSION")
check('szLogName db "navigateur-",APP_VERSION,".log"' in ASM,
      "nom de log construit depuis APP_VERSION")
build_exes = set(re.findall(r"navigateur-vignettes-(v\d+)\.exe", BUILD))
check(build_exes == {APP_VERSION},
      f"build.bat synchronise avec APP_VERSION {APP_VERSION} : {build_exes}")
check(f'set "TARGET={EXE}"' in BUILD and 'ren main.exe "%TARGET%"' in BUILD,
      f"build.bat produit {EXE} (TARGET + ren)")
check('del /q "%TARGET%"' in BUILD and "del /q main.exe main.obj" in BUILD
      and BUILD.index('del /q "%TARGET%"') < BUILD.index('"%NASM%"'),
      "build.bat supprime main.obj/main.exe/exe avant le build")
check("where nasm" in BUILD.lower() and "where golink" in BUILD.lower(),
      "build.bat controle nasm/golink dans le PATH (where)")
golink_lines = [l for l in BUILD.splitlines()
                if l.strip().lower().startswith(('golink ', '"%golink%" '))]
check(len(golink_lines) == 1 and "ole32.dll" in golink_lines[0],
      f"ole32.dll conserve dans la ligne golink : {golink_lines}")
check(not re.search(r"(call|extern[^\n]*) TerminateThread", ASM), "aucun appel TerminateThread")

# --- 2. mapping snapshot -> en cours, les 4 workers -------------------
# Bases ecrites par la boucle snapshot, offsets lus par LogFmt12.
check("lea rcx,[rbp-64]" in ASM and "mov [rcx+r10*8],rax" in ASM, "idx base -64")
check("lea rcx,[rbp-96]" in ASM, "duree base -96")
current = block(".current:", ".blockedcheck:")
current = current[current.index("lea rcx,[szFmtCurrent]"):]
# Borner au seul appel LogFmt12 : la boucle nom+phase par worker qui
# suit lit d'autres locaux (mov rax,[rbp-168]...) et fausserait la
# liste des offsets idx/duree w0..w3 relevee ci-dessous.
current = current[:current.index("call LogFmt12")]
offsets = [int(x) for x in re.findall(r"mov rax,\[rbp-(\d+)\]", current)]
check(offsets == [64, 96, 56, 88, 48, 80, 40, 72],
      f"offsets en cours w0..w3 idx/duree : {offsets}")
# Memoire simulee : idx = 34,28,-1,120 ; durees distinctes par worker.
mem = {}
for w, (idx, dur) in enumerate([(34, 50250), (28, 50265), (-1, 0), (120, 1234)]):
    mem[64 + -8 * w] = idx      # -64,-56,-48,-40 en valeur absolue d'offset
    mem[96 + -8 * w] = dur      # -96,-88,-80,-72
pairs = [(mem[offsets[i]], mem[offsets[i + 1]]) for i in range(0, 8, 2)]
check(pairs == [(34, 50250), (28, 50265), (-1, 0), (120, 1234)],
      f"paires affichees {pairs} (ancien bug : w3=#duree w1, durees 0)")
check("mov edx,[scanGen]" in current, "en cours : generation des workers")
snap = block(".snapshot:", ".current:")
check("test rax,rax" in snap and "cmp rax,[rbp-8]" in snap,
      "duree 0 si tick absent ou futur")

# --- 1. voyant ---------------------------------------------------------
timer = block(".nowatch:", ".paint:")
check(ASM.count("xor dword [voyantOn],1") == 1, "une seule bascule voyantOn")
blink_at = timer.index("cmp qword [rbp-424],VOYANT_BLINK")
xor_at = timer.index("xor dword [voyantOn],1")
check(blink_at < xor_at, "bascule seulement en etat BLINK")
for state in ("VOYANT_BLOCKED", "VOYANT_BLINK", "VOYANT_WAIT", "VOYANT_DONE"):
    check(state in timer, f"etat {state} calcule par le timer")
check("cmp eax,[lastVoyantState]" in timer, "invalidation seulement sur changement")
paint = block(".paint:", ".notify:")
for color, name in [("0x000000D8", "rouge bloque"), ("0x0000C000", "vert termine"),
                    ("0x0000FFFF", "jaune fixe"), ("0x0000A5FF", "orange blink")]:
    check(color in paint, f"couleur {name}")


def voyant(now, active, blocked, scan, closing, last_prog, decode_start):
    """Miroir de la logique timer extraite ci-dessus."""
    if closing:
        return "DONE"
    if blocked and active:
        return "BLOCKED"
    if scan:
        return "WAIT"
    if not active:
        return "DONE"
    if last_prog and now - last_prog <= BLINK_MS:
        return "BLINK"
    if decode_start and decode_start <= now and now - decode_start < BLINK_MS:
        return "BLINK"
    return "WAIT"


check(voyant(1000, 2, False, False, False, 900, 0) == "BLINK", "actif+progres clignote")
check(voyant(2000, 2, False, False, False, 0, 500) == "BLINK", "grace demarrage")
check(voyant(9000, 2, False, False, False, 1000, 500) == "WAIT", "actif sans progres : fixe")
check(voyant(20000, 2, True, False, False, 1000, 500) == "BLOCKED", "bloque : rouge fixe")
check(voyant(20000, 0, True, False, False, 1000, 500) == "DONE", "termine : vert fixe")
check(voyant(20000, 2, True, True, False, 1000, 500) == "BLOCKED",
      "bloque prioritaire sur scan (changement de dossier)")
check(voyant(20000, 0, False, True, False, 0, 0) == "WAIT", "scan : jaune fixe")
check(voyant(20000, 2, True, False, True, 1000, 500) == "DONE", "fermeture : fixe")

# --- 3. watchdog BLOQUE : une declaration, rappel 60 s, bilan une fois -
wd = block("WatchdogThread:", "; ScanThread")
check("cmp rax,BLOCKED_AFTER_MS" in wd, "declaration a 10 s sans progres")
check("cmp rax,BLOCKED_REMINDER_MS" in wd, "rappel espace 60 s")
check("mov qword [rbp-128],BLOCKED_REMINDER_MS" in wd, "en cours espace 60 s si bloque")
hb = block(".heartbeat:", ".exit:")
check("cmp dword [blockedGen],0" in hb, "heartbeat 5 s supprime si bloque")
reminder = block(".remindercheck:", ".threadlines:")
check("LogPartialPerf" not in reminder, "rappel : aucun bilan reemis")
check("lock cmpxchg [perfLogged],edx" in ASM, "bilan partiel revendique une fois")
check("BLOQUE : aucun progres" in ASM, "statut barre explicite")
status = block("UpdateStatus:", "Layout:")
check(status.index("szFmtStatusBlocked") < status.index("szFmtStatus]"),
      "branche statut BLOQUE avant statut normal")
post = block("PostBlockedStatus:", "; WatchdogThread")
check("PostMessageA" in post and "SetWindowTextA" not in post,
      "watchdog -> UI par message, jamais SetWindowText")
check("WM_APP_BLOCKED" in ASM and ".blockedmsg:" in ASM, "message UI bloque traite")
check(wd.count("mov dword [blockedGen],0") >= 2,
      "blocage leve sur progres et sur inactivite")

# Simulation 180 s de blocage total, 2 workers coinces, pas 500 ms.
# Declaration a 10 s, rappels a +60 s, en cours 60 s si bloque, pas de
# heartbeat si bloque. Compte les lignes log apres declaration.
lines_after = 0
declared_at = None
last_report = last_current = last_hb = 0
reports = 0
for now in range(500, 180001, 500):
    blocked = declared_at is not None
    interval = REMINDER if blocked else 5000
    if now - last_current >= interval:
        last_current = now
        if blocked:
            lines_after += 1                    # en cours
    if declared_at is None and now >= BLOCKED_AFTER:
        declared_at = now
        reports = 1
        last_report = now
        lines_after += 1 + 2                    # BLOQUE + 2 threads (+ bilan une fois)
    elif blocked and now - last_report >= REMINDER:
        reports += 1
        last_report = now
        lines_after += 1 + 2                    # rappel + 2 threads
    if not blocked and now - last_hb >= 5000:
        last_hb = now
check(declared_at == BLOCKED_AFTER, f"declaration a {declared_at} ms")
check(reports == 3, f"1 declaration + 2 rappels en 180 s : {reports}")
# Apres declaration : ~4 lignes/min (en cours + rappel + 2 threads),
# contre 60/min avant (12 en cours + 12 watchdog + 12 BLOQUE + 24 threads).
per_min = lines_after / ((180000 - declared_at) / 60000)
check(per_min <= 6, f"lignes/min apres blocage : {per_min:.1f}")

# --- 4. fermeture -------------------------------------------------------
destroy = block(".destroy:", ".size:")
order = [destroy.index(x) for x in (
    "mov dword [closing],1",
    "lock inc dword [generation]",
    "call LogPartialPerf",
    ".waitclose:",
    "lea rcx,[szFmtClose]",
    "call PostQuitMessage",
)]
check(order == sorted(order), f"ordre fermeture {order}")
check("CLOSE_WATCHDOG_WAIT_MS" in destroy and "CLOSE_WORKER_GRACE_MS" in destroy,
      "attentes fermeture bornees")
check("cmp dword [blockedGen],0" in destroy, "pas de grace si blocage declare")
quit_block = block(".quit:", ".fail:")
check("call FlushFileBuffers" in quit_block and "call ExitProcess" in quit_block,
      "ExitProcess apres WM_QUIT (workers bloques meurent avec le processus)")
check(wd.index("cmp dword [closing],0") < wd.index(".current:"),
      "watchdog teste closing avant toute emission en cours")
check("mov dword [watchdogDone],1" in wd, "watchdog signale son arret")
scan = block("ScanThread:", "; StartScan")
check("cmp dword [closing],0" in scan, "scan abandonne l'attente quiescence si fermeture")
check("mov dword [blockedGen],0" in scan, "blocage leve seulement apres quiescence")

# --- NASM win64 ---------------------------------------------------------
with tempfile.TemporaryDirectory() as td:
    obj = pathlib.Path(td) / "main.obj"
    r = subprocess.run(["nasm", "-f", "win64", "main.asm", "-o", str(obj)],
                       cwd=ROOT, capture_output=True, text=True)
    check(r.returncode == 0, f"NASM win64 : {r.stderr}")
    check(obj.stat().st_size > 100000, "objet produit")
    warns = [l for l in r.stderr.splitlines() if "warning" in l]
    print(f"nasm win64 OK, {len(warns)} warnings")
    for w in warns:
        print(f"  {w}")

print(f"OK {CHECKS} checks ({APP_VERSION}, exe {EXE} synchronise "
      f"build.bat) : voyant 4 etats, mapping w0-w3, "
      f"BLOQUE 1 declaration + rappel {REMINDER//1000} s "
      f"({per_min:.1f} lignes/min apres declaration, 2 workers), "
      f"fermeture bornee {CLOSE_WD}/{CLOSE_GRACE} ms + ExitProcess")
sys.exit(0)
