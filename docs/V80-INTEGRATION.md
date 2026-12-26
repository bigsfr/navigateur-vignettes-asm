# V80 — candidat cloud

Descendant exact du candidat V79 final `f8f43c5696c46b4764d8bb141ea6a924fc7f2278`, arbre `368f2222f12158c248e756573b2f1dd629ad980e`.
508 extensions uniques ; cache normal rendu63 ; JXDC inchangé. Application entièrement NASM x64, PE Windows GUI. Aucun PC, aucune publication, aucune fusion GitHub, aucun test GUI Windows physique.

## Essais intégrés V80 exécutés
- **OK** `tests/test_securite.py` : 88 contrôles de sécurité ; .scr exclu, 104 extensions bloquées.
- **OK** `tests/test_layerzip_large.py` : 5+2 vrais DecodeThumb froid/chaud exacts, 31 fichiers invalides et 6 scénarios I/O/course/annulation refusés ; archive ORA de 73 401 737 o, 1 417 octets logiques lus ; KRA de 73 401 740 o, 1 420 lus ; aucun octet de calques, plafond de buffer 10 Mio. Aucun débit physique déduit.
- **OK** `tests/test_tiff_layout78.py` : 33 rasters exacts libtiff, 17 Pillow/libtiff indépendants, 33 froid/chaud avec alpha exact, 330 mutations, 277 refus, 33 outcap, 25 workcap.
- **OK** `tests/texture78/mips.py` : 116 cas raw/mips/capacité, 224 bitmaps froid/chaud exacts, 162 refus invalides avec pages gardes.
- **OK** `tests/test_amiga_cdxl_ext_pipeline.py` : 15 vrais DecodeThumb froid/chaud, route/alpha/damier exacts ; oracle BGRA exact à 160 px.
- **OK** `tests/test_dicom78.py` : 9 images DICOM synthétiques exactes pydicom, 9 froid/chaud, 225 mutations, 127 refus, 9 tests outcap/budget.
- **OK** `tests/test_amiga_newicon_multiline_pipeline.py` : 6 vrais DecodeThumb froid/chaud ; route, alpha, damier et oracle nearest BGRA exacts à toutes les tailles.
- **OK** `tests/texture78/bc7_dds.py` : 56 cas raw DDS BC7 + BC4/5 signés/capacité, 96 bitmaps froid/chaud exacts, 47 refus invalides avec pages gardes.
- **OK** `tests/v78_integration/layer_limits.py` : Régression ORA trois calques + archive de plus de 64 Mio, aperçu sélectif et cache exact.
- **OK** `JXDC render63` : Cache JXDC et normal : CRC 200 mutations, 352 troncatures, intégrité, quotas, remplacement atomique et version normale rendu63 vérifiés.

Unitaires supplémentaires : 60 références CDXL contrôlées ; 524 288 valeurs du canal RGTC signé exactes ; 96 cas NewIcons palette multiligne exacts avec éditeur externe, gardes et refus de continuations malformées. Les journaux sont dans `validation/`. Les oracles tiers sont externes et ne sont pas distribués.

## Périmètre
- TIFF classique tuiles et plans séparés : sous-ensembles 8 bits documentés, pas TIFF universel. Fax T.4/T.6 et Deflate historiques contrôlés indépendamment dans le lot TIFF avant intégration.
- ORA/KRA : unique aperçu composite PNG STORED, ZIP32 non chiffré, lecture sélective bornée ; aucune reconstruction de calques, aucun ZIP Deflate ou ZIP64. Le plafond général des autres formats n’a pas changé.
- CDXL AGAConv : première image seulement ; palettes 12/24 bits, HAM8/EHB et disposition stéréo documentées.
- BC4/BC5 UNORM/SNORM DDS/KTX1/KTX2/PVR et mipmaps ; variantes d’orientation et autres codecs non généralisés.
- NewIcons INFO palette au-delà de 34 couleurs, continuations validées ; formats OS4 séparés.
- DICOM Part 10 Explicit VR LE, non comprimé, image unique monochrome unsigned 8/16 ou RGB8. Aperçu non diagnostique, aucun usage clinique, aucun anonymiseur ; des pixels peuvent contenir des informations imprimées. Les essais utilisent exclusivement données synthétiques.
- Les lacunes HEIC/HEVC natif, RAW complet, JXR et autres formats restent visibles dans [Formats](FORMATS-IMAGES.md).

## Compilation
Runtime gelé `e5fed7cd55fbabdfe1cff629b526fc4e4dfcb466`, arbre `3bd5f67a1e7b93d9a13ccbe746b385d993e1f0f1`. Binaire 820224 octets, SHA-256 `a28954fbaef71e220804fe0bdc3069c0b0cc1db734465a7b8274a10eda12a39c` ; uniquement six DLL système, ASLR/NX/HIGH_ENTROPY. `build.bat` cible bien V80. Avertissements NASM d’immédiats signés hérités, journal conservé. Modification post-compilation : documentation seulement.
