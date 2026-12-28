# Quels fichiers donnent une vignette ?

[Accueil](../README.md) · [Historique](HISTORIQUE-VERSIONS.md) · [Rapports](INDEX.md)

Le navigateur procède en deux temps : il liste le fichier d’après son extension, puis tente de produire une vignette d’après son contenu. Un aperçu intégré ou réduit n’équivaut pas au décodage de l’image entière.

Inventaire et decodeurs V94, validation Windows documentee dans [le rapport](V94-WINDOWS.md). Les suffixes ne sont pas un nombre de decodeurs.

[V94](V94-EMF-EMZ.md) : .emf et .emz (gzip) sous-ensemble texte Unicode, formes simples et état graphique borné ; validation NASM et rasterisation via GDI32 système, pas de codec tiers.

[V93](V93-INTEGRATION.md) : OpenEXR ZIPS et ZIP sans perte pour les scanlines B/G/R ou Y HALF/FLOAT déjà admissibles en brut ; pas de nouveau suffixe.

[V92](V92-INTEGRATION.md) : ajout de KiSS Cherry CEL 32 bits autonome, avec alpha et damier. Les vignettes SAI1 existantes ont été exercées à cache froid et chaud, sans nouveau décodeur SAI.

[V85](V85-INTEGRATION.md) : AVIF reconnaît aussi la taille étendue de ftyp ; JPEG XL Modular peut lire une seule portion jxlp non vide sans recopie ; MSX2 SCREEN 6 accepte aussi quatre tailles de VRAM brute sous .sc6. Aucun nouveau suffixe. Les limites des décodeurs restent applicables.

**516 extensions référencées dans l'inventaire** ([table source](../formats.inc)), et non
516 décodeurs. Les extensions organisent le scan ; les signatures et
en-têtes sont validés au décodage. Une variante absente ou non prise en
charge reste un placeholder. Quelques familles effectivement décodées :

