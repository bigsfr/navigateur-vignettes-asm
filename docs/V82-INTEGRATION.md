# V82 — intégration, base V81 testée Windows

Candidat NASM x64 lié pour Windows, base exacte V81 `68d3b955815a3adbd79f827d2f78df409150454d`, arbre `e100eec2c53db5672424aaf28e6272883c7e1044`. Aucun changement du contrat de lecture seule des originaux. Les nouveaux chemins sont documentés dans [formats](FORMATS-IMAGES.md). 512 suffixes uniques indexés (pas 512 décodeurs), cache normal 65, JXDC inchangé. Les outils externes sont uniquement des oracles ou encodeurs de test ; aucune DLL tierce dans le programme.

## Lots vérifiés indépendamment sur Linux x64
- RAW : 8 aperçus synthétiques exacts au JPEG natif ; 25 refus, lectures logiques 4 337–4 455 octets pour trois sources synthétiques de 75,5 MB, pas de lecture du capteur ; pas de fichier appareil réel.
- HEIC : cinq primaires HEVC 8/10 bits encodés et validés indépendamment, miniature JPEG déclarée uniquement ; 15 comparaisons exactes, 51 paires DecodeThumb froid/chaud, 1 827 contrôles gardés. Pas de décodage des coefficients HEVC.
- XCF zlib : 56 rasters exacts, 160 mutations gardées + 6 cas ciblés, 6 vignettes froid/chaud exactes ; régressions XCF brut/RLE et 46 PSP synthétiques inchangées. ORA/KRA méthode 8 : 48 cas exacts, 120 gardes, 11 refus ciblés, 6 vignettes froid/chaud exactes ; >64 Mio reste STORED sélectif.
- Rétro : SGX ZX0 11 cas exacts, 8 équivalents RECOIL, 275 mutations, 19 paires froid/chaud ; P4I 4 nouveaux et 12 historiques exacts, 136 gardes ; Imagic 43 sources exactes (40 PD historiques test-seulement, 3 synthétiques), 43 paires/cache hits, 129 capacités/budgets, 344 troncatures, 430 mutations. Aucune image PD livrée.
- Performance : [banc V81 de référence](RAPPORT-V82-PERF.md) 98 cas/84 acceptés, 910 mesures et 840 résultats froid/chaud exacts ; [optimisation AVX2](OPTIMISATION-V82-AVX2.md) copie RGBA/BGRA KTX/KTX2/PVR, 26 comparaisons A/B améliorées de 1,092 à 2,770×, moyenne géométrique 1,896× (2,122× sur 4K), pixels identiques. Mesures EPYC Linux, cache OS chaud, pas Alder Lake Windows/GDI. 594 cas de copie avec gardes, 188 rasters/capacité, 368 bitmaps froid/chaud exactes, 484 gardes/refus.

## Validation intégrée

Windows 10 Pro x64 19045, Intel Core i5-12400F (6 cœurs / 12 threads), 32 Gio RAM, RTX 4070 Ti. Compilation locale NASM 2.16.01 et Microsoft LINK 14.38 x64, Windows SDK 10.0.22621.0, PE Windows GUI ASLR/NX ; dépendances KERNEL32, USER32, GDI32, SHELL32, COMCTL32, OLE32 exclusivement. SHA256 du binaire testé : `35b8ec7918ccbe16d5aea9f57448edfb6121981fe5817f3cffb944050e5d3dd3`.

36 passages réels de l’application Windows, 3 répétitions intercalées sur 4/6/12 voies et deux corpus : 153 formats synthétiques (dont 120 V81), 30 grandes images (dont 26 V81, trois grands RAW et JPEG de référence). 3 294 vignettes cumulées ; cache applicatif neuf à chaque série puis réouverture ; 61 oracles indépendants BGRA et 17 paires d’égalité (JPEG/RAW, JPEG/HEIF/HEIC, SGX compressé/brut). Toutes les empreintes des fichiers cache exactes à chaque répétition/voie ; 100 % hits à chaud ; zéro échec de décodage, zéro échec d’écriture, zéro saturation/drop et nombre exact de clés cache. Le cache du système n’est pas purgé. Les temps proviennent des compteurs internes de l’application ; ils ne sont pas un benchmark de disque froid. Pas de comparaison directe des délais V81–V82 puisque le corpus a changé.

