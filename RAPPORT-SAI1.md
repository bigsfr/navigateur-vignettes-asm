# Rapport SAI1 — vignette embarquée PaintTool SAI 1

`DecodeSai1Native` dans `sai1.inc` (622 lignes, dont 32 de table de
clé), detail **77** (`77 | étape<<8`), `INF_FMT='1'`, ABI commune
(rcx=buf, rdx=len, r8d=thumbSize ignoré, r9=info). `main.asm` et la
version non touchés : intégration par le parent (v53).

## Référence format

libsai de Wunkolo (licence MIT), lu via le connecteur GitHub :
`source/document.cpp` (entrées `canvas`/`thumbnail`, en-tête BM32),
`source/virtualfilesystem.cpp` (FAT racine page 2, entrées 64 o),
`source/virtualpage.cpp` (déchiffrement table/data, checksum),
`source/keys.cpp` (table de clé « User »), `include/sai.hpp`
(structures), `include/sai2.hpp` (signature SAI2). Réimplémentation
assembleur originale ; seules les constantes de clé du format sont
reprises (attribuées dans `sai1.inc`).

## Couverture

- Pages 4096 chiffrées, table tous les 512 pages (cache 1 table),
  déchiffrement table `rol32(prev ^ cur ^ KeySum(prev),16)` et data
  `cur - (prev ^ KeySum(prev))`, checksum `(rol1 ^ plain)* | 1`
  vérifié sur **chaque** page de données lue.
- FAT racine page 2 + continuation par `nextPage` (>64 entrées),
  entrées fichier (`type 0x80`) `canvas` et `thumbnail`, première
  occurrence.
- `srcW/srcH` = dimensions canvas si lisibles (sinon vignette) ;
  `outW/outH` = vignette native BM32, pixels BGRA tels que stockés
  (alpha inclus), chaîne de pages non contiguës suivie par `nextPage`.
  Le redimensionnement à la boîte vignette est à l'appelant.
- Retours : 1 ok ; 0 échec `77|étape<<8` (1 taille/signature,
  2 FAT, 4 en-tête thumbnail, 6 chaîne/checksum/cycle) ; 2 outCap
  (detail 16, src/out posés avant) ; 3 workCap (detail 17,
  `INF_WORKNEED = 8192 + ceil(pages/8)` arrondi 64) ; 4 non supporté
  (SAI2 `SAI-CANVAS-TYPE0` étape 1, SAI1 sans entrée `thumbnail`
  étape 2 — composite des calques non implémenté). Budget dépassé :
  retour 0, octet bas detail 33 (`BudgetCharge`, 1024/page + forfait).
- Bornes : len multiple de 4096, ≤ 2^31-1, ≥ 3 pages ; page lue dans
  `[1,pages)`, jamais une page table ; cycles FAT/chaîne détectés par
  bitmap des pages visitées (dans work) ; vignette ≤ 16384/côté et
  64 Mpx, `12+pixels ≤ taille d'entrée déclarée` ; canvas 1..65536.
  Canvas corrompu/illisible : ignoré, vignette quand même rendue.

## Preuves (`tests/test_sai1.py`, harnais `tests/harness_sai1.asm`)

`python3 tests/test_sai1.py` → **TOUS OK** (~7 s) :

- Synthétiques chiffrés en inverse par le test : basique, thumbnail
  multi-pages non contiguës 100×40, FAT continuation >64 entrées,
  sans canvas, sans thumbnail (retour 4), SAI2 (retour 4), magic BM32
  faux / entrée trop courte (retour 0 étape 4), cycle de chaîne
  (retour 0 étape 6), checksum corrompu (retour 0), outCap/workCap
  aux bornes exactes (guard), budget minuscule (detail 33).
- Fichiers réels de Jerome :
  - `case-5.sai` : canvas **2071×1056**, vignette **129×66**,
    sha256 BGRA
    `c774c25a9d3257c0d528600bd8c76165487ec6f0930dfd6d48bfb2573369fef5`
  - `aaa.sai` : canvas **6000×4500**, vignette **375×281**,
    sha256 BGRA
    `7d33bc627347178fdceffbefcf2b855c123e3eb11ac5a8fc2984427b12efe81a`
  - Contrôle visuel des deux vignettes : images cohérentes
    (personnages sur fond bleu ; chat au trait noir sur blanc).
- Fuzz guard (pages PROT_NONE après entrée/pixels/work, même objet
  asm `-DGUARD_LIB`) : 160 cas sur `aaa.sai` (troncatures, mutations
  aléatoires, mutations ciblées pages 0–6 FAT/table/en-tête), graine
  fixe, aucun crash, retours ∈ {0,1,2,3,4}.
- Assemblage Win64 vérifié : `nasm -f win64 tests/harness_sai1.asm`.

## Intégration parent (v53)

1. `%include "sai1.inc"` après `decoders.inc` (dépend de `INF_*`,
   `BudgetInit`, `BudgetCharge`).
2. Dispatch extension `.sai` → `DecodeSai1Native` ; voie à choisir
   (`INF_FMT='1'` posé par le décodeur).
3. Sortie à la taille native de la vignette embarquée (129×66,
   375×281 sur les fichiers réels) : prévoir le redimensionnement
   appelant si la boîte vignette est plus petite, et `outCap` en
   conséquence (retour 2 + retry avec `outW*outH*4`).
4. Retour 4 (SAI2, ou SAI1 sans vignette) → placeholder raison 7.
