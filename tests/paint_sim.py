#!/usr/bin/env python3
"""Simulation evenementielle peinture v26 vs v27 (modele, pas une mesure
Windows). Scenario Tmp du log v26 : 145 cellules, 25 visibles, decodage
891 ms, 4 workers file sequentielle (visibles d'abord), 13 peintures
observees, moy 18,2 ms. Hypotheses explicites : fins de decodage
uniformes sur 891 ms dans l'ordre des indices, timer grille 16 ms
(partiel dirty + coalescence complete 96 ms), timer principal 500 ms,
batch tous les 64 + final x5 (4 workers + perf).
v26 : coalescence/batch/timer = invalidation complete inconditionnelle.
v27 : complete seulement si signature visible changee (terminales
visibles ou plage), batch intermediaire differe, finale unique.
"""
N, VIS, T = 145, 25, 891.0

def sim(v27):
    finishes = [(i + 1) * T / N for i in range(N)]  # index i fini a t
    paints_full = paints_partial = suppressed = 0
    need_paint = False
    dirty = False
    vis_terminal = 0
    vis_painted = -1
    final_painted = False
    done = 0
    events = []
    for i, t in enumerate(finishes):
        events.append((t, "finish", i))
    t = 16.0
    while t <= T + 600:
        events.append((t, "gtimer", int(t // 16)))
        t += 16.0
    events.append((500.0, "timer500", 0))
    events.append((1000.0, "timer500", 1))
    for k in range(5):
        events.append((T + 1 + k, "batch", k))  # finaux workers+perf
    events.sort(key=lambda e: (e[0], e[1]))
    last_progress_timer = 0
    for t, kind, arg in events:
        if kind == "finish":
            done += 1
            need_paint = True
            if arg < VIS:
                dirty = True
                vis_terminal += 1
            if done % 64 == 0 and arg >= VIS:
                events.append((t, "batchmid", done))
                events.sort(key=lambda e: (e[0], e[1]))
        elif kind == "batchmid":
            if v27:
                need_paint = True  # differe a la coalescence
            else:
                paints_full += 1
                vis_painted = vis_terminal
                need_paint = False
                dirty = False
        elif kind == "batch":
            if v27 and final_painted and vis_painted == vis_terminal:
                suppressed += 1
            else:
                paints_full += 1
                vis_painted = vis_terminal
                final_painted = True
                need_paint = False
                dirty = False
        elif kind == "gtimer":
            if arg % 6 == 0 and need_paint:  # coalescence ~96 ms
                need_paint = False
                if v27 and vis_painted == vis_terminal:
                    suppressed += 1
                else:
                    paints_full += 1
                    vis_painted = vis_terminal
                    dirty = False
                    continue
            if dirty:
                paints_partial += 1
                dirty = False
                vis_painted = vis_terminal
        elif kind == "timer500":
            if done != last_progress_timer:
                last_progress_timer = done
                if v27 and vis_painted == vis_terminal and not need_paint:
                    pass
                elif v27 and vis_painted == vis_terminal:
                    suppressed += 1
                    need_paint = False
                else:
                    paints_full += 1
                    vis_painted = vis_terminal
                    need_paint = False
                    dirty = False
    return paints_full, paints_partial, suppressed

for v27 in (False, True):
    f, p, s = sim(v27)
    print(f"{'v27' if v27 else 'v26'} : invalidations pleines={f} partielles={p} "
          f"total={f+p} supprimees={s}")
print("observe log v26 Tmp : 13 peintures, moy 18195 us, max 169191 us")
print("modele seulement (Windows fusionne des invalidations avant WM_PAINT,\n"
      "d ou 13 peintures observees < invalidations modele) : le compte reel chez Jerome fera foi "
      "(ligne perf peinture pleines/partielles/supprimees)")
