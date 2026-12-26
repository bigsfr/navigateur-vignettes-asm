# HEIF : sous-ensemble image primaire JPEG (V81)

Un conteneur HEIF déclaré `mif1` et `jpeg` peut contenir un véritable JPEG. Le parseur NASM prend en charge **uniquement ce sous-ensemble** et transmet la seule étendue déclarée au décodeur JPEG natif. Aucun décodeur HEVC n'est ajouté. Un HEIC courant d'iPhone, ou un HEIF contenant une image primaire HEVC/AV1, n'est pas une nouvelle image décodable par cette voie.

Conditions :

- `ftyp` en premier, profil image fixe mif1 + jpeg, marques principales mif1/jpeg ; autres profils refusés. Lecture bornée des boîtes ISO BMFF de taille 32 bits.
- Une boîte `meta` FullBox version 0, un `mdat` et au plus 64 boîtes de premier niveau ; `free`/`skip` autorisées.
- `hdlr` pict ; `pitm` version 0, `iinf` version 0 avec exactement un `infe` version 2 : ID identique, type jpeg, protection nulle.
- `iloc` version 0, une étendue de 32 bits (offset/longueur), base nulle, aucune référence externe ; l'étendue entière doit être dans le payload mdat.
- `iprp` avec un seul `ispe` associé par `ipma` au même item. Dimensions positives, correspondant au SOF JPEG. Pas de transformation, grille, propriétés supplémentaires, masque, composition, relation iref, miniature de repli, séquence, idat, protection ni extent multiple.
- Aucun scan arbitraire de signatures JPEG : seules les limites de l'item primaire déclaré sont utilisées. SOI et EOI requis aux extrémités ; la politique historique de décodage JPEG interne reste inchangée. Un fichier renommé en .heic ou .jpg est examiné selon son vrai contenu, jamais selon son extension seule.
- AVIF éprouvé conserve toujours la priorité dans la chaîne reconnue existante. Les conteneurs hors sous-ensemble restent refusés.

## Validation indépendante

Douze conteneurs synthétiques acceptés par libheif 1.23.7 (lecture, item primaire, dimensions). Le module JPEG de cette installation libheif n'étant pas compilé, libheif ne sert pas d'oracle pixel JPEG. Les pixels produits par les items sont identiques à ceux des flux JPEG nus sur 36 cas ; trois rasters indépendamment décodés par Pillow, erreur moyenne BGRA ~0,25 à 0,583/255 et maximum 4/255. 1 127 troncatures, mutations d'en-tête et de payload, refus structurels et 36 contrôles de capacités/budget sous pages de garde. Les données synthétiques ne nécessitent aucune ressource protégée. Le chemin DecodeThumb réel vérifie 45 paires HEIF/JPEG en trois tailles (64/160/256), dont conteneurs JPEG profil HEIF renommés .heic et .jpg ; bit-à-bit à froid et à chaud, alpha opaque et vrais hits cache. Objet COFF Win64 assemblé, exécution Windows non effectuée.

`python3 tests/heif_jpeg/test.py` (NASM, gcc, Pillow, libheif sous Linux) et `python3 tests/heif_jpeg/pipeline.py` (application NASM complète et shims Win32 Linux), aucune dépendance nouvelle dans le logiciel.

## Anomalie historique JPEG repérée pendant le test

`tests/heif_jpeg/harness.c` appelle le décodeur natif directement avec buffers gardés. Appel du JPEG nu 1×1 : `h j tiny.jpg 160 16777216 1` (outcap=16 Mio, workcap=1 octet) arrête le processus par SIGSEGV. La DQT/DHT native écrit les tables dans le scratch avant allocation SOF. Le chemin standard de l'application préalloue normalement 16 Mio ; ce test direct ne démontre pas une panne du chemin GUI.

Le wrapper HEIF vérifie donc `INF_WORKSIZE >= JPG_PLANES` (81 920 octets) et workptr, avant tout appel JPEG. Avec workcap=1 le même appel wrapper renvoie 3 et négocie cette taille, sans écrire hors limites. Le JPEG partagé n'est pas modifié dans ce lot ; sa protection minimale à l'entrée doit faire l'objet d'une correction séparée, avec vérification de tous ses appelants.

Sources : ISO/IEC 23008-12 (HEIF), structure ISO BMFF ; contrôle par libheif (https://github.com/strukturag/libheif). JPEG natif préexistant réutilisé.
