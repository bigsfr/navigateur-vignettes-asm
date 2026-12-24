#!/usr/bin/env python3
"""Post-v44 : capture souris / watchdog UI / molette en butee.

Contexte (log Jerome navigateur-v44.log, 1312 lignes) :
- 21 lignes "capture souris coincee liberee par watchdog UI" en
  grappes (jusqu'a 10 consecutives, lignes 913-922) : le timer grille
  16 ms liberait une capture qu'il ne pouvait pas attribuer. La
  grille est WS_VSCROLL : le tracking scrollbar du systeme (et la
  boucle modale OLE) pose la capture sur la grille ; la liberer casse
  le tracking, le systeme la repose, le timer recommence.
- 92 lignes "molette bloquee", 92/92 en butee normale
  (scrollY=0 delta>0 ou scrollY=maxScrollY delta<0, dragCandidate=0).

Correctif verifie ici (statique + simulation de la logique molette
extraite + NASM win64, aucun bump de version) :
1. Aucune capture souris par l'application : ni SetCapture au clic,
   ni ReleaseCapture/GetCapture/GetAsyncKeyState nulle part, watchdog
   capture supprime du timer grille (coalescence peinture conservee).
2. Candidat drag (seuil 4 px intra-fenetre) desarme sur : relache,
   WM_MOUSEMOVE bouton relache, WM_MOUSELEAVE (TrackMouseEvent arme
   au clic), WM_CAPTURECHANGED, WM_KILLFOCUS, double-clic, Echap,
   changement de dossier (StartScan).
3. Molette : butees silencieuses ; sans-effet hors butee journalise
   une fois par episode (wheelStuckLogged, rearme quand scrollY
   bouge via ApplyScroll ou clamp UpdateScroll).
Drag OLE copie, molette scroll et Ctrl+molette zoom inchanges.

Usage : python3 tests/test_capture_molette_v44.py
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
ASM = (ROOT / "main.asm").read_text()
DRAG = (ROOT / "dragdrop.inc").read_text()
CHECKS = 0


def check(cond, msg):
    global CHECKS
    CHECKS += 1
    if not cond:
        raise AssertionError(msg)


def block(start, end, src=ASM):
    i = src.index(start)
    j = src.index(end, i)
    return src[i:j]


def code_only(src):
    """Retire les commentaires ';' (les mentions historiques y restent)."""
    return "\n".join(l.split(";", 1)[0] for l in src.splitlines())


CODE = code_only(ASM)
DRAG_CODE = code_only(DRAG)

# --- version non bumpee, integration parent -----------------------------
check(re.search(r'%define APP_VERSION "v\d+"' , ASM), "APP_VERSION defini (lu dynamiquement, pas de version figee)")

# --- 1. aucune API capture dans le code --------------------------------
for api in ("SetCapture", "ReleaseCapture", "GetCapture", "GetAsyncKeyState"):
    check(api not in CODE, f"{api} absent du code main.asm")
    check(api not in DRAG_CODE, f"{api} absent du code dragdrop.inc")
check("WS_VSCROLL" in CODE, "grille toujours WS_VSCROLL (scrollbar systeme)")
check("extern MultiByteToWideChar, TrackMouseEvent" in ASM,
      "TrackMouseEvent importe (user32, deja lie)")

gtimer = block(".gtimer:", ".paint:")
check("ReleaseCapture" not in gtimer and "GetCapture" not in gtimer,
      "timer grille : aucun watchdog capture")
check("szWheelCaptureFreed" not in ASM, "chaine capture liberee supprimee")
check("paintTick" in gtimer and "needPaint" in gtimer,
      "timer grille : coalescence peinture conservee")

# --- 2. candidat drag sans capture, desarmements ------------------------
click = block(".click:", ".disarmdrag:")
check("mov dword [dragCandidate],1" in click, "clic arme le candidat drag")
check("call TrackMouseEvent" in click, "clic arme WM_MOUSELEAVE")
check("mov dword [rdi],24" in click and "TME_LEAVE" in click
      and "mov [rdi+8],rax" in click,
      "TRACKMOUSEEVENT : cbSize=24, TME_LEAVE, hwndTrack=grille")
check(click.index("mov dword [dragCandidate],1")
      < click.index("call TrackMouseEvent"),
      "candidat arme avant TrackMouseEvent")

dispatch = block("GridProc:", ".erase:")
for msg in ("WM_MOUSELEAVE", "WM_KILLFOCUS", "0x0215"):
    check(msg in dispatch, f"dispatch {msg}")
check(dispatch.count("je .disarmdrag") == 3,
      "capturechanged/mouseleave/killfocus -> desarmement commun")
disarm = block(".disarmdrag:", ".lup:")
check("mov dword [dragCandidate],0" in disarm, "desarmement commun effectif")

mousemove = block(".mousemove:", ".mmfocus:")
check("test eax,MK_LBUTTON" in mousemove
      and "mov dword [dragCandidate],0" in mousemove,
      "mousemove bouton relache desarme")
check("call DragThresholdExceeded" in mousemove
      and "call StartDrag" in mousemove,
      "seuil 4 px puis drag OLE inchanges")
lup = block(".lup:", ".dbl:")
check("mov dword [dragCandidate],0" in lup, "relache desarme")
dbl = block(".dbl:", ".vscroll:")
check(dbl.index("mov dword [dragCandidate],0")
      < dbl.index("call ShellExecuteA"),
      "double-clic desarme avant ouverture")
keydown = block(".keydown:", ".kdown:")
check("VK_ESCAPE" in keydown
      and "mov dword [dragCandidate],0" in keydown,
      "Echap desarme")
startscan = block("StartScan:", ".reqacq:")
check("mov dword [dragCandidate],0" in startscan,
      "changement de dossier desarme (StartScan)")

# Drag OLE copie + zoom Ctrl inchanges.
check("DROPEFFECT_COPY_ID" in DRAG and "call DoDragDrop" in DRAG,
      "drag OLE copie uniquement conserve")
wheel = block(".wheel:", ".zoom:")
check("and eax,8" in wheel and "jnz .zoom" in wheel,
      "Ctrl+molette zoom conserve")
check("call ApplyScroll" in wheel, "molette scroll conservee")

# --- 3. molette : butees silencieuses, anomalie 1 fois/episode ----------
check('db "molette bloquee' not in ASM, "ancien format molette bloquee supprime")
check("szFmtWheelBlocked" not in ASM, "ancien label supprime")
check('szFmtWheelStuck db "molette sans effet hors butee' in ASM,
      "nouveau format anomalie hors butee")
check("wheelStuckLogged resd 1" in ASM, "flag episode declare")

# Ordre dans .wheel : deplacement/pixels/max, puis butees, puis flag,
# puis journalisation.
order = [wheel.index(x) for x in (
    "cmp rax,[rbp-72]",          # scrollY a bouge ?
    "cmp qword [rbp-64],0",      # pixels demandes nuls ?
    "cmp dword [maxScrollY],0",  # rien a defiler ?
    "cmp eax,[maxScrollY]",      # butee bas
    ".wboundup:",                # butee haut
    ".wheelstuck:",
    "cmp dword [wheelStuckLogged],0",
    "mov dword [wheelStuckLogged],1",
    "lea rcx,[szFmtWheelStuck]",
)]
check(order == sorted(order), f"ordre logique molette {order}")
check("jae .wheeldone" in wheel and "jle .wheeldone" in wheel,
      "butees bas/haut silencieuses")

# Rearmement quand scrollY bouge : ApplyScroll + 2 clamps UpdateScroll.
apply_scroll = block("ApplyScroll:", "EnsureVisible:")
check("mov [scrollY],eax" in apply_scroll
      and "mov dword [wheelStuckLogged],0" in apply_scroll,
      "ApplyScroll rearme l'episode quand scrollY bouge")
update_scroll = block("UpdateScroll:", "RecalcGrid:")
check(update_scroll.count("mov dword [wheelStuckLogged],0") == 2,
      "clamps UpdateScroll rearment l'episode")

# Simulation miroir de la logique .wheel + rearmement.
def wheel_log(scroll_y, max_y, pixels, logged):
    """Retourne (journalise, nouveau flag) ; pixels>0 = vers le haut."""
    if pixels == 0 or max_y == 0:
        return False, logged
    if pixels > 0 and scroll_y <= 0:
        return False, logged          # butee haut normale
    if pixels < 0 and scroll_y >= max_y:
        return False, logged          # butee bas normale
    # Sans effet hors butee (scrollY inchange suppose par l'appelant).
    if logged:
        return False, logged          # deja journalise cet episode
    return True, True

# Cas du log v44 : jamais journalise.
for scroll_y, max_y, pixels in [(0, 519, 600), (519, 519, -600),
                                (0, 4919, 600), (1319, 1319, -600)]:
    check(wheel_log(scroll_y, max_y, pixels, False) == (False, False),
          f"butee silencieuse scrollY={scroll_y} max={max_y} px={pixels}")
# Anomalie hors butee : une fois, puis silence, rearmement sur mouvement.
logged = False
seq = []
for _ in range(5):
    emit, logged = wheel_log(500, 4919, -600, logged)
    seq.append(emit)
check(seq == [True, False, False, False, False],
      f"anomalie journalisee 1 fois par episode : {seq}")
logged = False  # ApplyScroll : scrollY a bouge
emit, logged = wheel_log(500, 4919, 600, logged)
check(emit and logged, "nouvel episode apres mouvement : journalise a nouveau")
check(wheel_log(500, 4919, 0, False) == (False, False),
      "delta accumule < 1 pixel : silence")
check(wheel_log(0, 0, -600, False) == (False, False),
      "maxScrollY=0 : silence")

# --- preuve log v44 si present (optionnel hors poste Jerome) ------------
log_path = pathlib.Path(os.environ.get("NAV_CORPUS", ROOT / "tests/corpus-local")) / "navigateur-v44.log"
if log_path.exists():
    lines = log_path.read_text(errors="replace").splitlines()
    blocked = [l for l in lines if l.startswith("molette bloquee :")]
    capture = [l for l in lines
               if l.startswith("molette : capture souris coincee")]
    check(len(blocked) == 92, f"log v44 : 92 molette bloquee ({len(blocked)})")
    check(len(capture) == 21, f"log v44 : 21 capture liberee ({len(capture)})")
    for l in blocked:
        m = re.search(r"delta=(-?\d+) scrollY=(-?\d+) maxScrollY=(-?\d+)"
                      r".*dragCandidate=(\d+)", l)
        assert m, l
        d, sy, my, dc = map(int, m.groups())
        check((sy == 0 and d > 0) or (sy == my and d < 0),
              f"log v44 butee normale : {l}")
        check(dc == 0, f"log v44 dragCandidate=0 : {l}")
    print(f"log v44 verifie : {len(capture)} capture, "
          f"{len(blocked)} molette bloquee toutes en butee")
else:
    print("log v44 absent : preuve log sautee")

# --- NASM win64 ----------------------------------------------------------
nasm_cmd = os.environ.get("NASM", "nasm")
with tempfile.TemporaryDirectory() as td:
    obj = pathlib.Path(td) / "main.obj"
    r = subprocess.run([nasm_cmd, "-f", "win64", "main.asm", "-o", str(obj)],
                       cwd=ROOT, capture_output=True, text=True)
    check(r.returncode == 0, f"NASM win64 : {r.stderr}")
    check(obj.stat().st_size > 100000, "objet produit")
    warns = [l for l in r.stderr.splitlines() if "warning" in l]
    print(f"nasm win64 OK, {len(warns)} warnings (preexistants)")

print(f"OK {CHECKS} checks : aucune capture applicative, candidat drag "
      f"desarme sur 8 chemins, butees molette silencieuses, anomalie "
      f"1 fois par episode")
sys.exit(0)
