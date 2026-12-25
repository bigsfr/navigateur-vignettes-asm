# Rapport d'intégration v55 — AVIF film grain synthesis 7.18

Copie isolée : `~/workspace/your_files/avif-v55-grain/`
Base : v54 (`~/workspace/.v54-work/`, AVIF 24/27), **principal non touché**.
Produit : navigateur 100 % assembleur NASM x64 Haswell, aucune librairie
de décodage. ffmpeg/libdav1d/libaom uniquement côté tests/référence.
Exe de contrôle lié ici : `navigateur-vignettes-v55.exe`
(953 829 o, imports système seuls : kernel32, user32, gdi32, shell32,
comctl32, ole32). Validation sur le PC Windows de Jerome : à faire.

## Résultat mesuré

- **Corpus réel : 25/27 décodés exacts MAE=0** (v54 : 24/27).
  Le fichier débloqué : `real_333x257_denoise.avif` (333×257, 420,
  8 bits, seed 7391, lag 3, points y/cb/cr 5/8/9, overlap 1, clip 0 ;
  chez dav1d, grain on vs off modifie 50 940/128 667 échantillons).
  Refus propres restants : SCT (`real_128x96_avis.avif`) et GBR
  (`real_64x48_gbr.avif`).
- **47 cas MAE=0 max=0** contre ffmpeg/libdav1d `-filmgrain 1`
  explicite au pix_fmt natif (`tests/avif/test_avif_grain.py`) :
  - réel denoise + 11 générés libaom `-denoise-noise-level`
    (420/444, 8/10/12 bits, 97×65 à 512×384, lossless, tuiles 2×2,
    SB128+restoration, restoration+CDEF) + alpha avec grain primaire ;
  - 422 8/10 bits par chirurgie d'en-tête (libaom ne dénoise pas le
    422 mais pose `film_grain_present=1, apply_grain=0`) ;
  - 31 chirurgies de paramètres : lag 0/1/2/3 (+ AR extrêmes
    0/255/128), overlap 0/1, clip 0/1 à scaling maximal,
    `grain_scaling_minus_8` 0/1/2 (3 = générés),
    `ar_coeff_shift_minus_6` 0/3, `grain_scale_shift` 1/2/3,
    graines 0 et 0xffff, `chroma_scaling_from_luma` 420/444 (+lag 0),
    points 14/10/10 max, point unique, scaling zéro,
    mult/luma_mult/offset extrêmes (0/255/0 et 255/0/511),
    `num_y=0` en 420 (aucun grain) et 444 (chroma seule),
    `num_cb=0` / `num_cr=0` / les deux en 444, clip et pentes en 10 bits.
- **6 négatifs propres** (code tuile 1, wrapper code 4, diag bit 32) :
  `num_y=15`, `num_cb=11`, x égal, x décroissant, 420 cb seul, 420 cr seul.
- **Wrapper** : BGRA exact sur le réel grainé et alpha+grain
  (A = item alpha dav1d) ; grow workcap 1024 → code 3
  workneed 3 161 472, puis code 1 BGRA identique ; budget 1000 →
  placeholder code 0 detail 289.
- **Fuzz déterministe (graine 20261225)** : 600 cas tuile
  (troncatures, mutations, mutations ciblées tête de frame) +
  200 wrapper, codes propres seulement
  ({0:151, 1:13, 2:95, 100+:341}), aucun crash.
- Régressions rejouées OK : `test_avif.py`, `test_avif2.py`,
  `test_avif3.py --quick`, `test_avif_v51.py --quick` (25/27),
  `test_avif_v51_chroma_depth.py --quick`,
  `test_avif_restoration.py --quick` (25/27),
  `test_avif_v51_tiles_alpha.py --quick`.

## Paramètres séquence/frame

