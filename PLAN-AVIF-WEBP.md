# WebP / AVIF maison — état et plan chiffré (2026-12-23)

## WebP
- Lossless VP8L : décodeur assembleur en cours d'implémentation/tests pixels
  (transforms predictor/cross-color/subtract-green/color-index, meta-Huffman,
  LZ77 backward refs, cache couleurs). Intégration v25 si tests diff=0.
- Lossy VP8 : codec vidéo intra complet (bool decoder arithmétique, modes
  intra 4x4/16x16, DCT 4x4, probabilités de coefficients, loop filter,
  YUV420 -> BGRA). Estimation : 4 000 à 6 000 lignes asm + harnais tests.
  Non livrable proprement dans la même livraison que géométrie + VP8L.
  En attendant : placeholder raison=7 pour les chunks VP8 lossy.
- VP8X étendu : parsing chunks, alpha ALPH (VP8L), animation ignorée
  (première frame si présente).

## AVIF / AV1 intra — plan chiffré
Un décodeur AV1 intra conforme, même limité aux images fixes 8 bits 4:2:0,
est un chantier d'un autre ordre de grandeur que JPEG/PNG/VP8L :

1. Conteneur ISOBMFF : boîtes ftyp/meta/iinf/iloc/iprp/ipco/ispe/av1C,
   extraction de l'item primaire. ~600 lignes asm. Faisable seul, mais
   sans décodeur derrière il ne produit aucun pixel.
2. OBU parsing : sequence header, frame header intra, tile group.
   ~800 lignes.
3. Entropy decoder : décodeur multi-symbole AV1 (arithmétique CDF,
   adaptation). ~600 lignes, très sensible aux erreurs.
4. Prédiction intra : DC, directionnels (56 angles), smooth, Paeth,
   chroma-from-luma, palette, filtre intra, block sizes 4x4..128x128,
   partitions récursives. ~2 500 lignes.
5. Transforms inverses : DCT/ADST/identity 4..64, quantisation,
   coefficients (EOB, niveaux, signe, contexte). ~2 000 lignes.
6. Loop filters : deblocking, CDEF, loop restoration (Wiener/self-guided).
   ~1 500 lignes. Sans eux, pixels non conformes (diff != 0).
7. Film grain (optionnel, souvent absent), YUV->RGB BT.601/709/2020,
   range limité/plein, alpha item séparé. ~500 lignes.

Total réaliste : 8 000 à 12 000 lignes d'assembleur nouveau, plusieurs
semaines de travail avec harnais de conformité (vecteurs AV1 officiels),
à comparer aux ~5 000 lignes de tous les décodeurs actuels réunis.
Un « AVIF partiel » qui décode certains fichiers sans loop filters ni
tous les modes intra produirait des vignettes fausses ou des échecs
silencieux : refusé. En attendant : placeholder raison=7, honnête.

Alternative pragmatique si Jerome veut l'AVIF vite : autoriser une
librairie annexe pour AV1 uniquement (libdav1d), ce qui contredit la
règle « pas de librairies annexes » posée le 2026-12-23. Décision à lui.

## AVIF — phase 1 faite (2026-12-23, v26)

Jerome a refuse libdav1d (« AVIF maison, on prend le temps ») :
l'alternative librairie ci-dessus est abandonnee, plan maison par phases.

Phase 1 livree en v26 (`avif.inc`, ~4 100 lignes asm, aucune librairie,
aucun pixel decode, placeholder raison=7 honnete + ligne de log
« avif : WxH depth chroma item obu tuiles ») :

1. Conteneur ISOBMFF : ftyp (brands avif/avis, major ou compatible),
   meta/hdlr/pitm (v0/v1), iinf/infe (v0-v3), iloc (v0/v1/v2, tailles
   offset/length/base/index 0-8, construction 0 fichier et 1 idat,
   extents multiples contigus acceptes, non contigus/externes refuses
   proprement code 7, construction 2 refusee code 14), iprp/ipco
   (ispe, av1C, colr, pixi, auxC), ipma (v0/v1, associations 7/15 bits),
   iref auxl (item alpha), tailles 32/64 bits, size=0, bornes partout.
   Extraction byte-exacte de l'item primaire (et alpha localise).
2. OBU AV1 : en-tetes (extension, has_size, LEB128 borne), temporal
   delimiter, metadata, padding, sequence header complet (operating
   points, timing/decoder model, color_config, subsampling, CSP),
   frame header intra complet jusqu'au film grain (frame/render size,
   superres, tile_info uniforme et non-uniforme, quantization,
   segmentation, delta q/lf, loop filter, CDEF, loop restoration,
   tx mode, film grain), tile group / frame OBU avec localisation des
   tuiles (offsets/longueurs, somme verifiee). Frame inter : type/show
   enregistres, parametres non extraits (frame_non_intra=1). Sequence
   header de repli depuis av1C configOBUs si l'item n'en contient pas.
   Parametres stockes dans une structure documentee de 4096 octets
   (en-tete de avif.inc) pour les phases suivantes.
