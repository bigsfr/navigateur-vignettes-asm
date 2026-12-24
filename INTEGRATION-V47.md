# Intégration v47 — perf JPEG turbo + socle AVIF phase 2 sur base v46

Date : 2026-12-24. Copie isolée : `navigateur-vignettes-jpeg-v47/`
(base = sources v46 de `navigateur-vignettes-asm/`, sans exe/obj/
`.bak`/`__pycache__`/`tests/work` ni les gros corpus
`tests/png/corpus*` — ce n'est donc pas un remplacement complet du
dépôt : appliquer la liste de fichiers ci-dessous **par-dessus** le
dépôt v46). Rien poussé sur GitHub, dépôt v46 non modifié.

## Fichiers exacts à copier dans le dépôt v46 (8 + ce rapport)

| fichier | origine | diff vs v46 |
|---|---|---|
| `decoders.inc` | fusion 3-way (voir ci-dessous) | +433 −171, 8450 lignes |
| `jpeg-perf-v42.inc` | verbatim copie perf | +78 −25 |
| `jpeg-perf-v43.inc` | verbatim copie perf | +127 −3 |
| `main.asm` | v46 + bump v47 | +4 −2 |
| `build.bat` | v46 + cible v47 | +7 −5 |
| `README.md` | v46 + section v47 | +28 −14 |
| `RAPPORT-JPEG-TURBO.md` | nouveau (rapport perf + note d'intégration en tête) | — |
| `tests/test_jpeg_turbo.py` | nouveau, verbatim copie perf | — |
| `INTEGRATION-V47.md` | nouveau (ce fichier) | — |

Tous les autres fichiers de la copie sont **bit-identiques à v46**
(contrôle par SHA-256 sur tout l'arbre, hors liste ci-dessus :
aucun diff, aucun nouveau fichier inattendu). En particulier
`jp2.inc`, `securite.inc`, `formats.inc` inchangés.
SHA-256 : `decoders.inc` `5b7117c3…79d6e5`,
`jpeg-perf-v42.inc` `3fcf268f…8549b3` (= copie perf),
`jpeg-perf-v43.inc` `72e05884…cde26` (= copie perf),
`main.asm` `96c15076…a31c37`,
`tests/test_jpeg_turbo.py` `b9a9c072…35d99` (= copie perf).

## Fusion `decoders.inc` : aucun conflit

Base commune = v45 (`decoders-v45.inc.bak` du dépôt v46 ;
`main.asm`/`formats.inc` de la copie perf sont bit-identiques à
cette base, la perf n'a touché que `decoders.inc` +
`jpeg-perf-v42/v43.inc` + rapport + test).

- v45 → v46 : 3 hunks seulement (lignes 27, 579, 591 : commentaire
  detail 70/71 + correctif GIF entrelacé `.passcheck`).
- v45 → perf : 11 hunks, tous à partir de la ligne 4623 (JPEG).
- Aucun recouvrement : `git merge-file` (courant=v46, base=v45,
  autre=perf) exit 0, aucun marqueur de conflit. Preuve croisée :
  diff copie-v47 vs copie-perf = exactement les 3 hunks v46
  (GIF + detail 70) ; diff v47 vs v46 = exactement les 11 hunks
  turbo.

## Conflits JP2 / GIF / sécurité vérifiés

- **Symboles** : 17 nouveaux symboles turbo (`IDCT8_BODY`,
  `IDCT4_BODY`, `IDCT{8,4}_{U,V}32{S,N}`, `IDCT{8,4}_FIN32`,
  `JpegBuildMulti43Raw`, `jpgMultiCache{Lock,Valid,Key,Data}`) —
  aucune collision ni occurrence dans `jp2.inc`, `securite.inc`,
  `main.asm`, `formats.inc`, `decoders.inc` v46.
- **Sections** : le cache multi ajoute un `section .bss`
  (lock/valid/key/data, ~41 Kio) dans `jpeg-perf-v43.inc`, refermé
  par `section .text` ; les includes suivants (anieps…jp2…
  securite) assemblent inchangés (voir assemblage ci-dessous).
- **GIF** : correctif `.passcheck` conservé dans la fusion,
  `tests/test_gif_decode.py` pixel-exact (2 cas) sur la copie v47.
- **Sécurité** : `securite.inc`/`formats.inc` intacts,
  `tests/test_securite.py` OK (85 checks, `.scr` retiré, 104
  extensions bloquées, `build.bat` vérifié malgré le bump v47).
- **JP2** : `tests/jp2/test_jp2.py --samples --fuzz 60` :
  96 ok, 0 échec (`sample` exact, `sample1` MAE 0,0020).

## Bump de version

`APP_VERSION "v46" → "v47"` (titre/log/exe, `build.bat` cible
`navigateur-vignettes-v47.exe`, README, chaîne `szVersion`).
**`RENDER_VERSION` reste 43** : perf bit-identique, aucun pixel ne
change, cache v46 valide (règle documentée dans `main.asm`).

## Preuves rejouées sur la copie v47

- **Bit-identique vs v46** : `TMPDIR=<disque> python3
  tests/test_jpeg_turbo.py --base-dir ../navigateur-vignettes-asm`
  → exit 0, stabilité 33 fichiers erreurs=0, **corpus+crafted
  132 cas erreurs=0, fuzz 480 cas erreurs=0**, hash BGRA
  identiques partout. Ratios A/B de ce run (machine partagée) :
  base1024 d1 0,646 / d2 0,668 / d4 0,838 / d8 0,914,
  prog1024 d4 0,861 / d8 0,865, solid d1 0,946 / d2 0,900 —
  cohérents avec le rapport (0,62–0,85 selon cas).
  ⚠️ Piège d'environnement : sans `TMPDIR` sur disque, le test
  écrit ses sorties BGRA dans `/tmp` (tmpfs 512 Mio ici) qui sature
  → 57 faux diffs fuzz (fichiers tronqués/vides) ; ce n'est pas le
  décodeur. Toujours lancer avec un `TMPDIR` disque.
- **Assemblage complet** : `nasm -f win64 main.asm` exit 0,
  `main.obj` 675 467 o (v46 : 669 915 o, +5 552), mêmes 6 warnings
  préexistants (décalés de +2 lignes par le commentaire v47).
- GIF, sécurité, JP2 : voir ci-dessus, tous verts.

## Reste à faire (hors cette préparation)

1. Appliquer les 9 fichiers sur le dépôt v46, commit/PR — **non
   fait ici, aucun push**.
2. Build Windows (`build.bat`, GoLink) et validation sur le PC de
   Jerome : log `navigateur-v47.log`, vignettes/s sur ses dossiers,
   cache 43 réutilisé sans redécodage.
3. Décision Jerome inchangée : licence MIT (v46) toujours à
   confirmer.

## Intégration finale (2026-12-24)

Les 9 fichiers ci-dessus ont été appliqués sur le dépôt v46,
fusionnés sans conflit avec le socle AVIF phase 2
(`avif2.inc` 1 278 lignes, `RAPPORT-AVIF-PHASE2.md`,
`PLAN-AVIF-WEBP.md`, `tests/avif/{harness_avif2.asm,
test_avif2.py,gen_corpus_phase2.py,corpus_phase2/}` ;
`main.asm` : +1 ligne `%include "avif2.inc"` + mention
szVersion, aucun symbole en collision avec le turbo JPEG).
`APP_VERSION "v47"`, log `navigateur-v47.log`,
`RENDER_VERSION` **43** (aucun pixel nouveau : JPEG
bit-identique, AVIF 0/27 décodé, placeholder raison=7).
Exe `navigateur-vignettes-v47.exe` et zip sources produits
comme les versions précédentes, tests rejoués, poussé sur
GitHub `bigsfr/navigateur-vignettes-asm` branche `main`
(commit dans le rapport de livraison). Reste : validation
sur le PC de Jerome (log, vignettes/s, cache 43 réutilisé)
et décision licence MIT.
