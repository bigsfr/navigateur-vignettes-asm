# V59 : PNG exact à la résolution de vignette

Base le code PR16 a9b79404d4c26195310db80af4ad976a440b025d, arbre a43caec4bb34429dd5bf980a7736ca46a8f63037, équivalent cloud 59b55bd7851fa0919e07fc09641b0d850cabf328. Main observé 29871011326a8f6fe97538191825a7d6221f7f2d, PR15 c9bd170b6d8dd50bba9fb4e6a3b8b1e507cb575e, PR16 ouverte. Candidat cloud, pas de publication/PC/merge.

## JPEG : déjà optimisé, aucune modification

JpegSofAlloc choisit déjà le plus grand dénominateur 8, 4, 2, 1 laissant le côté long au moins aussi grand que la taille cible. Coefficients et IDCT tronquées, tables adaptées et conversion YCbCr SIMD AVX2. Progressif en 1/8 : coefficients DC compacts et sauts de scans AC. Extraction miniature EXIF déjà présente. Il n'y a pas de raison d'implémenter une seconde DCT réduite. Rendu, orientation, métadonnées et comportement EXIF existants inchangés ; pas de nouvelle validation d'orientation JPEG.

Mesure du **code existant**, médianes de 3 essais CPU cloud alternés, images synthétiques bruit/texture/texte, comparaison décodage plein natif + resize vs DCT réduite existante + resize :

- 640×480 →160, denom4 baseline 1,266→0,672 ms ; progressif 3,546→2,168 ms.
- 1920×1088 →160, denom8 baseline 8,678→3,185 ms ; progressif 23,990→1,020 ms.
- 3840×2176 →256, denom8 baseline 32,712→11,947 ms (2,74×) ; progressif 101,844→3,700 ms (27,53×).
- Les images à fort contraste synthétique montrent que l'algorithme réduit existant diffère du plein : PSNR ~16,69–25,08 dB suivant cas. Ce n'est pas une nouvelle perte de qualité. Aucun dénominateur augmenté, aucune politique nouvelle. Le test ne mesure pas libjpeg ni un rendu pleine résolution externe. Les chiffres indiquent précisément pourquoi ne pas dupliquer le DCT scaling.

## PNG : nouveau chemin sélectif

Entrée explicite DecodePngThumbNative seulement via DecodeViaDecoder lorsque le décodeur sélectionné est PNG et l'extension .png (insensible à la casse). Cible immuable du job. Source non entrelacée, max(w,h)>128 et côté long >= 2× cible ; cible 1..256, limite source 64 Mpx existante. Les fichiers de petite taille, près de leur taille native, Adam7, les formats déguisés et usages PNG imbriqués (SVG/ICO/MNG, etc.) gardent DecodePngNative plein raster. Profondeur indexée 16 invalide mais tolérée historiquement : repli historique.

L'inflate entier et le défiltrage de TOUTES les lignes restent exécutés, même si seules quelques lignes serviront à la vignette. Pas de nouveau contournement de budget ni de récupération permissive. Suppression de la conversion de tous les pixels source en BGRA ; pour chaque pixel cible, conversion des quatre échantillons utiles et combinaison avec la même interpolation bilinéaire centrée et les deux arrondis entiers que MakeThumb (aucune conversion d'alpha différente). RGB/RGBA 8 bits : lectures exactes 3/4 octets et mélange SIMD. Autres types (packed 1/2/4, gris, palette, 8/16) : échantillonnage direct même semantics. Alpha opaque du bilinéaire historique conservé, y compris sources transparentes ; l'alpha des petits sprites/chemins pleins reste inchangé. Pas de nouvelle perte. Les cas historiques tRNS gris/RGB ignoré ne sont pas modifiés.

Tag PNGT interne transmis uniquement si le vrai décodeur de vignette a déjà produit le résultat. MakeThumb effectue une copie identité et remet le drapeau pixel à 0 (source >128, même si cible 64/80/128). Dimensions source originales remises dans l'entrée, dimensions du résultat exactes, scratch/cache normal V58 inchangés. Version de rendu 55 conservée : mêmes pixels, anciens caches réutilisables. Restauration explicite XMM6–15 dans le décodeur PNG pour respecter ABI Win64.

## Mesures

