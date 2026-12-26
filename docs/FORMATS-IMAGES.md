# Quels fichiers donnent une vignette ?

[Accueil](../README.md) · [Historique](HISTORIQUE-VERSIONS.md) · [Rapports](INDEX.md)

Le navigateur procède en deux temps : il liste le fichier d’après son extension, puis tente de produire une vignette d’après son contenu. Un aperçu intégré ou réduit n’équivaut pas au décodage de l’image entière.

Inventaire et décodeurs des sources V75 (formats hérités de V73).

**466 extensions référencées dans l'inventaire** ([table source](../formats.inc)), et non
466 décodeurs. Les extensions organisent le scan ; les signatures et
en-têtes sont validés au décodage. Une variante absente ou non prise en
charge reste un placeholder. Quelques familles effectivement décodées :

| Famille | Chemins et limites |
|---|---|
| Photo | JPEG baseline/progressif, PNG (y compris Adam7 sur voie complète), GIF, BMP, TGA, QOI, TIFF et PCX dans les variantes prises en charge |
| Web | WebP VP8L/VP8 intra ; AVIF avec sous-ensembles prouvés (voir rapports AVIF) ; SVG natif, formes/chemins, dégradés, motifs rectangulaires limités et images intégrées |
| JPEG 2000 / XL | JP2/J2K ; JPEG XL Modular 8 bits partiel, VarDCT SDR borné, mode DC rapide pour grandes sources admissibles, badge **JXLD** indiquant que les détails AC ne sont pas validés |
| Graphisme | PSD/PDD/PSB, PSP, XCF, SAI1/SAI2 (miniature), ANI/ICO/CUR, DXF, EPS/TIFF (aperçu) |
| Rétro/autres | Netpbm, XBM/XPM/PICON, WBMP, RAS, SGI, XWD, HDR, DDS, PCD, PES, MNG, PICT, IAF/GRA/TI, sous-ensembles Amiga/Atari/C64/MSX/Apple et autres |

HEIC/HEIF, JPEG XR et de nombreux RAW, scientifiques ou formats rares
peuvent être recensés sans décodeur natif. Aucun fallback de décodage
Windows ni extraction d'archives de jeux.

## Images autonomes de visual novels

| Extension | Signature | Pixels pris en charge |
|---|---|---|
| .qnt | `QNT\0` | versions 0, 1, 2, BGR 24 bits, transparence optionnelle ; prédiction inverse et flux zlib stricts |
| .pms | `PM\x01\0` / `PM\x02\0` | palette 256 couleurs ou RGB565, alpha 8 bits optionnel ; commandes de ligne, motifs, références et composantes partagées |
| .gga | extension + structure | D.O., BGR24 LZSS, taille décompressée exacte |
| .ggs | extension + structure | D.O., BGR24, 3 canaux RLE/références/sauts alignés |
| .vrs | `DO\0\0` | D.O., palette 256 couleurs B/R/G, LZ et littéraux |
| .pdt | `PDT10` / `PDT11` | AVG32, BGR et alpha pour 10 ; palette BGRX opaque pour 11, alpha 11 refusé |
| .rc8 | `98 5A 92 9A 38 5F 30 30` | Majiro, palette RGB, références spatiales ; aucune variante RCT |
| .tlg / .tlg5 | `TLG5.0\0raw\x1a` ; wrapper `TLG0.0\0sds\x1a` | KiriKiri, 3/4 canaux, plans bruts ou LZSS, alpha droit ; TLG6, addalpha et compositions externes refusés |
| .hg2 | `HG-2` | CatSystem, v0x10/20/25, BGR24 ou BGRA32, zlib + plans/delta ; une frame |
| .hg3 | `HG-3` | CatSystem, v0x300, une frame et slice img0000 pleine hauteur, BGR24/BGRA32 ; JPEG/WebP encapsulés, slices/frames multiples refusés |
| .g00 | extension + structure | RealLive type 0 BGR24 ou 1 palette BGRA ; type 2 tuilé refusé (V71) |
| .wip / .wi0 / .msk ; .mos signature uniquement | `WIPF` | Will monoframe 8/24 bits, aucun masque externe (V71) |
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

Amiga : ILBM/PBM/ACBM/HAM/EHB/RGB8/RGBN déjà partiellement pris en charge.
V73 ajoute ILBM24 RGB brut/ByteRun1 avec masque, SHAM v0, CTBL et
PCHG brut RGB444/888 sans alpha. .ham6/.ham8/.256 vérifiés par FORM ILBM
et CAMG, aucun forçage de mode par suffixe. ILBM32, PCHG Huffman,
DYCP autonome, DCTV/HAM-E, DEEP et INFO restent hors support validé.
ANIM/CDXL seulement première image admissible.

