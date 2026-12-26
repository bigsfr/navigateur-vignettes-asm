# V82 — mesures natives par format (V81 exacte, cloud uniquement)

- Source : V81 testée PC, archive SHA-256 `9f2bb014dfbec3ea04f3f4749a76cbdffdceb4519781c8083496c400e4862953` ; manifeste intégral vérifié.
- CPU de mesure : AMD EPYC 9V74 80-Core Processor (CPU logique 0 fixé si disponible), Linux 6.18.64, NASM NASM version 2.16.01. **Ce n'est pas le i5-12400F/Windows de Jérôme.**
- Banc réel : `TestDecode → DecodeThumb → CacheLoad/DecodeNativeAll`, compteurs de `profile.inc` existants, mêmes routines NASM que le programme. Shims Win32 POSIX ; GDI = allocation/copie simulées, pas de fenêtre ni peinture Windows.
- Images entièrement synthétiques, SHA et paramètres dans manifest.json. Cinq répétitions, ordre mélangé à graine fixe, même CPU logique. Les entrées ont des chemins uniques pour le cache applicatif vide ; OS volontairement préchauffé en lisant la source avant chaque miss. **Pas de disque physique froid ni de baisse contrôlée du pagecache.** Deuxième appel = hit applicatif, avec memcmp exact des BGRA et dimensions.
- Temps wall autour de DecodeThumb, CPU du thread, compteurs internes en µs. Lecture native inclut lecture/préparation source lorsque mesurée ; lecture syscalls seule mesurée séparément. Résiduel decode+dispatch = temps natif moins lecture, resize externe et GDI simulé ; il inclut allocations, retries et resize interne (p.ex. PNG streaming). À chaud lookup inclut lecture cache et reconstruction ; les champs internes ne s’additionnent pas avec lookup. Les médianes de phases indépendantes ne s’additionnent pas forcément à la médiane totale. TestStore synchrone mesuré hors DecodeThumb, pas le writer async de production.
- Les mesures sont celles d’une seule voie, avec instrumentation active ; aucune extrapolation CPU Windows, GPU, disques USB, concurrence, FPS ou temps affichage.

## Résultat global : 78 cas, 72 acceptés
750 échantillons enregistrés, dont 720 résultats acceptés avec cache froid/chaud vérifié. Chaque cas est une combinaison format/variante, géométrie et cible.
Médiane des 72 médianes (non pondérée) : froid 3.651 ms ; chaud 28.543 µs, extrêmes des médianes chaudes 19.3–91.0 µs.

### Les dix variantes les plus lentes à froid

| Fichier synthétique | Cible | Froid (ms) | Résiduel (ms) | Lecture (ms) | Resize ext. (ms) | Chaud (µs) |
|---|---:|---:|---:|---:|---:|---:|
| 1920x1080-lossy.webp | 160 | 245.611 | 245.317 | 0.038 | 0.154 | 27.6 |
| 3840x2160.webp | 160 | 150.154 | 149.926 | 0.005 | 0.208 | 25.8 |
| 1920x1080-lzw.tif | 160 | 92.014 | 91.501 | 0.455 | 0.149 | 20.0 |
| 1920x1080-bc7.dds | 160 | 66.259 | 65.673 | 0.269 | 0.248 | 41.4 |
| 1920x1080-bc7.ktx2 | 160 | 65.899 | 65.362 | 0.268 | 0.259 | 38.8 |
| 1920x1080.ppm | 160 | 64.693 | 53.216 | 3.055 | 0.163 | 28.2 |
| 3840x2160-alpha.png | 160 | 43.709 | 43.651 | 0.032 | 0.005 | 27.9 |
| 1920x1080.webp | 160 | 37.933 | 37.807 | 0.003 | 0.106 | 29.3 |
| 3840x2160.jpg | 160 | 34.856 | 34.473 | 0.293 | 0.038 | 20.6 |
| 1920x1080-raw.tif | 160 | 30.921 | 29.735 | 1.012 | 0.143 | 25.2 |

### Tous les cas (tri par fichier)

