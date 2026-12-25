# Rapport chantier JXL D — conteneur + corpus + intégration (v55, non intégré)

Date : 2026-12-25. Périmètre strict : `jxl_container.inc` (nouveau),
`tests/jxl/gen_corpus.py`, `tests/jxl/README.md`, ce rapport, plus le
corpus généré `tests/jxl/corpus/`. **`main.asm` et les autres `.inc`
n'ont pas été touchés** : rien n'est intégré, le placeholder JXL
raison 7 / detail 71 de la v55 est inchangé. 100 % NASM Haswell,
aucune librairie dans le code livré, aucun code tiers copié ;
ffmpeg/libjxl uniquement comme encodeur de corpus et oracle de test.

## Livré

### `jxl_container.inc` (1213 lignes)

Fonction pure mémoire, convention Win64, registres callee-saved
préservés, aucun appel, aucune allocation, aucune écriture dans le
buffer d'entrée, lectures bornées par `len` et par les segments.

```asm
JxlContainerExtract(rcx=buf, rdx=len, r8=out)        -> eax code
JxlContainerCopy   (rcx=buf, rdx=out, r8=dst, r9=cap)-> eax code
JxlContainerIsJxl  (rcx=buf, rdx=len)                -> eax 0/1 nu/2 conteneur
```

- **Struct `out` de 1152 octets** documentée en tête du fichier :
  longueur et pointeur du codestream (direct si contigu, sinon table
  de **64 segments** `{offset, longueur}` à réassembler par
  `JxlContainerCopy`), dimensions, taille intrinsèque, preview,
  drapeaux, niveau, orientation, tps/loops d'animation, compteurs de
  boxes/`brob`/`jxlp`, masque des types de boxes, `error_off`.
- **Conteneur ISOBMFF** : signature box exacte (12 o), `ftyp`
  obligatoire en 2e box (major `jxl `, minor 0/1, brand compatible
  `jxl `, taille ≥ 20 multiple de 4), formes largesize et taille 0
  acceptées, `jxlc` xor suite `jxlp` (index bas 31 bits strictement
  séquentiel depuis 0, bit haut sur la dernière pièce, métadonnées
  tolérées entre pièces, pièce vide comptée sans segment), `jxll`
  unique avant le codestream, valeur 5 ou 10 (niveau 10 **signalé**,
  pas refusé ; dimensions hors limites niveau 5 signalées aussi).
