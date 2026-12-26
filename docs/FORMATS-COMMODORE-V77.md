# Commodore : lot V77, décodeurs natifs

Base exacte V75 24e7736c0d362e6b41c1f06d594fe114b871cbdf,
tree 46039bba9124e4bb1945bb8c4f33defaa97a003d. Aucun fichier PRG
n'est exécuté ; les petits mots d'adresse sont des données de conteneur.

| Format | Extension | Couverture |
|---|---|---|
| Hires Bitmap | HBM, HIR, HPI, FGS | 8002 octets, adresse $2000, matrice 320×200 VIC-II monochrome, noir et blanc ; autres tailles/adresses non couvertes. |
| VDC BitMap | VBM, BM | Signature BM CB, v2 brute (bits inversés), v3 brute ou RLE (cinq codes distincts, longueurs non nulles), dimensions 1–16384 par axe et 64 Mpx maximum, commentaires ignorés, tailles de flux exactes. |
| Amica Paint | AMI | Adresse $4000, flux RLE $C2 compteur valeur, fin $C2 00, 10257 octets décompressés, image VIC-II 320×200 et table de rotation 256 octets ignorée. |
| Picasso64 | P64 | Adresse $1800, 10050 octets, bitmap 8000, RAM écran et couleurs 1000 octets chacune, fond validé au 2049. Réutilise le moteur multicolore Koala existant. |

V75 avait déjà Koala (KOA/KLA), Doodle (DD/DDL), Art Studio (AAS), et
Advanced Art Studio (sous-ensemble par taille via le chemin Art Studio).
Le nouveau code n'ouvre pas les extensions génériques RAW, ART ou PRG.
Les extensions HBM/HIR/HPI/FGS et AMI/P64 exigent la taille/adresse ou
les données RLE compatibles. VBM s'identifie par une signature
distincte de BMP sous Windows.

Reste notamment à étudier : P4I (TED), VIC-20, autres C64 (AFLI/IFLI,
Drazpaint, Micro Illustrator, Paint Magic, Saracen, géoPaint/GEOS),
et autres C128. Pas de revendication sur tout le catalogue de formats.

Tests : python3 tests/commodore77/check.py, sous Linux x86-64 AVX2,
NASM et cc, Pillow, RECOIL (oracle séparé, chemin RECOIL). Génère toutes
les données; 12 paires PNG/format, oracle Python/BGRA complet et RECOIL
pixel exact (palette Pepto VPL pour C64). Vérification de l'entrée
réelle DecodeThumb à froid et via le cache; troncatures avec garde
mémoire à la fin de chaque entrée et refus de capacité de sortie.
Pas d'exécution graphique Windows.

Références : [liste Commodore ArchiveTeam](https://fileformats.archiveteam.org/wiki/Commodore_graphics_formats),
[RECOIL formats](https://recoil.sourceforge.net/formats.html),
[VBM, spécification originale Craig Bruce](https://csbruce.com/cbm/postings/csc19950906-1.txt),
[AmicaPaint, GoDot](https://www.godot64.de/german/s_amica.htm),
[Picasso64 identification](https://fileformats.archiveteam.org/wiki/Picasso_64).
Offsets Picasso vérifiés par sondes de fichiers synthétiques via RECOIL.
Aucun code externe de décodage incorporé. Les outils de référence ne
sont pas distribués dans l'application.

V78 intégré : le test de vignette applique un oracle indépendant nearest-neighbour par centres alignés, avec agrandissement entier. Un PNG classique >128 pixels peut suivre la voie bilinéaire et n’est donc pas un oracle de vignette pixel-art. Les pixels source BGRA restent comparés exactement ; aucune tolérance ajoutée.