Banc CPU Linux x64 cloud (pas i5-4590/GUI/Win32 réel), médianes de cinq exécutions alternées : décodage natif plein + vrai MakeThumb bilinéaire extrait vs voie sélective. Pixels exacts.

| Fixture synthétique compressible | Cible | Plein+resize | PNG sélectif | Gain |
|---|---:|---:|---:|---:|
| 1920×1080 RGBA | 160 | 2,753 ms | 2,590 ms | 1,06× |
| 1920×1080 RGBA | 256 | 2,743 ms | 2,527 ms | 1,09× |
| 3840×2160 RGBA | 160 | 8,607 ms | 6,656 ms | 1,29× |
| 3840×2160 RGBA | 256 | 7,752 ms | 6,974 ms | 1,11× |
| 4096² RGBA | 160 | 14,468 ms | 11,995 ms | 1,21× |
| 4096² RGBA | 256 | 14,962 ms | 12,689 ms | 1,18× |

Deux autres runs confirment un gain variable 1,06–1,42× sur ces scènes (pas de revendication d'un facteur maximal universel). Sur captures synthétiques historiques, données moins compressibles et inflate dominant, 0,98–1,03× (aucun gain CPU fiable : 4K RGBA 256, 134,726→135,031 ms ; 4K RGB 256, 112,780→109,852 ms). Le bénéfice principal sur ces fichiers est la mémoire et l'absence de conversion BGRA complète.

Vrai DecodeViaDecoder + MakeThumb, shims Win32 (allocation effective, pixels GDI/scratch vérifiés) : 3840×2160, buffer BGRA du worker neuf passe de 32 Mio à 4 Mio initiaux (28 Mio évités) ; 4096², 64→4 Mio (60 Mio évités). Quatre workers neufs sur mêmes grandes sources : jusqu'à 112/240 Mio d'allocations BGRA évitées, simple multiplication des tailles mesurées, pas un RSS mesuré. Le brut filtré est encore entier, work 32/65 Mio respectivement dans ces tests. Si un worker possède déjà un gros buffer issu d'un autre format, il le conserve : cette voie évite une croissance, pas un shrink forcé.

## Validation

- 75 combinaisons fichier couleur/profondeur/géométrie (5 géométries dont 1×1025 et 1025×1, 15 types/profondeurs), 3 cibles chacune, filtres 0–4 : 225 résultats bit-identiques du chemin PNG sélectif et du vrai resize historique, statut & dimensions stricts. Grandes scènes 9 tests et quatre captures x2, repli petit/proche/Adam7. Capacités output -1 et work=1 refusées avec le bon code de croissance. 
- 350 troncatures/mutations avec entrée/extrémité protégée : 200 récupérations historiques exactes, 150 refus identiques, aucune lecture/sortie hors page. 
- Vrai DecodeViaDecoder+MakeThumb : 513×301, 3840×2160, 4096², 64/128/192/256 ; 12 comparaisons exactes vs même fichier via extension non PNG, retry, dimensions, drapeau non pixel-art, scratch inchangé, rejet génération stale.
- PNG historique plein : 95 pixel-exacts et 1 différence sémantique tRNS connue, 0 échec. Budget PNG 13/15 diagnostics attendus, deux échecs detail33 au lieu de detail32 exactement présents sur PR16 et dans ce candidat (refus sûrs, tests historiques non actualisés).
- Bilinéaire 206 géométries exactes ; JXL 11 previews, 22 contrôles capacité, 10/10 Modular 8-bit historiques inchangés ; cache normal/JDC CRC/reopen/quota/freshness ; SVG contours/budget/implicites ; WebP 4096 gardes, 12 nouveaux et 47 historiques exacts, 19 classifications inchangées.
- Le helper PNG reste dans decoders.inc autonome pour que les anciens harnais relatifs fonctionnent. Assemblage Win64 COFF complet. Aucun changement de code JPEG, cache async, JXL, SVG, WebP.
- Pas de vrai rendu GDI Windows ni mesure matériel utilisateur dans cette étape. Pas de streaming inflate en anneau : il faudrait adapter toutes les voies LZ/erreurs/Adam7. Ne pas confondre l'économie BGRA avec un décodeur PNG source entièrement streaming.

Les fichiers du paquet sont patch, sources de tests incluses au patch, rapport, objet COFF et manifeste, sans photographies originales ni données privées.
