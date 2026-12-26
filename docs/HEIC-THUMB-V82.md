# HEIC / HEIX : aperçu JPEG déclaré (V82)

Ce lot ajoute uniquement **l'aperçu JPEG explicitement référencé par un item HEVC primaire**. Il ne décode pas les coefficients HEVC. Il ne fait pas fonctionner la plupart des HEIC de smartphones dont la miniature est elle-même HEVC, ni les grilles HEIF. Aucun scan opportuniste de la signature JPEG dans des métadonnées.

## Sous-ensemble exact

- Marques still-image `mif1` et `heic` ou `heix` (majeure heic/heix/mif1, compatibles mif1/heic/heix/jpeg/miaf seules). AVIF conserve sa priorité ; le JPEG primaire V81 inchangé est essayé avant ce chemin.
- Une boîte meta et une boîte mdat ; tailles ISO BMFF 32 bits explicites ; seulement 64 boîtes de premier niveau, 16 enfants meta ; free/skip autorisées.
- Handler pict, pitm v0, iinf v0 avec deux infe v2 : un hvc1 primaire, un jpeg, IDs distincts, protection nulle.
- Une relation iref v0 de type thmb, depuis l'item JPEG vers l'ID primaire ; un seul destinataire.
- iloc v0 : offset et longueur 32 bits, exactement une étendue par item, base nulle et référence de données locale ; plages dans mdat, sans chevauchement.
- iprp/ipco composé uniquement des deux ispe et d'un hvcC ; ipma v0 les associe aux bons IDs. Les associations et propriétés peuvent être ordonnées différemment, sans ambiguïté. Les propriétés additionnelles (irot, imir, clap, grilles, ICC, alpha, compositions, etc.) sont refusées, pas ignorées. Le JPEG interne est lui-même borné à 16 Mio, baseline SOF0 et une seule scan, DQT/DHT/DRI, APP0 JFIF et APP14 Adobe uniquement ; autres métadonnées (Exif/XMP/ICC) refusées, EOI terminal obligatoire. JPEG progressif refusé dans cette nouvelle voie seulement.
- Les dimensions JPEG ispe doivent correspondre à celles de son vrai SOF, être inférieures ou égales aux dimensions primaires, et leur rapport largeur/hauteur doit être exactement identique. Un ratio arrondi différent est volontairement refusé. Pas d'orientation modifiée.
- hvcC v1 : tailles NAL 32 bits, arrays distincts, exactement un VPS/SPS/PPS, SEI préfixe/suffixe optionnels, longueurs exactes, couche 0 et temporal_id_plus1 non nul. Le début du SPS RBSP est analysé (emulation-prevention, Exp-Golomb borné, une sous-couche temporelle, profil, chroma, dimensions et conformance window, profondeur). La taille primaire et les valeurs hvcC doivent correspondre. Le payload primaire est parcouru uniquement par extent NAL déclaré ; au moins un VCL IRAP 16..21, temporal_id=0, exactement une première slice, pas de paramètres dans l'item hvc1 ; taille bornée à 4096 NAL. **Ni la totalité du SPS/PPS, ni le CABAC, ni l'entropie des slices HEVC ne sont décodés ou validés.**
- Le JPEG seul est décodé par le moteur natif. Le tampon JPG_PLANES minimal est contrôlé comme en V81. Les pixels viennent bien de l'étendue JPEG et non de la HEVC ; INF_SRCW/H restent les dimensions du primaire, raster de vignette = JPEG. Route H. Pas de nouvelle bibliothèque de production.

La validité sémantique du lien miniature/primaire provient de la relation standard thmb, pas d'une comparaison des pixels HEVC (qui ne sont pas décodés par l'application). Les images dont seule la HEVC primaire est disponible restent non décodées par ce lot.

## Tests avec encodage réel

Fixtures synthétiques sans données utilisateur : x265 via FFmpeg encode cinq vrais primaires HEVC 4:2:0 (128×96, 162×98 avec fenêtre de conformance, 320×240, 512×384, et 256×256 HEIX 10 bits). Les VPS/SPS/PPS sont extraits du hvcC MP4, enlevés du sample hvc1. libheif/libde265 décode chaque primaire ; le JPEG de miniature est créé à partir de ces vrais pixels, puis incorporé dans un conteneur thmb. libheif confirme les deux handles/dimensions ; décodage du primaire identique avec ou sans miniature. Le JPEG lui-même est comparé via Pillow et le JPEG nu natif ; la bibliothèque libheif locale n'a pas son plugin JPEG. Aucun lecteur externe n'est lié au logiciel.

15 décodages exacts (trois tailles) avec JPEG nu, cinq oracles Pillow indépendants (max 4/255). 1 827 mutations/troncatures/refus structurels sous pages de garde (notamment mauvais extent, relation, aspect, protection, propriété et marque), 15 petits buffers/budgets. Refus des cinq HEIC sans JPEG thmb. Tests : `python3 tests/heic_thumb82/test.py`, `python3 tests/heic_thumb82/pipeline.py` (Linux, NASM, gcc, FFmpeg/x265, libheif, heif-convert, Pillow pour tests seulement).

## Étapes HEVC restantes

Avant une vignette HEVC véritable : SPS/PPS complets (tuiles, chroma 4:2:0 et profondeur), analyse des en-têtes slice et des contextes CABAC, CTU et partitionnement, prédictions intra, inverse quantification et transforms, traitement deblocking/SAO, conformance crop, conversion YUV selon VUI et couleur, puis comparaisons pixel à pixel et limites sur corpus indépendant. Prioriser un item miniature HEVC autonome 8 bits au lieu de décoder immédiatement le primaire grand format. Aucun substitut logiciel externe ou accélérateur HEVC n'est incorporé ici.

Références : ITU-T H.265, syntaxe SPS et unités NAL (https://www.itu.int/rec/T-REC-H.265) ; ISO/IEC 14496-15 HEVCDecoderConfigurationRecord ; ISO/IEC 23008-12 HEIF ; parseur/oracles libheif et FFmpeg (https://github.com/strukturag/libheif, https://ffmpeg.org/).