| Variante | Cible | Froid ms | Chaud µs | CPU froid ms | Min–max froid ms | Lookup µs | Lecture µs | Décodage résiduel µs | Resize µs |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1920x1080-BGRA.ktx | 160 | 4.197 | 28.9 | 4.198 | 2.749–4.549 | 7 | 1144 | 2205 | 297 |
| 1920x1080-BGRA.ktx2 | 160 | 4.415 | 38.8 | 4.405 | 4.041–4.465 | 8 | 1154 | 2904 | 327 |
| 1920x1080-BGRA.pvr | 160 | 4.415 | 37.3 | 4.417 | 3.517–4.631 | 7 | 1113 | 2932 | 349 |
| 1920x1080-RGBA.ktx | 160 | 3.193 | 37.6 | 3.194 | 2.791–3.437 | 7 | 1131 | 1699 | 345 |
| 1920x1080-RGBA.ktx2 | 160 | 3.222 | 38.8 | 3.225 | 2.998–3.323 | 9 | 1156 | 1656 | 332 |
| 1920x1080-RGBA.pvr | 160 | 3.237 | 41.4 | 3.239 | 2.825–3.349 | 7 | 1172 | 1704 | 325 |
| 1920x1080-alpha.png | 160 | 13.042 | 40.7 | 13.044 | 12.188–13.499 | 5 | 13 | 13000 | 5 |
| 1920x1080-bc1.dds | 160 | 16.441 | 22.9 | 16.443 | 11.381–17.205 | 7 | 147 | 16188 | 131 |
| 1920x1080-bc3.dds | 160 | 21.325 | 25.0 | 21.255 | 15.104–40.161 | 6 | 274 | 20923 | 145 |
| 1920x1080-bc7.dds | 160 | 66.259 | 41.4 | 66.198 | 57.886–68.317 | 7 | 269 | 65673 | 248 |
| 1920x1080-bc7.ktx2 | 160 | 65.899 | 38.8 | 65.839 | 49.963–66.544 | 7 | 268 | 65362 | 259 |
| 1920x1080-complex.svg | 160 | 3.792 | 39.8 | 3.793 | 3.754–7.713 | 6 | 11 | 3754 | 4 |
| 1920x1080-lossy.webp | 160 | 245.611 | 27.6 | 233.086 | 190.318–252.944 | 6 | 38 | 245317 | 154 |
| 1920x1080-lzw.tif | 160 | 92.014 | 20.0 | 91.925 | 66.738–99.995 | 6 | 455 | 91501 | 149 |
| 1920x1080-progressive.jpg | 160 | 1.502 | 19.3 | 1.503 | 1.439–2.460 | 4 | 46 | 1408 | 35 |
| 1920x1080-raw.tif | 160 | 30.921 | 25.2 | 30.851 | 19.319–36.433 | 8 | 1012 | 29735 | 143 |
| 1920x1080.bmp | 160 | 0.877 | 26.0 | 0.879 | 0.671–1.085 | 7 | 665 | 115 | 3 |
| 1920x1080.gif | 160 | 21.283 | 21.2 | 21.136 | 15.958–21.487 | 7 | 30 | 20949 | 125 |
| 1920x1080.jp2 | 160 | 14.630 | 26.5 | 14.605 | 12.847–16.715 | 5 | 51 | 14463 | 15 |
| 1920x1080.jpg | 160 | 9.756 | 24.8 | 9.758 | 8.711–12.220 | 7 | 72 | 9601 | 60 |
| 1920x1080.png | 160 | 5.800 | 25.8 | 5.735 | 5.536–6.759 | 4 | 7 | 5773 | 4 |
| 1920x1080.ppm | 160 | 64.693 | 28.2 | 64.605 | 54.319–67.983 | 10 | 3055 | 53216 | 163 |
| 1920x1080.svg | 160 | 0.569 | 23.1 | 0.569 | 0.319–0.576 | 6 | 4 | 549 | 2 |
| 1920x1080.svgz | 160 | 0.523 | 22.8 | 0.524 | 0.337–0.590 | 5 | 4 | 502 | 4 |
| 1920x1080.tga | 160 | 23.558 | 41.8 | 23.497 | 16.014–33.431 | 7 | 894 | 18524 | 321 |
| 1920x1080.webp | 160 | 37.933 | 29.3 | 37.873 | 25.727–38.430 | 4 | 3 | 37807 | 106 |
| 2048x1024-base-BGRA.ktx2 | 160 | 4.413 | 37.5 | 4.414 | 3.136–4.602 | 6 | 1154 | 2957 | 310 |
| 2048x1024-base-BGRA.ktx2 | 256 | 4.941 | 84.7 | 4.944 | 3.970–9.874 | 9 | 1223 | 2934 | 736 |
| 2048x1024-base-RGBA.ktx2 | 160 | 2.906 | 24.8 | 2.909 | 2.478–3.274 | 6 | 984 | 1716 | 210 |
| 2048x1024-base-RGBA.ktx2 | 256 | 3.673 | 76.5 | 3.609 | 2.780–3.755 | 6 | 1159 | 1649 | 732 |
| 2048x1024-mips-BGRA.ktx2 | 160 | 1.998 | 37.0 | 2.000 | 1.982–4.030 | 8 | 1624 | 58 | 273 |
| 2048x1024-mips-BGRA.ktx2 | 256 | 1.744 | 75.8 | 1.715 | 1.331–1.802 | 9 | 1622 | 56 | 10 |
| 2048x1024-mips-RGBA.ktx2 | 160 | 1.997 | 39.1 | 1.999 | 1.691–3.453 | 9 | 1652 | 31 | 168 |
| 2048x1024-mips-RGBA.ktx2 | 256 | 1.643 | 78.7 | 1.644 | 1.325–1.705 | 7 | 1542 | 38 | 10 |
| 320x200-BGRA.ktx | 160 | 0.540 | 43.6 | 0.541 | 0.396–0.589 | 5 | 38 | 98 | 359 |
| 320x200-BGRA.ktx2 | 160 | 0.528 | 39.2 | 0.530 | 0.328–0.597 | 5 | 42 | 96 | 365 |
| 320x200-RGBA.ktx | 160 | 0.490 | 41.7 | 0.491 | 0.295–0.531 | 6 | 35 | 61 | 369 |
| 320x200-RGBA.ktx2 | 160 | 0.474 | 40.9 | 0.476 | 0.307–2.428 | 5 | 43 | 60 | 340 |
| 320x200-alpha.png | 160 | 0.872 | 40.3 | 0.873 | 0.653–0.887 | 5 | 4 | 837 | 4 |
| 320x200-bc1.dds | 160 | 0.776 | 19.8 | 0.777 | 0.481–0.902 | 4 | 5 | 716 | 67 |
| 320x200-bc3.dds | 160 | 1.302 | 27.1 | 1.303 | 0.870–2.544 | 6 | 13 | 1208 | 68 |
| 320x200-bc7.dds | 160 | 2.885 | 40.2 | 2.887 | 1.757–2.926 | 6 | 11 | 2649 | 208 |
| 320x200-bc7.ktx2 | 160 | 2.340 | 40.6 | 2.341 | 2.173–16.809 | 5 | 13 | 2070 | 229 |
| 320x200-lossy.webp | 160 | 8.520 | 28.1 | 8.521 | 5.235–8.752 | 5 | 5 | 8422 | 81 |
| 320x200-lzw.tif | 160 | 3.629 | 24.5 | 3.632 | 2.398–3.970 | 5 | 27 | 3511 | 68 |
| 320x200-progressive.jpg | 160 | 0.834 | 26.5 | 0.835 | 0.538–0.871 | 5 | 4 | 813 | 4 |
| 320x200-raw.tif | 160 | 0.983 | 23.1 | 0.984 | 0.577–1.068 | 6 | 24 | 842 | 67 |
| 320x200.bmp | 160 | 0.133 | 25.0 | 0.133 | 0.091–0.149 | 5 | 19 | 94 | 3 |
| 320x200.gif | 160 | 0.874 | 24.6 | 0.875 | 0.624–0.977 | 5 | 5 | 781 | 78 |
| 320x200.jp2 | 160 | 19.490 | 28.9 | 19.478 | 15.024–19.901 | 4 | 3 | 19468 | 4 |
| 320x200.jpg | 160 | 0.552 | 25.6 | 0.553 | 0.526–0.556 | 7 | 5 | 532 | 4 |
| 320x200.png | 160 | 0.625 | 27.2 | 0.626 | 0.598–0.711 | 5 | 4 | 607 | 4 |
| 320x200.ppm | 160 | 1.732 | 25.3 | 1.733 | 1.305–2.817 | 6 | 50 | 1611 | 68 |
| 320x200.svg | 160 | 0.635 | 25.8 | 0.636 | 0.410–0.707 | 6 | 4 | 613 | 3 |
| 320x200.svgz | 160 | 0.643 | 24.9 | 0.644 | 0.359–0.667 | 5 | 3 | 627 | 3 |
| 320x200.tga | 160 | 0.788 | 28.9 | 0.789 | 0.506–1.470 | 5 | 16 | 374 | 336 |
| 320x200.webp | 160 | 1.360 | 27.4 | 1.361 | 1.335–1.394 | 6 | 4 | 1268 | 76 |
| 3840x2160-BGRA.ktx | 160 | 16.287 | 39.2 | 16.289 | 11.398–16.810 | 10 | 4533 | 11427 | 396 |
| 3840x2160-BGRA.ktx | 256 | 16.991 | 86.2 | 16.994 | 14.365–60.605 | 12 | 4746 | 11449 | 922 |
| 3840x2160-BGRA.ktx2 | 160 | 16.735 | 42.1 | 16.686 | 10.579–16.815 | 10 | 4663 | 11609 | 403 |
| 3840x2160-BGRA.pvr | 160 | 16.973 | 40.8 | 16.975 | 16.764–20.603 | 13 | 4808 | 11707 | 401 |
| 3840x2160-RGBA.ktx | 160 | 11.764 | 43.4 | 11.767 | 11.485–35.355 | 8 | 4634 | 6721 | 400 |
| 3840x2160-RGBA.ktx | 256 | 12.274 | 91.0 | 11.971 | 12.028–64.840 | 9 | 4628 | 6634 | 894 |
| 3840x2160-RGBA.ktx2 | 160 | 12.062 | 43.8 | 11.998 | 10.765–22.755 | 9 | 4501 | 6756 | 409 |
| 3840x2160-RGBA.pvr | 160 | 11.678 | 42.2 | 11.632 | 9.834–12.691 | 8 | 4633 | 6621 | 396 |
| 3840x2160-alpha.png | 160 | 43.709 | 27.9 | 43.632 | 40.152–48.343 | 4 | 32 | 43651 | 5 |
| 3840x2160.bmp | 160 | 0.753 | 25.2 | 0.754 | 0.616–3.403 | 12 | 546 | 149 | 4 |
| 3840x2160.jpg | 160 | 34.856 | 20.6 | 34.801 | 26.772–42.199 | 6 | 293 | 34473 | 38 |
| 3840x2160.png | 160 | 13.450 | 24.4 | 13.452 | 11.729–13.746 | 5 | 8 | 13427 | 4 |
| 3840x2160.svg | 160 | 0.566 | 24.3 | 0.567 | 0.332–0.580 | 6 | 4 | 549 | 3 |
| 3840x2160.svgz | 160 | 0.358 | 19.3 | 0.359 | 0.324–0.538 | 4 | 2 | 344 | 2 |
| 3840x2160.webp | 160 | 150.154 | 25.8 | 149.909 | 135.256–189.184 | 5 | 5 | 149926 | 208 |

