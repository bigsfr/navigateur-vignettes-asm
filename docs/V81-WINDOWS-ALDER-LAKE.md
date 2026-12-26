# V81 — validation native Alder Lake

Version cumulée V77–V81, après V76 (PR #27 fusionnée). Les sources NASM x64
du binaire lié dans le cloud sont exactes (SHA-256 PE
`8cc2d2afd466187c4b01b38d94353e58f6978611a02be22588d05421352ae694`).
PE Windows 64 bits, 6 DLL système seulement : Kernel32, User32, GDI32,
Shell32, Comctl32, Ole32. Pas de bibliothèque de décodage externe.
Le binaire a été exécuté sur le PC de validation, pas relié localement.

Matériel : Intel Core i5-12400F, 6 cœurs / 12 threads, 32 Gio RAM,
Windows 10 Pro 19045. Tests isolés, dossiers d'images synthétiques seuls,
cache isolé. Aucun dossier personnel parcouru. Trois répétitions intercalées
des modes 4, 6 et 12 voies, cache application froid (nouveau dossier,
pas de purge du cache Windows) puis chaud. Les mesures de durée ci-dessous
sont celles du journal perf de l'application, arrondies en ms.

| Corpus | Voies | Froid médiane [min–max] ms | Chaud médiane [min–max] ms | Pic commit froid Mio |
|---|---:|---:|---:|---:|
| 120 formats | 4 | 78 [78–188] | 16 [15–16] | 108.2 |
| 120 formats | 6 | 47 [47–141] | 15 [15–16] | 150.6 |
| 120 formats | 12 | 47 [31–47] | 16 [16–31] | 277.8 |
| 26 gros | 4 | 125 [125–172] | 1 [1–1] | 247.5 |
| 26 gros | 6 | 141 [141–157] | 1 [1–16] | 289.7 |
| 26 gros | 12 | 125 [125–141] | 1 [1–31] | 416.5 |

## Exactitude et comportement

- 36 passages, 2 628 résultats décodés : 120 fichiers de formats différents
  ou variantes, 26 gros fichiers (24 images de contrôle dont des 4K et
  2 archives ORA/KRA de plus de 64 Mio). Identité clé de cache source et
  empreintes des fichiers cache exactes entre répétitions et voies.
- Les 40 empreintes BGRA indépendantes concordent, dont l'alpha des
  icônes ARGB, orientation KTX, BC1 RGB opaque, TIFF RGBA tuiles/plans,
  SFF, DICOM synthétique et ORA/KRA. Trois paires HEIF→JPEG nu concordent
  bit à bit. Aucun échec, abandon de cache ou cache tronqué ; tous les
  accès chauds sont des hits, 100 % des enregistrements.
- 4 fichiers malformés (HEIF dimensions incohérentes, KTX métadonnée
  inconnue, ORA CRC incorrect, SFF ligne invalide) refusés ; .scr texte
  synthétique ignoré à l'inventaire ; aucun cache créé ni crash.
- Interface Windows : messages Win32 de molette, défilement 0→600→0,
  Ctrl zoom 160→144→160, F5 rescan du même dossier synthétique.
  Premier dessin réel mesuré (QPC); métrique de peinture complète reste
  à zéro, donc pas de promesse sur la peinture de toute la grille.
  Pas de test manuel de molette physique ni navigation vers un dossier tiers.

Le corpus SFF initial créé par Pillow/libtiff Windows 4.5.1 était invalide :
RowsPerStrip=160 et une seule bande, malgré une demande de bandes unitaires.
Un SFF doit porter un enregistrement MH par ligne. Le nouveau générateur
encode chaque ligne séparément si nécessaire, vérifie son oracle Pillow,
et l'ancien fichier est conservé comme refus synthétique. Le décodeur NASM
n'a pas été modifié. Le banc a reproduit la correction du générateur
portable exactement.

## Choix de voies

6 voies par défaut dans le lanceur recommandé : même médiane que 12 sur les
120 formats et peu de mémoire, 6 cœurs physiques. Les mesures des gros
fichiers varient (12 égale 4 en médiane sur ce jeu), donc pas de gain
universel promis. Lanceurs 4, 6, 8, 10 et 12 voies disponibles ; le défaut
interne de l'exécutable reste 4 voies hors lanceur. Le pic mesuré ne couvre
pas la pire combinaison de dimensions/variantes autorisées.

Les images HEIF primaires JPEG sont le seul nouveau sous-ensemble HEIF :
aucun décodeur HEVC pour HEIC/iPhone courant. KTX orientation 2D et BC1
RGB uniquement selon les rapports, ARGB OS4 zlib borné. Consulter les
[formats et limites](FORMATS-IMAGES.md) et les rapports d'intégration
[V79](V79-INTEGRATION.md), [V80](V80-INTEGRATION.md),
[HEIF](HEIF-JPEG-V81.md), [ARGB](V78-OS4-ARGB.md),
[KTX](FORMATS-KTX-METADATA-V78.md). V81 : 508 extensions inventoriées,
cache normal 64 ; cache JXDC inchangé.