Atari ST : DEGAS PI1–3 et PC1–3, NEOchrome, Spectrum SPC/SPS/SPU,
GEM IMG/XIMG sous-ensembles. V73 active l'inventaire PC1–3/SPU/XIMG
et ajoute Doodle .doo mono 640×400, Dali .sd0–2 brut, CrackArt
.ca1–3 brut, palette ST/STE. Pas de CrackArt/Dali compressé, Tiny
Stuff ni STAD/PAC, pas d'archives ou de formats composites externes.
Les cinq extensions déjà décodables ne sont pas cinq nouveaux codecs.
Voir [rapport Amiga](../RAPPORT-AMIGA-V73.md) et [rapport Atari](../RAPPORT-ATARI-V73.md).

## Transparence et aperçus réduits

Le damier indique un alpha interprété par le décodeur, et non une couleur noire remplacée par du gris. Un noir opaque reste noir. Une voie réservée d’un fichier 32 bits n’est pas à elle seule une preuve de transparence. PNG, SVG, WebP sans perte, ICO, GIF et QOI RGBA ont notamment été testés. Voir les [variantes et limites du damier](../RAPPORT-TRANSPARENCE-V67.md), les [limites SVG](../RAPPORT-SVG-PAINT-V66.md) et le [mode réduit JPEG XL](../RAPPORT-JXL-THUMB-DC.md).

## Inventaire complet par extension

Ces extensions sont recherchées lors du parcours. **Cette liste n’est pas une garantie de décodage.** Pour une image de jeu, utilisez la table des variantes ci-dessus, pas seulement le suffixe. Les archives de ressources et les fichiers chiffrés ne sont pas extraits.

**0–9** : `.256`, `.3fr`, `.89i`, `.9xi`

**A** : `.aas`, `.abr`, `.acbm`, `.afdesign`, `.afphoto`, `.ai`, `.ani`, `.anim`, `.apng`, `.art`, `.arw`, `.asc`, `.astc`, `.atf`, `.avif`, `.avifs`, `.avs`, `.awd`, `.azp`

**B** : `.basis`, `.bay`, `.bc1`, `.bc7`, `.bdf`, `.bif`, `.bil`, `.bip`, `.blp`, `.bmp`, `.bmq`, `.bpg`, `.bsq`, `.btf`, `.bti`, `.bw`

**C** : `.ca1`, `.ca2`, `.ca3`, `.cal`, `.cals`, `.cam`, `.cap`, `.cb7`, `.cba`, `.cbr`, `.cbt`, `.cbz`, `.ccp4`, `.cdf`, `.cdr`, `.cdxl`, `.cgm`, `.chr`, `.cin`, `.cineon`, `.clip`, `.clp`, `.cmx`, `.cpc`, `.cpt`, `.cr2`, `.cr3`, `.crw`, `.crx`, `.cs1`, `.csp`, `.ct`, `.cub`, `.cur`, `.cut`, `.czi`

**D** : `.dcm`, `.dcr`, `.dcs`, `.dcx`, `.dd`, `.ddl`, `.dds`, `.dem`, `.dib`, `.dic`, `.dicom`, `.djv`, `.djvu`, `.dm3`, `.dm4`, `.dng`, `.doo`, `.dpx`, `.drf`, `.drw`, `.dt0`, `.dt1`, `.dt2`, `.dted`, `.dv`, `.dwf`, `.dwfx`, `.dxf`

**E** : `.ecw`, `.eip`, `.em`, `.emf`, `.eps`, `.epsf`, `.epsi`, `.ept`, `.erf`, `.etc2`, `.exr`

**F** : `.farbfeld`, `.fax`, `.ff`, `.fff`, `.fig`, `.fit`, `.fits`, `.flc`, `.fli`, `.flif`, `.fpx`, `.fsh`, `.fts`, `.ftx`, `.fxm`

**G** : `.g00`, `.g3`, `.g4`, `.gbr`, `.gbt`, `.ge5`, `.gem`, `.gga`, `.ggs`, `.gif`, `.gih`, `.gim`, `.gnf`, `.gpkg`, `.gpr`, `.gra`, `.gray`, `.grb`, `.grd`, `.grey`, `.grib`, `.grib2`, `.grp`, `.gtx`, `.gxt`

**H** : `.h4`, `.h5`, `.hald`, `.ham`, `.ham6`, `.ham8`, `.hdf`, `.hdf5`, `.hdp`, `.hdr`, `.he2`, `.he5`, `.heic`, `.heics`, `.heif`, `.heifs`, `.hg2`, `.hg3`, `.hgl`, `.hgr`, `.hgt`, `.his`, `.hpgl`, `.hrz`

**I** : `.ia`, `.iaf`, `.icb`, `.icl`, `.icns`, `.ico`, `.ics`, `.ids`, `.iff`, `.iiq`, `.ilbm`, `.img`, `.imh`, `.ims`, `.inta`, `.ipg`, `.ipl`, `.iwi`

