# Grandes archives ORA/KRA : aperçu PNG sélectif

Proposition pour intégration après V78, non publiée. Base exacte :
V78-source-checkpoint.zip, variante `catalog/`,
SHA-256 `5b86214e2622f5980482d28802d3395766485198261f48ef92f982ba7d7a1fba`.
Le correctif n'ajoute pas d'extension et ne modifie pas les pixels ni le chemin
des archives de 64 Mio au maximum. Aucun changement de version de cache rendu
nécessaire pour ce lot seul (les grandes archives n'étaient pas décodées).

## Implémentation

Une ouverture Win32 en lecture seule (`GENERIC_READ`, `FILE_SHARE_READ`,
`OPEN_EXISTING`), mode accès aléatoire pour les grandes archives. Le handle
reste ouvert pendant le décodage. La taille et FILETIME du fichier ouvert
correspondent à l'entrée inventoriée avant/après les lectures. Le writer
normal de cache revérifie aussi les attributs taille/mtime et l'absence de
reparse point avant/après l'écriture du temporaire (DCCacheSourceSame).
Pas de nouvelle ouverture source sur hit cache chaud : identité historique
taille/mtime/chemin inchangée; un remplacement invisible à cette identité
reste une limite générale.

EOCD final : 22 octets dans le cas sans commentaire; recherche arrière
bornée à 65 557 octets si commentaire. Le répertoire central est borné
(1 Mio, 1 024 membres), une ouverture unique, chaque en-tête local et nom
comparés au central; taille et CRC local/central concordants, ordre physique
contigu du début de l'archive jusqu'au CD. Nom exact `mimetype`, CRC et chaîne
conformes à l'extension; `mergedimage.png` unique, méthode STORED,
CRC IEEE vérifié et dimensions PNG bornées avant le décodeur PNG natif.
Les autres données compressées ne sont pas ouvertes, extraites ni décodées.
La recherche arrière EOCD peut lire une petite partie d'une couche en présence
d'un commentaire court ou d'une archive endommagée; elle ne lit jamais
intégralement une couche et reste plafonnée à 65 557 octets.

Plafonds explicites : ZIP32 non fractionné, 64 Mio < taille <= 2 Gio - 1,
structure sans extra ni data descriptor, noms <= 1 024 octets, méthode
STORED ou Deflate pour les couches ignorées, drapeaux 0 ou UTF-8 uniquement,
pas de lien Unix, périphérique ni attribut Windows reparse; pas d'offsets
locaux dupliqués/superposés; les noms MIME/PNG doivent être uniques et
ne pas désigner un répertoire. Le PNG stocké <= 8 Mio,
dimensions chacune <= 8 192 et <= 16 mégapixels. Les ZIP ordinaires
autorisés d'autres formes (ordre central différent, Zip64, extras,
mergedimage compressé, etc.) peuvent être refusés volontairement.
Ne jamais relever le plafond 64 Mio du chemin générique.

Le buffer fichier par worker est demandé à 10 Mio et réutilisé (si une
capacité supérieure est déjà réservée, elle est conservée selon le code
historique). Le pixel/work buffer reste soumis au décodeur et aux bornes
existantes. Abandon entre lectures si génération/zoom obsolète ou parcours
métadonnées >5 s; une lecture OS synchrone bloquée ne peut pas être interrompue.
Aucune opération d'écriture sur l'archive source, aucun nom interne utilisé
pour accéder à un autre fichier. Aucun CRC des couches non lues n'est
recalculé : seul le CRC IEEE (non cryptographique) de l'aperçu et du mimetype
est vérifié. Le profil de performance compte l'ouverture, les lectures et la
validation ZIP dans la phase d'entrée, sans présenter celle-ci comme de l'I/O
physique pure.

## Preuves cloud (Linux, shims ABI Win64, pas Windows)

`NASM=/chemin/nasm python3 tests/test_layerzip_large.py` :
NASM 2.16.03, ELF64, montage du vrai chemin DecodeThumb, allocs gardées
par pages inaccessibles; Python ZIP/Pillow comme oracle de fichiers synthétiques.
5 couples froid/chaud, exacts en BGRA et damier sur trois slots workers
utilisés successivement (pas de mesure concurrente), 2 autres couples avec
profil activé : hits cache chaud = 100%,
0 ouverture source et 0 octet source en chaud; une ouverture en froid.
31 refus de fichiers malformés (CRC, extension MIME, doublons, liens,
descripteur, chiffrement, offsets, overlap, ZIP64, tailles, ordre, etc.) et
6 scénarios simulés d'erreurs/annulation (mtime avant/après, short read,
taille inventoriée, job/génération obsolète), sans crash.

| Archive | Taille logique | Octets ReadFile froid | Couche lue dans ce cas | Capacité buffer fichier |
|---|---:|---:|---:|---:|
| Petit ORA | 1 817 | 1 817 | non mesurée | 1 048 576 |
| Grand ORA | 73 401 737 | 1 417 | 0 | 10 485 760 |
| Grand KRA | 73 401 740 | 1 420 | 0 | 10 485 760 |
| ORA commentaire 65 535 octets | 73 467 272 | 66 974 | 0 | 10 485 760 |
| Grand KRA avec membre Deflate ignoré | 73 401 844 | 1 514 | 0 (couche principale) | 10 485 760 |

Grand ORA normal : 99,998% des octets logiques non lus par l'application.
Temps cloud d'un passage: 0,154–0,403 ms archives grandes sans commentaire
et 0,224 ms avec commentaire max. Profil activé (2 fichiers distincts) : phase
d'entrée mesurée 29 et 55 µs (lectures, métadonnées et CRC). Ce ne sont ni des I/O disque physiques,
ni une mesure de vitesse réelle de Windows : données synthétiques sparse,
allocation paresseuse Linux; RSS pic processus shim 19 840 Kio. Benchmark
Win32 sur CPU Alder Lake et documents réels (autorisés) à faire séparément.

Régressions historiques : test_layerzip.py (ORA et KRA exactes et refus
malformés, gardes mémoire), test_layerzip_pipeline.py (6 couples froid/chaud
exactes à 64/160/256, oracle BGRA à 160). Assemblage NASM 2.16.03
Win64 COFF x86-64 réussi; SHA-256 objet
`4c810e3d424243ec6e2a2b168cb7de98a163352f2ccdccb55471bca6706683c3`.
L'import supplémentaire GetFileTime est une API Kernel32, déjà DLL de liaison.
Les avertissements NASM LOCK/XCHG et immédiats hors signe proviennent de
l'ancien code, non de ce nouveau lot. Pas de liaison/exécution Windows ici.

Aucune modification de PC, dépôt distant ou PR.