### Refus explicites (aucun temps de décodage fictif)

| Variante | Nombre refusés | Raison | Détail |
|---|---:|---:|---:|
| 1920x1080-m0.jxl | 5 | 7 | 21319 |
| 1920x1080-m1.jxl | 5 | 3 | 7495 |
| 1920x1080.avif | 5 | 7 | 584 |
| 320x200-m0.jxl | 5 | 7 | 4935 |
| 320x200-m1.jxl | 5 | 3 | 7495 |
| 320x200.avif | 5 | 7 | 584 |

Ces refus ne prouvent pas que le format entier est non supporté : ils ne concernent que les encodages synthétiques précis de ce banc.

## Priorités de performance

1. WEBP lossy/lossless, TIFF LZW, PPM et BC7 1080p : résiduel natif dominant, cache chaud déjà rapide. Profiler précisément les kernels internes avant changement de qualité ; privilégier les chemins de vignette qui évitent le décodage complet.
2. PNG RGBA 4K : le streaming alpha est plus coûteux que RGB, alors que le resize externe est très faible ; inspecter conversion alpha et filtre/decompression, pas seulement MakeThumb.
3. DDS/KTX BC7 : coût de calcul du décodage par bloc ; un parcours direct des blocs réellement nécessaires à la vignette mérite un prototype distinct, mais seulement avec oracle pixel exact, alpha et bords partiels.
4. KTX/PVR non compressés : copie/conversion de tous les pixels source dominante sur le fichier 4K sans mip. AVX2 de copie/permute est un candidat indépendant. Les mipmaps existantes réduisent déjà le travail de décodage, mais le lecteur actuel charge le fichier complet. Lire uniquement l’en-tête/index/niveau sélectionné nécessiterait de conserver les contrôles de structure et la politique de cache ; ne pas le faire sans tests de fichier modifié/tronqué et offsets.
5. Resize externe : généralement faible sur les variantes coûteuses de ce banc ; ne pas le prioriser sans mesure sur le PC. Les routes BMP rapides illustrent une lecture/décodage ciblés plutôt que le rendu intégral.

