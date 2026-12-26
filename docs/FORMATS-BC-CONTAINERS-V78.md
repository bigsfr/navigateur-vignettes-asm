# V78 — conteneurs de textures et mipmaps BC (premier lot)

- KTX1, KTX2, PVR v3 : BC1 avec alpha 1 bit, BC2/DXT3, BC3/DXT5,
  BC7 tous modes (linéaire et sRGB), 2D une seule image/face/surface.
- KTX1 et KTX2 : RGBA8/BGRA8 linéaire et sRGB. PVR v3 :
  RGBA8/BGRA8 linéaire et sRGB avec mipmaps. Sémantique alpha droit ;
  octets sRGB conservés (aucune conversion de profil).
- Validation intégrale de la structure et des longueurs de tous niveaux,
  puis sélection selon le ratio et la taille décrits dans
  [FORMATS-KTX-MIPS-V78.md](FORMATS-KTX-MIPS-V78.md).
- KTX2 : index logique vérifié, plus petit niveau en premier dans le
  fichier, DFD canonique vérifié, alignement, champs de coordonnées,
  types/offsets et valeurs des échantillons, remplissage nul.
- PVR : ordre des mipmaps du plus grand au plus petit. Flags et
  métadonnées non pris en charge refusés.
- Hors périmètre : orientation/swizzle/métadonnées explicites, cubemaps,
  volumes, arrays, supercompression, Basis, BC6H, ASTC général,
  alpha prémultiplié, PVR autres formats. BC7 mode réservé refusé.

Références : [Khronos KTX1](https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html),
[Khronos KTX2](https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html),
[Imagination PVR](https://docs.imgtec.com/specifications/pvr-file-format-specification/html/topics/pvr-header-format.html).
Tests indépendants : tests/texture78/mips.py + texture_bc.py. Pillow
décode les blocs BC de référence via DDS, et jamais dans le programme
NASM. 92 cas bruts (dimensions, sélection, capacité, pixels), 176
bitmaps exactes au PNG de référence à froid et à chaud, 114 refus
avec pages de garde (troncatures, descripteurs, offsets, tailles).

Extensions ultérieures : [BC4/5 signés/non signés](FORMATS-RGTC-V78.md), [métadonnées et orientation 2D](FORMATS-KTX-METADATA-V78.md). Chaque niveau fourni est validé structurellement ; seuls les pixels du niveau sélectionné sont décompressés et vérifiés.
