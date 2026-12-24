# AVIF phase 2 — rapport (socle intégré en v47, 2026-12-24)

> Intégré au dépôt principal en v47 avec la perf JPEG turbo
> (voir `INTEGRATION-V47.md`) : `avif2.inc` inclus dans
> `main.asm`, aucun pixel AVIF décodé, placeholder raison=7
> maintenu, `RENDER_VERSION` 43 inchangé.

## Verdict honnête

**Aucun pixel AVIF n'est décodé.** Le placeholder raison=7 reste la seule
sortie pour tout fichier AVIF, y compris ceux du sous-ensemble visé.
Un décodeur de tuile AV1 intra complet (syntaxe partition/modes/
coefficients + tables CDF par défaut spec 9.4 + directionnels/CfL/
palette/filter-intra + DCT/ADST + deblock/CDEF/restoration) fait
~7 000 lignes asm selon le plan phase 1 ; il n'est pas livrable
proprement en une session, et un décodeur partiel produirait des
vignettes fausses (refusé, règle Jerome). Ce qui est livré ici : les
briques de base prouvées exactes + la porte de couverture qui classe
chaque fichier, pour que la phase suivante branche la syntaxe de tuile
dessus sans réécrire le socle.

## Livré (100 % asm NASM, aucune librairie)

`avif2.inc` (1 278 lignes, inclus après `avif.inc` dans `main.asm`,
assemblage win64 vérifié, aucun changement de comportement) :

1. **Entropie multi-symbole CDF adaptative** (spec AV1 8.2) :
   `Av1EcInit` (init_symbol), `Av1EcReadSymbol` (read_symbol, adaptation
   rate/compteur incluse, disable_cdf_update respecté),
   `Av1EcReadBool`, `Av1EcReadLiteral`, `Av1EcExitCheck`
   (SymbolMaxBits ≥ -14). Garde fuzz : N hors 2..16, CDF non croissante
   ou cdf[N-1]≠32768 → erreur propre, état inchangé ; lectures bornées,
   bourrage zéro hors buffer sans accès mémoire.
2. **Prédiction intra 8 bits DC / V / H / PAETH** (modes 0/1/2/12,
   bords indisponibles 127/129, DC sans bord 128). Directionnels 3-8,
   smooth 9-11, CfL, palette, filter-intra : **non implémentés**,
   retour code 1 propre.
3. **Transformées inverses exactes** : identité (décalage Round2 fourni
   par l'appelant selon spec 7.13.3), Walsh-Hadamard 4×4 (lossless).
   DCT/ADST : **non implémentées**.
4. **Résidu + clip** 8 bits.
5. **Couleur** YUV 4:2:0 / mono → BGRA, BT.601/BT.709, range
   limite/plein, chroma nearest. GBR/2020/422/444/10-12 bits refusés.
   Alpha : non composé (blocage dans le masque).
6. **`Avif2Coverage(info)`** : masque de 17 blocages (depth, chroma,
   non-key, tuiles, superres, grain, segmentation, CDEF actif,
   restoration, deblock actif, SCT, alpha, qmatrix, resize, dims,
   filter-intra/edge activés en séquence, intrabc).

Non faits, explicitement : syntaxe de tuile (partition, modes,
coefficients, tx size/type, skip, delta-q/lf, cdef index, restoration
units), tables CDF par défaut (spec 9.4, milliers d'entrées),
déquantisation, directionnels/smooth/CfL/palette/filter-intra,
DCT/ADST, deblock, CDEF, loop restoration, film grain, superres,
alpha, 10/12 bits, 422/444/GBR, multi-tuiles.

## Preuves (`tests/avif/test_avif2.py`, harnais Linux même asm)

- Entropie : 60 tuiles aléatoires déterministes, **10 655 symboles**
  (CDF N=2..16, adaptation, disable, bool, literal) identiques à une
  référence Python transcrite de la spec 8.2 — symboles, CDF finales
  et SymbolMaxBits exacts (MAE = 0).
- Intra DC/V/H/PAETH : 96 blocs exacts (tailles 4×4..128×4, 4 cas de
  disponibilité des bords) ; 6 modes non implémentés refusés code 1.
- Identité/WHT4/résidu : exacts sur vecteurs aléatoires bornés.
- YUV→BGRA : exact 601/709 × limite/plein × mono/couleur, taille
  impaire 13×7 ; GBR refusé.
- Couverture : masque recalculé en Python depuis la structure info,
  accord sur les 47 fichiers du corpus phase 1.
- Fuzz : 500 tuiles entropie (2 000 symboles chacune) + 300 mutations
  du corpus via parse+couverture, aucun crash.
- Phase 1 non régressée : `test_avif.py` 47/47, corruptions 36/36,
  fuzz 300 OK.
- Assemblage `nasm -f win64 main.asm` OK (warnings préexistants
  lignes ~11719/11888, hors avif2).

## Couverture exacte sur le corpus réel (27 fichiers)

**0/27 dans le sous-ensemble visé (masque 0), 0/27 décodé, MAE pixel
non définie (aucun pixel produit, placeholder honnête).**
Blocages comptés sur les 27 réels : filter-intra/edge activés en
séquence 27/27 (capacité séquence libaom par défaut ; l'usage réel par
bloc n'est connu qu'après décodage de tuile), CDEF actif 23/27,
deblock actif 21/27, chroma hors mono/420 8/27, depth ≠ 8 5/27,
multi-tuiles 2/27, SCT 1/27, grain 1/27, alpha 1/27.
Même les plus petits (1×1, crf0 lossless) sont bloqués par le seul bit
filter-intra de séquence.

Corpus contraint nouveau `tests/avif/corpus_phase2/` (généré par
`gen_corpus_phase2.py`, libaom côté test uniquement, CDEF/restoration/
filter-intra/edge/smooth/angle-delta/CfL désactivés,
loopfilter-control=0) : 1×1, 16×16, 64×48, 127×63, **masque 0 tous
les 4** — cibles prouvées atteignables pour le futur décodeur de
tuile. MAE de la référence ffmpeg/dav1d contre la source PNG :
1,0 (1×1) à 5,9 (64×48) ; MAE maison : aucun pixel.

## Fichiers

- Nouveaux : `avif2.inc`, `RAPPORT-AVIF-PHASE2.md`,
  `tests/avif/harness_avif2.asm` (+ binaire), `tests/avif/test_avif2.py`,
  `tests/avif/gen_corpus_phase2.py`, `tests/avif/corpus_phase2/`
  (4 .avif + 4 .png sources).
- Modifiés : `main.asm` (+1 ligne `%include "avif2.inc"`),
  `PLAN-AVIF-WEBP.md` (section phase 2).
- Copie allégée : exe/obj/bak et corpus des autres formats retirés,
  sources + tests/avif conservés. Aucun push GitHub.

## Suite chiffrée (inchangée du plan, socle déduit)

Syntaxe de tuile + tables CDF défaut ~2 500 lignes, directionnels/
smooth/CfL/palette/filter-intra ~1 500, DCT/ADST + déquantisation
~1 500, deblock/CDEF/restoration ~1 500, alpha/10-12 bits/422/444
~500. Première cible : décoder `corpus_phase2/subset_1x1.avif` puis
16×16 en MAE=0 contre dav1d, placeholder maintenu hors masque 0
jusqu'à preuve pixel-exacte par classe de blocage levée.