## Complément JXL, AVIF et HEIF/JPEG
Encodages simples supplémentaires, même binaire V81 et méthode, cinq répétitions; refus conservés.

| Variante | Acceptés | Froid ms | Chaud µs | Route ou raison/détail |
|---|---:|---:|---:|---|
| 1920x1080-paired.heif | 5 | 9.717 | 25.0 | H |
| 1920x1080-paired.jpg | 5 | 9.684 | 26.2 | J |
| 320x200-flat-mod0.jxl | 0 | — | — | 7/4935 |
| 320x200-flat-mod1.jxl | 0 | — | — | 3/7495 |
| 320x200-grad-mod0.jxl | 0 | — | — | 7/4935 |
| 320x200-grad-mod1.jxl | 0 | — | — | 3/7495 |
| 320x200-paired.heif | 5 | 0.576 | 24.5 | H |
| 320x200-paired.jpg | 5 | 0.553 | 23.4 | J |
| 320x200-yuv420p.avif | 5 | 39.928 | 30.6 | A |
| 320x200-yuv444p.avif | 5 | 76.648 | 29.0 | A |
| 3840x2160-flat-mod0.jxl | 5 | 67.875 | 30.5 | L |
| 3840x2160-grad-mod0.jxl | 5 | 73.447 | 30.5 | L |
| 640x480-yuv420p.avif | 5 | 175.330 | 34.0 | A |
| 640x480-yuv444p.avif | 5 | 329.546 | 29.2 | A |
| 64x48-flat-mod0.jxl | 0 | — | — | 7/4935 |
| 64x48-flat-mod1.jxl | 0 | — | — | 3/7495 |
| 64x48-grad-mod0.jxl | 0 | — | — | 7/4935 |
| 64x48-grad-mod1.jxl | 0 | — | — | 3/7495 |
| 64x48-yuv420p.avif | 5 | 2.108 | 22.1 | A |
| 64x48-yuv444p.avif | 5 | 4.068 | 22.6 | A |