- **`brob`** : type interne lu ; Exif/`xml `/`jumb`/`uuid` internes
  positionnent le drapeau de métadonnée et le contenu Brotli est
  **ignoré** (aucun décodeur Brotli requis pour les pixels,
  l'orientation du codestream prime sur Exif). Un `brob` enveloppant
  `jxl*`/`JXL*`/`jbrd`/`ftyp` — contraire à la spec, ces boxes ne sont
  jamais compressées — est refusé proprement (code 3), jamais un faux
  pixel. Exif/`xml `/`jumb`/`uuid`/`jbrd`/`jxli`/inconnues : signalées
  et sautées ; signature/`ftyp` répétés refusés ; résidu < 8 octets
  refusé.
- **Codestream nu** `FF 0A` : tout le fichier est le codestream.
- **Identification première frame** : SizeHeader complet (forme small,
  distributions U32, ratios 1:1 à 2:1), puis ImageMetadata jusqu'à
  `have_animation` inclus — orientation, taille intrinsèque, preview
  (PreviewHeader div8 et brut), animation (tps num/den, loops,
  timecodes). La lecture de bits LSB-first traverse les frontières
  `jxlp`, y compris un en-tête découpé à 1 octet. Ce qui suit (bit
  depth, canaux extra/alpha, XYB, couleur/ICC, frame preview,
  FrameHeader) n'est **pas** lu : c'est le chantier suivant, et le
  drapeau preview signale qu'une frame preview précède la vraie
  première frame.
- **Codes de retour** : 0 OK, 1 pas du JXL, 2 tronqué (ou `dst_cap`
  insuffisant pour Copy), 3 conteneur invalide, 4 réservé
  (unsupported, aucun cas actuel), 5 plus de 64 segments `jxlp`,
  6 en-tête codestream invalide, 7 argument nul. Mapping proposé :
  `detail = 71 | code<<8`.

### Corpus et preuves (`tests/jxl/`, voir son README)

81 fichiers générés de façon reproductible (sources déterministes,
effort libjxl 3, SHA-256 au manifest) : modular lossless
gris/gris+alpha/RGB/RGBA de 1×1 à 320×200 (+ 256×256, 200×1, 1×200,
16 bits en conteneur niveau 10), VarDCT XYB RGB/RGBA/gris, modular
lossy sans XYB, animations RGB/RGBA/VarDCT (`libjxl_anim`, 10 img/s),
16 conteneurs synthétiques autour de codestreams réels, 5 en-têtes
synthétiques pour les chemins que ffmpeg ne produit pas (orientation,
intrinsèque, preview, timecodes, grandes dimensions), 34 cas négatifs.
Références BGRA première frame ffmpeg/libjxl pour 40 fichiers ;
lossless 8 bits MAE = 0 contre source (17), conteneur contre jumeau
nu MAE = 0 (14). MAE lossy mesurées au manifest (VarDCT XYB 64×48 :
3,84/255 max 199 sur source bruitée ; gris VarDCT : 0,25 max 1).

Preuves exécutées le 2026-12-25 (`gen_corpus.py --selftest`) :

- **81/81 fichiers** : ASM (shim SysV→Win64, entrée/struct/destination
  terminées sur pages `PROT_NONE`, sentinelles callee-saved) identique
  champ par champ au parseur de référence Python du script, code,
  segments, `error_off` et réassemblage compris ; refus `dst_cap`−1
  sans écriture ; arguments nuls → code 7.
- **Fuzz conteneur** : 4000 mutations seedées + 25 727 troncatures
  octet par octet de 4 graines, sous guard, ASM contre référence :
  aucun crash, aucun désaccord (mutations : codes 0×2612, 1×311,
  2×1028, 3×47, 6×2).
- **Harnais win64** : assemblage `nasm -f win64` + lien PE mingw OK
  (exe 13 544 o, vecteurs embarqués nu/`jxlp`/index faux). Wine
  absent ici : **exe non exécuté**, à lancer sur le PC Windows de
  Jerome, exit 0 attendu.

### `sample.jxl` réel mesuré

`~/workspace/user/files/sample.jxl` : 3635 o, SHA-256
`700ece6a…a710e`, **codestream nu** (pas de conteneur), 320×200,
`all_default` (donc 8 bits, pas de canal extra, XYB, sRGB,
orientation 1, pas d'animation), niveau 5 par défaut, en-tête
identifié en 27 bits après `FF 0A`, 1 segment contigu. Référence
ffmpeg/libjxl : BGRA 256 000 o, SHA-256 `584b08bd…650b8`, alpha
opaque (min = max = 255), flux annoncé `rgb24 (gbr/bt709/sRGB)`.
C'est un VarDCT XYB tout-venant : le futur décodeur devra le décoder
exactement contre cette référence (MAE à mesurer, cible 0 ou ±1
documenté selon l'arrondi XYB→sRGB choisi).

## Carte d'intégration v56 (à appliquer par le propriétaire de main.asm, rien n'est fait)

Hypothèse : la v56 fusionne ce conteneur **et** le premier
sous-ensemble pixel (chantier suivant). Si le conteneur seul était
fusionné sans pixel, la règle cache de `main.asm:248-251` dit de ne
**pas** bumper `RENDER_VERSION` (placeholder inchangé) ; le bump
51→52 ci-dessous vaut pour la fusion avec pixels.

1. **Version/cache** : `main.asm:246` `APP_VERSION "v56"` (titre, log
   `navigateur-v56.log` et exe suivent) ; `:247`
   `RENDER_VERSION 51 → 52` + entrée v56 dans le commentaire
   `:248-295` ; fenêtre de lecture cache `:2131` et `:2133`
   `cmp dword [rax+16],51` → `52` (fenêtre 52 seule, ancien cache
   rejeté) ; commentaire `:2231` (l'écriture utilise déjà la macro) ;
   `szVersion` `:442` préfixer le segment v56 ; `build.bat` cible
   `navigateur-vignettes-v56.exe` + commentaires ; README section v56.
2. **Include** : après `main.asm:6884` (`jp2.inc`), ajouter
   `%include "jxl_container.inc"` puis le futur `%include "jxl.inc"`
   (décodeur). Le fichier bascule `.rdata`/`.text` lui-même, comme
   `xcf.inc`.
3. **Dispatch `DecodeNativeAll`** : remplacer les sauts
   `.jxlnodecoder` de `main.asm:6591` (extension `szExtJxl`, déjà
   déclarée `:5725`, rien à ajouter à `formats.inc`) et `:6594`
   (signature conteneur) par une route `.jxl` sur le modèle `.jp2`
   (`:6624-6627`) : `lea rax,[DecodeJxlNative]`, voie **`'L'`**
   (libre : voies prises 1/2/A/C/D/F/G/I/P/R/S/V/W/X/Z/p/s),
   `jmp .whole` (`:6846`). Renforcer le test signature `:6592-6594`
   (actuellement le seul type `JXL ` à +4) en appelant
   `JxlContainerIsJxl` sur la tête de 32 o et en exigeant 2
   (conteneur complet) ; ne **pas** router le nu `FF 0A` par signature
   hors extension `.jxl` (2 octets, faux positifs).
   Supprimer le bloc `.jxlnodecoder` `:6628-6632`.
4. **Déguisé `.jpg`** : dans `DecodeJpegEntry`, après le test JP2
   `main.asm:6119-6129`, ajouter le même test conteneur
   (`JxlContainerIsJxl` == 2) → `DecodeJxlNative`, voie `'L'`,
   `jmp .sigwhole`. Le nu déguisé en `.jpg` n'est pas routé (décision
   documentée, comme ci-dessus).
5. **Wrapper `DecodeJxlNative`** (nouveau, dans `jxl.inc`) : ABI
   décodeur standard `(rcx=buf, rdx=len, r8d=thumb, r9=info128)` →
   1 ok / 0 échec / 2 outCap / 3 workCap / 4 hors sous-ensemble.
   Appelle `JxlContainerExtract` (struct 1152 o sur pile ou en tête du
   work), pose `INF_SRCW/H` (swap si orientation 5–8), `INF_FMT='L'`,
   `INF_DETAIL = 71 | contexte<<8` avec contexte 1–7 = code
   conteneur, 16+étape = étape décodeur pixel. Codestream contigu :
   zéro copie via `cs_ptr` ; `jxlp` : `JxlContainerCopy` dans le work
   (`workNeed` = 1152 + `cs_len` + état décodeur, retour 3 croissant
   comme JP2). Budget : charger `len/16` pour le parse (modèle AVIF)
   plus le coût pixel du chantier suivant.
6. **Raison/detail/bilan** : codes conteneur 2/3/5/6 sur un fichier
   annoncé JXL → retour 0, raison 3 (corrompu), detail 71|code<<8 —
   c'est la seule raison dont le bilan compte le detail
   (`LogPlaceholderBilan`, plafond `cmp eax,79` à `main.asm:8564`,
   boucle de zéro `cmp ecx,80` à `:8523` : **aucun changement**, 71 est
   déjà dans la plage). Hors sous-ensemble pixel → retour 4, raison 7,
   et ajouter `cmp qword [rbp-32],'L' / je .nodecoder7` dans la liste
   `main.asm:5455-5473`. Mettre à jour le texte `szFmtBilanDetail8`
   `:473` : « 71 JXL decodeur etape<<8 : 1-7 conteneur (voir
   RAPPORT-JXL-CONTAINER.md), 16+ etape pixel ; hors sous-ensemble
   raison7 ».
7. **Tests** : ajouter `tests/jxl/gen_corpus.py --selftest` à la suite
   (régénération du corpus seulement sur demande, le selftest suffit),
   lancer le harnais win64 généré sur le PC de Jerome, valider un
   dossier mixte réel (nu, conteneur, animation, déguisé `.jpg`)
   titre/log v56 et cache 52.

## Limites honnêtes et chantiers suivants

- **Aucun pixel** : ce chantier ne rend toujours aucune vignette JXL.
  Il verrouille le conteneur, l'identification et le corpus de
  référence pour que le décodeur pixel parte sur des bases prouvées.
- **64 segments `jxlp`** maximum (struct fixe sans allocation) :
  animations longues découpées en plus de 64 pièces → code 5,
  placeholder propre. Extension future possible : table de segments
  fournie par l'appelant dans le work.
- **Tolérances assumées** : largesize accepté partout (libjxl le
  refuse pour `jxlc` : nous décoderions un fichier que l'oracle
  refuse, c'est un sur-ensemble ISOBMFF documenté) ; `jxll` en
  position libre avant le codestream ; métadonnées après le
  codestream ; `jbrd`/`jxli` dupliqués tolérés. **Strictesses
  assumées** : `jxlp` hors ordre (minor 1) refusé, `ftyp` minor > 1
  refusé, `brob` de type jamais compressé refusé.
- **Identification seulement** : un codestream tronqué après
  l'en-tête passe Extract et échouera au décodeur pixel, comme il se
  doit. Bit depth, alpha/canaux extra, XYB, ICC, preview frame et
  FrameHeader restent à parser (estimation PLAN-JP2-JXL.md inchangée
  pour la suite : entropie ANS/Huffman, modular, VarDCT, filtres,
  couleur — le plus gros chantier des deux codecs).
- **Preuves** : accord ASM/référence Python sur corpus + fuzz sous
  guard, pas conformité certifiée à la spec ISO payante ; corpus
  d'un seul encodeur (libjxl/ffmpeg 9.1) ; harnais win64 assemblé et
  lié mais non exécuté ici (pas de wine), validation Windows en
  attente comme pour les autres versions.
