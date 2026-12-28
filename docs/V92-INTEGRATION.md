# V92 — candidat cloud, cache et réactivité

> Jalon de travail historique : composants repris dans V94. La validation cumulative ciblee sous Windows est decrite dans [V94-WINDOWS.md](V94-WINDOWS.md). Les chiffres ci-dessous restent des mesures cloud, sauf mention explicite.


[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [Historique](HISTORIQUE-VERSIONS.md)

**Dernière version stable : V90, commit `051aa50d074c293e48fc21e8e5fc3a90245d41ad`.** V92 est une copie de travail de V91, dérivée de V90. Aucun test sur PC, aucun lancement Windows/Wine réussi, aucun commit ni fusion GitHub. Les mesures ci-dessous sont celles de routines NASM exécutées sur CPU x64 cloud Linux (AMD EPYC), souvent via une couche de test Win64 ABI en C. Le runtime reste 100 % NASM x64, AVX2/SSE4.2 (compatible Haswell/Alder Lake), avec uniquement les six DLL Win32 déjà utilisées. Les programmes C/Python, Pillow, GIMP et libjxl servent exclusivement aux tests.

## Gains conservés

| Partie | V91 → V92 | Mesure / contrat |
|---|---:|---|
| CRC32C 67 872 octets | 9,385 → 3,642 µs | Cœur ASM, médiane 9 répétitions, octets strictement identiques |
| CRC32C 262 176 octets | 43,823 → 17,334 µs | Idem, chaîne 3 × 512 octets et recombinaison GF(2) |
| Cache chaud répété (87 images, 100 224 hits) | 155,366 → 113,716 ms CPU | DecodeThumb/CacheLoad réels, Win64 API simulées/IO POSIX. -26,8 %, 8/9 paires favorables |
| Redimensionnement opaque 1920×1080→160×90 | 48,60 → 39,11 µs | MakeThumb bilinéaire réel, AVX2 4 pixels à la fois, sans écart (8/9 paires) |
| Opaque 3840×2160→256×144 | 183,06 → 131,60 µs | 9/9 paires, sans écart |
| Opaque 480×296→256×157 | 172,92 → 114,23 µs | 8/9 paires, sans écart |
| Opaque 4096²→256² | 349,77 → 263,22 µs | 9/9 paires, sans écart |
| Scan, 40 000 entrées synthétiques | 24,644 → 20,635 ms CPU | ScanDir réel, métadonnées API simulées, 5/5 paires. Même ordre, chemins, compteurs |

CRC32C : le cache normal et JXDC utilisent la même fonction ; une table de 4 Kio est dérivée du polynôme Castagnoli 0x82F63B78. Plus de 11 000 longueurs/bornes gardées, 300 oracles bit à bit, aucune lecture hors taille. Le cache produit reste bit-identique, version de rendu 68 et en-tête NV18 inchangés. Le cache normal asynchrone reste borné à 128 slots, 34 078 720 octets. L’accélération globale froide sur les 87 fixtures (121,349→119,853 ms CPU, 6/9 paires) ne suffit pas pour revendiquer un gain global ; le cache chaud non répété (14,478→14,162 ms) non plus. Le coût I/O Windows et l'i5-12400F restent à mesurer.

Resize : aucun changement de qualité, même calcul entier bilinéaire à deux étages, mêmes poids/arrondis/bords ; alpha fiable conserve la voie existante. 1 536 géométries de lignes et 247 cas complets incluant alpha, comparaison à V91 et à un oracle indépendant, pages de garde. Les entrées très étroites restent scalaires. Le gain alpha n'est pas revendiqué ; le SIMD gather exploré mais plus lent est exclu.

Scan : copie du préfixe du dossier une fois par frame et copie bornée du suffixe. Sur 40 000 résultats : `lstrlenA` 40 001→1, `lstrcpynA` 66 669→26 669. Les noms ANSI sans NUL dans le champ borné sont refusés ; aucun changement de tri, filtre du répertoire, limite de récursion, réparse ni quotas. Test de fichiers synthétiques sur POSIX : 15 acceptés à plat, 31 récursifs, identiques au filtre précédent.

## Corrections de robustesse

- Journal de peinture finale : V91 avait un cas reproduit où `rcPaint` ne couvrait qu'une partie du client tandis que le tampon venait d'être (ré)alloué et repeint intégralement. Le transfert GDI est toutefois découpé par le DC de BeginPaint. V92 n'atteste la fin que si le rectangle `rcPaint` couvre le client, avec snapshot terminal de la fenêtre visible avant et après BitBlt réussi. La génération n'est pas marquée en cas d'échec ; le timer réessaye. Un échec GetClientRect n'est plus accepté. Cette attestation concerne la peinture logique sur le DC retourné et son rectangle, pas les pixels visibles si la fenêtre est masquée ni un clip complexe.
- Banc PaintGrid intégral avec mocks Win64 déterministes : V91 et V92 donnent le même raster normal visible (hash 15cf184754855ec0). Le cas partiel/nouveau tampon journalise une fin en V91 ; V92 la refuse, puis réussit après repaint complet. Échecs des BitBlt final/cellule, FillRect, SelectObject, GetClientRect, annulation/changement de génération, redimensionnement, 4096 entrées hors fenêtre vérifiés. 50 267 assertions supplémentaires du harnais de snapshot V91. Pas de preuve de GDI Windows réel.
- Cache au démarrage : FindFirstFile/FindNextFile distinguent FILE_NOT_FOUND/NO_MORE_FILES d'un accès refusé ou inventaire interrompu. Inventaire de fichiers incomplet ⇒ ne pas présumer un cache absent, lecture directe possible, interdiction de nouvelles écritures/purge si quota incomplet. Une saturation de l'index seul conserve la possibilité d'écrire selon le quota dès lors que le décompte total a abouti. JXDC libère le verrou écrivain si l'inventaire ne permet pas une comptabilité fiable. Dix scénarios injectés (vide/EOF/refus/troncature/overflow/index plein) exacts. Le test JXDC sur une image synthétique 4K encodée par libjxl a également validé en-têtes et voies de cache, 200 corruptions CRC et 352 troncatures, quota, temporaire et génération.

## SAI1 : validation d'une fonctionnalité existante

Le décodeur SAI1 (miniature BM32 interne) existe depuis V53. Il n'est pas réimplémenté. Quinze cas directs et 160 gardes/fuzz, trois documents synthétiques (deux 6000×4500 et un 512²) traités par le vrai RouteForName → DecodeThumb → MakeThumb → CacheStore → CacheLoad. 3/3 accès chauds et BGRA/dimensions identiques au cache froid (160×119, 160² selon ratio). La signification alpha de BM32 n'est pas établie par les sources externes ; aucun changement de drapeau alpha ni de rendu. Aucun document utilisateur examiné dans ce banc.

## Nouveau format : KiSS Cherry CEL

Le décodeur accepte seulement le format autonome **CEL truecolor 32 bits BGRA**, en-tête `KiSS`, marque 0x21, plus marque 0x20 réellement produite par GIMP, dimensions positives ≤ 16384, 32 octets d'en-tête (champs réservés nuls), taille exacte et totale ≤64 Mio. Les offsets sont ignorés pour la vignette du motif, pas pour une scène CNF. Alpha droit conservé et damier affiché. Les CEL classiques indexés 4/8 bits (palette KCF externe), anciennes variantes, formats homonymes et composition CNF ne sont pas pris en charge. De vrais fichiers .cel invalides/ambiguës sont filtrés à l'inventaire lorsque le contrôle d'en-tête stable permet de les exclure ; une erreur I/O n'est pas assimilée à un refus de format.

Référence : [KiSS CEL specification](https://otakuworld.com/kiss/kisshelp/DIRECTKISSKISS_General_Specification_CEL.htm). Support 0x20 confirmé par un export GIMP 3.0.4 exécuté avec une image 7×5 générée uniquement pour le banc. 14 fixtures synthétiques exactes BGRA (marques 0x20/0x21), export GIMP exact, 595 refus et 490 mutations ; contrôle des budgets et tailles. Le pipeline a chargé à froid puis à chaud un CEL32 et le PNG source et refait l'assertion des octets BGRA, drapeau alpha du cache, damier calculé indépendamment. Deux marques acceptées à l'inventaire, quatre collisions/variantes non prises en charge refusées.

Le nouveau décodeur porte l'inventaire à 515 extensions (pas 515 décodeurs). Le cache reste version 68 : aucun pixel des formats antérieurs ne change ; CEL n'était pas référencé. 87 fichiers synthétiques communs (JPEG, PNG, BMP, WebP, GIF, SVG et SAI), 18 processus A/B, 3 132 sorties froid/chaud et tous les caches communs avec mêmes noms, en-têtes et SHA256. Tous les modèles de données et fixtures sont synthétiques.

## Reproduire / limites

Sous Linux x64, depuis les sources V92 : NASM, GCC, Python 3, NumPy et Pillow. Indiquer un chemin vers une copie séparée des sources **V91** pour les comparaisons A/B :

```sh
export NASM=nasm
python3 tests/cache_crc92/test_crc.py
python3 tests/cache_startup92/check.py
python3 tests/resize92/test_resize.py /chemin/sources-v91
python3 tests/paint92/check.py /chemin/sources-v91
python3 tests/paint92/check.py
python3 tests/scan_path92/check.py /chemin/sources-v91
python3 tests/cache_crc92/pipeline_ab.py /chemin/sources-v91
python3 tests/kiss_cel92/test_cel.py
python3 tests/test_finalpaint91.py
python3 tests/test_sai1_synthetic91.py
python3 tests/performance/test_cache_async.py
```

Le banc CEL peut également recevoir un couple CEL et PNG **synthétiques** produits par GIMP : `python3 tests/kiss_cel92/test_cel.py export.cel source.png`. Voir les mesures jointes au kit. Aucun outil de test n'entre dans l'exécutable Windows. Les anciens harnesses ont quatre échecs reproduits sur V90 et V91 : `test_capture_molette_v44.py` interdit GetCapture désormais utilisé dans la nouvelle logique de focus ; `test_drag_v38.py` stub incomplet pour InventoryCopySelectedPath ; `test_pixel_v40.py` assertions anciennes nom de log/fenêtre de version cache alors que le code a changé d'organisation (les tests de pixels passent) ; `tests/jxl/test_v56.py` assertion de version V56 et corpus `tiny1_e1.jxl` absent du zip. Ils ne sont ni retirés ni déclarés PASS. Le test sécurité a été actualisé pour le compte 515, pas pour diminuer la couverture des extensions bloquées. Le vrai banc JXDC actuel utilise une fixture synthétique distincte. Les autres contrôles exécutés : 88 contrôles de sécurité (104 extensions bloquées), BMP sélectif à 4K avec gardes, PNG réduit/production et son fallback, 20 simples rasters froid/chaud et comparaisons ImageMagick, 240 mutations et 100 refus. Tous ces bancs passent.

Wine64/Xvfb ont été essayés dans un préfixe cloud isolé : serveur X impossible à initialiser par contrainte du conteneur, Wine console échoue à wineboot (allocateur). Pas de contournement. L'exécution sur Windows n'a donc PAS été validée ici. Le futur banc natif `tests/native_cache92.py` crée un espace de test neuf et impose VIGNETTES_START (pas de répertoire personnel) pour comparer les gains sur i5-12400F. Utiliser aussi `tests/native_finalpaint91.py` et `tests/native_scroll90.py`, puis comparer visuellement sélection, damier, scroll et arborescence. Ces scripts Windows restent à exécuter volontairement. **Ne pas remplacer V90 ni fusionner avant validation native.**