| Corpus | Voies | Phase | Temps médian ms [min–max] | Premier vrai paint médian ms | Pic commit privé médian Mio | CPU processus médian ms |
|---|---:|---|---:|---:|---:|---:|
| formats | 4 | cold | 188 [78–234] | 9.8 | 104.0 | 421.9 |
| formats | 4 | warm | 32 [32–32] | 15.2 | 16.0 | 125.0 |
| formats | 6 | cold | 47 [46–63] | 21.3 | 153.1 | 453.1 |
| formats | 6 | warm | 31 [31–31] | 20.8 | 16.2 | 140.6 |
| formats | 12 | cold | 141 [47–188] | 18.7 | 277.7 | 515.6 |
| formats | 12 | warm | 31 [16–32] | 26.1 | 16.7 | 46.9 |
| large | 4 | cold | 125 [125–156] | 13.1 | 238.6 | 500.0 |
| large | 4 | warm | 15 [15–16] | 14.3 | 15.9 | 62.5 |
| large | 6 | cold | 125 [125–141] | 14.7 | 280.9 | 578.1 |
| large | 6 | warm | 16 [1–16] | 13.6 | 16.1 | 46.9 |
| large | 12 | cold | 141 [125–141] | 13.8 | 416.7 | 578.1 |
| large | 12 | warm | 16 [1–16] | 13.7 | 16.6 | 62.5 |

Le lanceur 6 voies est recommandé sur ce matériel : meilleur résultat médian du corpus varié (47 ms), égal aux 4 voies sur le corpus large (125 ms) et moins de mémoire que 12. Le réglage interne du binaire reste 4 ; 8, 10, 12 restent sélectionnables. Variabilité notable entre répétitions, ne pas interpréter le ratio comme accélération universelle. Le vrai premier paint est mesuré ; le paint complet n’est pas mesuré par cet essai. CPU inclut la durée d’attente/traitement du processus.

88 contrôles de sécurité (assemblage et invocation natives de la fonction de blocage), 104 extensions interdites au double-clic. 19 fichiers mal formés refusés, `.scr` texte synthétique ignoré, aucun cache créé. Molette : défilement 0→600→0, Ctrl zoom 160→144→160, F5 rescan du même dossier synthétique ; injection Win32, pas de manipulation physique de la molette ou changement vers un dossier personnel. Aucun fichier privé lu. Les preuves individuelles Linux sont celles des lots vérifiés ; la validation combinée native Windows ci-dessus couvre toutes les routes ajoutées, mais ne répète pas tous les fuzzers Linux après la perte du cloud.

[Mesures Windows V82 (CSV)](bench82-results/windows-v82.csv). Les mesures par format du rapport EPYC Linux sont distinctes : leur accélération AVX2 ne doit pas être présentée comme un ratio mesuré sous Windows. Les tests de format autonomes sont liés dans [l’index](INDEX.md). Les exemplaires PD de référence, binaires d’oracle, fichiers personnels et journaux privés ne sont pas publiés.

### Extension du corpus réel RAW
Quatre fichiers RAW publics CC0 (Canon 40D, Nikon D70s, Sony A7S et Fuji S5000) : licence, SHA et taille vérifiés, 4/4 vignettes exactes à la voie JPEG admissible, 10 fichiers RAW et références JPEG décodés en seconde vérification, aucune donnée d’appareil dans le dépôt/paquet. [Détails et limites](RAW-PREVIEWS-V82.md#validation-complémentaire-réelle-windows).
