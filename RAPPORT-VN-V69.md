# V69-VN — QNT et PMS AliceSoft, candidat

Base : main fusionnée V67 `288acbe704146c189003587fb0c9159dcf298d92`,
arbre `ae6b0efed61c278f15a8b2da1192cf92f533c452`.
Le checkout cloud contient le commit d361d36 au même arbre exact.
V68 non publiée et non intégrée. Aucun accès PC ni PR dans cette étape.

## Implémentation

- `vn_native.inc`: deux décodeurs natifs NASM x64, ABI Win64, sortie
  BGRA droite, dimensions 1..32768 et maximum 16 777 216 pixels.
- QNT versions 0,1,2, BPP24, flux RGB zlib obligatoire, alpha zlib
  facultatif. RGB de lignes paires entrelacées par canal dans le flux
  delta, largeur/hauteur paires pour padding ; alpha largeur paire.
  Prédiction par gauche, haut, moyenne entière des deux (SIMD VEX).
  Contrôle strict taille, fin DEFLATE, Adler-32 et capacité. Le décodeur
  PSD existant reçoit une entrée stricte distincte ; son chemin historique
  reste permissif à l'égard de la fin de flux, inchangé.
- PMS versions 1,2, palette RGB 256 entrées ou RGB565 + alpha 8 bits
  facultatif. Littéraux, échappements, répétitions, alternances, références
  à une/deux lignes, diagonales et composantes RGB565 communes.
  Les paquets ne dépassent jamais la ligne ; références avant l'origine
  ou vers une ligne absente refusées. Slices couleur et palette/alpha
  bornées, sans reliquat accepté. Expansion RGB565 par réplication des bits.
- `.qnt` et `.pms` ajoutées à l'inventaire, contrôle du magic interne
  même si extension correcte. Contrat alpha pour chemin normal et damier
  V67. Cache normal v57 inchangé : aucune de ces extensions n'existait
  dans les anciennes tables, placeholder d'échec non persisté.
- Budget partagé du worker, refus explicite 4 pour variantes non prises
  en charge, 0 pour flux corrompu ou budget ; 2/3 capacités.
- Aucun support déclaré pour fichiers chiffrés, QNT alpha seul, palette
  atypique, tailles ou padding de sous-flux non conformes à ces règles.
  Aucune édition de jeu réelle validée.

Références : [GARbro QNT](https://github.com/morkt/GARbro/blob/master/ArcFormats/AliceSoft/ImageQNT.cs)
(morkt, 2015–2018, MIT) ;
[GARbro PMS](https://github.com/morkt/GARbro/blob/master/ArcFormats/AliceSoft/ImagePMS.cs)
(morkt, 2017, MIT). Implémentation NASM originale depuis les faits du
format ; zlib maison préexistant réemployé, sans bibliothèque externe.
Voir [plan](docs/PLAN-VN.md).

## Preuves

- `tests/vn/test.py`: 119 fixtures exactes BGRA (108 QNT, 11 PMS), pixels
  générés indépendamment, niveaux zlib 0/1/6, dimensions paires/impaires,
  version, alpha, palette et commandes PMS. Retours capacités et budget
  pour chaque fixture, 985 troncatures/mutations sous pages garde sans
  crash, Adler/taille QNT refusés en cas de corruption. Le helper DEFLATE partagé
  a également passé 18 comparaisons exactes legacy/strict et 9 refus
  du trailer par le mode strict.
- `tests/vn/test_entry.py`: 8 fichiers synthétiques × 3 tailles (64,160,256),
  24 parcours réels DecodeThumb avec route, cache normal froid/chaud,
  alpha sémantique et damier exact, BGRA de taille native 160×160 comparé
  intégralement à l'attendu. Les appels Win32 sont des shims POSIX :
  ce test n'est pas une validation GDI Windows.
- Assemblage complet COFF Win64 réussi (warnings historiques sur les
  immédiats dword dans le harnais/assemblage), pas de lien EXE ni exécution
  Windows. Les trois suites historiques sécurité, GIF entrelacé et
  WebP alpha sont OK (assertion inventaire actualisée 430→432).
  Les trois autres suites anciennes testées échouent exactement comme la
  base V67 : regex version sans suffixe (molette), symbole du harnais drag
  obsolète, assertions version/cache figées (pixel). Aucun de ces trois
  échecs n’est nouveau ; suite par défaut complète non déclarée verte.
- Aucun fichier privé ou image protégée utilisé. Aucun benchmark sur
  Haswell dans ce lot. Les formats suivants du plan (GGA/GGS/VRS, PDT,
  RC8, TLG) restent à réaliser et tester séparément.

## Documentation

README historique de 2059 lignes remplacé par un guide actuel de 161
lignes ; historique conservé sous docs, rapports existants inchangés,
index et feuille de route VN ajoutés. Les 432 extensions de la table
ne sont pas un nombre de décodeurs. Les états du code et des binaires,
les limites de version et de cache sont explicités.
