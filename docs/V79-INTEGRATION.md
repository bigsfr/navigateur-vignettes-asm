# V79 — candidat cloud vérifié
Descendant du candidat V78 exact (commit 416657c1ff770a519d34b1a8f21bce4dcc546e0c, archive SHA c829f0ca3c35b1134b34e0918fbb2faaaf44ba1026e6ed1b58a6b14ef8aec809).
508 extensions uniques, cache normal rendu62, JXDC inchangé. Aucun PC, aucune publication ni fusion GitHub, aucun test GUI Windows physique. Application NASM x64 exclusivement.
## Couverture et essais
- PC88/98 EBD, NL3, Kitty, ARV et alias MKI MAKI02 : 29 rasters exacts RECOIL 7.0.1, 3 016 gardes, 31 vrais DecodeThumb froid/chaud et 31 cache hits.
- NewIcons INFO : 52 rasters exacts amigainfo et gardes, 6 couples nearest/damier exacts ; GlowIcons V78 128 rasters externes relancés. Apple II 25 rasters RECOIL relancés, APF 5 rasters et oracle SHR equivalent confirmé.
- HAM-E non entrelacé et entrelacé : 48+48 rasters exacts RECOIL7 et gardes, respect des palettes distinctes par champ, 6+6 couples nearest/damier exacts.
- PFM/FL32/FITS : 15 rasters exacts ImageMagick indépendant (erreur max 0), 225 mutations, 140 refus, 15 couples froid/chaud ; aperçu fixe non diagnostique, variantes documentées.
- DDS BC7 modes0–7 : 5 392 blocs exacts Pillow, 40 cas raw/capacité, 64 couples froid/chaud, 25 invalides gardés. KTX/KTX2/PVR BC1/2/3/7 et mipmaps : 92 cas raw/capacité, 176 couples exacts, 114 invalides gardés. Régression textures anciennes passée aussi.
- Catalogue V78 : 7 couples route/alpha/damier exacts.
- Charge mixte bornée : 51 images synthétiques multi-formats, référence séquentielle, 4/6/12 voies à froid/chaud (306 vignettes parallèles toutes exactes), RSS harnais 43 Mio, capacités buffers 84/126/252 Mio à froid. Pas une mesure matérielle Windows.
- 88 contrôles sécurité, 104 extensions bloquées, .scr toujours interdit. Cache JXDC actual POSIX shim, CRC, quota, identité, remplacement atomique et cache normal render62 vérifiés.
Les oracles externes sont uniquement pour le contrôle ; binaires/source tiers ni distributions ne sont inclus dans le logiciel. Voir [formats et limites](FORMATS-IMAGES.md).
## Compilation
PE Windows GUI x64 lié depuis les sources runtime gelées 9d4ca5d8deb295dd9a84eec833c7556639332b52. SHA binaire 9dece6a4f7860b12e1e7f3eae182d1a064984391200ff4091c3b834d02047b6b ; seules six DLL système, ASLR/NX/HIGH_ENTROPY. Les modifications post-build sont documentation et nom de sortie build.bat v79 pour ne pas écraser V76, aucun changement des instructions NASM. Les avertissements d'immédiats hérités sont documentés.