`avif.inc:AvFilmGrain` consomme toujours exactement les bits de
syntaxe (même non conformes) et stocke désormais tous les paramètres.
`AV_INFO_SIZE` passe de **4096 à 8192** : zone grain `info+4096..4335`
(seed, update, num_y/cb/cr, chroma_from_luma, grain_scaling_minus_8,
ar_coeff_lag, ar_coeff_shift_minus_6, grain_scale_shift,
cb/cr mult/luma_mult/offset, overlap, clip, grain_valid,
points y[14]/cb[10]/cr[10] valeur+scaling, AR y[24]/cb[25]/cr[25]
stockés +128).

`grain_valid=1` seulement si paramètres complets dans la frame
(`update_grain=1`, keyframe/intra), `num_y≤14`, `num_cb/cr≤10`,
x strictement croissants, et en 420 hors mono/chroma-from-luma
`num_cb`/`num_cr` tous deux nuls ou tous deux non nuls.
`update_grain=0` (référence inter, non constructible en still-picture
keyframe) : seed/ref_idx lus, `grain_valid=0`, refus propre.
Couverture `avif2.inc` : bit `AV2_BLK_GRAIN=32` posé seulement si
`apply_grain=1 && grain_valid=0`. `Av1TileDecode` revalide
défensivement (points, lag/shifts ≤3, flags ≤1) avant tout pixel.

## Algorithme (spec 7.18.3.2–7.18.3.5, `avif3.inc`, +1608 lignes)

Appliqué dans `Av1TileDecode` **après deblock/CDEF/restoration et
crop**, sur les plans crops uint16 natifs, avant conversion BGRA du
wrapper : le grain ne nourrit aucune référence, conforme au processus
de sortie. Trace type 18 émise (seed, points, lag/shifts, overlap/clip,
w, h).

1. Templates luma 82×73 / chroma selon subsampling, LFSR 16 bits
   (taps 0,1,3,12), graines seed / seed^0xb524 (Cb) / seed^0x49d8 (Cr),
   `Gaussian_Sequence[get_random_number(11)]`,
   `Round2(g, 12-BitDepth+grain_scale_shift)` ; `num_y=0` → zéros,
   aucun tirage RNG.
2. Filtre AR lag 0..3 (`numPosLuma=2·lag·(lag+1)`, chroma +1 si
   `num_y>0` pour la corrélation luma, moyenne du bloc luma selon
   subx/suby), coefficients −128, shift `ar_coeff_shift_minus_6+6`,
   Clip3 GrainMin/GrainMax.
3. ScalingLut piecewise-linear par plan (points Y si
   chroma-from-luma), interpolation `scale_lut` 10/12 bits.
4. Stripes de 32 lignes luma en streaming (2 jeux prev/courant,
   aucun buffer image entière) : graine par stripe, blocs x par pas
   de 16, offset aléatoire 8 bits, overlap horizontal/vertical
   27/17 (23/22 si sous-échantillonné en x), `Round2(·,5)` + Clip3.
5. Ajout chroma de la stripe **avant** luma de la même stripe
   (`averageLuma` lu dans le Y d'origine non grainé ; merged via
   mult/luma_mult/offset ou averageLuma si chroma-from-luma),
   bruit `Round2(scale_lut·noise, grain_scaling_minus_8+8)`,
   clips restreint (16/235/240 ≪ BitDepth−8, 235 si MC identity)
   ou plein.

LUT gaussienne : table normative `Gaussian_Sequence[2048]` transcrite
et contrôlée (tête `56,568,-180,172,124,-84,172,-64,-900,24,820,224`,
queue `…,-80,32,-16,280,288,944,428,-484`, multiples de 4,
min −1752, max 1688, moyenne 0,546875, écart-type 511,525) ;
la preuve reste MAE=0 sur graines/paramètres variés ci-dessus.

Workspace grain (alloué seulement si `apply_grain=1`, après le
scratch loop-restoration) : templates 3×73×82 int16 + LUT 3×256 +
2 jeux de stripes `34·(w+96)·2 + 2·34·(cw+96)·2` octets, aligné 16.
Le wrapper majore `workneed` de `36752 + 408·(w+96)` si primaire ou
alpha `apply_grain` (cw majoré à w : couvre alpha mono/444) et
charge le budget +40/pixel par item grainé.

