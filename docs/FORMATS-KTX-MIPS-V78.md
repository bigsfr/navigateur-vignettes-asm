# KTX / KTX2 : mipmaps RGBA8 et BGRA8 (premier lot)

Base : archive exacte Navigateur-Vignettes-V77-Tests-Candidat.zip,
SHA-256 f5c62a3937ecf8633b2c76bc5454ea802a0fc276ee9fa052ef0fea475c5fe252.

- KTX1 little-endian, RGBA8 ou BGRA8, type GL_UNSIGNED_BYTE, 2D
  non-array, une face, sans métadonnées. Vérification des dimensions,
  du nombre maximal de niveaux, de chaque imageSize et de la fin de fichier.
- KTX2 UNORM R8G8B8A8 ou B8G8R8A8, DFD RGBSDA canonique et droit, 2D,
  non-array, une face, ni KVD ni supercompression. Validation de chaque
  entrée d'index (offset 64 bits, byteLength, uncompressedByteLength),
  ordre des niveaux logique du plus grand au plus petit et disposition
  physique inverse, alignement, absence de trous et chevauchements.
- Le niveau zéro seul est accepté si count=0 (cas non compressé).
  Les pyramides partielles légales sont acceptées.
- Sélection : utiliser le plus petit niveau fourni dont le plus grand
  axe est au moins égal à la taille demandée et qui conserve exactement
  le ratio d'origine. Si aucun niveau inférieur ne satisfait ces conditions,
  décoder le niveau zéro. Les dimensions d'origine restent accessibles
  au vrai chemin DecodeThumb à froid ; la structure historique du cache
  ne stocke pas la taille d'origine et n'est pas modifiée.
- Pixels BGRA droits. La transparence conserve le damier d'affichage.
  L'orientation et le swizzle explicites, les textures compressées,
  cubemaps/arrays et autres DFD restent hors de ce premier lot.

Références : [Khronos KTX1](https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html),
[Khronos KTX2](https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html).
Tests indépendants : tests/texture78/mips.py (Python 3, Pillow, NASM, cc).
32 cas de sélection/dimensions/pixels BGRA/capacité, 56 bitmaps froids
et leur relecture du cache exactes au PNG de référence, 71 entrées
malformées refusées avec pages de garde (y compris index 64 bits,
longueurs incorrectes, chevauchement, compte impossible, troncatures).
COFF Win64 assemblé ; pas d'essai Windows physique.

Extensions ultérieures de la même série : [conteneurs BC](FORMATS-BC-CONTAINERS-V78.md), [RGTC](FORMATS-RGTC-V78.md), [métadonnées et orientation](FORMATS-KTX-METADATA-V78.md). Les restrictions du premier lot ne s’appliquent qu’à cette étape historique.
