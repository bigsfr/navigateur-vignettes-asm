# KTX : métadonnées et orientation 2D

KTX1 et KTX2 : acceptation d'un sous-ensemble borné des métadonnées
(en-tête 1 Mio max, 64 Kio max par valeur de provenance). Enregistrements
de taille exacte, clés et valeurs contrôlées, zéro de terminaison des
clés, padding nul, absence de doublons et tri des clés pour KTX2.

- KTXorientation : quatre orientations 2D valides (rd, ru, ld, lu),
  syntaxe KTX1 S=r,T=d etc. ou KTX2 rd etc. Le miroir horizontal
  et/ou vertical est appliqué aux pixels du niveau déjà sélectionné,
  sans allocation supplémentaire. Les dimensions et l'alpha sont conservés.
- KTXwriter et KTXwriterScParams : provenance bornée et ignorée.
- KTXswizzle : identité rgba uniquement.
- Autres clés, orientation non 2D, swizzle non identitaire, KVD non
  conforme et métadonnées PVR : refus. Aucun changement de profil colorimétrique.

Références : [KTX1, metadata](https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html),
[KTX2, key/value et orientation](https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html#_ktxorientation).
Suite indépendante tests/texture78/mips.py : 64 nouveaux cas d'orientation
pour quatre types (RGBA8, BC1, BC7, BC5 SNORM), KTX1/2, géométries
avec mipmaps et bords partiels, quatre orientations. Comparaison exacte
avec retournements Pillow, dimensions et capacité. Suite totale :
180 cas bruts, 352 bitmaps froid/chaud exactes, 182 refus gardés.

## BC1 RGB opaque

KTX1 : GL_COMPRESSED_RGB_S3TC_DXT1_EXT (0x83F0) et sa variante
sRGB (0x8C4C), avec base RGB. KTX2 : Vulkan BC1_RGB_UNORM_BLOCK
(131), BC1_RGB_SRGB_BLOCK (132) et DFD BC1A canal couleur seul.
Le mode trois couleurs de BC1 reste celui de S3TC ; l'indice 3 est
noir opaque, par opposition à BC1 RGBA (transparent). Alpha des
textures BC1 RGBA, DDS et PVR inchangé. Pas de modification des
politiques BC4/5.

Référence : [Khronos S3TC](https://registry.khronos.org/OpenGL/extensions/EXT/EXT_texture_compression_s3tc.txt).

Suite finale : 8 nouveaux cas BC1 RGB (deux géométries, deux
conteneurs, linéaire et sRGB), premier bloc avec index 3 noir opaque
explicitement vérifié. Référence Pillow DDS BC1 + alpha forcé à 255.
300 métadonnées malformées générées de façon déterministe (longueurs
hors bornes ou clés inconnues) et deux descripteurs incohérents.
Total : 188 cas bruts/capacité, 368 bitmaps DecodeThumb froid/chaud
pixel-exacts et 484 refus sous pages de garde. Les tests utilisent
Python/Pillow/cc uniquement pour la référence indépendante ; le
programme reste en NASM x64 sans bibliothèque de décodage ajoutée.
