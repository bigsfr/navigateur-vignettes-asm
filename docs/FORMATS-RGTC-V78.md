# DDS BC4/BC5 signés (SNORM)

- DDS DX10 (DXGI 81, 84) et legacy BC4S, BC5S : 2D simple, une
  texture. Les volumes, cubemaps et arrays sont refusés pour ces variantes.
- Chaque bloc de 4×4 est décodé en NASM x64. Le code -128 est remappé
  à -127 avant l'interpolation, conformément à la plage normalisée ;
  le cas (-127,-128) possède une comparaison dépendante de
  l'implémentation dans la spécification RGTC, politique choisie ici
  explicitement. Les valeurs sont converties de [-1,+1] à [0,255]
  par arrondi au plus proche. BC4 : gris ; BC5 : R/G, bleu nul.
  Pas de reconstruction de normale ; aperçu de canaux bruts.
- Opaque. Aucun changement de comportement des BC4/5 unsigned ni de
  l'alpha BC3.

Référence : [Khronos RGTC](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_texture_compression_rgtc.txt).
Tests : tests/texture78/bc4_signed_palette.py vérifie exactement
524 288 valeurs sur les 65 536 couples possibles d'extrémités.
tests/texture78/bc7_dds.py : 56 cas DDS (40 BC7 + 16 BC4/5 SNORM),
capacité, pixels, et 96 bitmaps froid/chaud exactes au PNG de
référence, 47 refus protégés par pages de garde (25 BC7 + 22 RGTC).

## KTX1, KTX2, PVR v3

Les mêmes blocs BC4/BC5 non signés et signés sont maintenant acceptés
dans les conteneurs 2D simples sans supercompression. Les métadonnées KTX reconnues sont décrites dans [FORMATS-KTX-METADATA-V78.md](FORMATS-KTX-METADATA-V78.md) ; PVR demeure sans métadonnées.
KTX1 : GL_RED_RGTC1/GL_RG_RGTC2 et variantes signées, base RED/RG.
KTX2 : formats Vulkan 139, 140, 141, 142, DFD BC4/5 canonique avec
qualificateur et bornes signés ou non. PVR v3 : formats 12/13,
type de canal 0 ou 1, linéaire uniquement. Toutes les tailles de mip
sont validées avant de sélectionner le niveau d'aperçu.

Références : [Khronos DFD](https://github.com/KhronosGroup/dfdutils),
[Imagination PVR](https://docs.imgtec.com/specifications/pvr-file-format-specification/html/topics/pvr-header-format.html).
Génération indépendante de blocs et de conteneurs avec oracle rationnel :
24 nouvelles images (2 géométries dont bords partiels, 3 conteneurs,
4 variantes). La suite entière tests/texture78/mips.py : 116 cas
bruts/capacité, 224 bitmaps froid/chaud exactes, 162 refus gardés.
