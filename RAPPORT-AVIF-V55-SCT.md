# Rapport d'intégration v55 — SCT : palette intra + intra block copy AV1

Chantier isolé `chantier-sct-v55/` (copies des sources v54, sources
intégrées non touchées). 100 % assembleur NASM x64, aucune librairie
de décodage. ffmpeg/libaom + libdav1d côté test uniquement.

## Résultat mesuré

- Corpus généré écran : **32/32 MAE = 0, max = 0** contre
  ffmpeg/libdav1d au pix_fmt natif (plans crops uint16).
  Palette seule et palette+IBC ; CRF 0 (lossless), 10, 20, 25, 30,
  35, 50 ; 4:2:0 / 4:2:2 / 4:4:4 / mono ; 8/10/12 bits (combinaisons
  de profil valides) ; tailles impaires 130×98 et 261×195 ; SB128 ;
  multi-tuiles 2×2 ; `reduced_tx_set=1` vérifié dans l'en-tête.
  Deux cas damier : l'encodeur a émis `allow_sct=0` (MAE0 quand
  même, mais n'exercent pas SCT — comptés à part).
- Outils réellement exercés (traces 18/19 du harnais) : blocs
  palette Y et palette UV présents dans la quasi-totalité des cas
  SCT (ex. pal_glyphs_420 : 255 palY ; pal_glyphs_444_10 : 96 palY
  + 96 palUV) ; **1 149 blocs IBC** au total corpus + sonde, dont
  792 skip et 357 non-skip, `tx_mode=2` (var-tx) et `tx_mode=0`
  (lossless) ; DV impairs en pixels luma : 860 en ligne, 106 en
  colonne (phase chroma 8 prouvée en 4:2:0/4:2:2) ; DV de
  −336..+48 px en colonne, −168..+24 en ligne.
- Sonde initiale : pal_only, pal, ibc, both, ibc_ll tous MAE0
  (ibc_ll lossless : 183 palY, 177 palUV, 74 IBC).
- **Corpus réel : 25/27 décodés exacts** (24/27 en v54).
  `real_128x96_avis.avif` (SCT, delta_q) décode MAE0 :
  31 blocs palette Y, 17 palette UV. Refus propres restants,
  code 1 : grain (`real_333x257_denoise.avif`), GBR
  (`real_64x48_gbr.avif`).
- Fuzz : **4 410 cas** (mutations 1–8 octets + troncatures
  10–99 % sur corpus SCT/IBC + avis), aucun crash, aucun timeout,
  codes uniquement dans l'ensemble propre {0,1,2,3,100+}.

Reproduction : `tests/gen_sct_corpus.py` (génère + vérifie),
`tests/test_sct.py fichier...`, `tests/fuzz_sct.py`.
Harnais : `tests/harness_avif3_v51.asm` (includes `../`, assembler
depuis `tests/`).

## Fichiers à fusionner