Total V81, banc principal + complément : 98 cas distincts, 84 acceptés à chaque passage, 910 échantillons, dont 840 résultats acceptés avec cache froid/chaud vérifié.
JXL : deux images 4K VarDCT simples empruntent la route L, puis hit D (cache DC réduit) ; aucune assimilation à un décodeur JXL général. Les huit encodages JXL plus petits de ce complément sont refusés. AVIF : les six encodages libaom still-picture fonctionnent ; les deux encodages Pillow du banc principal ne passent pas. La variante AVIF 4:4:4 640×480 est la plus coûteuse du complément, résiduel dominant. Ne pas généraliser à toutes les images AVIF.
HEIF : item JPEG primaire uniquement ; les deux paires HEIF et JPEG ont exactement la même empreinte BGRA, et les temps proches. Aucune affirmation HEVC/HEIC général.

## Comparaison isolée A/B/B/A : copie RGBA/BGRA AVX2

A = V81 scalaire ; B = candidat copie/permute de 8 pixels AVX2, reste inchangé. Même jeu de textures, même CPU logique, sept répétitions par exécution, deux exécutions par version, ordre A/B/B/A. 14 mesures par cas et version. Empreintes FNV64 des pixels identiques entre versions dans les 26 cas, memcmp cache froid/chaud à chaque passage. Le gain publié concerne ce jeu synthétique sur le cloud, pas un gain universel.
Moyenne géométrique des ratios des médianes froides, non pondérée : 1.896× ; 4K base seule : 2.122×. Extrêmes des ratios par cas : 1.092–2.770×. Les ratios <1 représentent un ralentissement. Voir min/max et toutes les mesures brutes pour évaluer la variance.