| Famille | Chemins et limites |
|---|---|
| Photo | JPEG baseline/progressif, PNG (y compris Adam7 sur voie complète), [GIF](V88-GIF.md) (première image sur la toile logique), BMP, TGA, QOI, TIFF et PCX dans les variantes prises en charge |
| Web | WebP VP8L/VP8 intra ; AVIF avec sous-ensembles prouvés (voir rapports AVIF) ; SVG natif, formes/chemins, dégradés, motifs rectangulaires limités et images intégrées |
| JPEG 2000 / XL | JP2/J2K ; JPEG XL Modular 8 bits partiel, VarDCT SDR borné, mode DC rapide pour grandes sources admissibles, badge **JXLD** indiquant que les détails AC ne sont pas validés |
| Graphisme | PSD/PDD/PSB, PSP, XCF, SAI1/SAI2 (miniature), ANI/ICO/CUR, DXF, EPS/TIFF (aperçu), [Cherry CEL32](V92-INTEGRATION.md#nouveau-format--kiss-cherry-cel) |
| Rétro/autres | Netpbm, XBM/XPM/PICON, WBMP, RAS, SGI, XWD, HDR, DDS, PCD, PES, MNG, PICT, [IAF](IAF-RLE.md)/GRA/TI, sous-ensembles Amiga/Atari/C64/MSX/Apple et autres |

HEIC/HEIF et certains RAW ont uniquement des sous-ensembles d’aperçus JPEG déclarés (voir V82). Le décodage HEVC interne, le dématriçage RAW, JPEG XR et de nombreuses variantes scientifiques ou rares ne sont pas pris en charge. Aucun fallback générique de décodage Windows ni extraction d'archives de jeux. Pour EMF/EMZ uniquement, le sous-ensemble de commandes vectorielles validées est rasterisé par GDI32, déjà utilisé par l'interface.

## Images autonomes de visual novels

Les fichiers `.isf` et les sorties `.isf.out` identifiées comme scénarios Ikura GDL contiennent des commandes et données de scénario, pas une image raster autonome. Ils ne sont pas ajoutés à l'inventaire d'images ; cela ne préjuge pas du décodage des images associées GGD/GGP/DRG.

| Extension | Signature | Pixels pris en charge |
|---|---|---|
| .cgw | `AP` | KaGuYa AP autonome, raster BGRA 4 octets/pixel, 24/32 annoncés, lignes inversées, alpha conservé ; [limites](RETRO-VN-V83.md). |
| .qnt | `QNT\0` | versions 0, 1, 2, BGR 24 bits, transparence optionnelle ; prédiction inverse et flux zlib stricts |
| .pms | `PM\x01\0` / `PM\x02\0` | palette 256 couleurs ou RGB565, alpha 8 bits optionnel ; commandes de ligne, motifs, références et composantes partagées |
| .gga | extension + structure | D.O., BGR24 LZSS, taille décompressée exacte |
| .ggs | extension + structure | D.O., BGR24, 3 canaux RLE/références/sauts alignés |
| .vrs | `DO\0\0` | D.O., palette 256 couleurs B/R/G, LZ et littéraux |
| .pdt | `PDT10` / `PDT11` | AVG32, BGR et alpha pour 10 ; palette BGRX opaque pour 11, alpha 11 refusé |
| .rc8 | `98 5A 92 9A 38 5F 30 30` | Majiro, palette RGB, références spatiales ; aucune variante RCT |
| .tlg / .tlg5 | `TLG5.0\0raw\x1a` ; wrapper `TLG0.0\0sds\x1a` | KiriKiri, 3/4 canaux, plans bruts ou LZSS, alpha droit ; addalpha et compositions externes refusés |
| .tlg / .tlg6 | TLG6.0 brut ou wrapper TLG0.0 | KiriKiri RGB/RGBA 8 bits/canal, Golomb adaptatif, 16 filtres couleur, prédiction MED et AVG, blocs partiels. Pas de mode mono-canal, addalpha, tables externes ni composition externe. |
| .hg2 | `HG-2` | CatSystem, v0x10/20/25, BGR24 ou BGRA32, zlib + plans/delta ; une frame |
| .hg3 | `HG-3` | CatSystem, v0x300, vignette de la première trame, mono ou multi-images ; img0000 pleine hauteur BGR24/BGRA32. Frames et tags contrôlés, sans remplissage de fin de trame. Pas de lecture animée, de JPEG/WebP encapsulés ni de slices multiples |
| .gal | Gale100–107 | Un calque visible BGR24 de la taille de l’image, alpha séparé facultatif. Gale100–102 brut ; Gale103–107 brut ou zlib sans blocs, non mélangé. JPEG, blocs et multilayer non gérés. |
| .drg / .ggd / .dgd | marqueurs DRS FULL, TRUE, HIGH | Digital Romance System, flux standard non chiffré, BGR24 ou RGB565 ; variantes chiffrées exclues, aucune recherche de clé |
| .g00 | extension + structure | RealLive type 0 BGR24 ou 1 palette BGRA ; type 2 BGRA : vignette de la première région non vide ; régions contiguës, non superposées dans le flux. Un ou plusieurs rectangles dans le canevas ; la composition des régions entre elles n’est pas effectuée |
| .wip / .wi0 / .msk ; .mos signature uniquement | `WIPF` | Will 8/24 bits, mono ou multi-images ; aperçu de la première image. Table et limites de chaque image vérifiées, sans composition ni masque externe |
| .lgf | `lgf` + profondeur 9/24/32 | Leaf brut, palette RGBX ou BGR24/BGRX32 opaque (V73) |
| .vsp | extension + géométrie/flux exacts | AliceSoft PC98 4 plans, RLE et références colonnes/plans, palette BRG (V73) |
| .rct | `98 5A 92 9A TC00/TC01` | Majiro clair autonome, BGR24, sans base/masque externe ; protégé refusé (V73) |
| .crx | `CRXG` | Circus compression 2 zlib stricte, BGR24/BGRA32 filtres fixes 0–3 ou palette RGB ; compression 1/3 et filtre 4 refusés (V73) |
| .lfg | `LEAFCODE` | Leaf 4 bits, LZSS, modes 0 colonne ou 1 ligne, couleur transparente (V73) |
| .wcg | `WG` signatures 0x02714757/0xF2714757 | Liar-soft BGRA32, deux palettes de mots par flux MSB, alpha inversé restauré (V73) |

Garde-fous : 16 Mpx max, chaque sous-flux borné, pas d'interprétation de
fichier chiffré, ni ouverture de ressource voisine. Les fixtures sont
synthétiques ; aucun fichier de jeu propriétaire n'est distribué.
Voir [rapport QNT/PMS](../RAPPORT-VN-V69.md), [rapport lot D.O./PDT/RC8](../RAPPORT-VN-V69-LOT2.md) et [rapport V70 TLG/HG](../RAPPORT-VN-V70.md), [plan de formats VN](PLAN-VN.md).

## Images Amiga et Atari ST

Amiga : V73 ILBM/PBM/ACBM/HAM/EHB/RGB8/RGBN, ILBM24, SHAM/CTBL/PCHG brut. V76 ajoute ILBM32 RGBA, PCHG Huffman, FORM DEEP RGB/RGBA brut/TVDC, et icône Workbench INFO classique. Alpha prouvé pour les variantes détaillées. DYCP/DCTV et animation entière restent hors couverture ; V78/V79 couvrent les sous-ensembles GlowIcons, NewIcons et HAM-E documentés ci-dessous. [Matrice Amiga V76](FORMATS-AMIGA-V76.md).

Atari ST : DEGAS PI1–3 et PC1–3, NEOchrome, Spectrum SPC/SPS/SPU, GEM IMG/XIMG sous-ensembles, Doodle, Dali/CrackArt bruts. V76 ajoute Dali compressé (LPK/MPK/HPK), CrackArt compressé, Tiny Stuff et STAD/PAC avec signature vérifiée (pas de réinterprétation générique du PAC Arma). [Rapport Atari V76](../RAPPORT-ATARI-V76.md).

## Photo, textures et SVGZ — V76

- TIFF Deflate (bandes, 8 et 32946), OpenEXR scanline RGB/Y HALF/FLOAT non compressé, [ZIPS/ZIP](V93-INTEGRATION.md#openexr--zipszip-de-scanlines), DNG aperçu JPEG IFD1 uniquement (pas de dématriçage). [Limites](PHOTO-V76.md).
- KTX/KTX2 2D RGBA8/BGRA8 non compressés (V78 : choix des mipmaps), PVR v3 RGBA/BGRA non compressés, [ICNS représentations PNG et classiques RGB/RLE](ICNS-CLASSIC.md), ASTC blocs constants seulement, DDS DXGI alpha corrigé. [Limites](FORMATS-TEXTURES-V76.md).
- SVGZ gzip à un membre, CRC32/ISIZE et tailles bornées. [Limites](FORMATS-SVGZ-V76.md).

Les sprites `.spr` à signature SRLE ne sont pas décodés : palette authentique non vérifiée. Aucune couleur n'est inventée.

## Transparence et aperçus réduits

Le damier indique un alpha interprété par le décodeur, et non une couleur noire remplacée par du gris. Un noir opaque reste noir. Une voie réservée d’un fichier 32 bits n’est pas à elle seule une preuve de transparence. PNG, SVG, WebP sans perte, ICO, GIF et QOI RGBA ont notamment été testés. Voir les [variantes et limites du damier](../RAPPORT-TRANSPARENCE-V67.md), les [limites SVG](../RAPPORT-SVG-PAINT-V66.md) et le [mode réduit JPEG XL](../RAPPORT-JXL-THUMB-DC.md).

## Inventaire complet par extension

Ces extensions sont recherchées lors du parcours. **Cette liste n’est pas une garantie de décodage.** Pour une image de jeu, utilisez la table des variantes ci-dessus, pas seulement le suffixe. Les archives de ressources et les fichiers chiffrés ne sont pas extraits.

**0–9** : `.256`, `.3200`, `.3fr`, `.89i`, `.9xi`

**A** : `.aai`, `.aas`, `.abr`, `.acbm`, `.afdesign`, `.afphoto`, `.ai`, `.ami`, `.ani`, `.anim`, `.apf`, `.apng`, `.art`, `.arv`, `.arw`, `.asc`, `.astc`, `.atf`, `.avif`, `.avifs`, `.avs`, `.awd`, `.azp`

**B** : `.basis`, `.bay`, `.bc1`, `.bc7`, `.bdf`, `.bif`, `.bil`, `.bip`, `.blp`, `.bm`, `.bmp`, `.bmq`, `.bpg`, `.bsq`, `.btf`, `.bti`, `.bw`

**C** : `.ca1`, `.ca2`, `.ca3`, `.cal`, `.cals`, `.cam`, `.cap`, `.cb7`, `.cba`, `.cbr`, `.cbt`, `.cbz`, `.ccp4`, `.cdf`, `.cdr`, `.cdxl`, `.ce1`, `.cel`, `.cgm`, `.cgw`, `.chr`, `.cin`, `.cineon`, `.clip`, `.clp`, `.cmx`, `.coke`, `.cpc`, `.cpt`, `.cr2`, `.cr3`, `.crw`, `.crx`, `.cs1`, `.csp`, `.ct`, `.cub`, `.cur`, `.cut`, `.czi`

**D** : `.dcm`, `.dcr`, `.dcs`, `.dcx`, `.dd`, `.ddl`, `.dds`, `.deep`, `.dem`, `.dgd`, `.dhgr`, `.dhr`, `.dib`, `.dic`, `.dicom`, `.djv`, `.djvu`, `.dm3`, `.dm4`, `.dng`, `.doo`, `.dpx`, `.drf`, `.drg`, `.drw`, `.dt0`, `.dt1`, `.dt2`, `.dted`, `.dv`, `.dwf`, `.dwfx`, `.dxf`

**E** : `.ebd`, `.ecw`, `.eip`, `.em`, `.emf`, `.emz`, `.eps`, `.epsf`, `.epsi`, `.ept`, `.erf`, `.etc2`, `.exr`

**F** : `.farbfeld`, `.fax`, `.ff`, `.fff`, `.fgs`, `.fig`, `.fit`, `.fits`, `.fl32`, `.flc`, `.fli`, `.flif`, `.fpx`, `.fsh`, `.fts`, `.ftx`, `.fxm`

**G** : `.g00`, `.g3`, `.g4`, `.gal`, `.gbr`, `.gbt`, `.ge5`, `.gem`, `.gga`, `.ggd`, `.ggs`, `.gif`, `.gih`, `.gim`, `.gnf`, `.gpkg`, `.gpr`, `.gra`, `.gray`, `.grb`, `.grd`, `.grey`, `.grib`, `.grib2`, `.grp`, `.gtx`, `.gxt`

**H** : `.h4`, `.h5`, `.hald`, `.ham`, `.ham6`, `.ham8`, `.hbm`, `.hdf`, `.hdf5`, `.hdp`, `.hdr`, `.he2`, `.he5`, `.heic`, `.heics`, `.heif`, `.heifs`, `.hg2`, `.hg3`, `.hgl`, `.hgr`, `.hgt`, `.hir`, `.his`, `.hpgl`, `.hpi`, `.hpk`, `.hrz`

**I** : `.ia`, `.iaf`, `.ic1`, `.ic2`, `.ic3`, `.icb`, `.icl`, `.icns`, `.ico`, `.ics`, `.ids`, `.iff`, `.iiq`, `.ilbm`, `.img`, `.imh`, `.ims`, `.info`, `.inta`, `.ipg`, `.ipl`, `.iwi`

**J** : `.j2c`, `.j2k`, `.j6i`, `.jb2`, `.jbg`, `.jbig`, `.jbig2`, `.jfif`, `.jhc`, `.jls`, `.jng`, `.jp2`, `.jpc`, `.jpe`, `.jpeg`, `.jpf`, `.jpg`, `.jph`, `.jpm`, `.jps`, `.jpx`, `.jxl`, `.jxr`, `.jxs`

**K** : `.k25`, `.kdc`, `.kla`, `.koa`, `.kra`, `.kt4`, `.ktx`, `.ktx2`, `.kty`

**L** : `.lan`, `.lbm`, `.ldf`, `.lfg`, `.lfp`, `.lfr`, `.lgf`, `.lif`, `.liff`, `.lmp`, `.lpk`, `.lsm`, `.lwf`

**M** : `.m8`, `.mac`, `.macp`, `.mag`, `.map`, `.mat`, `.mbtiles`, `.mdc`, `.mdp`, `.mef`, `.met`, `.mfw`, `.mif`, `.miff`, `.mip`, `.mjp2`, `.mki`, `.mng`, `.mono`, `.mos`, `.mpc`, `.mpk`, `.mpnt`, `.mrc`, `.mrw`, `.mrxs`, `.msk`, `.mtex`, `.mtv`

**N** : `.nd2`, `.ndpi`, `.nef`, `.neo`, `.nii`, `.nitf`, `.nl3`, `.nlm`, `.nrw`, `.ntf`, `.nut`

**O** : `.obm`, `.odg`, `.oib`, `.oif`, `.ora`, `.orf`, `.ori`, `.otb`, `.ozf`, `.ozf2`, `.ozf3`, `.ozf4`

**P** : `.p4i`, `.p64`, `.paa`, `.pac`, `.palm`, `.pam`, `.pat`, `.pbm`, `.pc1`, `.pc2`, `.pc3`, `.pcd`, `.pct`, `.pcx`, `.pdb`, `.pdd`, `.pdn`, `.pds`, `.pdt`, `.pef`, `.pes`, `.pfm`, `.pgf`, `.pgm`, `.pi`, `.pi1`, `.pi2`, `.pi3`, `.pic`, `.picon`, `.pict`, `.pix`, `.pjpeg`, `.pkm`, `.plt`, `.pms`, `.png`, `.pnm`, `.pnt`, `.pntg`, `.ppm`, `.ps`, `.psb`, `.psd`, `.psp`, `.pspimage`, `.ptif`, `.ptx`, `.pvr`, `.pvrtc`, `.pxn`

**Q** : `.qfs`, `.qfx`, `.qif`, `.qnt`, `.qoi`, `.qpi`, `.qptiff`, `.qti`, `.qtif`, `.qtk`

**R** : `.raf`, `.ras`, `.raw`, `.rc8`, `.rct`, `.rdc`, `.rgb`, `.rgb8`, `.rgba`, `.rgbe`, `.rgbn`, `.rla`, `.rle`, `.rst`, `.rw1`, `.rw2`, `.rwl`, `.rwz`

**S** : `.sai`, `.sai2`, `.sc2`, `.sc5`, `.sc6`, `.sc7`, `.sc8`, `.scn`, `.sct`, `.sd0`, `.sd1`, `.sd2`, `.sdat`, `.sdf`, `.ser`, `.sff`, `.sfw`, `.sgi`, `.sgx`, `.sh3`, `.sham`, `.shr`, `.sid`, `.sif`, `.sis`, `.six`, `.sixel`, `.sk1`, `.sketch`, `.spc`, `.spf`, `.spiff`, `.spr`, `.sps`, `.spu`, `.sr2`, `.srf`, `.srw`, `.sti`, `.stk`, `.sun`, `.svg`, `.svgz`, `.svs`, `.sxd`

**T** : `.tex`, `.tfx`, `.tg1`, `.tga`, `.thm`, `.tif`, `.tiff`, `.tim`, `.tlg`, `.tlg5`, `.tlg6`, `.tm2`, `.tn1`, `.tn2`, `.tn3`, `.tn4`, `.tn5`, `.tn6`, `.tny`, `.tpl`, `.tub`, `.txd`

**U** : `.ufo`, `.uil`, `.uvfits`, `.uyvy`

**V** : `.v2i`, `.vbm`, `.vbr`, `.vda`, `.vic`, `.vicar`, `.viff`, `.vrs`, `.vsd`, `.vsdx`, `.vsi`, `.vsp`, `.vst`, `.vtf`

**W** : `.wad`, `.wal`, `.wbmp`, `.wcg`, `.wdp`, `.webp`, `.wi0`, `.wip`, `.wmf`, `.wpg`, `.wtd`

**X** : `.x3f`, `.xbm`, `.xcf`, `.xd`, `.xga`, `.ximg`, `.xpm`, `.xpr`, `.xtf`, `.xv`, `.xwd`, `.xyz`, `.xyze`

**Y** : `.ycbcr`, `.ytd`, `.yuv`

**Z** : `.zarr`, `.zvi`

## Ajouts V77
- [Fax TIFF MH/T.4/T.6 et SFF](FAX-V77.md) : première page, monochrome.
- [Apple II](APPLE-II-V77.md) : DHR/DHGR, 3200/SH3, SHR.
- [Commodore](FORMATS-COMMODORE-V77.md) : sous-ensembles documentés.
- [Atari ST CE1/TG1/COKE](V77-Atari-Extra.md) : variantes strictes.
- SGX SymbOS non compressé, 4/16 couleurs; pas de promesse universelle.
- G00 type 2 multi-région : couverture et limites [VN](VN-CODECS-V76.md).

## Ajouts V78
- APF Apple II : MAIN 320 pixels, PackBytes, [limites](APPLE-II-V77.md).
- ORA et KRA : aperçu composite PNG dans ZIP STORED, [limites](V77-LayerZIP.md).
- FF/farbfeld, AAI, AVS X, MTV : [rasters autonomes](RAPPORT-SIMPLE-RASTER-V78.md).

- INFO GlowIcons : [FORM ICON et aperçu palette](V78-GlowIcons.md).
- KTX/KTX2 : [sélection des mips non comprimés](FORMATS-KTX-MIPS-V78.md).
- OTB mono et DCX première page PCX : [limites](RAPPORT-OTB-DCX-V78.md).

## Ajouts V79
- [PC88/PC98 EBD, NL3, Kitty, ARV ; alias MKI](PC98-V78.md).
- [NewIcons INFO](V78-NewIcons.md), [HAM-E non entrelacé](V78-HAME.md) et [entrelacé](V78-HAME-Lace.md).
- [DDS BC7 modes 0 à 7](FORMATS-BC7-V78.md).
- [PFM/FL32/FITS](RAPPORT-PFM-FL32-FITS-V78.md) : affichage non diagnostique, sous-ensembles documentés.
- [KTX/KTX2/PVR avec blocs BC1/2/3/7, mips et sRGB](FORMATS-BC-CONTAINERS-V78.md).

## Ajouts V80
- TIFF classique tuiles 1/2, plans séparés, alpha droit : [variantes et limites](RAPPORT-TIFF-LAYOUT-V78.md).
- CDXL AGAConv : [première image et variantes](V78-CDXL-AGAConv.md).
- [BC4/BC5 UNORM/SNORM DDS, KTX/KTX2/PVR](FORMATS-RGTC-V78.md).
- [Grandes ORA/KRA ZIP32, lecture sélective](../RAPPORT-ZIP-SELECTIF.md) ; [palette NewIcons multi-lignes](V78-NewIcons-Multiline.md).
- DICOM Part 10 Explicit VR LE, aperçu SDR strictement non diagnostique : [limites](RAPPORT-DICOM-V78.md).


### V81 (sous-ensembles supplémentaires)
- [AmigaOS 4 ARGB](V78-OS4-ARGB.md), aperçu de l'icône.
- [HEIF-JPEG primaire](HEIF-JPEG-V81.md), sous-ensemble strict, aucun nouveau support HEVC/HEIC courant.
- [KTX1/KTX2 métadonnées et orientation](FORMATS-KTX-METADATA-V78.md), BC1 RGB sans alpha.

[Validation native V81, périmètre et limites](V81-WINDOWS-ALDER-LAKE.md).

## Ajouts V82
- [RAW CR2/NEF/NRW/ARW/RAF/PEF/ERF/SRW](RAW-PREVIEWS-V82.md) : JPEG autonome déclaré, lecture sélective, aucun capteur décodé ; les variantes hors sous-ensemble restent refusées. Validation synthétique et quatre RAW publics CC0 vérifiés sous Windows (Canon/Nikon/Sony/Fuji), sans généralisation à toutes les variantes.
- [HEIC/HEIX](HEIC-THUMB-V82.md) : primaire HEVC avec miniature JPEG explicitement associée ; pas de décodeur HEVC ni garantie pour les HEIC de smartphones.
- [XCF zlib par tuile](V82-XCF-Zlib.md) : flux RFC1950 strict, compositing déjà existant, limitations de la voie composite conservées. Pas d’extension de couverture PSP dans ce lot ; régression de l’inflate partagé testée.
- [ORA/KRA ZIP32 Deflate](V82-LayerZIP-Deflate.md) : aperçu PNG déclaré compressé méthode 8, limite archive 64 Mio et membre 16 Mio ; grandes archives >64 Mio toujours uniquement méthode STORED sélective. Aucun décodage de calques.
- [SGX SymbOS ZX0](SGX-ZX0-V82.md) : sous-ensemble 4/16 couleurs brut et compressé ; [Commodore P4I](P4I-V82.md), [Atari ST Imagic IC1/IC2/IC3](IMAGIC-V82.md). CE2, MG et SPR restent différés ; aucune extension exécutable ajoutée.
- [Textures KTX/KTX2/PVR AVX2](OPTIMISATION-V82-AVX2.md) : copie des textures non comprimées plus rapide, sans changement de pixels ni nouvelle variante.

## Ajouts V83
- [MSX2 SCREEN 6 (.sc6) et KaGuYa AP (.cgw)](RETRO-VN-V83.md), variantes strictes.
- [WebP et TIFF LZW](WEBP-TIFF-LZW-V83.md), [BC7 mode 6](BC7-V83.md) : optimisation sans nouvelle variante des formats existants.

## Ajouts V84
- [AVIF : matrices de quantification AV1](AVIF-QMATRIX-V84.md), segmentation toujours non gérée.
- [WebP et transparence](V84-PHOTOS.md) : plus de VP8 2048² admis, alpha compressé corrigé dans les cas validés, budget conservé.
- [SVG UTF-16 avec BOM et classes CSS internes simples](SVG-V84.md).
- [PNG Sub](PNG-SUB-V84.md), [PNG Paeth/Average](PNG-PAETH-V84.md) et [refus VP8 anticipé](V84-REFUS-ANTICIPE.md) : optimisation sans nouvelle variante des formats existants.
- [Inventaire : faux positifs de suffixes ambigus](INVENTAIRE-COLLISIONS-V84.md), 514 extensions répertoriées restent, certains fichiers non-images sont filtrés.