## Wrapper / version

- `APP_VERSION "v55"`, `RENDER_VERSION 50 → 51`, fenêtre cache
  `CacheLoad` 51 seule, log `navigateur-v55.log`, résumé `szVersion`
  préfixé v55, `build.bat` cible `navigateur-vignettes-v55.exe`.
- Pile `DecodeAvifNative` : `sub rsp,18944`, info primaire
  `rsp+1024..9216`, info alpha `rsp+9216..17408` (8192 o chacune).
- Alpha : si l'item alpha mono porte lui-même un grain conforme, le
  même décodeur tuile l'applique à son plan (décodage AV1 de l'item
  alpha) ; cas non constructible avec les encodeurs disponibles,
  non prouvé. Alpha + grain **primaire** prouvé BGRA exact.

## Preuves (commandes, copie isolée)

- `python3 tests/avif/test_avif_grain.py` : **OK** (47 MAE=0,
  25/27, 6 négatifs, fuzz 600+200, ~41 s).
- Régressions : `test_avif.py` OK, `test_avif2.py` OK (masque
  grain conforme), `test_avif3.py --quick` OK,
  `test_avif_v51.py --quick` OK (25/27, fuzz 300),
  `test_avif_v51_chroma_depth.py --quick` OK (fuzz 300),
  `test_avif_restoration.py --quick` OK (25/27, fuzz 200),
  `test_avif_v51_tiles_alpha.py --quick` OK (fuzz 200).
- `nasm -f win64 main.asm` : OK (warnings number-overflow préexistants
  lignes 12511/12680-81, hors chantier) ; lien mingw-ld de contrôle
  OK, imports système seuls. Le build de référence reste
  `build.bat` (NASM + GoLink) sur le PC de Jerome.

## Limites restantes

- SCT et GBR toujours refusés proprement (2/27).
- Grain `update_grain=0` et paramètres non conformes : refus propre.
- Mono+grain : non constructible ici (libaom : assertion
  `write_film_grain_params` en gray ; SVT-AV1 force 420). Chemin
  partagé prouvé par 444 luma-seule + mono sans grain (corpus réel).
- Grain d'item alpha : non constructible/prouvé (voir ci-dessus).
- Aucune validation Windows réelle encore : titre/log v55, cache 51,
  vignette du fichier denoise et d'un dossier AVIF mixte à tester
  sur le PC de Jerome avant intégration.

## Intégration dans le principal (à faire par le parent/Jerome)

Fichiers modifiés vs v54 : `main.asm`, `avif.inc`, `avif2.inc`,
`avif3.inc`, `build.bat`, `README.md` ; tests : nouveau
`tests/avif/test_avif_grain.py`, `ref_avif.py` (paramètres grain +
positions de bits), harnais info 8192 (`harness_avif*.asm`,
`harness_info.asm`, dump `harness_avif2` 8192), attentes 25/27
(`test_avif3.py`, `test_avif_v51.py`, `test_avif_v51_chroma_depth.py`,
`test_avif_v51_tiles_alpha.py`, `test_avif_restoration.py`,
masque grain `test_avif2.py`), commentaire byte_alignment dans
`test_avif_deblock.py:header_surgery`.

Points de vigilance au merge :

1. **Tout buffer `info` doit faire 8192 o** (pile wrapper, harnais) :
   un buffer 4096 fait écraser le workspace par le zéroing info et
   efface `grain_valid` (observé pendant le chantier, refus propre
   mais faux négatif).
2. Offsets pile wrapper et `workneed`/budget grain : reprendre le
   bloc entier, vérifier alpha + grow sur le réel.
3. Cache rendu 51 + log v55 : ne pas mélanger avec un autre chantier
   qui bumperait aussi `RENDER_VERSION`.
4. Rejouer `test_avif_grain.py` complet après merge, puis test PC
   Windows (vignette denoise, log v55, cache régénéré une fois).