| Texture | Cible | A froid ms | B froid ms | Ratio A/B | A résiduel µs | B résiduel µs |
|---|---:|---:|---:|---:|---:|---:|
| 1920x1080-BGRA.ktx | 160 | 4.414 | 1.721 | 2.565 | 2899.0 | 464.0 |
| 1920x1080-BGRA.ktx2 | 160 | 4.220 | 1.536 | 2.748 | 2904.5 | 460.5 |
| 1920x1080-BGRA.pvr | 160 | 4.408 | 1.591 | 2.770 | 2930.5 | 463.5 |
| 1920x1080-RGBA.ktx | 160 | 3.222 | 1.572 | 2.049 | 1692.0 | 428.5 |
| 1920x1080-RGBA.ktx2 | 160 | 3.344 | 1.719 | 1.945 | 1718.5 | 488.0 |
| 1920x1080-RGBA.pvr | 160 | 3.401 | 1.734 | 1.961 | 1707.5 | 487.0 |
| 2048x1024-base-BGRA.ktx2 | 160 | 4.154 | 1.500 | 2.769 | 2944.5 | 461.5 |
| 2048x1024-base-BGRA.ktx2 | 256 | 4.239 | 1.996 | 2.124 | 1963.0 | 533.5 |
| 2048x1024-base-RGBA.ktx2 | 160 | 3.188 | 1.679 | 1.899 | 1710.0 | 481.0 |
| 2048x1024-base-RGBA.ktx2 | 256 | 3.599 | 2.168 | 1.660 | 1725.0 | 541.0 |
| 2048x1024-mips-BGRA.ktx2 | 160 | 1.853 | 1.463 | 1.266 | 43.5 | 15.0 |
| 2048x1024-mips-BGRA.ktx2 | 256 | 1.396 | 1.279 | 1.092 | 33.5 | 15.0 |
| 2048x1024-mips-RGBA.ktx2 | 160 | 1.734 | 1.357 | 1.277 | 37.0 | 13.5 |
| 2048x1024-mips-RGBA.ktx2 | 256 | 1.627 | 1.300 | 1.252 | 33.5 | 15.0 |
| 320x200-BGRA.ktx | 160 | 0.499 | 0.280 | 1.780 | 97.0 | 19.5 |
| 320x200-BGRA.ktx2 | 160 | 0.525 | 0.395 | 1.330 | 95.5 | 21.5 |
| 320x200-RGBA.ktx | 160 | 0.468 | 0.277 | 1.689 | 63.0 | 20.0 |
| 320x200-RGBA.ktx2 | 160 | 0.464 | 0.284 | 1.633 | 57.0 | 21.0 |
| 3840x2160-BGRA.ktx | 160 | 15.436 | 6.627 | 2.329 | 10604.0 | 2425.0 |
| 3840x2160-BGRA.ktx | 256 | 17.139 | 6.851 | 2.502 | 11604.0 | 2373.0 |
| 3840x2160-BGRA.ktx2 | 160 | 16.988 | 6.711 | 2.531 | 11625.0 | 2363.0 |
| 3840x2160-BGRA.pvr | 160 | 17.017 | 6.952 | 2.448 | 10395.0 | 2389.5 |
| 3840x2160-RGBA.ktx | 160 | 12.123 | 6.224 | 1.948 | 6886.0 | 2266.0 |
| 3840x2160-RGBA.ktx | 256 | 12.619 | 7.021 | 1.797 | 6885.0 | 2462.5 |
| 3840x2160-RGBA.ktx2 | 160 | 12.221 | 6.846 | 1.785 | 6915.5 | 2437.5 |
| 3840x2160-RGBA.pvr | 160 | 12.009 | 6.595 | 1.821 | 6886.5 | 2386.5 |

La copie vectorisée ne change ni l’algorithme de sélection de mip, ni le resize, ni les pixels, ni le cache. Les petits niveaux et les hits n’en tirent généralement aucun gain, car la lecture et les frais fixes dominent. Les mesures résiduelles et CPU sont plus révélatrices que le seul wall-clock sous charge cloud.
