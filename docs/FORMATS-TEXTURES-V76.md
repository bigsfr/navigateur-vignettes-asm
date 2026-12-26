# Vignettes de textures et ICNS : couverture du candidat

| Entrée | Lecture effective | Limites |
|---|---|---|
| KTX 1 | RGBA8 et BGRA8, quatre octets par pixel, alpha droit | Little-endian, 2D, une face, un niveau, sans métadonnées ni compression. |
| KTX 2 | VK_FORMAT_R8G8B8A8_UNORM (37) et B8G8R8A8_UNORM (44), DFD RGBSDA canonique vérifié | 2D, une face, un niveau, sans supercompression, sans métadonnées, DFD à l’octet 104 et pixels à 196. Un autre agencement valide reste non pris en charge. |
| PVR v3 | Canaux rgba ou bgra, UNORM 8 bits par canal | 2D, une surface, une face, un niveau. Sans métadonnées, alpha prémultiplié, PVRTC ni compression. Valeurs linéaires/sRGB conservées sans transformation. |
| ICNS | Sélection de la plus petite représentation PNG de taille au moins égale à la vignette ; sinon la plus grande disponible | Tailles et types connus de 16 à 1024 px, PNG réellement décodé par le moteur natif. Pas de JPEG 2000, masques/RLE classiques, ni exceptions aux tailles canoniques. |
| ASTC brut | **Seulement** images entièrement constituées de blocs LDR de couleur constante, quatre canaux 8 bits répliqués dans UNORM16, extent 2D illimité. Les 14 empreintes 2D sont possibles. | Un seul bloc ASTC ordinaire, HDR, extent différent ou composante non répliquée fait refuser l’image entière. Ce n’est pas un décodeur général ASTC. |
| DDS DX10 | Correction du mapping DXGI : 87/91 = BGRA avec alpha ; 88/93 = BGRX opaque. L’octet X n’est jamais traité comme un alpha. | 92 (typeless) refusé ; pour 87/91, damier seulement si le fichier indique un alpha droit. Pas de BC6H/BC7 supplémentaire. |

**Restent à implémenter :** KTX compressé, Basis/ETC1S et UASTC, PVR/PVRTC, ASTC général et HDR, autres variantes ICNS et DDS, SVGZ/SVG supplémentaires. Pas de bibliothèque de décodage ajoutée à l’application.

Valeurs de pixels en sortie : BGRA droit ; damier uniquement à l’affichage. Les tests comparent chaque octet aux données RGBA construites indépendamment sous Python/Pillow, et comparent les vignettes du vrai chemin DecodeThumb et du cache au PNG de référence avec les mêmes pixels. Le harnais d’intégration simule Win32 dans le cloud ; il ne remplace pas un essai graphique sur Windows.

Exécuter depuis la racine : `python3 tests/modern_texture/check.py` (NASM, gcc/cc, Python 3, Pillow, Linux x86-64 AVX2). Les données synthétiques sont générées par le test, pas de fichier commercial ni personnel. Aucun code de décodeur externe copié.

Références : [Khronos KTX 1](https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html), [Khronos KTX 2](https://registry.khronos.org/KTX/specs/2.0/ktxspec.v2.html), [Imagination PVR v3](https://docs.imgtec.com/specifications/pvr-file-format-specification/html/topics/pvr-header-format.html), [Microsoft DXGI_FORMAT](https://learn.microsoft.com/en-us/windows/win32/api/dxgiformat/ne-dxgiformat-dxgi_format), [format de fichier ASTC, Arm](https://github.com/ARM-software/astc-encoder/blob/main/Docs/FileFormat.md).