- `avif.inc` : **inchangé** (parse déjà allow_sct/allow_intrabc et
  les effets frame d'intrabc).
- `avif2.inc` : porte de couverture — bits `AV2_BLK_SCT` (1024) et
  `AV2_BLK_INTRABC` (65536) jamais posés, commentaires à jour.
- `av1_tables.inc` : CDF par défaut SCT/IBC appendues après
  PART128 (offsets existants inchangés), provenance spec AV1 9.3 :
  PALYMODE 11394, PALUVMODE 11520, PALYSIZE 11532, PALUVSIZE
  11644, PALYCOL 11756, PALUVCOL 12176, INTRABC 12596, MVJOINT
  12602, MVSIGN 12612, MVCLASS 12624, MVCLASS0BIT 12672, MVBIT
  12684, ITXT1 12804, ITXT2 12872, ITXT3 12898, TXFMSPLIT 12922.
  `A3_CDF_TOTAL_BYTES` : 11394 → **13048** (+1 654 o).
- `avif3.inc` : le gros du chantier.
  - État tuile `ST_STATE_SIZE` 1152 → **1408** (nouveaux champs
    1040–1387 : flags SCT/IBC, is_inter, tailles/couleurs palette,
    DV, cache palette, ColorOrder/scores, pile MV + poids,
    pointeurs workspace SCT).
  - `A3CopyCdfs` : 16 copies CDF ajoutées.
  - Init : relecture/validation allow_sct/allow_intrabc ; si
    intrabc, garde dure CDEF/LR/delta_lf/loop-filter inactifs
    (en plus du parseur) ; `A3ReadCdef` garde allow_intrabc.
  - Workspace : tableaux MI SCT **43 o/MI** (PaletteSizes Y/UV,
    PaletteColors Y/U uint16×8, IsInters, Mvs 2×int32), cartes
    d'indices palette Y/UV 64×64 (8 192 o), intermédiaire IBC
    int32 129×128 (66 048 o). Alloués toujours, zéroïsés avec le
    reste du workspace.
  - `A3ModeInfo` : use_intrabc après delta_q/delta_lf ;
    palette_mode_info après UV, avant filter-intra (garde
    PaletteSizeY=0 ajoutée à filter-intra, spec 5.11.24).
  - `A3DecodeBlock` : palette_tokens entre mode_info et
    read_block_tx_size ; compute_prediction IBC avant residual ;
    stockage PaletteSizes/Colors, IsInters, Mvs par MI après
    residual ; traces 18 (palette) et 19 (intrabc) documentées
    en en-tête.
  - Palette : cache voisins (règle MiRow%16 + AvailL), couleurs
    Y/U (cache, deltas, tri), couleurs V (delta ou plein, non
    triées), tokens diagonales + extension hors écran, contexte
    couleur exact (scores, tri partiel, hash), prédiction palette
    dans transform_block. Attention : lignes CDF couleurs de
    longueurs variables — offset octet direct, pas l'index ligne
    uniforme d'`A3SYM`.
  - IBC : find_mv_stack (scans ligne/colonne/points −1/−3/−5,
    poids, tri stable par groupe nearest/autres, remplissage
    (0,0), clamp MV_BORDER=128), assign_mv (repli sbSize/délai
    256), read_mv contexte intrabc (force_integer_mv : fr=3,
    hp=1, DV entier), prédiction bilinéaire deux passes spec
    7.11.3 (phases 0/8, arrondis InterRound0/1 dont 12 bits,
    clamp frame MI, intermédiaire complet avant écriture).
  - Var-tx : read_var_tx_size récursif (MAX_VARTX_DEPTH=2,
    contexte txfm_split, get_above_tx_width/get_left_tx_height),
    IBC skip sans tx_depth, contexte tx_depth corrigé pour
    voisins inter, transform_tree dans residual luma inter
    non-lossless, tx types inter (sets 1/2/3, tables inverses,
    compute_tx_type chroma inter avec appartenance au set).

## Intégration v55 (à faire dans les sources principales)

1. Copier les 3 fichiers modifiés de la copie isolée.
2. `main.asm`, calcul workneed (~ligne 7202) :
   - `1152+A3_CDF_TOTAL_BYTES` → `1408+A3_CDF_TOTAL_BYTES`
     (CDF suit automatiquement : 13048) ;
   - ajouter explicitement `43*mi_cols*mi_rows + 8192 + 66048`
     (+ alignement 16) — ne pas compter sur la marge de 65 536,
     insuffisante dès ~1 500 MI pour le terme 43 o/MI ;
   - le minimum 81920 (offset plans crops) reste valable
     (1408+13048+65536 = 79 992 < 81 920) ;
   - vérifier le chemin alpha : même workneed, l'item alpha mono
     peut aussi porter SCT/IBC, le terme ajouté le couvre.
3. Bump version/cache rendu/log (RENDER_VERSION 50 → 51,
   navigateur-v55.log), README (24/27 → 25/27, SCT accepté),
   chaînes de sous-ensemble dans main.asm mentionnant SCT refusé.
4. Tests parents à mettre à jour :
   - `tests/avif/test_avif3.py` (~l.412) et
     `tests/avif/test_avif_v51.py` (~l.190) : avis n'est plus un
     refus, il décode exact ; refus restants grain + GBR ;
   - attentes de masques SCT/IBC dans les tests de couverture
     (`test_avif2.py` et assimilés) : bits 1024/65536 jamais posés ;
   - ajouter le corpus SCT (`tests/gen_sct_corpus.py`,
     `tests/test_sct.py`, `tests/fuzz_sct.py` de la copie) à la
     suite, chemins d'include du harnais à réaligner.
5. Rebuild Windows + test sur le PC de Jerome (le harnais Linux
   prouve la logique, pas le binaire Windows).

## Limites / non prouvé

- Grain et GBR restent refusés proprement (hors chantier).
- Delta_q + IBC simultanés : non généré séparément (delta_q +
  palette prouvé par avis réel ; le chemin delta_q est orthogonal
  et déjà validé v51).
- Alpha + SCT dans le même fichier : non généré (alpha décodé
  par le même décodeur tuile, workneed à couvrir au point 2).
- Tri de la pile MV : bulle stable par groupe ; validé par
  1 149 blocs IBC MAE0, mais un ordre d'égalité différent dans
  un flux futur resterait à surveiller via le corpus.
