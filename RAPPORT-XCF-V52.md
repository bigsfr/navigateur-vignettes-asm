# v52 — décodeur GIMP XCF maison

`xcf.inc`, voie `G`, detail 76 (`76 | étape<<8`), dispatch par
signature `gimp xcf ` (extension `.xcf` déjà reconnue, 342 formats /
430 extensions inchangés). 100 % assembleur NASM Haswell, aucune
librairie, aucun appel Windows dans le décodeur.

## Couverture

- Versions `file` (v0) à v012+ ; pointeurs 32 bits avant v11,
  64 bits à partir de v11 ; précision lue à partir de v11.
- Calques RGB / RGBA / gris / gris+alpha / indexé / indexé+alpha
  (palette `PROP_COLORMAP`), offsets, visibilité, opacité entière
  et flottante, masque de calque si `PROP_APPLY_MASK` (11),
  hiérarchie niveau 0, tuiles 64×64, pointeur tuile nul = vide.
- Compression tuiles : 0 aucune (pixels entrelacés), 1 RLE GIMP
  (plans d'octets séparés, canal par canal, octets big-endian dans
  le canal) ; 2 zlib / 3 fractal refusés proprement (retour 4,
  placeholder raison 7).
- Précisions u8/u16/u32 (octet de poids fort), half/float/double
  (clamp 0..1, ×255+0,5, NaN=0). Valeurs stockées converties
  telles quelles, pas de ré-encodage gamma des précisions
  linéaires.
- Composite : calques visibles de bas en haut (liste fichier haut
  vers bas parcourue à l'envers), alpha-over normal en
  prémultiplié entier 8 bits, dé-prémultiplication finale.
  Modes de fusion autres que normal approximés en normal,
  opacité/visibilité de groupe ignorées (feuilles composées dans
  l'ordre), effets de calque v12 ignorés.
- Bornes : canvas ≤ 64 Mpx, ≤ 512 calques, lectures bornées par
  la taille du fichier, budget dur commun (detail 33).
- Cache rendu 48, fenêtre `CacheLoad` 48 seule (corrige
  l'incohérence v51 : `RENDER_VERSION` 47 mais fenêtre restée 46).

## Preuves

- Fichier réel de Jerome `Sans_titre.xcf` : GIMP v012, 856×1374,
  1 calque RGBA, précision 350 (u32 gamma, bpp 16), RLE, 308
  tuiles. BGRA SHA-256
  `2ecc50723a710bd9bd785772d10895e11aebb90b2ad98e42585697590b81e439`,
  identique à la référence Python indépendante ; rendu visuel
  vérifié (capture Air France lisible). ~0,1 s au harnais.
- `tests/test_xcf.py` : générateur XCF synthétique + référence
  composite Python, 7 cas pixel-exact (2 calques RGBA RLE offset
  opacité, invisible + indexé + gris, float sans compression,
  v0 32 bits, masque, u32 gamma, zlib refusé retour 4), fichier
  réel si présent, fuzz 120 troncatures/mutations sans crash.
  Ajouté à la suite par défaut `tests/run_tests.py`.
- Assemblage win64 complet et imports PE vérifiés au build v52
  (COMCTL32/GDI32/KERNEL32/ole32/SHELL32/USER32 uniquement).
  Exe non exécuté sous Windows ici : à tester par Jerome
  (dossier avec `Sans_titre.xcf`, log `navigateur-v52.log`,
  voie G, cache 48 régénéré une fois).
