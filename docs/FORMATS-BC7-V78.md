# DDS BC7 natif, lot V78 : les huit modes

DX10 DXGI_FORMAT_BC7_UNORM (98) et BC7_UNORM_SRGB (99), texture 2D
unique, pas de tableau ni cubemap, premier mip. Décodeur NASM x64
d'origine : tous les modes BC7 0–7, y compris deux et trois sous-zones,
les 64 partitions (16 pour le mode 0), ancres, quatre rotations,
sélecteur d'indices du mode 4, p-bits individuels/partagés et interpolation.
Les tables de partitions et ancres de la spécification normative Khronos
sont encodées en bitmaps d'entiers. Si un bloc porte un mode réservé (8),
aucun résultat n'est présenté pour cette image entière.

Les valeurs sRGB sont conservées en octets, sans profil ou conversion
supplémentaire. Mode d'alpha DDS 1 : alpha droit et damier ; mode 0 :
octets conservés, aucune certification d'alpha droit ; mode 3 : opaque.
Les modes prémultiplié, custom et réservés sont refusés.

Tests indépendants : 1 040 blocs à une sous-zone et 4 352 blocs
partitionnés, exacts au décodeur DDS Pillow, toutes partitions et ancres,
refus du mode réservé. 40 images DDS, blocs mélangés et chacun des huit
modes isolé, dimensions non multiples de quatre, 98/99 et les trois
modes d'alpha : BGRA et capacité exactes ; 64 bitmaps froids et leur
relecture du cache exactes aux PNG de référence (modes d'alpha 1 et 3),
25 entrées invalides refusées, pages de garde. Exécuter tests/texture78/bc7_block.py et bc7_dds.py ; Python 3,
Pillow, NASM, cc. Aucun décodeur tiers utilisé à l'exécution de l'application.

Références : [Microsoft BC7 mode reference](https://learn.microsoft.com/en-us/windows/win32/direct3d11/bc7-format-mode-reference),
[Microsoft BC7 format](https://learn.microsoft.com/en-us/windows/win32/direct3d11/bc7-format),
[Khronos BPTC](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_texture_compression_bptc.txt).
