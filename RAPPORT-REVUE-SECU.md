# Rapport — revue externe sécurité (copie isolée, base v45)

Copie : `navigateur-vignettes-revue-secu/` (base v45 du dossier
principal, **non touché** : ni le chantier JP2 v46 en cours là-bas,
ni la PR #3). Exclus de la copie : `*.bak`, `*.exe`, `*.obj`,
`jp2.inc` et `tests/jp2/` (v46 en cours), `tests/work/`,
`__pycache__/`, corpus PNG générés (175 Mio, régénérables par
`tests/png/gen_png.py`). `APP_VERSION` reste **v45** : le bump se
fera à l'intégration après JP2.

## Sécurité (priorité)

- **`formats.inc`** : `.scr` retiré (343→**342 formats**,
  431→**430 extensions**, compteurs et en-tête à jour, avertissement
  en tête de table). Aucun pixel perdu : le ZX Spectrum SCR n'avait
  pas de décodeur (placeholder).
- **`securite.inc`** (nouveau) : `IsBlockedExtension(chemin)` —
  **104 extensions** exécutables/scripts bloquées (`.scr .exe .com
  .bat .cmd .ps1 .msi .dll .vbs .js .jse .wsf .wsh .hta .cpl .jar
  .lnk .reg .inf .scf .url` + variantes documentées en tête du
  fichier), **dernier point** du dernier composant, **insensible à
  la casse**, points/espaces finaux ignorés (normalisation Windows),
  flux ADS `nom.ext:flux` ramené à l'extension. Non bloquées car
  formats image de la table : `.mag .mat .pcd .psd .svg` (risque SVG
  documenté au README). Intersection table formats ∩ liste bloquée :
  **vide** (vérifié par test).
- **`main.asm`** : garde appelée dans `.dbl` **avant** l'unique
  `ShellExecuteA` ; refus **journalisé**
  (`double-clic refuse (extension executable/script bloquee,
  ShellExecute non appele) : <chemin>`), rien n'est lancé. Ligne de
  démarrage et compteurs à jour ; statut bloqué : log en
  `APP_VERSION` (était figé v44).

## Build

`build.bat` : cible/`main.exe`/`main.obj` **supprimés avant**
compilation (échec de suppression = arrêt, exe en cours), chaque
étape vérifiée **y compris `ren`** (`errorlevel` + existence),
`OK` seulement après succès complet, **`exit /b 1`** en échec,
`NASM`/`GOLINK` surchargeables par l'environnement, `cd /d %~dp0`.

## Cache

Règle `RENDER_VERSION` documentée dans `main.asm` et au README :
bump dès que les **pixels** changent (décodeur corrigé/ajouté,
redimensionnement, placeholder, orientation), pas pour perf
bit-identique/sécurité/log/doc. **Ici aucun pixel ne change**
(retrait `.scr` sans décodeur, garde double-clic) : **pas de bump,
RENDER_VERSION reste 42**, cache conservé.

## README / licence / git

- `README.md` : tête réécrite en **usage actuel** (plus de v6/GDI+
  en présentation ; l'historique suit, inchangé), distinction
  **reconnus (342/430) vs décodés natif vs placeholder raison 7**,
  sécurité, compilation, cache, tests, licence.
- `LICENSE` : **MIT, copyright Jerome Bigot — choix à confirmer
  par Jerome** avant publication (fichier prêt, remplaçable).
- `.gitignore` : exe/obj/log/cache, `*.bak`, `__pycache__`, corpus
  et harnais générés des tests.

## Tests portables (clone neuf)

- Tous les chemins absolus retirés des tests (`~/workspace/...` :
  **0 occurrence**) : NASM via `$NASM` ou PATH, corpus externe via
  `$NAV_CORPUS` (défaut relatif `tests/corpus-local`), GRA via
  `$NAV_WORKSPACE`.
- Assertions de version **dynamiques** (lecture d'`APP_VERSION`/
  `RENDER_VERSION`) : capture molette, drag, pixel, watchdog —
  plus aucune version figée v30/v39/v40/v44.
- **Une commande** : `python3 tests/run_tests.py` (suite sans
  corpus + assemblage NASM win64), `--all` pour tout lancer avec
  bilan, `--list`.
- Nouveau `tests/test_securite.py` : statique + **fonction ASM
  réellement exécutée** (elf64 + ctypes, wrapper SysV→Win64).

## Preuves (mesurées dans cette copie)

- `nasm -f win64 main.asm` : **OK**, `main.obj` 609 294 octets
  (6 warnings préexistants `number-overflow`, lignes inchangées).
- `tests/test_securite.py` : **OK 85 checks** (26 chemins bloqués
  dont casse/ADS/points finaux, 18 autorisés dont `.exe` en dossier
  et `photo.exe.jpg`).
- Clone neuf simulé (copie dans `/tmp`, `env -i`, HOME vide) :
  `python3 tests/run_tests.py` → **4/4 tests OK + assemblage OK**
  (sécurité, capture molette 50 checks, drag, pixel).
- `python3 -m compileall tests` : OK.

Échecs préexistants constatés hors suite par défaut (non causés
par cette revue, aucun décodeur touché) : `test_watchdog_voyant`
(offsets statiques périmés), `test_dword_outparam_v33` (harnais
relatif au cwd), `test_budget_v32` (6 échecs). À traiter dans un
chantier tests séparé ; `--all` les rapporte sans les masquer.

## Fichiers modifiés / créés

Modifiés : `main.asm`, `formats.inc`, `build.bat`, `README.md`,
et 27 fichiers de tests (chemins/versions). Créés :
`securite.inc`, `LICENSE`, `.gitignore`, `tests/test_securite.py`,
`tests/run_tests.py`, ce rapport. Aucun décodeur touché.

## Intégration après JP2 (v46)

1. Reporter `securite.inc` + garde `.dbl` + retrait `.scr`
   (compteurs : recalculer si JP2 a ajouté des extensions —
   JP2 décodeur = **pixels nouveaux → bumper RENDER_VERSION**).
2. Reporter `build.bat`, tête README, `LICENSE` (après choix de
   Jerome), `.gitignore`, tests portables + `run_tests.py`.
3. Bumper `APP_VERSION` (v46/v47 selon l'état JP2) et le nom
   d'exe dans `build.bat` en une fois ; relancer
   `python3 tests/run_tests.py` puis build Windows chez Jerome
   (GoLink non vérifiable ici) et test double-clic réel sur un
   `.scr`/`.exe` renommé en image pour voir la ligne de refus.
