# V76 — consolidation testée dans le cloud
Base Git : 24e7736c0d362e6b41c1f06d594fe114b871cbdf, arbre 46039bba9124e4bb1945bb8c4f33defaa97a003d. Aucun changement GitHub/PC.
- 483 extensions uniques, 17 de plus que V75. Ce ne sont pas 483 décodeurs. Les nouveaux formats et variantes sont décrits dans docs/FORMATS-IMAGES.md et les rapports liés.
- VN : TLG6 RGB/RGBA, GAL simple, images DRS non protégées, G00 type 2 une région, première image WIPF/HG3. 96 fixtures TLG6 issues du vrai encodeur KiriKiri et relues par lui, comparaison indépendante exacte, 4 882 entrées gardées. 138 couples vrai DecodeThumb froid/chaud, damier vérifié, 320 appels concurrents à 4/6/8/10/12 voies exacts.
- Atari : 17 cas DECODE/cache froid-chaud, RECOIL indépendant exact dans le lot dédié. Dali/CrackArt compressés, Tiny Stuff, STAD. PAC limité aux signatures pM85/pM86, aucune assimilation à Arma.
- Amiga : 30 couples froid/chaud, alpha/damier exact et dimensions fixes. ILBM32/PCHG Huffman/DEEP/INFO classique. FFmpeg confirme DEEP RGB brut et TVDC RGBA ; autres variantes comparées aux oracles mathématiques (pas à FFmpeg).
- Photo : 8 couples froid/chaud (TIFF exact, EXR <=1, DNG aperçu JPEG <=5 niveaux vs bibliothèques indépendantes), pas de dématriçage RAW. TIFF Deflate, OpenEXR scanline brut, DNG aperçu JPEG IFD1 uniquement.
- Textures : 41 couples froid/chaud contre PNG (KTX, KTX2, PVRv3 non comprimés, ICNS basé PNG, ASTC blocs constants, DDS alpha corrigé), 141 invalides refusés. SVGZ : 9 couples exacts et 161 invalides refusés.
- Conservation du cache : test CRC, quotas, écriture atomique, ledger de remplacement et JPEG XL DC réussi ; cache normal rendu 59, JXDC inchangé. 88 contrôles de sécurité réussis (extensions exécutables toujours bloquées).
- Le fichier de test TLG6 inclus a été généré à partir d'une image synthétique. Le C/Python/C++ ne servent qu'aux tests. Le binaire Windows est exclusivement NASM x64, lié à six DLL système. No AVX512.
- Tests avec adaptateurs POSIX, **aucun test graphique Windows V76 ni benchmark physique**. Les avertissements NASM d'immédiats existaient dans V75. Une tentative NASM durant manipulation simultanée de source s'est arrêtée SIGBUS ; reprise après stabilisation réussie. Les deux invocations initiales de tests JXL (argument absent) et sécurité (ancien compteur) ont été corrigées et relancées avec succès.
## Charge mémoire (cloud, pas le Core i5)
12 grandes images (4096² JPEG/PNG ou 3072² TIFF) + 12 petits contrôles. Générés localement ; toutes les vignettes acceptées et comparées à la référence séquentielle. Vrai DecodeThumb, mémoire RSS du harnais Linux ; allocation virtuelle/privée Windows non mesurée.
| Voies | Froid total ms | Première ms | Peak RSS MiB | Somme capacités des buffers MiB |
|---:|---:|---:|---:|---:|
| 4 | 198,8 | 5,0 | 162,8 | 212 |
| 6 | 238,0 | 5,6 | 162,8 | 254 |
| 12 | 189,7 | 11,0 | 197,4 | 412 |
Chaque mode chaud 24/24 exact. Une seule passe par mode, aucun classement de vitesse fiable. Les plafonds par décodeur peuvent produire des allocations bien plus grandes sur d'autres fichiers ; estimation théorique 12,75 Gio n'est pas une mesure réelle. Test à effectuer sur Windows avec tests/v76_integration/large_fixtures.py, et relever mémoire privée/commit, WS, premier affichage, réouverture et changement de dossier, sans utiliser de photos personnelles.
Les nouveaux codecs sont des sous-ensembles documentés ; ne pas annoncer un support universel. HEIF/HEVC, JPEG XR, formats RAW capteur, TLG6 mono/addalpha, G00 multi-région, ASTC général, variantes compressées OpenEXR et formats CPC/Commodore complémentaires restent des chantiers séparés.