**J** : `.j2c`, `.j2k`, `.j6i`, `.jb2`, `.jbg`, `.jbig`, `.jbig2`, `.jfif`, `.jhc`, `.jls`, `.jng`, `.jp2`, `.jpc`, `.jpe`, `.jpeg`, `.jpf`, `.jpg`, `.jph`, `.jpm`, `.jps`, `.jpx`, `.jxl`, `.jxr`, `.jxs`

**K** : `.k25`, `.kdc`, `.kla`, `.koa`, `.kra`, `.ktx`, `.ktx2`

**L** : `.lan`, `.lbm`, `.ldf`, `.lfg`, `.lfp`, `.lfr`, `.lgf`, `.lif`, `.liff`, `.lmp`, `.lsm`, `.lwf`

**M** : `.m8`, `.mac`, `.macp`, `.mag`, `.map`, `.mat`, `.mbtiles`, `.mdc`, `.mdp`, `.mef`, `.met`, `.mfw`, `.mif`, `.miff`, `.mip`, `.mjp2`, `.mng`, `.mono`, `.mos`, `.mpc`, `.mpnt`, `.mrc`, `.mrw`, `.mrxs`, `.msk`, `.mtex`, `.mtv`

**N** : `.nd2`, `.ndpi`, `.nef`, `.neo`, `.nii`, `.nitf`, `.nlm`, `.nrw`, `.ntf`, `.nut`

**O** : `.obm`, `.odg`, `.oib`, `.oif`, `.ora`, `.orf`, `.ori`, `.otb`, `.ozf`, `.ozf2`, `.ozf3`, `.ozf4`

**P** : `.paa`, `.pac`, `.palm`, `.pam`, `.pat`, `.pbm`, `.pc1`, `.pc2`, `.pc3`, `.pcd`, `.pct`, `.pcx`, `.pdb`, `.pdd`, `.pdn`, `.pds`, `.pdt`, `.pef`, `.pes`, `.pfm`, `.pgf`, `.pgm`, `.pi`, `.pi1`, `.pi2`, `.pi3`, `.pic`, `.picon`, `.pict`, `.pix`, `.pjpeg`, `.pkm`, `.plt`, `.pms`, `.png`, `.pnm`, `.pnt`, `.pntg`, `.ppm`, `.ps`, `.psb`, `.psd`, `.psp`, `.pspimage`, `.ptif`, `.ptx`, `.pvr`, `.pvrtc`, `.pxn`

**Q** : `.qfs`, `.qfx`, `.qif`, `.qnt`, `.qoi`, `.qpi`, `.qptiff`, `.qti`, `.qtif`, `.qtk`

**R** : `.raf`, `.ras`, `.raw`, `.rc8`, `.rct`, `.rdc`, `.rgb`, `.rgb8`, `.rgba`, `.rgbe`, `.rgbn`, `.rla`, `.rle`, `.rst`, `.rw1`, `.rw2`, `.rwl`, `.rwz`

**S** : `.sai`, `.sai2`, `.sc2`, `.sc5`, `.sc7`, `.sc8`, `.scn`, `.sct`, `.sd0`, `.sd1`, `.sd2`, `.sdat`, `.sdf`, `.ser`, `.sff`, `.sfw`, `.sgi`, `.sham`, `.shr`, `.sid`, `.sif`, `.sis`, `.six`, `.sixel`, `.sk1`, `.sketch`, `.spc`, `.spf`, `.spiff`, `.spr`, `.sps`, `.spu`, `.sr2`, `.srf`, `.srw`, `.sti`, `.stk`, `.sun`, `.svg`, `.svgz`, `.svs`, `.sxd`

**T** : `.tex`, `.tfx`, `.tga`, `.thm`, `.tif`, `.tiff`, `.tim`, `.tlg`, `.tlg5`, `.tm2`, `.tpl`, `.tub`, `.txd`

**U** : `.ufo`, `.uil`, `.uvfits`, `.uyvy`

**V** : `.v2i`, `.vbr`, `.vda`, `.vic`, `.vicar`, `.viff`, `.vrs`, `.vsd`, `.vsdx`, `.vsi`, `.vsp`, `.vst`, `.vtf`

**W** : `.wad`, `.wal`, `.wbmp`, `.wcg`, `.wdp`, `.webp`, `.wi0`, `.wip`, `.wmf`, `.wpg`, `.wtd`

**X** : `.x3f`, `.xbm`, `.xcf`, `.xd`, `.xga`, `.ximg`, `.xpm`, `.xpr`, `.xtf`, `.xv`, `.xwd`, `.xyz`, `.xyze`

**Y** : `.ycbcr`, `.ytd`, `.yuv`

**Z** : `.zarr`, `.zvi`
