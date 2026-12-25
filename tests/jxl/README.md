# Tests JPEG XL — conteneur + identification d'en-tête (chantier D, v55)

Preuves pour `jxl_container.inc` (racine du projet) : conteneur ISOBMFF
(signature box, `ftyp`, `jxlc`, `jxlp` réassemblé, `brob`/`jxll`
documentés), codestream nu `FF 0A`, identification de la première frame
au sens de l'en-tête (dimensions, orientation, preview, animation).
**Aucun pixel n'est décodé par ce chantier** ; ffmpeg/libjxl ne sert
que d'encodeur de corpus et d'oracle de référence BGRA, comme
ffmpeg/libdav1d pour l'AVIF. Rien de tout cela n'entre dans le binaire
livré, qui reste 100 % assembleur maison sans librairie de décodage.

## Commandes

```sh
python3 tests/jxl/gen_corpus.py              # régénère corpus/ + manifest.json
python3 tests/jxl/gen_corpus.py --selftest   # harnais ASM + fuzz + win64
python3 tests/jxl/gen_corpus.py --selftest --fuzz 20000
python3 tests/jxl/gen_corpus.py --mae corpus/ll_rgb_64x48.bgra corpus/cont_jxlp_64pieces.bgra
python3 tests/jxl/gen_corpus.py --sample     # mesure ~/workspace/user/files/sample.jxl
```

Prérequis : `ffmpeg` avec `libjxl`/`libjxl_anim` (encodeur **et**
décodeur), `nasm`, `ld`, et pour le harnais win64
`x86_64-w64-mingw32-ld`. Aucun module Python hors bibliothèque standard.

## Corpus (`corpus/`, 81 fichiers, `manifest.json`)

Sources déterministes (dégradé + damier + bruit seedé), effort libjxl
fixe (3) : reproductible à versions ffmpeg/libjxl égales ; le manifest
enregistre SHA-256, code attendu, champs de référence, drapeaux,
référence BGRA première frame et MAE. Régénérer écrase `corpus/`
(y compris `_work/`, les produits du harnais).

| Famille | Nombre | Contenu |
|---|---|---|
| `ll_*` modular lossless | 18 | gris, gris+alpha, RGB, RGBA, 1×1 à 320×200, 256×256, 200×1, 1×200 ; 16 bits gris/RGB/RGBA (conteneur `jxll` 10 produit par libjxl) |
| `vardct_xyb_*` | 4 | VarDCT XYB distance 1.0 : RGB 64×48 et 320×200, RGBA (alpha), gris |
| `lossy_modular_noxyb_*` | 1 | modular lossy sans XYB |
| `anim_*` | 3 | `libjxl_anim` 10 img/s : RGB 4 frames lossless, RGBA 3 frames, VarDCT 3 frames |
| `cont_*` | 16 | conteneurs synthétiques autour de codestreams réels : `jxlc`, largesize, taille 0, `jxll` 5/10, métadonnées Exif/xml/uuid/jumb/jbrd/jxli, inconnue, ftyp minor 1, `jxlp` ×2, en-tête découpé à 1 octet, métadonnée entre pièces, pièce vide, 64 pièces, animation en `jxlp`, `brob` Exif/xml |
| `head_*` | 5 | en-têtes synthétiques (bits écrits à la main) : orientation 6 + intrinsèque + preview + animation, timecodes 30000/1001, dimensions 300000×10, ratio 16:9, preview brut. Pas de frame : ffmpeg ne décode pas, seule l'identification est prouvée |
| `neg_*` | 34 | refus propres attendus (codes 1/2/3/5/6) : signature, ftyp, mélanges jxlc/jxlp, index jxlp, `jxll`, `brob` de `jxlc`, uuid court, tailles de boxes, résidu, aucun codestream, en-tête invalide/tronqué, 65 pièces jxlp |

