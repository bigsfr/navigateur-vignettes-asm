# Rapport AVIF v51 — chroma 4:2:2/4:4:4 et profondeur 10/12 bits (chantier A, copie isolée)

Copie de travail : `~/workspace/your_files/avif-v51-chroma-depth/`
(projet principal `navigateur-vignettes-asm` non modifié).
Preuve : plans natifs uint16 comparés échantillon par échantillon à
ffmpeg/**libdav1d** (`-c:v libdav1d`, pix_fmt natif
`yuv422p10le`, `yuv444p12le`, etc.), MAE et écart max exigés à 0.
ffmpeg/libaom uniquement côté tests ; produit 100 % assembleur NASM.

## Résultat mesuré

- **Corpus réel : 15/27 décodés exacts** (MAE = 0, max = 0, plans
  natifs + BGRA wrapper), 12/27 refusés proprement.
  **Débloqués par ce seul chantier : +8** (v50 : 7/27) :
  `real_16x16_444`, `real_64x48_420_10`, `real_64x48_420_12`,
  `real_64x48_422`, `real_64x48_422_10`, `real_64x48_444`,
  `real_64x48_444_10`, `real_64x48_444_12`.
- **Corpus généré libaom : 36 fichiers MAE = 0**, toutes combinaisons
  chroma × profondeur : 420 8/10/12 (1/2/3), 422 8/10/12 (4/4/5),
  444 8/10/12 (5/5/4), mono 10/12 (1/2) ; tailles 16×16 à 256×192,
  impaires (63×65, 127×63, 33×17), motifs quad/sinus/walk/bands/
  rects/half, crf 15–45, CDEF + deblocking actifs vérifiés par
  `ref_avif.py` (niveaux LF et forces CDEF non nuls) sauf variantes
  explicites CDEF off / LF off / plain (3 cas).
- **Balayage crf tables quant : 48 fichiers MAE = 0**
  (444 10 bits, 422 12 bits, 420 12 bits ; qindex 8, 24, …, 249
  aux deux profondeurs) — valide `Dc_Qlookup`/`Ac_Qlookup` 10/12 bits
  transcrites de la spec (générateur
  `tests/avif/gen_quant_tables.py`).
- **Négatifs refusés proprement (code 1 tuile / 4 wrapper)** : GBR
  matrice identité (généré + réel, diag1 = 2), lossless 444 et crf0
  réels, restoration active en 444 10 bits généré.
- **Wrapper `DecodeAvifNative` BGRA exact** sur 444 10b, 422 12b,
  420 12b, 444 8b, mono 12b et sur les 15 réels décodés, par rapport
  à la conversion documentée recalculée depuis les plans dav1d.
- **Fuzz : 800 cas** (mutations/troncatures déterministes, sources
  444 10b / 422 12b / 420 12b / 444 8b, tuile + wrapper), aucun crash.
- **Régressions copie** : `test_avif_v50.py --quick`,
  `test_avif_cdef.py --quick`, `test_avif_deblock.py --quick` : OK
  (attentes corpus réel mises à jour 15/27 et helpers CDEF uint16
  dans la copie uniquement).
- **Assemblage** : `nasm -f win64 main.asm` OK (3 warnings
  number-overflow préexistants dans le principal, lignes décalées).
  Aucun exe produit, aucun test Windows.

Commande de preuve :
`python3 tests/avif/test_avif_v51_chroma_depth.py` (OK, ~95 s ;
`--quick` : 26 générés + balayage réduit + fuzz 300).

## Sous-ensemble accepté / refusé

Accepté (en plus du sous-ensemble v50) : profils 0/1/2, profondeurs
8/10/12 bits, mono/4:2:0/4:2:2/4:4:4 selon profil (p0 : 8/10
mono/420 ; p1 : 8/10 444 ; p2 : mono, 422 8/10/12, 420/444 12 bits),
CDEF 7.15 et deblocking 7.14 dans les quatre chromas et trois
profondeurs, CfL en 420/422/444, filter-intra et intra-edge-filter.
Refusé proprement, avant tout pixel : 4:4:0, matrice identité GBR
(`mc = 0`), lossless, combinaison profil/profondeur/chroma invalide,
partition `BLOCK_INVALID` pour le subsampling (garde dure), et tout
le hors-périmètre v50 (tuiles multiples, SCT, grain, alpha,
restoration séquence, delta_lf, segmentation, qmatrix, superres,
intrabc, palette, superbloc 128, dimensions > 4096).

Refus réels restants (12) : tuiles 2, SCT (`avis`) 1, grain
(`denoise`) 1, alpha 1, GBR 1, et 6 refus wrapper diag1 = 0
(1×1, 2×2, 3×5, 800×8 restoration séquence, crf0, lossless444).

## Conception

- Plans internes et sorties tuile **uint16 natifs pour toutes les
  profondeurs** (strides en échantillons, accès `[ptr + idx*2]`) ;
  un seul chemin de code, pas de duplication 8/16 bits.
- Layout chroma paddé : stride `(mi_cols*4>>subx)+64`, hauteur
  `(mi_rows*4>>suby)+64` échantillons ; copies CDEF idem ; bords
  d'intra-prédiction uint16 (528 octets).
- État tuile étendu sans déplacer les offsets existants (632–688 :
  profondeur, subx/suby, clip max, coeffShift, milieu, hauteur
  chroma, clamp transformée, pointeurs tables quant, clip déquant).
- Spec appliquée : HasChroma/avail chroma conditionnels subx/suby,
  `Subsampled_Size` index `subx*2+suby`, CfL généralisé
  (somme (subY+1)×(subX+1), `v = t<<(3-subX-subY)`), défauts de
  prédiction `mid-1/mid+1/mid`, quant 10/12 bits et déquant 64 bits
  clip `2^(7+depth)`, transformée inverse clamp lignes
  `BitDepth+8` / colonnes `Max(BitDepth+6,16)`, arithmétique 64 bits
  (butterfly, ADST4, identité, échelle 2896), CDEF coeffShift
  (forces/damping décalés, direction `(sample>>shift)-128`, bloc
  chroma `8>>subX × 8>>subY`, `Cdef_Uv_Dir` complète dont 422
  `{7,0,2,4,5,6,6,6}`), deblocking steps `1<<subX/1<<subY`, seuils
  `<<(depth-8)`, flat `1<<(depth-8)`, narrow centré sur
  `1<<(depth-1)` constantes +4/+3 non décalées.
- Conversion BGRA nouvelle `Av1YuvToBgra16` (avif2.inc) : réduction
  documentée `v8 = (v + (1<<(shift-1)))>>shift`, shift = depth-8
  (identité 8 bits), chroma nearest `(x>>subx, y>>suby)`, mêmes
  coefficients ×256 601/709 que l'existant. L'ancienne
  `Av1Yuv420ToBgra` et les primitives 8 bits sont conservées telles
  quelles (historique/tests), elles ne couvrent pas 422/444/10/12.
- Trace CDEF type 11 : forces transmises au filtre, donc décalées
  de coeffShift en profondeur > 8 (changement documenté) ; trace
  deblock type 12 inchangée (valeurs 7.14.4 non décalées).

## Fichiers modifiés / ajoutés (copie uniquement)

Modifiés : `avif3.inc` (décodeur tuile, tables quant 10/12 en
`.rdata`), `avif2.inc` (couverture `Avif2Coverage` +
`Av1YuvToBgra16`), `main.asm` (wrapper : portes profil/profondeur/
subsampling, cw/ch, workspace uint16 majoré cas 444, offsets crops
uint16, params BGRA16), `tests/avif/harness_avif3.asm` (réduction
uint16→octets en place, format historique inchangé en 420/mono 8b),
`tests/avif/test_avif_v50.py`, `test_avif_cdef.py`,
`test_avif_deblock.py` (attentes 15/27, pix natifs, helpers uint16).
Ajoutés : `tests/avif/harness_avif3_v51.asm` (en-tête 32 octets,
plans uint16 natifs), `tests/avif/test_avif_v51_chroma_depth.py`,
`tests/avif/gen_quant_tables.py`, ce rapport.
Inchangés : `avif.inc`, `av1_tables.inc` (parseur déjà
profil/profondeur/chroma complet).

## Notes d'intégration v51 (à faire dans le principal, hors chantier)

- Bumper version produit et cache de rendu : de nouveaux fichiers
  (422/444/10/12 bits) produisent désormais des pixels au lieu du
  placeholder raison 7.
- Workspace wrapper majoré au cas 4:4:4 uint16 (plans + copies CDEF
  ×2 octets) : vérifier le budget mémoire/plafond pixels sur très
  grandes images 444 12 bits avant intégration ; refus propre si
  insuffisant déjà en place.
- La réduction BGRA 10/12 → 8 bits est un choix documenté
  (arrondi au plus proche), pas une sortie 16 bits ; la preuve
  MAE = 0 porte sur les plans natifs.
- Performance non mesurée (accès word, arithmétique 64 bits sur
  quelques chemins) ; pas de test sur le PC Windows de Jerome.
- Restent hors périmètre : tuiles multiples, SCT, grain, alpha,
  restoration, lossless, GBR, 4:4:0.
