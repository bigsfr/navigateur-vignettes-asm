# V84 — corrections et optimisations, base V83
Base V82 `10331c684bdd7bc132746fab7dd065d5982b9295` ; V83 incluse (archive privée vérifiée `27ad2e2758daca159b12da9734f00c2a747226789fb9c09d63d7626ff35dfcca`). Runtime 100 % NASM x64, AVX2, 514 extensions répertoriées (pas 514 décodeurs), cache normal 67 pour les nouveaux pixels, JXDC inchangé.

## Lots vérifiés sous Linux
- [AVIF quantification matricielle](AVIF-QMATRIX-V84.md) : 41 fichiers + 5 portraits synthétiques 875×1485 exacts, 27 historiques, 5 472 configurations de déquantification, 124 troncatures refusées, 100 mutations sans crash. Les poids proviennent des tables AV1 sous [BSD-2-Clause](LICENCE-TABLES-AV1-QM.txt) ; cette notice est distribuée avec sources et binaires. La segmentation reste non prise en charge. Accélération AVX2 du noyau pondéré ×4,55–13,31 face à sa variante scalaire, pas du navigateur entier.
- [Photo, GDI, WebP alpha](V84-PHOTOS.md) : correction de ReleaseDC et du diagnostic SetDIBits. 16/16 créations de bitmap réussies dans le harnais sous pression de DC contre 4/16 auparavant. 4 WebP 2048² admis auparavant refusés ; 15/16 acceptés, 11 anciens résultats exacts, 17 668 508 alpha exacts contre libwebp. [Refus anticipé](V84-REFUS-ANTICIPE.md) : 27 fichiers de comparaison et seuils exacts ; même verdict et pixels, 3072² hors budget 86,66 → 0,064 ms, pas de relèvement du plafond.
- [SVG UTF-16 BOM et CSS interne borné](SVG-V84.md) : 96/99 rasters exacts contre librsvg, trois mêmes jointures avec écart préexistant (≤6/3072 pixels), aucun changement des 110 anciens SVG affichés, 14 refus inchangés, un ancien CSS désormais admis, 102 paires froid/chaud, 140 refus diagnostiqués jamais cachés, 176 refus ciblés, 530 gardes.
- [Filtre d'inventaire](INVENTAIRE-COLLISIONS-V84.md) : 79 fichiers synthétiques, 45 documents faux positifs écartés, 31 entrées conservées, 8 incertaines, 2 objets reparse évités, 13 vignettes exactes. Sur 12 000 JPEG/PNG, aucune nouvelle ouverture ; pour 12 000 SVG, surcoût mesuré 22,7 ms sur tmpfs, potentiellement plus élevé sur disque matériel/réseau. F5 réévalue ; aucune extension supprimée.
- [PNG Sub](PNG-SUB-V84.md) : 31 200 lignes exactes, 96 images Pillow, 69 refus, 18 scènes et 15 paires cloud ; 4K RGBA Sub 14,359→9,404 ms, palette 8,603→2,774 ms, RGB 6,549→4,598 ms. PNG adaptatifs peu changés. Les chiffres proviennent du cloud, non des performances du PC.

## Intégration du candidat
Assembler NASM 2.16.03, linker GNU ld 2.44. PE32+ Windows x64, ASLR/NX/HIGH_ENTROPY_VA, imports des six DLL système uniquement. SHA256 EXE cloud avant le delta final PNG Paeth `dc5395363a2b29ca39c9badd50cd59957240eb02f4df0a40051da1382e6726f3`. 88 contrôles de sécurité, 104 extensions interdites au double-clic, 514 suffixes distincts. Harnais combiné 70 images × 4/6/12 voies à froid/à chaud, 420 résultats exacts, cache hits complets. Test d'inventaire combiné 79 fichiers, 45 exclusions, 31 entrées et 8 incertaines conservées. Pas de test de GUI dans le cloud. Les tests Windows réels sont documentés ci-dessous.

- [PNG Paeth/Average SIMD](PNG-PAETH-V84.md) : après le lot Sub, 31 200 lignes et 96 images exactes, 69 refus antérieurs conservés, 18 scènes 15 paires exactes. RGBA16 Paeth 269,919→24,642 ms (ratio apparié 11,26×), RGBA16 mixte 70,479→17,657 ms, gris-alpha mixte 14,823→6,625 ms ; RGBA8 Paeth 20,964→18,523 ms. Mesures cloud, pas du navigateur complet. Le delta final a été validé séparément en cloud ; compilation et régression natives du cumul réussies ci-dessous.


## Validation native Windows (cumul V83/V84)
Windows 10 Pro 22H2 x64, Core i5-12400F Alder Lake (6 cœurs/12 threads), 32 Gio DDR4, RTX 4070 Ti. Compilation NASM 2.16.01 et MSVC LINK 14.38 x64, SDK Windows 10.0.22621.0, PE Windows GUI x64 ASLR/NX/HIGH_ENTROPY_VA. SHA256 EXE : `177e3dc7c6669933d6f89a8df591e722932a0e3a6927d66c60a30d396f9f5452`. Six DLL Windows uniquement : kernel32, user32, gdi32, shell32, comctl32, ole32.

36 passages réels : 176 fichiers synthétiques variés (dont 153 V82) et 40 grandes images (dont 30 V82), 4/6/12 voies, 3 répétitions, cache froid puis chaud. 3 888 vignettes cumulées, 63 oracles de pixels et 19 paires d'égalité, résultats bit à bit identiques entre passages (par corpus), 100 % hits cache à chaud, 0 échec, 0 erreur d'écriture ou drop. Cache normal 67. 20 cas mal formés/budget refusés, .scr ignoré, aucun cache créé. 88 contrôles de sécurité natifs. Molette 0→600→0, Ctrl zoom 160→144→160, F5 isolé, 12 actualisations synthétiques : nombre d'objets GDI stable 196–197. Banc d'inventaire Windows isolé : 7 vrais fichiers affichés sur 16 entrées, 8 collisions documentaires écartées plus .scr, zéro placeholder. Les tests sont effectués sur copies synthétiques et non sur la collection privée.

Les résultats des formes variées ne constituent pas une accélération V82→V84 directe (corpus différent et autres processus actifs). 6 voies reste un compromis mémoire/délai, 12 est une option. [Mesures natives agrégées CSV](bench84-results/windows-v84.csv).

| Corpus | Voies | Phase | Durée médiane ms [min–max] | Premier paint médian ms | Pic commit privé médian Mio |
|---|---:|---|---:|---:|---:|
| formats | 4 | cold | 79 [78–297] | 32.2 | 112.3 |
| formats | 4 | warm | 31 [31–31] | 23.7 | 15.9 |
| formats | 6 | cold | 62 [62–63] | 15.6 | 154.9 |
| formats | 6 | warm | 31 [16–47] | 22.0 | 16.1 |
| formats | 12 | cold | 47 [47–47] | 26.6 | 282.0 |
| formats | 12 | warm | 31 [15–32] | 31.2 | 16.6 |
| large | 4 | cold | 547 [516–578] | 23.5 | 296.7 |
| large | 4 | warm | 31 [16–31] | 32.7 | 16.0 |
| large | 6 | cold | 516 [515–593] | 34.1 | 365.0 |
| large | 6 | warm | 16 [15–31] | 13.7 | 16.1 |
| large | 12 | cold | 500 [469–516] | 45.1 | 513.9 |
| large | 12 | warm | 16 [1–16] | 26.0 | 16.6 |

Validation complémentaire locale, uniquement données agrégées : 6 fichiers ciblés (3 vrais images, 3 documents HTML mal nommés), V82 produisait 1 vignette et 5 placeholders. V84 native finale : 3 vignettes, 0 placeholder, 3 faux SVG exclus, cache chaud 3/3 exact. Le JPEG conserve exactement ses octets de pixels V82 ; alpha WebP : les 25 600 pixels de la vignette concordent exactement avec l'oracle libwebp suivi de l'interpolation bilinéaire documentée. Le fichier AVIF précédemment refusé affiche une vignette. Cela ne démontre pas la compatibilité avec tous les fichiers AVIF/WebP/SVG. Aucune image, nom de fichier ou journal privé publié.

Comparaison complémentaire sur corpus identique : [banc natif apparié V82/V84](V84-BANC-NATIF.md), incluant le coût de filtrage d’inventaire.