3. Preuve (tests/avif, harnais Linux ELF executant le meme avif.inc) :
   corpus 47 fichiers (27 encodes reels libaom : 1x1 a 1024x768,
   4:2:0/4:2:2/4:4:4/mono/GBR, 8/10/12 bits, lossless, tuiles 2x2 et
   4x1, alpha, sequence avis ; 20 synthetiques conteneur/OBU/
   bitstreams), accord complet champ par champ + tuiles + extraction
   byte-exacte avec un parseur Python de reference independant,
   36 corruptions refusees proprement (codes identiques), 300 fuzz
   sans crash ni desaccord succes/echec.

Phases restantes (estimations du plan initial, inchangees) :

3. Entropy decoder multi-symbole CDF adaptatif : ~600 lignes.
4. Prediction intra (DC, directionnels 56 angles, smooth, Paeth,
   chroma-from-luma, palette, filtre intra, partitions) : ~2 500 lignes.
5. Transforms inverses DCT/ADST/identity 4-64, quantisation,
   coefficients : ~2 000 lignes.
6. Loop filters (deblocking, CDEF, loop restoration) : ~1 500 lignes.
   Sans eux pixels non conformes : pas de vignette avant cette phase
   ou preuve pixel-exacte equivalente sur le sous-ensemble vise.
7. Film grain (optionnel), YUV->RGB (601/709/2020, range), alpha :
   ~500 lignes.

Total restant estime : ~7 100 lignes asm + harnais de conformite
(vecteurs AV1 officiels / comparaison decodeur de reference cote test
uniquement, jamais dans le binaire).

## WebP lossy VP8 — évaluation v27 (2026-12-24)

Fait en v27 : classification correcte raison=7 pour VP8 / VP8X+ALPH+VP8 /
animé (retour décodeur 4, tests 9/9). Aucun pixel lossy décodé.

Un décodeur VP8 intra conforme pixel-exact (référence libwebp) n'est pas
livrable proprement dans la même livraison que bilan+PNG+AVIF+peinture :
c'est un codec vidéo complet, pas un format d'image simple. Phases
chiffrées (assembleur Haswell, harnais pixel-exact à chaque phase) :

1. Conteneur + en-tête frame VP8 (tag, keyframe, dimensions, scaling,
   color space, clamp, segmentation, filtre, partitions token 1/2/4/8,
   quantisation, refresh entropie, modes/probabilités intra) : ~700 lignes.
2. Décodeur booléen arithmétique (range coder VP8) + lecture des
   probabilités adaptatives : ~400 lignes, très sensible aux erreurs.
3. Modes intra luma 16x16 (DC/V/H/TM) et 4x4 (10 modes B_PRED),
   chroma 8x8, prédiction des bords (above/left, coins) : ~1 200 lignes.
4. Décodage coefficients (contexte voisin, EOB, catégories, signe),
   transformée inverse DCT 4x4 + WHT 4x4 (Y2), déquantisation :
   ~1 200 lignes.
5. Loop filter simple/normal (niveaux, delta, sharpness, bords MB et
   sous-blocs) : sans lui pixels non conformes : ~700 lignes.
6. Alpha ALPH (VP8L déjà fait, composition), YUV420 -> BGRA
   (BT.601, range), upscale chroma : ~300 lignes.
7. Harnais conformité : corpus libwebp/Pillow lossy (qualités,
   partitions, filtres, segmentation, alpha, tailles impaires),
   fuzz : ~600 lignes de tests.

Total réaliste : ~4 500 à 5 100 lignes d'assembleur nouveau + tests,
plusieurs sessions dédiées. Un VP8 partiel (sans loop filter ou sans
certains modes) produirait des vignettes fausses : refusé, placeholder
raison=7 honnête en attendant. Priorité relative AVIF phase 2+ vs VP8 :
décision Jerome (les deux sont des chantiers multi-sessions).

## AVIF — phase 2 socle fait (2026-12-24, copie navigateur-vignettes-avif2)

Voir RAPPORT-AVIF-PHASE2.md. Livré : entropie CDF adaptative spec 8.2
exacte (10 655 symboles prouvés), intra DC/V/H/PAETH, identité/WHT4,
résidu+clip, YUV420/mono->BGRA 601/709, porte de couverture
Avif2Coverage (17 blocages), corpus contraint corpus_phase2 masque 0
(4 fichiers). Aucun pixel décodé : 0/27 réels dans le sous-ensemble
(filter-intra séquence 27/27, CDEF 23/27, deblock 21/27), placeholder
raison=7 maintenu partout. Reste : syntaxe de tuile + CDF défaut,
directionnels/smooth/CfL/palette, DCT/ADST+déquantisation,
deblock/CDEF/restoration, alpha/profondeurs/chromas (~7 000 lignes).
