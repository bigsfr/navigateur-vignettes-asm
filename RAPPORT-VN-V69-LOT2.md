# V69-VN — cinq familles supplémentaires

Base : candidat QNT/PMS `aace25e9e4fb5edbf6a5d8b4c2d9b6b3575fe269`,
arbre `cecbda49987b73e5444ab7f398d2be2badf24e6a`, basé sur V67 main
`288acbe704146c189003587fb0c9159dcf298d92`. Aucun mélange V68.
Candidat cloud, aucun accès PC ni publication.

## Périmètre exact

- GGA : extension .gga exacte, x/y non négatifs, largeur/hauteur vérifiées,
  taille décompressée 3×W×H exacte. LZSS anneau 4096 rempli à zéro,
  écriture initiale 0xfee et flags LSB. Image BGR24 autonome.
- GGS : extension .ggs, en-tête géométrique strict, trois canaux RLE,
  littéraux, références offset 8/16 bits, sauts 8/16 bits sur positions
  alignées au canal (multiples de 3 octets). Les trous documentés sont
  initialisés à zéro ; un saut qui change de canal est refusé pour ne
  pas produire une image ambiguë.
- VRS/DO : extension .vrs et quatre octets DO NUL NUL ; palette B/R/G,
  littéraux et RLE courts/étendus, distances LZ. Extension .do non
  ajoutée sans preuve de son usage comme nom de fichier autonome.
- PDT10 : magic PDT10, pixels BGR24, flags MSB, références par pixel ;
  alpha facultatif décodé depuis son offset par références octets.
- PDT11 : palette BGRX (X ignoré), 16 distances, références indexées,
  préfixe hors historique implicitement zéro selon la référence.
  Variante avec alpha **refusée** (référence publique ambiguë).
  Les références débordant la dernière position sont refusées au lieu
  de tronquer silencieusement le paquet.
- RC8 : signature exacte 98 5A 92 9A + 8_00, palette RGB, 16 vecteurs
  spatiaux et longueurs étendues. Autres signatures Majiro (RCT etc.)
  refusées. Aucune variante chiffrée.

Chaque nouveau codec est exclusivement NASM x64 avec sortie BGRA droite.
Extension stricte avant interprétation des GGA/GGS sans magic, aucune
lecture d'une ressource voisine. Limites 16 Mpx et budgets existants,
troncature/reliquat refusés, pas de sortie partielle. Le cache normal
v57 et JXDC restent inchangés : cinq extensions absentes auparavant,
aucun ancien placeholder persistant. Les nouveaux formats opaques
produisent alpha 255 ; PDT10 alpha est sémantique et damier V67.

## Tests

- 51 fixtures exactes BGRA, six géométries, mélange de littéraux,
  copies et répétitions GGA (anneau/overlap), GGS (tous contrôles),
  VRS court/étendu, PDT10 RGB/alpha, PDT11 opaque et trou initial,
  RC8 tous les 16 vecteurs et longue copie, extension majuscule
  et minuscule. Refus capacité de sortie/travail, budget, extension
  inconnue, reliquat ; refus PDT11 alpha et non-RC8.
- 2 297 troncatures/mutations avec pages garde, sans crash.
- Régression QNT/PMS : 119 fixtures exactes, 985 troncatures/mutations,
  18 comparaisons inflate exactes, 9 refus stricts trailer.
- Sécurité : 88 contrôles, 437 extensions uniques sans conflit avec
  les 104 extensions bloquées.
- La chaîne réelle DecodeThumb est exercée sous Linux avec shims
  Win32 sur les cinq nouvelles extensions, aux trois tailles 64/160/256.
  45 parcours réels (15 fichiers × 3 tailles), cache froid/chaud et
  damier exacts ; à 160×160 BGRA brut comparé pixel par pixel à l'attendu.
  Assemblage COFF Win64 OK, avertissements historiques identiques.
- Aucun corpus de jeu réel, aucune comparaison Windows/GDI réelle,
  aucun binaire EXE lié, pas de mesure sur Haswell dans ce lot.

Sources techniques publiques (faits de format, pas de bibliothèque liée) :
[GGA](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageGGA.cs),
[GGS](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageGGS.cs),
[VRS](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageVRS.cs),
[LZSS](https://github.com/morkt/GARbro/blob/master/ArcFormats/LzssStream.cs),
[PDT](https://github.com/morkt/GARbro/blob/master/ArcFormats/RealLive/ImagePDT.cs),
[palette](https://github.com/morkt/GARbro/blob/master/GameRes/Image.cs),
[RC8](https://github.com/morkt/GARbro/blob/master/ArcFormats/Majiro/ImageRC8.cs).
GARbro : morkt, MIT. Tests synthétiques originaux construits à partir des
pixels attendus, sans données de jeux. TLG5/6, HG2/3, etc. restent
à implémenter dans les lots suivants.