Références : 40 fichiers `.bgra` (première frame ffmpeg/libjxl).
Vérifications à la génération : lossless 8 bits MAE = 0 contre la
source (17 fichiers), conteneur vs jumeau nu MAE = 0 (14 fichiers),
dimensions BGRA = dimensions identifiées. Deux cas valides pour notre
extracteur n'ont **pas** de référence ffmpeg, et c'est documenté dans
le manifest : `cont_jxlc_largesize` (libjxl refuse la forme largesize
pour `jxlc`, notre lecture ISOBMFF l'accepte) et `cont_brob_meta_jxlc`
(contenu Brotli factice : libjxl tente de décompresser et échoue, nous
ignorons les métadonnées compressées). Les `head_*` n'en ont pas non
plus (pas de frame).

Piège d'encodage animation : avec le muxeur `image2`, ffmpeg refuse le
deuxième paquet `libjxl_anim` (rc 234) et le fichier ne contient que
la première frame ; `-f image2pipe` écrit l'animation entière. Au
décodage, ffmpeg/libjxl ne rend qu'une frame par cette voie : la
référence BGRA est la première frame, exactement la vignette visée.

## Harnais et fuzz (`--selftest`)

Le script génère ses harnais dans `corpus/_work/` (pour ne pas
multiplier les fichiers du chantier) :

1. **Exécution Linux sous pages guard** : shim assembleur SysV→Win64
   qui inclut `jxl_container.inc` tel quel, assemble en `elf64`,
   charge en `.so` et appelle `JxlContainerExtract`/`Copy`/`IsJxl`
   avec la convention Win64 (rcx, rdx, r8, r9). Entrée, struct de
   sortie (1152 o) et destination de réassemblage se terminent
   exactement sur une page `PROT_NONE` : toute lecture/écriture hors
   bornes est un SIGSEGV qui fait échouer le test. Sentinelles sur
   rbx/r12–r15/rdi/rsi : un registre callee-saved écrasé est détecté.
   Comparaison champ par champ (code, dimensions, drapeaux, segments,
   `error_off`, réassemblage octet à octet, refus `dst_cap`−1 sans
   écriture) contre le parseur de référence Python du script, écrit
   selon les mêmes règles documentées mais indépendamment du code ASM.
2. **Fuzz conteneur seedé** (défaut 4000 mutations : troncatures,
   flips d'octets, champs taille/type de boxes forcés, insertions/
   suppressions, garbage avec ou sans signature) **plus toutes les
   troncatures octet par octet de 4 graines** (25 727 cas), toujours
   ASM contre référence sous guard. Résultat du 2026-12-25 : codes
   {0: 2612, 1: 311, 2: 1028, 3: 47, 6: 2} sur les mutations, aucun
   crash, aucun désaccord.
3. **Harnais win64** : source assembleur générée (vecteurs embarqués :
   nu 1×1, conteneur `jxlp` 3 pièces + réassemblage comparé, index
   faux → code 3, exit code = nombre d'échecs), assemblée
   `nasm -f win64`, liée en PE console avec mingw-ld contre kernel32.
   Wine absent de cette machine : l'exe n'est **pas exécuté ici**, il
   est à lancer sur le PC Windows de Jerome (exit 0 attendu). Si wine
   est présent, le script l'exécute et vérifie.

## Limites de ces preuves

- L'identification s'arrête à `have_animation` : bit depth, canaux
  alpha/extra, XYB, couleur/ICC, frame preview et FrameHeader ne sont
  ni lus ni prouvés ici (chantier suivant).
- La référence Python et l'ASM partagent les mêmes règles documentées :
  leur accord prouve l'implémentation, pas la conformité à la spec
  ISO payante. Les points de spec utilisés (boxes, distributions U32,
  ratios) sont corroborés par les fichiers réels libjxl du corpus
  (dimensions, tps d'animation, niveau 10 des 16 bits) et par
  `sample.jxl`.
- Corpus d'encodeur unique (libjxl via ffmpeg) : pas de fichier
  cjxl/djxl d'autres versions, pas de JPEG reconstruit (`jbrd` réel),
  pas de preview réelle, pas d'orientation réelle — d'où les `head_*`
  synthétiques, qui ne prouvent que l'identification.
