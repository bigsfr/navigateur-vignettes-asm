; ============================================================================
; svg.inc - decodeur/rasteriseur SVG 100% assembleur maison, Haswell x86-64
; Aucun appel externe, aucune librairie, aucune globale mutable (les tables
; ci-dessous sont en lecture seule) : fonction pure memoire -> BGRA,
; thread-safe, registres preserves rbx,rbp,rdi,rsi,r12-r15, rsp%16==0
; avant chaque call interne.
;
; Interface (identique aux autres decodeurs de decoders.inc/webp.inc) :
;   DecodeSvgNative(rcx=buf, rdx=len, r8d=thumbSize boite max, r9=info)
;   info : +0 srcW +4 srcH +8 outW +12 outH (dwords)
;          +16 outPtr (BGRA) +24 workPtr +32 workSize (qwords)
;          +40 scaleDenom (=1) +44 format (='S') +48 outCap
;          +56 workNeeded (pose dans tous les cas ou les dims sont connues)
;          +64 detail (code raison SVG ci-dessous, 0 si ok)
;          +88 diag0 (racine/encodage, voir docs/SVG-V84.md : 1..5)
;   Retour eax : 1 ok, 0 echec (parse/limite/dims), 2 outCap insuffisant
;                (srcW/H et outW/H poses), 3 workSize insuffisant
;                (workNeeded pose, reessayer depuis le debut),
;                4 non supporte propre (detail = raison, sortie indefinie)
;   detail : 0 aucun, 1 parse XML/structure, 2 racine svg/dimensions
;            invalides, 3 limite anti-amplification, 4 texte non
;              supporte (textPath),
;            5 paint-server url() (pattern hors sous-ensemble/introuvable
;              sans repli couleur),
;            6 filtre non feGaussianBlur/mask/marker/clip-filter sur
;              enfant de clipPath,
;            7 image non embarquee (externe http/fichier), format
;              embarque inconnu (WebP...), corrompue ou trop grande
;              (data decodee > 6 Mio, > 4 Mpx, work decodeur > 18 Mio),
;            8 use externe/introuvable/cycle/trop profond,
;            9 feuille CSS hors du sous-ensemble de classes V84,
;            10 historique : animation/script/foreignObject/switch
;              sont desormais rendus statiquement (voir Couvert),
;              ce detail n'est plus emis,
;            11 propriete non supportee (vector-effect, dasharray
;              de plus de 32 valeurs),
;            15 syntaxe geometrie/transform/path invalide (retour 0).
;
; Sortie : fit EXACT dans la boite thumbSize (ratio du viewport preserve,
; le grand cote = thumbSize, l'autre arrondi, min 1). Le vectoriel est
; donc upscale si l'intrinseque est plus petit que la boite (net, aucun
; flou) ; thumbSize<=0 -> 256, thumbSize>1024 -> plafonne a 1024.
; srcW/srcH = taille intrinseque arrondie (width/height, sinon viewBox,
; sinon 300x150). Fond transparent.
; Alpha : BGRA alpha DROIT (non premultiplie), comme PNG/GIF/WebP du
; projet (canaux independants, MakeThumb interpole par canal). En interne
; accumulation premultipliee float source-over, depremultiplication a la
; sortie ; pixel transparent = 0x00000000.
; Anti-aliasing : supersampling 4x4 par scanline (16 echantillons/pixel,
; couverture comptee), rasterisation directe a la taille vignette.
;
; Couvert : XML tolerant (BOM, prolog, commentaires, DOCTYPE+subset,
; CDATA, namespaces prefixes, attributs '/" /sans guillemets, entites
; ignorees dans le texte et &...; tolerees dans les valeurs), svg
; width/height/viewBox/preserveAspectRatio (meet/slice/none, alignements),
; svg imbrique, symbol via use, g/a, defs/title/desc/metadata ignores,
; rect (rx/ry), circle, ellipse, line, polyline, polygon, path
; M L H V C S Q T A Z absolus/relatifs/implicites/flags d'arc colles,
; fill/stroke (#rgb #rgba #rrggbb #rrggbbaa, rgb()/rgba() entiers et %,
; hsl()/hsla(), noms CSS de base+usuels, none, transparent, currentColor
; via color, url() avec repli couleur, inherit), fill-opacity,
; stroke-opacity, opacity (multipliee en descendant l'arbre : approxime
; l'opacite de groupe, sans isolation hors-ecran), stroke-width (unites
; px/pt/pc/mm/cm/in/em/rem/ex/q et %), linecap butt/round/square,
; linejoin miter/round/bevel, stroke-miterlimit, fill-rule
; nonzero/evenodd, style="" (prioritaire sur les attributs de
; presentation, !important tolere), heritage fill/stroke/opacites/
; stroke-width/linecap/linejoin/fill-rule/color/visibility via g,
; display:none, visibility:hidden, paint-order stroke, transforms
; translate/scale/rotate(+centre)/skewX/skewY/matrix sur g et formes
; (attribut et style), use interne (#id, x/y/width/height, cycles bornes),
; linearGradient/radialGradient reference en fill/stroke (objectBoundingBox et
; userSpaceOnUse, x1/y1/x2/y2 %, gradientTransform, spreadMethod
; pad/reflect/repeat, stops offset/stop-color/stop-opacity, heritage
; href/xlink:href des attributs ET des stops, interpolation RGBA droit,
; repli couleur si reference invalide, sans stops = peinture none),
; clipPath reference sur forme/g/use/svg/symbol/racine (userSpaceOnUse
; et objectBoundingBox, transform du clipPath, enfants formes/g/use,
; clip-rule, union des enfants, intersection des clips imbriques au
; niveau echantillon 4x4, reference invalide = clip ignore),
; stroke-dasharray/dashoffset (motif impair duplique, zero = point
; selon linecap, redemarrage par sous-chemin, motif trop fin pour la
; vignette = trait plein a alpha module par le rapport cyclique),
; texte text/tspan/a (police vectorielle embarquee Noto Sans
; Regular/Bold, SIL OFL 1.1, contours aplatis table lecture seule :
; ASCII + Latin-1 + ponctuation usuelle, .notdef sinon, entites XML
; et Latin-1 nommees, UTF-8, espaces collapses, x/y/dx/dy/rotate,
; text-anchor, font-size unites/%/em/mots-cles, font-weight bold,
; font-style oblique synthetique, dominant-baseline middle/hanging,
; fill/stroke/gradient/clip/filter comme les formes),
; filter reference feGaussianBlur (chaine de blurs combines en
; quadrature, stdDeviation 1 ou 2 valeurs, filterUnits et
; primitiveUnits, region x/y/width/height, heritage href, isolation
; hors-ecran puis composition, clip applique APRES le filtre,
; transparent hors canvas, reference invalide = filtre ignore),
; image embarquee data: URI (base64 ou percent, href/xlink:href,
; PNG/JPEG/GIF decodes par les decodeurs maison de decoders.inc -
; svg.inc doit donc etre inclus APRES decoders.inc et jpeg-perf,
; comme dans main.asm - x/y/width/height unites et %, absent =
; intrinseque ou ratio conserve, preserveAspectRatio meet/slice/
; none + alignements, transforms quelconques par inverse par pixel,
; couverture des bords 4x4, clip/filter/opacity/visibility comme
; une forme, mip box 2x2 premultiplie en place jusqu'a echelle
; device >= 0,5 puis bilineaire premultiplie, image-rendering
; pixelated/optimizeSpeed/crisp-edges = plus proche voisin sans
; mip, cache 1 entree sur href exact + niveau + thumb JPEG pour
; les repetitions SweetHome3D, contenu de repli ignore, image
; dans clipPath ignoree, hors canvas/opacity 0/hidden = rien sans
; decodage), rendu statique : script/animation (animate,
; animateTransform, animateMotion, animateColor, set, mpath) et
; foreignObject ignores (valeurs de base, comme librsvg), switch
; = premier enfant seulement.
; Motif natif : userSpaceOnUse, largeur/hauteur simples, origine 0,
; patternTransform et href interne borne, un rect plein sans stroke,
; masque AA 4x4 combine au masque de forme.
; Non supporte (retour 4) : textPath, image externe ou format
; embarque autre que PNG/JPEG/GIF (detail 7), radialGradient fr non nul,
; patterns hors sous-ensemble, mask/markers references, primitives de filtre autres
; que feGaussianBlur (detail 6), filtre imbrique dans un element
; deja filtre (6), clip/filter sur enfant de clipPath (6), clip
; objectBoundingBox sur conteneur sans bbox (6), use externe,
; feuilles de style hors du sous-ensemble V84 (voir docs/SVG-V84.md).
; Approximations assumees : texte sans hinting ni kerning, une seule
; famille (sans), anchor par premier run du chunk, letter-spacing et
; textLength ignores, jointure dash aux coutures de sous-chemin
; ferme approximee par les caps, flou gaussien par 3 boites
; separables (sigma device axe-aligne, correlation de rotation
; ignoree, edgeMode duplicate seulement approxime a la frontiere de
; region), region de filtre objectBoundingBox sur conteneur = pleine
; toile, gradient degenere = dernier stop (spec SVG 1.1, librsvg
; donne une couleur intermediaire), heritage des enfants de clipPath
; depuis l'etat referent. Les elements
; inconnus et les definitions non referencees (defs, gradient non
; reference...) sont ignores sans echec. Une valeur de presentation
; invalide est ignoree (regle CSS), pas fatale.
; Limites anti-amplification : fichier <= 16 Mio, profondeur <= 63,
; formes <= 10000, elements rendus <= 100000 (use exponentiels),
; points aplanis par forme <= 65536 et au total
; <= 2000000, sous-chemins <= 8192/forme, ids <= 1024, use <= 16,
; stops <= 256, profondeur de clip <= 8, chaines href gradient/filtre
; <= 8, sigma device plafonne a 4096 px,
; budget de rasterisation borne (retour 0, detail 3 au-dela),
; tri des intersections en fusion O(n log n), modulo HSL en O(1),
; repli url() iteratif (aucune recursion non bornee).
; workNeeded = 39*outW*outH (accum 16 + iso filtre 16 + echantillons
; clip 2+2+2 + couverture 1 o/px) + ~9,1 Mio fixes (polygones,
; intersections+tampon tri, etats, ids, stops, sauvegarde geometrie),
; arrondi par region a 64 o. Si la sous-chaine "image" (insensible
; a la casse) apparait dans le fichier, +40 Mio de regions image
; (data 6 + pixels 16 + work decodeur 18 Mio) : un seul grow par
; thread, workNeeded inchange pour les SVG sans image. Formule
; exacte dans le code.
; Budget dur (info+72 unites, +80 deadline rdtsc, detail 33) :
; charge proportionnelle aussi pour les passes plein-canvas de
; recomposition du masque clip, le memcmp du cache image, le
; decodage base64/percent, les pixels decodes et le composite
; image ; budget/deadline partages transmis au decodeur embarque
; et relus dans tous les cas. Balayage des balises et des valeurs
; quotees en SWAR 8 octets borne au buffer (base64/path longs).
; ============================================================================
%ifndef SVG_INC_INCLUDED
%define SVG_INC_INCLUDED

%define SVG_MAX_FILE   16777216
%define SVG_MAX_PTS    65536
%define SVG_MAX_PTS2   131072
%define SVG_MAX_SUB    8192
%define SVG_MAX_SUB2   16384
%define SVG_MAX_DEPTH  63
%define SVG_MAX_IDS    1024
%define SVG_SLOT_SIZE  1152
%define SVG_IMG_DATA_CAP 6291456
%define SVG_IMG_PIX_CAP 16777216
%define SVG_IMG_WORK_CAP 18874368
%define SVG_STATE_SIZE 384

; contexte (sur la pile de DecodeSvgNative, pointe par rbx)
%define CTX_BUF      0
%define CTX_LEN      8
%define CTX_POS      16
%define CTX_INFO     24
%define CTX_THUMB    32
%define CTX_OUTW     40
%define CTX_OUTH     48
%define CTX_VPW      56
%define CTX_VPH      64
%define CTX_HASVB    104
%define CTX_ERRRET   112
%define CTX_ERRDET   120
%define CTX_DEPTH    128
%define CTX_SHAPES   136
%define CTX_TOTPTS   144
%define CTX_WORK     152
%define CTX_ACCUM    160
%define CTX_COVER    168
%define CTX_PTS      176
%define CTX_PTS2     184
%define CTX_SUB      192
%define CTX_SUB2     200
%define CTX_INTER    208
%define CTX_STATE    216
%define CTX_SLOTS    224
%define CTX_IDS      232
%define CTX_NIDS     240
%define CTX_USEDEPTH 248
%define CTX_NPTS     256
%define CTX_NSUB     264
%define CTX_NPTS2    272
%define CTX_NSUB2    280
%define CTX_CURX     288
%define CTX_CURY     296
%define CTX_STARTX   304
%define CTX_STARTY   312
%define CTX_PCTRX    320
%define CTX_PCTRY    328
%define CTX_PREVCMD  336
%define CTX_HASCUR   344
%define CTX_PAINTR   352
%define CTX_PAINTG   360
%define CTX_PAINTB   368
%define CTX_PAINTA   376
%define CTX_BBX0     384
%define CTX_BBY0     392
%define CTX_BBX1     400
%define CTX_BBY1     408
%define CTX_DIAG     416
%define CTX_RASTERULE 424
%define CTX_TMPD     432
%define CTX_TMPI     688
%define CTX_SPTR     944
%define CTX_SLEN     952
%define CTX_VPTR     976
%define CTX_VEND     984
%define CTX_NUM      992
%define CTX_NUMOK    1000
%define CTX_COLR     1008
%define CTX_COLG     1016
%define CTX_COLB     1024
%define CTX_COLA     1032
%define CTX_COLKIND  1040
%define CTX_MTMP     1048
%define CTX_MTMP2    1096
%define CTX_NAMEPTR  1144
%define CTX_NAMELEN  1152
%define CTX_TAGPOS   1160
%define CTX_SELFCLOSE 1168
%define CTX_ENDTAG   1176
%define CTX_LENPCT   1192
%define CTX_PARENTMAT 1208
%define CTX_APPLYSTYLE 1256
%define CTX_STYLETRDONE 1264
%define CTX_USEW     1272
%define CTX_USEH     1280
%define CTX_USEFLAG  1288
%define CTX_USESTACK 1296
%define CTX_CURSLOTS 1424
%define CTX_PATHOPEN 1432
%define CTX_SCALEAPP 1440
%define CTX_PCTW     1448
%define CTX_PCTH     1456
%define CTX_ERRFLAG  1464
%define CTX_SH       1472
%define CTX_SKIPCHECK 1480
%define CTX_RASTERCOST 1488
%define CTX_ELEMENTS 1496
%define CTX_BUDGET 1504
%define CTX_DEADLINE 1512
%define CTX_PAINTMODE 1520
%define CTX_GRADA     1528
%define CTX_GRADB     1536
%define CTX_GRADC     1544
%define CTX_GRADSPREAD 1552
%define CTX_NSTOPS    1560
%define CTX_COLIDPTR  1568
%define CTX_COLIDLEN  1576
%define CTX_COLFBKIND 1584
%define CTX_CLIPDEPTH 1592
%define CTX_CLIPMODE  1600
%define CTX_FILTERDEPTH 1608
%define CTX_RASTERBITS 1616
%define CTX_RASTERCOMP 1624
%define CTX_RASTERZERO 1632
%define CTX_BITSDST   1640
%define CTX_USECLIPMASK 1648
%define CTX_SHAPEBBOX 1656
%define CTX_HASBBOX   1688
%define CTX_BUILDONLY 1696
%define CTX_DEFSOTS   1704
%define CTX_STOPS     1712
%define CTX_SAMPLES   1720
%define CTX_CLIPMASK  1728
%define CTX_CLIPTEMP  1736
%define CTX_ISO       1744
%define CTX_CLIPSTACK 1752
%define CTX_BLURTMP   1760
%define CTX_GEOMSAVE  1768
%define CTX_ROOTSLOTS 4096
%define CTX_TEXTX     3720
%define CTX_TEXTY     3728
%define CTX_TEXTROT   3736
%define CTX_TEXTCHUNK 3744
%define CTX_DASHN     3104
%define CTX_DASHPERIOD 3112
%define CTX_DASHDUTY  3120
%define CTX_DASHMODE  3128
%define CTX_DASHSAVENPTS 3136
%define CTX_DASHSAVENSUB 3144
%define CTX_DASHSAVETOT  3152
%define CTX_DASHVALS  3200
%define CTX_PARENTFS  3712
%define CTX_IMGDATA   1776
%define CTX_IMGPIX    1784
%define CTX_IMGWORK   1792
%define CTX_IMGCACHEPTR 1800
%define CTX_IMGCACHELEN 1808
%define CTX_IMGCACHEW 1816
%define CTX_IMGCACHEH 1824
%define CTX_IMGCACHELEVEL 1832
%define CTX_IMGCACHEOK 1840
%define CTX_IMGPRESENT 1848
%define CTX_IMGCACHESRCW 1856
%define CTX_IMGCACHESRCH 1864
%define CTX_IMGCACHEOW 1872
%define CTX_IMGCACHEOH 1880
%define CTX_IMGCACHETHUMB 1888
%define CTX_IMGCACHEFMT 1896
%define CTX_GRADKIND 1904 ; 0 linear, 1 radial
%define CTX_GRADX    1912 ; inverse normalized circle X affine (3 doubles)
%define CTX_GRADY    1936 ; inverse normalized circle Y affine (3 doubles)
%define CTX_GRADFX   1960
%define CTX_GRADFY   1968
%define CTX_GRADFDEN 1976
%define CTX_CSSTAB84  2016
%define CTX_CSSNDECL84 2024
%define CTX_CSSREADY84 2032
%define CTX_CSSBAD84 2040
%define CTX_CSSNSHEET84 2048
%define CTX_CSSSHEET84 2056 ; 16 qwords
%define CTX_ROOTNSBAD84 2184
%define CTX_PATRECT 1984 ; normalized x0,y0,x1,y1

; etat graphique (pile d'etats dans work, 256 o par niveau)
%define ST_MAT      0
%define ST_FILL     48
%define ST_FILLK    80
%define ST_STROKE   88
%define ST_STROKEK  120
%define ST_FOP      128
%define ST_SOP      136
%define ST_OP       144
%define ST_SW       152
%define ST_COLOR    160
%define ST_RULE     192
%define ST_CAP      200
%define ST_JOIN     208
%define ST_MITER    216
%define ST_VIS      224
%define ST_PAINTORD 232
%define ST_DISPLAY  240
%define ST_FILLGRAD 256
%define ST_FILLGRADLEN 264
%define ST_STROKEGRAD 272
%define ST_STROKEGRADLEN 280
%define ST_CLIPPTR  288
%define ST_CLIPLEN  296
%define ST_FILTERPTR 304
%define ST_FILTERLEN 312
%define ST_CLIPRULE 320
%define ST_FILLFB   328
%define ST_STROKEFB 336
%define ST_DASHPTR  344
%define ST_DASHLEN  352
%define ST_DASHOFF  360
%define ST_FONTSIZE 368
%define ST_TEXTFLAGS 376
; TEXTFLAGS : bits0-1 anchor (0 start 1 middle 2 end), bit2 bold,
; bit3 italic, bits4-5 baseline (0 alphabetic 1 middle 2 hanging)

; slots d'attributs (48 slots ptr+len = 768 o par niveau)
%define SL_TRANSFORM 0
%define SL_FILL      1
%define SL_STROKE    2
%define SL_FOP       3
%define SL_SOP       4
%define SL_OP        5
%define SL_SW        6
%define SL_CAP       7
%define SL_JOIN      8
%define SL_MITER     9
%define SL_RULE      10
%define SL_STYLE     11
%define SL_DISPLAY   12
%define SL_VIS       13
%define SL_COLOR     14
%define SL_PAINTORD  15
%define SL_X         16
%define SL_Y         17
%define SL_W         18
%define SL_H         19
%define SL_RX        20
%define SL_RY        21
%define SL_CX        22
%define SL_CY        23
%define SL_R         24
%define SL_X1        25
%define SL_Y1        26
%define SL_X2        27
%define SL_Y2        28
%define SL_POINTS    29
%define SL_D         30
%define SL_VIEWBOX   31
%define SL_PAR       32
%define SL_HREF      33
%define SL_ID        34
%define SL_DASH      36
%define SL_FILTER    37
%define SL_CLIP      38
%define SL_MASK      39
%define SL_MARKER    40
%define SL_VECTOREFF 41
%define SL_CLIPRULE 42
%define SL_OFFSET   43
%define SL_STOPCOLOR 44
%define SL_STOPOP   45
%define SL_GRADUNITS 46
%define SL_GRADTR   47
%define SL_SPREAD   48
%define SL_CLIPUNITS 49
%define SL_FILTERUNITS 50
%define SL_PRIMUNITS 51
%define SL_STDDEV   52
%define SL_IN       53
%define SL_EDGEMODE 54
%define SL_RESULT   55
%define SL_ROTATE   35
%define SL_DASHOFF  56
%define SL_FONTSIZE 57
%define SL_TEXTANCHOR 58
%define SL_FONTWEIGHT 59
%define SL_FONTSTYLE 60
%define SL_DOMBASE  61
%define SL_DX       62
%define SL_DY       63
%define SL_IMGRENDER 64
%define SL_FX 65
%define SL_FY 66
%define SL_FR 67
%define SL_PATUNITS 68
%define SL_PATCONTENT 69
%define SL_PATTR 70
%define SL_CLASS84 71

section .data
align 8
svg_d0    dq 0.0
svg_d1    dq 1.0
svg_d2    dq 2.0
svg_d05   dq 0.5
svg_d025  dq 0.25
svg_d035  dq 0.35
svg_d021  dq 0.21
svg_d027  dq 0.27
svg_d08   dq 0.8
svg_d06   dq 0.6
svg_d008  dq 0.08
svg_d052  dq 0.52
svg_d07   dq 0.7
svg_d256  dq 256.0
svg_d1000 dq 1000.0
svg_d4    dq 4.0
svg_d10   dq 10.0
svg_d100  dq 100.0
svg_d255  dq 255.0
svg_d360  dq 360.0
svg_d180  dq 180.0
svg_d90   dq 90.0
svg_dpi   dq 3.141592653589793
svg_d2pi  dq 6.283185307179586
svg_deg2rad dq 0.017453292519943295
svg_rad2deg dq 57.29577951308232
svg_d1e12 dq 1.0e12
svg_d2p40 dq 1099511627776.0
svg_dn2p40 dq -1099511627776.0
svg_dinf dq 0x7ff0000000000000
svg_dninf dq 0xfff0000000000000
svg_dm1e12 dq -1.0e12
svg_d1e_9 dq 1.0e-9
svg_d23   dq 0.6666666666666666
svg_d16   dq 16.0
svg_d300  dq 300.0
svg_d150  dq 150.0
svg_absmask dq 0x7fffffffffffffff
svg_f1    dd 1.0
svg_f05   dd 0.5
svg_f255  dd 255.0
svg_f255inv dd 0.00392156862745098
svg_f16   dd 16.0
; noms
svg_s_svg db "svg",0
svg_s_none db "none",0
svg_s_inherit db "inherit",0
svg_s_transparent db "transparent",0
svg_s_currentcolor db "currentcolor",0
svg_s_url db "url(",0
svg_s_rgb db "rgb(",0
svg_s_rgba db "rgba(",0
svg_s_hsl db "hsl(",0
svg_s_hsla db "hsla(",0
svg_s_butt db "butt",0
svg_s_round db "round",0
svg_s_square db "square",0
svg_s_miter db "miter",0
svg_s_bevel db "bevel",0
svg_s_evenodd db "evenodd",0
svg_s_hidden db "hidden",0
svg_s_collapse db "collapse",0
svg_s_slice db "slice",0
svg_s_xmin db "xmin",0
svg_s_xmax db "xmax",0
svg_s_ymin db "ymin",0
svg_s_ymax db "ymax",0
svg_s_important db "important",0
svg_s_translate db "translate",0
svg_s_scale db "scale",0
svg_s_rotate db "rotate",0
svg_s_skewx db "skewx",0
svg_s_skewy db "skewy",0
svg_s_matrix db "matrix",0
svg_s_fill db "fill",0
svg_s_stroke db "stroke",0
svg_s_color db "color",0
svg_s_fop db "fill-opacity",0
svg_s_sop db "stroke-opacity",0
svg_s_op db "opacity",0
svg_s_sw db "stroke-width",0
svg_s_cap db "stroke-linecap",0
svg_s_join db "stroke-linejoin",0
svg_s_miterlim db "stroke-miterlimit",0
svg_s_rule db "fill-rule",0
svg_s_display db "display",0
svg_s_vis db "visibility",0
svg_s_paintord db "paint-order",0
svg_s_transform db "transform",0
svg_s_dash db "stroke-dasharray",0
svg_s_dashoff db "stroke-dashoffset",0
svg_s_fontsize db "font-size",0
svg_s_textanchor db "text-anchor",0
svg_s_fontweight db "font-weight",0
svg_s_fontstyle db "font-style",0
svg_s_dombase db "dominant-baseline",0
svg_s_alignbase db "alignment-baseline",0
svg_s_dx db "dx",0
svg_s_dy db "dy",0
svg_s_middle db "middle",0
svg_s_end db "end",0
svg_s_bold db "bold",0
svg_s_bolder db "bolder",0
svg_s_lighter db "lighter",0
svg_s_normal db "normal",0
svg_s_italic db "italic",0
svg_s_oblique db "oblique",0
svg_s_central db "central",0
svg_s_hanging db "hanging",0
svg_s_xxsmall db "xx-small",0
svg_s_xsmall db "x-small",0
svg_s_small db "small",0
svg_s_medium db "medium",0
svg_s_large db "large",0
svg_s_xlarge db "x-large",0
svg_s_xxlarge db "xx-large",0
svg_s_smaller db "smaller",0
svg_s_larger db "larger",0
align 8
svg_fontsize_kw:
    dq svg_s_xxsmall,9
    dq svg_s_xsmall,10
    dq svg_s_small,13
    dq svg_s_medium,16
    dq svg_s_large,18
    dq svg_s_xlarge,24
    dq svg_s_xxlarge,32
    dq svg_s_smaller,-1
    dq svg_s_larger,-2
    dq 0,0
svg_s_filter db "filter",0
svg_s_clip db "clip-path",0
svg_s_mask db "mask",0
svg_s_marker db "marker",0
svg_s_vectoreff db "vector-effect",0
svg_s_style db "style",0
svg_s_href db "href",0
svg_s_id db "id",0
svg_s_x db "x",0
svg_s_y db "y",0
svg_s_width db "width",0
svg_s_height db "height",0
svg_s_rx db "rx",0
svg_s_ry db "ry",0
svg_s_cx db "cx",0
svg_s_cy db "cy",0
svg_s_r db "r",0
svg_s_x1 db "x1",0
svg_s_y1 db "y1",0
svg_s_x2 db "x2",0
svg_s_y2 db "y2",0
svg_s_points db "points",0
svg_s_d db "d",0
svg_s_viewbox db "viewbox",0
svg_s_par db "preserveaspectratio",0
svg_s_markerstart db "marker-start",0
svg_s_markermid db "marker-mid",0
svg_s_markerend db "marker-end",0
svg_s_cliprule db "clip-rule",0
svg_s_offset db "offset",0
svg_s_stopcolor db "stop-color",0
svg_s_stopop db "stop-opacity",0
svg_s_patunits db "patternunits",0
svg_s_patcontent db "patterncontentunits",0
svg_s_pattr db "patterntransform",0
svg_s_strokenone db "stroke:none",0
svg_s_fx db "fx",0
svg_s_fy db "fy",0
svg_s_fr db "fr",0
svg_d0999999 dq 0.999999
svg_s_gradunits db "gradientunits",0
svg_s_gradtr db "gradienttransform",0
svg_s_spread db "spreadmethod",0
svg_s_clipunits db "clippathunits",0
svg_s_filterunits db "filterunits",0
svg_s_primunits db "primitiveunits",0
svg_s_stddev db "stddeviation",0
svg_s_in db "in",0
svg_s_edgemode db "edgemode",0
svg_s_result db "result",0
svg_s_userspace db "userspaceonuse",0
svg_s_bboxunits db "objectboundingbox",0
svg_s_pad db "pad",0
svg_s_reflect db "reflect",0
svg_s_repeat db "repeat",0
svg_s_stop db "stop",0
svg_s_feblur db "fegaussianblur",0
svg_s_sourcegraphic db "sourcegraphic",0
svg_s_duplicate db "duplicate",0
svg_s_imgrender db "image-rendering",0
svg_s_pixelated db "pixelated",0
svg_s_crispspeed db "optimizespeed",0
svg_s_crispedges db "crisp-edges",0
svg_s_data db "data:",0
svg_s_base64 db ";base64",0
; table attribut -> slot : paires (nom, slot), 0 termine
align 8
svg_attr_table:
    dq svg_s_transform, SL_TRANSFORM
    dq svg_s_fill, SL_FILL
    dq svg_s_stroke, SL_STROKE
    dq svg_s_fop, SL_FOP
    dq svg_s_sop, SL_SOP
    dq svg_s_op, SL_OP
    dq svg_s_sw, SL_SW
    dq svg_s_cap, SL_CAP
    dq svg_s_join, SL_JOIN
    dq svg_s_miterlim, SL_MITER
    dq svg_s_rule, SL_RULE
    dq svg_s_style, SL_STYLE
    dq svg_s_display, SL_DISPLAY
    dq svg_s_vis, SL_VIS
    dq svg_s_color, SL_COLOR
    dq svg_s_paintord, SL_PAINTORD
    dq svg_s_x, SL_X
    dq svg_s_y, SL_Y
    dq svg_s_width, SL_W
    dq svg_s_height, SL_H
    dq svg_s_rx, SL_RX
    dq svg_s_ry, SL_RY
    dq svg_s_cx, SL_CX
    dq svg_s_cy, SL_CY
    dq svg_s_r, SL_R
    dq svg_s_x1, SL_X1
    dq svg_s_y1, SL_Y1
    dq svg_s_x2, SL_X2
    dq svg_s_y2, SL_Y2
    dq svg_s_points, SL_POINTS
    dq svg_s_d, SL_D
    dq svg_s_viewbox, SL_VIEWBOX
    dq svg_s_par, SL_PAR
    dq svg_s_href, SL_HREF
    dq svg_s_id, SL_ID
    dq svg_s_dash, SL_DASH
    dq svg_s_filter, SL_FILTER
    dq svg_s_clip, SL_CLIP
    dq svg_s_mask, SL_MASK
    dq svg_s_marker, SL_MARKER
    dq svg_s_markerstart, SL_MARKER
    dq svg_s_markermid, SL_MARKER
    dq svg_s_markerend, SL_MARKER
    dq svg_s_vectoreff, SL_VECTOREFF
    dq svg_s_cliprule, SL_CLIPRULE
    dq svg_s_offset, SL_OFFSET
    dq svg_s_stopcolor, SL_STOPCOLOR
    dq svg_s_stopop, SL_STOPOP
    dq svg_s_gradunits, SL_GRADUNITS
    dq svg_s_gradtr, SL_GRADTR
    dq svg_s_spread, SL_SPREAD
    dq svg_s_clipunits, SL_CLIPUNITS
    dq svg_s_filterunits, SL_FILTERUNITS
    dq svg_s_primunits, SL_PRIMUNITS
    dq svg_s_stddev, SL_STDDEV
    dq svg_s_in, SL_IN
    dq svg_s_edgemode, SL_EDGEMODE
    dq svg_s_result, SL_RESULT
    dq svg_s_dashoff, SL_DASHOFF
    dq svg_s_fontsize, SL_FONTSIZE
    dq svg_s_textanchor, SL_TEXTANCHOR
    dq svg_s_fontweight, SL_FONTWEIGHT
    dq svg_s_fontstyle, SL_FONTSTYLE
    dq svg_s_dombase, SL_DOMBASE
    dq svg_s_alignbase, SL_DOMBASE
    dq svg_s_dx, SL_DX
    dq svg_s_dy, SL_DY
    dq svg_s_rotate, SL_ROTATE
    dq svg_s_imgrender, SL_IMGRENDER
    dq svg_s_fx, SL_FX
    dq svg_s_fy, SL_FY
    dq svg_s_fr, SL_FR
    dq svg_s_patunits, SL_PATUNITS
    dq svg_s_patcontent, SL_PATCONTENT
    dq svg_s_pattr, SL_PATTR
    dq svg_css_class84, SL_CLASS84
    dq 0,0
; table slots de presentation a appliquer : (slot, nom canonique)
; color d'abord (currentColor du meme element), transform avant style
svg_apply_table:
    dq SL_COLOR, svg_s_color
    dq SL_FILL, svg_s_fill
    dq SL_STROKE, svg_s_stroke
    dq SL_FOP, svg_s_fop
    dq SL_SOP, svg_s_sop
    dq SL_OP, svg_s_op
    dq SL_SW, svg_s_sw
    dq SL_CAP, svg_s_cap
    dq SL_JOIN, svg_s_join
    dq SL_MITER, svg_s_miterlim
    dq SL_RULE, svg_s_rule
    dq SL_DISPLAY, svg_s_display
    dq SL_VIS, svg_s_vis
    dq SL_PAINTORD, svg_s_paintord
    dq SL_CLIPRULE, svg_s_cliprule
    dq SL_DASH, svg_s_dash
    dq SL_DASHOFF, svg_s_dashoff
    dq SL_FONTSIZE, svg_s_fontsize
    dq SL_TEXTANCHOR, svg_s_textanchor
    dq SL_FONTWEIGHT, svg_s_fontweight
    dq SL_FONTSTYLE, svg_s_fontstyle
    dq SL_DOMBASE, svg_s_dombase
    dq SL_FILTER, svg_s_filter
    dq SL_CLIP, svg_s_clip
    dq SL_MASK, svg_s_mask
    dq SL_MARKER, svg_s_marker
    dq SL_VECTOREFF, svg_s_vectoreff
    dq SL_TRANSFORM, svg_s_transform
    dq -1,0
; categories d'elements : 1 conteneur, 2 svg, 3 symbol, 4 ignore,
; 10 rect,11 circle,12 ellipse,13 line,14 polyline,15 polygon,16 path,
; 20 use, 21 texte, 22 image, 23 style, 25 switch (1er enfant)
; script/foreignObject/animation = ignores (rendu statique, detail 10
; historique : plus emis, comme librsvg)
svg_s_g db "g",0
svg_s_a db "a",0
svg_s_symbol db "symbol",0
svg_s_defs db "defs",0
svg_s_title db "title",0
svg_s_desc db "desc",0
svg_s_metadata db "metadata",0
svg_s_lingrad db "lineargradient",0
svg_s_radgrad db "radialgradient",0
svg_s_pattern db "pattern",0
svg_s_clippath db "clippath",0
svg_s_markerel db "marker",0
svg_s_view db "view",0
svg_s_font db "font",0
svg_s_rect db "rect",0
svg_s_circle db "circle",0
svg_s_ellipse db "ellipse",0
svg_s_line db "line",0
svg_s_polyline db "polyline",0
svg_s_polygon db "polygon",0
svg_s_path db "path",0
svg_s_use db "use",0
svg_s_text db "text",0
svg_s_tspan db "tspan",0
svg_s_textpath db "textpath",0
svg_s_image db "image",0
svg_s_script db "script",0
svg_s_foreign db "foreignobject",0
svg_s_animate db "animate",0
svg_s_animtr db "animatetransform",0
svg_s_animmo db "animatemotion",0
svg_s_animco db "animatecolor",0
svg_s_set db "set",0
svg_s_switch db "switch",0
svg_s_mpath db "mpath",0
align 8
svg_elem_table:
    dq svg_s_g,1
    dq svg_s_a,1
    dq svg_s_svg,2
    dq svg_s_symbol,3
    dq svg_s_defs,4
    dq svg_s_title,4
    dq svg_s_desc,4
    dq svg_s_metadata,4
    dq svg_s_lingrad,4
    dq svg_s_radgrad,4
    dq svg_s_pattern,4
    dq svg_s_filter,4
    dq svg_s_clippath,4
    dq svg_s_mask,4
    dq svg_s_markerel,4
    dq svg_s_view,4
    dq svg_s_font,4
    dq svg_s_rect,10
    dq svg_s_circle,11
    dq svg_s_ellipse,12
    dq svg_s_line,13
    dq svg_s_polyline,14
    dq svg_s_polygon,15
    dq svg_s_path,16
    dq svg_s_use,20
    dq svg_s_text,21
    dq svg_s_tspan,21
    dq svg_s_textpath,21
    dq svg_s_image,22
    dq svg_s_style,23
    dq svg_s_script,4
    dq svg_s_foreign,4
    dq svg_s_animate,4
    dq svg_s_animtr,4
    dq svg_s_animmo,4
    dq svg_s_animco,4
    dq svg_s_set,4
    dq svg_s_switch,25
    dq svg_s_mpath,4
    dq 0,0
; couleurs nommees : nom,0,R,G,B (lecture seule)
svg_color_table:
    db "black",0,0,0,0
    db "silver",0,192,192,192
    db "gray",0,128,128,128
    db "grey",0,128,128,128
    db "white",0,255,255,255
    db "maroon",0,128,0,0
    db "red",0,255,0,0
    db "purple",0,128,0,128
    db "fuchsia",0,255,0,255
    db "magenta",0,255,0,255
    db "green",0,0,128,0
    db "lime",0,0,255,0
    db "olive",0,128,128,0
    db "yellow",0,255,255,0
    db "navy",0,0,0,128
    db "blue",0,0,0,255
    db "teal",0,0,128,128
    db "aqua",0,0,255,255
    db "cyan",0,0,255,255
    db "orange",0,255,165,0
    db "pink",0,255,192,203
    db "brown",0,165,42,42
    db "gold",0,255,215,0
    db "beige",0,245,245,220
    db "ivory",0,255,255,240
    db "coral",0,255,127,80
    db "salmon",0,250,128,114
    db "khaki",0,240,230,140
    db "lavender",0,230,230,250
    db "violet",0,238,130,238
    db "indigo",0,75,0,130
    db "crimson",0,220,20,60
    db "tomato",0,255,99,71
    db "turquoise",0,64,224,208
    db "skyblue",0,135,206,235
    db "steelblue",0,70,130,180
    db "seagreen",0,46,139,87
    db "forestgreen",0,34,139,34
    db "darkblue",0,0,0,139
    db "darkgreen",0,0,100,0
    db "darkred",0,139,0,0
    db "darkgray",0,169,169,169
    db "darkgrey",0,169,169,169
    db "lightgray",0,211,211,211
    db "lightgrey",0,211,211,211
    db "lightblue",0,173,216,230
    db "lightgreen",0,144,238,144
    db "hotpink",0,255,105,180
    db "deeppink",0,255,20,147
    db "royalblue",0,65,105,225
    db "midnightblue",0,25,25,112
    db "slategray",0,112,128,144
    db "slategrey",0,112,128,144
    db "dimgray",0,105,105,105
    db "dimgrey",0,105,105,105
    db "whitesmoke",0,245,245,245
    db "snow",0,255,250,250
    db "rebeccapurple",0,102,51,153
    db "limegreen",0,50,205,50
    db "springgreen",0,0,255,127
    db "goldenrod",0,218,165,32
    db "chocolate",0,210,105,30
    db "firebrick",0,178,34,34
    db "orchid",0,218,112,214
    db "plum",0,221,160,221
    db "tan",0,210,180,140
    db "darkgoldenrod",0,184,134,11
    db 0
; unites de longueur : nom,0, facteur double (aligne apres le nom+0 ? non :
; parcours sequentiel, le facteur est lu non aligne, x86 le permet)
svg_unit_table:
    db "px",0
    dq 1.0
    db "pt",0
    dq 1.3333333333333333
    db "pc",0
    dq 16.0
    db "mm",0
    dq 3.7795275590551185
    db "cm",0
    dq 37.79527559055118
    db "in",0
    dq 96.0
    db "em",0
    dq 16.0
    db "rem",0
    dq 16.0
    db "ex",0
    dq 8.0
    db "q",0
    dq 0.9448818897637795
    db 0
; ---- FONT TABLE (genere par tests/svg/gen_font_table.py) ----
; Noto Sans (c) The Noto Project Authors, SIL OFL 1.1.
; Index glyphe : 0..94 ASCII 32..126, 95..190 Latin-1
; 160..255, 191.. extras (voir SvgTextGlyphIndex).
; Format : dw avance/1000em, db ncontours, par contour
; db npts, dw x0,y0 (grille 256/em, y haut), deltas int8.
; reg : 204 glyphes, 14331 octets
svg_font_reg_off:
    dw 0,3,46,71,144,260,410,538,552,594,636,672,702,722,736,766
    dw 784,877,907,973,1077,1124,1194,1309,1333,1475,1594,1651,1700,1720,1745,1765
    dw 1854,2053,2098,2200,2272,2343,2375,2403,2485,2517,2551,2591,2627,2649,2707,2753
    dw 2850,2913,3016,3081,3175,3201,3259,3291,3353,3383,3407,3437,3463,3481,3507,3527
    dw 3541,3567,3664,3755,3821,3914,3999,4053,4174,4232,4269,4330,4374,4390,4482,4538
    dw 4627,4722,4813,4861,4947,5003,5059,5097,5165,5195,5251,5277,5359,5377,5459,5501
    dw 5504,5547,5625,5701,5790,5842,5867,6006,6047,6239,6324,6361,6379,6393,6584,6602
    dw 6675,6716,6770,6864,6890,6954,7008,7038,7084,7112,7185,7222,7307,7401,7552,7641
    dw 7709,7777,7855,7943,8026,8125,8176,8291,8346,8401,8466,8536,8593,8650,8717,8789
    dw 8872,8961,9081,9201,9331,9471,9606,9636,9746,9827,9908,9999,10095,10142,10209,10329
    dw 10449,10569,10699,10839,10974,11125,11285,11394,11502,11610,11728,11851,11890,11929,11978,12032
    dw 12147,12246,12358,12470,12592,12724,12851,12919,13019,13098,13177,13266,13360,13439,13540,13634
    dw 13723,13871,13933,13947,13963,13985,14007,14029,14066,14107,14145,14229
svg_font_reg_data:
    db 4,1,0,13,1,2,5,42,0,51,0,241,0,253,66,253,66,27,0,12,18,0,14,0
    db 2,8,3,5,11,4,11,252,4,251,1,248,255,248,252,251,245,251,245,5,253,5,152,1
    db 2,4,41,0,183,0,251,190,242,0,251,66,4,88,0,183,0,251,190,242,0,250,66,134
    db 2,2,28,123,0,112,0,248,215,35,0,0,239,218,0,245,202,238,0,10,54,220,0,246
    db 202,238,0,10,54,223,0,0,17,36,0,8,41,222,0,0,17,37,0,10,54,19,0,246
    db 202,37,0,10,54,17,0,246,202,33,0,0,239,4,60,0,71,0,37,0,8,41,219,0
    db 60,2,3,35,65,0,13,0,228,2,235,6,0,22,22,249,27,252,0,52,234,8,241,9
    db 247,13,253,16,3,17,10,13,16,8,20,4,0,22,16,0,0,234,25,253,20,250,249,237
    db 238,5,236,4,0,204,28,246,10,250,7,248,5,247,1,244,253,240,246,243,240,247,234,252
    db 0,227,240,0,9,65,0,152,0,244,254,247,252,252,250,254,248,1,247,5,249,8,251,13
    db 252,8,81,0,34,0,13,2,9,5,5,6,2,8,255,8,251,7,233,9,63,3,5,16
    db 50,0,185,0,17,253,12,244,7,238,2,232,254,232,249,238,244,244,239,253,240,3,244,12
    db 249,18,254,24,2,24,7,18,11,12,6,167,0,183,0,206,164,205,165,236,0,50,92,51
    db 91,14,50,0,169,0,248,254,250,248,252,243,255,238,1,238,4,243,6,248,8,254,11,4
    db 6,14,3,23,253,23,250,14,16,162,0,112,0,16,252,12,245,8,238,2,232,254,232,249
    db 238,244,244,239,252,240,4,244,12,249,18,253,24,3,24,6,18,12,11,14,162,0,96,0
    db 247,253,251,249,252,243,255,238,1,238,4,243,5,248,9,254,11,4,6,14,3,23,253,23
    db 250,13,220,2,3,34,78,0,186,0,18,253,14,248,9,244,3,239,254,241,248,244,230,235
    db 49,209,11,18,7,22,23,0,245,226,241,231,37,220,225,0,234,22,229,238,240,251,236,254
    db 232,4,238,9,244,16,253,22,2,17,8,14,13,12,16,10,241,20,250,11,255,14,3,16
    db 9,13,15,8,13,77,0,167,0,246,255,249,252,250,249,255,247,5,239,14,239,21,16,5
    db 9,2,9,254,9,252,6,248,5,11,67,0,87,0,234,240,250,246,254,243,2,244,8,246
    db 11,250,14,253,15,2,13,4,20,13,225,0,1,4,41,0,183,0,251,190,242,0,251,66
    db 44,1,1,18,10,0,70,0,3,31,6,29,12,28,17,25,21,0,240,231,245,228,249,226
    db 254,226,2,227,7,227,11,229,16,231,235,0,239,24,244,27,250,29,44,1,1,18,67,0
    db 70,0,253,226,249,227,245,229,239,232,235,0,15,25,12,27,7,29,2,29,254,30,249,30
    db 244,28,241,25,21,0,17,231,11,228,7,227,39,2,1,15,82,0,195,0,251,206,49,14
    db 4,233,209,252,30,215,234,244,235,45,236,211,233,12,30,41,209,4,4,23,49,242,250,50
    db 60,2,1,12,82,0,99,0,51,0,0,238,205,0,0,203,238,0,0,53,205,0,0,18
    db 51,0,0,53,18,0,12,1,1,7,49,0,27,0,247,226,243,226,239,0,8,32,5,31
    db 24,0,66,1,1,4,10,0,59,0,0,20,62,0,0,236,12,1,1,12,18,0,14,0
    db 2,8,3,5,11,4,11,252,4,251,1,248,255,248,252,251,245,251,245,5,253,5,116,1
    db 1,6,93,0,183,0,222,164,222,165,234,0,34,92,34,91,60,2,2,22,134,0,92,0
    db 254,228,252,233,248,237,244,243,241,247,236,253,237,3,241,9,244,13,245,30,253,40,1,27
    db 5,23,7,19,12,13,15,9,20,3,19,253,15,248,12,242,11,226,20,35,0,92,0,2
    db 223,7,232,7,246,9,250,13,254,12,2,10,6,7,10,7,24,2,33,254,32,249,24,249
    db 10,246,6,244,2,243,254,247,250,249,246,249,232,60,2,1,12,91,0,0,0,234,0,0
    db 64,0,64,0,17,1,14,248,249,248,249,237,240,244,15,49,39,19,0,60,2,1,30,133
    db 0,0,0,135,0,0,19,48,48,23,25,15,21,3,11,2,11,253,14,250,9,245,6,243
    db 2,244,255,245,253,235,243,244,15,25,15,15,5,16,1,23,253,18,246,11,241,4,236,254
    db 242,252,243,239,231,232,230,218,219,0,254,92,0,60,2,1,49,126,0,140,0,254,239,248
    db 244,244,247,240,250,0,255,20,251,13,247,8,243,3,240,254,241,250,243,247,245,243,247,238
    db 251,234,254,229,3,233,7,0,21,24,248,26,252,21,3,14,7,9,11,2,15,253,15,246
    db 10,240,6,234,2,238,0,0,19,18,0,20,2,15,7,8,11,3,14,254,12,249,9,246
    db 6,242,1,231,252,235,245,245,15,24,14,15,4,18,1,25,253,17,247,11,241,60,2,2
    db 11,141,0,41,0,230,0,0,215,234,0,0,41,168,0,0,20,86,123,24,0,0,134,26
    db 0,8,93,0,119,0,0,23,1,18,255,0,251,245,250,247,201,178,66,0,60,2,1,32
    db 70,0,112,0,26,253,19,245,13,239,4,233,254,239,250,241,246,244,234,244,227,251,230,3
    db 235,7,0,22,23,247,25,253,18,2,14,7,10,12,3,18,253,16,248,12,242,7,235,2
    db 240,255,241,253,244,8,7,86,92,0,0,235,184,0,251,203,12,2,60,2,2,36,14,0
    db 78,0,4,39,4,18,8,16,11,14,15,11,18,7,24,2,12,0,10,254,0,237,246,2
    db 244,1,240,254,243,252,245,249,248,247,246,232,253,228,1,0,17,15,11,5,15,1,22,253
    db 17,245,11,238,3,233,252,230,245,237,237,244,232,251,240,3,241,6,243,11,246,16,250,20
    db 17,76,0,16,0,15,3,11,8,8,13,2,19,254,15,249,13,245,7,241,3,245,255,246
    db 252,242,243,251,240,4,234,6,246,7,248,10,251,60,2,1,9,35,0,0,0,38,81,37
    db 81,157,0,0,21,123,0,0,238,219,174,219,173,60,2,3,33,73,0,185,0,22,254,17
    db 247,12,242,4,238,255,245,252,247,243,242,239,245,20,244,15,240,4,246,2,244,252,236,243
    db 240,237,246,232,252,230,4,236,9,245,16,252,21,1,11,4,10,14,16,18,11,234,19,249
    db 12,253,16,2,13,6,11,8,8,11,6,13,4,15,73,0,167,0,243,254,246,251,249,248
    db 253,245,2,247,3,249,12,245,17,247,22,14,7,9,2,13,254,11,250,8,245,5,17,35
    db 0,46,0,2,244,7,246,12,250,17,253,17,3,12,6,7,10,3,13,253,12,248,10,244
    db 9,240,7,252,1,241,249,245,247,250,245,60,2,2,38,133,0,105,0,253,217,251,238,248
    db 239,245,242,242,246,237,249,232,253,244,1,245,2,0,19,23,253,16,1,13,5,11,7,8
    db 9,10,23,3,29,255,0,249,248,247,249,243,251,241,254,235,4,239,11,245,17,253,24,2
    db 18,5,15,9,12,11,9,15,5,16,2,17,254,15,250,12,244,10,241,6,236,17,71,0
    db 166,0,242,254,244,248,249,243,253,237,2,240,7,244,11,249,15,253,12,1,9,4,14,13
    db 5,16,252,21,251,10,248,8,246,6,12,1,2,12,18,0,123,0,2,9,3,5,11,4
    db 11,252,4,251,1,247,255,248,252,251,245,252,245,4,253,5,12,18,0,14,0,2,8,3
    db 5,11,4,11,252,4,251,1,248,255,248,252,251,245,251,245,5,253,5,12,1,2,12,18
    db 0,123,0,1,9,4,5,11,4,11,252,3,251,2,247,254,248,253,251,245,252,245,4,252
    db 5,8,47,0,27,0,246,226,244,226,239,0,5,21,5,22,3,20,24,0,60,2,1,7
    db 133,0,30,0,136,53,0,12,120,61,0,236,160,210,96,216,60,2,2,4,14,0,106,0
    db 0,19,118,0,0,237,4,14,0,56,0,0,18,118,0,0,238,60,2,1,7,13,0,50
    db 0,96,40,160,46,0,20,120,195,0,244,136,203,178,1,2,28,36,0,58,0,2,17,6
    db 14,13,13,16,14,8,11,2,13,254,11,250,8,246,5,243,2,234,252,237,249,248,18,23
    db 9,28,3,21,253,16,247,10,242,3,238,253,236,245,241,240,242,243,243,250,245,255,244,0
    db 251,238,0,12,30,0,14,0,1,8,3,5,12,4,11,252,3,251,1,248,255,248,253,251
    db 245,251,244,5,253,5,131,3,2,79,215,0,91,0,254,233,247,236,242,241,248,252,245,255
    db 245,2,248,5,251,7,253,8,255,0,250,247,248,249,246,252,244,254,239,3,243,10,248,15
    db 253,20,2,15,5,14,8,12,11,9,13,5,15,2,22,254,17,252,254,204,0,249,0,254
    db 1,245,3,249,12,252,7,1,6,5,8,18,3,24,254,22,249,18,244,15,241,10,239,7
    db 235,2,229,253,234,247,238,242,244,237,248,233,253,230,2,233,7,237,11,240,16,245,19,249
    db 23,254,30,4,25,7,0,239,231,248,226,253,228,3,232,8,237,14,242,19,248,23,253,28
    db 2,23,5,21,9,19,13,16,15,13,19,10,21,7,24,2,26,253,22,248,18,242,14,238
    db 9,234,16,86,0,75,0,2,242,5,246,7,251,10,254,12,2,9,9,5,12,2,15,2
    db 32,247,2,246,1,244,254,247,252,250,249,251,247,127,2,2,10,140,0,0,0,234,57,183
    db 0,234,199,233,0,36,92,35,92,21,0,36,164,35,164,8,90,0,132,0,254,8,252,11
    db 253,9,252,240,252,244,236,201,58,0,138,2,3,23,77,0,183,0,30,253,22,249,10,247
    db 5,245,2,240,254,242,249,244,246,247,241,251,0,255,20,249,9,250,6,248,4,246,2,243
    db 251,234,244,240,235,245,230,253,192,0,0,92,0,91,11,82,0,105,0,20,2,12,6,6
    db 9,3,13,253,13,248,9,242,4,236,2,226,0,0,198,11,48,0,86,0,0,189,37,0
    db 20,3,14,7,7,11,2,14,254,13,248,10,242,7,235,2,120,2,1,33,103,0,165,0
    db 238,254,240,249,244,245,246,242,251,238,254,234,4,226,12,233,12,244,16,250,19,254,23,2
    db 21,5,0,236,235,250,230,254,230,3,235,9,240,14,244,19,249,23,254,27,2,26,8,22
    db 12,19,18,14,21,9,26,3,27,254,24,248,247,236,237,7,218,2,2,16,171,0,93,0
    db 253,228,248,233,242,237,237,243,233,249,228,253,205,0,0,92,0,91,56,0,26,253,22,249
    db 18,243,13,238,9,234,15,147,0,92,0,254,23,250,18,246,13,242,10,239,5,236,2,226
    db 0,0,184,0,185,25,0,26,3,21,8,15,15,9,20,44,2,1,13,127,0,0,0,154
    db 0,0,92,0,91,102,0,0,236,177,0,0,198,74,0,0,237,182,0,0,190,79,0,7
    db 2,1,11,48,0,0,0,233,0,0,92,0,91,102,0,0,236,177,0,0,191,74,0,0
    db 236,182,0,216,2,1,38,104,0,97,0,63,0,0,166,226,249,222,253,230,3,234,9,239
    db 14,244,18,248,23,254,27,2,27,9,23,14,19,18,14,24,8,27,3,29,254,26,248,247
    db 236,234,7,231,3,236,254,239,249,242,245,246,242,250,238,254,234,1,236,6,238,9,241,13
    db 245,17,249,23,253,20,2,15,3,0,54,216,0,229,2,1,13,165,0,0,0,233,0,0
    db 85,162,0,0,171,233,0,0,92,0,91,23,0,0,178,94,0,0,78,23,0,83,1,1
    db 14,76,0,0,0,190,0,0,13,22,5,0,73,0,73,234,5,0,14,66,0,0,242,235
    db 251,0,183,0,183,21,251,17,1,1,17,255,255,207,255,245,1,248,3,0,19,9,254,9
    db 0,13,2,9,9,4,18,0,91,0,91,23,0,0,166,0,166,252,233,247,240,240,246,107
    db 2,1,15,158,0,0,0,229,0,192,87,237,240,0,185,233,0,0,92,0,91,23,0,0
    db 166,15,17,16,17,50,56,27,0,183,176,12,2,1,8,25,0,0,0,0,92,0,91,23
    db 0,0,174,0,175,80,0,0,236,139,3,1,26,105,0,0,0,226,80,226,80,255,0,2
    db 235,0,228,0,145,235,0,0,92,0,91,34,0,28,181,28,181,1,0,29,75,29,75,33
    db 0,0,164,0,165,234,0,0,112,0,27,1,21,255,0,226,176,225,176,248,2,1,20,170
    db 0,0,0,229,0,207,76,207,76,255,0,1,234,1,228,0,154,235,0,0,92,0,91,26
    db 0,49,180,49,180,1,0,255,13,0,18,255,18,0,103,22,0,13,3,2,24,184,0,92
    db 0,254,229,249,233,244,237,239,242,236,247,230,253,230,3,235,9,239,14,245,19,249,23,254
    db 27,2,26,7,23,11,19,17,14,21,9,26,3,26,253,20,247,17,242,12,237,7,233,20
    db 40,0,92,0,4,225,11,232,11,245,15,250,19,253,19,3,15,6,12,11,10,24,4,31
    db 252,30,246,24,244,11,241,6,237,2,238,254,240,250,245,245,245,232,93,2,2,16,73,0
    db 183,0,31,252,21,246,13,239,4,233,254,241,251,243,247,244,242,246,237,250,232,254,235,0
    db 0,185,233,0,0,92,0,91,11,71,0,163,0,233,0,0,184,18,0,23,2,16,6,10
    db 12,3,17,253,15,248,11,241,7,13,3,2,27,184,0,92,0,253,225,246,230,239,236,233
    db 243,44,210,223,0,220,42,253,0,253,255,230,3,235,9,239,14,245,19,249,23,254,27,2
    db 26,7,23,11,19,17,14,21,9,26,3,26,253,20,247,17,242,12,237,7,233,20,40,0
    db 92,0,4,225,11,232,11,245,15,250,19,253,19,3,15,6,12,11,10,24,4,31,252,30
    db 246,24,244,11,241,6,237,2,238,254,240,250,245,245,245,232,110,2,2,17,75,0,183,0
    db 30,253,21,246,12,240,4,233,254,242,252,245,243,241,238,247,50,174,230,0,211,76,220,0
    db 0,180,233,0,0,92,0,91,11,74,0,163,0,230,0,0,188,27,0,20,2,13,7,7
    db 11,3,15,253,15,248,10,243,6,37,2,1,44,129,0,49,0,254,241,250,243,246,246,235
    db 246,229,252,228,3,234,6,0,22,23,249,28,252,18,2,13,6,8,10,2,12,253,15,242
    db 11,230,11,236,10,241,11,247,15,253,19,2,13,6,12,9,9,11,7,15,4,16,1,27
    db 254,23,248,249,236,235,7,233,3,241,254,245,251,250,247,254,245,3,241,13,245,24,246,27
    db 243,10,249,7,247,4,245,44,2,1,10,83,0,0,0,233,0,0,82,0,81,199,0,0
    db 20,68,0,69,0,0,236,199,0,219,2,1,26,164,0,65,0,254,237,250,240,246,243,243
    db 245,238,250,234,253,235,3,238,6,243,10,246,14,250,16,254,19,0,118,23,0,0,137,3
    db 236,9,242,15,246,21,253,21,4,15,10,8,15,3,19,0,118,23,0,88,2,1,13,154
    db 0,183,0,223,164,223,165,233,0,224,92,223,91,24,0,41,139,7,234,5,238,4,19,7
    db 21,41,117,162,3,1,28,235,0,183,0,232,164,231,165,233,0,220,120,252,15,253,13,254
    db 8,253,242,250,233,222,137,232,0,232,92,232,91,24,0,29,144,5,233,3,236,4,21,6
    db 23,32,111,24,0,34,145,6,232,4,236,3,20,6,23,28,112,74,2,1,12,149,0,0
    db 0,230,0,207,79,207,177,232,0,61,95,199,88,25,0,45,184,45,72,25,0,199,169,54
    db 2,1,9,72,0,93,0,48,90,25,0,195,144,0,185,233,0,0,70,195,113,25,0,60
    db 2,1,12,136,0,0,0,130,0,0,17,48,72,48,73,163,0,0,21,121,0,0,238,208
    db 184,208,183,98,0,73,1,1,10,78,0,216,255,198,0,0,112,0,111,58,0,0,237,220
    db 0,0,163,0,163,36,0,116,1,1,6,25,0,183,0,34,164,34,165,234,0,222,92,222
    db 91,73,1,1,10,6,0,234,255,36,0,0,93,0,93,220,0,0,19,58,0,0,144,0
    db 145,198,0,60,2,1,7,10,0,68,0,54,116,13,0,60,140,236,0,210,92,215,164,188
    db 1,1,4,114,0,217,255,141,0,0,16,115,0,25,1,1,10,37,0,196,0,7,243,9
    db 243,9,244,0,253,241,0,242,12,243,15,246,12,0,2,49,2,2,30,74,0,140,0,22
    db 253,15,248,9,241,3,235,0,163,239,0,252,19,255,0,237,240,245,252,240,254,239,3,242
    db 7,247,13,253,18,4,18,12,14,20,8,30,4,23,1,0,8,254,14,250,10,247,5,244
    db 1,236,253,238,249,249,17,21,8,14,80,0,66,0,235,254,242,250,249,247,253,245,2,246
    db 5,249,8,252,10,255,16,2,13,7,9,12,3,18,0,12,103,2,2,24,44,0,147,0
    db 0,240,255,244,1,0,16,15,12,4,15,2,23,251,18,243,11,234,4,225,252,225,245,233
    db 238,243,233,251,241,2,244,4,240,14,254,0,252,239,240,0,0,98,0,97,22,0,17,83
    db 0,121,0,238,253,244,246,249,240,254,233,0,255,2,234,7,240,11,245,19,253,17,4,11
    db 10,7,16,2,23,254,23,249,16,244,10,224,1,1,30,77,0,253,255,239,2,240,6,244
    db 9,246,14,250,18,254,22,2,23,7,18,9,14,13,9,16,6,17,2,21,254,15,250,250
    db 238,241,4,241,2,238,253,243,246,249,240,253,233,3,234,7,240,12,246,18,253,19,2,16
    db 6,0,236,241,250,103,2,2,25,70,0,253,255,233,5,238,13,245,22,252,31,4,31,12
    db 23,11,10,14,6,16,2,14,254,12,252,16,242,2,0,255,9,255,11,0,55,23,0,0
    db 158,0,159,238,0,252,18,255,0,240,242,244,251,17,74,0,16,0,19,3,12,9,6,15
    db 2,21,0,4,254,23,250,16,244,11,237,3,240,252,244,246,250,239,253,234,3,234,6,240
    db 12,246,52,2,2,29,75,0,140,0,16,254,14,250,11,247,9,243,5,241,1,239,0,242
    db 162,0,4,236,8,241,14,247,18,253,23,2,21,7,0,236,235,250,232,253,238,2,240,6
    db 242,10,246,14,250,18,254,21,2,21,6,17,9,15,12,10,15,7,9,74,0,121,0,242
    db 254,245,248,249,244,252,239,70,0,254,16,250,12,245,9,88,1,1,24,85,0,120,0,221
    db 0,0,136,234,0,0,120,232,0,0,10,24,8,0,8,3,23,9,15,14,9,18,3,15
    db 254,12,253,250,239,247,2,245,1,246,255,249,250,252,246,254,242,0,247,35,0,103,2,2
    db 39,70,0,140,0,13,254,12,253,10,249,8,247,2,0,3,18,18,0,0,186,0,187,252
    db 230,245,237,237,245,228,253,229,2,234,6,0,21,23,248,28,253,15,3,12,8,8,12,2
    db 16,0,5,1,9,0,8,255,0,245,245,242,249,239,253,239,3,242,6,245,10,245,23,252
    db 29,4,30,11,22,11,11,14,7,17,73,0,121,0,241,252,245,246,249,240,253,233,3,234
    db 7,239,11,246,16,253,18,3,12,8,7,15,3,21,0,5,253,25,249,16,243,9,106,2
    db 1,26,44,0,137,0,255,237,2,0,7,9,11,7,11,4,13,2,22,253,16,247,9,240
    db 3,233,0,167,234,0,0,88,253,18,246,11,238,4,237,253,244,246,249,240,254,235,0,185
    db 234,0,0,98,0,97,22,0,2,1,2,8,33,0,189,0,9,252,4,245,252,246,247,252
    db 247,4,252,10,4,11,6,44,0,137,0,0,188,0,187,234,0,0,68,0,69,2,1,2
    db 8,20,0,174,0,4,11,9,4,9,252,4,245,252,246,247,252,247,4,18,6,0,195,255
    db 244,0,248,3,0,18,8,254,9,255,7,1,6,4,4,6,2,11,0,79,0,79,22,0
    db 0,178,0,177,254,238,249,243,244,248,22,2,1,19,44,0,93,0,0,245,255,245,1,0
    db 5,6,6,7,5,7,44,46,27,0,200,198,59,177,229,0,209,64,240,242,0,206,234,0
    db 0,98,0,97,22,0,2,1,1,5,44,0,0,0,234,0,0,98,0,97,22,0,167,3
    db 1,43,172,0,140,0,21,253,14,247,9,240,3,233,0,167,233,0,0,88,253,18,247,11
    db 240,4,239,253,245,247,249,242,254,237,0,180,234,0,0,88,253,18,247,11,240,4,238,253
    db 245,246,250,240,254,235,0,185,234,0,0,68,0,69,18,0,3,238,2,0,7,9,10,7
    db 11,3,12,2,19,253,14,249,9,243,1,0,8,10,11,7,12,4,106,2,1,25,88,0
    db 140,0,21,253,16,247,9,240,3,233,0,167,234,0,0,88,253,18,246,11,238,4,237,253
    db 244,246,249,240,254,235,0,185,234,0,0,68,0,69,18,0,3,238,2,0,7,9,11,7
    db 12,3,93,2,2,24,141,0,69,0,254,235,250,238,247,242,243,246,240,250,238,253,239,3
    db 241,6,243,10,246,14,250,18,254,21,2,21,6,17,9,14,13,11,16,6,18,2,17,254
    db 16,249,12,246,10,242,6,239,16,37,0,69,0,3,234,7,239,12,246,19,252,18,4,12
    db 10,7,17,3,22,253,22,249,16,243,10,238,4,238,252,244,246,249,240,103,2,2,25,87
    db 0,140,0,23,251,18,243,11,234,4,225,252,225,245,234,244,246,243,249,240,254,241,2,245
    db 4,239,14,255,0,1,245,0,245,0,200,234,0,0,99,0,99,18,0,3,238,1,0,16
    db 15,12,4,18,83,0,121,0,238,253,244,247,250,241,253,235,0,252,2,233,7,240,11,246
    db 19,252,12,2,9,5,7,8,5,11,4,27,254,21,249,17,244,10,103,2,2,24,113,0
    db 253,255,0,11,1,10,255,0,240,242,244,251,241,254,233,5,239,13,244,22,252,31,4,31
    db 12,23,18,13,23,5,14,254,12,252,16,241,1,0,4,18,18,0,0,157,0,157,233,0
    db 17,74,0,16,0,18,3,12,9,7,15,2,20,0,5,254,23,250,17,244,10,237,3,240
    db 252,244,246,250,239,253,234,3,234,6,240,12,246,157,1,1,21,86,0,140,0,8,255,8
    db 255,253,236,249,1,248,0,246,255,247,252,247,249,250,246,252,245,254,243,0,183,234,0,0
    db 68,0,69,18,0,3,231,1,0,17,20,11,6,223,1,1,40,111,0,38,0,252,238,245
    db 244,239,248,233,253,232,3,237,6,0,21,20,248,24,253,15,1,10,4,5,7,2,8,254
    db 9,245,8,236,9,233,11,241,12,252,8,255,10,4,16,10,11,17,7,21,3,23,253,20
    db 250,249,238,237,6,237,2,244,255,247,253,250,251,255,249,3,246,11,248,21,248,22,246,14
    db 243,4,248,105,1,1,25,68,0,16,0,10,1,9,2,0,239,246,253,243,254,236,4,248
    db 5,249,8,252,11,255,15,0,80,236,0,0,11,20,9,9,29,13,0,0,224,40,0,0
    db 239,216,0,0,176,2,246,4,248,7,251,106,2,1,25,136,0,137,0,0,188,0,187,238
    db 0,253,18,255,0,248,247,245,249,244,253,243,254,234,3,241,9,246,16,253,22,0,90,23
    db 0,0,168,3,238,11,245,16,252,20,3,12,10,7,16,2,21,0,71,252,1,1,16,52
    db 0,0,0,230,68,230,69,24,0,29,175,5,244,4,243,2,245,1,0,3,11,5,13,4
    db 12,29,81,24,0,230,188,230,187,18,3,1,31,110,0,78,0,251,20,252,16,255,0,253
    db 240,250,235,231,179,230,0,238,68,237,69,23,0,19,183,5,234,4,237,1,0,2,11,4
    db 13,3,13,25,77,24,0,24,179,5,237,4,239,1,0,3,17,6,23,19,73,23,0,237
    db 188,237,187,230,0,17,2,1,12,54,0,70,0,209,67,26,0,35,205,35,51,25,0,209
    db 189,50,186,230,0,219,55,218,201,231,0,254,1,1,25,0,0,137,0,24,0,30,178,7
    db 237,5,238,1,0,4,17,7,20,28,78,25,0,226,178,226,178,248,239,246,242,242,247,239
    db 254,245,0,248,2,0,18,7,255,8,255,11,2,8,5,11,17,8,18,214,1,1,10,110
    db 0,0,0,156,0,0,15,74,105,186,0,0,17,95,0,0,239,183,153,74,0,124,1,1
    db 38,89,0,216,255,235,2,240,8,246,12,252,18,0,38,254,11,250,7,247,5,242,1,0
    db 19,14,1,9,4,6,8,2,10,0,38,4,18,10,13,17,7,20,3,0,237,244,255,247
    db 251,251,249,254,245,0,219,253,241,246,246,241,250,0,255,15,250,10,246,3,240,0,219,2
    db 245,5,249,9,252,12,254,39,2,1,6,61,0,195,0,19,0,0,170,0,171,0,170,237
    db 0,124,1,1,38,8,0,234,255,12,2,9,4,6,7,2,11,0,37,3,15,9,11,16
    db 5,0,2,240,6,247,10,253,15,0,38,254,10,250,8,247,4,244,1,0,19,21,253,16
    db 249,10,243,4,238,0,219,2,245,6,248,10,252,13,255,0,237,243,254,246,252,250,249,254
    db 245,0,218,252,238,246,244,240,248,235,254,60,2,1,18,69,0,82,0,241,5,244,2,241
    db 251,242,245,0,20,14,11,17,3,14,254,19,250,16,250,11,255,15,4,14,11,0,236,242
    db 246,240,252,241,2,4,1,0,13,1,2,12,50,0,122,0,255,248,253,251,244,252,245,4
    db 253,5,254,8,2,8,3,6,11,4,12,252,3,250,5,27,0,84,0,14,0,4,190,3
    db 191,228,0,60,2,1,36,90,0,165,0,19,253,15,251,250,238,240,4,241,2,238,253,243
    db 246,249,240,253,233,3,233,7,240,13,247,17,253,20,2,16,6,0,236,242,251,238,253,0
    db 231,239,0,0,26,242,4,244,6,246,9,248,13,252,17,254,21,2,21,4,17,8,13,10
    db 10,12,6,14,4,0,21,17,0,60,2,1,35,86,0,185,0,25,253,20,249,248,238,239
    db 6,236,3,243,255,247,250,250,246,254,241,0,221,52,0,0,239,204,0,0,229,255,243,252
    db 246,244,244,98,0,0,236,192,0,191,0,0,19,10,4,8,7,6,10,2,15,0,27,231
    db 0,0,17,25,0,0,38,3,20,11,15,16,10,60,2,2,28,23,0,90,0,2,15,7
    db 14,239,17,13,12,17,240,13,6,15,3,15,253,13,250,18,16,12,244,239,239,7,243,2
    db 240,254,241,249,243,17,239,244,244,238,16,243,250,241,253,241,3,243,6,239,240,243,12,17
    db 17,249,13,12,40,0,90,0,5,240,11,244,17,251,17,5,12,12,4,16,252,17,244,12
    db 239,5,239,251,245,244,60,2,1,23,73,0,93,0,46,90,23,0,205,160,32,0,0,239
    db 217,0,0,235,39,0,0,240,217,0,0,223,234,0,0,33,217,0,0,16,39,0,0,21
    db 217,0,0,17,32,0,205,96,23,0,39,2,2,4,61,0,195,0,19,0,0,158,237,0
    db 4,61,0,36,0,19,0,0,158,237,0,1,2,2,52,17,0,101,0,2,12,4,9,14
    db 11,242,13,252,7,255,10,3,14,10,10,16,7,21,2,25,253,19,250,249,239,239,6,235
    db 2,243,255,247,253,251,252,255,249,2,250,5,250,27,244,17,248,13,248,9,245,2,242,255
    db 244,252,247,242,243,14,244,4,249,1,247,252,240,245,244,239,249,232,254,232,2,237,6,0
    db 19,20,249,24,253,16,1,11,4,5,6,2,7,253,8,247,8,235,9,233,11,241,12,252
    db 9,13,36,0,104,0,2,247,6,249,29,241,6,254,11,10,4,6,1,8,253,11,243,10
    db 232,10,243,248,252,249,68,2,2,8,38,0,174,0,4,10,8,3,9,253,3,246,253,247
    db 247,253,248,3,8,86,0,174,0,4,10,8,3,8,253,4,246,252,247,248,253,248,3,64
    db 3,3,32,106,0,253,255,237,2,238,5,240,9,242,11,245,14,247,16,251,18,255,19,1
    db 20,5,18,9,16,11,14,14,11,16,8,18,6,19,1,19,255,18,250,16,248,14,245,11
    db 242,9,240,6,238,1,236,255,237,251,238,247,240,245,242,242,245,240,247,238,251,30,106,0
    db 11,0,16,1,15,5,14,7,12,10,9,11,8,14,4,15,2,17,254,17,252,15,249,13
    db 246,12,245,10,242,8,241,4,239,2,235,253,236,248,240,244,244,240,248,237,254,233,1,240
    db 5,241,7,242,9,245,12,246,13,248,16,252,28,110,0,34,0,234,4,240,12,247,18,253
    db 23,1,16,5,14,7,11,10,9,13,6,15,1,17,255,15,250,248,240,244,5,245,2,242
    db 253,246,248,250,243,254,239,2,239,5,243,10,248,14,254,14,1,13,5,0,239,244,252,101
    db 1,2,26,45,0,185,0,15,254,10,251,7,247,2,243,0,200,244,0,253,10,243,248,240
    db 252,245,2,247,4,251,8,254,11,5,15,13,9,23,3,14,1,0,5,255,8,252,4,243
    db 4,242,254,244,251,250,12,15,6,12,51,0,139,0,243,254,248,253,252,252,255,249,3,247
    db 10,253,12,2,7,4,5,7,1,9,0,6,253,1,2,7,10,0,69,0,43,52,16,246
    db 221,213,35,212,240,246,213,52,7,61,0,69,0,43,52,16,246,220,213,36,212,240,246,213
    db 52,60,2,1,6,133,0,99,0,0,190,238,0,0,48,154,0,0,18,66,1,1,4,10
    db 0,59,0,0,20,62,0,0,236,64,3,4,32,106,0,253,255,237,2,238,5,240,9,242
    db 11,245,14,247,16,251,18,255,19,1,20,5,18,9,16,11,14,14,11,16,8,18,6,19
    db 1,19,255,18,250,16,248,14,245,11,242,9,240,6,238,1,236,255,237,251,238,247,240,245
    db 242,242,245,240,247,238,251,30,106,0,11,0,16,1,15,5,14,7,12,10,9,11,8,14
    db 4,15,2,17,254,17,252,15,249,13,246,12,245,10,242,8,241,4,239,2,235,253,236,248
    db 240,244,244,240,248,237,254,233,1,240,5,241,7,242,9,245,12,246,13,248,16,252,15,71
    db 0,35,0,0,112,33,0,18,254,13,250,7,246,3,241,254,245,251,248,243,246,29,206,234
    db 0,231,45,240,0,0,211,11,104,0,95,0,9,2,6,4,5,5,1,8,255,7,252,6
    db 249,3,246,1,244,0,0,220,244,1,1,6,129,0,195,0,191,0,191,0,0,16,65,0
    db 65,0,172,1,2,16,55,0,107,0,239,2,243,9,248,12,253,16,3,16,8,12,13,9
    db 17,2,16,254,13,247,9,244,2,240,254,240,247,244,243,247,16,55,0,122,0,11,2,7
    db 5,4,7,2,10,254,10,252,8,248,5,246,1,245,255,249,251,251,248,255,246,1,246,5
    db 249,7,251,60,2,2,12,82,0,100,0,51,0,0,238,205,0,0,203,238,0,0,53,205
    db 0,0,18,51,0,0,53,18,0,4,13,0,0,0,0,18,120,0,0,238,94,1,1,24
    db 78,0,106,0,184,0,0,14,30,29,15,16,7,12,2,10,255,7,253,5,243,5,242,253
    db 243,248,247,11,17,11,20,3,14,254,11,250,7,247,3,243,254,244,250,246,234,232,235,236
    db 50,0,94,1,1,44,42,0,218,0,16,254,12,250,7,247,2,245,254,247,252,248,243,247
    db 0,255,9,253,7,251,5,248,1,247,253,243,248,245,243,249,236,253,238,2,240,6,0,16
    db 18,249,16,254,12,1,8,4,4,6,2,8,254,8,250,6,247,3,245,1,241,0,0,14
    db 15,0,11,1,7,4,5,6,1,7,255,7,252,5,243,4,242,253,242,249,247,12,17,9
    db 25,1,1,10,62,0,194,0,246,244,243,241,242,244,241,0,0,3,9,12,8,13,8,13
    db 27,0,111,2,1,29,138,0,137,0,0,188,0,187,238,0,252,18,255,0,248,247,247,250
    db 245,252,242,254,239,4,244,8,255,0,1,244,0,237,0,217,234,0,0,99,0,99,22,0
    db 0,168,4,238,10,245,17,252,19,3,12,10,7,16,2,21,0,71,143,2,1,24,141,0
    db 223,255,241,0,0,106,0,107,230,0,0,150,0,149,241,0,0,103,247,254,247,0,241,1
    db 243,4,245,8,249,12,251,16,254,21,2,22,5,17,9,12,11,8,14,4,15,2,71,0
    db 12,1,1,12,18,0,90,0,2,8,3,6,11,4,11,252,4,250,1,248,255,248,252,251
    db 245,252,245,4,253,5,225,0,1,20,54,0,220,255,254,246,249,247,244,251,239,255,244,1
    db 0,14,6,255,7,0,14,2,4,3,1,6,254,6,251,4,240,4,11,22,15,0,249,242
    db 16,249,5,250,94,1,1,11,61,0,216,0,0,146,238,0,0,71,1,12,0,11,251,251
    db 249,251,242,246,247,13,34,23,120,1,2,16,88,0,142,0,254,237,247,242,243,248,240,253
    db 240,3,243,8,248,14,253,19,3,18,8,14,13,8,16,3,17,253,12,248,9,242,16,24
    db 0,142,0,2,243,4,246,7,251,11,254,11,2,7,5,5,10,1,13,255,13,251,9,249
    db 5,245,2,245,254,249,251,252,247,253,1,2,7,120,0,66,0,213,204,240,10,36,44,220
    db 43,16,10,43,204,7,69,0,66,0,213,204,240,10,36,44,220,43,16,10,43,204,233,2
    db 4,6,32,0,0,0,56,92,56,91,19,0,200,164,200,165,11,42,0,144,0,1,12,1
    db 11,250,251,249,251,243,246,247,12,33,24,19,0,0,146,237,0,11,154,0,0,0,0,25
    db 206,0,0,13,50,72,19,0,0,186,15,0,0,241,241,0,0,231,7,122,0,40,0,32
    db 0,0,24,0,12,0,14,251,247,249,245,3,3,3,6,25,0,0,0,56,92,55,91,19
    db 0,200,164,201,165,11,39,0,144,0,1,12,0,11,251,251,249,251,243,246,247,12,33,24
    db 19,0,0,146,237,0,24,114,0,0,0,0,14,29,28,16,17,7,11,2,11,255,7,252
    db 5,244,4,242,253,243,248,247,12,16,10,20,4,15,254,11,250,7,246,2,244,254,244,251
    db 245,234,233,235,236,50,0,0,240,13,3,4,44,37,0,71,0,239,2,240,5,0,16,17
    db 250,17,254,11,1,8,4,5,6,1,8,254,8,251,6,247,3,244,1,241,0,0,14,15
    db 0,11,1,8,4,4,6,2,7,255,7,252,5,243,3,241,254,243,249,246,12,17,9,21
    db 3,16,254,11,250,7,247,2,245,255,247,252,248,243,247,0,255,9,253,7,251,4,248,2
    db 247,253,242,248,246,242,249,6,44,0,0,0,56,92,55,91,19,0,200,164,201,165,11,163
    db 0,0,0,0,25,206,0,0,13,50,72,19,0,0,186,16,0,0,241,240,0,0,231,7
    db 131,0,40,0,32,0,0,24,0,12,1,14,250,247,249,245,178,1,2,28,75,0,78,0
    db 254,239,249,243,243,242,241,242,248,245,254,243,2,245,6,248,9,251,14,255,22,3,19,7
    db 8,238,233,247,228,253,235,3,239,9,246,14,253,19,4,19,10,15,16,15,13,12,6,11
    db 2,12,0,5,18,0,12,81,0,122,0,255,248,252,251,245,252,245,4,252,5,255,8,1
    db 8,4,6,11,4,11,252,4,250,127,2,3,10,140,0,0,0,234,57,183,0,234,199,233
    db 0,36,92,35,92,21,0,36,164,35,164,8,90,0,132,0,254,8,252,11,253,9,252,240
    db 252,244,236,201,58,0,10,75,0,242,0,7,243,9,242,8,245,0,253,241,0,243,12,242
    db 14,247,12,0,3,127,2,3,10,140,0,0,0,234,57,183,0,234,199,233,0,36,92,35
    db 92,21,0,36,164,35,164,8,90,0,132,0,254,8,252,11,253,9,252,240,252,244,236,201
    db 58,0,10,118,0,239,0,246,244,242,242,243,244,241,0,0,3,8,11,9,14,7,13,28
    db 0,127,2,3,10,140,0,0,0,234,57,183,0,234,199,233,0,36,92,35,92,21,0,36
    db 164,35,164,8,90,0,132,0,254,8,252,11,253,9,252,240,252,244,236,201,58,0,15,93
    db 0,242,0,9,243,12,242,11,245,0,253,240,0,242,10,242,13,243,243,242,246,241,0,0
    db 3,11,11,11,14,9,13,127,2,3,10,140,0,0,0,234,57,183,0,234,199,233,0,36
    db 92,35,92,21,0,36,164,35,164,8,90,0,132,0,254,8,252,11,253,9,252,240,252,244
    db 236,201,58,0,20,34,0,201,0,3,13,6,11,9,6,10,2,15,253,13,248,11,253,9
    db 4,5,11,13,0,253,242,251,246,247,249,245,254,242,4,243,7,244,4,247,252,251,245,127
    db 2,4,10,140,0,0,0,234,57,183,0,234,199,233,0,36,92,35,92,21,0,36,164,35
    db 164,8,90,0,132,0,254,8,252,11,253,9,252,240,252,244,236,201,58,0,8,45,0,220
    db 0,4,10,8,2,9,254,3,246,253,246,247,253,248,3,8,93,0,220,0,4,10,8,2
    db 9,254,3,246,253,246,247,253,248,3,127,2,4,10,140,0,0,0,234,57,183,0,234,199
    db 233,0,36,92,35,92,21,0,36,164,35,164,8,90,0,132,0,254,8,252,11,253,9,252
    db 240,252,244,236,201,58,0,16,81,0,171,0,245,2,247,5,250,8,254,12,2,11,6,9
    db 9,5,11,2,11,254,9,251,7,247,2,245,254,245,250,247,246,251,8,81,0,184,0,11
    db 3,3,11,252,10,246,4,246,252,252,246,4,245,113,3,2,17,210,0,0,0,161,0,0
    db 57,192,0,229,199,232,0,44,92,43,91,123,0,0,236,184,0,0,198,67,0,0,237,189
    db 0,0,190,72,0,4,60,0,77,0,55,0,0,85,241,0,120,2,2,33,103,0,165,0
    db 238,254,240,249,244,245,246,242,251,238,254,234,4,226,12,233,12,244,16,250,19,254,23,2
    db 21,5,0,236,235,250,230,254,230,3,235,9,240,14,244,19,249,23,254,27,2,26,8,22
    db 12,19,18,14,21,9,26,3,27,254,24,248,247,236,237,7,20,121,0,220,255,254,246,249
    db 247,244,251,239,255,243,1,0,14,7,255,7,0,14,2,4,3,1,6,254,6,251,4,240
    db 4,11,22,14,0,250,242,16,249,4,250,44,2,2,13,127,0,0,0,154,0,0,92,0
    db 91,102,0,0,236,177,0,0,198,74,0,0,237,182,0,0,190,79,0,10,71,0,242,0
    db 7,243,9,242,9,245,0,253,241,0,243,12,242,14,247,12,0,3,44,2,2,13,127,0
    db 0,0,154,0,0,92,0,91,102,0,0,236,177,0,0,198,74,0,0,237,182,0,0,190
    db 79,0,10,114,0,239,0,247,244,242,242,243,244,241,0,0,3,8,11,9,14,7,13,27
    db 0,44,2,2,13,127,0,0,0,154,0,0,92,0,91,102,0,0,236,177,0,0,198,74
    db 0,0,237,182,0,0,190,79,0,15,90,0,242,0,9,243,12,242,11,245,0,253,240,0
    db 242,10,242,13,242,243,243,246,240,0,0,3,11,11,12,14,9,13,44,2,3,13,127,0
    db 0,0,154,0,0,92,0,91,102,0,0,236,177,0,0,198,74,0,0,237,182,0,0,190
    db 79,0,8,42,0,220,0,4,10,8,2,8,254,4,246,252,246,248,253,248,3,8,90,0
    db 220,0,4,10,8,2,8,254,4,246,252,246,248,253,248,3,83,1,2,14,76,0,0,0
    db 190,0,0,13,22,5,0,73,0,73,234,5,0,14,66,0,0,242,235,251,0,183,0,183
    db 21,251,10,37,0,242,0,7,243,9,242,8,245,0,253,241,0,243,12,242,14,247,12,0
    db 3,83,1,2,14,76,0,0,0,190,0,0,13,22,5,0,73,0,73,234,5,0,14,66
    db 0,0,242,235,251,0,183,0,183,21,251,10,80,0,239,0,246,244,242,242,243,244,241,0
    db 0,3,8,11,9,14,7,13,28,0,83,1,2,14,76,0,0,0,190,0,0,13,22,5
    db 0,73,0,73,234,5,0,14,66,0,0,242,235,251,0,183,0,183,21,251,15,55,0,242
    db 0,9,243,12,242,11,245,0,253,240,0,243,10,242,13,242,243,242,246,241,0,0,3,11
    db 11,11,14,9,13,83,1,3,14,76,0,0,0,190,0,0,13,22,5,0,73,0,73,234
    db 5,0,14,66,0,0,242,235,251,0,183,0,183,21,251,8,7,0,220,0,4,10,8,2
    db 9,254,3,246,253,246,247,253,248,3,8,56,0,220,0,3,10,8,2,9,254,3,246,253
    db 246,247,253,248,3,218,2,2,19,81,0,183,0,26,253,22,249,18,243,13,238,8,234,3
    db 229,253,228,248,233,242,237,237,243,232,249,229,253,207,0,0,80,237,0,0,20,19,0,0
    db 83,18,78,0,163,0,228,0,0,193,45,0,0,236,211,0,0,196,23,0,26,3,21,8
    db 15,15,9,20,3,26,254,23,250,18,246,13,242,10,239,5,248,2,2,20,170,0,0,0
    db 229,0,207,76,207,76,255,0,1,234,1,228,0,154,235,0,0,92,0,91,26,0,49,180
    db 49,180,1,0,255,13,0,18,255,18,0,103,22,0,20,50,0,201,0,3,13,6,11,8
    db 6,11,2,15,253,13,248,11,253,9,4,5,11,13,0,253,242,250,246,248,249,245,254,242
    db 4,243,7,244,4,247,252,251,245,13,3,3,24,184,0,92,0,254,229,249,233,244,237,239
    db 242,236,247,230,253,230,3,235,9,239,14,245,19,249,23,254,27,2,26,7,23,11,19,17
    db 14,21,9,26,3,26,253,20,247,17,242,12,237,7,233,20,40,0,92,0,4,225,11,232
    db 11,245,15,250,19,253,19,3,15,6,12,11,10,24,4,31,252,30,246,24,244,11,241,6
    db 237,2,238,254,240,250,245,245,245,232,10,93,0,242,0,7,243,9,242,9,245,0,253,241
    db 0,243,12,242,14,247,12,0,3,13,3,3,24,184,0,92,0,254,229,249,233,244,237,239
    db 242,236,247,230,253,230,3,235,9,239,14,245,19,249,23,254,27,2,26,7,23,11,19,17
    db 14,21,9,26,3,26,253,20,247,17,242,12,237,7,233,20,40,0,92,0,4,225,11,232
    db 11,245,15,250,19,253,19,3,15,6,12,11,10,24,4,31,252,30,246,24,244,11,241,6
    db 237,2,238,254,240,250,245,245,245,232,10,136,0,239,0,247,244,242,242,243,244,241,0,0
    db 3,8,11,9,14,7,13,27,0,13,3,3,24,184,0,92,0,254,229,249,233,244,237,239
    db 242,236,247,230,253,230,3,235,9,239,14,245,19,249,23,254,27,2,26,7,23,11,19,17
    db 14,21,9,26,3,26,253,20,247,17,242,12,237,7,233,20,40,0,92,0,4,225,11,232
    db 11,245,15,250,19,253,19,3,15,6,12,11,10,24,4,31,252,30,246,24,244,11,241,6
    db 237,2,238,254,240,250,245,245,245,232,15,112,0,242,0,9,243,12,242,11,245,0,253,240
    db 0,242,10,242,13,242,243,243,246,240,0,0,3,11,11,12,14,9,13,13,3,3,24,184
    db 0,92,0,254,229,249,233,244,237,239,242,236,247,230,253,230,3,235,9,239,14,245,19,249
    db 23,254,27,2,26,7,23,11,19,17,14,21,9,26,3,26,253,20,247,17,242,12,237,7
    db 233,20,40,0,92,0,4,225,11,232,11,245,15,250,19,253,19,3,15,6,12,11,10,24
    db 4,31,252,30,246,24,244,11,241,6,237,2,238,254,240,250,245,245,245,232,20,53,0,201
    db 0,3,13,6,11,8,6,11,2,15,253,13,248,11,253,9,4,5,11,13,0,253,242,250
    db 246,248,249,245,254,242,4,243,7,244,4,247,252,251,245,13,3,4,24,184,0,92,0,254
    db 229,249,233,244,237,239,242,236,247,230,253,230,3,235,9,239,14,245,19,249,23,254,27,2
    db 26,7,23,11,19,17,14,21,9,26,3,26,253,20,247,17,242,12,237,7,233,20,40,0
    db 92,0,4,225,11,232,11,245,15,250,19,253,19,3,15,6,12,11,10,24,4,31,252,30
    db 246,24,244,11,241,6,237,2,238,254,240,250,245,245,245,232,8,64,0,220,0,4,10,8
    db 2,8,254,4,246,252,246,248,253,248,3,8,112,0,220,0,4,10,8,2,8,254,4,246
    db 252,246,248,253,248,3,60,2,1,12,117,0,147,0,13,243,212,212,43,213,243,243,213,43
    db 213,213,243,13,43,43,212,44,14,13,43,212,13,3,3,29,184,0,92,0,254,229,249,233
    db 244,237,239,242,236,247,230,253,230,3,235,9,243,239,241,10,13,19,246,14,249,17,252,19
    db 255,21,2,26,7,23,11,19,17,14,21,9,26,3,25,253,21,247,12,17,15,245,243,238
    db 14,237,8,233,10,40,0,92,0,3,227,9,234,82,115,241,7,237,2,238,254,240,250,245
    db 245,245,232,10,160,0,92,0,253,29,246,22,174,140,16,249,19,253,19,3,15,6,12,11
    db 10,24,219,2,2,26,164,0,65,0,254,237,250,240,246,243,243,245,238,250,234,253,235,3
    db 238,6,243,10,246,14,250,16,254,19,0,118,23,0,0,137,3,236,9,242,15,246,21,253
    db 21,4,15,10,8,15,3,19,0,118,23,0,10,87,0,242,0,7,243,9,242,9,245,0
    db 253,241,0,242,12,243,14,246,12,0,3,219,2,2,26,164,0,65,0,254,237,250,240,246
    db 243,243,245,238,250,234,253,235,3,238,6,243,10,246,14,250,16,254,19,0,118,23,0,0
    db 137,3,236,9,242,15,246,21,253,21,4,15,10,8,15,3,19,0,118,23,0,10,130,0
    db 239,0,246,244,243,242,242,244,241,0,0,3,9,11,8,14,8,13,27,0,219,2,2,26
    db 164,0,65,0,254,237,250,240,246,243,243,245,238,250,234,253,235,3,238,6,243,10,246,14
    db 250,16,254,19,0,118,23,0,0,137,3,236,9,242,15,246,21,253,21,4,15,10,8,15
    db 3,19,0,118,23,0,15,105,0,242,0,9,243,12,242,11,245,0,253,241,0,242,10,242
    db 13,242,243,242,246,241,0,0,3,11,11,11,14,9,13,219,2,3,26,164,0,65,0,254
    db 237,250,240,246,243,243,245,238,250,234,253,235,3,238,6,243,10,246,14,250,16,254,19,0
    db 118,23,0,0,137,3,236,9,242,15,246,21,253,21,4,15,10,8,15,3,19,0,118,23
    db 0,8,58,0,220,0,3,10,9,2,8,254,4,246,252,246,248,253,247,3,8,106,0,220
    db 0,3,10,9,2,8,254,4,246,252,246,248,253,247,3,54,2,2,9,72,0,93,0,48
    db 90,25,0,195,144,0,185,233,0,0,70,195,113,25,0,10,109,0,239,0,246,244,242,242
    db 243,244,241,0,0,3,8,11,9,14,7,13,28,0,93,2,2,18,142,0,98,0,254,241
    db 251,242,247,244,243,247,237,250,231,254,235,0,0,216,233,0,0,92,0,91,23,0,0,224
    db 24,0,32,253,22,245,12,239,11,66,0,59,0,24,2,16,7,9,11,3,18,253,15,248
    db 11,241,6,235,2,233,0,0,184,119,2,1,57,134,0,158,0,252,241,247,244,245,247,247
    db 248,253,247,1,250,7,250,14,246,22,237,6,245,2,242,253,237,246,243,241,249,236,253,235
    db 3,240,6,0,20,17,249,20,253,12,1,8,5,4,6,2,10,255,8,252,7,237,15,234
    db 18,252,9,254,9,3,14,9,10,11,8,8,9,4,12,254,9,249,6,245,4,243,1,240
    db 254,243,247,252,249,255,247,0,181,0,181,234,0,0,75,0,75,2,15,5,12,9,8,11
    db 6,29,5,23,253,17,249,12,245,49,2,3,30,74,0,140,0,22,253,15,248,9,241,3
    db 235,0,163,239,0,252,19,255,0,237,240,245,252,240,254,239,3,242,7,247,13,253,18,4
    db 18,12,14,20,8,30,4,23,1,0,8,254,14,250,10,247,5,244,1,236,253,238,249,249
    db 17,21,8,14,80,0,66,0,235,254,242,250,249,247,253,245,2,246,5,249,8,252,10,255
    db 16,2,13,7,9,12,3,18,0,12,10,65,0,196,0,7,243,9,243,9,244,0,253,241
    db 0,242,12,243,15,246,12,0,2,49,2,3,30,74,0,140,0,22,253,15,248,9,241,3
    db 235,0,163,239,0,252,19,255,0,237,240,245,252,240,254,239,3,242,7,247,13,253,18,4
    db 18,12,14,20,8,30,4,23,1,0,8,254,14,250,10,247,5,244,1,236,253,238,249,249
    db 17,21,8,14,80,0,66,0,235,254,242,250,249,247,253,245,2,246,5,249,8,252,10,255
    db 16,2,13,7,9,12,3,18,0,12,10,108,0,194,0,247,244,242,241,242,244,242,0,0
    db 3,8,12,9,13,7,13,27,0,49,2,3,30,74,0,140,0,22,253,15,248,9,241,3
    db 235,0,163,239,0,252,19,255,0,237,240,245,252,240,254,239,3,242,7,247,13,253,18,4
    db 18,12,14,20,8,30,4,23,1,0,8,254,14,250,10,247,5,244,1,236,253,238,249,249
    db 17,21,8,14,80,0,66,0,235,254,242,250,249,247,253,245,2,246,5,249,8,252,10,255
    db 16,2,13,7,9,12,3,18,0,12,15,84,0,196,0,9,243,12,243,11,244,0,253,240
    db 0,242,10,242,13,242,243,243,246,240,0,0,3,11,12,12,13,9,13,49,2,3,30,74
    db 0,140,0,22,253,15,248,9,241,3,235,0,163,239,0,252,19,255,0,237,240,245,252,240
    db 254,239,3,242,7,247,13,253,18,4,18,12,14,20,8,30,4,23,1,0,8,254,14,250
    db 10,247,5,244,1,236,253,238,249,249,17,21,8,14,80,0,66,0,235,254,242,250,249,247
    db 253,245,2,246,5,249,8,252,10,255,16,2,13,7,9,12,3,18,0,12,20,25,0,155
    db 0,3,14,6,10,8,7,11,2,14,252,13,249,12,252,9,4,5,11,13,0,253,243,250
    db 245,248,250,245,253,242,4,243,7,244,4,247,252,251,245,49,2,4,30,74,0,140,0,22
    db 253,15,248,9,241,3,235,0,163,239,0,252,19,255,0,237,240,245,252,240,254,239,3,242
    db 7,247,13,253,18,4,18,12,14,20,8,30,4,23,1,0,8,254,14,250,10,247,5,244
    db 1,236,253,238,249,249,17,21,8,14,80,0,66,0,235,254,242,250,249,247,253,245,2,246
    db 5,249,8,252,10,255,16,2,13,7,9,12,3,18,0,12,8,36,0,174,0,3,10,9
    db 3,8,253,4,246,252,247,248,253,247,3,8,84,0,174,0,3,10,9,3,8,253,4,246
    db 252,247,248,253,247,3,49,2,4,30,74,0,140,0,22,253,15,248,9,241,3,235,0,163
    db 239,0,252,19,255,0,237,240,245,252,240,254,239,3,242,7,247,13,253,18,4,18,12,14
    db 20,8,30,4,23,1,0,8,254,14,250,10,247,5,244,1,236,253,238,249,249,17,21,8
    db 14,80,0,66,0,235,254,242,250,249,247,253,245,2,246,5,249,8,252,10,255,16,2,13
    db 7,9,12,3,18,0,12,16,72,0,155,0,245,2,247,5,250,9,254,11,2,12,6,8
    db 9,5,11,2,11,254,9,251,7,248,2,245,254,244,250,247,246,251,8,72,0,168,0,11
    db 4,4,10,251,11,246,4,246,252,252,245,4,246,96,3,3,51,154,0,140,0,16,254,13
    db 250,11,247,8,244,4,241,2,238,0,243,168,0,3,234,8,241,12,248,17,253,23,2,19
    db 7,0,236,236,250,233,253,234,4,239,9,243,16,247,244,245,247,242,250,238,254,239,3,242
    db 7,247,13,253,18,4,18,11,14,20,8,27,4,23,1,0,8,254,15,250,9,247,5,245
    db 1,236,253,237,249,249,17,22,8,25,4,15,254,12,252,9,249,6,247,8,9,10,7,11
    db 4,9,154,0,121,0,243,254,246,248,249,244,253,239,63,0,254,16,251,13,247,8,14,78
    db 0,66,0,235,254,243,250,249,247,254,245,2,246,5,249,7,252,10,255,15,2,12,7,8
    db 12,3,18,0,12,224,1,2,30,77,0,253,255,239,2,240,6,244,9,246,14,250,18,254
    db 22,2,23,7,18,9,14,13,9,16,6,17,2,21,254,15,250,250,238,241,4,241,2,238
    db 253,243,246,249,240,253,233,3,234,7,240,12,246,18,253,19,2,16,6,0,236,241,250,20
    db 98,0,220,255,253,246,249,247,244,251,240,255,243,1,0,14,6,255,8,0,14,2,3,3
    db 2,6,254,6,251,4,239,4,11,22,15,0,250,242,15,249,5,250,52,2,3,29,75,0
    db 140,0,16,254,14,250,11,247,9,243,5,241,1,239,0,242,162,0,4,236,8,241,14,247
    db 18,253,23,2,21,7,0,236,235,250,232,253,238,2,240,6,242,10,246,14,250,18,254,21
    db 2,21,6,17,9,15,12,10,15,7,9,74,0,121,0,242,254,245,248,249,244,252,239,70
    db 0,254,16,250,12,245,9,10,66,0,196,0,7,243,9,243,9,244,0,253,241,0,242,12
    db 243,15,246,12,0,2,52,2,3,29,75,0,140,0,16,254,14,250,11,247,9,243,5,241
    db 1,239,0,242,162,0,4,236,8,241,14,247,18,253,23,2,21,7,0,236,235,250,232,253
    db 238,2,240,6,242,10,246,14,250,18,254,21,2,21,6,17,9,15,12,10,15,7,9,74
    db 0,121,0,242,254,245,248,249,244,252,239,70,0,254,16,250,12,245,9,10,109,0,194,0
    db 247,244,242,241,242,244,242,0,0,3,8,12,9,13,7,13,27,0,52,2,3,29,75,0
    db 140,0,16,254,14,250,11,247,9,243,5,241,1,239,0,242,162,0,4,236,8,241,14,247
    db 18,253,23,2,21,7,0,236,235,250,232,253,238,2,240,6,242,10,246,14,250,18,254,21
    db 2,21,6,17,9,15,12,10,15,7,9,74,0,121,0,242,254,245,248,249,244,252,239,70
    db 0,254,16,250,12,245,9,15,85,0,196,0,9,243,12,243,11,244,0,253,240,0,242,10
    db 242,13,242,243,243,246,240,0,0,3,11,12,12,13,9,13,52,2,4,29,75,0,140,0
    db 16,254,14,250,11,247,9,243,5,241,1,239,0,242,162,0,4,236,8,241,14,247,18,253
    db 23,2,21,7,0,236,235,250,232,253,238,2,240,6,242,10,246,14,250,18,254,21,2,21
    db 6,17,9,15,12,10,15,7,9,74,0,121,0,242,254,245,248,249,244,252,239,70,0,254
    db 16,250,12,245,9,8,37,0,174,0,3,10,9,3,8,253,4,246,252,247,248,253,247,3
    db 8,85,0,174,0,3,10,9,3,8,253,4,246,252,247,248,253,247,3,2,1,2,5,44
    db 0,0,0,234,0,0,68,0,69,22,0,10,26,0,196,0,7,243,9,243,9,244,0,253
    db 241,0,243,12,242,15,246,12,0,2,2,1,2,5,44,0,0,0,234,0,0,68,0,69
    db 22,0,10,69,0,194,0,247,244,242,241,243,244,241,0,0,3,8,12,9,13,7,13,27
    db 0,2,1,2,5,44,0,0,0,234,0,0,68,0,69,22,0,15,45,0,196,0,9,243
    db 12,243,11,244,0,253,240,0,242,10,242,13,242,243,243,246,240,0,0,3,11,12,12,13
    db 9,13,2,1,3,5,44,0,0,0,234,0,0,68,0,69,22,0,8,253,255,174,0,4
    db 10,8,3,8,253,4,246,252,247,248,253,248,3,8,45,0,174,0,4,10,8,3,8,253
    db 4,246,252,247,248,253,248,3,93,2,2,37,55,0,196,0,17,247,16,246,29,18,10,242
    db 230,241,16,238,13,234,8,230,3,226,254,234,250,238,247,242,243,246,240,249,238,254,239,2
    db 240,6,244,9,246,12,250,16,254,18,4,25,12,20,19,12,25,4,24,253,9,251,7,249
    db 1,1,244,27,236,22,223,236,246,15,29,16,245,7,244,6,16,78,0,103,0,237,253,243
    db 248,249,242,254,237,2,239,8,242,12,247,19,253,18,3,13,9,7,15,2,21,254,15,248
    db 13,244,8,106,2,2,25,88,0,140,0,21,253,16,247,9,240,3,233,0,167,234,0,0
    db 88,253,18,246,11,238,4,237,253,244,246,249,240,254,235,0,185,234,0,0,68,0,69,18
    db 0,3,238,2,0,7,9,11,7,12,3,20,32,0,155,0,3,14,6,10,8,7,11,2
    db 15,252,13,249,11,252,9,4,5,11,13,0,253,243,250,245,248,250,245,253,242,4,243,7
    db 244,4,247,252,251,245,93,2,3,24,141,0,69,0,254,235,250,238,247,242,243,246,240,250
    db 238,253,239,3,241,6,243,10,246,14,250,18,254,21,2,21,6,17,9,14,13,11,16,6
    db 18,2,17,254,16,249,12,246,10,242,6,239,16,37,0,69,0,3,234,7,239,12,246,19
    db 252,18,4,12,10,7,17,3,22,253,22,249,16,243,10,238,4,238,252,244,246,249,240,10
    db 71,0,196,0,7,243,9,243,8,244,0,253,241,0,243,12,242,15,247,12,0,2,93,2
    db 3,24,141,0,69,0,254,235,250,238,247,242,243,246,240,250,238,253,239,3,241,6,243,10
    db 246,14,250,18,254,21,2,21,6,17,9,14,13,11,16,6,18,2,17,254,16,249,12,246
    db 10,242,6,239,16,37,0,69,0,3,234,7,239,12,246,19,252,18,4,12,10,7,17,3
    db 22,253,22,249,16,243,10,238,4,238,252,244,246,249,240,10,114,0,194,0,246,244,242,241
    db 243,244,241,0,0,3,9,12,8,13,8,13,27,0,93,2,3,24,141,0,69,0,254,235
    db 250,238,247,242,243,246,240,250,238,253,239,3,241,6,243,10,246,14,250,18,254,21,2,21
    db 6,17,9,14,13,11,16,6,18,2,17,254,16,249,12,246,10,242,6,239,16,37,0,69
    db 0,3,234,7,239,12,246,19,252,18,4,12,10,7,17,3,22,253,22,249,16,243,10,238
    db 4,238,252,244,246,249,240,15,89,0,196,0,9,243,12,243,11,244,0,253,240,0,243,10
    db 242,13,242,243,242,246,241,0,0,3,11,12,11,13,9,13,93,2,3,24,141,0,69,0
    db 254,235,250,238,247,242,243,246,240,250,238,253,239,3,241,6,243,10,246,14,250,18,254,21
    db 2,21,6,17,9,14,13,11,16,6,18,2,17,254,16,249,12,246,10,242,6,239,16,37
    db 0,69,0,3,234,7,239,12,246,19,252,18,4,12,10,7,17,3,22,253,22,249,16,243
    db 10,238,4,238,252,244,246,249,240,20,30,0,155,0,3,14,6,10,9,7,11,2,14,252
    db 13,249,12,252,9,4,5,11,12,0,253,243,251,245,247,250,246,253,242,4,243,7,244,4
    db 246,252,252,245,93,2,4,24,141,0,69,0,254,235,250,238,247,242,243,246,240,250,238,253
    db 239,3,241,6,243,10,246,14,250,18,254,21,2,21,6,17,9,14,13,11,16,6,18,2
    db 17,254,16,249,12,246,10,242,6,239,16,37,0,69,0,3,234,7,239,12,246,19,252,18
    db 4,12,10,7,17,3,22,253,22,249,16,243,10,238,4,238,252,244,246,249,240,8,41,0
    db 174,0,4,10,9,3,8,253,4,246,252,247,248,253,247,3,8,90,0,174,0,3,10,8
    db 3,9,253,3,246,253,247,247,253,248,3,60,2,3,12,73,0,118,0,246,4,253,5,255
    db 7,1,7,3,5,10,3,10,253,3,251,1,249,255,249,253,251,4,13,0,81,0,0,18
    db 120,0,0,238,12,73,0,31,0,246,4,253,5,255,7,1,7,3,5,10,3,10,253,3
    db 251,1,249,255,249,253,251,93,2,3,26,141,0,69,0,254,235,250,238,247,242,243,246,240
    db 250,238,253,238,3,241,6,246,242,241,10,11,15,244,23,252,29,2,21,6,17,9,14,13
    db 11,16,6,18,2,18,253,15,250,10,14,15,246,245,240,12,234,9,37,0,69,0,2,238
    db 5,241,56,78,246,5,243,2,238,252,244,246,249,240,9,118,0,69,0,254,17,252,14,200
    db 178,9,252,13,254,18,4,12,10,7,17,106,2,2,25,136,0,137,0,0,188,0,187,238
    db 0,253,18,255,0,248,247,245,249,244,253,243,254,234,3,241,9,246,16,253,22,0,90,23
    db 0,0,168,3,238,11,245,16,252,20,3,12,10,7,16,2,21,0,71,10,72,0,196,0
    db 7,243,9,243,9,244,0,253,241,0,243,12,242,15,247,12,0,2,106,2,2,25,136,0
    db 137,0,0,188,0,187,238,0,253,18,255,0,248,247,245,249,244,253,243,254,234,3,241,9
    db 246,16,253,22,0,90,23,0,0,168,3,238,11,245,16,252,20,3,12,10,7,16,2,21
    db 0,71,10,115,0,194,0,247,244,242,241,243,244,241,0,0,3,8,12,9,13,7,13,27
    db 0,106,2,2,25,136,0,137,0,0,188,0,187,238,0,253,18,255,0,248,247,245,249,244
    db 253,243,254,234,3,241,9,246,16,253,22,0,90,23,0,0,168,3,238,11,245,16,252,20
    db 3,12,10,7,16,2,21,0,71,15,91,0,196,0,9,243,12,243,11,244,0,253,240,0
    db 242,10,242,13,242,243,243,246,240,0,0,3,11,12,12,13,9,13,106,2,3,25,136,0
    db 137,0,0,188,0,187,238,0,253,18,255,0,248,247,245,249,244,253,243,254,234,3,241,9
    db 246,16,253,22,0,90,23,0,0,168,3,238,11,245,16,252,20,3,12,10,7,16,2,21
    db 0,71,8,43,0,174,0,4,10,8,3,8,253,4,246,252,247,248,253,248,3,8,91,0
    db 174,0,4,10,8,3,8,253,4,246,252,247,248,253,248,3,254,1,2,25,0,0,137,0
    db 24,0,30,178,7,237,5,238,1,0,4,17,7,20,28,78,25,0,226,178,226,178,248,239
    db 246,242,242,247,239,254,245,0,248,2,0,18,7,255,8,255,11,2,8,5,11,17,8,18
    db 10,101,0,194,0,247,244,242,241,243,244,241,0,0,3,8,12,9,13,7,13,27,0,103
    db 2,2,29,143,0,69,0,252,225,245,234,244,246,243,249,240,254,241,2,245,4,239,14,255
    db 0,0,251,1,247,0,249,0,199,234,0,0,85,0,86,0,85,22,0,0,198,0,247,0
    db 247,1,0,16,15,11,4,15,2,23,251,18,243,11,234,17,120,0,69,0,254,23,249,16
    db 245,10,239,3,238,253,245,247,249,241,253,236,0,251,2,233,7,240,11,246,19,252,17,4
    db 11,10,7,16,254,1,3,25,0,0,137,0,24,0,30,178,7,237,5,238,1,0,4,17
    db 7,20,28,78,25,0,226,178,226,178,248,239,246,242,242,247,239,254,245,0,248,2,0,18
    db 7,255,8,255,11,2,8,5,11,17,8,18,8,29,0,174,0,4,10,8,3,9,253,3
    db 246,253,247,247,253,248,3,8,77,0,174,0,4,10,8,3,9,253,3,246,253,247,247,253
    db 248,3,160,3,2,26,99,0,186,0,24,253,99,0,0,236,183,0,0,198,68,0,0,237
    db 188,0,0,190,73,0,0,236,159,0,244,254,243,255,230,3,235,9,239,14,245,19,249,23
    db 254,27,2,26,7,23,11,19,16,14,21,9,14,101,0,165,0,237,254,240,250,245,245,244
    db 232,253,226,3,225,12,232,11,245,16,250,19,253,25,5,0,70,0,69,178,3,3,43,173
    db 0,140,0,23,251,18,244,11,236,4,231,0,242,165,0,3,235,8,241,13,248,17,253,24
    db 2,20,7,0,236,235,250,233,253,240,2,241,6,244,9,247,12,247,244,244,247,242,250,240
    db 254,239,3,241,6,243,10,247,14,250,18,254,21,2,21,5,17,10,14,12,10,15,6,19
    db 3,15,254,13,250,12,248,9,243,9,12,11,9,13,6,9,173,0,121,0,242,254,246,248
    db 249,244,252,239,67,0,254,16,250,12,246,8,16,76,0,121,0,238,253,244,246,250,240,253
    db 233,3,233,7,240,12,245,17,253,17,3,12,10,7,16,2,23,254,23,249,17,244,10,54
    db 2,3,9,72,0,93,0,48,90,25,0,195,144,0,185,233,0,0,70,195,113,25,0,8
    db 36,0,220,0,4,10,8,2,9,254,3,246,253,246,247,253,248,3,8,84,0,220,0,4
    db 10,8,2,9,254,3,246,253,246,247,253,248,3,244,1,1,4,10,0,59,0,0,20,108
    db 0,0,236,232,3,1,5,10,0,59,0,0,20,118,0,118,0,0,236,175,0,1,8,3
    db 0,123,0,10,30,12,30,17,0,251,235,251,234,253,236,232,0,175,0,1,8,42,0,180
    db 0,246,226,244,226,239,0,5,21,5,22,3,20,24,0,250,0,1,8,47,0,27,0,246
    db 226,244,226,239,0,5,21,4,22,4,20,24,0,103,1,2,7,89,0,183,0,249,224,250
    db 225,232,0,254,3,10,30,12,30,7,41,0,183,0,249,224,251,225,232,0,254,3,10,30
    db 12,30,103,1,2,8,89,0,180,0,246,226,244,226,239,0,5,21,5,22,3,20,24,0
    db 8,41,0,180,0,247,226,243,226,240,0,5,21,4,22,4,20,24,0,120,1,1,16,20
    db 0,93,0,2,15,6,10,9,5,11,2,11,254,9,251,6,246,3,241,253,242,250,246,247
    db 251,245,254,245,2,247,5,250,10,23,3,3,12,18,0,14,0,2,8,3,5,11,4,11
    db 252,4,251,1,248,255,248,252,251,245,251,245,5,253,5,12,86,0,14,0,1,8,3,5
    db 11,4,12,252,3,251,1,248,255,248,253,251,244,251,245,5,253,5,12,152,0,14,0,1
    db 8,4,5,11,4,11,252,4,251,1,248,255,248,252,251,245,251,245,5,252,5,60,2,1
    db 48,97,0,185,0,24,253,22,247,247,238,239,7,236,3,239,253,242,247,245,241,250,234,62
    db 0,0,240,192,0,0,251,0,251,0,251,0,251,57,0,0,239,201,0,7,237,10,241,14
    db 247,19,253,20,3,18,6,0,236,239,250,234,253,237,2,240,6,243,10,241,21,247,27,236
    db 0,0,17,18,0,0,5,0,5,0,6,0,4,238,0,0,16,20,0,8,29,15,22,13
    db 10,16,6
; bold : 204 glyphes, 14549 octets
svg_font_bold_off:
    dw 0,3,52,77,150,254,396,520,534,576,618,654,684,704,718,756
    dw 774,859,887,955,1059,1108,1182,1295,1321,1463,1574,1647,1702,1722,1747,1767
    dw 1864,2053,2100,2202,2268,2333,2365,2393,2475,2507,2537,2581,2617,2639,2701,2745
    dw 2842,2903,3004,3071,3159,3185,3243,3279,3355,3385,3409,3439,3465,3483,3509,3529
    dw 3543,3571,3668,3761,3827,3920,4003,4057,4174,4234,4279,4350,4392,4408,4498,4554
    dw 4643,4730,4819,4867,4945,4999,5055,5087,5171,5201,5255,5281,5363,5379,5461,5503
    dw 5506,5555,5629,5707,5804,5856,5881,6012,6069,6253,6336,6373,6391,6405,6588,6606
    dw 6695,6736,6786,6874,6902,6966,7018,7056,7100,7130,7199,7236,7321,7413,7556,7653
    dw 7725,7797,7877,7967,8068,8169,8222,8329,8386,8443,8508,8594,8649,8704,8767,8851
    dw 8930,9017,9139,9261,9391,9531,9682,9712,9824,9907,9990,10081,10193,10242,10309,10433
    dw 10555,10677,10807,10947,11098,11249,11399,11506,11614,11722,11838,11975,12016,12057,12106,12176
    dw 12293,12392,12506,12620,12742,12874,13017,13085,13183,13264,13345,13434,13544,13623,13720,13828
    dw 13917,14061,14139,14153,14169,14189,14209,14229,14266,14303,14343,14451
svg_font_bold_data:
    db 4,1,0,30,1,2,4,52,0,61,0,226,0,249,122,43,0,16,15,0,18,0,1,10
    db 5,6,7,4,9,1,8,255,7,252,5,250,1,246,255,246,251,250,249,252,248,255,247,1
    db 249,4,251,6,216,1,2,4,51,0,183,0,251,190,232,0,251,66,4,104,0,183,0,251
    db 190,231,0,251,66,134,2,2,28,125,0,105,0,250,228,32,0,0,230,219,0,246,205,229
    db 0,10,51,231,0,247,205,229,0,9,51,227,0,0,26,34,0,6,28,225,0,0,27,36
    db 0,9,51,28,0,246,205,25,0,10,51,27,0,246,205,30,0,0,229,4,67,0,77,0
    db 25,0,6,28,231,0,60,2,3,36,65,0,10,0,226,3,232,8,0,33,26,247,28,251
    db 0,38,224,15,246,8,249,9,252,9,255,12,4,17,11,14,17,9,22,4,0,19,17,0
    db 0,238,27,252,25,248,244,227,235,7,237,3,0,219,26,245,12,249,9,247,5,246,2,242
    db 253,239,246,242,239,246,232,251,0,230,239,0,5,65,0,144,0,244,252,252,247,3,247,13
    db 249,5,82,0,40,0,13,6,4,9,252,9,243,8,133,3,5,16,51,0,185,0,19,253
    db 14,244,8,238,3,232,253,232,248,238,243,244,236,253,237,3,243,12,248,18,253,24,2,24
    db 8,18,13,12,6,181,0,183,0,205,164,205,165,226,0,51,92,51,91,12,51,0,159,0
    db 250,253,252,245,254,239,2,239,4,245,6,253,7,3,4,11,1,17,255,17,252,11,16,179
    db 0,112,0,19,253,14,244,8,238,3,232,253,232,248,238,243,245,236,252,237,4,243,11,248
    db 18,253,24,2,24,8,18,13,12,12,179,0,86,0,250,253,252,245,254,239,2,239,4,245
    db 6,253,7,3,4,11,1,17,255,17,252,11,238,2,3,36,79,0,185,0,27,252,10,250
    db 8,248,5,246,2,245,253,239,248,243,244,245,242,246,36,221,8,19,7,19,40,0,244,225
    db 237,226,38,219,209,0,242,14,231,244,227,251,228,4,235,11,243,16,251,21,2,18,7,14
    db 11,10,14,10,242,21,252,21,2,12,5,11,8,8,11,6,13,4,11,79,0,156,0,244
    db 253,252,251,254,249,3,243,9,244,16,12,5,6,1,8,255,6,252,5,9,66,0,78,0
    db 245,245,251,242,2,246,7,249,9,251,11,254,15,2,14,6,10,1,1,4,51,0,183,0
    db 251,190,232,0,251,66,83,1,1,18,10,0,70,0,3,31,6,29,12,28,17,25,31,0
    db 241,231,245,228,249,226,254,226,2,227,7,227,11,228,15,232,225,0,239,24,244,27,250,29
    db 83,1,1,18,77,0,70,0,253,226,249,227,245,229,239,232,225,0,15,24,11,28,7,29
    db 2,29,254,30,249,30,245,28,241,25,31,0,17,231,11,228,7,227,33,2,1,15,86,0
    db 195,0,251,209,46,14,5,224,213,253,28,219,228,241,236,39,239,217,227,15,27,37,214,3
    db 5,32,45,242,251,47,60,2,1,12,87,0,104,0,48,0,0,229,208,0,0,207,228,0
    db 0,49,208,0,0,27,48,0,0,49,28,0,29,1,1,7,57,0,27,0,247,226,243,226
    db 229,0,7,32,5,31,36,0,66,1,1,4,8,0,53,0,0,31,67,0,0,225,29,1
    db 1,16,15,0,18,0,1,10,5,6,7,4,9,1,8,255,7,252,5,250,1,246,255,246
    db 251,250,249,252,248,255,247,1,249,4,251,6,157,1,1,6,104,0,183,0,222,164,222,165
    db 222,0,34,92,34,91,60,2,2,22,137,0,91,0,254,229,252,233,247,237,244,243,240,247
    db 235,253,236,3,240,9,244,13,244,30,252,39,2,28,4,23,8,19,13,13,16,9,21,3
    db 20,253,16,248,12,242,12,226,16,48,0,91,0,1,229,4,236,8,245,12,252,12,4,8
    db 11,4,20,2,27,254,28,252,19,248,12,244,4,244,252,248,244,252,237,60,2,1,11,106
    db 0,0,0,217,0,0,106,0,17,1,19,251,251,248,249,235,239,237,23,59,47,32,0,60
    db 2,1,31,138,0,0,0,192,0,192,0,0,27,46,46,22,24,13,18,3,16,255,10,251
    db 7,249,4,247,1,236,251,235,242,235,25,16,13,21,10,28,3,17,255,14,251,11,248,9
    db 246,5,244,2,243,254,241,252,243,238,231,229,229,232,234,0,255,80,0,60,2,1,49,131
    db 0,142,0,253,239,247,243,244,246,240,250,0,255,20,252,14,247,8,244,3,239,254,241,250
    db 243,246,244,242,248,238,250,232,254,228,3,232,7,0,33,24,247,24,253,18,2,11,5,7
    db 9,2,12,252,12,251,5,247,3,230,3,242,0,0,30,14,0,26,3,7,4,5,5,3
    db 12,254,9,252,7,248,4,244,1,233,252,240,247,238,26,25,13,16,4,19,1,25,253,19
    db 248,13,242,60,2,2,11,142,0,38,0,234,0,0,218,218,0,0,38,178,0,0,27,80
    db 118,36,0,0,141,22,0,9,82,0,99,0,1,14,0,16,1,9,255,0,251,247,250,246
    db 222,205,44,0,60,2,1,34,77,0,117,0,16,254,13,251,12,248,9,246,6,242,2,239
    db 254,238,249,240,246,243,242,247,238,250,234,254,229,3,234,7,0,34,22,247,25,253,16,2
    db 11,5,6,9,3,13,252,15,243,9,236,4,241,254,243,253,241,9,7,93,99,0,0,223
    db 191,0,253,220,9,2,60,2,2,37,9,0,78,0,2,31,8,29,7,13,9,11,12,10
    db 15,7,18,4,21,2,12,255,12,255,0,225,246,2,244,1,236,254,241,250,245,248,249,244
    db 251,227,1,0,6,8,9,7,11,4,14,2,21,252,17,245,10,237,4,232,252,229,243,236
    db 236,244,231,251,238,3,240,6,242,11,246,15,249,21,15,75,0,28,0,10,2,8,6,6
    db 10,2,14,254,12,251,9,249,6,245,2,241,252,246,247,252,244,3,239,10,243,7,252,60
    db 2,1,10,28,0,0,0,34,75,35,75,166,0,0,33,66,0,65,0,0,231,222,177,221
    db 177,60,2,3,36,73,0,185,0,15,255,14,252,12,250,10,248,6,245,2,242,253,241,249
    db 244,246,246,243,249,18,244,15,240,4,246,1,244,254,242,250,244,246,246,244,249,240,251,238
    db 254,229,4,236,9,243,16,252,20,3,17,7,14,12,10,13,8,235,19,250,12,254,15,2
    db 14,6,11,9,8,12,6,14,73,0,157,0,247,255,249,252,252,250,254,248,2,248,5,249
    db 15,246,16,9,5,7,1,9,255,8,251,6,249,4,15,45,0,49,0,2,247,5,248,9
    db 251,12,255,12,1,9,5,6,7,1,9,252,13,246,9,244,8,252,2,237,243,251,247,60
    db 2,2,36,137,0,105,0,254,225,248,226,249,243,247,245,244,247,241,248,239,252,235,254,243
    db 1,244,1,0,31,11,254,11,0,20,1,15,6,11,9,7,11,6,30,254,0,242,241,245
    db 251,241,254,235,4,239,12,246,18,252,24,4,27,13,20,20,13,25,4,18,254,16,249,14
    db 245,10,241,7,236,15,71,0,154,0,246,254,248,250,250,246,255,242,1,244,5,247,7,250
    db 11,254,15,4,10,10,4,12,253,16,247,14,249,4,29,1,2,16,15,0,121,0,1,10
    db 5,7,7,3,9,1,8,255,7,253,5,249,1,246,255,246,251,250,249,252,248,255,247,1
    db 249,4,251,6,16,15,0,18,0,1,10,5,6,7,4,9,1,8,255,7,252,5,250,1
    db 246,255,246,251,250,249,252,248,255,247,1,249,4,251,6,29,1,2,16,15,0,121,0,1
    db 10,5,7,7,3,9,1,8,255,7,253,5,249,1,246,255,246,251,250,249,252,248,255,247
    db 1,249,4,251,6,7,57,0,27,0,247,226,243,226,229,0,7,32,5,31,36,0,60,2
    db 1,7,135,0,25,0,132,55,0,18,124,62,0,226,171,216,85,221,60,2,2,4,11,0
    db 101,0,0,27,124,0,0,229,4,11,0,52,0,0,28,124,0,0,228,60,2,1,7,11
    db 0,55,0,86,35,170,40,0,30,124,194,0,238,132,201,221,1,2,28,35,0,70,0,1
    db 12,4,9,18,19,17,14,4,6,1,8,254,7,252,5,249,4,246,1,235,252,234,247,243
    db 28,27,11,32,4,24,253,17,247,11,241,4,238,253,238,246,242,239,242,244,246,251,249,255
    db 247,0,249,223,0,16,30,0,18,0,2,10,5,6,7,4,8,1,9,255,7,252,5,250
    db 1,246,255,246,251,250,249,252,247,255,248,1,249,4,251,6,129,3,2,75,217,0,92,0
    db 253,232,247,235,242,241,247,252,244,255,240,4,246,12,254,0,242,245,247,252,245,255,235,3
    db 241,11,247,15,253,21,2,16,5,14,9,12,12,9,15,5,17,2,25,254,20,251,254,204
    db 0,251,0,252,3,242,6,253,5,1,5,4,6,16,1,21,254,20,250,16,245,14,243,9
    db 240,6,238,2,231,253,236,248,240,243,244,239,249,235,253,233,3,234,6,239,10,242,14,245
    db 18,250,21,254,31,4,30,8,0,232,228,248,224,252,227,3,231,9,236,13,242,19,247,23
    db 253,28,2,22,5,21,10,19,13,16,16,13,18,10,22,7,24,2,25,253,23,248,19,242
    db 15,238,9,234,15,89,0,76,0,1,244,5,248,7,251,8,255,11,2,7,7,5,11,2
    db 13,1,28,250,1,248,0,245,255,248,252,245,243,178,2,2,10,135,0,0,0,243,44,189
    db 0,243,212,214,0,32,92,33,92,47,0,32,164,33,164,9,99,0,119,0,253,11,252,13
    db 252,12,253,243,252,242,253,247,243,213,47,0,160,2,3,23,80,0,183,0,32,253,23,249
    db 11,247,6,244,2,240,254,242,251,244,247,247,244,252,0,255,16,249,12,243,3,246,1,243
    db 254,241,250,243,247,245,234,246,228,252,188,0,0,92,0,91,11,84,0,110,0,15,2,9
    db 4,5,6,1,9,254,9,250,6,247,4,241,1,236,0,0,215,11,62,0,80,0,0,208
    db 25,0,15,2,9,5,6,8,1,10,255,9,250,7,246,5,241,2,125,2,1,30,101,0
    db 153,0,236,252,242,243,247,237,253,230,3,230,8,237,14,244,21,252,22,2,24,7,0,224
    db 232,249,230,253,230,3,236,9,240,14,245,19,249,23,254,26,2,26,8,23,12,19,17,14
    db 21,9,26,3,27,253,26,247,244,224,235,9,228,2,2,16,175,0,93,0,253,228,247,233
    db 241,237,237,243,231,249,227,253,204,0,0,92,0,91,57,0,27,253,23,249,19,243,14,238
    db 9,234,12,134,0,92,0,253,27,246,18,240,10,233,4,236,0,0,137,16,0,21,2,15
    db 8,11,12,7,17,48,2,1,13,128,0,0,0,151,0,0,92,0,91,105,0,0,224,190
    db 0,0,216,62,0,0,224,194,0,0,209,66,0,37,2,1,11,61,0,0,0,218,0,0
    db 92,0,91,105,0,0,224,189,0,0,209,62,0,0,224,194,0,212,2,1,38,92,0,103
    db 0,73,0,0,161,226,248,221,253,231,3,235,8,239,14,244,18,248,23,254,29,3,26,8
    db 23,14,19,18,14,24,8,28,3,29,253,26,248,243,225,237,7,233,3,240,254,243,250,245
    db 247,248,244,250,241,255,238,1,239,4,241,6,244,9,247,12,250,15,254,14,0,11,2,0
    db 38,221,0,253,2,1,13,173,0,0,0,217,0,0,79,184,0,0,177,217,0,0,92,0
    db 91,39,0,0,184,72,0,0,72,39,0,133,1,1,12,91,0,0,0,173,0,0,22,22
    db 10,0,119,234,10,0,22,83,0,0,234,234,246,0,137,22,246,75,1,1,19,4,0,202
    db 255,243,1,246,2,0,32,9,255,9,255,12,2,9,10,3,21,0,86,0,85,39,0,0
    db 170,0,171,254,234,250,240,248,243,244,248,242,251,152,2,1,15,170,0,0,0,212,0,208
    db 77,240,244,0,191,217,0,0,92,0,91,39,0,0,172,7,11,8,11,49,62,43,0,193
    db 175,53,2,1,8,23,0,0,0,0,92,0,91,39,0,0,180,0,181,74,0,0,224,175
    db 3,1,28,100,0,0,0,234,72,234,71,255,0,1,241,1,234,1,235,0,171,221,0,0
    db 92,0,91,53,0,22,186,21,186,1,0,23,70,23,70,52,0,0,164,0,165,220,0,0
    db 87,1,19,0,22,1,15,255,0,232,184,233,185,45,3,1,19,185,0,0,0,207,0,216
    db 69,216,69,255,0,1,230,2,230,0,170,221,0,0,92,0,91,49,0,40,188,39,187,1
    db 0,255,25,255,25,0,87,35,0,28,3,2,24,189,0,92,0,254,229,249,233,244,237,239
    db 242,234,247,229,253,229,3,234,9,239,14,244,19,249,23,254,27,2,26,7,23,12,19,17
    db 14,22,9,27,3,27,253,22,247,17,242,12,237,7,233,20,56,0,92,0,2,230,9,236
    db 8,247,12,251,15,254,15,2,12,5,8,9,9,20,2,26,254,25,247,20,248,9,244,6
    db 241,1,241,255,244,250,248,247,247,236,116,2,2,16,81,0,183,0,31,252,21,245,12,237
    db 4,233,255,240,251,242,247,243,242,246,238,250,232,254,240,0,0,191,217,0,0,92,0,91
    db 10,79,0,151,0,239,0,0,202,12,0,15,1,11,5,8,9,2,12,253,15,245,9,28
    db 3,2,26,189,0,92,0,253,227,248,232,242,236,236,243,44,206,206,0,223,41,253,0,229
    db 3,234,9,239,14,244,19,249,23,254,27,2,26,7,23,12,19,17,14,22,9,27,3,27
    db 253,22,247,17,242,12,237,7,233,20,56,0,92,0,2,230,9,236,8,247,12,251,15,254
    db 15,2,12,5,8,9,9,20,2,26,254,25,247,20,248,9,244,6,241,1,241,255,244,250
    db 248,247,247,236,148,2,2,18,76,0,183,0,33,252,22,246,10,246,6,242,2,239,255,244
    db 253,246,243,240,239,246,54,176,213,0,212,70,236,0,0,186,217,0,0,92,0,91,11,73
    db 0,151,0,245,0,0,207,12,0,17,1,11,5,6,8,2,11,254,11,249,8,245,4,39
    db 2,1,41,131,0,51,0,251,234,243,239,235,245,227,252,229,3,232,8,0,37,27,245,28
    db 251,12,2,8,4,4,6,2,8,255,6,252,6,244,9,237,9,243,7,241,11,245,15,252
    db 21,4,22,12,17,20,10,26,3,27,253,27,247,244,225,233,8,235,3,247,255,249,252,251
    db 250,255,249,2,247,6,249,26,242,24,243,15,239,4,245,67,2,1,10,93,0,0,0,218
    db 0,0,76,0,75,206,0,0,32,69,0,69,0,0,224,206,0,244,2,1,26,172,0,65
    db 0,254,237,249,240,246,243,241,245,237,250,233,253,234,3,237,6,242,10,245,14,250,16,254
    db 19,0,118,38,0,0,144,3,237,7,243,11,249,16,254,16,2,12,8,6,13,2,18,0
    db 112,39,0,138,2,1,15,166,0,183,0,225,164,225,165,214,0,225,92,225,91,39,0,34
    db 147,3,246,4,240,3,242,3,14,4,16,3,10,34,109,199,3,1,35,248,0,183,0,232
    db 164,233,165,212,0,231,96,254,8,254,13,253,12,255,10,254,246,254,244,253,244,254,247,232
    db 160,212,0,232,92,233,91,38,0,23,156,4,241,3,238,2,241,3,15,3,17,3,13,26
    db 103,37,0,27,153,3,244,3,238,2,241,2,15,4,18,3,15,23,100,155,2,1,12,171
    db 0,0,0,211,0,214,69,213,187,215,0,61,94,199,89,43,0,39,190,39,66,41,0,199
    db 165,112,2,1,9,80,0,108,0,38,75,42,0,195,144,0,185,218,0,0,70,195,113,42
    db 0,67,2,1,12,142,0,0,0,188,0,188,0,0,25,88,126,170,0,0,32,66,0,66
    db 0,0,231,168,130,90,0,75,1,1,10,78,0,216,255,196,0,0,112,0,111,60,0,0
    db 229,228,0,0,171,0,171,28,0,157,1,1,6,36,0,183,0,34,164,34,165,222,0,222
    db 92,222,91,75,1,1,10,6,0,242,255,28,0,0,85,0,85,228,0,0,27,61,0,0
    db 144,0,145,195,0,60,2,1,7,6,0,65,0,55,119,18,0,62,137,226,0,215,80,221
    db 176,155,1,1,4,106,0,216,255,149,0,0,17,107,0,106,1,1,11,53,0,196,0,9
    db 243,11,243,9,244,0,253,231,0,245,8,242,11,244,11,246,9,0,2,92,2,2,31,77
    db 0,143,0,25,253,18,246,12,241,3,234,0,163,230,0,248,19,255,0,247,246,246,250,245
    db 252,240,254,239,3,242,8,247,14,253,20,4,19,11,14,20,8,27,3,25,1,0,6,254
    db 10,252,6,249,4,247,1,236,253,236,249,244,26,25,9,13,83,0,64,0,240,254,246,252
    db 251,248,254,247,1,249,4,251,13,252,12,2,9,6,6,8,3,12,0,12,121,2,2,25
    db 58,0,149,0,0,241,255,244,1,0,15,14,11,5,14,1,21,252,17,242,11,233,4,225
    db 252,225,245,233,245,246,243,249,241,254,242,2,246,4,241,12,254,0,249,241,227,0,0,98
    db 0,97,38,0,17,86,0,112,0,243,254,248,249,251,244,254,239,0,252,2,239,4,242,9
    db 248,13,253,11,3,8,8,5,14,2,18,254,18,251,13,247,7,2,2,1,30,77,0,253
    db 255,237,2,239,6,244,10,246,13,250,19,255,22,2,23,6,19,11,14,13,10,17,5,19
    db 2,25,254,19,249,244,226,240,6,240,3,243,253,247,248,250,243,254,237,2,238,6,243,10
    db 249,12,253,21,4,18,8,0,224,238,248,121,2,2,25,64,0,253,255,235,5,239,14,245
    db 22,253,32,3,31,11,23,11,10,13,6,15,2,14,255,11,251,15,242,2,0,254,12,255
    db 16,0,45,38,0,0,158,0,159,227,0,248,18,255,0,241,241,245,252,17,78,0,28,0
    db 13,2,9,7,5,12,1,16,0,4,255,18,251,14,247,8,242,2,245,254,247,247,251,243
    db 254,238,2,238,5,243,9,248,79,2,2,28,78,0,142,0,25,252,20,244,10,243,5,241
    db 2,237,0,237,166,0,3,242,7,245,11,249,14,254,25,3,22,8,0,226,235,249,228,253
    db 236,2,239,6,242,10,245,14,249,18,254,22,2,22,6,19,10,14,13,10,16,6,9,78
    db 0,115,0,246,254,248,251,250,247,253,243,53,0,255,11,251,10,248,6,131,1,1,24,97
    db 0,111,0,223,0,0,145,218,0,0,111,235,0,0,19,21,10,0,10,2,16,4,12,7
    db 8,10,6,27,4,20,254,15,252,246,228,246,2,245,2,249,254,251,253,252,243,0,248,33
    db 0,121,2,2,39,65,0,142,0,16,254,14,249,11,245,1,0,3,18,32,0,0,186,0
    db 186,254,237,250,241,246,244,235,244,225,253,229,1,231,7,0,30,27,248,27,253,17,4,10
    db 11,3,17,0,3,0,9,1,8,255,0,248,247,247,249,245,253,244,254,241,3,243,6,245
    db 11,246,22,253,31,3,30,11,23,11,11,13,6,15,77,0,111,0,241,252,247,242,253,232
    db 3,233,10,242,15,251,13,2,8,7,6,11,1,18,0,4,255,20,251,13,247,7,145,2
    db 1,27,58,0,155,0,255,236,255,243,2,0,8,9,10,6,11,4,12,1,20,253,16,247
    db 11,240,3,233,0,165,218,0,0,82,253,16,249,11,243,3,242,253,247,247,251,241,254,237
    db 0,190,218,0,0,98,0,97,38,0,49,1,2,12,39,0,195,0,15,252,4,250,2,247
    db 254,247,252,250,241,252,241,4,252,6,254,9,2,9,4,6,6,58,0,140,0,0,186,0
    db 186,218,0,0,70,0,70,49,1,2,12,18,0,176,0,2,9,4,6,15,4,15,252,4
    db 250,2,247,254,247,252,250,241,252,241,4,252,6,19,9,0,195,255,242,0,245,3,0,30
    db 8,254,10,255,13,5,4,6,1,11,0,74,0,75,38,0,0,178,0,179,255,244,252,245
    db 250,246,247,249,243,251,108,2,1,18,58,0,108,0,255,240,255,240,1,0,8,11,8,10
    db 39,43,43,0,201,195,59,177,212,0,215,57,240,243,0,212,218,0,0,98,0,97,38,0
    db 49,1,1,5,58,0,0,0,218,0,0,98,0,97,38,0,214,3,1,42,184,0,142,0
    db 21,253,15,247,9,240,3,233,0,165,218,0,0,82,254,16,249,11,244,3,243,253,248,248
    db 251,243,254,238,0,186,218,0,0,82,254,16,249,11,244,3,243,253,247,247,252,241,254,237
    db 0,190,218,0,0,70,0,70,29,0,5,238,2,0,8,9,10,6,23,5,14,255,12,252
    db 10,250,7,247,3,0,7,9,11,6,145,2,1,25,99,0,142,0,21,253,15,247,11,240
    db 3,233,0,165,218,0,0,82,255,13,251,9,249,6,246,2,242,253,247,247,251,241,254,237
    db 0,190,218,0,0,70,0,70,29,0,5,238,2,0,8,9,11,6,107,2,2,24,147,0
    db 70,0,254,235,250,238,246,241,242,246,239,250,237,253,237,3,240,6,243,10,245,15,250,18
    db 254,21,2,22,6,17,10,15,13,10,17,6,20,2,18,254,16,250,14,246,10,241,7,239
    db 16,50,0,70,0,2,238,5,243,9,248,13,253,13,3,9,8,5,13,2,18,254,18,251
    db 13,247,8,243,3,243,253,247,248,251,243,121,2,2,23,98,0,142,0,21,252,17,242,11
    db 233,4,225,252,225,244,233,239,242,235,251,242,2,246,4,241,12,254,0,2,236,0,200,218
    db 0,0,100,0,101,31,0,5,238,2,0,15,14,11,5,16,86,0,112,0,243,254,248,249
    db 251,244,254,239,0,252,2,239,4,242,9,248,13,253,11,3,8,8,5,14,2,18,253,23
    db 247,13,121,2,2,24,104,0,253,255,1,21,255,0,241,241,245,252,242,254,235,5,239,14
    db 245,22,253,32,3,31,11,23,11,10,13,6,15,2,14,255,11,251,15,242,1,0,4,18
    db 32,0,0,156,0,155,218,0,16,78,0,27,0,13,3,9,7,5,11,1,17,0,4,255
    db 18,251,14,247,8,242,2,244,254,248,247,251,243,254,238,3,233,10,242,198,1,1,21,98
    db 0,142,0,7,0,6,255,253,220,251,1,250,1,237,252,248,252,250,249,251,247,255,244,0
    db 185,218,0,0,70,0,70,29,0,6,232,1,0,8,10,9,9,12,5,241,1,1,36,118
    db 0,41,0,252,238,245,242,237,247,230,253,231,2,235,7,0,31,24,248,23,252,16,4,4
    db 4,1,4,254,7,248,6,236,9,234,12,244,13,252,19,3,17,12,13,17,7,23,2,25
    db 254,24,247,244,229,237,7,237,3,244,254,251,249,3,250,8,250,19,248,20,246,14,243,3
    db 247,178,1,1,24,79,0,28,0,12,1,12,3,0,228,241,251,236,254,233,5,248,5,249
    db 9,252,12,254,16,0,67,238,0,0,16,21,13,11,29,24,0,0,227,39,0,0,227,217
    db 0,0,189,1,249,4,251,145,2,1,25,148,0,140,0,0,186,0,186,227,0,251,18,254
    db 0,248,247,246,249,231,251,236,3,240,10,246,15,252,24,0,91,38,0,0,174,2,243,4
    db 247,7,250,10,254,15,3,9,9,4,14,2,20,0,66,57,2,1,13,53,0,0,0,230
    db 70,229,70,40,0,27,176,4,241,1,242,1,0,6,29,27,80,40,0,229,186,229,186,88
    db 3,1,39,124,0,49,0,253,13,252,18,252,18,253,13,255,0,253,243,252,238,252,238,252
    db 242,245,208,215,0,236,70,237,70,37,0,17,194,3,240,2,239,2,243,1,0,1,10,2
    db 12,2,12,2,7,17,67,42,0,16,189,3,244,2,240,1,243,1,0,2,13,3,17,4
    db 16,16,62,38,0,236,186,235,186,215,0,66,2,1,12,49,0,71,0,211,69,43,0,27
    db 211,27,45,44,0,210,187,48,185,212,0,227,48,227,208,212,0,57,2,1,24,0,0,140
    db 0,42,0,26,177,3,245,2,243,3,13,3,11,26,79,41,0,226,177,227,177,246,237,242
    db 242,240,248,237,254,245,0,248,2,0,30,6,255,9,255,11,2,8,6,10,17,3,7,232
    db 1,1,10,117,0,0,0,146,0,0,23,65,88,195,0,0,29,104,0,0,231,193,170,65
    db 0,138,1,1,38,91,0,216,255,222,3,246,5,249,6,253,9,255,11,0,40,254,10,250
    db 7,246,4,242,1,0,30,14,1,10,4,6,7,2,10,0,40,1,11,3,9,7,7,10
    db 4,34,4,0,228,240,252,251,251,255,247,0,219,253,242,246,247,240,251,0,254,16,251,10
    db 247,3,243,0,218,1,247,5,251,16,253,39,2,1,5,57,0,194,0,27,0,0,130,0
    db 130,229,0,138,1,1,38,10,0,244,255,16,3,5,5,1,9,0,38,3,13,10,9,16
    db 5,0,2,240,5,246,9,253,14,0,37,255,9,251,5,240,4,0,28,34,252,10,252,6
    db 249,4,247,1,245,0,216,2,246,6,249,10,252,14,255,0,226,242,255,246,252,250,249,254
    db 246,0,216,255,245,252,247,250,250,246,251,222,253,60,2,1,18,69,0,77,0,240,6,243
    db 1,241,252,242,245,0,29,14,10,18,3,15,255,20,249,16,251,12,255,15,4,14,11,0
    db 227,242,246,238,252,241,2,4,1,0,30,1,2,16,58,0,119,0,255,246,251,249,249,252
    db 247,255,248,1,249,4,251,7,255,10,1,9,5,7,7,4,8,1,9,255,7,252,5,249
    db 4,21,0,76,0,30,0,7,134,213,0,60,2,1,34,93,0,166,0,21,253,16,249,245
    db 227,239,6,241,2,243,254,246,248,251,242,254,238,2,238,6,243,9,248,13,254,20,3,19
    db 6,0,225,240,250,239,253,0,232,233,0,0,25,234,7,240,13,245,21,253,30,2,21,4
    db 18,8,13,11,9,13,7,14,4,0,20,23,0,60,2,1,36,88,0,185,0,26,253,22
    db 249,245,227,238,6,240,2,248,255,249,253,252,249,254,246,0,232,47,0,0,228,209,0,0
    db 238,255,245,251,247,243,246,90,0,0,223,190,0,191,0,0,31,17,11,4,9,2,12,0
    db 18,233,0,0,28,23,0,0,24,2,17,5,13,9,10,11,7,13,4,60,2,2,28,24
    db 0,90,0,1,13,5,12,240,16,19,18,15,240,12,5,13,2,13,254,12,251,15,16,19
    db 238,240,240,5,245,2,242,254,243,251,245,16,240,237,238,241,15,244,252,243,254,243,2,244
    db 4,241,241,237,18,16,16,251,12,16,49,0,90,0,2,247,5,249,8,251,9,254,9,2
    db 8,5,5,7,2,9,254,10,251,7,248,5,247,2,247,254,248,251,251,249,60,2,1,23
    db 73,0,108,0,33,75,39,0,208,162,25,0,0,234,225,0,0,239,31,0,0,234,225,0
    db 0,228,220,0,0,28,225,0,0,22,31,0,0,17,225,0,0,22,24,0,209,94,39,0
    db 39,2,2,4,57,0,194,0,27,0,0,154,229,0,4,57,0,44,0,27,0,0,154,229
    db 0,230,1,2,49,15,0,100,0,1,10,4,9,12,12,243,12,252,17,4,15,10,11,16
    db 7,21,3,24,253,21,248,246,233,239,7,237,3,241,253,253,253,255,251,1,250,5,251,20
    db 246,16,248,13,247,8,244,3,243,255,244,253,247,244,244,12,245,4,240,252,239,245,243,239
    db 248,233,253,232,3,236,7,0,26,22,248,22,252,12,1,7,3,4,5,1,6,254,7,249
    db 6,239,8,235,11,242,13,252,9,12,43,0,103,0,2,249,5,249,22,244,2,255,6,7
    db 3,11,255,7,252,7,247,6,241,6,248,250,95,2,2,12,35,0,176,0,1,7,4,6
    db 12,4,13,252,4,250,1,249,255,248,252,251,243,252,244,4,252,5,12,85,0,176,0,2
    db 7,3,6,13,4,12,252,4,250,2,249,254,248,252,251,244,252,243,4,253,5,64,3,3
    db 32,106,0,253,255,237,2,238,5,240,9,242,11,245,14,247,16,251,18,255,19,1,19,6
    db 18,8,16,11,14,14,11,16,9,18,6,19,1,19,255,18,250,16,248,14,245,11,242,9
    db 240,6,238,1,236,255,237,251,238,247,240,245,242,242,245,240,247,238,251,26,106,0,14,0
    db 21,2,18,8,15,12,12,15,8,19,3,21,254,16,252,15,249,13,247,11,245,10,243,7
    db 241,5,240,1,236,254,237,248,241,244,244,241,248,237,254,234,2,235,8,237,12,241,15,244
    db 18,248,28,110,0,33,0,234,4,239,12,247,19,252,23,2,17,5,14,7,12,10,8,14
    db 6,15,2,17,254,15,250,248,239,244,5,245,2,242,253,246,248,250,243,254,239,2,239,5
    db 243,10,248,14,254,14,1,13,5,0,238,244,252,127,1,2,26,51,0,185,0,16,254,11
    db 249,7,245,2,242,0,200,239,0,252,14,243,245,239,252,244,2,246,5,250,9,254,12,3
    db 13,8,8,14,5,19,2,12,1,0,2,252,9,244,3,243,254,242,251,248,17,18,7,11
    db 50,0,135,0,246,255,251,252,252,248,3,249,7,254,9,1,6,4,5,6,1,7,0,5
    db 103,2,2,7,10,0,72,0,47,57,27,241,221,212,35,213,229,241,209,56,7,73,0,72
    db 0,47,57,27,241,221,212,35,213,229,241,209,56,60,2,1,6,135,0,104,0,0,183,229
    db 0,0,46,159,0,0,27,66,1,1,4,8,0,53,0,0,31,67,0,0,225,64,3,4
    db 32,106,0,253,255,237,2,238,5,240,9,242,11,245,14,247,16,251,18,255,19,1,19,6
    db 18,8,16,11,14,14,11,16,9,18,6,19,1,19,255,18,250,16,248,14,245,11,242,9
    db 240,6,238,1,236,255,237,251,238,247,240,245,242,242,245,240,247,238,251,26,106,0,14,0
    db 21,2,18,8,15,12,12,15,8,19,3,21,254,16,252,15,249,13,247,11,245,10,243,7
    db 241,5,240,1,236,254,237,248,241,244,244,241,248,237,254,234,2,235,8,237,12,241,15,244
    db 18,248,15,70,0,35,0,0,113,34,0,18,254,13,250,7,245,3,241,254,245,251,248,243
    db 246,29,206,233,0,232,43,240,0,0,213,11,104,0,95,0,8,2,7,4,3,5,2,8
    db 255,7,252,6,250,3,246,1,244,0,0,220,244,1,1,6,129,0,195,0,191,0,191,0
    db 0,25,65,0,65,0,172,1,2,24,55,0,99,0,243,1,246,5,247,6,249,9,251,10
    db 255,12,1,12,5,10,7,9,9,7,10,4,13,1,12,255,11,252,9,249,7,248,4,245
    db 1,244,255,244,252,246,249,247,247,250,245,251,16,55,0,123,0,7,1,7,4,4,6,1
    db 8,255,8,252,7,249,3,249,2,248,254,250,253,252,249,254,248,2,248,4,250,6,252,60
    db 2,2,12,87,0,112,0,48,0,0,228,208,0,0,208,228,0,0,48,208,0,0,28,48
    db 0,0,48,28,0,4,11,0,0,0,0,27,124,0,0,229,123,1,1,22,88,0,106,0
    db 175,0,0,21,28,28,16,17,4,13,253,7,248,3,245,253,244,248,241,18,18,12,24,5
    db 15,254,12,250,7,246,3,242,254,245,251,246,235,233,243,245,44,0,123,1,1,41,47,0
    db 218,0,14,254,12,251,8,246,2,244,255,248,252,249,250,251,246,252,0,254,11,252,8,250
    db 4,249,2,247,253,242,248,246,242,250,235,253,239,3,239,6,0,24,17,248,17,253,10,1
    db 6,5,2,7,252,9,250,3,245,1,242,0,0,20,12,0,11,1,6,4,3,9,253,8
    db 247,3,245,254,243,248,244,18,17,10,106,1,1,11,82,0,194,0,247,247,243,245,243,245
    db 245,248,230,0,0,3,10,12,11,13,9,13,42,0,148,2,1,29,149,0,140,0,0,186
    db 0,186,227,0,251,19,254,0,243,240,248,252,246,254,242,3,246,9,255,0,1,248,0,244
    db 0,245,0,217,218,0,0,100,0,101,38,0,0,174,3,239,7,246,13,253,14,3,9,9
    db 5,14,2,20,0,66,143,2,1,23,146,0,223,255,236,0,0,101,0,101,235,0,0,155
    db 0,155,236,0,0,103,238,254,241,1,243,4,245,8,249,12,251,16,254,21,2,22,5,17
    db 9,12,11,8,14,4,15,2,76,0,29,1,1,16,15,0,90,0,1,10,5,7,7,3
    db 9,1,8,255,7,253,5,249,1,246,255,246,251,250,249,252,248,255,247,1,249,4,251,6
    db 205,0,1,19,52,0,225,255,254,243,250,246,244,251,238,254,245,0,248,2,0,21,9,254
    db 9,0,7,1,2,6,252,8,240,6,9,19,24,0,253,248,14,248,5,249,123,1,1,12
    db 73,0,216,0,0,146,226,0,0,56,0,9,1,10,0,7,252,251,251,251,246,249,243,16
    db 37,29,132,1,2,16,92,0,140,0,253,236,248,242,242,247,238,253,240,3,242,9,247,14
    db 253,20,3,19,9,14,13,9,18,3,17,253,13,247,9,242,14,33,0,140,0,1,245,3
    db 248,5,251,8,254,9,3,6,9,2,14,254,13,250,9,247,2,248,255,251,251,253,248,103
    db 2,2,7,147,0,68,0,210,200,228,15,35,43,221,44,28,15,46,199,7,84,0,68,0
    db 210,200,228,15,35,43,221,44,28,15,46,199,62,3,4,6,40,0,0,0,50,92,51,91
    db 30,0,206,164,205,165,12,37,0,129,0,1,9,0,10,0,7,252,251,251,251,246,248,243
    db 16,37,30,24,0,0,146,226,0,11,165,0,0,0,0,19,208,0,0,19,48,72,30,0
    db 0,186,15,0,0,235,241,0,0,237,6,140,0,40,0,25,0,0,20,1,23,251,247,251
    db 246,106,3,3,6,40,0,0,0,50,92,51,91,30,0,206,164,205,165,12,37,0,129,0
    db 1,9,0,10,0,7,252,251,251,251,246,248,243,16,37,30,24,0,0,146,226,0,22,134
    db 0,0,0,0,21,28,27,15,18,5,12,253,8,247,2,246,253,244,248,241,19,18,12,24
    db 4,15,254,11,250,8,246,2,243,255,245,251,246,235,233,242,244,45,0,0,231,77,3,4
    db 41,45,0,71,0,239,2,239,7,0,24,17,248,17,252,10,2,6,4,2,8,252,9,249
    db 3,246,1,242,0,0,20,12,0,10,1,6,3,4,10,253,8,247,3,244,253,244,249,244
    db 18,17,9,22,4,14,254,12,250,7,247,3,244,255,248,252,249,249,251,247,251,0,255,11
    db 252,8,250,4,248,2,248,253,242,248,246,242,249,6,49,0,0,0,50,92,51,91,30,0
    db 206,164,205,165,11,169,0,0,0,0,19,208,0,0,19,48,72,29,0,0,186,16,0,0
    db 235,240,0,0,237,6,144,0,40,0,25,0,0,20,0,23,252,247,251,246,221,1,2,28
    db 88,0,66,0,255,245,252,246,238,238,239,241,252,250,255,248,2,249,4,251,7,253,10,255
    db 21,3,22,9,13,228,229,245,224,252,232,3,239,10,245,14,252,18,3,18,10,15,17,13
    db 11,10,6,7,1,9,0,8,33,0,16,92,0,118,0,255,246,251,250,249,252,247,255,248
    db 1,249,4,251,6,255,10,1,10,5,7,7,3,8,2,9,254,7,253,5,249,178,2,3
    db 10,135,0,0,0,243,44,189,0,243,212,214,0,32,92,33,92,47,0,32,164,33,164,9
    db 99,0,119,0,253,11,252,13,252,12,253,243,252,242,253,247,243,213,47,0,11,82,0,239
    db 0,9,243,11,243,10,244,0,253,230,0,245,8,243,11,243,11,246,9,0,2,178,2,3
    db 10,135,0,0,0,243,44,189,0,243,212,214,0,32,92,33,92,47,0,32,164,33,164,9
    db 99,0,119,0,253,11,252,13,252,12,253,243,252,242,253,247,243,213,47,0,11,137,0,237
    db 0,247,247,243,245,243,245,245,248,230,0,0,3,10,12,11,13,9,13,42,0,178,2,3
    db 10,135,0,0,0,243,44,189,0,243,212,214,0,32,92,33,92,47,0,32,164,33,164,9
    db 99,0,119,0,253,11,252,13,252,12,253,243,252,242,253,247,243,213,47,0,15,111,0,239
    db 0,9,243,12,243,11,244,0,253,231,0,241,10,241,12,242,244,242,246,230,0,0,3,11
    db 12,12,13,9,13,178,2,3,10,135,0,0,0,243,44,189,0,243,212,214,0,32,92,33
    db 92,47,0,32,164,33,164,9,99,0,119,0,253,11,252,13,252,12,253,243,252,242,253,247
    db 243,213,47,0,20,36,0,198,0,4,17,7,12,11,7,12,3,14,252,13,250,12,252,7
    db 4,5,10,19,0,252,239,249,244,245,249,244,253,243,3,243,7,244,3,248,253,251,246,178
    db 2,4,10,135,0,0,0,243,44,189,0,243,212,214,0,32,92,33,92,47,0,32,164,33
    db 164,9,99,0,119,0,253,11,252,13,252,12,253,243,252,242,253,247,243,213,47,0,12,45
    db 0,219,0,2,7,3,6,13,4,12,252,4,250,1,249,255,248,252,251,244,252,243,4,253
    db 5,12,96,0,219,0,1,7,4,6,12,4,13,252,4,250,1,249,255,248,252,251,243,252
    db 244,4,252,5,178,2,4,10,135,0,0,0,243,44,189,0,243,212,214,0,32,92,33,92
    db 47,0,32,164,33,164,9,99,0,119,0,253,11,252,13,252,12,253,243,252,242,253,247,243
    db 213,47,0,16,88,0,166,0,244,2,246,6,249,9,254,13,2,12,7,9,10,6,12,2
    db 12,254,11,250,7,247,2,244,254,243,249,247,246,250,8,88,0,184,0,9,3,3,9,253
    db 8,247,4,247,252,253,248,3,247,184,3,2,18,229,0,0,0,147,0,0,44,194,0,237
    db 212,217,0,41,92,41,91,74,0,73,0,0,224,185,0,0,216,66,0,0,224,190,0,0
    db 209,71,0,4,72,0,76,0,48,0,0,74,240,0,125,2,2,30,101,0,153,0,236,252
    db 242,243,247,237,253,230,3,230,8,237,14,244,21,252,22,2,24,7,0,224,232,249,230,253
    db 230,3,236,9,240,14,245,19,249,23,254,26,2,26,8,23,12,19,17,14,21,9,26,3
    db 27,253,26,247,244,224,235,9,19,124,0,225,255,254,243,250,246,244,251,238,254,246,0,248
    db 2,0,21,8,254,10,0,6,1,2,6,252,8,240,6,9,19,25,0,252,248,14,248,5
    db 249,48,2,2,13,128,0,0,0,151,0,0,92,0,91,105,0,0,224,190,0,0,216,62
    db 0,0,224,194,0,0,209,66,0,11,71,0,239,0,9,243,11,243,9,244,0,253,231,0
    db 245,8,242,11,244,11,246,9,0,2,48,2,2,13,128,0,0,0,151,0,0,92,0,91
    db 105,0,0,224,190,0,0,216,62,0,0,224,194,0,0,209,66,0,11,126,0,237,0,247
    db 247,243,245,243,245,244,248,231,0,0,3,10,12,10,13,9,13,43,0,48,2,2,13,128
    db 0,0,0,151,0,0,92,0,91,105,0,0,224,190,0,0,216,62,0,0,224,194,0,0
    db 209,66,0,15,100,0,239,0,9,243,12,243,11,244,0,253,230,0,242,10,241,12,242,244
    db 241,246,231,0,0,3,11,12,12,13,9,13,48,2,3,13,128,0,0,0,151,0,0,92
    db 0,91,105,0,0,224,190,0,0,216,62,0,0,224,194,0,0,209,66,0,12,34,0,219
    db 0,1,7,4,6,12,4,13,252,4,250,1,249,255,248,252,251,243,252,244,4,252,5,12
    db 84,0,219,0,2,7,4,6,12,4,13,252,3,250,2,249,254,248,253,251,243,252,244,4
    db 252,5,133,1,2,12,91,0,0,0,173,0,0,22,22,10,0,119,234,10,0,22,83,0
    db 0,234,234,246,0,137,22,246,11,44,0,239,0,9,243,11,243,9,244,0,253,231,0,244
    db 8,243,11,243,11,247,9,0,2,133,1,2,12,91,0,0,0,173,0,0,22,22,10,0
    db 119,234,10,0,22,83,0,0,234,234,246,0,137,22,246,11,99,0,237,0,247,247,243,245
    db 243,245,244,248,231,0,0,3,9,12,11,13,9,13,43,0,133,1,2,12,91,0,0,0
    db 173,0,0,22,22,10,0,119,234,10,0,22,83,0,0,234,234,246,0,137,22,246,15,72
    db 0,239,0,10,243,12,243,10,244,0,253,231,0,242,10,241,12,242,244,241,246,231,0,0
    db 3,11,12,12,13,9,13,133,1,3,12,91,0,0,0,173,0,0,22,22,10,0,119,234
    db 10,0,22,83,0,0,234,234,246,0,137,22,246,12,7,0,219,0,1,7,4,6,12,4
    db 13,252,4,250,1,249,255,248,252,251,243,252,244,4,252,5,12,57,0,219,0,2,7,3
    db 6,13,4,12,252,4,250,2,249,254,248,252,251,244,252,243,4,253,5,228,2,2,19,80
    db 0,183,0,27,253,23,249,19,243,14,238,9,234,3,229,253,228,247,233,241,237,237,243,231
    db 249,227,253,204,0,0,74,239,0,0,32,17,0,0,77,16,82,0,151,0,236,0,0,211
    db 29,0,0,224,227,0,0,214,16,0,20,2,16,8,11,12,7,17,2,21,253,27,246,18
    db 239,10,45,3,2,19,185,0,0,0,207,0,216,69,216,69,255,0,1,230,2,230,0,170
    db 221,0,0,92,0,91,49,0,40,188,39,187,1,0,255,25,255,25,0,87,35,0,20,52
    db 0,198,0,4,17,7,12,11,7,12,3,14,252,13,250,12,252,7,4,5,10,19,0,252
    db 239,249,244,245,249,244,253,243,3,243,7,243,3,249,253,251,246,28,3,3,24,189,0,92
    db 0,254,229,249,233,244,237,239,242,234,247,229,253,229,3,234,9,239,14,244,19,249,23,254
    db 27,2,26,7,23,12,19,17,14,22,9,27,3,27,253,22,247,17,242,12,237,7,233,20
    db 56,0,92,0,2,230,9,236,8,247,12,251,15,254,15,2,12,5,8,9,9,20,2,26
    db 254,25,247,20,248,9,244,6,241,1,241,255,244,250,248,247,247,236,11,96,0,239,0,9
    db 243,11,243,9,244,0,253,231,0,244,8,243,11,243,11,247,9,0,2,28,3,3,24,189
    db 0,92,0,254,229,249,233,244,237,239,242,234,247,229,253,229,3,234,9,239,14,244,19,249
    db 23,254,27,2,26,7,23,12,19,17,14,22,9,27,3,27,253,22,247,17,242,12,237,7
    db 233,20,56,0,92,0,2,230,9,236,8,247,12,251,15,254,15,2,12,5,8,9,9,20
    db 2,26,254,25,247,20,248,9,244,6,241,1,241,255,244,250,248,247,247,236,11,151,0,237
    db 0,247,247,243,245,243,245,244,248,231,0,0,3,9,12,11,13,9,13,43,0,28,3,3
    db 24,189,0,92,0,254,229,249,233,244,237,239,242,234,247,229,253,229,3,234,9,239,14,244
    db 19,249,23,254,27,2,26,7,23,12,19,17,14,22,9,27,3,27,253,22,247,17,242,12
    db 237,7,233,20,56,0,92,0,2,230,9,236,8,247,12,251,15,254,15,2,12,5,8,9
    db 9,20,2,26,254,25,247,20,248,9,244,6,241,1,241,255,244,250,248,247,247,236,15,124
    db 0,239,0,10,243,12,243,10,244,0,253,231,0,241,10,242,12,242,244,241,246,231,0,0
    db 3,11,12,12,13,9,13,28,3,3,24,189,0,92,0,254,229,249,233,244,237,239,242,234
    db 247,229,253,229,3,234,9,239,14,244,19,249,23,254,27,2,26,7,23,12,19,17,14,22
    db 9,27,3,27,253,22,247,17,242,12,237,7,233,20,56,0,92,0,2,230,9,236,8,247
    db 12,251,15,254,15,2,12,5,8,9,9,20,2,26,254,25,247,20,248,9,244,6,241,1
    db 241,255,244,250,248,247,247,236,20,50,0,198,0,3,17,8,12,11,7,12,3,13,252,13
    db 250,12,252,8,4,5,10,19,0,252,239,248,244,246,249,244,253,242,3,244,7,243,3,249
    db 253,251,246,28,3,4,24,189,0,92,0,254,229,249,233,244,237,239,242,234,247,229,253,229
    db 3,234,9,239,14,244,19,249,23,254,27,2,26,7,23,12,19,17,14,22,9,27,3,27
    db 253,22,247,17,242,12,237,7,233,20,56,0,92,0,2,230,9,236,8,247,12,251,15,254
    db 15,2,12,5,8,9,9,20,2,26,254,25,247,20,248,9,244,6,241,1,241,255,244,250
    db 248,247,247,236,12,59,0,219,0,1,7,4,6,12,4,13,252,4,250,1,249,255,248,252
    db 251,243,252,244,4,252,5,12,109,0,219,0,2,7,3,6,13,4,12,252,4,250,2,249
    db 254,248,252,251,244,252,243,4,253,5,60,2,1,12,111,0,147,0,19,238,218,217,38,218
    db 237,238,218,37,218,219,237,19,38,37,218,38,19,19,38,219,28,3,3,30,189,0,92,0
    db 254,229,249,233,244,237,239,242,234,247,229,253,233,2,237,7,245,239,235,13,12,17,245,14
    db 248,17,251,20,255,22,2,26,7,23,12,19,17,14,22,9,27,3,24,253,19,250,11,16
    db 20,242,245,240,10,242,8,240,4,236,10,56,0,92,0,1,234,5,239,64,95,245,4,243
    db 1,241,255,244,250,248,247,247,236,10,148,0,92,0,255,20,251,17,193,162,11,252,12,255
    db 15,2,12,5,8,9,9,20,244,2,2,26,172,0,65,0,254,237,249,240,246,243,241,245
    db 237,250,233,253,234,3,237,6,242,10,245,14,250,16,254,19,0,118,38,0,0,144,3,237
    db 7,243,11,249,16,254,16,2,12,8,6,13,2,18,0,112,39,0,11,91,0,239,0,9
    db 243,10,243,10,244,0,253,231,0,244,8,243,11,243,11,247,9,0,2,244,2,2,26,172
    db 0,65,0,254,237,249,240,246,243,241,245,237,250,233,253,234,3,237,6,242,10,245,14,250
    db 16,254,19,0,118,38,0,0,144,3,237,7,243,11,249,16,254,16,2,12,8,6,13,2
    db 18,0,112,39,0,11,146,0,237,0,246,247,244,245,242,245,245,248,231,0,0,3,9,12
    db 11,13,9,13,43,0,244,2,2,26,172,0,65,0,254,237,249,240,246,243,241,245,237,250
    db 233,253,234,3,237,6,242,10,245,14,250,16,254,19,0,118,38,0,0,144,3,237,7,243
    db 11,249,16,254,16,2,12,8,6,13,2,18,0,112,39,0,15,119,0,239,0,10,243,12
    db 243,10,244,0,253,231,0,241,10,242,12,241,244,242,246,231,0,0,3,11,12,11,13,10
    db 13,244,2,3,26,172,0,65,0,254,237,249,240,246,243,241,245,237,250,233,253,234,3,237
    db 6,242,10,245,14,250,16,254,19,0,118,38,0,0,144,3,237,7,243,11,249,16,254,16
    db 2,12,8,6,13,2,18,0,112,39,0,12,54,0,219,0,1,7,4,6,12,4,13,252
    db 4,250,1,249,255,248,252,251,243,252,244,4,252,5,12,104,0,219,0,1,7,4,6,13
    db 4,12,252,4,250,2,249,254,248,252,251,244,252,243,4,252,5,112,2,2,9,80,0,108
    db 0,38,75,42,0,195,144,0,185,218,0,0,70,195,113,42,0,11,129,0,237,0,247,247
    db 243,245,243,245,244,248,231,0,0,3,9,12,11,13,9,13,43,0,116,2,2,18,149,0
    db 96,0,255,241,251,242,247,244,243,246,239,250,233,254,237,0,0,219,217,0,0,92,0,91
    db 39,0,0,227,22,0,29,252,21,244,11,238,11,74,0,68,0,16,2,11,4,7,9,2
    db 13,254,12,250,8,246,5,241,2,241,0,0,201,199,2,1,59,156,0,155,0,253,240,247
    db 244,245,247,247,249,252,249,2,252,4,251,20,243,20,239,5,245,2,243,252,237,245,242,238
    db 248,231,253,235,2,240,6,0,31,16,248,19,253,15,4,5,4,1,7,254,8,249,7,241
    db 10,235,16,251,8,254,10,4,13,9,10,10,8,9,8,3,10,254,8,250,5,247,4,245
    db 1,244,255,246,251,249,248,254,245,0,186,0,185,218,0,0,71,0,71,2,17,7,13,11
    db 11,14,7,16,4,19,2,18,255,16,252,14,250,10,248,7,246,92,2,3,31,77,0,143
    db 0,25,253,18,246,12,241,3,234,0,163,230,0,248,19,255,0,247,246,246,250,245,252,240
    db 254,239,3,242,8,247,14,253,20,4,19,11,14,20,8,27,3,25,1,0,6,254,10,252
    db 6,249,4,247,1,236,253,236,249,244,26,25,9,13,83,0,64,0,240,254,246,252,251,248
    db 254,247,1,249,4,251,13,252,12,2,9,6,6,8,3,12,0,12,11,71,0,196,0,9
    db 243,11,243,10,244,0,253,230,0,245,8,243,11,243,11,246,9,0,2,92,2,3,31,77
    db 0,143,0,25,253,18,246,12,241,3,234,0,163,230,0,248,19,255,0,247,246,246,250,245
    db 252,240,254,239,3,242,8,247,14,253,20,4,19,11,14,20,8,27,3,25,1,0,6,254
    db 10,252,6,249,4,247,1,236,253,236,249,244,26,25,9,13,83,0,64,0,240,254,246,252
    db 251,248,254,247,1,249,4,251,13,252,12,2,9,6,6,8,3,12,0,12,11,126,0,194
    db 0,247,247,243,245,243,245,245,248,230,0,0,3,10,12,11,13,9,13,42,0,92,2,3
    db 31,77,0,143,0,25,253,18,246,12,241,3,234,0,163,230,0,248,19,255,0,247,246,246
    db 250,245,252,240,254,239,3,242,8,247,14,253,20,4,19,11,14,20,8,27,3,25,1,0
    db 6,254,10,252,6,249,4,247,1,236,253,236,249,244,26,25,9,13,83,0,64,0,240,254
    db 246,252,251,248,254,247,1,249,4,251,13,252,12,2,9,6,6,8,3,12,0,12,15,100
    db 0,196,0,9,243,12,243,11,244,0,253,230,0,242,10,241,12,242,244,242,246,230,0,0
    db 3,11,12,12,13,9,13,92,2,3,31,77,0,143,0,25,253,18,246,12,241,3,234,0
    db 163,230,0,248,19,255,0,247,246,246,250,245,252,240,254,239,3,242,8,247,14,253,20,4
    db 19,11,14,20,8,27,3,25,1,0,6,254,10,252,6,249,4,247,1,236,253,236,249,244
    db 26,25,9,13,83,0,64,0,240,254,246,252,251,248,254,247,1,249,4,251,13,252,12,2
    db 9,6,6,8,3,12,0,12,20,25,0,155,0,4,17,7,12,11,7,12,3,14,252,13
    db 250,12,252,7,4,5,10,19,0,252,239,249,244,245,249,244,253,243,3,243,7,244,3,248
    db 253,251,246,92,2,4,31,77,0,143,0,25,253,18,246,12,241,3,234,0,163,230,0,248
    db 19,255,0,247,246,246,250,245,252,240,254,239,3,242,8,247,14,253,20,4,19,11,14,20
    db 8,27,3,25,1,0,6,254,10,252,6,249,4,247,1,236,253,236,249,244,26,25,9,13
    db 83,0,64,0,240,254,246,252,251,248,254,247,1,249,4,251,13,252,12,2,9,6,6,8
    db 3,12,0,12,12,34,0,176,0,2,7,3,6,13,4,12,252,4,250,1,249,255,248,252
    db 251,244,252,243,4,253,5,12,85,0,176,0,1,7,4,6,12,4,13,252,4,250,1,249
    db 255,248,252,251,243,252,244,4,252,5,92,2,4,31,77,0,143,0,25,253,18,246,12,241
    db 3,234,0,163,230,0,248,19,255,0,247,246,246,250,245,252,240,254,239,3,242,8,247,14
    db 253,20,4,19,11,14,20,8,27,3,25,1,0,6,254,10,252,6,249,4,247,1,236,253
    db 236,249,244,26,25,9,13,83,0,64,0,240,254,246,252,251,248,254,247,1,249,4,251,13
    db 252,12,2,9,6,6,8,3,12,0,12,16,78,0,155,0,243,2,246,6,250,9,254,13
    db 2,12,6,9,10,6,13,2,12,254,10,250,7,247,2,244,254,243,249,247,246,250,8,78
    db 0,173,0,8,3,4,9,252,8,248,4,247,252,253,248,3,247,149,3,3,47,164,0,142
    db 0,17,254,14,251,12,247,9,243,6,241,2,237,0,237,165,0,3,242,7,245,11,249,14
    db 254,24,3,24,8,0,226,234,249,228,253,240,2,241,5,243,8,246,11,241,242,239,247,231
    db 253,234,5,247,6,249,9,251,11,255,14,4,19,11,14,19,8,26,3,24,1,0,11,255
    db 7,251,5,241,4,237,254,237,249,244,25,24,9,29,4,24,251,18,244,19,12,9,163,0
    db 115,0,245,254,247,251,250,247,253,243,54,0,254,11,252,10,248,6,13,81,0,64,0,241
    db 254,247,252,251,248,254,247,1,249,4,251,12,252,11,2,9,6,6,8,2,12,0,12,2
    db 2,2,30,77,0,253,255,237,2,239,6,244,10,246,13,250,19,255,22,2,23,6,19,11
    db 14,13,10,17,5,19,2,25,254,19,249,244,226,240,6,240,3,243,253,247,248,250,243,254
    db 237,2,238,6,243,10,249,12,253,21,4,18,8,0,224,238,248,19,104,0,225,255,254,243
    db 250,246,244,251,238,254,245,0,248,2,0,21,9,254,9,0,7,1,2,6,252,8,240,6
    db 9,19,24,0,253,248,14,248,5,249,79,2,3,28,78,0,142,0,25,252,20,244,10,243
    db 5,241,2,237,0,237,166,0,3,242,7,245,11,249,14,254,25,3,22,8,0,226,235,249
    db 228,253,236,2,239,6,242,10,245,14,249,18,254,22,2,22,6,19,10,14,13,10,16,6
    db 9,78,0,115,0,246,254,248,251,250,247,253,243,53,0,255,11,251,10,248,6,11,70,0
    db 196,0,9,243,10,243,10,244,0,253,231,0,244,8,243,11,243,11,247,9,0,2,79,2
    db 3,28,78,0,142,0,25,252,20,244,10,243,5,241,2,237,0,237,166,0,3,242,7,245
    db 11,249,14,254,25,3,22,8,0,226,235,249,228,253,236,2,239,6,242,10,245,14,249,18
    db 254,22,2,22,6,19,10,14,13,10,16,6,9,78,0,115,0,246,254,248,251,250,247,253
    db 243,53,0,255,11,251,10,248,6,11,125,0,194,0,246,247,244,245,242,245,245,248,231,0
    db 0,3,9,12,11,13,9,13,43,0,79,2,3,28,78,0,142,0,25,252,20,244,10,243
    db 5,241,2,237,0,237,166,0,3,242,7,245,11,249,14,254,25,3,22,8,0,226,235,249
    db 228,253,236,2,239,6,242,10,245,14,249,18,254,22,2,22,6,19,10,14,13,10,16,6
    db 9,78,0,115,0,246,254,248,251,250,247,253,243,53,0,255,11,251,10,248,6,15,98,0
    db 196,0,10,243,12,243,10,244,0,253,231,0,241,10,242,12,241,244,242,246,231,0,0,3
    db 11,12,11,13,10,13,79,2,4,28,78,0,142,0,25,252,20,244,10,243,5,241,2,237
    db 0,237,166,0,3,242,7,245,11,249,14,254,25,3,22,8,0,226,235,249,228,253,236,2
    db 239,6,242,10,245,14,249,18,254,22,2,22,6,19,10,14,13,10,16,6,9,78,0,115
    db 0,246,254,248,251,250,247,253,243,53,0,255,11,251,10,248,6,12,33,0,176,0,1,7
    db 4,6,12,4,13,252,4,250,1,249,255,248,252,251,243,252,244,4,252,5,12,83,0,176
    db 0,1,7,4,6,13,4,12,252,4,250,2,249,254,248,252,251,244,252,243,4,252,5,49
    db 1,2,5,58,0,0,0,218,0,0,70,0,70,38,0,11,33,0,196,0,9,243,11,243
    db 9,244,0,253,231,0,245,8,242,11,244,11,246,9,0,2,49,1,2,5,58,0,0,0
    db 218,0,0,70,0,70,38,0,11,88,0,194,0,247,247,243,245,243,245,244,248,231,0,0
    db 3,10,12,11,13,9,13,42,0,49,1,2,5,58,0,0,0,218,0,0,70,0,70,38
    db 0,15,62,0,196,0,9,243,12,243,11,244,0,253,230,0,242,10,241,12,242,244,241,246
    db 231,0,0,3,11,12,12,13,9,13,49,1,3,5,58,0,0,0,218,0,0,70,0,70
    db 38,0,12,252,255,176,0,1,7,4,6,13,4,12,252,4,250,1,249,255,248,252,251,244
    db 252,243,4,252,5,12,47,0,176,0,1,7,4,6,12,4,13,252,4,250,1,249,255,248
    db 252,251,243,252,244,4,252,5,107,2,2,38,57,0,196,0,17,247,16,247,28,18,12,236
    db 235,243,16,238,12,235,8,232,2,228,254,234,250,237,246,242,242,245,239,250,237,253,237,2
    db 240,6,243,9,245,13,250,15,254,19,1,19,6,15,9,13,12,9,15,6,17,1,21,253
    db 13,247,1,1,246,18,242,16,227,239,244,19,22,13,247,6,246,6,16,79,0,96,0,243
    db 254,247,249,251,245,254,241,2,242,5,244,9,249,13,254,14,2,8,8,5,13,2,18,254
    db 11,251,9,247,7,145,2,2,25,99,0,142,0,21,253,15,247,11,240,3,233,0,165,218
    db 0,0,82,255,13,251,9,249,6,246,2,242,253,247,247,251,241,254,237,0,190,218,0,0
    db 70,0,70,29,0,5,238,2,0,8,9,11,6,20,32,0,155,0,4,17,7,12,11,7
    db 12,3,14,252,13,250,12,252,7,4,5,10,19,0,252,239,249,244,245,249,244,253,243,3
    db 243,7,243,3,249,253,251,246,107,2,3,24,147,0,70,0,254,235,250,238,246,241,242,246
    db 239,250,237,253,237,3,240,6,243,10,245,15,250,18,254,21,2,22,6,17,10,15,13,10
    db 17,6,20,2,18,254,16,250,14,246,10,241,7,239,16,50,0,70,0,2,238,5,243,9
    db 248,13,253,13,3,9,8,5,13,2,18,254,18,251,13,247,8,243,3,243,253,247,248,251
    db 243,11,73,0,196,0,9,243,11,243,10,244,0,253,230,0,245,8,243,11,243,11,246,9
    db 0,2,107,2,3,24,147,0,70,0,254,235,250,238,246,241,242,246,239,250,237,253,237,3
    db 240,6,243,10,245,15,250,18,254,21,2,22,6,17,10,15,13,10,17,6,20,2,18,254
    db 16,250,14,246,10,241,7,239,16,50,0,70,0,2,238,5,243,9,248,13,253,13,3,9
    db 8,5,13,2,18,254,18,251,13,247,8,243,3,243,253,247,248,251,243,11,129,0,194,0
    db 246,247,243,245,243,245,245,248,230,0,0,3,10,12,11,13,9,13,43,0,107,2,3,24
    db 147,0,70,0,254,235,250,238,246,241,242,246,239,250,237,253,237,3,240,6,243,10,245,15
    db 250,18,254,21,2,22,6,17,10,15,13,10,17,6,20,2,18,254,16,250,14,246,10,241
    db 7,239,16,50,0,70,0,2,238,5,243,9,248,13,253,13,3,9,8,5,13,2,18,254
    db 18,251,13,247,8,243,3,243,253,247,248,251,243,15,102,0,196,0,9,243,12,243,11,244
    db 0,253,231,0,241,10,241,12,242,244,242,246,230,0,0,3,11,12,12,13,9,13,107,2
    db 3,24,147,0,70,0,254,235,250,238,246,241,242,246,239,250,237,253,237,3,240,6,243,10
    db 245,15,250,18,254,21,2,22,6,17,10,15,13,10,17,6,20,2,18,254,16,250,14,246
    db 10,241,7,239,16,50,0,70,0,2,238,5,243,9,248,13,253,13,3,9,8,5,13,2
    db 18,254,18,251,13,247,8,243,3,243,253,247,248,251,243,20,27,0,155,0,4,17,8,12
    db 10,7,12,3,14,252,13,250,12,252,7,4,5,10,19,0,252,239,249,244,245,249,244,253
    db 243,3,243,7,244,3,248,253,251,246,107,2,4,24,147,0,70,0,254,235,250,238,246,241
    db 242,246,239,250,237,253,237,3,240,6,243,10,245,15,250,18,254,21,2,22,6,17,10,15
    db 13,10,17,6,20,2,18,254,16,250,14,246,10,241,7,239,16,50,0,70,0,2,238,5
    db 243,9,248,13,253,13,3,9,8,5,13,2,18,254,18,251,13,247,8,243,3,243,253,247
    db 248,251,243,12,36,0,176,0,2,7,3,6,13,4,12,252,4,250,1,249,255,248,252,251
    db 244,252,243,4,253,5,12,87,0,176,0,1,7,4,6,12,4,13,252,4,250,1,249,255
    db 248,252,251,243,252,244,4,252,5,60,2,3,12,73,0,115,0,244,4,252,6,255,9,1
    db 9,4,6,12,4,12,252,4,250,1,247,255,247,252,250,4,11,0,77,0,0,27,124,0
    db 0,229,12,73,0,28,0,244,4,252,6,255,9,1,9,4,5,12,5,12,251,4,251,1
    db 247,255,247,252,250,107,2,3,29,147,0,70,0,254,235,250,238,246,241,242,246,239,250,237
    db 253,241,2,242,4,247,244,237,13,8,12,248,11,251,12,252,15,255,16,2,22,6,17,10
    db 15,13,10,17,6,20,2,16,255,15,251,7,10,18,243,249,245,8,246,5,244,7,50,0
    db 70,0,3,235,39,60,243,3,243,253,247,248,251,243,7,108,0,70,0,254,18,218,198,11
    db 254,13,3,9,8,5,13,145,2,2,25,148,0,140,0,0,186,0,186,227,0,251,18,254
    db 0,248,247,246,249,231,251,236,3,240,10,246,15,252,24,0,91,38,0,0,174,2,243,4
    db 247,7,250,10,254,15,3,9,9,4,14,2,20,0,66,11,78,0,196,0,9,243,11,243
    db 10,244,0,253,230,0,245,8,242,11,244,11,246,9,0,2,145,2,2,25,148,0,140,0
    db 0,186,0,186,227,0,251,18,254,0,248,247,246,249,231,251,236,3,240,10,246,15,252,24
    db 0,91,38,0,0,174,2,243,4,247,7,250,10,254,15,3,9,9,4,14,2,20,0,66
    db 11,133,0,194,0,247,247,243,245,243,245,245,248,230,0,0,3,10,12,11,13,9,13,42
    db 0,145,2,2,25,148,0,140,0,0,186,0,186,227,0,251,18,254,0,248,247,246,249,231
    db 251,236,3,240,10,246,15,252,24,0,91,38,0,0,174,2,243,4,247,7,250,10,254,15
    db 3,9,9,4,14,2,20,0,66,15,107,0,196,0,9,243,12,243,11,244,0,253,230,0
    db 242,10,241,12,242,244,242,246,230,0,0,3,11,12,12,13,9,13,145,2,3,25,148,0
    db 140,0,0,186,0,186,227,0,251,18,254,0,248,247,246,249,231,251,236,3,240,10,246,15
    db 252,24,0,91,38,0,0,174,2,243,4,247,7,250,10,254,15,3,9,9,4,14,2,20
    db 0,66,12,41,0,176,0,1,7,4,6,13,4,12,252,4,250,1,249,255,248,252,251,244
    db 252,243,4,252,5,12,92,0,176,0,1,7,4,6,12,4,13,252,4,250,1,249,255,248
    db 252,251,243,252,244,4,252,5,57,2,2,24,0,0,140,0,42,0,26,177,3,245,2,243
    db 3,13,3,11,26,79,41,0,226,177,227,177,246,237,242,242,240,248,237,254,245,0,248,2
    db 0,30,6,255,9,255,11,2,8,6,10,17,3,7,11,122,0,194,0,247,247,243,245,243
    db 245,244,248,231,0,0,3,10,12,10,13,9,13,43,0,121,2,2,28,151,0,70,0,252
    db 225,245,233,245,246,243,250,242,253,242,2,245,3,241,13,254,0,2,246,0,246,0,200,218
    db 0,0,85,0,86,0,85,38,0,0,207,255,242,255,246,2,0,15,14,11,5,14,1,21
    db 252,17,242,11,233,16,112,0,71,0,253,23,247,13,242,5,243,254,248,249,251,244,254,239
    db 0,252,2,239,4,242,9,248,13,253,11,3,8,8,5,14,57,2,3,24,0,0,140,0
    db 42,0,26,177,3,245,2,243,3,13,3,11,26,79,41,0,226,177,227,177,246,237,242,242
    db 240,248,237,254,245,0,248,2,0,30,6,255,9,255,11,2,8,6,10,17,3,7,12,30
    db 0,176,0,1,7,4,6,12,4,13,252,4,250,1,249,255,248,252,251,243,252,244,4,252
    db 5,12,80,0,176,0,2,7,4,6,12,4,12,252,4,250,2,249,254,248,252,251,244,252
    db 244,4,252,5,205,3,2,27,97,0,186,0,15,255,13,254,109,0,0,224,186,0,0,216
    db 65,0,0,224,191,0,0,209,70,0,0,224,147,0,242,254,242,255,230,3,236,9,240,14
    db 245,19,249,23,254,27,2,26,7,23,11,19,16,14,20,9,13,97,0,153,0,237,252,243
    db 244,248,236,254,231,2,230,8,236,13,244,19,252,15,1,13,4,0,113,243,4,210,3,3
    db 41,175,0,142,0,26,252,21,244,10,243,5,241,2,237,0,237,163,0,3,242,7,245,12
    db 249,14,254,26,3,23,8,0,226,234,249,228,253,226,5,244,6,245,9,247,247,244,250,243
    db 253,241,254,238,3,239,6,243,10,245,15,250,18,254,21,1,22,6,17,10,15,14,10,16
    db 6,20,2,27,251,11,250,10,248,13,11,16,6,9,176,0,115,0,245,254,247,251,250,247
    db 253,243,57,0,254,11,250,10,248,6,16,79,0,112,0,243,253,247,248,251,243,254,238,2
    db 238,5,243,9,248,13,253,13,3,9,8,5,13,2,18,254,18,251,13,247,8,112,2,3
    db 9,80,0,108,0,38,75,42,0,195,144,0,185,218,0,0,70,195,113,42,0,12,37,0
    db 219,0,1,7,4,6,12,4,13,252,4,250,1,249,255,248,252,251,243,252,244,4,252,5
    db 12,87,0,219,0,2,7,3,6,13,4,12,252,4,250,2,249,254,248,252,251,244,252,243
    db 4,253,5,244,1,1,4,10,0,55,0,0,28,108,0,0,228,232,3,1,5,10,0,55
    db 0,0,28,118,0,118,0,0,228,217,0,1,7,3,0,123,0,10,30,12,30,27,0,249
    db 224,251,225,221,0,217,0,1,7,52,0,180,0,247,226,243,226,229,0,7,32,6,31,35
    db 0,29,1,1,7,57,0,27,0,247,226,243,226,229,0,7,32,5,31,36,0,189,1,2
    db 7,111,0,183,0,249,224,250,225,221,0,254,3,10,30,12,30,7,52,0,183,0,249,224
    db 251,225,221,0,254,3,10,30,12,30,189,1,2,7,111,0,180,0,246,226,244,226,228,0
    db 8,32,5,31,35,0,7,52,0,180,0,247,226,243,226,229,0,7,32,6,31,35,0,120
    db 1,1,17,12,0,93,0,3,19,8,12,11,7,14,2,18,252,7,251,6,248,4,246,1
    db 243,253,238,248,244,245,249,242,254,242,2,245,7,248,12,87,3,3,16,15,0,18,0,1
    db 10,5,6,7,4,9,1,8,255,7,252,5,250,1,246,255,246,251,250,249,252,248,255,247
    db 1,249,4,251,6,16,88,0,18,0,1,10,5,6,7,4,9,1,8,255,7,252,5,250
    db 1,246,255,246,251,250,249,252,248,255,247,1,249,4,251,6,16,161,0,18,0,1,10,5
    db 6,7,4,9,1,8,255,7,252,5,250,1,246,255,246,251,250,249,252,248,255,247,1,249
    db 4,251,6,60,2,1,46,100,0,184,0,24,254,20,248,244,227,240,6,240,2,243,254,244
    db 249,248,245,251,242,51,0,0,234,204,0,0,253,255,252,0,252,1,252,44,0,0,234,214
    db 0,7,239,13,246,20,253,18,2,16,5,0,224,240,250,236,254,228,5,234,12,239,19,247
    db 27,239,0,0,22,15,0,0,8,0,4,0,3,241,0,0,22,17,0,5,19,8,16,12
    db 13,15,9,16,6
; ---- FIN FONT TABLE ----
; entites nommees texte : nom,0, dw codepoint (scan sequentiel,
; comparaison exacte sensible a la casse), termine par db 0
svg_entity_table:
    db "nbsp",0
    dw 160
    db "iexcl",0
    dw 161
    db "cent",0
    dw 162
    db "pound",0
    dw 163
    db "curren",0
    dw 164
    db "yen",0
    dw 165
    db "brvbar",0
    dw 166
    db "sect",0
    dw 167
    db "uml",0
    dw 168
    db "copy",0
    dw 169
    db "ordf",0
    dw 170
    db "laquo",0
    dw 171
    db "not",0
    dw 172
    db "shy",0
    dw 173
    db "reg",0
    dw 174
    db "macr",0
    dw 175
    db "deg",0
    dw 176
    db "plusmn",0
    dw 177
    db "sup2",0
    dw 178
    db "sup3",0
    dw 179
    db "acute",0
    dw 180
    db "micro",0
    dw 181
    db "para",0
    dw 182
    db "middot",0
    dw 183
    db "cedil",0
    dw 184
    db "sup1",0
    dw 185
    db "ordm",0
    dw 186
    db "raquo",0
    dw 187
    db "frac14",0
    dw 188
    db "frac12",0
    dw 189
    db "frac34",0
    dw 190
    db "iquest",0
    dw 191
    db "Agrave",0
    dw 192
    db "Aacute",0
    dw 193
    db "Acirc",0
    dw 194
    db "Atilde",0
    dw 195
    db "Auml",0
    dw 196
    db "Aring",0
    dw 197
    db "AElig",0
    dw 198
    db "Ccedil",0
    dw 199
    db "Egrave",0
    dw 200
    db "Eacute",0
    dw 201
    db "Ecirc",0
    dw 202
    db "Euml",0
    dw 203
    db "Igrave",0
    dw 204
    db "Iacute",0
    dw 205
    db "Icirc",0
    dw 206
    db "Iuml",0
    dw 207
    db "ETH",0
    dw 208
    db "Ntilde",0
    dw 209
    db "Ograve",0
    dw 210
    db "Oacute",0
    dw 211
    db "Ocirc",0
    dw 212
    db "Otilde",0
    dw 213
    db "Ouml",0
    dw 214
    db "times",0
    dw 215
    db "Oslash",0
    dw 216
    db "Ugrave",0
    dw 217
    db "Uacute",0
    dw 218
    db "Ucirc",0
    dw 219
    db "Uuml",0
    dw 220
    db "Yacute",0
    dw 221
    db "THORN",0
    dw 222
    db "szlig",0
    dw 223
    db "agrave",0
    dw 224
    db "aacute",0
    dw 225
    db "acirc",0
    dw 226
    db "atilde",0
    dw 227
    db "auml",0
    dw 228
    db "aring",0
    dw 229
    db "aelig",0
    dw 230
    db "ccedil",0
    dw 231
    db "egrave",0
    dw 232
    db "eacute",0
    dw 233
    db "ecirc",0
    dw 234
    db "euml",0
    dw 235
    db "igrave",0
    dw 236
    db "iacute",0
    dw 237
    db "icirc",0
    dw 238
    db "iuml",0
    dw 239
    db "eth",0
    dw 240
    db "ntilde",0
    dw 241
    db "ograve",0
    dw 242
    db "oacute",0
    dw 243
    db "ocirc",0
    dw 244
    db "otilde",0
    dw 245
    db "ouml",0
    dw 246
    db "divide",0
    dw 247
    db "oslash",0
    dw 248
    db "ugrave",0
    dw 249
    db "uacute",0
    dw 250
    db "ucirc",0
    dw 251
    db "uuml",0
    dw 252
    db "yacute",0
    dw 253
    db "thorn",0
    dw 254
    db "yuml",0
    dw 255
    db "OElig",0
    dw 338
    db "oelig",0
    dw 339
    db "Scaron",0
    dw 352
    db "scaron",0
    dw 353
    db "Yuml",0
    dw 376
    db "fnof",0
    dw 402
    db "circ",0
    dw 710
    db "tilde",0
    dw 732
    db "ensp",0
    dw 8194
    db "emsp",0
    dw 8195
    db "thinsp",0
    dw 8201
    db "zwnj",0
    dw 8204
    db "zwj",0
    dw 8205
    db "lrm",0
    dw 8206
    db "rlm",0
    dw 8207
    db "ndash",0
    dw 8211
    db "mdash",0
    dw 8212
    db "lsquo",0
    dw 8216
    db "rsquo",0
    dw 8217
    db "sbquo",0
    dw 8218
    db "ldquo",0
    dw 8220
    db "rdquo",0
    dw 8221
    db "bdquo",0
    dw 8222
    db "dagger",0
    dw 8224
    db "Dagger",0
    dw 8225
    db "permil",0
    dw 8240
    db "lsaquo",0
    dw 8249
    db "rsaquo",0
    dw 8250
    db "euro",0
    dw 8364
    db "amp",0
    dw 38
    db "lt",0
    dw 60
    db "gt",0
    dw 62
    db "quot",0
    dw 34
    db "apos",0
    dw 39
    db 0
; extras glyphes (index 191..) : codepoints
svg_text_extras:
    dw 0x152,0x153,0x178,0x2013,0x2014,0x2018,0x2019,0x201A,0x201C,0x201D,0x2022,0x2026,0x20AC

section .text
; ---- conventions internes : rbx=ctx preserve partout, rbp/r12-r15/rdi/rsi
; preserves par chaque fonction qui les utilise ; rax,rcx,rdx,r8-r11,xmm
; libres. Entree rsp%16=8 ; push rbp + 4 registres + sub multiple de 16
; donne rsp%16=0 avant les calls internes.

; SvgSetErr : eax=retour final (0 ou 4), edx=detail. Premier gagne.
SvgSetErr:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    mov qword [rbx+CTX_ERRFLAG],1
    mov [rbx+CTX_ERRRET],rax
    mov [rbx+CTX_ERRDET],rdx
.done:
    ret

; v32 budget dur par fichier (meme contrat que decoders.inc) :
; SvgBudgetCharge(rdx=unites) -> eax 1 ok / 0 depasse (detail 33,
; SvgSetErr(0,33)). Preserve tout sauf rax,rcx,rdx,r8,r9.
SvgBudgetCharge:
    push r8
    push r9
    mov rax,[rbx+CTX_BUDGET]
    mov r8,rax
    sub rax,rdx
    mov [rbx+CTX_BUDGET],rax
    test rax,rax
    js .over
    mov r9,rax
    shr r8,20
    shr r9,20
    cmp r8,r9
    je .ok
    cmp qword [rbx+CTX_DEADLINE],0
    je .ok
    rdtsc
    shl rdx,32
    or rax,rdx
    cmp rax,[rbx+CTX_DEADLINE]
    jae .over
.ok:
    mov eax,1
    pop r9
    pop r8
    ret
.over:
    pop r9
    pop r8
    xor eax,eax
    mov edx,33
    call SvgSetErr
    xor eax,eax
    ret

; SvgStrEqCI : rcx=ptr, rdx=len (ou -1 = strlen), r8=cstr -> eax 1/0
SvgStrEqCI:
    cmp rdx,-1
    jne .have
    xor edx,edx
.len:
    cmp byte [rcx+rdx],0
    je .have
    inc rdx
    jmp .len
.have:
    xor r9d,r9d
.loop:
    cmp r9,rdx
    jae .endcheck
    movzx eax,byte [rcx+r9]
    movzx r10d,byte [r8+r9]
    test r10d,r10d
    jz .no
    cmp eax,'A'
    jb .a1
    cmp eax,'Z'
    ja .a1
    add eax,32
.a1:
    cmp r10d,'A'
    jb .a2
    cmp r10d,'Z'
    ja .a2
    add r10d,32
.a2:
    cmp eax,r10d
    jne .no
    inc r9
    jmp .loop
.endcheck:
    cmp byte [r8+r9],0
    jne .no
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; SvgContainsCI : rcx=ptr, rdx=len, r8=cstr -> eax 1/0 (sous-chaine)
SvgContainsCI:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov r12,rcx
    mov r13,rdx
    mov r14,r8
    xor r15d,r15d
.outer:
    cmp r15,r13
    jae .no
    lea rcx,[r12+r15]
    mov rdx,r13
    sub rdx,r15
    ; compare prefixe : longueur du motif
    xor r9d,r9d
.plen:
    cmp byte [r14+r9],0
    je .phave
    inc r9
    jmp .plen
.phave:
    cmp r9,rdx
    ja .next
    xor r10d,r10d
.inner:
    cmp r10,r9
    jae .yes
    movzx eax,byte [rcx+r10]
    movzx edx,byte [r14+r10]
    cmp eax,'A'
    jb .b1
    cmp eax,'Z'
    ja .b1
    add eax,32
.b1:
    cmp edx,'A'
    jb .b2
    cmp edx,'Z'
    ja .b2
    add edx,32
.b2:
    cmp eax,edx
    jne .next
    inc r10
    jmp .inner
.next:
    inc r15
    jmp .outer
.yes:
    mov eax,1
    jmp .out
.no:
    xor eax,eax
.out:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgTrim : rcx=ptr, rdx=len -> rcx/rdx sans blancs de bord
SvgTrim:
.loop1:
    test rdx,rdx
    jz .done
    movzx eax,byte [rcx]
    cmp eax,' '
    je .t1
    cmp eax,9
    je .t1
    cmp eax,10
    je .t1
    cmp eax,13
    je .t1
    jmp .loop2
.t1:
    inc rcx
    dec rdx
    jmp .loop1
.loop2:
    test rdx,rdx
    jz .done
    movzx eax,byte [rcx+rdx-1]
    cmp eax,' '
    je .t2
    cmp eax,9
    je .t2
    cmp eax,10
    je .t2
    cmp eax,13
    je .t2
    jmp .done
.t2:
    dec rdx
    jmp .loop2
.done:
    ret

; SvgSkipSepV : avance VPTR sur blancs et virgules
SvgSkipSepV:
    mov rax,[rbx+CTX_VPTR]
    mov rcx,[rbx+CTX_VEND]
.loop:
    cmp rax,rcx
    jae .done
    movzx edx,byte [rax]
    cmp edx,' '
    je .adv
    cmp edx,9
    je .adv
    cmp edx,10
    je .adv
    cmp edx,13
    je .adv
    cmp edx,','
    je .adv
    jmp .done
.adv:
    inc rax
    jmp .loop
.done:
    mov [rbx+CTX_VPTR],rax
    ret

; SvgParseNumber : VPTR/VEND -> NUM, NUMOK, VPTR avance si ok.
; Syntaxe SVG/CSS : signe, chiffres, point, exposant. Resultat borne
; a +-1e12. Ne consomme pas un 'e' d'unite (em/ex).
SvgParseNumber:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,48
    mov qword [rbx+CTX_NUMOK],0
    mov r12,[rbx+CTX_VPTR]     ; ptr
    mov r13,[rbx+CTX_VEND]     ; end
    mov r14,r12                ; debut (restaure si echec)
    xor r15d,r15d              ; signe negatif
    xorpd xmm0,xmm0            ; mantisse
    xor r8d,r8d                ; exposant decimal
    xor r9d,r9d                ; chiffres vus
    cmp r12,r13
    jae .fail
    movzx eax,byte [r12]
    cmp eax,'+'
    je .sign
    cmp eax,'-'
    jne .intloop
    mov r15d,1
.sign:
    inc r12
.intloop:
    cmp r12,r13
    jae .frac
    movzx eax,byte [r12]
    cmp eax,'0'
    jb .frac
    cmp eax,'9'
    ja .frac
    inc r9d
    movsd xmm1,[svg_d1e12]
    comisd xmm0,xmm1
    jae .intskip
    mulsd xmm0,[svg_d10]
    sub eax,'0'
    cvtsi2sd xmm1,eax
    addsd xmm0,xmm1
    jmp .intnext
.intskip:
    inc r8d
.intnext:
    inc r12
    jmp .intloop
.frac:
    cmp r12,r13
    jae .exp
    cmp byte [r12],'.'
    jne .exp
    inc r12
    xor r10d,r10d              ; chiffres fraction gardes
.fracloop:
    cmp r12,r13
    jae .exp
    movzx eax,byte [r12]
    cmp eax,'0'
    jb .exp
    cmp eax,'9'
    ja .exp
    inc r9d
    cmp r10d,15
    jae .fracnext
    mulsd xmm0,[svg_d10]
    sub eax,'0'
    cvtsi2sd xmm1,eax
    addsd xmm0,xmm1
    dec r8d
    inc r10d
.fracnext:
    inc r12
    jmp .fracloop
.exp:
    test r9d,r9d
    jz .fail
    cmp r12,r13
    jae .apply
    movzx eax,byte [r12]
    cmp eax,'e'
    je .expcheck
    cmp eax,'E'
    jne .apply
.expcheck:
    lea rax,[r12+1]
    cmp rax,r13
    jae .apply
    movzx eax,byte [r12+1]
    cmp eax,'+'
    je .expsign
    cmp eax,'-'
    je .expsign
    cmp eax,'0'
    jb .apply
    cmp eax,'9'
    ja .apply
    jmp .expdo
.expsign:
    lea rax,[r12+2]
    cmp rax,r13
    jae .apply
    movzx eax,byte [r12+2]
    cmp eax,'0'
    jb .apply
    cmp eax,'9'
    ja .apply
.expsignok:
.expdo:
    inc r12                    ; 'e'
    xor r10d,r10d              ; exposant negatif
    cmp r12,r13
    jae .apply
    movzx eax,byte [r12]
    cmp eax,'+'
    je .expadv
    cmp eax,'-'
    jne .exploop
    mov r10d,1
.expadv:
    inc r12
.exploop:
    xor r11d,r11d
.expd:
    cmp r12,r13
    jae .expfin
    movzx eax,byte [r12]
    cmp eax,'0'
    jb .expfin
    cmp eax,'9'
    ja .expfin
    imul r11d,10
    sub eax,'0'
    add r11d,eax
    cmp r11d,400
    jbe .expn
    mov r11d,400
.expn:
    inc r12
    jmp .expd
.expfin:
    test r10d,r10d
    jz .exppos
    sub r8d,r11d
    jmp .apply
.exppos:
    add r8d,r11d
.apply:
    ; borne exposant
    cmp r8d,400
    jle .a1
    mov r8d,400
.a1:
    cmp r8d,-400
    jge .a2
    mov r8d,-400
.a2:
    xorpd xmm1,xmm1
    comisd xmm0,xmm1
    je .signapply
    test r8d,r8d
    jz .signapply
    jg .mul10
.div10:
    divsd xmm0,[svg_d10]
    inc r8d
    jnz .div10
    jmp .signapply
.mul10:
    mulsd xmm0,[svg_d10]
    dec r8d
    jnz .mul10
.signapply:
    test r15d,r15d
    jz .clamp
    xorpd xmm1,xmm1
    subsd xmm1,xmm0
    movsd xmm0,xmm1
.clamp:
    movsd xmm1,[svg_d1e12]
    comisd xmm0,xmm1
    jbe .c2
    movsd xmm0,xmm1
.c2:
    movsd xmm1,[svg_dm1e12]
    comisd xmm1,xmm0
    jbe .store
    movsd xmm0,xmm1
.store:
    movsd [rbx+CTX_NUM],xmm0
    mov [rbx+CTX_VPTR],r12
    mov qword [rbx+CTX_NUMOK],1
    mov eax,1
    jmp .out
.fail:
    mov [rbx+CTX_VPTR],r14
    xor eax,eax
.out:
    add rsp,48
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgParseLength : comme SvgParseNumber + unite/% -> NUM (px), LENPCT.
SvgParseLength:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov qword [rbx+CTX_LENPCT],0
    call SvgParseNumber
    test eax,eax
    jz .out
    mov r12,[rbx+CTX_VPTR]
    mov r13,[rbx+CTX_VEND]
    cmp r12,r13
    jae .ok
    cmp byte [r12],'%'
    jne .unit
    mov qword [rbx+CTX_LENPCT],1
    inc r12
    mov [rbx+CTX_VPTR],r12
    jmp .ok
.unit:
    ; lettres de l'unite
    mov r14,r12
.uloop:
    cmp r12,r13
    jae .udone
    movzx eax,byte [r12]
    cmp eax,'a'
    jb .ucheck
    cmp eax,'z'
    jbe .uadv
.ucheck:
    cmp eax,'A'
    jb .udone
    cmp eax,'Z'
    ja .udone
.uadv:
    inc r12
    jmp .uloop
.udone:
    mov r15,r12
    sub r15,r14                ; longueur unite
    jz .ok                     ; pas d'unite
    lea r12,[svg_unit_table]
.tloop:
    cmp byte [r12],0
    je .badunit
    ; longueur du nom
    xor r8d,r8d
.tlen:
    cmp byte [r12+r8],0
    je .thave
    inc r8
    jmp .tlen
.thave:
    mov rcx,r14
    mov rdx,r15
    mov r8,r12
    call SvgStrEqCI
    test eax,eax
    jnz .tfound
    ; avance : nom+0+8
    xor r8d,r8d
.tadv:
    cmp byte [r12+r8],0
    je .tadv2
    inc r8
    jmp .tadv
.tadv2:
    lea r12,[r12+r8+9]
    jmp .tloop
.tfound:
    xor r8d,r8d
.tflen:
    cmp byte [r12+r8],0
    je .tfhave
    inc r8
    jmp .tflen
.tfhave:
    movsd xmm0,[rbx+CTX_NUM]
    mulsd xmm0,[r12+r8+1]      ; facteur non aligne ok
    movsd [rbx+CTX_NUM],xmm0
    mov rax,r14
    add rax,r15
    mov [rbx+CTX_VPTR],rax
.ok:
    mov eax,1
    jmp .out
.badunit:
    mov qword [rbx+CTX_NUMOK],0
    xor eax,eax
.out:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgSinCosRad : xmm0=angle rad -> xmm0=sin, xmm1=cos (x87)
SvgSinCosRad:
    sub rsp,24
    movsd [rsp],xmm0
    fld qword [rsp]
    fsincos                    ; st0=cos, st1=sin
    fstp qword [rsp+8]         ; cos
    fstp qword [rsp]           ; sin
    movsd xmm0,[rsp]
    movsd xmm1,[rsp+8]
    add rsp,24
    ret

; SvgSinCosDeg : xmm0=degres -> xmm0=sin, xmm1=cos
SvgSinCosDeg:
    mulsd xmm0,[svg_deg2rad]
    jmp SvgSinCosRad

; SvgTanDeg : xmm0=degres -> xmm0=tan
SvgTanDeg:
    sub rsp,24
    mulsd xmm0,[svg_deg2rad]
    movsd [rsp],xmm0
    fld qword [rsp]
    fptan                      ; st0=1, st1=tan
    fstp qword [rsp+8]
    fstp qword [rsp]
    movsd xmm0,[rsp]
    add rsp,24
    ret

; SvgAtan2 : xmm0=y, xmm1=x -> xmm0=atan2(y,x)
SvgAtan2:
    sub rsp,24
    movsd [rsp],xmm0
    movsd [rsp+8],xmm1
    fld qword [rsp]            ; y
    fld qword [rsp+8]          ; x ; fpatan = atan(st1/st0)
    fpatan
    fstp qword [rsp]
    movsd xmm0,[rsp]
    add rsp,24
    ret

; SvgFloorInt : xmm0 -> rax plancher (borne +-2^40, NaN -> -2^40 ;
; sans borne, cvttsd2si de Inf/NaN/huge donne INT64_MIN et dec/inc
; bouclait vers INT64_MAX)
SvgFloorInt:
    comisd xmm0,xmm0
    jp .nan
    movsd xmm1,[svg_d2p40]
    comisd xmm1,xmm0
    jb .hi
    movsd xmm1,[svg_dn2p40]
    comisd xmm0,xmm1
    jb .nan
    cvttsd2si rax,xmm0
    cvtsi2sd xmm1,rax
    comisd xmm0,xmm1
    jae .done
    dec rax
.done:
    ret
.hi:
    mov rax,1099511627776
    ret
.nan:
    mov rax,-1099511627776
    ret

; SvgCeilInt : xmm0 -> rax plafond (meme borne)
SvgCeilInt:
    comisd xmm0,xmm0
    jp .nan
    movsd xmm1,[svg_d2p40]
    comisd xmm1,xmm0
    jb .hi
    movsd xmm1,[svg_dn2p40]
    comisd xmm0,xmm1
    jb .nan
    cvttsd2si rax,xmm0
    cvtsi2sd xmm1,rax
    comisd xmm1,xmm0
    jae .done
    inc rax
.done:
    ret
.hi:
    mov rax,1099511627776
    ret
.nan:
    mov rax,-1099511627776
    ret

; SvgClamp01 : xmm0 -> xmm0 borne 0..1
SvgClamp01:
    xorpd xmm1,xmm1
    maxsd xmm0,xmm1
    movsd xmm1,[svg_d1]
    minsd xmm0,xmm1
    ret

; SvgStatePtr : -> rax etat courant
SvgStatePtr:
    mov rax,[rbx+CTX_DEPTH]
    imul rax,SVG_STATE_SIZE
    add rax,[rbx+CTX_STATE]
    ret

; SvgSlotVal : eax=index slot (CURSLOTS) -> rax=ptr ou 0, rdx=len
SvgSlotVal:
    mov rcx,[rbx+CTX_CURSLOTS]
    test rcx,rcx
    jz .none
    movsxd rax,eax
    shl rax,4
    mov rdx,[rcx+rax+8]
    mov rax,[rcx+rax]
    ret
.none:
    xor eax,eax
    xor edx,edx
    ret

; SvgMatMul : rcx=dst, rdx=A, r8=B ; dst=A*B, aliasing dst=A ou B ok.
; Matrice [a b c d e f] : x'=a*x+c*y+e, y'=b*x+d*y+f.
SvgMatMul:
    sub rsp,56
    movsd xmm0,[rdx]           ; Aa
    mulsd xmm0,[r8]            ; *Ba
    movsd xmm1,[rdx+16]        ; Ac
    mulsd xmm1,[r8+8]          ; *Bb
    addsd xmm0,xmm1
    movsd [rsp],xmm0
    movsd xmm0,[rdx+8]
    mulsd xmm0,[r8]
    movsd xmm1,[rdx+24]
    mulsd xmm1,[r8+8]
    addsd xmm0,xmm1
    movsd [rsp+8],xmm0
    movsd xmm0,[rdx]
    mulsd xmm0,[r8+16]
    movsd xmm1,[rdx+16]
    mulsd xmm1,[r8+24]
    addsd xmm0,xmm1
    movsd [rsp+16],xmm0
    movsd xmm0,[rdx+8]
    mulsd xmm0,[r8+16]
    movsd xmm1,[rdx+24]
    mulsd xmm1,[r8+24]
    addsd xmm0,xmm1
    movsd [rsp+24],xmm0
    movsd xmm0,[rdx]
    mulsd xmm0,[r8+32]
    movsd xmm1,[rdx+16]
    mulsd xmm1,[r8+40]
    addsd xmm0,xmm1
    addsd xmm0,[rdx+32]
    movsd [rsp+32],xmm0
    movsd xmm0,[rdx+8]
    mulsd xmm0,[r8+32]
    movsd xmm1,[rdx+24]
    mulsd xmm1,[r8+40]
    addsd xmm0,xmm1
    addsd xmm0,[rdx+40]
    movsd [rsp+40],xmm0
    mov rax,[rsp]
    mov [rcx],rax
    mov rax,[rsp+8]
    mov [rcx+8],rax
    mov rax,[rsp+16]
    mov [rcx+16],rax
    mov rax,[rsp+24]
    mov [rcx+24],rax
    mov rax,[rsp+32]
    mov [rcx+32],rax
    mov rax,[rsp+40]
    mov [rcx+40],rax
    add rsp,56
    ret

; SvgMatIdentity : rcx=dst
SvgMatIdentity:
    mov rax,[svg_d1]
    mov [rcx],rax
    mov [rcx+24],rax
    xor eax,eax
    mov [rcx+8],rax
    mov [rcx+16],rax
    mov [rcx+32],rax
    mov [rcx+40],rax
    ret

; SvgComposeTmp : etat courant = etat * MTMP
SvgComposeTmp:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    call SvgStatePtr
    mov rcx,rax
    mov rdx,rax
    lea r8,[rbx+CTX_MTMP]
    call SvgMatMul
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgMatScaleApp : SCALEAPP = max(|colonne x|,|colonne y|) de l'etat
SvgMatScaleApp:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    call SvgStatePtr
    movsd xmm0,[rax]
    mulsd xmm0,xmm0
    movsd xmm1,[rax+8]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    movsd xmm2,[rax+16]
    mulsd xmm2,xmm2
    movsd xmm1,[rax+24]
    mulsd xmm1,xmm1
    addsd xmm2,xmm1
    sqrtsd xmm2,xmm2
    maxsd xmm0,xmm2
    movsd xmm1,[svg_d1e_9]
    maxsd xmm0,xmm1
    movsd [rbx+CTX_SCALEAPP],xmm0
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgParseColor : rcx=ptr, rdx=len -> eax 0 ok / 4 non supporte.
; COLKIND : 0 none, 1 couleur (COLR/G/B/A 0..1), 2 currentColor,
; 3 inherit, 4 invalide (a ignorer, regle CSS).
SvgParseColor:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,128
    ; [rbp-48]=ancien VPTR [rbp-56]=ancien VEND (cadre : push*5+128)
    mov rax,[rbx+CTX_VPTR]
    mov [rbp-48],rax
    mov rax,[rbx+CTX_VEND]
    mov [rbp-56],rax
    mov qword [rbp-64],0       ; 1 repli apres url(#id), 2 apres url externe
    mov qword [rbx+CTX_COLIDPTR],0
    mov qword [rbx+CTX_COLIDLEN],0
    mov qword [rbx+CTX_COLFBKIND],3
    call SvgTrim
    mov r12,rcx
    mov r13,rdx
.dispatch:
    mov qword [rbx+CTX_COLKIND],4
    mov rax,[svg_d1]
    mov [rbx+CTX_COLA],rax
    test r13,r13
    jz .ok
    ; mots-cles
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_none]
    call SvgStrEqCI
    test eax,eax
    jnz .none
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_inherit]
    call SvgStrEqCI
    test eax,eax
    jnz .inherit
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_currentcolor]
    call SvgStrEqCI
    test eax,eax
    jnz .current
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_transparent]
    call SvgStrEqCI
    test eax,eax
    jnz .transparent
    cmp byte [r12],'#'
    je .hex
    ; prefixes fonctionnels : comparer les 4/5 premiers caracteres
    cmp r13,5
    jb .named
    mov rcx,r12
    mov edx,4
    lea r8,[svg_s_url]
    call SvgStrEqCI
    test eax,eax
    jnz .url
    mov rcx,r12
    mov edx,4
    lea r8,[svg_s_rgb]
    call SvgStrEqCI
    test eax,eax
    jnz .rgbfn
    mov rcx,r12
    mov edx,4
    lea r8,[svg_s_hsl]
    call SvgStrEqCI
    test eax,eax
    jnz .hslfn
    cmp r13,6
    jb .named
    mov rcx,r12
    mov edx,5
    lea r8,[svg_s_rgba]
    call SvgStrEqCI
    test eax,eax
    jnz .rgbafn
    mov rcx,r12
    mov edx,5
    lea r8,[svg_s_hsla]
    call SvgStrEqCI
    test eax,eax
    jnz .hslafn
    jmp .named
.none:
    mov qword [rbx+CTX_COLKIND],0
    jmp .ok
.inherit:
    mov qword [rbx+CTX_COLKIND],3
    jmp .ok
.current:
    mov qword [rbx+CTX_COLKIND],2
    jmp .ok
.transparent:
    mov qword [rbx+CTX_COLKIND],1
    xor eax,eax
    mov [rbx+CTX_COLR],rax
    mov [rbx+CTX_COLG],rax
    mov [rbx+CTX_COLB],rax
    mov [rbx+CTX_COLA],rax
    jmp .ok
.hex:
    ; chiffres hexa apres '#', nombre 3/4/6/8
    lea r14,[r12+1]
    lea r15,[r13-1]
    cmp r15,3
    je .hexok
    cmp r15,4
    je .hexok
    cmp r15,6
    je .hexok
    cmp r15,8
    je .hexok
    jmp .ok                    ; invalide ignore
.hexok:
    xor r8d,r8d                ; accumulateur valeurs dans [rbp-64..]
    xor ecx,ecx
.hexloop:
    cmp rcx,r15
    jae .hexdone
    movzx eax,byte [r14+rcx]
    cmp eax,'0'
    jb .ok
    cmp eax,'9'
    jbe .hd1
    cmp eax,'a'
    jb .hu
    cmp eax,'f'
    ja .ok
    sub eax,'a'-10
    jmp .hstore
.hu:
    cmp eax,'A'
    jb .ok
    cmp eax,'F'
    ja .ok
    sub eax,'A'-10
    jmp .hstore
.hd1:
    sub eax,'0'
.hstore:
    lea rdx,[rbp-160]
    mov [rdx+rcx*8],rax
    inc rcx
    jmp .hexloop
.hexdone:
    cmp r15,6
    jae .hexlong
    ; court : chaque chiffre *17 /255
    xor ecx,ecx
.hexshort:
    cmp rcx,3
    jae .hexalpha_short
    lea rdx,[rbp-160]
    mov rax,[rdx+rcx*8]
    imul rax,17
    cvtsi2sd xmm0,eax
    divsd xmm0,[svg_d255]
    lea rdx,[rbx+CTX_COLR]
    movsd [rdx+rcx*8],xmm0
    inc rcx
    jmp .hexshort
.hexalpha_short:
    cmp r15,4
    jne .hexkind
    mov rax,[rbp-160+24]
    imul rax,17
    cvtsi2sd xmm0,eax
    divsd xmm0,[svg_d255]
    movsd [rbx+CTX_COLA],xmm0
    jmp .hexkind
.hexlong:
    xor ecx,ecx
.hexlongloop:
    cmp rcx,3
    jae .hexalpha_long
    lea rdx,[rbp-160]
    lea r8,[rcx*8]
    add r8,r8
    mov rax,[rdx+r8]
    shl rax,4
    add rax,[rdx+r8+8]
    cvtsi2sd xmm0,eax
    divsd xmm0,[svg_d255]
    lea rdx,[rbx+CTX_COLR]
    movsd [rdx+rcx*8],xmm0
    inc rcx
    jmp .hexlongloop
.hexalpha_long:
    cmp r15,8
    jne .hexkind
    mov rax,[rbp-160+48]
    shl rax,4
    add rax,[rbp-160+56]
    cvtsi2sd xmm0,eax
    divsd xmm0,[svg_d255]
    movsd [rbx+CTX_COLA],xmm0
.hexkind:
    mov qword [rbx+CTX_COLKIND],1
    jmp .ok
.url:
    ; chercher ')' puis un eventuel repli couleur apres
    mov rcx,4
.urlloop:
    cmp rcx,r13
    jae .urlbad
    cmp byte [r12+rcx],')'
    je .urlfound
    inc rcx
    jmp .urlloop
.urlfound:
    ; interieur = r12+4 .. r12+rcx ; reste apres ')'
    lea rax,[r12+4]
    mov [rbp-72],rax           ; interieur ptr
    lea rax,[rcx-4]
    mov [rbp-80],rax           ; interieur len
    inc rcx
    lea rax,[r12+rcx]
    mov [rbp-88],rax           ; reste ptr
    mov rax,r13
    sub rax,rcx
    mov [rbp-96],rax           ; reste len
    cmp qword [rbp-64],0
    jne .urlskip               ; url() supplementaire : sauter, chercher repli
    ; trim interieur + guillemets eventuels
    mov rcx,[rbp-72]
    mov rdx,[rbp-80]
    call SvgTrim
    mov [rbp-72],rcx
    mov [rbp-80],rdx
    cmp rdx,2
    jb .urlidcheck
    movzx eax,byte [rcx]
    cmp eax,'"'
    je .urlquote
    cmp eax,39
    jne .urlidcheck
.urlquote:
    mov r8d,eax
    mov rdx,[rbp-80]
    lea rax,[rcx+rdx-1]
    cmp [rax],r8b
    jne .urlidcheck
    inc qword [rbp-72]
    sub qword [rbp-80],2
    mov rcx,[rbp-72]
    mov rdx,[rbp-80]
    call SvgTrim
    mov [rbp-72],rcx
    mov [rbp-80],rdx
.urlidcheck:
    cmp qword [rbp-80],2
    jb .urlexternal
    mov rax,[rbp-72]
    cmp byte [rax],'#'
    jne .urlexternal
    ; id = apres '#', jusqu'a blanc/guillemet
    inc qword [rbp-72]
    dec qword [rbp-80]
    xor ecx,ecx
.urlidloop:
    cmp rcx,[rbp-80]
    jae .urlidok
    mov rax,[rbp-72]
    movzx eax,byte [rax+rcx]
    cmp eax,' '
    je .urlidok
    cmp eax,9
    je .urlidok
    cmp eax,10
    je .urlidok
    cmp eax,13
    je .urlidok
    cmp eax,'"'
    je .urlidok
    cmp eax,39
    je .urlidok
    inc rcx
    jmp .urlidloop
.urlidok:
    test rcx,rcx
    jz .urlexternal
    mov rax,[rbp-72]
    mov [rbx+CTX_COLIDPTR],rax
    mov [rbx+CTX_COLIDLEN],rcx
    mov qword [rbp-64],1
    jmp .urlrest
.urlexternal:
    mov qword [rbp-64],2
.urlrest:
    mov rcx,[rbp-88]
    mov rdx,[rbp-96]
    call SvgTrim
    test rdx,rdx
    jz .urlnofb
    ; repli : re-parser ITERATIVEMENT (chaque tour consomme au moins
    ; "url()" ; la recursion explosait la pile sur url(#a) repete)
    mov r12,rcx
    mov r13,rdx
    jmp .dispatch
.urlskip:
    jmp .urlrest
.urlnofb:
    cmp qword [rbp-64],1
    jne .urlbad
    mov qword [rbx+CTX_COLKIND],5
    mov qword [rbx+CTX_COLFBKIND],3
    xor eax,eax
    jmp .out
.urlbad:
    mov eax,4
    mov edx,5
    call SvgSetErr
    mov eax,4
    jmp .out
.rgbfn:
    mov r14d,4                 ; offset apres "rgb("
    xor r15d,r15d              ; 0=rgb
    jmp .rgbparse
.rgbafn:
    mov r14d,5
    xor r15d,r15d
    jmp .rgbparse
.hslfn:
    mov r14d,4
    mov r15d,1
    jmp .rgbparse
.hslafn:
    mov r14d,5
    mov r15d,1
.rgbparse:
    lea rax,[r12+r14]
    mov [rbx+CTX_VPTR],rax
    lea rax,[r12+r13]
    mov [rbx+CTX_VEND],rax
    ; 4 composantes max dans [rbp-96..-64], % dans [rbp-128..]
    xor r14d,r14d
.comploop:
    cmp r14d,4
    jae .compdone
    call SvgSkipSepV
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .compdone
    cmp byte [rax],')'
    je .compdone
    cmp byte [rax],'/'
    jne .compnum
    inc rax
    mov [rbx+CTX_VPTR],rax
    call SvgSkipSepV
.compnum:
    call SvgParseNumber
    test eax,eax
    jz .compdone
    movsd xmm0,[rbx+CTX_NUM]
    lea rax,[rbp-96]
    movsd [rax+r14*8],xmm0
    lea rax,[rbp-128]
    mov qword [rax+r14*8],0
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .compnext
    cmp byte [rax],'%'
    jne .compdeg
    lea rax,[rbp-128]
    mov qword [rax+r14*8],1
    inc qword [rbx+CTX_VPTR]
    jmp .compnext
.compdeg:
    ; suffixe d'unite (deg/turn/rad) : consommer lettres
    mov rax,[rbx+CTX_VPTR]
.degloop:
    cmp rax,[rbx+CTX_VEND]
    jae .degdone
    movzx ecx,byte [rax]
    cmp ecx,'a'
    jb .degdone
    cmp ecx,'z'
    ja .degdone
    inc rax
    jmp .degloop
.degdone:
    mov [rbx+CTX_VPTR],rax
.compnext:
    inc r14d
    jmp .comploop
.compdone:
    cmp r14d,3
    jb .ok                     ; invalide ignore
    ; alpha
    movsd xmm0,[svg_d1]
    movsd [rbx+CTX_COLA],xmm0
    cmp r14d,4
    jb .noalpha
    movsd xmm0,[rbp-96+24]
    cmp qword [rbp-128+24],0
    je .alphaok
    divsd xmm0,[svg_d100]
.alphaok:
    call SvgClamp01
    movsd [rbx+CTX_COLA],xmm0
.noalpha:
    test r15d,r15d
    jnz .hslconv
    xor ecx,ecx
.rgbconv:
    cmp rcx,3
    jae .rgbkind
    lea rax,[rbp-96]
    movsd xmm0,[rax+rcx*8]
    lea rax,[rbp-128]
    cmp qword [rax+rcx*8],0
    je .rgbdiv
    mulsd xmm0,[svg_d255]
    divsd xmm0,[svg_d100]
.rgbdiv:
    divsd xmm0,[svg_d255]
    call SvgClamp01
    lea rax,[rbx+CTX_COLR]
    movsd [rax+rcx*8],xmm0
    inc rcx
    jmp .rgbconv
.rgbkind:
    mov qword [rbx+CTX_COLKIND],1
    jmp .ok
.hslconv:
    ; h degres, s/l % (ou 0..1 si sans % et <=1 : tolere)
    movsd xmm0,[rbp-96]        ; h (borne +-1e12 par ParseNumber)
    ; modulo 360 en O(1) : h - 360*floor(h/360). L'ancienne boucle
    ; soustrayait 360 par tour : hsl(1e12,...) = 2,8 milliards de tours.
    movsd xmm1,xmm0
    divsd xmm1,[svg_d360]
    cvttsd2si rax,xmm1         ; troncature vers zero, |q| <= 2,8e9
    cvtsi2sd xmm2,rax
    comisd xmm2,xmm1
    jbe .hfloorok
    dec rax                    ; q negatif non entier : floor = trunc-1
    cvtsi2sd xmm2,rax
.hfloorok:
    mulsd xmm2,[svg_d360]
    subsd xmm0,xmm2
    ; arrondis : ramener dans [0,360)
    movsd xmm1,[svg_d360]
    comisd xmm0,xmm1
    jb .hneg
    subsd xmm0,xmm1
.hneg:
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jbe .hhave
    addsd xmm0,[svg_d360]
.hhave:
    movsd [rbp-96],xmm0
    movsd xmm0,[rbp-96+8]      ; s
    cmp qword [rbp-128+8],0
    je .sok
    divsd xmm0,[svg_d100]
.sok:
    call SvgClamp01
    movsd [rbp-96+8],xmm0
    movsd xmm0,[rbp-96+16]     ; l
    cmp qword [rbp-128+16],0
    je .lok
    divsd xmm0,[svg_d100]
.lok:
    call SvgClamp01
    movsd [rbp-96+16],xmm0
    ; c=(1-|2l-1|)*s ; x=c*(1-|((h/60) mod 2)-1|) ; m=l-c/2
    movsd xmm0,[rbp-96+16]
    addsd xmm0,xmm0
    subsd xmm0,[svg_d1]
    movsd xmm1,[svg_absmask]
    andpd xmm0,xmm1
    movsd xmm1,[svg_d1]
    subsd xmm1,xmm0
    mulsd xmm1,[rbp-96+8]
    movsd [rbp-136],xmm1       ; c
    movsd xmm0,[rbp-96]
    mov eax,60
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1            ; h/60 dans 0..6
    movsd [rbp-144],xmm0
    ; mod 2
.h60mod:
    movsd xmm1,[svg_d2]
    comisd xmm0,xmm1
    jb .h60have
    subsd xmm0,xmm1
    jmp .h60mod
.h60have:
    subsd xmm0,[svg_d1]
    movsd xmm1,[svg_absmask]
    andpd xmm0,xmm1
    movsd xmm1,[svg_d1]
    subsd xmm1,xmm0
    mulsd xmm1,[rbp-136]
    movsd [rbp-152],xmm1       ; x
    movsd xmm0,[rbp-136]
    mulsd xmm0,[svg_d05]
    movsd xmm1,[rbp-96+16]
    subsd xmm1,xmm0
    movsd [rbp-160],xmm1       ; m
    ; secteur = floor(h/60)
    movsd xmm0,[rbp-144]
    cvttsd2si eax,xmm0
    cmp eax,5
    jbe .sector
    mov eax,5
.sector:
    ; triplets (c,x,0) permutations selon secteur, via table de choix :
    ; on ecrit r/g/b par cas
    movsd xmm0,[rbp-136]       ; c
    movsd xmm1,[rbp-152]       ; x
    xorpd xmm2,xmm2            ; 0
    cmp eax,0
    je .sec0
    cmp eax,1
    je .sec1
    cmp eax,2
    je .sec2
    cmp eax,3
    je .sec3
    cmp eax,4
    je .sec4
    ; 5 : c,0,x
    movsd [rbx+CTX_COLR],xmm0
    movsd [rbx+CTX_COLG],xmm2
    movsd [rbx+CTX_COLB],xmm1
    jmp .hsladdm
.sec0:
    movsd [rbx+CTX_COLR],xmm0
    movsd [rbx+CTX_COLG],xmm1
    movsd [rbx+CTX_COLB],xmm2
    jmp .hsladdm
.sec1:
    movsd [rbx+CTX_COLR],xmm1
    movsd [rbx+CTX_COLG],xmm0
    movsd [rbx+CTX_COLB],xmm2
    jmp .hsladdm
.sec2:
    movsd [rbx+CTX_COLR],xmm2
    movsd [rbx+CTX_COLG],xmm0
    movsd [rbx+CTX_COLB],xmm1
    jmp .hsladdm
.sec3:
    movsd [rbx+CTX_COLR],xmm2
    movsd [rbx+CTX_COLG],xmm1
    movsd [rbx+CTX_COLB],xmm0
    jmp .hsladdm
.sec4:
    movsd [rbx+CTX_COLR],xmm1
    movsd [rbx+CTX_COLG],xmm2
    movsd [rbx+CTX_COLB],xmm0
.hsladdm:
    xor ecx,ecx
.hslmloop:
    cmp rcx,3
    jae .hslkind
    lea rax,[rbx+CTX_COLR]
    movsd xmm0,[rax+rcx*8]
    addsd xmm0,[rbp-160]
    call SvgClamp01
    lea rax,[rbx+CTX_COLR]
    movsd [rax+rcx*8],xmm0
    inc rcx
    jmp .hslmloop
.hslkind:
    mov qword [rbx+CTX_COLKIND],1
    jmp .ok
.named:
    lea r14,[svg_color_table]
.nloop:
    cmp byte [r14],0
    je .ok                     ; inconnu : invalide ignore
    mov rcx,r12
    mov rdx,r13
    mov r8,r14
    call SvgStrEqCI
    test eax,eax
    jnz .nfound
    ; avance nom+0+3
    xor r8d,r8d
.nadv:
    cmp byte [r14+r8],0
    je .nadv2
    inc r8
    jmp .nadv
.nadv2:
    lea r14,[r14+r8+4]
    jmp .nloop
.nfound:
    xor r8d,r8d
.nflen:
    cmp byte [r14+r8],0
    je .nfhave
    inc r8
    jmp .nflen
.nfhave:
    lea r14,[r14+r8+1]
    xor ecx,ecx
.ncloop:
    cmp rcx,3
    jae .nkind
    movzx eax,byte [r14+rcx]
    cvtsi2sd xmm0,eax
    divsd xmm0,[svg_d255]
    lea rax,[rbx+CTX_COLR]
    movsd [rax+rcx*8],xmm0
    inc rcx
    jmp .ncloop
.nkind:
    mov qword [rbx+CTX_COLKIND],1
.ok:
    cmp qword [rbp-64],1
    je .okfb
    cmp qword [rbp-64],2
    jne .ok2
    cmp qword [rbx+CTX_COLKIND],2
    jbe .ok2                   ; repli none/couleur/currentColor
    jmp .urlbad
.okfb:
    mov rax,[rbx+CTX_COLKIND]
    cmp rax,2
    jbe .okfbstore
    mov eax,3                  ; repli inherit/invalide = pas de repli
.okfbstore:
    mov [rbx+CTX_COLFBKIND],rax
    mov qword [rbx+CTX_COLKIND],5
.ok2:
    xor eax,eax
.out:
    mov rcx,[rbp-48]
    mov [rbx+CTX_VPTR],rcx
    mov rcx,[rbp-56]
    mov [rbx+CTX_VEND],rcx
    add rsp,128
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgParseTransform : rcx=ptr, rdx=len ; compose dans l'etat courant.
; -> eax 0 ok / 4 syntaxe ou fonction inconnue (detail 15)
SvgParseTransform:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,128
    mov rax,[rbx+CTX_VPTR]
    mov [rbp-48],rax
    mov rax,[rbx+CTX_VEND]
    mov [rbp-56],rax
    mov [rbx+CTX_VPTR],rcx
    lea rax,[rcx+rdx]
    mov [rbx+CTX_VEND],rax
.fnloop:
    call SvgSkipSepV
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .ok
    ; nom de fonction : lettres
    mov r12,rax
.nameloop:
    cmp rax,[rbx+CTX_VEND]
    jae .namedone
    movzx ecx,byte [rax]
    cmp ecx,'a'
    jb .ncheck
    cmp ecx,'z'
    jbe .nadv
.ncheck:
    cmp ecx,'A'
    jb .namedone
    cmp ecx,'Z'
    ja .namedone
.nadv:
    inc rax
    jmp .nameloop
.namedone:
    mov r13,rax
    sub r13,r12                ; longueur nom
    jz .bad
    mov [rbx+CTX_VPTR],rax
    call SvgSkipSepV
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .bad
    cmp byte [rax],'('
    jne .bad
    inc rax
    mov [rbx+CTX_VPTR],rax
    ; arguments : jusqu'a 6 nombres dans [rbp-112..]
    xor r14d,r14d
.argloop:
    cmp r14d,6
    jae .argdone
    call SvgSkipSepV
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .bad
    cmp byte [rax],')'
    je .argdone
    call SvgParseNumber
    test eax,eax
    jz .bad
    movsd xmm0,[rbx+CTX_NUM]
    lea rax,[rbp-112]
    movsd [rax+r14*8],xmm0
    ; unite eventuelle (px, deg...) : consommer lettres et %
    mov rax,[rbx+CTX_VPTR]
.uloop:
    cmp rax,[rbx+CTX_VEND]
    jae .udone
    movzx ecx,byte [rax]
    cmp ecx,'%'
    je .uadv
    cmp ecx,'a'
    jb .ucheck
    cmp ecx,'z'
    jbe .uadv
.ucheck:
    cmp ecx,'A'
    jb .udone
    cmp ecx,'Z'
    ja .udone
.uadv:
    inc rax
    jmp .uloop
.udone:
    mov [rbx+CTX_VPTR],rax
    inc r14d
    jmp .argloop
.argdone:
    call SvgSkipSepV
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .bad
    cmp byte [rax],')'
    jne .bad
    inc rax
    mov [rbx+CTX_VPTR],rax
    ; matrice identite dans MTMP puis remplir selon fonction
    lea rcx,[rbx+CTX_MTMP]
    call SvgMatIdentity
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_translate]
    call SvgStrEqCI
    test eax,eax
    jnz .translate
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_scale]
    call SvgStrEqCI
    test eax,eax
    jnz .scale
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_rotate]
    call SvgStrEqCI
    test eax,eax
    jnz .rotate
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_skewx]
    call SvgStrEqCI
    test eax,eax
    jnz .skewx
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_skewy]
    call SvgStrEqCI
    test eax,eax
    jnz .skewy
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_matrix]
    call SvgStrEqCI
    test eax,eax
    jnz .matrix
    jmp .bad
.translate:
    cmp r14d,1
    jb .bad
    movsd xmm0,[rbp-112]
    movsd [rbx+CTX_MTMP+32],xmm0
    cmp r14d,2
    jb .compose
    movsd xmm0,[rbp-112+8]
    movsd [rbx+CTX_MTMP+40],xmm0
    jmp .compose
.scale:
    cmp r14d,1
    jb .bad
    movsd xmm0,[rbp-112]
    movsd [rbx+CTX_MTMP],xmm0
    movsd [rbx+CTX_MTMP+24],xmm0
    cmp r14d,2
    jb .compose
    movsd xmm0,[rbp-112+8]
    movsd [rbx+CTX_MTMP+24],xmm0
    jmp .compose
.rotate:
    cmp r14d,1
    jb .bad
    movsd xmm0,[rbp-112]
    call SvgSinCosDeg          ; xmm0 sin, xmm1 cos
    movsd [rbx+CTX_MTMP],xmm1
    movsd [rbx+CTX_MTMP+24],xmm1
    movsd [rbx+CTX_MTMP+8],xmm0
    xorpd xmm2,xmm2
    subsd xmm2,xmm0
    movsd [rbx+CTX_MTMP+16],xmm2
    cmp r14d,3
    jb .compose
    ; e = cx-(a*cx+c*cy), f = cy-(b*cx+d*cy)
    movsd xmm0,[rbp-112+8]     ; cx
    movsd xmm1,[rbp-112+16]    ; cy
    movsd xmm2,[rbx+CTX_MTMP]
    mulsd xmm2,xmm0
    movsd xmm3,[rbx+CTX_MTMP+16]
    mulsd xmm3,xmm1
    addsd xmm2,xmm3
    subsd xmm0,xmm2
    movsd [rbx+CTX_MTMP+32],xmm0
    movsd xmm0,[rbp-112+8]
    movsd xmm2,[rbx+CTX_MTMP+8]
    mulsd xmm2,xmm0
    movsd xmm3,[rbx+CTX_MTMP+24]
    mulsd xmm3,xmm1
    addsd xmm2,xmm3
    subsd xmm1,xmm2
    movsd [rbx+CTX_MTMP+40],xmm1
    jmp .compose
.skewx:
    cmp r14d,1
    jb .bad
    movsd xmm0,[rbp-112]
    call SvgTanDeg
    movsd [rbx+CTX_MTMP+16],xmm0
    jmp .compose
.skewy:
    cmp r14d,1
    jb .bad
    movsd xmm0,[rbp-112]
    call SvgTanDeg
    movsd [rbx+CTX_MTMP+8],xmm0
    jmp .compose
.matrix:
    cmp r14d,6
    jb .bad
    xor ecx,ecx
.mloop:
    cmp rcx,6
    jae .compose
    lea rax,[rbp-112]
    movsd xmm0,[rax+rcx*8]
    lea rax,[rbx+CTX_MTMP]
    movsd [rax+rcx*8],xmm0
    inc rcx
    jmp .mloop
.compose:
    call SvgComposeTmp
    jmp .fnloop
.ok:
    xor eax,eax
    jmp .out
.bad:
    mov eax,4
    mov edx,15
    call SvgSetErr
    mov eax,4
.out:
    mov rcx,[rbp-48]
    mov [rbx+CTX_VPTR],rcx
    mov rcx,[rbp-56]
    mov [rbx+CTX_VEND],rcx
    add rsp,128
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgApplyProp : rcx=nom ptr, rdx=nom len (-1 strlen), r8=val ptr,
; r9=val len -> eax 0 ok / 4 non supporte. Applique a l'etat courant.
SvgApplyProp:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,64
    mov r12,rcx                ; nom
    mov r13,rdx
    mov r14,r8                 ; valeur
    mov r15,r9
    cmp r13,-1
    jne .have
    xor r13d,r13d
.len:
    cmp byte [r12+r13],0
    je .have
    inc r13
    jmp .len
.have:
    ; fill / stroke / color
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_fill]
    call SvgStrEqCI
    test eax,eax
    jnz .fill
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_stroke]
    call SvgStrEqCI
    test eax,eax
    jnz .stroke
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_color]
    call SvgStrEqCI
    test eax,eax
    jnz .color
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_transform]
    call SvgStrEqCI
    test eax,eax
    jnz .transform
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_fop]
    call SvgStrEqCI
    test eax,eax
    jnz .fop
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_sop]
    call SvgStrEqCI
    test eax,eax
    jnz .sop
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_op]
    call SvgStrEqCI
    test eax,eax
    jnz .op
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_sw]
    call SvgStrEqCI
    test eax,eax
    jnz .sw
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_cap]
    call SvgStrEqCI
    test eax,eax
    jnz .cap
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_join]
    call SvgStrEqCI
    test eax,eax
    jnz .join
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_miterlim]
    call SvgStrEqCI
    test eax,eax
    jnz .miter
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_rule]
    call SvgStrEqCI
    test eax,eax
    jnz .rule
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_display]
    call SvgStrEqCI
    test eax,eax
    jnz .display
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_vis]
    call SvgStrEqCI
    test eax,eax
    jnz .vis
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_paintord]
    call SvgStrEqCI
    test eax,eax
    jnz .paintord
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_dash]
    call SvgStrEqCI
    test eax,eax
    jnz .dash
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_cliprule]
    call SvgStrEqCI
    test eax,eax
    jnz .cliprule
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_filter]
    call SvgStrEqCI
    test eax,eax
    jnz .filterprop
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_clip]
    call SvgStrEqCI
    test eax,eax
    jnz .clipprop
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_mask]
    call SvgStrEqCI
    test eax,eax
    jnz .fx
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_marker]
    call SvgStrEqCI
    test eax,eax
    jnz .fx
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_vectoreff]
    call SvgStrEqCI
    test eax,eax
    jnz .vectoreff
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_dashoff]
    call SvgStrEqCI
    test eax,eax
    jnz .dashoff
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_fontsize]
    call SvgStrEqCI
    test eax,eax
    jnz .fontsize
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_textanchor]
    call SvgStrEqCI
    test eax,eax
    jnz .textanchor
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_fontweight]
    call SvgStrEqCI
    test eax,eax
    jnz .fontweight
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_fontstyle]
    call SvgStrEqCI
    test eax,eax
    jnz .fontstyle
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_dombase]
    call SvgStrEqCI
    test eax,eax
    jnz .dombase
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_alignbase]
    call SvgStrEqCI
    test eax,eax
    jnz .dombase
    jmp .ok                    ; propriete inconnue : ignoree
.fill:
    mov qword [rbp-48],ST_FILL
    mov qword [rbp-56],ST_FILLK
    jmp .paint
.stroke:
    mov qword [rbp-48],ST_STROKE
    mov qword [rbp-56],ST_STROKEK
    jmp .paint
.color:
    mov qword [rbp-48],ST_COLOR
    mov qword [rbp-56],-1
.paint:
    mov rcx,r14
    mov rdx,r15
    call SvgParseColor
    test eax,eax
    jnz .out
    cmp qword [rbx+CTX_COLKIND],5
    je .painturl
    cmp qword [rbx+CTX_COLKIND],3
    jae .ok                    ; inherit/invalide : inchange
    call SvgStatePtr
    mov r12,rax
    ; peinture unie : effacer une eventuelle reference paint-server
    cmp qword [rbp-56],-1
    je .paintdispatch
    cmp qword [rbp-48],ST_FILL
    jne .clearstroke
    mov qword [r12+ST_FILLGRAD],0
    mov qword [r12+ST_FILLGRADLEN],0
    mov qword [r12+ST_FILLFB],3
    jmp .paintdispatch
.clearstroke:
    mov qword [r12+ST_STROKEGRAD],0
    mov qword [r12+ST_STROKEGRADLEN],0
    mov qword [r12+ST_STROKEFB],3
.paintdispatch:
    cmp qword [rbx+CTX_COLKIND],0
    je .paintnone
    cmp qword [rbx+CTX_COLKIND],2
    je .paintcurrent
    ; couleur directe
    mov rax,[rbp-48]
    lea rcx,[r12+rax]
    xor edx,edx
.pcloop:
    cmp rdx,4
    jae .paintkind
    lea rax,[rbx+CTX_COLR]
    mov rax,[rax+rdx*8]
    mov [rcx+rdx*8],rax
    inc rdx
    jmp .pcloop
.paintcurrent:
    cmp qword [rbp-56],-1
    je .ok                     ; color:currentColor = inherit
    mov rax,[rbp-48]
    lea rcx,[r12+rax]
    xor edx,edx
.pcurloop:
    cmp rdx,4
    jae .paintkind
    mov rax,[r12+ST_COLOR+rdx*8]
    mov [rcx+rdx*8],rax
    inc rdx
    jmp .pcurloop
.paintkind:
    cmp qword [rbp-56],-1
    je .ok
    mov rax,[rbp-56]
    mov qword [r12+rax],1
    jmp .ok
    jmp .ok
.painturl:
    cmp qword [rbp-56],-1
    je .ok                     ; color:url(...) invalide ignore
    call SvgStatePtr
    mov r12,rax
    mov rax,[rbp-56]
    mov qword [r12+rax],2      ; kind paint-server
    cmp qword [rbp-48],ST_FILL
    jne .urlstroke
    mov rax,[rbx+CTX_COLIDPTR]
    mov [r12+ST_FILLGRAD],rax
    mov rax,[rbx+CTX_COLIDLEN]
    mov [r12+ST_FILLGRADLEN],rax
    mov rax,[rbx+CTX_COLFBKIND]
    mov [r12+ST_FILLFB],rax
    jmp .urlfbcolor
.urlstroke:
    mov rax,[rbx+CTX_COLIDPTR]
    mov [r12+ST_STROKEGRAD],rax
    mov rax,[rbx+CTX_COLIDLEN]
    mov [r12+ST_STROKEGRADLEN],rax
    mov rax,[rbx+CTX_COLFBKIND]
    mov [r12+ST_STROKEFB],rax
.urlfbcolor:
    ; couleur de repli eventuelle dans le champ couleur
    mov rax,[rbp-48]
    lea rcx,[r12+rax]
    xor edx,edx
.urlfbloop:
    cmp rdx,4
    jae .ok
    lea rax,[rbx+CTX_COLR]
    mov rax,[rax+rdx*8]
    mov [rcx+rdx*8],rax
    inc rdx
    jmp .urlfbloop
.paintnone:
    cmp qword [rbp-56],-1
    je .ok
    mov rax,[rbp-56]
    mov qword [r12+rax],0
    jmp .ok
.transform:
    cmp qword [rbx+CTX_APPLYSTYLE],0
    je .trdo
    cmp qword [rbx+CTX_STYLETRDONE],0
    jne .trdo
    ; transform CSS remplace l'attribut : repartir de la matrice parent
    mov qword [rbx+CTX_STYLETRDONE],1
    call SvgStatePtr
    xor ecx,ecx
.trrestore:
    cmp rcx,6
    jae .trdo
    lea rdx,[rbx+CTX_PARENTMAT]
    mov rdx,[rdx+rcx*8]
    mov [rax+rcx*8],rdx
    inc rcx
    jmp .trrestore
.trdo:
    mov rcx,r14
    mov rdx,r15
    call SvgParseTransform
    jmp .out
.fop:
    mov qword [rbp-48],ST_FOP
    jmp .opacity
.sop:
    mov qword [rbp-48],ST_SOP
    jmp .opacity
.op:
    mov qword [rbp-48],-2      ; multiplie
.opacity:
    mov [rbx+CTX_VPTR],r14
    lea rax,[r14+r15]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseNumber
    test eax,eax
    jz .ok
    movsd xmm0,[rbx+CTX_NUM]
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .opclamp
    cmp byte [rax],'%'
    jne .opclamp
    divsd xmm0,[svg_d100]
.opclamp:
    call SvgClamp01
    cmp qword [rbp-48],-2
    je .opmul
    movsd [rbp-64],xmm0
    call SvgStatePtr
    mov rcx,[rbp-48]
    movsd xmm0,[rbp-64]
    movsd [rax+rcx],xmm0
    jmp .ok
.opmul:
    movsd [rbp-64],xmm0
    call SvgStatePtr
    movsd xmm0,[rbp-64]
    mulsd xmm0,[rax+ST_OP]
    movsd [rax+ST_OP],xmm0
    jmp .ok
.sw:
    mov [rbx+CTX_VPTR],r14
    lea rax,[r14+r15]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseLength
    test eax,eax
    jz .ok
    movsd xmm0,[rbx+CTX_NUM]
    cmp qword [rbx+CTX_LENPCT],0
    je .swstore
    divsd xmm0,[svg_d100]
    mulsd xmm0,[rbx+CTX_DIAG]
.swstore:
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    ja .ok                     ; negatif : invalide ignore
    movsd [rbp-64],xmm0
    call SvgStatePtr
    movsd xmm0,[rbp-64]
    movsd [rax+ST_SW],xmm0
    jmp .ok
.cap:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_round]
    call SvgStrEqCI
    test eax,eax
    jnz .capround
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_square]
    call SvgStrEqCI
    test eax,eax
    jnz .capsquare
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_butt]
    call SvgStrEqCI
    test eax,eax
    jz .ok
    xor r12d,r12d
    jmp .capstore
.capround:
    mov r12d,1
    jmp .capstore
.capsquare:
    mov r12d,2
.capstore:
    call SvgStatePtr
    mov [rax+ST_CAP],r12
    jmp .ok
.join:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_round]
    call SvgStrEqCI
    test eax,eax
    jnz .joinround
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_bevel]
    call SvgStrEqCI
    test eax,eax
    jnz .joinbevel
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_miter]
    call SvgStrEqCI
    test eax,eax
    jz .ok
    xor r12d,r12d
    jmp .joinstore
.joinround:
    mov r12d,1
    jmp .joinstore
.joinbevel:
    mov r12d,2
.joinstore:
    call SvgStatePtr
    mov [rax+ST_JOIN],r12
    jmp .ok
.miter:
    mov [rbx+CTX_VPTR],r14
    lea rax,[r14+r15]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseNumber
    test eax,eax
    jz .ok
    movsd xmm0,[rbx+CTX_NUM]
    movsd xmm1,[svg_d1]
    comisd xmm1,xmm0
    ja .ok
    movsd [rbp-64],xmm0
    call SvgStatePtr
    movsd xmm0,[rbp-64]
    movsd [rax+ST_MITER],xmm0
    jmp .ok
.rule:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    lea r8,[svg_s_evenodd]
    call SvgStrEqCI
    mov r12,rax
    call SvgStatePtr
    mov [rax+ST_RULE],r12
    jmp .ok
.display:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    lea r8,[svg_s_none]
    call SvgStrEqCI
    xor eax,1                  ; none -> 0, sinon 1
    mov r12,rax
    call SvgStatePtr
    mov [rax+ST_DISPLAY],r12
    jmp .ok
.vis:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_hidden]
    call SvgStrEqCI
    test eax,eax
    jnz .vishide
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_collapse]
    call SvgStrEqCI
    test eax,eax
    jnz .vishide
    mov r12d,1
    jmp .visstore
.vishide:
    xor r12d,r12d
.visstore:
    call SvgStatePtr
    mov [rax+ST_VIS],r12
    jmp .ok
.paintord:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    ; commence par "stroke" ?
    cmp rdx,6
    jb .po0
    mov edx,6
    lea r8,[svg_s_stroke]
    call SvgStrEqCI
    mov r12,rax
    jmp .postore
.po0:
    xor r12d,r12d
.postore:
    call SvgStatePtr
    mov [rax+ST_PAINTORD],r12
    jmp .ok
.cliprule:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    lea r8,[svg_s_evenodd]
    call SvgStrEqCI
    mov r12,rax
    call SvgStatePtr
    mov [rax+ST_CLIPRULE],r12
    jmp .ok
.clipprop:
    mov qword [rbp-48],ST_CLIPPTR
    jmp .fxurl
.filterprop:
    mov qword [rbp-48],ST_FILTERPTR
.fxurl:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    test rdx,rdx
    jz .fxclear
    lea r8,[svg_s_none]
    call SvgStrEqCI
    test eax,eax
    jnz .fxclear
    cmp r15,7
    jb .fxbad
    mov rcx,r14
    mov edx,4
    lea r8,[svg_s_url]
    call SvgStrEqCI
    test eax,eax
    jz .fxbad
    ; chercher ')'
    mov rcx,4
.fxloop:
    cmp rcx,r15
    jae .fxbad
    cmp byte [r14+rcx],')'
    je .fxfound
    inc rcx
    jmp .fxloop
.fxfound:
    mov [rbp-56],rcx           ; index ')'
    lea rax,[rcx+1]
    cmp rax,r15
    jae .fxinside
    ; reste apres ')' : blancs seulement
    lea rcx,[r14+rax]
    mov rdx,r15
    sub rdx,rax
    call SvgTrim
    test rdx,rdx
    jnz .fxbad
.fxinside:
    lea rcx,[r14+4]
    mov rdx,[rbp-56]
    sub rdx,4
    call SvgTrim
    cmp rdx,2
    jb .fxbad
    movzx eax,byte [rcx]
    cmp eax,'"'
    je .fxquote
    cmp eax,39
    jne .fxid
.fxquote:
    mov r8d,eax
    lea rax,[rcx+rdx-1]
    cmp [rax],r8b
    jne .fxid
    inc rcx
    sub rdx,2
    call SvgTrim
.fxid:
    cmp rdx,2
    jb .fxbad
    cmp byte [rcx],'#'
    jne .fxbad
    inc rcx
    dec rdx
    test rdx,rdx
    jz .fxbad
    mov r14,rcx
    mov r15,rdx
    call SvgStatePtr
    mov rcx,[rbp-48]
    mov [rax+rcx],r14
    mov [rax+rcx+8],r15
    jmp .ok
.fxclear:
    call SvgStatePtr
    mov rcx,[rbp-48]
    mov qword [rax+rcx],0
    mov qword [rax+rcx+8],0
    jmp .ok
.fxbad:
    mov eax,4
    mov edx,6
    call SvgSetErr
    mov eax,4
    jmp .out
.dash:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    test rdx,rdx
    jz .ok
    lea r8,[svg_s_inherit]
    call SvgStrEqCI
    test eax,eax
    jnz .ok
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_none]
    call SvgStrEqCI
    test eax,eax
    jz .dashstore
    xor r14d,r14d
    xor r15d,r15d
.dashstore:
    call SvgStatePtr
    mov [rax+ST_DASHPTR],r14
    mov [rax+ST_DASHLEN],r15
    jmp .ok
.dashoff:
    mov [rbx+CTX_VPTR],r14
    lea rax,[r14+r15]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseLength
    test eax,eax
    jz .ok
    movsd xmm0,[rbx+CTX_NUM]
    cmp qword [rbx+CTX_LENPCT],0
    je .dashoffstore
    divsd xmm0,[svg_d100]
    mulsd xmm0,[rbx+CTX_DIAG]
.dashoffstore:
    movsd [rbp-64],xmm0
    call SvgStatePtr
    movsd xmm0,[rbp-64]
    movsd [rax+ST_DASHOFF],xmm0
    jmp .ok
.fontsize:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    ; mots-cles (table locale : nom, valeur entiere ou -1 smaller -2 larger)
    lea r12,[svg_fontsize_kw]
.fskwloop:
    cmp qword [r12],0
    je .fsnumeric
    mov rcx,r14
    mov rdx,r15
    mov r8,[r12]
    call SvgStrEqCI
    test eax,eax
    jnz .fskwfound
    add r12,16
    jmp .fskwloop
.fskwfound:
    mov rax,[r12+8]
    cmp rax,-1
    je .fssmaller
    cmp rax,-2
    je .fslarger
    cvtsi2sd xmm0,rax
    jmp .fsstore
.fssmaller:
    movsd xmm0,[rbx+CTX_PARENTFS]
    mov eax,12
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1
    mulsd xmm0,[svg_d10]
    jmp .fsstore
.fslarger:
    movsd xmm0,[rbx+CTX_PARENTFS]
    mulsd xmm0,[svg_d10]
    mov eax,12
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1
    jmp .fsstore
.fsnumeric:
    mov [rbx+CTX_VPTR],r14
    lea rax,[r14+r15]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseLength
    test eax,eax
    jz .ok
    movsd xmm0,[rbx+CTX_NUM]
    cmp qword [rbx+CTX_LENPCT],0
    je .fsunit
    divsd xmm0,[svg_d100]
    mulsd xmm0,[rbx+CTX_PARENTFS]
    jmp .fsstore
.fsunit:
    ; em/ex : ParseLength a applique 16/8, corriger sur la taille parent
    cmp r15,2
    jb .fsstore
    lea rax,[r14+r15-2]
    movzx ecx,byte [rax]
    or ecx,0x20
    cmp ecx,'e'
    jne .fsstore
    movzx ecx,byte [rax+1]
    or ecx,0x20
    cmp ecx,'m'
    je .fsem
    cmp ecx,'x'
    jne .fsstore
    ; ex : NUM=n*8, vise n*0,5*parent = NUM/16*parent (comme em)
    divsd xmm0,[svg_d16]
    mulsd xmm0,[rbx+CTX_PARENTFS]
    jmp .fsstore
.fsem:
    divsd xmm0,[svg_d16]
    mulsd xmm0,[rbx+CTX_PARENTFS]
.fsstore:
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    ja .ok                     ; negatif : invalide ignore
    mov eax,1000000
    cvtsi2sd xmm1,eax
    minsd xmm0,xmm1
    movsd [rbp-64],xmm0
    call SvgStatePtr
    movsd xmm0,[rbp-64]
    movsd [rax+ST_FONTSIZE],xmm0
    jmp .ok
.textanchor:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    lea r8,[svg_s_middle]
    call SvgStrEqCI
    test eax,eax
    jnz .ta1
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_end]
    call SvgStrEqCI
    test eax,eax
    jnz .ta2
    xor r12d,r12d              ; start (et valeurs inconnues)
    jmp .tastore
.ta1:
    mov r12d,1
    jmp .tastore
.ta2:
    mov r12d,2
.tastore:
    call SvgStatePtr
    mov rcx,[rax+ST_TEXTFLAGS]
    and rcx,-4
    or rcx,r12
    mov [rax+ST_TEXTFLAGS],rcx
    jmp .ok
.fontweight:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    lea r8,[svg_s_bold]
    call SvgStrEqCI
    test eax,eax
    jnz .fwbold
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_bolder]
    call SvgStrEqCI
    test eax,eax
    jnz .fwbold
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_normal]
    call SvgStrEqCI
    test eax,eax
    jnz .fwnormal
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_lighter]
    call SvgStrEqCI
    test eax,eax
    jnz .fwnormal
    mov [rbx+CTX_VPTR],r14
    lea rax,[r14+r15]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseNumber
    test eax,eax
    jz .ok
    movsd xmm0,[rbx+CTX_NUM]
    mov eax,600
    cvtsi2sd xmm1,eax
    comisd xmm1,xmm0
    ja .fwnormal
.fwbold:
    mov r12d,4
    jmp .fwstore
.fwnormal:
    xor r12d,r12d
.fwstore:
    call SvgStatePtr
    mov rcx,[rax+ST_TEXTFLAGS]
    and rcx,-5
    or rcx,r12
    mov [rax+ST_TEXTFLAGS],rcx
    jmp .ok
.fontstyle:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    lea r8,[svg_s_italic]
    call SvgStrEqCI
    test eax,eax
    jnz .fsitalic
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_oblique]
    call SvgStrEqCI
    test eax,eax
    jnz .fsitalic
    xor r12d,r12d
    jmp .fsistore
.fsitalic:
    mov r12d,8
.fsistore:
    call SvgStatePtr
    mov rcx,[rax+ST_TEXTFLAGS]
    and rcx,-9
    or rcx,r12
    mov [rax+ST_TEXTFLAGS],rcx
    jmp .ok
.dombase:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    lea r8,[svg_s_middle]
    call SvgStrEqCI
    test eax,eax
    jnz .db1
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_central]
    call SvgStrEqCI
    test eax,eax
    jnz .db1
    mov rcx,r14
    mov rdx,r15
    lea r8,[svg_s_hanging]
    call SvgStrEqCI
    test eax,eax
    jnz .db2
    xor r12d,r12d
    jmp .dbstore
.db1:
    mov r12d,16
    jmp .dbstore
.db2:
    mov r12d,32
.dbstore:
    call SvgStatePtr
    mov rcx,[rax+ST_TEXTFLAGS]
    and rcx,-49
    or rcx,r12
    mov [rax+ST_TEXTFLAGS],rcx
    jmp .ok
.fx:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    test rdx,rdx
    jz .ok
    lea r8,[svg_s_none]
    call SvgStrEqCI
    test eax,eax
    jnz .ok
    mov eax,4
    mov edx,6
    call SvgSetErr
    mov eax,4
    jmp .out
.vectoreff:
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    test rdx,rdx
    jz .ok
    lea r8,[svg_s_none]
    call SvgStrEqCI
    test eax,eax
    jnz .ok
    mov eax,4
    mov edx,11
    call SvgSetErr
    mov eax,4
    jmp .out
.ok:
    xor eax,eax
.out:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgApplySlots : attributs de presentation (CURSLOTS) puis style="".
; -> eax 0/4
SvgApplySlots:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,96
    ; matrice parent (avant transform de presentation)
    call SvgStatePtr
    mov rax,[rax+ST_FONTSIZE]
    mov [rbx+CTX_PARENTFS],rax
    call SvgStatePtr
    xor ecx,ecx
.pmloop:
    cmp rcx,6
    jae .pmdone
    mov rdx,[rax+rcx*8]
    lea r8,[rbx+CTX_PARENTMAT]
    mov [r8+rcx*8],rdx
    inc rcx
    jmp .pmloop
.pmdone:
    lea r12,[svg_apply_table]
.tloop:
    mov rax,[r12]
    cmp rax,-1
    je .style
    mov eax,[r12]              ; slot (petit entier)
    call SvgSlotVal
    test rax,rax
    jz .tnext
    mov r8,rax
    mov r9,rdx
    mov rcx,[r12+8]
    mov rdx,-1
    call SvgApplyProp
    test eax,eax
    jnz .out
.tnext:
    add r12,16
    jmp .tloop
.style:
    mov eax,SL_STYLE
    call SvgSlotVal
    test rax,rax
    jz .ok
    mov r12,rax                ; curseur
    lea r13,[rax+rdx]          ; fin
    mov qword [rbx+CTX_APPLYSTYLE],1
    mov qword [rbx+CTX_STYLETRDONE],0
.declloop:
    ; sauter blancs et ';'
    cmp r12,r13
    jae .styledone
    movzx eax,byte [r12]
    cmp eax,' '
    je .decladv
    cmp eax,9
    je .decladv
    cmp eax,10
    je .decladv
    cmp eax,13
    je .decladv
    cmp eax,';'
    je .decladv
    jmp .declname
.decladv:
    inc r12
    jmp .declloop
.declname:
    mov r14,r12                ; debut nom
.nameloop:
    cmp r12,r13
    jae .styledone
    movzx eax,byte [r12]
    cmp eax,':'
    je .namefound
    cmp eax,';'
    je .declloop               ; declaration sans ':' ignoree
    inc r12
    jmp .nameloop
.namefound:
    mov r15,r12
    sub r15,r14                ; longueur nom brute
    inc r12                    ; ':'
    mov [rbp-48],r12           ; debut valeur
    xor ecx,ecx                ; profondeur parentheses
.valloop:
    cmp r12,r13
    jae .valdone
    movzx eax,byte [r12]
    cmp eax,'('
    je .vopen
    cmp eax,')'
    je .vclose
    cmp eax,';'
    jne .vadv
    test ecx,ecx
    jz .valdone
    jmp .vadv
.vopen:
    inc ecx
    jmp .vadv
.vclose:
    test ecx,ecx
    jz .vadv
    dec ecx
.vadv:
    inc r12
    jmp .valloop
.valdone:
    mov rax,r12
    sub rax,[rbp-48]           ; longueur valeur
    mov [rbp-56],rax
    ; trim nom
    mov rcx,r14
    mov rdx,r15
    call SvgTrim
    mov r14,rcx
    mov r15,rdx
    ; trim valeur + retirer !important
    mov rcx,[rbp-48]
    mov rdx,[rbp-56]
    call SvgTrim
    mov [rbp-48],rcx
    mov [rbp-56],rdx
    ; chercher '!' dans la valeur
    xor ecx,ecx
.bangloop:
    cmp rcx,[rbp-56]
    jae .bangdone
    mov rax,[rbp-48]
    cmp byte [rax+rcx],'!'
    je .bangfound
    inc rcx
    jmp .bangloop
.bangfound:
    mov [rbp-56],rcx
    mov rcx,[rbp-48]
    mov rdx,[rbp-56]
    call SvgTrim
    mov [rbp-48],rcx
    mov [rbp-56],rdx
.bangdone:
    test r15,r15
    jz .declloop
    mov rcx,r14
    mov rdx,r15
    mov r8,[rbp-48]
    mov r9,[rbp-56]
    call SvgApplyProp
    test eax,eax
    jnz .styleerr
    jmp .declloop
.styledone:
    mov qword [rbx+CTX_APPLYSTYLE],0
.ok:
    xor eax,eax
    jmp .out
.styleerr:
    mov qword [rbx+CTX_APPLYSTYLE],0
.out:
    add rsp,96
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgAttrLength : eax=slot, xmm0=defaut, xmm1=reference % -> xmm0 valeur
SvgAttrLength:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,48
    movsd [rbp-48],xmm0
    movsd [rbp-56],xmm1
    call SvgSlotVal
    test rax,rax
    jz .default
    mov [rbx+CTX_VPTR],rax
    lea rax,[rax+rdx]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseLength
    test eax,eax
    jz .default
    movsd xmm0,[rbx+CTX_NUM]
    cmp qword [rbx+CTX_LENPCT],0
    je .out
    divsd xmm0,[svg_d100]
    mulsd xmm0,[rbp-56]
    jmp .out
.default:
    movsd xmm0,[rbp-48]
.out:
    add rsp,48
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgSlotPresent : eax=slot -> eax 1/0
SvgSlotPresent:
    call SvgSlotVal
    test rax,rax
    jz .no
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; SvgParseViewBox : slot viewBox de CURSLOTS -> eax 1 ok (TMPD[0..3]
; = minx,miny,w,h, w/h>0), 0 absent/invalide
SvgParseViewBox:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov eax,SL_VIEWBOX
    call SvgSlotVal
    test rax,rax
    jz .bad
    mov [rbx+CTX_VPTR],rax
    lea rax,[rax+rdx]
    mov [rbx+CTX_VEND],rax
    xor r12d,r12d
.loop:
    cmp r12d,4
    jae .check
    call SvgSkipSepV
    call SvgParseNumber
    test eax,eax
    jz .bad
    movsd xmm0,[rbx+CTX_NUM]
    lea rax,[rbx+CTX_TMPD]
    movsd [rax+r12*8],xmm0
    inc r12d
    jmp .loop
.check:
    xorpd xmm1,xmm1
    movsd xmm0,[rbx+CTX_TMPD+16]
    comisd xmm1,xmm0
    jae .bad
    movsd xmm0,[rbx+CTX_TMPD+24]
    comisd xmm1,xmm0
    jae .bad
    mov eax,1
    jmp .out
.bad:
    xor eax,eax
.out:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgParsePAR : slot preserveAspectRatio -> TMPD[4]=ax, TMPD[5]=ay
; (0/.5/1), TMPI[0]=mode 0 meet, 1 slice, 2 none
SvgParsePAR:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    movsd xmm0,[svg_d05]
    movsd [rbx+CTX_TMPD+32],xmm0
    movsd [rbx+CTX_TMPD+40],xmm0
    mov qword [rbx+CTX_TMPI],0
    mov eax,SL_PAR
    call SvgSlotVal
    test rax,rax
    jz .out
    mov r12,rax
    mov r13,rdx
    mov rcx,r12
    mov rdx,r13
    call SvgTrim
    mov r12,rcx
    mov r13,rdx
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_none]
    call SvgContainsCI
    test eax,eax
    jz .align
    ; "none" seulement s'il est en tete (eviter faux positifs)
    cmp r13,4
    jb .align
    mov rcx,r12
    mov edx,4
    lea r8,[svg_s_none]
    call SvgStrEqCI
    test eax,eax
    jz .align
    mov qword [rbx+CTX_TMPI],2
    jmp .out
.align:
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_xmin]
    call SvgContainsCI
    test eax,eax
    jz .xmax
    xorpd xmm0,xmm0
    movsd [rbx+CTX_TMPD+32],xmm0
    jmp .yalign
.xmax:
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_xmax]
    call SvgContainsCI
    test eax,eax
    jz .yalign
    movsd xmm0,[svg_d1]
    movsd [rbx+CTX_TMPD+32],xmm0
.yalign:
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_ymin]
    call SvgContainsCI
    test eax,eax
    jz .ymax
    xorpd xmm0,xmm0
    movsd [rbx+CTX_TMPD+40],xmm0
    jmp .slice
.ymax:
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_ymax]
    call SvgContainsCI
    test eax,eax
    jz .slice
    movsd xmm0,[svg_d1]
    movsd [rbx+CTX_TMPD+40],xmm0
.slice:
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_slice]
    call SvgContainsCI
    test eax,eax
    jz .out
    mov qword [rbx+CTX_TMPI],1
.out:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgBuildVBMatrix : TMPD[0..3]=viewBox, TMPD[4..5]=align, TMPI[0]=mode,
; xmm0=largeur cible, xmm1=hauteur cible -> MTMP = matrice viewBox->cible
SvgBuildVBMatrix:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,64
    movsd [rbp-48],xmm0        ; tw
    movsd [rbp-56],xmm1        ; th
    lea rcx,[rbx+CTX_MTMP]
    call SvgMatIdentity
    cmp qword [rbx+CTX_TMPI],2
    je .none
    movsd xmm0,[rbp-48]
    divsd xmm0,[rbx+CTX_TMPD+16]   ; sx
    movsd xmm1,[rbp-56]
    divsd xmm1,[rbx+CTX_TMPD+24]   ; sy
    cmp qword [rbx+CTX_TMPI],1
    je .slice
    minsd xmm0,xmm1
    jmp .scale
.slice:
    maxsd xmm0,xmm1
.scale:
    movsd [rbp-64],xmm0        ; s
    movsd [rbx+CTX_MTMP],xmm0
    movsd [rbx+CTX_MTMP+24],xmm0
    ; e = ax*(tw-vbw*s) - vbx*s
    movsd xmm1,[rbx+CTX_TMPD+16]
    mulsd xmm1,xmm0
    movsd xmm2,[rbp-48]
    subsd xmm2,xmm1
    mulsd xmm2,[rbx+CTX_TMPD+32]
    movsd xmm1,[rbx+CTX_TMPD]
    mulsd xmm1,xmm0
    subsd xmm2,xmm1
    movsd [rbx+CTX_MTMP+32],xmm2
    movsd xmm1,[rbx+CTX_TMPD+24]
    mulsd xmm1,xmm0
    movsd xmm2,[rbp-56]
    subsd xmm2,xmm1
    mulsd xmm2,[rbx+CTX_TMPD+40]
    movsd xmm1,[rbx+CTX_TMPD+8]
    mulsd xmm1,xmm0
    subsd xmm2,xmm1
    movsd [rbx+CTX_MTMP+40],xmm2
    jmp .out
.none:
    movsd xmm0,[rbp-48]
    divsd xmm0,[rbx+CTX_TMPD+16]
    movsd [rbx+CTX_MTMP],xmm0
    movsd xmm1,[rbp-56]
    divsd xmm1,[rbx+CTX_TMPD+24]
    movsd [rbx+CTX_MTMP+24],xmm1
    movsd xmm2,[rbx+CTX_TMPD]
    mulsd xmm2,xmm0
    xorpd xmm3,xmm3
    subsd xmm3,xmm2
    movsd [rbx+CTX_MTMP+32],xmm3
    movsd xmm2,[rbx+CTX_TMPD+8]
    mulsd xmm2,xmm1
    xorpd xmm3,xmm3
    subsd xmm3,xmm2
    movsd [rbx+CTX_MTMP+40],xmm3
.out:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; ---- polygones : P (forme, coordonnees utilisateur), Q (transforme ou
; contour de stroke). Sous-chemin : start u32, count u32, closed u32.
SvgSubStart:
    cmp qword [rbx+CTX_NSUB],SVG_MAX_SUB
    jae .limit
    mov rax,[rbx+CTX_NSUB]
    shl rax,4
    add rax,[rbx+CTX_SUB]
    mov rcx,[rbx+CTX_NPTS]
    mov [rax],ecx
    mov dword [rax+4],0
    mov dword [rax+8],0
    inc qword [rbx+CTX_NSUB]
    ret
.limit:
    xor eax,eax
    mov edx,3
    call SvgSetErr
    ret

SvgSubStart2:
    cmp qword [rbx+CTX_NSUB2],SVG_MAX_SUB2
    jae .limit
    mov rax,[rbx+CTX_NSUB2]
    shl rax,4
    add rax,[rbx+CTX_SUB2]
    mov rcx,[rbx+CTX_NPTS2]
    mov [rax],ecx
    mov dword [rax+4],0
    mov dword [rax+8],0
    inc qword [rbx+CTX_NSUB2]
    ret
.limit:
    xor eax,eax
    mov edx,3
    call SvgSetErr
    ret

; SvgSubClose : marque le dernier sous-chemin P ferme
SvgSubClose:
    cmp qword [rbx+CTX_NSUB],0
    je .done
    mov rax,[rbx+CTX_NSUB]
    dec rax
    shl rax,4
    add rax,[rbx+CTX_SUB]
    mov dword [rax+8],1
.done:
    ret

SvgSubClose2:
    cmp qword [rbx+CTX_NSUB2],0
    je .done
    mov rax,[rbx+CTX_NSUB2]
    dec rax
    shl rax,4
    add rax,[rbx+CTX_SUB2]
    mov dword [rax+8],1
.done:
    ret

; SvgPtAdd : xmm0=x, xmm1=y -> P (dedupe consecutif exact, bornes)
SvgPtAdd:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    cmp qword [rbx+CTX_NSUB],0
    je .done
    ; dedupe
    mov rax,[rbx+CTX_NSUB]
    dec rax
    shl rax,4
    add rax,[rbx+CTX_SUB]
    cmp dword [rax+4],0
    je .add
    mov rcx,[rbx+CTX_NPTS]
    dec rcx
    shl rcx,4
    add rcx,[rbx+CTX_PTS]
    movsd xmm2,[rcx]
    comisd xmm2,xmm0
    jne .add
    movsd xmm2,[rcx+8]
    comisd xmm2,xmm1
    je .done
.add:
    cmp qword [rbx+CTX_NPTS],SVG_MAX_PTS
    jae .limit
    cmp qword [rbx+CTX_TOTPTS],2000000
    jae .limit
    mov rax,[rbx+CTX_NPTS]
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd [rax],xmm0
    movsd [rax+8],xmm1
    inc qword [rbx+CTX_NPTS]
    inc qword [rbx+CTX_TOTPTS]
    mov rax,[rbx+CTX_NSUB]
    dec rax
    shl rax,4
    add rax,[rbx+CTX_SUB]
    inc dword [rax+4]
.done:
    ret
.limit:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    xor eax,eax
    mov edx,3
    call SvgSetErr
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgPtAdd2 : xmm0=x, xmm1=y -> Q
SvgPtAdd2:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    cmp qword [rbx+CTX_NSUB2],0
    je .done
    mov rax,[rbx+CTX_NSUB2]
    dec rax
    shl rax,4
    add rax,[rbx+CTX_SUB2]
    cmp dword [rax+4],0
    je .add
    mov rcx,[rbx+CTX_NPTS2]
    dec rcx
    shl rcx,4
    add rcx,[rbx+CTX_PTS2]
    movsd xmm2,[rcx]
    comisd xmm2,xmm0
    jne .add
    movsd xmm2,[rcx+8]
    comisd xmm2,xmm1
    je .done
.add:
    cmp qword [rbx+CTX_NPTS2],SVG_MAX_PTS2
    jae .limit
    mov rax,[rbx+CTX_NPTS2]
    shl rax,4
    add rax,[rbx+CTX_PTS2]
    movsd [rax],xmm0
    movsd [rax+8],xmm1
    inc qword [rbx+CTX_NPTS2]
    mov rax,[rbx+CTX_NSUB2]
    dec rax
    shl rax,4
    add rax,[rbx+CTX_SUB2]
    inc dword [rax+4]
.done:
    ret
.limit:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    xor eax,eax
    mov edx,3
    call SvgSetErr
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgTransformPtoQ : Q = matrice etat * P, sous-chemins copies
SvgTransformPtoQ:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov rax,[rbx+CTX_NPTS]
    mov [rbx+CTX_NPTS2],rax
    mov rax,[rbx+CTX_NSUB]
    mov [rbx+CTX_NSUB2],rax
    ; copie sous-chemins
    xor ecx,ecx
.subloop:
    cmp rcx,[rbx+CTX_NSUB]
    jae .subdone
    mov rax,rcx
    shl rax,4
    mov rdx,[rbx+CTX_SUB]
    mov rdx,[rdx+rax]
    mov r8,[rbx+CTX_SUB2]
    mov [r8+rax],rdx
    mov rdx,[rbx+CTX_SUB]
    mov rdx,[rdx+rax+8]
    mov [r8+rax+8],rdx
    inc rcx
    jmp .subloop
.subdone:
    call SvgStatePtr
    mov r12,rax                ; matrice
    xor r13d,r13d
.ptloop:
    cmp r13,[rbx+CTX_NPTS]
    jae .done
    mov rax,r13
    shl rax,4
    mov rcx,[rbx+CTX_PTS]
    movsd xmm0,[rcx+rax]       ; x
    movsd xmm1,[rcx+rax+8]     ; y
    movsd xmm2,[r12]
    mulsd xmm2,xmm0
    movsd xmm3,[r12+16]
    mulsd xmm3,xmm1
    addsd xmm2,xmm3
    addsd xmm2,[r12+32]
    movsd xmm3,[r12+8]
    mulsd xmm3,xmm0
    movsd xmm4,[r12+24]
    mulsd xmm4,xmm1
    addsd xmm3,xmm4
    addsd xmm3,[r12+40]
    mov rcx,[rbx+CTX_PTS2]
    movsd [rcx+rax],xmm2
    movsd [rcx+rax+8],xmm3
    inc r13
    jmp .ptloop
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgTransformQInPlace : Q = matrice etat * Q
SvgTransformQInPlace:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    call SvgStatePtr
    mov r12,rax
    xor r13d,r13d
.ptloop:
    cmp r13,[rbx+CTX_NPTS2]
    jae .done
    mov rax,r13
    shl rax,4
    mov rcx,[rbx+CTX_PTS2]
    movsd xmm0,[rcx+rax]
    movsd xmm1,[rcx+rax+8]
    movsd xmm2,[r12]
    mulsd xmm2,xmm0
    movsd xmm3,[r12+16]
    mulsd xmm3,xmm1
    addsd xmm2,xmm3
    addsd xmm2,[r12+32]
    movsd xmm3,[r12+8]
    mulsd xmm3,xmm0
    movsd xmm4,[r12+24]
    mulsd xmm4,xmm1
    addsd xmm3,xmm4
    addsd xmm3,[r12+40]
    mov rcx,[rbx+CTX_PTS2]
    movsd [rcx+rax],xmm2
    movsd [rcx+rax+8],xmm3
    inc r13
    jmp .ptloop
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret


; SvgSortInter : rcx=n ; trie INTER[0..n) par x croissant (entrees
; 16 o : x double, dir qword). Fusion iterative bas-en-haut, tampon
; temporaire = seconde moitie de la region INTER (2*MAX_PTS2 entrees).
; NaN absents (filtres a la collecte), inf tries normalement.
SvgSortInter:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,64
    ; -48 n, -56 largeur, -64 src, -72 dst, -80 i, -88 j, -96 k, -104 fin
    mov [rbp-48],rcx
    cmp rcx,2
    jb .done
    mov rax,[rbx+CTX_INTER]
    mov [rbp-64],rax           ; src = INTER
    lea rax,[rax+SVG_MAX_PTS2*16]
    mov [rbp-72],rax           ; dst = tampon
    mov qword [rbp-56],1      ; largeur de run
.widthloop:
    mov rax,[rbp-56]
    cmp rax,[rbp-48]
    jae .widthdone
    xor r12d,r12d              ; debut de paire de runs
.runloop:
    cmp r12,[rbp-48]
    jae .rundone
    ; i=r12, j=min(r12+largeur,n), k=r12, fin=min(r12+2*largeur,n)
    mov [rbp-80],r12
    mov rax,r12
    add rax,[rbp-56]
    cmp rax,[rbp-48]
    jbe .jok
    mov rax,[rbp-48]
.jok:
    mov [rbp-88],rax
    mov r13,rax                ; limite gauche (j initial)
    mov rax,r12
    mov rcx,[rbp-56]
    lea rax,[rax+rcx*2]
    cmp rax,[rbp-48]
    jbe .finok
    mov rax,[rbp-48]
.finok:
    mov [rbp-104],rax
    mov [rbp-96],r12           ; k
.mergeloop:
    mov rax,[rbp-96]
    cmp rax,[rbp-104]
    jae .mergedone
    mov rax,[rbp-80]
    cmp rax,r13
    jae .takeright             ; gauche epuise
    mov rax,[rbp-88]
    cmp rax,[rbp-104]
    jae .takeleft              ; droite epuise
    mov rax,[rbp-80]
    shl rax,4
    add rax,[rbp-64]
    movsd xmm0,[rax]           ; x gauche
    mov rax,[rbp-88]
    shl rax,4
    add rax,[rbp-64]
    movsd xmm1,[rax]           ; x droite
    comisd xmm1,xmm0
    jb .takeright              ; droite < gauche
.takeleft:
    mov rax,[rbp-80]
    inc qword [rbp-80]
    jmp .copy
.takeright:
    mov rax,[rbp-88]
    inc qword [rbp-88]
.copy:
    shl rax,4
    add rax,[rbp-64]
    mov rcx,[rax]
    mov rdx,[rax+8]
    mov rax,[rbp-96]
    shl rax,4
    add rax,[rbp-72]
    mov [rax],rcx
    mov [rax+8],rdx
    inc qword [rbp-96]
    jmp .mergeloop
.mergedone:
    mov rax,[rbp-56]
    lea r12,[r12+rax*2]
    jmp .runloop
.rundone:
    ; echanger src/dst, doubler la largeur
    mov rax,[rbp-64]
    mov rcx,[rbp-72]
    mov [rbp-64],rcx
    mov [rbp-72],rax
    shl qword [rbp-56],1
    jmp .widthloop
.widthdone:
    ; resultat dans src : recopier dans INTER si src = tampon
    mov rax,[rbx+CTX_INTER]
    cmp [rbp-64],rax
    je .done
    xor ecx,ecx
.copyback:
    cmp rcx,[rbp-48]
    jae .done
    mov rax,rcx
    shl rax,4
    mov rdx,[rbp-64]
    mov r8,[rdx+rax]
    mov r9,[rdx+rax+8]
    mov rdx,[rbx+CTX_INTER]
    mov [rdx+rax],r8
    mov [rdx+rax+8],r9
    inc rcx
    jmp .copyback
.done:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgRaster : Q/sub2 (coordonnees sortie) + PAINT RGBA + RASTERULE
; Supersampling 4x4 par scanline, couverture 0..16, composition
; source-over premultipliee dans l'accumulateur float.
SvgRaster:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,256
    ; mode normal : bits d'echantillons si clip actif (masque exact),
    ; sinon comptage couverture. Mode masque (RASTERCOMP=0) : bits/dst
    ; poses par l'appelant, pas de composition.
    cmp qword [rbx+CTX_RASTERCOMP],0
    je .modeset
    mov qword [rbx+CTX_RASTERZERO],1
    cmp qword [rbx+CTX_CLIPDEPTH],0
    je .nobits
    mov qword [rbx+CTX_RASTERBITS],1
    mov qword [rbx+CTX_USECLIPMASK],1
    mov rax,[rbx+CTX_SAMPLES]
    mov [rbx+CTX_BITSDST],rax
    jmp .modeset
.nobits:
    cmp qword [rbx+CTX_PAINTMODE],0
    je .nobits_plain
    cmp qword [rbx+CTX_GRADKIND],2
    jne .nobits_plain
    mov qword [rbx+CTX_RASTERBITS],1
    mov qword [rbx+CTX_USECLIPMASK],0
    mov rax,[rbx+CTX_SAMPLES]
    mov [rbx+CTX_BITSDST],rax
    jmp .modeset
.nobits_plain:
    mov qword [rbx+CTX_RASTERBITS],0
    mov qword [rbx+CTX_USECLIPMASK],0
.modeset:
    ; locaux : -48 minx -56 miny -64 maxx -72 maxy -80 sy -88 ninter
    ; -96 cout -104.. paint float -120 ascale float
    cmp qword [rbx+CTX_NPTS2],0
    je .done
    ; bbox : init +-inf, coordonnees NaN ignorees (matrice degeneree)
    mov rax,[svg_dinf]
    mov [rbp-48],rax
    mov [rbp-56],rax
    mov rax,[svg_dninf]
    mov [rbp-64],rax
    mov [rbp-72],rax
    xor r12d,r12d
.bbloop:
    cmp r12,[rbx+CTX_NPTS2]
    jae .bbdone
    mov rax,r12
    shl rax,4
    add rax,[rbx+CTX_PTS2]
    movsd xmm0,[rax]
    comisd xmm0,xmm0
    jp .bbskipx
    movsd xmm1,[rbp-48]
    minsd xmm1,xmm0
    movsd [rbp-48],xmm1
    movsd xmm1,[rbp-64]
    maxsd xmm1,xmm0
    movsd [rbp-64],xmm1
.bbskipx:
    movsd xmm0,[rax+8]
    comisd xmm0,xmm0
    jp .bbnext
    movsd xmm1,[rbp-56]
    minsd xmm1,xmm0
    movsd [rbp-56],xmm1
    movsd xmm1,[rbp-72]
    maxsd xmm1,xmm0
    movsd [rbp-72],xmm1
.bbnext:
    inc r12
    jmp .bbloop
.bbdone:
    movsd xmm0,[rbp-48]
    call SvgFloorInt
    test rax,rax
    jns .x0a
    xor eax,eax
.x0a:
    cmp rax,[rbx+CTX_OUTW]
    jbe .x0b
    mov rax,[rbx+CTX_OUTW]
.x0b:
    mov [rbx+CTX_BBX0],rax
    movsd xmm0,[rbp-64]
    call SvgCeilInt
    test rax,rax
    jns .x1a
    xor eax,eax
.x1a:
    cmp rax,[rbx+CTX_OUTW]
    jbe .x1b
    mov rax,[rbx+CTX_OUTW]
.x1b:
    mov [rbx+CTX_BBX1],rax
    movsd xmm0,[rbp-56]
    call SvgFloorInt
    test rax,rax
    jns .y0a
    xor eax,eax
.y0a:
    cmp rax,[rbx+CTX_OUTH]
    jbe .y0b
    mov rax,[rbx+CTX_OUTH]
.y0b:
    mov [rbx+CTX_BBY0],rax
    movsd xmm0,[rbp-72]
    call SvgCeilInt
    test rax,rax
    jns .y1a
    xor eax,eax
.y1a:
    cmp rax,[rbx+CTX_OUTH]
    jbe .y1b
    mov rax,[rbx+CTX_OUTH]
.y1b:
    mov [rbx+CTX_BBY1],rax
    mov rax,[rbx+CTX_BBX1]
    cmp rax,[rbx+CTX_BBX0]
    jbe .done
    mov rax,[rbx+CTX_BBY1]
    cmp rax,[rbx+CTX_BBY0]
    jbe .done
    ; budget : (hauteur*4)*aretes + aire*16
    mov rax,[rbx+CTX_BBY1]
    sub rax,[rbx+CTX_BBY0]
    shl rax,2
    imul rax,[rbx+CTX_NPTS2]
    mov rcx,[rbx+CTX_BBX1]
    sub rcx,[rbx+CTX_BBX0]
    mov rdx,[rbx+CTX_BBY1]
    sub rdx,[rbx+CTX_BBY0]
    imul rcx,rdx
    shl rcx,4
    add rax,rcx
    cmp qword [rbx+CTX_RASTERBITS],0
    je .costgrad
    add rax,rcx                ; bits : boucle par echantillon
.costgrad:
    cmp qword [rbx+CTX_PAINTMODE],0
    je .costdone
    mov rcx,[rbx+CTX_BBX1]
    sub rcx,[rbx+CTX_BBX0]
    mov rdx,[rbx+CTX_BBY1]
    sub rdx,[rbx+CTX_BBY0]
    imul rcx,rdx
    shl rcx,3
    cmp qword [rbx+CTX_GRADKIND],2
    jne .costgradadd
    shl rcx,4                  ; pattern: 16 subpixel samples
.costgradadd:
    add rax,rcx                ; degrade : couleur par pixel
.costdone:
    add [rbx+CTX_RASTERCOST],rax
    cmp qword [rbx+CTX_RASTERCOST],250000000
    ja .limit
    mov rdx,rax
    shr rdx,4
    add rdx,1024
    call SvgBudgetCharge
    test eax,eax
    jz .done
    ; zero couverture bbox (sauf construction masque clip : union OR)
    cmp qword [rbx+CTX_RASTERZERO],0
    je .zdone
    cmp qword [rbx+CTX_RASTERBITS],0
    jne .zbits
    mov r12,[rbx+CTX_BBY0]
.zloop:
    cmp r12,[rbx+CTX_BBY1]
    jae .zdone
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,[rbx+CTX_BBX0]
    add rax,[rbx+CTX_COVER]
    mov rcx,[rbx+CTX_BBX1]
    sub rcx,[rbx+CTX_BBX0]
.zrow:
    test rcx,rcx
    jz .znext
    mov byte [rax],0
    inc rax
    dec rcx
    jmp .zrow
.znext:
    inc r12
    jmp .zloop
.zbits:
    mov r12,[rbx+CTX_BBY0]
.zbloop:
    cmp r12,[rbx+CTX_BBY1]
    jae .zdone
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,[rbx+CTX_BBX0]
    shl rax,1
    add rax,[rbx+CTX_BITSDST]
    mov rcx,[rbx+CTX_BBX1]
    sub rcx,[rbx+CTX_BBX0]
.zbrow:
    test rcx,rcx
    jz .zbnext
    mov word [rax],0
    add rax,2
    dec rcx
    jmp .zbrow
.zbnext:
    inc r12
    jmp .zbloop
.zdone:
    ; scanlines echantillonnees
    mov rax,[rbx+CTX_BBY0]
    shl rax,2
    mov [rbp-80],rax           ; sy
.syloop:
    mov rax,[rbx+CTX_BBY1]
    shl rax,2
    cmp [rbp-80],rax
    jae .sydone
    ; y = (sy+0.5)/4
    mov rax,[rbp-80]
    cvtsi2sd xmm0,eax
    addsd xmm0,[svg_d05]
    mulsd xmm0,[svg_d025]
    movsd [rbp-48],xmm0        ; y (reutilise)
    mov qword [rbp-88],0       ; ninter
    xor r12d,r12d              ; sous-chemin
.subloop:
    cmp r12,[rbx+CTX_NSUB2]
    jae .subdone
    mov rax,r12
    shl rax,4
    add rax,[rbx+CTX_SUB2]
    mov r13d,[rax]             ; start
    mov r14d,[rax+4]           ; count
    cmp r14d,2
    jb .subnext
    xor r15d,r15d              ; i
.edgeloop:
    cmp r15,r14
    jae .subnext
    ; p1 = start+i, p2 = start+(i+1)%count
    lea rax,[r13+r15]
    shl rax,4
    add rax,[rbx+CTX_PTS2]
    movsd xmm1,[rax]           ; x1
    movsd xmm2,[rax+8]         ; y1
    lea rax,[r15+1]
    cmp rax,r14
    jb .p2ok
    xor eax,eax
.p2ok:
    add rax,r13
    shl rax,4
    add rax,[rbx+CTX_PTS2]
    movsd xmm3,[rax]           ; x2
    movsd xmm4,[rax+8]         ; y2
    movsd xmm0,[rbp-48]        ; y
    ; direction
    xor r8d,r8d
    comisd xmm2,xmm0
    ja .checkdown              ; y1>y : peut etre descendant
    ; y1<=y : montant si y<y2
    comisd xmm0,xmm4
    jae .edgenext
    mov r8d,1
    jmp .inter
.checkdown:
    ; y1>y : descendant si y2<=y
    comisd xmm4,xmm0
    ja .edgenext
    mov r8d,-1
.inter:
    ; x = x1+(y-y1)*(x2-x1)/(y2-y1)
    movsd xmm5,xmm0
    subsd xmm5,xmm2
    movsd xmm6,xmm3
    subsd xmm6,xmm1
    mulsd xmm5,xmm6
    movsd xmm6,xmm4
    subsd xmm6,xmm2
    divsd xmm5,xmm6
    addsd xmm5,xmm1
    comisd xmm5,xmm5
    jp .edgenext               ; x NaN (arete inf/nan) : ignoree
    mov rax,[rbp-88]
    cmp rax,SVG_MAX_PTS2
    jae .edgenext
    shl rax,4
    add rax,[rbx+CTX_INTER]
    movsd [rax],xmm5
    movsxd r8,r8d
    mov [rax+8],r8
    inc qword [rbp-88]
.edgenext:
    inc r15
    jmp .edgeloop
.subnext:
    inc r12
    jmp .subloop
.subdone:
    ; comptabilite reelle : intersections x24 (tri fusion + balayage),
    ; le cout prealable (aretes x scanlines) sous-estime les polygones
    ; denses en intersections (etoile 30000 points : 5,9 s mesurees).
    ; Depassement = erreur detail 3, sortie abandonnee (placeholder).
    mov rax,[rbp-88]
    imul rax,24
    add [rbx+CTX_RASTERCOST],rax
    cmp qword [rbx+CTX_RASTERCOST],250000000
    ja .limit
    mov rdx,rax
    shr rdx,4
    add rdx,1024
    call SvgBudgetCharge
    test eax,eax
    jz .done
    ; tri des intersections par x : fusion O(n log n) (l'ancien tri
    ; insertion etait quadratique : polygone 10000 points = 6 s,
    ; path stroke 50000 points > 15 s, worker bloque sans erreur)
    mov rcx,[rbp-88]
    call SvgSortInter
    ; balayage intervalles
    cmp qword [rbp-88],2
    jb .sweepdone
    xor r12d,r12d              ; i
    xor r13d,r13d              ; winding
    xor r14d,r14d              ; parite
.sweeploop:
    mov rax,[rbp-88]
    dec rax
    cmp r12,rax
    jae .sweepdone
    mov rax,r12
    shl rax,4
    add rax,[rbx+CTX_INTER]
    add r13,[rax+8]
    xor r14d,1
    cmp qword [rbx+CTX_RASTERULE],0
    jne .evenodd
    test r13,r13
    jz .sweepnext
    jmp .inside
.evenodd:
    test r14d,r14d
    jz .sweepnext
.inside:
    mov rax,r12
    shl rax,4
    add rax,[rbx+CTX_INTER]
    movsd xmm0,[rax]           ; xa
    mulsd xmm0,[svg_d4]
    subsd xmm0,[svg_d05]
    call SvgCeilInt
    mov r15,rax                ; sx0
    mov rax,r12
    shl rax,4
    add rax,[rbx+CTX_INTER]
    movsd xmm0,[rax+16]        ; xb
    mulsd xmm0,[svg_d4]
    subsd xmm0,[svg_d05]
    call SvgCeilInt            ; sx1 exclusif dans rax
    ; clip x echantillons
    mov rcx,[rbx+CTX_BBX0]
    shl rcx,2
    cmp r15,rcx
    jge .clip1
    mov r15,rcx
.clip1:
    mov rcx,[rbx+CTX_BBX1]
    shl rcx,2
    cmp rax,rcx
    jle .clip2
    mov rax,rcx
.clip2:
    cmp r15,rax
    jge .sweepnext
    ; ligne couverture
    mov rcx,[rbp-80]
    shr rcx,2
    imul rcx,[rbx+CTX_OUTW]
    add rcx,[rbx+CTX_COVER]
    ; rcx = debut ligne ; boucle sx r15..rax-1, sauver rax
    mov [rbp-96],rax
    cmp qword [rbx+CTX_RASTERBITS],0
    jne .sxbits
    ; increments par runs de pixels (4 echantillons/pixel/ligne)
    mov r8,r15
    shr r8,2                   ; px0
    mov rax,[rbp-96]
    dec rax
    shr rax,2
    mov r9,rax                 ; px1
    cmp r8,r9
    je .sxsingle
    mov eax,4
    mov edx,r15d
    and edx,3
    sub eax,edx
    add [rcx+r8],al
    inc r8
.sxmid:
    cmp r8,r9
    jae .sxlast
    add byte [rcx+r8],4
    inc r8
    jmp .sxmid
.sxlast:
    mov rax,[rbp-96]
    dec rax
    and eax,3
    inc eax
    add [rcx+r9],al
    jmp .sweepnext
.sxsingle:
    mov rax,[rbp-96]
    sub rax,r15
    add [rcx+r8],al
    jmp .sweepnext
.sxbits:
    mov r8,r15                 ; sx
.sxbitloop:
    cmp r8,[rbp-96]
    jae .sweepnext
    mov rax,[rbp-80]           ; sy
    and eax,3
    shl eax,2
    mov ecx,r8d
    and ecx,3
    add ecx,eax
    mov eax,1
    shl eax,cl                 ; bit echantillon
    mov r9d,eax
    mov rax,[rbp-80]
    shr rax,2
    imul rax,[rbx+CTX_OUTW]
    mov rcx,r8
    shr rcx,2
    add rax,rcx
    shl rax,1
    add rax,[rbx+CTX_BITSDST]
    or [rax],r9w
    inc r8
    jmp .sxbitloop
.sweepnext:
    inc r12
    jmp .sweeploop
.sweepdone:
    inc qword [rbp-80]
    jmp .syloop
.sydone:
    cmp qword [rbx+CTX_RASTERCOMP],0
    je .done                   ; construction masque : pas de composition
    ; composition
    movsd xmm0,[rbx+CTX_PAINTR]
    cvtsd2ss xmm0,xmm0
    movss [rbp-104],xmm0
    movsd xmm0,[rbx+CTX_PAINTG]
    cvtsd2ss xmm0,xmm0
    movss [rbp-108],xmm0
    movsd xmm0,[rbx+CTX_PAINTB]
    cvtsd2ss xmm0,xmm0
    movss [rbp-112],xmm0
    movsd xmm0,[rbx+CTX_PAINTA]
    mov eax,16
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1
    cvtsd2ss xmm0,xmm0
    movss [rbp-116],xmm0       ; a par unite couverture (solide)
    movsd xmm0,[rbx+CTX_PAINTA]
    cvtsd2ss xmm0,xmm0
    movss [rbp-120],xmm0       ; alpha peinture float (solide)
    mov r12,[rbx+CTX_BBY0]
.compy:
    cmp r12,[rbx+CTX_BBY1]
    jae .done
    ; t degrade en debut de ligne (centre pixel)
    cmp qword [rbx+CTX_PAINTMODE],0
    je .compy2
    cmp qword [rbx+CTX_GRADKIND],0
    jne .compy2
    mov rax,[rbx+CTX_BBX0]
    cvtsi2sd xmm0,eax
    addsd xmm0,[svg_d05]
    mulsd xmm0,[rbx+CTX_GRADA]
    mov rax,r12
    cvtsi2sd xmm1,eax
    addsd xmm1,[svg_d05]
    mulsd xmm1,[rbx+CTX_GRADB]
    addsd xmm0,xmm1
    addsd xmm0,[rbx+CTX_GRADC]
    movsd [rbp-128],xmm0       ; t courant
.compy2:
    mov r13,[rbx+CTX_BBX0]
.compx:
    cmp r13,[rbx+CTX_BBX1]
    jae .compynext
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,r13
    cmp qword [rbx+CTX_RASTERBITS],0
    jne .coverbits
    mov rcx,[rbx+CTX_COVER]
    movzx eax,byte [rcx+rax]
    jmp .coverhave
.coverbits:
    mov rcx,[rbx+CTX_SAMPLES]
    movzx eax,word [rcx+rax*2]
    cmp qword [rbx+CTX_USECLIPMASK],0
    je .coverpop
    mov rcx,[rbx+CTX_CLIPMASK]
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,r13
    movzx ecx,word [rcx+rax*2]
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,r13
    mov rdx,[rbx+CTX_SAMPLES]
    movzx eax,word [rdx+rax*2]
    and eax,ecx
.coverpop:
    cmp qword [rbx+CTX_PAINTMODE],0
    je .plainpop
    cmp qword [rbx+CTX_GRADKIND],2
    jne .plainpop
    call SvgPatternMask
.plainpop:
    popcnt eax,eax
.coverhave:
    mov [rbp-176],rax          ; couverture 0..16
    test eax,eax
    jz .compxnext
    cmp qword [rbx+CTX_PAINTMODE],0
    jne .gradpix
    cmp eax,16
    jne .compnormal
    movss xmm0,[rbp-120]
    comiss xmm0,[svg_f1]
    jne .compnormal
    ; couverture pleine opaque : ecrasement direct
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,r13
    shl rax,4
    add rax,[rbx+CTX_ACCUM]
    movss xmm0,[rbp-104]
    movss [rax],xmm0
    movss xmm0,[rbp-108]
    movss [rax+4],xmm0
    movss xmm0,[rbp-112]
    movss [rax+8],xmm0
    movss xmm0,[svg_f1]
    movss [rax+12],xmm0
    jmp .compxnext
.compnormal:
    mov eax,[rbp-176]
    cvtsi2ss xmm0,eax
    mulss xmm0,[rbp-116]       ; a
    movss xmm1,[svg_f1]
    subss xmm1,xmm0            ; 1-a
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,r13
    shl rax,4
    add rax,[rbx+CTX_ACCUM]    ; pixel float RGBA premult
    movss xmm2,[rbp-104]
    mulss xmm2,xmm0
    movss xmm3,[rax]
    mulss xmm3,xmm1
    addss xmm2,xmm3
    movss [rax],xmm2
    movss xmm2,[rbp-108]
    mulss xmm2,xmm0
    movss xmm3,[rax+4]
    mulss xmm3,xmm1
    addss xmm2,xmm3
    movss [rax+4],xmm2
    movss xmm2,[rbp-112]
    mulss xmm2,xmm0
    movss xmm3,[rax+8]
    mulss xmm3,xmm1
    addss xmm2,xmm3
    movss [rax+8],xmm2
    movss xmm3,[rax+12]
    mulss xmm3,xmm1
    addss xmm3,xmm0
    movss [rax+12],xmm3
    jmp .compxnext
.gradpix:
    ; t -> spread -> segment de stops -> RGBA droit interpole
    cmp qword [rbx+CTX_GRADKIND],2
    je .gradfirst
    cmp qword [rbx+CTX_GRADKIND],1
    jne .linear_t
    cvtsi2sd xmm0,r13d
    addsd xmm0,[svg_d05]
    cvtsi2sd xmm1,r12d
    addsd xmm1,[svg_d05]
    movapd xmm2,xmm0
    mulsd xmm2,[rbx+CTX_GRADX]
    movapd xmm3,xmm1
    mulsd xmm3,[rbx+CTX_GRADX+8]
    addsd xmm2,xmm3
    addsd xmm2,[rbx+CTX_GRADX+16]
    mulsd xmm0,[rbx+CTX_GRADY]
    mulsd xmm1,[rbx+CTX_GRADY+8]
    addsd xmm0,xmm1
    addsd xmm0,[rbx+CTX_GRADY+16]
    ; D=Q-F ; t=(D.F + sqrt((D.F)^2 + (1-F.F)*D.D))/(1-F.F)
    subsd xmm2,[rbx+CTX_GRADFX]
    subsd xmm0,[rbx+CTX_GRADFY]
    movapd xmm1,xmm2
    mulsd xmm1,[rbx+CTX_GRADFX]
    movapd xmm3,xmm0
    mulsd xmm3,[rbx+CTX_GRADFY]
    addsd xmm1,xmm3
    mulsd xmm2,xmm2
    mulsd xmm0,xmm0
    addsd xmm0,xmm2
    mulsd xmm0,[rbx+CTX_GRADFDEN]
    movapd xmm2,xmm1
    mulsd xmm2,xmm2
    addsd xmm0,xmm2
    sqrtsd xmm0,xmm0
    addsd xmm0,xmm1
    divsd xmm0,[rbx+CTX_GRADFDEN]
    jmp .spread_t
.linear_t:
    movsd xmm0,[rbp-128]
.spread_t:
    cmp qword [rbx+CTX_GRADSPREAD],1
    je .spreadreflect
    cmp qword [rbx+CTX_GRADSPREAD],2
    je .spreadrepeat
    call SvgClamp01
    jmp .thave
.spreadrepeat:
    movsd xmm1,xmm0
    movsd xmm2,[svg_absmask]
    andpd xmm1,xmm2
    movsd xmm2,[svg_d1e12]
    comisd xmm2,xmm1
    jb .thalf
    cvttsd2si rax,xmm0
    cvtsi2sd xmm1,rax
    comisd xmm1,xmm0
    jbe .repok
    dec rax
    cvtsi2sd xmm1,rax
.repok:
    subsd xmm0,xmm1
    jmp .thave
.spreadreflect:
    movsd xmm1,xmm0
    movsd xmm2,[svg_absmask]
    andpd xmm1,xmm2
    movsd xmm2,[svg_d1e12]
    comisd xmm2,xmm1
    jb .thalf
    mulsd xmm0,[svg_d05]
    cvttsd2si rax,xmm0
    cvtsi2sd xmm1,rax
    comisd xmm1,xmm0
    jbe .refok
    dec rax
    cvtsi2sd xmm1,rax
.refok:
    subsd xmm0,xmm1
    addsd xmm0,xmm0            ; t dans [0,2)
    movsd xmm1,[svg_d1]
    comisd xmm1,xmm0
    jae .thave
    movsd xmm1,[svg_d2]
    subsd xmm1,xmm0
    movsd xmm0,xmm1
    jmp .thave
.thalf:
    movsd xmm0,[svg_d05]
.thave:
    movsd [rbp-136],xmm0       ; t borne
    ; recherche segment : lo = dernier stop offset<=t
    mov rax,[rbx+CTX_STOPS]
    movsd xmm1,[rax]           ; premier offset
    comisd xmm1,xmm0
    ja .gradfirst
    mov rcx,[rbx+CTX_NSTOPS]
    dec rcx
    imul rcx,40
    add rcx,rax
    movsd xmm1,[rcx]
    comisd xmm0,xmm1
    jae .gradlast
    xor r8d,r8d                ; lo
    mov r9,[rbx+CTX_NSTOPS]
    dec r9                     ; hi
.gradsearch:
    lea rax,[r8+1]
    cmp rax,r9
    jae .gradseg
    lea rax,[r8+r9]
    shr rax,1                  ; mid
    mov rcx,rax
    imul rcx,40
    add rcx,[rbx+CTX_STOPS]
    movsd xmm1,[rcx]
    comisd xmm1,[rbp-136]
    ja .gradhi
    mov r8,rax
    jmp .gradsearch
.gradhi:
    mov r9,rax
    jmp .gradsearch
.gradseg:
    mov rax,r8
    imul rax,40
    add rax,[rbx+CTX_STOPS]    ; stop i
    movsd xmm0,[rbp-136]
    subsd xmm0,[rax]
    movsd xmm1,[rax+40]
    subsd xmm1,[rax]
    divsd xmm0,xmm1
    movsd [rbp-184],xmm0       ; f
    xor ecx,ecx
.gradchan:
    cmp rcx,4
    jae .gradcomp
    movsd xmm0,[rax+8+rcx*8]
    movsd xmm1,[rax+48+rcx*8]
    subsd xmm1,xmm0
    mulsd xmm1,[rbp-184]
    addsd xmm0,xmm1
    cvtsd2ss xmm0,xmm0
    lea rdx,[rbp-144]
    movss [rdx+rcx*4],xmm0
    inc rcx
    jmp .gradchan
.gradfirst:
    mov rax,[rbx+CTX_STOPS]
    jmp .gradcopy
.gradlast:
    mov rax,[rbx+CTX_NSTOPS]
    dec rax
    imul rax,40
    add rax,[rbx+CTX_STOPS]
.gradcopy:
    xor ecx,ecx
.gradcopyloop:
    cmp rcx,4
    jae .gradcomp
    movsd xmm0,[rax+8+rcx*8]
    cvtsd2ss xmm0,xmm0
    lea rdx,[rbp-144]
    movss [rdx+rcx*4],xmm0
    inc rcx
    jmp .gradcopyloop
.gradcomp:
    ; a = couverture/16 * stopA * PAINTA (facteur opacite)
    movss xmm0,[rbp-132]       ; stopA float (rbp-144+12)
    cvtss2sd xmm0,xmm0
    mulsd xmm0,[rbx+CTX_PAINTA]
    mov eax,16
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1
    cvtsd2ss xmm0,xmm0
    mov eax,[rbp-176]
    cvtsi2ss xmm1,eax
    mulss xmm0,xmm1            ; a
    movss xmm1,[svg_f1]
    subss xmm1,xmm0
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,r13
    shl rax,4
    add rax,[rbx+CTX_ACCUM]
    xor ecx,ecx
.gradcomploop:
    cmp rcx,3
    jae .gradcompa
    lea rdx,[rbp-144]
    movss xmm2,[rdx+rcx*4]
    mulss xmm2,xmm0
    movss xmm3,[rax+rcx*4]
    mulss xmm3,xmm1
    addss xmm2,xmm3
    movss [rax+rcx*4],xmm2
    inc rcx
    jmp .gradcomploop
.gradcompa:
    movss xmm3,[rax+12]
    mulss xmm3,xmm1
    addss xmm3,xmm0
    movss [rax+12],xmm3
.compxnext:
    cmp qword [rbx+CTX_PAINTMODE],0
    je .compxadv
    cmp qword [rbx+CTX_GRADKIND],0
    jne .compxadv
    movsd xmm0,[rbp-128]
    addsd xmm0,[rbx+CTX_GRADA]
    movsd [rbp-128],xmm0
.compxadv:
    inc r13
    jmp .compx
.compynext:
    inc r12
    jmp .compy
.limit:
    xor eax,eax
    mov edx,3
    call SvgSetErr
.done:
    add rsp,256
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgNormalize : xmm0,xmm1 -> normalise, eax 1 ok / 0 longueur nulle
SvgNormalize:
    movsd xmm2,xmm0
    mulsd xmm2,xmm2
    movsd xmm3,xmm1
    mulsd xmm3,xmm3
    addsd xmm2,xmm3
    sqrtsd xmm2,xmm2
    movsd xmm3,[svg_d1e_9]
    comisd xmm3,xmm2
    jae .zero
    divsd xmm0,xmm2
    divsd xmm1,xmm2
    mov eax,1
    ret
.zero:
    xor eax,eax
    ret

; SvgStrokeJoin : xmm0/1=p, xmm2/3=n_in, xmm4/5=n_out, xmm6=side (+-1)
; Ajoute les points de jointure a Q selon linejoin/miterlimit.
SvgStrokeJoin:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,128
    movsd [rbp-48],xmm0
    movsd [rbp-56],xmm1
    movsd [rbp-64],xmm2
    movsd [rbp-72],xmm3
    movsd [rbp-80],xmm4
    movsd [rbp-88],xmm5
    movsd [rbp-96],xmm6
    call SvgStatePtr
    mov rax,[rax+ST_JOIN]
    cmp rax,1
    je .round
    cmp rax,2
    je .bevel
    ; miter : m = p + side*h*(n_in+n_out)/(1+dot)
    movsd xmm0,[rbp-64]
    mulsd xmm0,[rbp-80]
    movsd xmm1,[rbp-72]
    mulsd xmm1,[rbp-88]
    addsd xmm0,xmm1            ; dot
    movsd xmm1,[svg_d1]
    addsd xmm1,xmm0            ; denom
    movsd xmm2,[svg_d1e_9]
    comisd xmm2,xmm1
    jae .bevel
    movsd [rbp-104],xmm1
    movsd xmm0,[rbp-64]
    addsd xmm0,[rbp-80]
    mulsd xmm0,[rbx+CTX_SH]
    mulsd xmm0,[rbp-96]
    divsd xmm0,[rbp-104]
    movsd [rbp-112],xmm0       ; mx-p
    movsd xmm0,[rbp-72]
    addsd xmm0,[rbp-88]
    mulsd xmm0,[rbx+CTX_SH]
    mulsd xmm0,[rbp-96]
    divsd xmm0,[rbp-104]
    movsd [rbp-120],xmm0       ; my-p
    ; ratio = |m-p|/h
    movsd xmm0,[rbp-112]
    mulsd xmm0,xmm0
    movsd xmm1,[rbp-120]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    divsd xmm0,[rbx+CTX_SH]
    movsd [rbp-128],xmm0
    call SvgStatePtr
    movsd xmm1,[rax+ST_MITER]
    movsd xmm0,[rbp-128]
    comisd xmm1,xmm0
    jb .bevel                  ; ratio > limite
    movsd xmm0,[rbp-48]
    addsd xmm0,[rbp-112]
    movsd xmm1,[rbp-56]
    addsd xmm1,[rbp-120]
    call SvgPtAdd2
    jmp .done
.bevel:
    movsd xmm0,[rbp-64]
    mulsd xmm0,[rbx+CTX_SH]
    mulsd xmm0,[rbp-96]
    addsd xmm0,[rbp-48]
    movsd xmm1,[rbp-72]
    mulsd xmm1,[rbx+CTX_SH]
    mulsd xmm1,[rbp-96]
    addsd xmm1,[rbp-56]
    call SvgPtAdd2
    movsd xmm0,[rbp-80]
    mulsd xmm0,[rbx+CTX_SH]
    mulsd xmm0,[rbp-96]
    addsd xmm0,[rbp-48]
    movsd xmm1,[rbp-88]
    mulsd xmm1,[rbx+CTX_SH]
    mulsd xmm1,[rbp-96]
    addsd xmm1,[rbp-56]
    call SvgPtAdd2
    jmp .done
.round:
    ; a, puis slerp des normales, puis b
    movsd xmm0,[rbp-64]
    mulsd xmm0,[rbx+CTX_SH]
    mulsd xmm0,[rbp-96]
    addsd xmm0,[rbp-48]
    movsd xmm1,[rbp-72]
    mulsd xmm1,[rbx+CTX_SH]
    mulsd xmm1,[rbp-96]
    addsd xmm1,[rbp-56]
    call SvgPtAdd2
    movsd xmm0,[rbp-64]
    mulsd xmm0,[rbp-80]
    movsd xmm1,[rbp-72]
    mulsd xmm1,[rbp-88]
    addsd xmm0,xmm1            ; dot
    movsd [rbp-104],xmm0
    mov r12d,24                ; pas selon dot
    movsd xmm1,[svg_d05]
    comisd xmm0,xmm1
    jb .steps2
    mov r12d,8
    jmp .stepsdone
.steps2:
    xorpd xmm1,xmm1
    comisd xmm0,xmm1
    jb .stepsdone
    mov r12d,16
.stepsdone:
    mov r13d,1
.rloop:
    cmp r13,r12
    jae .rdone
    cvtsi2sd xmm0,r13d
    cvtsi2sd xmm1,r12d
    divsd xmm0,xmm1            ; t
    movsd [rbp-112],xmm0
    movsd xmm1,[svg_d1]
    subsd xmm1,xmm0            ; 1-t
    movsd xmm2,[rbp-64]
    mulsd xmm2,xmm1
    movsd xmm3,[rbp-80]
    mulsd xmm3,xmm0
    addsd xmm2,xmm3            ; nx lerp
    movsd xmm3,[rbp-72]
    mulsd xmm3,xmm1
    movsd xmm4,[rbp-88]
    mulsd xmm4,xmm0
    addsd xmm3,xmm4            ; ny lerp
    movsd xmm0,xmm2
    movsd xmm1,xmm3
    call SvgNormalize
    test eax,eax
    jz .rnext
    mulsd xmm0,[rbx+CTX_SH]
    mulsd xmm0,[rbp-96]
    addsd xmm0,[rbp-48]
    mulsd xmm1,[rbx+CTX_SH]
    mulsd xmm1,[rbp-96]
    addsd xmm1,[rbp-56]
    call SvgPtAdd2
.rnext:
    inc r13
    jmp .rloop
.rdone:
    movsd xmm0,[rbp-80]
    mulsd xmm0,[rbx+CTX_SH]
    mulsd xmm0,[rbp-96]
    addsd xmm0,[rbp-48]
    movsd xmm1,[rbp-88]
    mulsd xmm1,[rbx+CTX_SH]
    mulsd xmm1,[rbp-96]
    addsd xmm1,[rbp-56]
    call SvgPtAdd2
.done:
    add rsp,128
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgStrokeCap : xmm0/1=p, xmm2/3=vecteur de depart (unitaire, cote
; deja applique), xmm4/5=direction exterieure unitaire.
; Ajoute les points intermediaires du cap (butt: rien).
SvgStrokeCap:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,128
    movsd [rbp-48],xmm0
    movsd [rbp-56],xmm1
    movsd [rbp-64],xmm2
    movsd [rbp-72],xmm3
    movsd [rbp-80],xmm4
    movsd [rbp-88],xmm5
    call SvgStatePtr
    mov rax,[rax+ST_CAP]
    cmp rax,2
    je .square
    cmp rax,1
    je .round
    jmp .done
.square:
    movsd xmm0,[rbp-80]
    addsd xmm0,[rbp-64]
    mulsd xmm0,[rbx+CTX_SH]
    addsd xmm0,[rbp-48]
    movsd xmm1,[rbp-88]
    addsd xmm1,[rbp-72]
    mulsd xmm1,[rbx+CTX_SH]
    addsd xmm1,[rbp-56]
    call SvgPtAdd2
    movsd xmm0,[rbp-80]
    subsd xmm0,[rbp-64]
    mulsd xmm0,[rbx+CTX_SH]
    addsd xmm0,[rbp-48]
    movsd xmm1,[rbp-88]
    subsd xmm1,[rbp-72]
    mulsd xmm1,[rbx+CTX_SH]
    addsd xmm1,[rbp-56]
    call SvgPtAdd2
    jmp .done
.round:
    mov r12d,24
    mov r13d,1
.rloop:
    cmp r13,r12
    jae .done
    cvtsi2sd xmm0,r13d
    cvtsi2sd xmm1,r12d
    divsd xmm0,xmm1
    mulsd xmm0,[svg_dpi]       ; t*pi
    call SvgSinCosRad          ; xmm0 sin, xmm1 cos
    movsd [rbp-96],xmm0
    movsd [rbp-104],xmm1
    ; dir = cos*depart + sin*exterieur
    movsd xmm0,[rbp-64]
    mulsd xmm0,[rbp-104]
    movsd xmm2,[rbp-80]
    mulsd xmm2,[rbp-96]
    addsd xmm0,xmm2
    mulsd xmm0,[rbx+CTX_SH]
    addsd xmm0,[rbp-48]
    movsd xmm1,[rbp-72]
    mulsd xmm1,[rbp-104]
    movsd xmm2,[rbp-88]
    mulsd xmm2,[rbp-96]
    addsd xmm1,xmm2
    mulsd xmm1,[rbx+CTX_SH]
    addsd xmm1,[rbp-56]
    call SvgPtAdd2
    inc r13
    jmp .rloop
.done:
    add rsp,128
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgStrokeChain : TMPI[1]=side (+1/-1), TMPI[2]=reverse, TMPI[3]=closed,
; TMPI[4]=start, TMPI[5]=count. Ajoute la chaine decalee au sous-chemin Q
; courant. En reverse, side=+1 donne le cote oppose (normales inversees).
SvgStrokeChain:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,192
    ; locaux : -48 px -56 py -64 uinx -72 uiny -80 uoutx -88 uouty
    ; -96 hasin -104 hasout -112 k
    mov qword [rbp-112],0
.kloop:
    mov rax,[rbp-112]
    cmp rax,[rbx+CTX_TMPI+40]  ; count
    jae .done
    ; index du point courant dans P
    call SvgChainIndex         ; rax = index (k dans [rbp-112])
    mov r12,rax
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd xmm0,[rax]
    movsd [rbp-48],xmm0
    movsd xmm0,[rax+8]
    movsd [rbp-56],xmm0
    mov qword [rbp-96],0
    mov qword [rbp-104],0
    ; segment entrant
    cmp qword [rbx+CTX_TMPI+24],0
    jne .hasin
    cmp qword [rbp-112],0
    je .outseg
.hasin:
    mov rax,[rbp-112]
    dec rax
    mov [rbp-120],rax
    call SvgChainIndexK        ; index pour k=[rbp-120] (mod count si ferme)
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd xmm0,[rbp-48]
    subsd xmm0,[rax]
    movsd xmm1,[rbp-56]
    subsd xmm1,[rax+8]
    call SvgNormalize
    test eax,eax
    jz .outseg
    movsd [rbp-64],xmm0
    movsd [rbp-72],xmm1
    mov qword [rbp-96],1
.outseg:
    cmp qword [rbx+CTX_TMPI+24],0
    jne .hasout
    mov rax,[rbp-112]
    inc rax
    cmp rax,[rbx+CTX_TMPI+40]
    jae .join
.hasout:
    mov rax,[rbp-112]
    inc rax
    mov [rbp-120],rax
    call SvgChainIndexK
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd xmm0,[rax]
    subsd xmm0,[rbp-48]
    movsd xmm1,[rax+8]
    subsd xmm1,[rbp-56]
    call SvgNormalize
    test eax,eax
    jz .join
    movsd [rbp-80],xmm0
    movsd [rbp-88],xmm1
    mov qword [rbp-104],1
.join:
    cmp qword [rbp-96],0
    je .endpoint_out
    cmp qword [rbp-104],0
    je .endpoint_in
    ; jointure : normales n=(-uy,ux)
    movsd xmm0,[rbp-48]
    movsd xmm1,[rbp-56]
    xorpd xmm2,xmm2
    subsd xmm2,[rbp-72]
    movsd xmm3,[rbp-64]
    xorpd xmm4,xmm4
    subsd xmm4,[rbp-88]
    movsd xmm5,[rbp-80]
    mov rax,[rbx+CTX_TMPI+8]
    cvtsi2sd xmm6,eax
    call SvgStrokeJoin
    jmp .knext
.endpoint_out:
    cmp qword [rbp-104],0
    je .knext                  ; segment degenere
    xorpd xmm0,xmm0
    subsd xmm0,[rbp-88]        ; nx
    movsd xmm1,[rbp-80]        ; ny
    jmp .endpoint
.endpoint_in:
    xorpd xmm0,xmm0
    subsd xmm0,[rbp-72]
    movsd xmm1,[rbp-64]
.endpoint:
    mov rax,[rbx+CTX_TMPI+8]
    cvtsi2sd xmm2,eax
    mulsd xmm0,[rbx+CTX_SH]
    mulsd xmm0,xmm2
    addsd xmm0,[rbp-48]
    mulsd xmm1,[rbx+CTX_SH]
    mulsd xmm1,xmm2
    addsd xmm1,[rbp-56]
    call SvgPtAdd2
.knext:
    inc qword [rbp-112]
    jmp .kloop
.done:
    add rsp,192
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgChainIndex : k=[rbp-112] du cadre appelant (SvgStrokeChain) ->
; rax index P. ATTENTION : lit le cadre de l'appelant via [rbp] chaine :
; ici rbp est celui de SvgChainIndex apres push, donc [rbp+16]... on
; passe plutot k dans rax par SvgChainIndexK ; ce point d'entree copie.
SvgChainIndex:
    mov rax,[rbp-112]          ; faux si appele ailleurs : voir ci-dessous
    jmp SvgChainIndexK2
; SvgChainIndexK : k=[rbp-120] du cadre SvgStrokeChain. Meme remarque :
; ces deux entrees ne sont appelees que depuis SvgStrokeChain, ou rbp
; n'a pas ete modifie (pas de push ici), donc [rbp-...] est correct.
SvgChainIndexK:
    mov rax,[rbp-120]
SvgChainIndexK2:
    ; rax=k (peut etre -1 ou count si ferme) -> index P
    cmp qword [rbx+CTX_TMPI+24],0
    je .nowrap
    ; modulo count
    cmp rax,0
    jge .mod1
    add rax,[rbx+CTX_TMPI+40]
.mod1:
    cmp rax,[rbx+CTX_TMPI+40]
    jb .nowrap
    sub rax,[rbx+CTX_TMPI+40]
.nowrap:
    cmp qword [rbx+CTX_TMPI+16],0
    jne .reverse
    add rax,[rbx+CTX_TMPI+32]
    ret
.reverse:
    mov rcx,[rbx+CTX_TMPI+40]
    dec rcx
    sub rcx,rax
    lea rax,[rcx]
    add rax,[rbx+CTX_TMPI+32]
    ret

; SvgStrokeOutline : P/sub -> Q/sub2 contour du stroke (coord. utilisateur)
SvgStrokeOutline:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,128
    mov qword [rbx+CTX_NPTS2],0
    mov qword [rbx+CTX_NSUB2],0
    call SvgStatePtr
    movsd xmm0,[rax+ST_SW]
    mulsd xmm0,[svg_d05]
    movsd [rbx+CTX_SH],xmm0
    xor r12d,r12d              ; sous-chemin
.subloop:
    cmp r12,[rbx+CTX_NSUB]
    jae .done
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    mov rax,r12
    shl rax,4
    add rax,[rbx+CTX_SUB]
    mov r13d,[rax]             ; start
    mov r14d,[rax+4]           ; count
    mov r15d,[rax+8]           ; closed
    test r14d,r14d
    jz .subnext
    cmp r14d,1
    je .single
    ; ferme et dernier == premier : retirer le doublon
    test r15d,r15d
    jz .build
    lea rax,[r13+r14-1]
    shl rax,4
    add rax,[rbx+CTX_PTS]
    mov rcx,r13
    shl rcx,4
    add rcx,[rbx+CTX_PTS]
    movsd xmm0,[rax]
    comisd xmm0,[rcx]
    jne .build
    movsd xmm0,[rax+8]
    comisd xmm0,[rcx+8]
    jne .build
    dec r14d
    cmp r14d,1
    je .single
.build:
    mov [rbx+CTX_TMPI+32],r13
    mov [rbx+CTX_TMPI+40],r14
    test r15d,r15d
    jnz .closed
    ; ouvert : chaine gauche, cap fin, chaine droite inverse, cap debut
    call SvgSubStart2
    mov qword [rbx+CTX_TMPI+8],1
    mov qword [rbx+CTX_TMPI+16],0
    mov qword [rbx+CTX_TMPI+24],0
    call SvgStrokeChain
    ; cap fin : p=dernier, u=direction dernier segment, n=(-uy,ux)
    lea rax,[r13+r14-1]
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd xmm0,[rax]
    movsd [rbp-48],xmm0
    movsd xmm0,[rax+8]
    movsd [rbp-56],xmm0
    lea rax,[r13+r14-2]
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd xmm0,[rbp-48]
    subsd xmm0,[rax]
    movsd xmm1,[rbp-56]
    subsd xmm1,[rax+8]
    call SvgNormalize
    test eax,eax
    jz .nocapend
    movsd [rbp-64],xmm0        ; ux
    movsd [rbp-72],xmm1        ; uy
    movsd xmm0,[rbp-48]
    movsd xmm1,[rbp-56]
    xorpd xmm2,xmm2
    subsd xmm2,[rbp-72]        ; nx
    movsd xmm3,[rbp-64]        ; ny
    movsd xmm4,[rbp-64]
    movsd xmm5,[rbp-72]
    call SvgStrokeCap
.nocapend:
    mov qword [rbx+CTX_TMPI+8],1
    mov qword [rbx+CTX_TMPI+16],1
    mov qword [rbx+CTX_TMPI+24],0
    call SvgStrokeChain
    ; cap debut : p=premier, exterieur = -direction premier segment,
    ; vecteur depart = -n (on arrive du cote droit)
    mov rax,r13
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd xmm0,[rax]
    movsd [rbp-48],xmm0
    movsd xmm0,[rax+8]
    movsd [rbp-56],xmm0
    lea rax,[r13+1]
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd xmm0,[rax]
    subsd xmm0,[rbp-48]
    movsd xmm1,[rax+8]
    subsd xmm1,[rbp-56]
    call SvgNormalize
    test eax,eax
    jz .nocapstart
    movsd [rbp-64],xmm0
    movsd [rbp-72],xmm1
    movsd xmm0,[rbp-48]
    movsd xmm1,[rbp-56]
    movsd xmm2,[rbp-72]        ; -nx = uy
    xorpd xmm3,xmm3
    subsd xmm3,[rbp-64]        ; -ny = -ux
    xorpd xmm4,xmm4
    subsd xmm4,[rbp-64]        ; exterieur -ux
    xorpd xmm5,xmm5
    subsd xmm5,[rbp-72]
    call SvgStrokeCap
.nocapstart:
    call SvgSubClose2
    jmp .subnext
.closed:
    call SvgSubStart2
    mov qword [rbx+CTX_TMPI+8],1
    mov qword [rbx+CTX_TMPI+16],0
    mov qword [rbx+CTX_TMPI+24],1
    call SvgStrokeChain
    call SvgSubClose2
    call SvgSubStart2
    mov qword [rbx+CTX_TMPI+8],-1
    mov qword [rbx+CTX_TMPI+16],0
    mov qword [rbx+CTX_TMPI+24],1
    call SvgStrokeChain
    call SvgSubClose2
    jmp .subnext
.single:
    ; point isole : cap round = disque, square = carre, butt = rien
    call SvgStatePtr
    mov rax,[rax+ST_CAP]
    test rax,rax
    jz .subnext
    mov rcx,r13
    shl rcx,4
    add rcx,[rbx+CTX_PTS]
    movsd xmm0,[rcx]
    movsd [rbp-48],xmm0
    movsd xmm0,[rcx+8]
    movsd [rbp-56],xmm0
    call SvgSubStart2
    call SvgStatePtr
    cmp qword [rax+ST_CAP],2
    je .singlesquare
    ; disque 24 segments
    xor r14d,r14d
.diskloop:
    cmp r14d,24
    jae .diskdone
    cvtsi2sd xmm0,r14d
    mov eax,24
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1
    mulsd xmm0,[svg_d2pi]
    call SvgSinCosRad
    mulsd xmm1,[rbx+CTX_SH]
    addsd xmm1,[rbp-48]
    mulsd xmm0,[rbx+CTX_SH]
    addsd xmm0,[rbp-56]
    movsd xmm2,xmm0
    movsd xmm0,xmm1
    movsd xmm1,xmm2
    call SvgPtAdd2
    inc r14d
    jmp .diskloop
.diskdone:
    call SvgSubClose2
    jmp .subnext
.singlesquare:
    movsd xmm0,[rbp-48]
    subsd xmm0,[rbx+CTX_SH]
    movsd xmm1,[rbp-56]
    subsd xmm1,[rbx+CTX_SH]
    call SvgPtAdd2
    movsd xmm0,[rbp-48]
    addsd xmm0,[rbx+CTX_SH]
    movsd xmm1,[rbp-56]
    subsd xmm1,[rbx+CTX_SH]
    call SvgPtAdd2
    movsd xmm0,[rbp-48]
    addsd xmm0,[rbx+CTX_SH]
    movsd xmm1,[rbp-56]
    addsd xmm1,[rbx+CTX_SH]
    call SvgPtAdd2
    movsd xmm0,[rbp-48]
    subsd xmm0,[rbx+CTX_SH]
    movsd xmm1,[rbp-56]
    addsd xmm1,[rbx+CTX_SH]
    call SvgPtAdd2
    call SvgSubClose2
.subnext:
    inc r12
    jmp .subloop
.done:
    add rsp,128
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgSegCount : xmm0=rayon utilisateur -> eax segments ellipse (16..256)
SvgSegCount:
    mulsd xmm0,[rbx+CTX_SCALEAPP]
    mulsd xmm0,[svg_d2pi]
    mov eax,6
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1
    call SvgCeilInt
    cmp rax,16
    jge .a
    mov eax,16
    ret
.a:
    cmp rax,256
    jle .b
    mov eax,256
    ret
.b:
    ret

; SvgEllipseArc : xmm0=cx xmm1=cy xmm2=rx xmm3=ry xmm4=deg debut
; xmm5=deg fin, eax=segments, edx=inclure premier point,
; TMPI[6]=exclure dernier point. Ajoute a P.
SvgEllipseArc:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,96
    movsd [rbp-48],xmm0
    movsd [rbp-56],xmm1
    movsd [rbp-64],xmm2
    movsd [rbp-72],xmm3
    movsd [rbp-80],xmm4
    movsd [rbp-88],xmm5
    mov r12,rax                ; segments
    xor r13d,r13d
    test edx,edx
    jnz .loop
    mov r13d,1
.loop:
    mov rax,r12
    cmp qword [rbx+CTX_TMPI+48],0
    je .lim
    dec rax
.lim:
    cmp r13,rax
    ja .done
    cvtsi2sd xmm0,r13d
    cvtsi2sd xmm1,r12d
    divsd xmm0,xmm1
    movsd xmm1,[rbp-88]
    subsd xmm1,[rbp-80]
    mulsd xmm0,xmm1
    addsd xmm0,[rbp-80]        ; angle deg
    call SvgSinCosDeg          ; sin, cos
    mulsd xmm1,[rbp-64]
    addsd xmm1,[rbp-48]        ; x
    mulsd xmm0,[rbp-72]
    addsd xmm0,[rbp-56]        ; y
    movsd xmm2,xmm0
    movsd xmm0,xmm1
    movsd xmm1,xmm2
    call SvgPtAdd
    inc r13
    jmp .loop
.done:
    add rsp,96
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgPaintFill / SvgPaintStroke / SvgPaintShape
; ---- definitions referencees (gradient/clip/filter) ----
; SvgFindId : rcx=id ptr, rdx=len -> rax offset balise ou -1
SvgFindId:
    xor r8d,r8d
.loop:
    cmp r8,[rbx+CTX_NIDS]
    jae .notfound
    mov rax,r8
    shl rax,5
    add rax,[rbx+CTX_IDS]
    cmp rdx,[rax+8]
    jne .next
    xor r9d,r9d
.cmp:
    cmp r9,rdx
    jae .found
    mov r10,[rax]
    movzx r10d,byte [r10+r9]
    cmp r10b,[rcx+r9]
    jne .next
    inc r9
    jmp .cmp
.next:
    inc r8
    jmp .loop
.found:
    mov rax,r8
    shl rax,5
    add rax,[rbx+CTX_IDS]
    mov rax,[rax+16]
    ret
.notfound:
    mov rax,-1
    ret

; SvgSlotNumber : eax=slot (CURSLOTS), xmm0=defaut ->
; xmm0 valeur, eax 1 present/parse, edx 1 si %
SvgSlotNumber:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,32
    movsd [rbp-48],xmm0
    call SvgSlotVal
    test rax,rax
    jz .absent
    mov [rbx+CTX_VPTR],rax
    lea rax,[rax+rdx]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseLength
    test eax,eax
    jz .absent
    movsd xmm0,[rbx+CTX_NUM]
    mov rdx,[rbx+CTX_LENPCT]
    mov eax,1
    jmp .out
.absent:
    movsd xmm0,[rbp-48]
    xor eax,eax
    xor edx,edx
.out:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgSlotStrEq : eax=slot, r8=cstr -> eax 1 si valeur trim == cstr (CI)
SvgSlotStrEq:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov r12,r8
    call SvgSlotVal
    test rax,rax
    jz .no
    mov rcx,rax
    call SvgTrim
    mov r8,r12
    call SvgStrEqCI
    jmp .out
.no:
    xor eax,eax
.out:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgParseDefTag : rax=offset balise -> eax 0 ok / 2 erreur.
; CURSLOTS=DEFSOTS (effaces), POS apres la balise. Appelant sauve
; POS/CURSLOTS et restaure apres usage de la definition.
SvgParseDefTag:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov [rbx+CTX_POS],rax
    mov rax,[rbx+CTX_DEFSOTS]
    mov [rbx+CTX_CURSLOTS],rax
    mov rcx,rax
    call SvgClearSlots
    call SvgParseTag
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgCollectStops : POS apres <linearGradient...> (eax=selfclose) ->
; eax nombre de stops collectes dans CTX_STOPS (offset,r,g,b,a doubles,
; offset borne 0..1 monotone), -1 si limite (erreur posee).
; Consomme jusqu'a la balise fermante du gradient.
SvgCollectStops:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,192
    ; -48 profondeur -56 nstops -64 offset prec -72..-96 rgba stop
    ; -104 stop-opacity -112 style ptr -120 style len -128 curseur
    ; -136 fin style -144 nom ptr -152 nom len -160 val ptr -168 val len
    test eax,eax
    jnz .empty
    mov qword [rbp-48],1
    mov qword [rbp-56],0
    xorpd xmm0,xmm0
    movsd [rbp-64],xmm0
.loop:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .err
    mov edx,1024
    call SvgBudgetCharge
    test eax,eax
    jz .err
    call SvgFindNextTag
    test eax,eax
    jz .done
    mov rax,[rbx+CTX_DEFSOTS]
    mov [rbx+CTX_CURSLOTS],rax
    mov rcx,rax
    call SvgClearSlots
    call SvgParseTag
    cmp eax,1
    je .loop
    cmp eax,2
    je .err
    cmp qword [rbx+CTX_ENDTAG],0
    jne .endtag
    cmp qword [rbp-48],1
    jne .depth
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_stop]
    call SvgStrEqCI
    test eax,eax
    jnz .stop
.depth:
    cmp qword [rbx+CTX_SELFCLOSE],0
    jne .loop
    inc qword [rbp-48]
    cmp qword [rbp-48],512
    ja .limit
    jmp .loop
.endtag:
    dec qword [rbp-48]
    jnz .loop
    jmp .done
.stop:
    cmp qword [rbp-56],256
    jae .limit
    ; defauts : noir opaque, offset 0
    xor eax,eax
    mov [rbp-72],rax
    mov [rbp-80],rax
    mov [rbp-88],rax
    mov rax,[svg_d1]
    mov [rbp-96],rax
    mov [rbp-104],rax
    ; offset
    mov eax,SL_OFFSET
    xorpd xmm0,xmm0
    call SvgSlotNumber
    test edx,edx
    jz .offok
    divsd xmm0,[svg_d100]
.offok:
    call SvgClamp01
    movsd xmm1,[rbp-64]
    maxsd xmm0,xmm1
    movsd [rbp-64],xmm0
    movsd [rbp-168],xmm0       ; offset retenu (reutilise plus bas? non)
    ; stop-color attribut
    mov eax,SL_STOPCOLOR
    call SvgSlotVal
    test rax,rax
    jz .stopop
    mov rcx,rax
    call SvgStopColor
.stopop:
    mov eax,SL_STOPOP
    movsd xmm0,[svg_d1]
    call SvgSlotNumber
    test eax,eax
    jz .style
    test edx,edx
    jz .sopok
    divsd xmm0,[svg_d100]
.sopok:
    call SvgClamp01
    movsd [rbp-104],xmm0
.style:
    mov eax,SL_STYLE
    call SvgSlotVal
    test rax,rax
    jz .store
    mov [rbp-112],rax
    mov [rbp-120],rdx
    mov [rbp-128],rax
    lea rax,[rax+rdx]
    mov [rbp-136],rax
.declloop:
    mov rax,[rbp-128]
    cmp rax,[rbp-136]
    jae .store
    movzx eax,byte [rax]
    cmp eax,' '
    je .decladv
    cmp eax,9
    je .decladv
    cmp eax,10
    je .decladv
    cmp eax,13
    je .decladv
    cmp eax,';'
    je .decladv
    jmp .declname
.decladv:
    inc qword [rbp-128]
    jmp .declloop
.declname:
    mov rax,[rbp-128]
    mov [rbp-144],rax
.nameloop:
    mov rax,[rbp-128]
    cmp rax,[rbp-136]
    jae .store
    movzx eax,byte [rax]
    cmp eax,':'
    je .namefound
    cmp eax,';'
    je .declloop
    inc qword [rbp-128]
    jmp .nameloop
.namefound:
    mov rax,[rbp-128]
    sub rax,[rbp-144]
    mov [rbp-152],rax
    inc qword [rbp-128]
    mov rax,[rbp-128]
    mov [rbp-160],rax
    xor ecx,ecx
.valloop:
    mov rax,[rbp-128]
    cmp rax,[rbp-136]
    jae .valdone
    movzx eax,byte [rax]
    cmp eax,'('
    je .vopen
    cmp eax,')'
    je .vclose
    cmp eax,';'
    jne .vadv
    test ecx,ecx
    jz .valdone
    jmp .vadv
.vopen:
    inc ecx
    jmp .vadv
.vclose:
    test ecx,ecx
    jz .vadv
    dec ecx
.vadv:
    inc qword [rbp-128]
    jmp .valloop
.valdone:
    mov rax,[rbp-128]
    sub rax,[rbp-160]
    mov [rbp-176],rax          ; val len
    mov rcx,[rbp-144]
    mov rdx,[rbp-152]
    call SvgTrim
    mov [rbp-144],rcx
    mov [rbp-152],rdx
    mov rcx,[rbp-160]
    mov rdx,[rbp-176]
    call SvgTrim
    mov [rbp-160],rcx
    mov [rbp-176],rdx
    mov rcx,[rbp-144]
    mov rdx,[rbp-152]
    lea r8,[svg_s_stopcolor]
    call SvgStrEqCI
    test eax,eax
    jnz .stylecolor
    mov rcx,[rbp-144]
    mov rdx,[rbp-152]
    lea r8,[svg_s_stopop]
    call SvgStrEqCI
    test eax,eax
    jnz .styleop
    jmp .declloop
.stylecolor:
    mov rcx,[rbp-160]
    mov rdx,[rbp-176]
    call SvgStopColor
    jmp .declloop
.styleop:
    mov rax,[rbp-160]
    mov [rbx+CTX_VPTR],rax
    add rax,[rbp-176]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseNumber
    test eax,eax
    jz .declloop
    movsd xmm0,[rbx+CTX_NUM]
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .styleopok
    cmp byte [rax],'%'
    jne .styleopok
    divsd xmm0,[svg_d100]
.styleopok:
    call SvgClamp01
    movsd [rbp-104],xmm0
    jmp .declloop
.store:
    mov rax,[rbp-56]
    imul rax,40
    add rax,[rbx+CTX_STOPS]
    mov rcx,[rbp-168]
    mov [rax],rcx              ; offset
    mov rcx,[rbp-72]
    mov [rax+8],rcx
    mov rcx,[rbp-80]
    mov [rax+16],rcx
    mov rcx,[rbp-88]
    mov [rax+24],rcx
    movsd xmm0,[rbp-96]
    mulsd xmm0,[rbp-104]
    movsd [rax+32],xmm0
    inc qword [rbp-56]
    jmp .depth
.done:
    mov rax,[rbp-56]
    jmp .out
.empty:
    xor eax,eax
    jmp .out
.limit:
    xor eax,eax
    mov edx,3
    call SvgSetErr
.err:
    mov rax,-1
.out:
    add rsp,192
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgStopColor : rcx=ptr, rdx=len ; ecrit rgba dans le cadre de
; SvgCollectStops ([rbp-72..-96] de l'appelant : rbp inchange ici car
; fonction feuille sans push rbp, mais elle appelle SvgParseColor qui
; preserve rbp). ATTENTION : reserve a SvgCollectStops.
SvgStopColor:
    push r12
    push r13
    push r14
    push r15
    sub rsp,8
    call SvgParseColor
    test eax,eax
    jnz .done                  ; url() stop-color : ignore (noir)
    cmp qword [rbx+CTX_COLKIND],1
    je .color
    cmp qword [rbx+CTX_COLKIND],2
    je .current
    cmp qword [rbx+CTX_COLKIND],0
    je .none
    jmp .done
.color:
    mov rax,[rbx+CTX_COLR]
    mov [rbp-72],rax
    mov rax,[rbx+CTX_COLG]
    mov [rbp-80],rax
    mov rax,[rbx+CTX_COLB]
    mov [rbp-88],rax
    mov rax,[rbx+CTX_COLA]
    mov [rbp-96],rax
    jmp .done
.current:
    call SvgStatePtr
    mov rcx,[rax+ST_COLOR]
    mov [rbp-72],rcx
    mov rcx,[rax+ST_COLOR+8]
    mov [rbp-80],rcx
    mov rcx,[rax+ST_COLOR+16]
    mov [rbp-88],rcx
    mov rcx,[rax+ST_COLOR+24]
    mov [rbp-96],rcx
    jmp .done
.none:
    xor eax,eax
    mov [rbp-72],rax
    mov [rbp-80],rax
    mov [rbp-88],rax
    mov [rbp-96],rax
.done:
    add rsp,8
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; SvgShapeBBox : bbox geometrie P -> CTX_SHAPEBBOX + CTX_HASBBOX
SvgShapeBBox:
    mov qword [rbx+CTX_HASBBOX],0
    cmp qword [rbx+CTX_NPTS],0
    je .done
    mov rax,[svg_dinf]
    mov [rbx+CTX_SHAPEBBOX],rax
    mov [rbx+CTX_SHAPEBBOX+8],rax
    mov rax,[svg_dninf]
    mov [rbx+CTX_SHAPEBBOX+16],rax
    mov [rbx+CTX_SHAPEBBOX+24],rax
    xor ecx,ecx
.loop:
    cmp rcx,[rbx+CTX_NPTS]
    jae .fin
    mov rax,rcx
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd xmm0,[rax]
    comisd xmm0,xmm0
    jp .y
    movsd xmm1,[rbx+CTX_SHAPEBBOX]
    minsd xmm1,xmm0
    movsd [rbx+CTX_SHAPEBBOX],xmm1
    movsd xmm1,[rbx+CTX_SHAPEBBOX+16]
    maxsd xmm1,xmm0
    movsd [rbx+CTX_SHAPEBBOX+16],xmm1
.y:
    movsd xmm0,[rax+8]
    comisd xmm0,xmm0
    jp .next
    movsd xmm1,[rbx+CTX_SHAPEBBOX+8]
    minsd xmm1,xmm0
    movsd [rbx+CTX_SHAPEBBOX+8],xmm1
    movsd xmm1,[rbx+CTX_SHAPEBBOX+24]
    maxsd xmm1,xmm0
    movsd [rbx+CTX_SHAPEBBOX+24],xmm1
.next:
    inc rcx
    jmp .loop
.fin:
    movsd xmm0,[rbx+CTX_SHAPEBBOX+16]
    subsd xmm0,[rbx+CTX_SHAPEBBOX]
    movsd [rbx+CTX_SHAPEBBOX+16],xmm0   ; w
    movsd xmm0,[rbx+CTX_SHAPEBBOX+24]
    subsd xmm0,[rbx+CTX_SHAPEBBOX+8]
    movsd [rbx+CTX_SHAPEBBOX+24],xmm0   ; h
    mov qword [rbx+CTX_HASBBOX],1
.done:
    ret
; SvgResolveGradient : rcx=id ptr, rdx=len ->
; eax 1 pret (GRADA/B/C, GRADSPREAD, NSTOPS, stops), 0 peinture none
; (aucun stop / bbox vide / matrice singuliere), -1 reference invalide
; ou non lineaire (repli a l'appelant). CTX_SHAPEBBOX/HASBBOX et la
; matrice d'etat courant sont utilises. POS/CURSLOTS restaures.
SvgResolveGradient:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,896
    ; -48 pos sauve -56 curslots -64 id ptr -72 id len -80 chaine n
    ; -88 stops collectes (flag) -96 href ptr -104 href len
    ; champs x1..y2 : valeur -456+8*i, pct -488+8*i, set -520+8*i (i 0..3)
    ; -208 units set -216 units (0 bbox 1 user) -224 spread set
    ; -232 spread -240 gradtr set -248..-296 gradtr matrice (48)
    ; -304..-368 visites (8 offsets) -376 selfclose -384 p1x -392 p1y
    ; -400 p2x -408 p2y -416 dx -424 dy -432 ux -440 uy -448 det
    mov rax,[rbx+CTX_POS]
    mov [rbp-48],rax
    mov rax,[rbx+CTX_CURSLOTS]
    mov [rbp-56],rax
    mov [rbp-64],rcx
    mov [rbp-72],rdx
    mov qword [rbp-80],0
    mov qword [rbp-88],0
    mov qword [rbx+CTX_NSTOPS],0
    mov qword [rbx+CTX_GRADKIND],0
    mov qword [rbp-776],0       ; kind
    xor ecx,ecx
.radinit:
    cmp ecx,6
    jae .radinitdone
    mov qword [rbp+rcx*8-768],0 ; radial attribute set flags
    inc ecx
    jmp .radinit
.radinitdone:
    xor ecx,ecx
.initloop:
    cmp rcx,4
    jae .initdone
    lea rax,[rbp-520]
    mov qword [rax+rcx*8],0
    inc rcx
    jmp .initloop
.initdone:
    mov qword [rbp-208],0
    mov qword [rbp-216],0
    mov qword [rbp-224],0
    mov qword [rbp-232],0
    mov qword [rbp-240],0
.chainloop:
    cmp qword [rbp-80],8
    jae .chaindone
    mov edx,4096
    call SvgBudgetCharge
    test eax,eax
    jz .invalid
    mov rcx,[rbp-64]
    mov rdx,[rbp-72]
    call SvgFindId
    cmp rax,-1
    je .notfound
    ; cycle ?
    xor ecx,ecx
.cycleloop:
    cmp rcx,[rbp-80]
    jae .cycleok
    lea rdx,[rbp-368]
    cmp rax,[rdx+rcx*8]
    je .chaindone
    inc rcx
    jmp .cycleloop
.cycleok:
    mov rcx,[rbp-80]
    lea rdx,[rbp-368]
    mov [rdx+rcx*8],rax
    inc qword [rbp-80]
    call SvgParseDefTag
    test eax,eax
    jnz .invalid
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_lingrad]
    call SvgStrEqCI
    test eax,eax
    jnz .linear_tag
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_radgrad]
    call SvgStrEqCI
    test eax,eax
    jnz .radial_tag
    cmp qword [rbp-80],1
    jne .notgrad
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_pattern]
    call SvgStrEqCI
    test eax,eax
    jz .notgrad
    mov rcx,[rbp-64]
    mov rdx,[rbp-72]
    call SvgResolvePattern
    jmp .out
.radial_tag:
    cmp qword [rbp-80],1
    jne .radial_parent
    mov qword [rbp-776],1
    jmp .tag_ok
.radial_parent:
    cmp qword [rbp-776],1
    jne .invalid
    jmp .tag_ok
.linear_tag:
    cmp qword [rbp-776],0
    jne .invalid         ; cross-kind inheritance not supported
.tag_ok:
    mov rax,[rbx+CTX_SELFCLOSE]
    mov [rbp-376],rax
    ; href (avant collecte stops qui consomme l'element)
    mov qword [rbp-96],0
    mov qword [rbp-104],0
    mov eax,SL_HREF
    call SvgSlotVal
    test rax,rax
    jz .attrs
    mov rcx,rax
    call SvgTrim
    cmp rdx,2
    jb .attrs
    cmp byte [rcx],'#'
    jne .attrs
    inc rcx
    dec rdx
    mov [rbp-96],rcx
    mov [rbp-104],rdx
.attrs:
    cmp qword [rbp-776],1
    je .radattrs
    ; x1 y1 x2 y2 (slots 25..28)
    xor r12d,r12d
.attrloop:
    cmp r12,4
    jae .attrdone
    lea rax,[rbp-520]
    cmp qword [rax+r12*8],0
    jne .attrnext
    lea eax,[r12+SL_X1]
    xorpd xmm0,xmm0
    call SvgSlotNumber
    test eax,eax
    jz .attrnext
    lea rax,[rbp-456]
    movsd [rax+r12*8],xmm0
    lea rax,[rbp-488]
    mov [rax+r12*8],rdx
    lea rax,[rbp-520]
    mov qword [rax+r12*8],1
.attrnext:
    inc r12
    jmp .attrloop
    jmp .attrdone
.radattrs:
    xor r12d,r12d
.radattrloop:
    cmp r12,6
    jae .attrdone
    cmp qword [rbp+r12*8-768],0
    jne .radattrnext
    lea eax,[r12+SL_CX]
    cmp r12,3
    jb .radslot
    lea eax,[r12+SL_FX-3]
.radslot:
    xorpd xmm0,xmm0
    call SvgSlotNumber
    test eax,eax
    jz .radattrnext
    movsd [rbp+r12*8-672],xmm0
    mov [rbp+r12*8-720],rdx
    mov qword [rbp+r12*8-768],1
.radattrnext:
    inc r12
    jmp .radattrloop
.attrdone:
    cmp qword [rbp-208],0
    jne .spread
    mov eax,SL_GRADUNITS
    lea r8,[svg_s_userspace]
    call SvgSlotStrEq
    test eax,eax
    jnz .unitsuser
    mov eax,SL_GRADUNITS
    lea r8,[svg_s_bboxunits]
    call SvgSlotStrEq
    test eax,eax
    jz .spread
    mov qword [rbp-208],1
    mov qword [rbp-216],0
    jmp .spread
.unitsuser:
    mov qword [rbp-208],1
    mov qword [rbp-216],1
.spread:
    cmp qword [rbp-224],0
    jne .gradtr
    mov eax,SL_SPREAD
    lea r8,[svg_s_reflect]
    call SvgSlotStrEq
    test eax,eax
    jnz .spreadreflect
    mov eax,SL_SPREAD
    lea r8,[svg_s_repeat]
    call SvgSlotStrEq
    test eax,eax
    jnz .spreadrepeat
    mov eax,SL_SPREAD
    lea r8,[svg_s_pad]
    call SvgSlotStrEq
    test eax,eax
    jz .gradtr
    mov qword [rbp-224],1
    mov qword [rbp-232],0
    jmp .gradtr
.spreadreflect:
    mov qword [rbp-224],1
    mov qword [rbp-232],1
    jmp .gradtr
.spreadrepeat:
    mov qword [rbp-224],1
    mov qword [rbp-232],2
.gradtr:
    cmp qword [rbp-240],0
    jne .stops
    mov eax,SL_GRADTR
    call SvgSlotVal
    test rax,rax
    jz .stops
    mov r12,rax
    mov r13,rdx
    ; analyser la transform dans un etat temporaire identite
    call SvgPushState
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .invalid
    call SvgStatePtr
    mov rcx,rax
    call SvgMatIdentity
    mov rcx,r12
    mov rdx,r13
    call SvgParseTransform
    mov r14,rax
    call SvgStatePtr
    xor ecx,ecx
.gradtrcopy:
    cmp rcx,6
    jae .gradtrcopied
    mov rdx,[rax+rcx*8]
    lea r8,[rbp-296]
    mov [r8+rcx*8],rdx
    inc rcx
    jmp .gradtrcopy
.gradtrcopied:
    call SvgPopState
    test r14,r14
    jnz .gradtrbad
    mov qword [rbp-240],1
    jmp .stops
.gradtrbad:
    mov qword [rbx+CTX_ERRFLAG],0
    mov qword [rbx+CTX_ERRRET],0
    mov qword [rbx+CTX_ERRDET],0
    jmp .invalid
.stops:
    cmp qword [rbp-88],0
    jne .next
    mov eax,[rbp-376]
    call SvgCollectStops
    cmp rax,-1
    je .invalid
    test rax,rax
    jz .next
    mov [rbx+CTX_NSTOPS],rax
    mov qword [rbp-88],1
.next:
    cmp qword [rbp-96],0
    je .chaindone
    mov rax,[rbp-96]
    mov [rbp-64],rax
    mov rax,[rbp-104]
    mov [rbp-72],rax
    jmp .chainloop
.notfound:
    cmp qword [rbp-80],0
    je .invalid
    jmp .chaindone
.notgrad:
    cmp qword [rbp-80],1
    je .invalid
    jmp .chaindone
.chaindone:
    cmp qword [rbp-88],0
    je .none
    cmp qword [rbp-776],1
    je .raddefs
    ; defauts x1=0% y1=0% x2=100% y2=0%
    xor r12d,r12d
.defloop:
    cmp r12,4
    jae .defdone
    lea rax,[rbp-520]
    cmp qword [rax+r12*8],0
    jne .defnext
    xorpd xmm0,xmm0
    cmp r12,2
    jne .defstore
    movsd xmm0,[svg_d100]
.defstore:
    lea rax,[rbp-456]
    movsd [rax+r12*8],xmm0
    lea rax,[rbp-488]
    mov qword [rax+r12*8],1
.defnext:
    inc r12
    jmp .defloop
.defdone:
    ; points en coordonnees degrade
    xor r12d,r12d
.ptloop:
    cmp r12,4
    jae .ptdone
    lea rax,[rbp-456]
    movsd xmm0,[rax+r12*8]
    lea rax,[rbp-488]
    cmp qword [rax+r12*8],0
    je .ptplain
    divsd xmm0,[svg_d100]
    cmp qword [rbp-216],1
    jne .ptstore
    test r12,1
    jnz .pty
    mulsd xmm0,[rbx+CTX_PCTW]
    jmp .ptstore
.pty:
    mulsd xmm0,[rbx+CTX_PCTH]
    jmp .ptstore
.ptplain:
.ptstore:
    lea rax,[rbp-384]
    movsd [rax+r12*8],xmm0
    inc r12
    jmp .ptloop
    jmp .ptdone
.raddefs:
    xor r12d,r12d
.raddefloop:
    cmp r12,6
    jae .radpoints
    cmp qword [rbp+r12*8-768],0
    jne .raddefnext
    cmp r12,3
    jae .raddeffocal
    movsd xmm0,[svg_d100]
    mulsd xmm0,[svg_d05]
    movsd [rbp+r12*8-672],xmm0
    mov qword [rbp+r12*8-720],1
    jmp .raddefnext
.raddeffocal:
    cmp r12,5
    je .raddeffr
    mov rax,[rbp+r12*8-696]    ; fx/fy default to cx/cy
    mov [rbp+r12*8-672],rax
    mov rax,[rbp+r12*8-744]
    mov [rbp+r12*8-720],rax
    jmp .raddefnext
.raddeffr:
    mov qword [rbp+r12*8-672],0
    mov qword [rbp+r12*8-720],0
.raddefnext:
    inc r12
    jmp .raddefloop
.radpoints:
    xor r12d,r12d
.radptloop:
    cmp r12,6
    jae .radptdone
    movsd xmm0,[rbp+r12*8-672]
    cmp qword [rbp+r12*8-720],0
    je .radptstore
    divsd xmm0,[svg_d100]
    cmp qword [rbp-216],1
    jne .radptstore
    cmp r12,0
    je .radptx
    cmp r12,3
    je .radptx
    cmp r12,1
    je .radpty
    cmp r12,4
    je .radpty
    mulsd xmm0,[rbx+CTX_DIAG]
    jmp .radptstore
.radptx:
    mulsd xmm0,[rbx+CTX_PCTW]
    jmp .radptstore
.radpty:
    mulsd xmm0,[rbx+CTX_PCTH]
.radptstore:
    movsd [rbp+r12*8-672],xmm0
    inc r12
    jmp .radptloop
.radptdone:
    xorpd xmm0,xmm0
    comisd xmm0,[rbp-632]     ; fr SVG2 nonzero not supported
    jp .invalid
    jne .invalid
    comisd xmm0,[rbp-656]     ; r
    jp .invalid
    ja .invalid
    je .degenerate
.ptdone:
    ; MTMP = (bbox ? BBox : I) * gradtr ; MTMP2 = CTM * MTMP
    lea rcx,[rbx+CTX_MTMP]
    call SvgMatIdentity
    cmp qword [rbp-216],1
    je .matgradtr
    cmp qword [rbx+CTX_HASBBOX],0
    je .none
    xorpd xmm1,xmm1
    movsd xmm0,[rbx+CTX_SHAPEBBOX+16]
    comisd xmm1,xmm0
    jae .none
    movsd xmm0,[rbx+CTX_SHAPEBBOX+24]
    comisd xmm1,xmm0
    jae .none
    movsd xmm0,[rbx+CTX_SHAPEBBOX+16]
    movsd [rbx+CTX_MTMP],xmm0
    movsd xmm0,[rbx+CTX_SHAPEBBOX+24]
    movsd [rbx+CTX_MTMP+24],xmm0
    movsd xmm0,[rbx+CTX_SHAPEBBOX]
    movsd [rbx+CTX_MTMP+32],xmm0
    movsd xmm0,[rbx+CTX_SHAPEBBOX+8]
    movsd [rbx+CTX_MTMP+40],xmm0
.matgradtr:
    cmp qword [rbp-240],0
    je .matctm
    lea rcx,[rbx+CTX_MTMP2]
    lea rdx,[rbx+CTX_MTMP]
    lea r8,[rbp-296]
    call SvgMatMul
    xor ecx,ecx
.matcopy:
    cmp rcx,6
    jae .matctm
    lea rax,[rbx+CTX_MTMP2]
    mov rax,[rax+rcx*8]
    lea rdx,[rbx+CTX_MTMP]
    mov [rdx+rcx*8],rax
    inc rcx
    jmp .matcopy
.matctm:
    call SvgStatePtr
    lea rcx,[rbx+CTX_MTMP2]
    mov rdx,rax
    lea r8,[rbx+CTX_MTMP]
    call SvgMatMul
    cmp qword [rbp-776],1
    je .radmatrix
    ; direction degrade
    movsd xmm0,[rbp-368]
    subsd xmm0,[rbp-384]
    movsd [rbp-416],xmm0       ; dx
    movsd xmm0,[rbp-360]
    subsd xmm0,[rbp-376]
    movsd [rbp-424],xmm0       ; dy
    movsd xmm0,[rbp-416]
    mulsd xmm0,xmm0
    movsd xmm1,[rbp-424]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1            ; |d|^2
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .degenerate
    movsd xmm1,[svg_d1]
    divsd xmm1,xmm0
    movsd xmm0,[rbp-416]
    mulsd xmm0,xmm1
    movsd [rbp-432],xmm0       ; ux
    movsd xmm0,[rbp-424]
    mulsd xmm0,xmm1
    movsd [rbp-440],xmm0       ; uy
    ; det de MTMP2 [a b c d e f]
    movsd xmm0,[rbx+CTX_MTMP2]
    mulsd xmm0,[rbx+CTX_MTMP2+24]
    movsd xmm1,[rbx+CTX_MTMP2+8]
    mulsd xmm1,[rbx+CTX_MTMP2+16]
    subsd xmm0,xmm1
    movsd [rbp-448],xmm0
    comisd xmm0,xmm0
    jp .none
    xorpd xmm1,xmm1
    comisd xmm0,xmm1
    je .none
    ; A = (ux*d - uy*b)/det ; B = (-ux*c + uy*a)/det
    movsd xmm0,[rbp-432]
    mulsd xmm0,[rbx+CTX_MTMP2+24]
    movsd xmm1,[rbp-440]
    mulsd xmm1,[rbx+CTX_MTMP2+8]
    subsd xmm0,xmm1
    divsd xmm0,[rbp-448]
    movsd [rbx+CTX_GRADA],xmm0
    movsd xmm0,[rbp-440]
    mulsd xmm0,[rbx+CTX_MTMP2]
    movsd xmm1,[rbp-432]
    mulsd xmm1,[rbx+CTX_MTMP2+16]
    subsd xmm0,xmm1
    divsd xmm0,[rbp-448]
    movsd [rbx+CTX_GRADB],xmm0
    ; C = -(A*e+B*f) - (ux*p1x+uy*p1y)
    movsd xmm0,[rbx+CTX_GRADA]
    mulsd xmm0,[rbx+CTX_MTMP2+32]
    movsd xmm1,[rbx+CTX_GRADB]
    mulsd xmm1,[rbx+CTX_MTMP2+40]
    addsd xmm0,xmm1
    movsd xmm1,[rbp-432]
    mulsd xmm1,[rbp-384]
    addsd xmm0,xmm1
    movsd xmm1,[rbp-440]
    mulsd xmm1,[rbp-376]
    addsd xmm0,xmm1
    xorpd xmm1,xmm1
    subsd xmm1,xmm0
    movsd [rbx+CTX_GRADC],xmm1
    mov rax,[rbp-232]
    mov [rbx+CTX_GRADSPREAD],rax
    mov eax,1
    jmp .out
.radmatrix:
    ; normalized inverse of CTM*BBox*gradientTransform. Center/radius
    ; convert device coordinates into unit circle coordinates.
    movsd xmm0,[rbx+CTX_MTMP2]
    mulsd xmm0,[rbx+CTX_MTMP2+24]
    movsd xmm1,[rbx+CTX_MTMP2+8]
    mulsd xmm1,[rbx+CTX_MTMP2+16]
    subsd xmm0,xmm1
    mulsd xmm0,[rbp-656]     ; denominator det*r
    comisd xmm0,xmm0
    jp .invalid
    xorpd xmm1,xmm1
    comisd xmm0,xmm1
    je .none
    movsd xmm2,[rbx+CTX_MTMP2+24]
    divsd xmm2,xmm0
    movsd [rbx+CTX_GRADX],xmm2
    xorpd xmm3,xmm3
    subsd xmm3,[rbx+CTX_MTMP2+16]
    divsd xmm3,xmm0
    movsd [rbx+CTX_GRADX+8],xmm3
    mulsd xmm2,[rbx+CTX_MTMP2+32]
    mulsd xmm3,[rbx+CTX_MTMP2+40]
    addsd xmm2,xmm3
    movsd xmm3,[rbp-672]    ; cx
    divsd xmm3,[rbp-656]
    addsd xmm2,xmm3
    xorpd xmm3,xmm3
    subsd xmm3,xmm2
    movsd [rbx+CTX_GRADX+16],xmm3
    xorpd xmm2,xmm2
    subsd xmm2,[rbx+CTX_MTMP2+8]
    divsd xmm2,xmm0
    movsd [rbx+CTX_GRADY],xmm2
    movsd xmm3,[rbx+CTX_MTMP2]
    divsd xmm3,xmm0
    movsd [rbx+CTX_GRADY+8],xmm3
    mulsd xmm2,[rbx+CTX_MTMP2+32]
    mulsd xmm3,[rbx+CTX_MTMP2+40]
    addsd xmm2,xmm3
    movsd xmm3,[rbp-664]     ; cy
    divsd xmm3,[rbp-656]
    addsd xmm2,xmm3
    xorpd xmm3,xmm3
    subsd xmm3,xmm2
    movsd [rbx+CTX_GRADY+16],xmm3
    ; reject unreasonable coefficients rather than overflow in raster.
    xor ecx,ecx
.radcheck:
    cmp ecx,6
    jae .radfocus
    lea rax,[rbx+CTX_GRADX]
    movsd xmm0,[rax+rcx*8]
    movsd xmm1,[svg_absmask]  ; scalar load, no 16-byte alignment dependency
    andpd xmm0,xmm1
    comisd xmm0,[svg_d1e12]
    jp .invalid
    ja .invalid
    inc ecx
    jmp .radcheck
.radfocus:
    movsd xmm0,[rbp-648]     ; fx-cx
    subsd xmm0,[rbp-672]
    divsd xmm0,[rbp-656]
    movsd xmm1,[rbp-640]     ; fy-cy
    subsd xmm1,[rbp-664]
    divsd xmm1,[rbp-656]
    movapd xmm2,xmm0
    mulsd xmm2,xmm2
    movapd xmm3,xmm1
    mulsd xmm3,xmm3
    addsd xmm2,xmm3          ; |F|²
    comisd xmm2,xmm2
    jp .invalid
    comisd xmm2,[svg_d1]
    jb .radfinside
    sqrtsd xmm2,xmm2
    movsd xmm3,[svg_d0999999]
    divsd xmm3,xmm2
    mulsd xmm0,xmm3
    mulsd xmm1,xmm3
    movapd xmm2,xmm0
    mulsd xmm2,xmm2
    movapd xmm3,xmm1
    mulsd xmm3,xmm3
    addsd xmm2,xmm3
.radfinside:
    movsd [rbx+CTX_GRADFX],xmm0
    movsd [rbx+CTX_GRADFY],xmm1
    movsd xmm0,[svg_d1]
    subsd xmm0,xmm2
    comisd xmm0,[svg_d0]
    jbe .invalid
    movsd [rbx+CTX_GRADFDEN],xmm0
    mov qword [rbx+CTX_GRADKIND],1
    mov rax,[rbp-232]
    mov [rbx+CTX_GRADSPREAD],rax
    mov eax,1
    jmp .out
.degenerate:
    ; vecteur nul : dernier stop en uni (spec SVG 1.1)
    mov rax,[rbx+CTX_NSTOPS]
    dec rax
    imul rax,40
    add rax,[rbx+CTX_STOPS]
    mov rcx,[rbx+CTX_STOPS]
    xor edx,edx
.degcopy:
    cmp rdx,40
    jae .degdone
    mov r8,[rax+rdx]
    mov [rcx+rdx],r8
    add rdx,8
    jmp .degcopy
.degdone:
    mov qword [rbx+CTX_NSTOPS],1
    xor eax,eax
    mov [rbx+CTX_GRADA],rax
    mov [rbx+CTX_GRADB],rax
    mov [rbx+CTX_GRADC],rax
    mov qword [rbx+CTX_GRADSPREAD],0
    mov eax,1
    jmp .out
.none:
    xor eax,eax
    jmp .out
.invalid:
    mov rax,-1
.out:
    mov r12,rax
    mov rax,[rbp-48]
    mov [rbx+CTX_POS],rax
    mov rax,[rbp-56]
    mov [rbx+CTX_CURSLOTS],rax
    mov rax,r12
    add rsp,896
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; Pattern subset: repeating single filled rect, userSpaceOnUse, zero
; tile origin, plain sizes, affine transform + same-kind href chain.
; Unsupported constructs fail paint resolution rather than fake pixels.
SvgResolvePattern:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,512
    mov rax,[rbx+CTX_POS]
    mov [rbp-48],rax
    mov rax,[rbx+CTX_CURSLOTS]
    mov [rbp-56],rax
    mov [rbp-64],rcx
    mov [rbp-72],rdx
    mov qword [rbp-80],0        ; hops
    mov qword [rbp-88],0        ; units found
    mov qword [rbp-96],0        ; content found
    mov qword [rbp-104],0       ; transform found
    mov qword [rbp-112],0       ; width found
    mov qword [rbp-120],0       ; height found
    mov qword [rbp-128],0       ; x/y must be zero
    mov qword [rbp-136],0       ; units content found
.chain:
    cmp qword [rbp-80],8
    jae .bad
    mov edx,4096
    call SvgBudgetCharge
    test eax,eax
    jz .bad
    mov rcx,[rbp-64]
    mov rdx,[rbp-72]
    call SvgFindId
    cmp rax,-1
    je .bad
    xor ecx,ecx
.cycle:
    cmp rcx,[rbp-80]
    jae .newid
    cmp rax,[rbp+rcx*8-320]
    je .bad
    inc rcx
    jmp .cycle
.newid:
    mov [rbp+rcx*8-320],rax
    inc qword [rbp-80]
    call SvgParseDefTag
    test eax,eax
    jne .bad
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_pattern]
    call SvgStrEqCI
    test eax,eax
    jz .bad
    mov r8,(1<<SL_X)|(1<<SL_Y)|(1<<SL_W)|(1<<SL_H)|(1<<SL_ID)|(1<<SL_HREF)
    mov r9d,(1<<(SL_PATUNITS-64))|(1<<(SL_PATCONTENT-64))|(1<<(SL_PATTR-64))
    call SvgPatternSlotsAllowed
    test eax,eax
    jz .bad
    mov rax,[rbx+CTX_SELFCLOSE]
    mov [rbp-144],rax
    mov qword [rbp-64],0
    mov qword [rbp-72],0
    mov eax,SL_HREF
    call SvgSlotVal
    test rax,rax
    jz .units
    mov rcx,rax
    call SvgTrim
    cmp rdx,2
    jb .bad
    cmp byte [rcx],'#'
    jne .bad
    inc rcx
    dec rdx
    mov [rbp-64],rcx
    mov [rbp-72],rdx
.units:
    cmp qword [rbp-88],0
    jne .cunits
    mov eax,SL_PATUNITS
    call SvgSlotVal
    test rax,rax
    jz .cunits
    mov eax,SL_PATUNITS
    lea r8,[svg_s_userspace]
    call SvgSlotStrEq
    test eax,eax
    jz .bad
    mov qword [rbp-88],1
.cunits:
    cmp qword [rbp-136],0
    jne .dims
    mov eax,SL_PATCONTENT
    call SvgSlotVal
    test rax,rax
    jz .dims
    mov eax,SL_PATCONTENT
    lea r8,[svg_s_userspace]
    call SvgSlotStrEq
    test eax,eax
    jz .bad
    mov qword [rbp-136],1
.dims:
    ; Disallow advanced content/style/viewport and nonzero tile origins.
    mov eax,SL_VIEWBOX
    call SvgSlotVal
    test rax,rax
    jnz .bad
    mov eax,SL_STYLE
    call SvgSlotVal
    test rax,rax
    jnz .bad
    mov eax,SL_X
    call SvgPatternNumber
    cmp eax,-1
    je .bad
    comisd xmm0,[svg_d0]
    jne .bad
    mov eax,SL_Y
    call SvgPatternNumber
    cmp eax,-1
    je .bad
    comisd xmm0,[svg_d0]
    jne .bad
    cmp qword [rbp-112],0
    jne .height
    mov eax,SL_W
    call SvgPatternNumber
    cmp eax,-1
    je .bad
    test eax,eax
    jz .height
    test edx,edx
    jnz .bad
    comisd xmm0,[svg_d0]
    jbe .bad
    movsd [rbp-152],xmm0
    mov qword [rbp-112],1
.height:
    cmp qword [rbp-120],0
    jne .transform
    mov eax,SL_H
    call SvgPatternNumber
    cmp eax,-1
    je .bad
    test eax,eax
    jz .transform
    test edx,edx
    jnz .bad
    comisd xmm0,[svg_d0]
    jbe .bad
    movsd [rbp-160],xmm0
    mov qword [rbp-120],1
.transform:
    cmp qword [rbp-104],0
    jne .content
    mov eax,SL_PATTR
    call SvgSlotVal
    test rax,rax
    jz .content
    mov r12,rax
    mov r13,rdx
    call SvgPushState
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .bad
    call SvgStatePtr
    mov rcx,rax
    call SvgMatIdentity
    mov rcx,r12
    mov rdx,r13
    call SvgParseTransform
    mov r14,rax
    call SvgStatePtr
    xor ecx,ecx
.matcpy:
    cmp ecx,6
    jae .matdone
    mov rdx,[rax+rcx*8]
    mov [rbp+rcx*8-248],rdx
    inc ecx
    jmp .matcpy
.matdone:
    call SvgPopState
    test r14,r14
    jnz .bad
    mov qword [rbp-104],1
.content:
    cmp qword [rbp-96],0
    jne .next
    cmp qword [rbp-144],0
    jne .next
    ; A nonempty definition must consist of one self-closing rect.
    call SvgPatternNextTag
    test eax,eax
    jnz .bad
    cmp qword [rbx+CTX_ENDTAG],0
    jne .empty
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_rect]
    call SvgStrEqCI
    test eax,eax
    jz .bad
    cmp qword [rbx+CTX_SELFCLOSE],0
    je .bad
    mov r8,(1<<SL_X)|(1<<SL_Y)|(1<<SL_W)|(1<<SL_H)|(1<<SL_ID)|(1<<SL_FILL)|(1<<SL_STROKE)|(1<<SL_STYLE)
    xor r9d,r9d
    call SvgPatternSlotsAllowed
    test eax,eax
    jz .bad
    ; Read plain geometry. No rounded corners, stroke, or child transform.
    mov eax,SL_RX
    call SvgSlotVal
    test rax,rax
    jnz .bad
    mov eax,SL_RY
    call SvgSlotVal
    test rax,rax
    jnz .bad
    mov eax,SL_TRANSFORM
    call SvgSlotVal
    test rax,rax
    jnz .bad
    xor r12d,r12d
.rectdims:
    cmp r12,4
    jae .recthave
    lea eax,[r12+SL_X]
    call SvgPatternNumber
    cmp eax,-1
    je .bad
    test edx,edx
    jnz .bad
    movsd [rbp+r12*8-192],xmm0
    inc r12
    jmp .rectdims
.recthave:
    movsd xmm0,[rbp-176]
    comisd xmm0,[svg_d0]
    jbe .bad
    movsd xmm0,[rbp-168]
    comisd xmm0,[svg_d0]
    jbe .bad
    ; Explicit color on rect and no stroke, with strict inline two
    ; declarations fill:<color>;stroke:none, or separate attributes.
    mov eax,SL_STYLE
    call SvgSlotVal
    test rax,rax
    jz .rectattrs
    mov rcx,rax
    call SvgTrim
    cmp rdx,7
    jb .bad
    mov eax,[rcx]
    or eax,0x20202020
    cmp eax,0x6c6c6966        ; "fill"
    jne .bad
    cmp byte [rcx+4],':'
    jne .bad
    lea r12,[rcx+5]
    lea r13,[rcx+rdx]
    mov r14,r12
.sep:
    cmp r14,r13
    jae .bad
    cmp byte [r14],';'
    je .sepok
    inc r14
    jmp .sep
.sepok:
    lea rcx,[r14+1]
    mov rdx,r13
    sub rdx,rcx
    call SvgTrim
    test rdx,rdx
    jz .bad
    cmp byte [rcx+rdx-1],';'
    jne .strokecheck
    dec rdx
.strokecheck:
    lea r8,[svg_s_strokenone]
    call SvgStrEqCI
    test eax,eax
    jz .bad
    mov rcx,r12
    mov rdx,r14
    sub rdx,r12
    jmp .parsecolor
.rectattrs:
    mov eax,SL_STROKE
    call SvgSlotVal
    test rax,rax
    jz .fillattr
    mov eax,SL_STROKE
    lea r8,[svg_s_none]
    call SvgSlotStrEq
    test eax,eax
    jz .bad
.fillattr:
    mov eax,SL_FILL
    call SvgSlotVal
    test rax,rax
    jz .bad
    mov rcx,rax
.parsecolor:
    call SvgParseColor
    test eax,eax
    jnz .bad
    cmp qword [rbx+CTX_COLKIND],1
    jne .bad
    mov rax,[rbx+CTX_STOPS]
    mov qword [rax],0
    mov rdx,[rbx+CTX_COLR]
    mov [rax+8],rdx
    mov rdx,[rbx+CTX_COLG]
    mov [rax+16],rdx
    mov rdx,[rbx+CTX_COLB]
    mov [rax+24],rdx
    mov rdx,[rbx+CTX_COLA]
    mov [rax+32],rdx
    mov qword [rbp-96],1
    call SvgPatternNextTag
    test eax,eax
    jnz .bad
    cmp qword [rbx+CTX_ENDTAG],0
    je .bad
.empty:
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_pattern]
    call SvgStrEqCI
    test eax,eax
    jz .bad
.next:
    cmp qword [rbp-64],0
    jne .chain
    cmp qword [rbp-88],1
    jne .bad
    cmp qword [rbp-112],1
    jne .bad
    cmp qword [rbp-120],1
    jne .bad
    cmp qword [rbp-96],1
    jne .none
    ; Normalize rect coordinates, clip to [0,1] tile.
    movsd xmm0,[rbp-192]
    addsd xmm0,[rbp-176]
    divsd xmm0,[rbp-152]
    call SvgClamp01
    movsd [rbx+CTX_PATRECT+16],xmm0
    movsd xmm0,[rbp-184]
    addsd xmm0,[rbp-168]
    divsd xmm0,[rbp-160]
    call SvgClamp01
    movsd [rbx+CTX_PATRECT+24],xmm0
    movsd xmm0,[rbp-192]
    divsd xmm0,[rbp-152]
    call SvgClamp01
    movsd [rbx+CTX_PATRECT],xmm0
    movsd xmm0,[rbp-184]
    divsd xmm0,[rbp-160]
    call SvgClamp01
    movsd [rbx+CTX_PATRECT+8],xmm0
    cmp qword [rbp-104],0
    jne .ctm
    lea rcx,[rbp-248]
    call SvgMatIdentity
.ctm:
    call SvgStatePtr
    lea rcx,[rbx+CTX_MTMP2]
    mov rdx,rax
    lea r8,[rbp-248]
    call SvgMatMul
    ; inverse affine normalized by tile w/h.
    movsd xmm0,[rbx+CTX_MTMP2]
    mulsd xmm0,[rbx+CTX_MTMP2+24]
    movsd xmm1,[rbx+CTX_MTMP2+8]
    mulsd xmm1,[rbx+CTX_MTMP2+16]
    subsd xmm0,xmm1
    comisd xmm0,[svg_d0]
    jp .bad
    je .none
    movsd xmm1,xmm0
    mulsd xmm0,[rbp-152]
    mulsd xmm1,[rbp-160]
    movsd xmm2,[rbx+CTX_MTMP2+24]
    divsd xmm2,xmm0
    movsd [rbx+CTX_GRADX],xmm2
    xorpd xmm3,xmm3
    subsd xmm3,[rbx+CTX_MTMP2+16]
    divsd xmm3,xmm0
    movsd [rbx+CTX_GRADX+8],xmm3
    mulsd xmm2,[rbx+CTX_MTMP2+32]
    mulsd xmm3,[rbx+CTX_MTMP2+40]
    addsd xmm2,xmm3
    xorpd xmm3,xmm3
    subsd xmm3,xmm2
    movsd [rbx+CTX_GRADX+16],xmm3
    xorpd xmm2,xmm2
    subsd xmm2,[rbx+CTX_MTMP2+8]
    divsd xmm2,xmm1
    movsd [rbx+CTX_GRADY],xmm2
    movsd xmm3,[rbx+CTX_MTMP2]
    divsd xmm3,xmm1
    movsd [rbx+CTX_GRADY+8],xmm3
    mulsd xmm2,[rbx+CTX_MTMP2+32]
    mulsd xmm3,[rbx+CTX_MTMP2+40]
    addsd xmm2,xmm3
    xorpd xmm3,xmm3
    subsd xmm3,xmm2
    movsd [rbx+CTX_GRADY+16],xmm3
    xor ecx,ecx
.check:
    cmp rcx,6
    jae .ok
    lea rax,[rbx+CTX_GRADX]
    movsd xmm0,[rax+rcx*8]
    movsd xmm1,[svg_absmask]  ; scalar load, no 16-byte alignment dependency
    andpd xmm0,xmm1
    comisd xmm0,[svg_d1e12]
    jp .bad
    ja .bad
    inc rcx
    jmp .check
.ok:
    mov qword [rbx+CTX_GRADKIND],2
    mov qword [rbx+CTX_NSTOPS],1
    mov eax,1
    jmp .out
.none:
    xor eax,eax
    jmp .out
.bad:
    mov rax,-1
.out:
    mov rdx,[rbp-48]
    mov [rbx+CTX_POS],rdx
    mov rdx,[rbp-56]
    mov [rbx+CTX_CURSLOTS],rdx
    add rsp,512
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; Known attribute slots whitelist. Unknown metadata/vendor attributes
; remain ignored by the normal SVG tokenizer, as elsewhere.
SvgPatternSlotsAllowed:
    mov rdx,[rbx+CTX_CURSLOTS]
    xor ecx,ecx
.loop:
    cmp ecx,71
    jae .yes
    mov eax,ecx
    shl eax,4
    cmp qword [rdx+rax],0
    je .next
    cmp ecx,64
    jae .high
    bt r8,rcx
    jnc .no
    jmp .next
.high:
    mov eax,ecx
    sub eax,64
    bt r9,rax
    jnc .no
.next:
    inc ecx
    jmp .loop
.yes:
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; eax slot, xmm0 number (default 0); eax 0 absent, 1 valid plain
; number, -1 malformed or percentage. Reject invalid rather than inherit.
SvgPatternNumber:
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov [rbp-8],eax
    call SvgSlotVal
    test rax,rax
    jz .absent
    mov eax,[rbp-8]
    xorpd xmm0,xmm0
    call SvgSlotNumber
    test eax,eax
    jz .bad
    test edx,edx
    jnz .bad
    leave
    ret
.absent:
    xorpd xmm0,xmm0
    xor eax,eax
    xor edx,edx
    leave
    ret
.bad:
    mov eax,-1
    leave
    ret

; Next normal tag, ignoring comments/PI, budget bounded.
SvgPatternNextTag:
    push rbp
    mov rbp,rsp
    sub rsp,32
.loop:
    mov edx,1024
    call SvgBudgetCharge
    test eax,eax
    jz .bad
    call SvgFindNextTag
    test eax,eax
    jz .bad
    mov rax,[rbx+CTX_POS]
    call SvgParseDefTag
    cmp eax,1
    je .loop
    leave
    ret
.bad:
    mov eax,2
    leave
    ret

; eax shape AA bitset, r12 pixel y, r13 pixel x. Return intersection
; with transformed periodic rect at exactly the same 4x4 samples.
SvgPatternMask:
    mov r8d,eax
    xor r9d,r9d
.loop:
    test r8d,r8d
    jz .done
    bsf ecx,r8d
    btr r8d,ecx
    mov edx,ecx
    and edx,3
    cvtsi2sd xmm0,edx
    addsd xmm0,[svg_d05]
    mulsd xmm0,[svg_d025]
    cvtsi2sd xmm2,r13d
    addsd xmm0,xmm2
    mov edx,ecx
    shr edx,2
    cvtsi2sd xmm1,edx
    addsd xmm1,[svg_d05]
    mulsd xmm1,[svg_d025]
    cvtsi2sd xmm2,r12d
    addsd xmm1,xmm2
    movapd xmm2,xmm0
    mulsd xmm2,[rbx+CTX_GRADX]
    movapd xmm3,xmm1
    mulsd xmm3,[rbx+CTX_GRADX+8]
    addsd xmm2,xmm3
    addsd xmm2,[rbx+CTX_GRADX+16]
    roundsd xmm3,xmm2,1
    subsd xmm2,xmm3
    comisd xmm2,[rbx+CTX_PATRECT]
    jb .loop
    comisd xmm2,[rbx+CTX_PATRECT+16]
    jae .loop
    mulsd xmm0,[rbx+CTX_GRADY]
    mulsd xmm1,[rbx+CTX_GRADY+8]
    addsd xmm0,xmm1
    addsd xmm0,[rbx+CTX_GRADY+16]
    roundsd xmm1,xmm0,1
    subsd xmm0,xmm1
    comisd xmm0,[rbx+CTX_PATRECT+8]
    jb .loop
    comisd xmm0,[rbx+CTX_PATRECT+24]
    jae .loop
    bts r9d,ecx
    jmp .loop
.done:
    mov eax,r9d
    ret

; ---- clip-path ----
; Contexte Fx (pile de l'appelant, 256 o) :
; +0 filterActive +8 clipPushed +16 clipIdPtr +24 clipIdLen
; +32 filterIdPtr +40 filterIdLen +48 matrice entree (48)
; +96 bbox (x y w h) +128 hasbbox +136 clipDepth sauve
; +144 sigmaX dev +152 sigmaY dev +160 regionFull +168 regionEmpty
; +176 regionPts device (4 points) +240 accum sauve
%define FX_FILTERACTIVE 0
%define FX_CLIPPUSHED 8
%define FX_CLIPID 16
%define FX_CLIPLEN 24
%define FX_FILTERID 32
%define FX_FILTERLEN 40
%define FX_MAT 48
%define FX_BBOX 96
%define FX_HASBBOX 128
%define FX_SAVEDCLIPDEPTH 136
%define FX_SIGMAX 144
%define FX_SIGMAY 152
%define FX_REGIONFULL 160
%define FX_REGIONEMPTY 168
%define FX_REGIONPTS 176
%define FX_SAVEDACCUM 240

; SvgFxInit : rcx=Fx ; lit clip/filter/matrice de l'etat courant
SvgFxInit:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov r12,rcx
    xor ecx,ecx
.zeroloop:
    cmp rcx,256
    jae .zerodone
    mov qword [r12+rcx],0
    add rcx,8
    jmp .zeroloop
.zerodone:
    call SvgStatePtr
    mov rcx,[rax+ST_CLIPPTR]
    mov [r12+FX_CLIPID],rcx
    mov rcx,[rax+ST_CLIPLEN]
    mov [r12+FX_CLIPLEN],rcx
    mov rcx,[rax+ST_FILTERPTR]
    mov [r12+FX_FILTERID],rcx
    mov rcx,[rax+ST_FILTERLEN]
    mov [r12+FX_FILTERLEN],rcx
    xor ecx,ecx
.matloop:
    cmp rcx,6
    jae .done
    mov rdx,[rax+rcx*8]
    mov [r12+FX_MAT+rcx*8],rdx
    inc rcx
    jmp .matloop
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgClipRecompute : reconstruit CTX_CLIPMASK = intersection des
; niveaux de la pile clip. POS/CURSLOTS restaures.
SvgClipRecompute:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,192
    ; -48 pos -56 curslots -64 niveau -72 entree -80 transform ptr
    ; -88 transform len -96 selfclose -104 units
    mov rax,[rbx+CTX_POS]
    mov [rbp-48],rax
    mov rax,[rbx+CTX_CURSLOTS]
    mov [rbp-56],rax
    ; sauvegarder la geometrie en cours (forme deja construite dont
    ; le clip se pousse : les enfants du clip ecrasent PTS/SUB)
    mov rax,[rbx+CTX_NPTS]
    mov [rbp-112],rax
    mov rax,[rbx+CTX_NSUB]
    mov [rbp-120],rax
    mov rax,[rbx+CTX_TOTPTS]
    mov [rbp-128],rax
    mov rax,[rbx+CTX_SHAPES]
    mov [rbp-136],rax
    mov rax,[rbx+CTX_SCALEAPP]
    mov [rbp-144],rax
    mov rax,[rbx+CTX_NPTS]
    shl rax,4
    mov rcx,[rbx+CTX_PTS]
    mov rdx,[rbx+CTX_GEOMSAVE]
    xor r8d,r8d
.geomsave1:
    cmp r8,rax
    jae .geomsave2init
    mov r9,[rcx+r8]
    mov [rdx+r8],r9
    add r8,8
    jmp .geomsave1
.geomsave2init:
    mov rax,[rbx+CTX_NSUB]
    shl rax,4
    mov rcx,[rbx+CTX_SUB]
    mov rdx,[rbx+CTX_GEOMSAVE]
    add rdx,SVG_MAX_PTS*16
    xor r8d,r8d
.geomsave2:
    cmp r8,rax
    jae .geomsaved
    mov r9,[rcx+r8]
    mov [rdx+r8],r9
    add r8,8
    jmp .geomsave2
.geomsaved:
    ; budget : 3 passes plein-canvas par niveau (fill/zero/and) non
    ; chargees avant : 10000 formes clippees a 1024^2 = blocage sans
    ; detail 33. Charge proportionnelle, deadline verifiee.
    mov rdx,[rbx+CTX_OUTW]
    imul rdx,[rbx+CTX_OUTH]
    imul rdx,[rbx+CTX_CLIPDEPTH]
    lea rdx,[rdx*2+rdx]
    shr rdx,4
    add rdx,1024
    call SvgBudgetCharge
    test eax,eax
    jz .done
    ; masque = tout a 1 (qword + queue word)
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    mov rcx,[rbx+CTX_CLIPMASK]
    xor edx,edx
    mov r8,-1
.fillloop:
    lea r9,[rdx+4]
    cmp r9,rax
    ja .filltail
    mov [rcx+rdx*2],r8
    mov rdx,r9
    jmp .fillloop
.filltail:
    cmp rdx,rax
    jae .filldone
    mov word [rcx+rdx*2],0xFFFF
    inc rdx
    jmp .filltail
.filldone:
    mov qword [rbp-64],0
.levelloop:
    mov rax,[rbp-64]
    cmp rax,[rbx+CTX_CLIPDEPTH]
    jae .done
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    imul rax,112
    add rax,[rbx+CTX_CLIPSTACK]
    mov [rbp-72],rax
    ; zero temp
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    mov rcx,[rbx+CTX_CLIPTEMP]
    xor edx,edx
.zeroloop:
    lea r9,[rdx+4]
    cmp r9,rax
    ja .zerotail
    mov qword [rcx+rdx*2],0
    mov rdx,r9
    jmp .zeroloop
.zerotail:
    cmp rdx,rax
    jae .zerodone
    mov word [rcx+rdx*2],0
    inc rdx
    jmp .zerotail
.zerodone:
    mov rax,[rbp-72]
    mov rcx,[rax]
    mov rdx,[rax+8]
    call SvgFindId
    cmp rax,-1
    je .andmask                ; definition disparue : masque vide
    call SvgParseDefTag
    test eax,eax
    jnz .andmask
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_clippath]
    call SvgStrEqCI
    test eax,eax
    jz .andmask
    mov rax,[rbx+CTX_SELFCLOSE]
    mov [rbp-96],rax
    mov rax,[rbp-72]
    mov rax,[rax+96]
    mov [rbp-104],rax          ; units
    mov eax,SL_TRANSFORM
    call SvgSlotVal
    mov [rbp-80],rax
    mov [rbp-88],rdx
    cmp qword [rbp-96],0
    jne .andmask               ; clipPath vide : rien ne passe
    ; matrice = entree.matrice * (bbox ? BBoxMat : I)
    mov rax,[rbp-72]
    xor ecx,ecx
.matcopy:
    cmp rcx,6
    jae .matcopied
    mov rdx,[rax+16+rcx*8]
    lea r8,[rbx+CTX_MTMP]
    mov [r8+rcx*8],rdx
    inc rcx
    jmp .matcopy
.matcopied:
    cmp qword [rbp-104],1
    jne .pushstate
    lea rcx,[rbx+CTX_MTMP2]
    call SvgMatIdentity
    mov rax,[rbp-72]
    movsd xmm0,[rax+64+16]
    movsd [rbx+CTX_MTMP2],xmm0
    movsd xmm0,[rax+64+24]
    movsd [rbx+CTX_MTMP2+24],xmm0
    movsd xmm0,[rax+64]
    movsd [rbx+CTX_MTMP2+32],xmm0
    movsd xmm0,[rax+64+8]
    movsd [rbx+CTX_MTMP2+40],xmm0
    lea rcx,[rbx+CTX_MTMP]
    mov rdx,rcx
    lea r8,[rbx+CTX_MTMP2]
    call SvgMatMul
.pushstate:
    call SvgPushState
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    call SvgStatePtr
    xor ecx,ecx
.statemat:
    cmp rcx,6
    jae .statematdone
    lea rdx,[rbx+CTX_MTMP]
    mov rdx,[rdx+rcx*8]
    mov [rax+rcx*8],rdx
    inc rcx
    jmp .statemat
.statematdone:
    cmp qword [rbp-80],0
    je .render
    mov rcx,[rbp-80]
    mov rdx,[rbp-88]
    call SvgParseTransform
    test eax,eax
    jnz .popstate              ; transform clip invalide : erreur posee
.render:
    inc qword [rbx+CTX_CLIPMODE]
    mov qword [rbx+CTX_RASTERCOMP],0
    mov qword [rbx+CTX_RASTERBITS],1
    mov qword [rbx+CTX_RASTERZERO],0
    mov qword [rbx+CTX_USECLIPMASK],0
    mov qword [rbx+CTX_PAINTMODE],0
    mov rax,[rbx+CTX_CLIPTEMP]
    mov [rbx+CTX_BITSDST],rax
    call SvgRenderChildren
    mov qword [rbx+CTX_RASTERCOMP],1
    dec qword [rbx+CTX_CLIPMODE]
.popstate:
    call SvgPopState
.andmask:
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    mov rcx,[rbx+CTX_CLIPMASK]
    mov rdx,[rbx+CTX_CLIPTEMP]
    xor r8d,r8d
.andloop:
    lea r9,[r8+4]
    cmp r9,rax
    ja .andtail
    mov r10,[rdx+r8*2]
    and [rcx+r8*2],r10
    mov r8,r9
    jmp .andloop
.andtail:
    cmp r8,rax
    jae .anddone
    movzx r9d,word [rdx+r8*2]
    and [rcx+r8*2],r9w
    inc r8
    jmp .andtail
.anddone:
    inc qword [rbp-64]
    jmp .levelloop
.done:
    ; restaurer la geometrie sauvegardee
    mov rax,[rbp-112]
    mov [rbx+CTX_NPTS],rax
    mov rax,[rbp-120]
    mov [rbx+CTX_NSUB],rax
    mov rax,[rbp-128]
    mov [rbx+CTX_TOTPTS],rax
    mov rax,[rbp-136]
    mov [rbx+CTX_SHAPES],rax
    mov rax,[rbp-144]
    mov [rbx+CTX_SCALEAPP],rax
    mov rax,[rbp-112]
    shl rax,4
    mov rcx,[rbx+CTX_GEOMSAVE]
    mov rdx,[rbx+CTX_PTS]
    xor r8d,r8d
.geomrest1:
    cmp r8,rax
    jae .geomrest2init
    mov r9,[rcx+r8]
    mov [rdx+r8],r9
    add r8,8
    jmp .geomrest1
.geomrest2init:
    mov rax,[rbp-120]
    shl rax,4
    mov rcx,[rbx+CTX_GEOMSAVE]
    add rcx,SVG_MAX_PTS*16
    mov rdx,[rbx+CTX_SUB]
    xor r8d,r8d
.geomrest2:
    cmp r8,rax
    jae .geomrested
    mov r9,[rcx+r8]
    mov [rdx+r8],r9
    add r8,8
    jmp .geomrest2
.geomrested:
    mov rax,[rbp-48]
    mov [rbx+CTX_POS],rax
    mov rax,[rbp-56]
    mov [rbx+CTX_CURSLOTS],rax
    add rsp,192
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgClipPushFx : rcx=Fx -> eax 1 pousse, 0 pas de clip (absent ou
; reference invalide ignoree), -1 erreur (detail 6/3)
SvgClipPushFx:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,64
    ; -48 Fx -56 pos -64 curslots -72 units
    mov [rbp-48],rcx
    cmp qword [rcx+FX_CLIPID],0
    je .none
    mov rax,[rbx+CTX_POS]
    mov [rbp-56],rax
    mov rax,[rbx+CTX_CURSLOTS]
    mov [rbp-64],rax
    mov rcx,[rbp-48]
    mov rcx,[rcx+FX_CLIPID]
    mov rax,[rbp-48]
    mov rdx,[rax+FX_CLIPLEN]
    call SvgFindId
    cmp rax,-1
    je .none2
    call SvgParseDefTag
    test eax,eax
    jnz .none2
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_clippath]
    call SvgStrEqCI
    test eax,eax
    jz .none2
    mov qword [rbp-72],0
    mov eax,SL_CLIPUNITS
    lea r8,[svg_s_bboxunits]
    call SvgSlotStrEq
    test eax,eax
    jz .unitsok
    mov qword [rbp-72],1
    mov rax,[rbp-48]
    cmp qword [rax+FX_HASBBOX],0
    je .badbbox
.unitsok:
    cmp qword [rbx+CTX_CLIPDEPTH],8
    jae .toodeep
    mov rax,[rbx+CTX_CLIPDEPTH]
    imul rax,112
    add rax,[rbx+CTX_CLIPSTACK]
    mov rcx,[rbp-48]
    mov rdx,[rcx+FX_CLIPID]
    mov [rax],rdx
    mov rdx,[rcx+FX_CLIPLEN]
    mov [rax+8],rdx
    xor ecx,ecx
.copyloop:
    cmp rcx,10
    jae .copied
    mov rdx,[rbp-48]
    mov rdx,[rdx+FX_MAT+rcx*8]
    mov [rax+16+rcx*8],rdx
    inc rcx
    jmp .copyloop
.copied:
    mov rcx,[rbp-72]
    mov [rax+96],rcx
    mov rcx,[rbp-48]
    mov rcx,[rcx+FX_HASBBOX]
    mov [rax+104],rcx
    inc qword [rbx+CTX_CLIPDEPTH]
    call SvgClipRecompute
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .err
    mov eax,1
    jmp .out
.none2:
    xor eax,eax
    jmp .out
.none:
    xor eax,eax
    jmp .out2
.badbbox:
    mov eax,4
    mov edx,6
    call SvgSetErr
    jmp .err
.toodeep:
    xor eax,eax
    mov edx,3
    call SvgSetErr
.err:
    mov rax,-1
.out:
    mov r12,rax
    mov rax,[rbp-56]
    mov [rbx+CTX_POS],rax
    mov rax,[rbp-64]
    mov [rbx+CTX_CURSLOTS],rax
    mov rax,r12
.out2:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgClipPop : depile un niveau, reconstruit le masque parent
SvgClipPop:
    cmp qword [rbx+CTX_CLIPDEPTH],0
    je .done
    dec qword [rbx+CTX_CLIPDEPTH]
    cmp qword [rbx+CTX_CLIPDEPTH],0
    je .done
    jmp SvgClipRecompute
.done:
    ret

; ---- filtre feGaussianBlur ----
; SvgParseFilter : rcx=Fx -> eax 1 pret (sigma/region dans Fx),
; 0 pas de filtre (reference invalide ignoree), -1 non supporte (detail 6)
SvgParseFilter:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,640
    ; -48 Fx -56 pos -64 curslots -72 id ptr -80 id len -88 chaine n
    ; -96 href ptr -104 href len -112 primitif trouve -120 selfclose
    ; -128 sigma2x -136 sigma2y -144 resultat prec ptr -152 len
    ; -160 filterUnits set -168 filterUnits (0 bbox 1 user)
    ; -176 primUnits set -184 primUnits (0 user 1 bbox)
    ; champs x y w h : valeur -456+8i pct -488+8i set -520+8i
    ; visites -368+8i ; -192 profondeur scan -200 in ptr -208 in len
    ; -216 resultat courant ptr -224 len
    mov [rbp-48],rcx
    mov rax,[rbx+CTX_POS]
    mov [rbp-56],rax
    mov rax,[rbx+CTX_CURSLOTS]
    mov [rbp-64],rax
    mov rax,[rcx+FX_FILTERID]
    mov [rbp-72],rax
    mov rax,[rcx+FX_FILTERLEN]
    mov [rbp-80],rax
    mov qword [rbp-88],0
    mov qword [rbp-112],0
    xorpd xmm0,xmm0
    movsd [rbp-128],xmm0
    movsd [rbp-136],xmm0
    mov qword [rbp-144],0
    mov qword [rbp-152],0
    mov qword [rbp-160],0
    mov qword [rbp-168],0
    mov qword [rbp-176],0
    mov qword [rbp-184],0
    xor ecx,ecx
.initloop:
    cmp rcx,4
    jae .chainloop
    lea rax,[rbp-520]
    mov qword [rax+rcx*8],0
    inc rcx
    jmp .initloop
.chainloop:
    cmp qword [rbp-88],8
    jae .chaindone
    mov edx,4096
    call SvgBudgetCharge
    test eax,eax
    jz .unsupported
    mov rcx,[rbp-72]
    mov rdx,[rbp-80]
    call SvgFindId
    cmp rax,-1
    je .notfound
    xor ecx,ecx
.cycleloop:
    cmp rcx,[rbp-88]
    jae .cycleok
    lea rdx,[rbp-368]
    cmp rax,[rdx+rcx*8]
    je .chaindone
    inc rcx
    jmp .cycleloop
.cycleok:
    mov rcx,[rbp-88]
    lea rdx,[rbp-368]
    mov [rdx+rcx*8],rax
    inc qword [rbp-88]
    call SvgParseDefTag
    test eax,eax
    jnz .notfound
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_filter]
    call SvgStrEqCI
    test eax,eax
    jz .notfilter
    mov rax,[rbx+CTX_SELFCLOSE]
    mov [rbp-120],rax
    mov qword [rbp-96],0
    mov qword [rbp-104],0
    mov eax,SL_HREF
    call SvgSlotVal
    test rax,rax
    jz .attrs
    mov rcx,rax
    call SvgTrim
    cmp rdx,2
    jb .attrs
    cmp byte [rcx],'#'
    jne .attrs
    inc rcx
    dec rdx
    mov [rbp-96],rcx
    mov [rbp-104],rdx
.attrs:
    xor r12d,r12d
.attrloop:
    cmp r12,4
    jae .attrdone
    lea rax,[rbp-520]
    cmp qword [rax+r12*8],0
    jne .attrnext
    lea eax,[r12+SL_X]
    xorpd xmm0,xmm0
    call SvgSlotNumber
    test eax,eax
    jz .attrnext
    lea rax,[rbp-456]
    movsd [rax+r12*8],xmm0
    lea rax,[rbp-488]
    mov [rax+r12*8],rdx
    lea rax,[rbp-520]
    mov qword [rax+r12*8],1
.attrnext:
    inc r12
    jmp .attrloop
.attrdone:
    cmp qword [rbp-160],0
    jne .primunits
    mov eax,SL_FILTERUNITS
    lea r8,[svg_s_userspace]
    call SvgSlotStrEq
    test eax,eax
    jnz .funitsuser
    mov eax,SL_FILTERUNITS
    lea r8,[svg_s_bboxunits]
    call SvgSlotStrEq
    test eax,eax
    jz .primunits
    mov qword [rbp-160],1
    mov qword [rbp-168],0
    jmp .primunits
.funitsuser:
    mov qword [rbp-160],1
    mov qword [rbp-168],1
.primunits:
    cmp qword [rbp-176],0
    jne .scan
    mov eax,SL_PRIMUNITS
    lea r8,[svg_s_bboxunits]
    call SvgSlotStrEq
    test eax,eax
    jnz .punitsbbox
    mov eax,SL_PRIMUNITS
    lea r8,[svg_s_userspace]
    call SvgSlotStrEq
    test eax,eax
    jz .scan
    mov qword [rbp-176],1
    mov qword [rbp-184],0
    jmp .scan
.punitsbbox:
    mov qword [rbp-176],1
    mov qword [rbp-184],1
.scan:
    cmp qword [rbp-112],0
    jne .next
    cmp qword [rbp-120],0
    jne .next
    mov qword [rbp-192],1
.scanloop:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .unsupported
    mov edx,1024
    call SvgBudgetCharge
    test eax,eax
    jz .unsupported
    call SvgFindNextTag
    test eax,eax
    jz .next
    mov rax,[rbx+CTX_DEFSOTS]
    mov [rbx+CTX_CURSLOTS],rax
    mov rcx,rax
    call SvgClearSlots
    call SvgParseTag
    cmp eax,1
    je .scanloop
    cmp eax,2
    je .unsupported
    cmp qword [rbx+CTX_ENDTAG],0
    jne .scanend
    cmp qword [rbp-192],1
    jne .scandepth
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_feblur]
    call SvgStrEqCI
    test eax,eax
    jnz .blur
    ; autre primitive fe* ?
    cmp qword [rbx+CTX_NAMELEN],2
    jb .scandepth
    mov rax,[rbx+CTX_NAMEPTR]
    movzx eax,word [rax]
    or eax,0x2020
    cmp eax,0x6566             ; "fe" petit-boutiste
    je .unsupported
    jmp .scandepth
.scanend:
    dec qword [rbp-192]
    jnz .scanloop
    jmp .next
.scandepth:
    cmp qword [rbx+CTX_SELFCLOSE],0
    jne .scanloop
    inc qword [rbp-192]
    cmp qword [rbp-192],512
    ja .unsupported
    jmp .scanloop
.blur:
    mov qword [rbp-112],1
    ; in : absent / SourceGraphic (premier) / resultat precedent
    mov eax,SL_IN
    call SvgSlotVal
    test rax,rax
    jz .inok
    mov rcx,rax
    call SvgTrim
    mov [rbp-200],rcx
    mov [rbp-208],rdx
    lea r8,[svg_s_sourcegraphic]
    call SvgStrEqCI
    test eax,eax
    jnz .inok
    cmp qword [rbp-144],0
    je .unsupported
    mov rcx,[rbp-200]
    mov rdx,[rbp-208]
    cmp rdx,[rbp-152]
    jne .unsupported
    xor ecx,ecx
.incmp:
    cmp rcx,[rbp-208]
    jae .inok
    mov rax,[rbp-200]
    movzx eax,byte [rax+rcx]
    mov rdx,[rbp-144]
    cmp al,[rdx+rcx]
    jne .unsupported
    inc rcx
    jmp .incmp
.inok:
    mov eax,SL_EDGEMODE
    call SvgSlotVal
    test rax,rax
    jz .stddev
    mov rcx,rax
    call SvgTrim
    lea r8,[svg_s_duplicate]
    call SvgStrEqCI
    test eax,eax
    jz .unsupported
.stddev:
    mov qword [rbp-216],0
    mov qword [rbp-224],0
    mov eax,SL_RESULT
    call SvgSlotVal
    test rax,rax
    jz .stddev2
    mov rcx,rax
    call SvgTrim
    mov [rbp-216],rcx
    mov [rbp-224],rdx
.stddev2:
    mov eax,SL_STDDEV
    call SvgSlotVal
    test rax,rax
    jz .blurdone
    mov [rbx+CTX_VPTR],rax
    lea rax,[rax+rdx]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseNumber
    test eax,eax
    jz .blurdone
    movsd xmm0,[rbx+CTX_NUM]
    xorpd xmm1,xmm1
    maxsd xmm0,xmm1
    movsd [rbp-232],xmm0       ; sx
    movsd [rbp-240],xmm0       ; sy defaut = sx
    call SvgSkipSepV
    call SvgParseNumber
    test eax,eax
    jz .sigmasq
    movsd xmm0,[rbx+CTX_NUM]
    xorpd xmm1,xmm1
    maxsd xmm0,xmm1
    movsd [rbp-240],xmm0
.sigmasq:
    movsd xmm0,[rbp-232]
    mulsd xmm0,xmm0
    addsd xmm0,[rbp-128]
    movsd [rbp-128],xmm0
    movsd xmm0,[rbp-240]
    mulsd xmm0,xmm0
    addsd xmm0,[rbp-136]
    movsd [rbp-136],xmm0
.blurdone:
    mov rax,[rbp-216]
    mov [rbp-144],rax
    mov rax,[rbp-224]
    mov [rbp-152],rax
    jmp .scandepth
.next:
    cmp qword [rbp-96],0
    je .chaindone
    mov rax,[rbp-96]
    mov [rbp-72],rax
    mov rax,[rbp-104]
    mov [rbp-80],rax
    jmp .chainloop
.notfound:
    cmp qword [rbp-88],0
    je .nofilter
    jmp .chaindone
.notfilter:
    cmp qword [rbp-88],1
    je .nofilter
    jmp .chaindone
.chaindone:
    ; sigma utilisateur
    movsd xmm0,[rbp-128]
    sqrtsd xmm0,xmm0
    movsd [rbp-232],xmm0       ; sx
    movsd xmm0,[rbp-136]
    sqrtsd xmm0,xmm0
    movsd [rbp-240],xmm0       ; sy
    cmp qword [rbp-184],1
    jne .sigmadev
    ; primitiveUnits objectBoundingBox
    mov rax,[rbp-48]
    cmp qword [rax+FX_HASBBOX],0
    je .sigmapct
    movsd xmm0,[rbp-232]
    mulsd xmm0,[rax+FX_BBOX+16]
    movsd [rbp-232],xmm0
    movsd xmm0,[rbp-240]
    mulsd xmm0,[rax+FX_BBOX+24]
    movsd [rbp-240],xmm0
    jmp .sigmadev
.sigmapct:
    movsd xmm0,[rbp-232]
    mulsd xmm0,[rbx+CTX_PCTW]
    movsd [rbp-232],xmm0
    movsd xmm0,[rbp-240]
    mulsd xmm0,[rbx+CTX_PCTH]
    movsd [rbp-240],xmm0
.sigmadev:
    ; sigma device axe-aligne : sqrt((a sx)^2+(c sy)^2), sqrt((b sx)^2+(d sy)^2)
    mov rax,[rbp-48]
    movsd xmm0,[rax+FX_MAT]
    mulsd xmm0,[rbp-232]
    mulsd xmm0,xmm0
    movsd xmm1,[rax+FX_MAT+16]
    mulsd xmm1,[rbp-240]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    mov eax,4096
    cvtsi2sd xmm1,eax
    minsd xmm0,xmm1
    mov rax,[rbp-48]
    movsd [rax+FX_SIGMAX],xmm0
    movsd xmm0,[rax+FX_MAT+8]
    mulsd xmm0,[rbp-232]
    mulsd xmm0,xmm0
    movsd xmm1,[rax+FX_MAT+24]
    mulsd xmm1,[rbp-240]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    mov eax,4096
    cvtsi2sd xmm1,eax
    minsd xmm0,xmm1
    mov rax,[rbp-48]
    movsd [rax+FX_SIGMAY],xmm0
    ; region : defauts -10% -10% 120% 120%
    xor r12d,r12d
.regdefloop:
    cmp r12,4
    jae .regdefdone
    lea rax,[rbp-520]
    cmp qword [rax+r12*8],0
    jne .regdefnext
    mov eax,-10
    cmp r12,2
    jb .regdefstore
    mov eax,120
.regdefstore:
    cvtsi2sd xmm0,eax
    lea rax,[rbp-456]
    movsd [rax+r12*8],xmm0
    lea rax,[rbp-488]
    mov qword [rax+r12*8],1
.regdefnext:
    inc r12
    jmp .regdefloop
.regdefdone:
    mov rax,[rbp-48]
    mov qword [rax+FX_REGIONFULL],0
    mov qword [rax+FX_REGIONEMPTY],0
    cmp qword [rbp-168],1
    je .regionuser
    cmp qword [rax+FX_HASBBOX],0
    je .regionfull
    ; fractions bbox -> rect utilisateur dans -248..-272 (rx ry rw rh)
    xor r12d,r12d
.regbboxloop:
    cmp r12,4
    jae .regionrect
    lea rax,[rbp-456]
    movsd xmm0,[rax+r12*8]
    lea rax,[rbp-488]
    cmp qword [rax+r12*8],0
    je .regbboxplain
    divsd xmm0,[svg_d100]
.regbboxplain:
    mov rax,[rbp-48]
    test r12,1
    jnz .regbboxy
    mulsd xmm0,[rax+FX_BBOX+16]
    cmp r12,0
    jne .regbboxstore
    addsd xmm0,[rax+FX_BBOX]
    jmp .regbboxstore
.regbboxy:
    mulsd xmm0,[rax+FX_BBOX+24]
    cmp r12,1
    jne .regbboxstore
    addsd xmm0,[rax+FX_BBOX+8]
.regbboxstore:
    lea rax,[rbp-280]
    movsd [rax+r12*8],xmm0
    inc r12
    jmp .regbboxloop
.regionuser:
    xor r12d,r12d
.reguserloop:
    cmp r12,4
    jae .regionrect
    lea rax,[rbp-456]
    movsd xmm0,[rax+r12*8]
    lea rax,[rbp-488]
    cmp qword [rax+r12*8],0
    je .reguserstore
    divsd xmm0,[svg_d100]
    test r12,1
    jnz .regusery
    mulsd xmm0,[rbx+CTX_PCTW]
    jmp .reguserstore
.regusery:
    mulsd xmm0,[rbx+CTX_PCTH]
.reguserstore:
    lea rax,[rbp-280]
    movsd [rax+r12*8],xmm0
    inc r12
    jmp .reguserloop
.regionfull:
    mov rax,[rbp-48]
    mov qword [rax+FX_REGIONFULL],1
    jmp .ready
.regionrect:
    xorpd xmm1,xmm1
    movsd xmm0,[rbp-280+16]
    comisd xmm1,xmm0
    jae .regionempty
    movsd xmm0,[rbp-280+24]
    comisd xmm1,xmm0
    jae .regionempty
    ; coins -> device
    xor r12d,r12d
.cornerloop:
    cmp r12,4
    jae .ready
    movsd xmm0,[rbp-280]       ; rx
    cmp r12,1
    je .corneraddx
    cmp r12,2
    jne .cornerx
.corneraddx:
    addsd xmm0,[rbp-280+16]
.cornerx:
    movsd xmm1,[rbp-280+8]     ; ry
    cmp r12,2
    jb .cornery
    addsd xmm1,[rbp-280+24]
.cornery:
    mov rax,[rbp-48]
    movsd xmm2,[rax+FX_MAT]
    mulsd xmm2,xmm0
    movsd xmm3,[rax+FX_MAT+16]
    mulsd xmm3,xmm1
    addsd xmm2,xmm3
    addsd xmm2,[rax+FX_MAT+32]
    movsd xmm3,[rax+FX_MAT+8]
    mulsd xmm3,xmm0
    movsd xmm4,[rax+FX_MAT+24]
    mulsd xmm4,xmm1
    addsd xmm3,xmm4
    addsd xmm3,[rax+FX_MAT+40]
    lea rax,[rax+FX_REGIONPTS]
    movsd [rax+r12*8],xmm2
    movsd [rax+r12*8+32],xmm3
    inc r12
    jmp .cornerloop
.regionempty:
    mov rax,[rbp-48]
    mov qword [rax+FX_REGIONEMPTY],1
.ready:
    mov eax,1
    jmp .out
.nofilter:
    xor eax,eax
    jmp .out
.unsupported:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .unsup2
    mov eax,4
    mov edx,6
    call SvgSetErr
.unsup2:
    mov rax,-1
.out:
    mov r12,rax
    mov rax,[rbp-56]
    mov [rbx+CTX_POS],rax
    mov rax,[rbp-64]
    mov [rbx+CTX_CURSLOTS],rax
    mov rax,r12
    add rsp,640
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret
; SvgRegionMask : rcx=Fx ; masque region (non dilate) dans CTX_CLIPTEMP
SvgRegionMask:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,32
    mov r12,rcx
    mov qword [rbx+CTX_NPTS2],4
    mov qword [rbx+CTX_NSUB2],1
    mov rax,[rbx+CTX_SUB2]
    mov dword [rax],0
    mov dword [rax+4],4
    mov dword [rax+8],1
    xor ecx,ecx
.ptloop:
    cmp rcx,4
    jae .raster
    mov rax,rcx
    shl rax,4
    add rax,[rbx+CTX_PTS2]
    mov rdx,[r12+FX_REGIONPTS+rcx*8]
    mov [rax],rdx
    mov rdx,[r12+FX_REGIONPTS+32+rcx*8]
    mov [rax+8],rdx
    inc rcx
    jmp .ptloop
.raster:
    mov qword [rbx+CTX_RASTERULE],0
    mov qword [rbx+CTX_PAINTMODE],0
    mov qword [rbx+CTX_RASTERCOMP],0
    mov qword [rbx+CTX_RASTERBITS],1
    mov qword [rbx+CTX_RASTERZERO],1
    mov qword [rbx+CTX_USECLIPMASK],0
    mov rax,[rbx+CTX_CLIPTEMP]
    mov [rbx+CTX_BITSDST],rax
    call SvgRaster
    mov qword [rbx+CTX_RASTERCOMP],1
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgBoxBlurAxis : eax=axe (0 horizontal, 1 vertical), xmm0=sigma dev
; 3 boites approche gaussienne, bords dupliques, sur CTX_ISO.
SvgBoxBlurAxis:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,192
    ; -48 axe -56 sigma -64 wl -72 wu -80 m -88 passe -96 rayon
    ; -104 n (longueur ligne) -112 lignes -120 ligne -192 sommes[4] doubles
    ; -160 inv largeur fenetre (double)
    mov [rbp-48],rax
    movsd [rbp-56],xmm0
    movsd xmm1,[svg_d05]
    comisd xmm1,xmm0
    jae .done
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    shr rax,2
    add rax,1024
    mov rdx,rax
    call SvgBudgetCharge
    test eax,eax
    jz .done
    ; wl = plus grand impair <= sqrt(4 sigma^2+1)
    movsd xmm0,[rbp-56]
    mulsd xmm0,xmm0
    mulsd xmm0,[svg_d4]
    addsd xmm0,[svg_d1]
    sqrtsd xmm0,xmm0
    cvttsd2si rax,xmm0
    test rax,1
    jnz .wlok
    dec rax
.wlok:
    cmp rax,1
    jae .wlok2
    mov eax,1
.wlok2:
    mov [rbp-64],rax
    add rax,2
    mov [rbp-72],rax
    ; m = round((12s^2-3wl^2-12wl-3)/(-4wl-4))
    movsd xmm0,[rbp-56]
    mulsd xmm0,xmm0
    mov eax,12
    cvtsi2sd xmm1,eax
    mulsd xmm0,xmm1
    mov rax,[rbp-64]
    cvtsi2sd xmm1,eax
    movsd xmm2,xmm1
    mulsd xmm2,xmm1
    mov eax,3
    cvtsi2sd xmm3,eax
    mulsd xmm2,xmm3
    subsd xmm0,xmm2
    mov eax,12
    cvtsi2sd xmm2,eax
    mulsd xmm2,xmm1
    subsd xmm0,xmm2
    subsd xmm0,[svg_d4]
    addsd xmm0,[svg_d1]
    mov eax,-4
    cvtsi2sd xmm1,eax
    mov rax,[rbp-64]
    cvtsi2sd xmm2,eax
    mulsd xmm1,xmm2
    subsd xmm1,[svg_d4]
    divsd xmm0,xmm1
    addsd xmm0,[svg_d05]
    cvttsd2si rax,xmm0
    test rax,rax
    jns .mok
    xor eax,eax
.mok:
    cmp rax,3
    jbe .mok2
    mov eax,3
.mok2:
    mov [rbp-80],rax
    cmp qword [rbp-48],0
    jne .vertdims
    mov rax,[rbx+CTX_OUTW]
    mov [rbp-104],rax
    mov rax,[rbx+CTX_OUTH]
    mov [rbp-112],rax
    jmp .passes
.vertdims:
    mov rax,[rbx+CTX_OUTH]
    mov [rbp-104],rax
    mov rax,[rbx+CTX_OUTW]
    mov [rbp-112],rax
.passes:
    mov qword [rbp-88],0
.passloop:
    cmp qword [rbp-88],3
    jae .done
    mov rax,[rbp-88]
    cmp rax,[rbp-80]
    jae .usewu
    mov rax,[rbp-64]
    jmp .radius
.usewu:
    mov rax,[rbp-72]
.radius:
    dec rax
    shr rax,1
    mov [rbp-96],rax           ; rayon
    test rax,rax
    jz .passnext
    lea rax,[rax*2+1]
    cvtsi2sd xmm0,eax
    movsd xmm1,[svg_d1]
    divsd xmm1,xmm0
    movsd [rbp-160],xmm1
    mov qword [rbp-120],0
.lineloop:
    mov rax,[rbp-120]
    cmp rax,[rbp-112]
    jae .passnext
    ; copier la ligne dans BLURTMP
    xor r12d,r12d
.copyloop:
    cmp r12,[rbp-104]
    jae .copydone
    cmp qword [rbp-48],0
    jne .copyvert
    mov rax,[rbp-120]
    imul rax,[rbx+CTX_OUTW]
    add rax,r12
    jmp .copyidx
.copyvert:
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,[rbp-120]
.copyidx:
    shl rax,4
    add rax,[rbx+CTX_ISO]
    mov rcx,r12
    shl rcx,4
    add rcx,[rbx+CTX_BLURTMP]
    mov rdx,[rax]
    mov [rcx],rdx
    mov rdx,[rax+8]
    mov [rcx+8],rdx
    inc r12
    jmp .copyloop
.copydone:
    ; sommes initiales fenetre centree en 0, indices bornes
    xor eax,eax
    mov [rbp-192],rax
    mov [rbp-184],rax
    mov [rbp-176],rax
    mov [rbp-168],rax
    mov r12,[rbp-96]
    neg r12                    ; i = -rayon
.initloop:
    cmp r12,[rbp-96]
    jg .initdone
    mov rax,r12
    test rax,rax
    js .initnext               ; hors canvas : transparent (pas duplique)
    cmp rax,[rbp-104]
    jae .initnext
.initidx:
    shl rax,4
    add rax,[rbx+CTX_BLURTMP]
    xor ecx,ecx
.initchan:
    cmp rcx,4
    jae .initnext
    movss xmm0,[rax+rcx*4]
    cvtss2sd xmm0,xmm0
    lea rdx,[rbp-192]
    movsd xmm1,[rdx+rcx*8]
    addsd xmm1,xmm0
    movsd [rdx+rcx*8],xmm1
    inc rcx
    jmp .initchan
.initnext:
    inc r12
    jmp .initloop
.initdone:
    xor r12d,r12d              ; x
.xloop:
    cmp r12,[rbp-104]
    jae .linedone
    ; ecrire moyenne
    cmp qword [rbp-48],0
    jne .writevert
    mov rax,[rbp-120]
    imul rax,[rbx+CTX_OUTW]
    add rax,r12
    jmp .writeidx
.writevert:
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,[rbp-120]
.writeidx:
    shl rax,4
    add rax,[rbx+CTX_ISO]
    xor ecx,ecx
.writechan:
    cmp rcx,4
    jae .slide
    lea rdx,[rbp-192]
    movsd xmm0,[rdx+rcx*8]
    mulsd xmm0,[rbp-160]
    cvtsd2ss xmm0,xmm0
    movss [rax+rcx*4],xmm0
    inc rcx
    jmp .writechan
.slide:
    ; somme += src[borne(x+rayon+1)] - src[borne(x-rayon)]
    mov rax,r12
    add rax,[rbp-96]
    inc rax
    xor r14d,r14d
    cmp rax,[rbp-104]
    jae .addidx
    mov r14d,1
.addidx:
    shl rax,4
    add rax,[rbx+CTX_BLURTMP]
    mov r13,rax
    mov rax,r12
    sub rax,[rbp-96]
    xor r15d,r15d
    test rax,rax
    js .subidx
    mov r15d,1
.subidx:
    shl rax,4
    add rax,[rbx+CTX_BLURTMP]
    xor ecx,ecx
.slidechan:
    cmp rcx,4
    jae .xnext
    xorpd xmm0,xmm0
    test r14d,r14d
    jz .slideadd0
    movss xmm0,[r13+rcx*4]
    cvtss2sd xmm0,xmm0
.slideadd0:
    xorpd xmm1,xmm1
    test r15d,r15d
    jz .slidesub0
    movss xmm1,[rax+rcx*4]
    cvtss2sd xmm1,xmm1
.slidesub0:
    subsd xmm0,xmm1
    lea rdx,[rbp-192]
    movsd xmm1,[rdx+rcx*8]
    addsd xmm1,xmm0
    movsd [rdx+rcx*8],xmm1
    inc rcx
    jmp .slidechan
.xnext:
    inc r12
    jmp .xloop
.linedone:
    inc qword [rbp-120]
    jmp .lineloop
.passnext:
    inc qword [rbp-88]
    jmp .passloop
.done:
    add rsp,192
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgBlurIso : rcx=Fx ; zero hors region puis flou separable
SvgBlurIso:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,32
    mov r12,rcx
    cmp qword [r12+FX_REGIONEMPTY],0
    jne .done
    cmp qword [r12+FX_REGIONFULL],0
    jne .blur
    mov rcx,r12
    call SvgRegionMask
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    mov rcx,[rbx+CTX_CLIPTEMP]
    mov rdx,[rbx+CTX_ISO]
    xor r8d,r8d
.zeroloop:
    cmp r8,rax
    jae .blur
    cmp word [rcx+r8*2],0
    jne .zeronext
    mov r9,r8
    shl r9,4
    mov qword [rdx+r9],0
    mov qword [rdx+r9+8],0
.zeronext:
    inc r8
    jmp .zeroloop
.blur:
    xor eax,eax
    movsd xmm0,[r12+FX_SIGMAX]
    call SvgBoxBlurAxis
    mov eax,1
    movsd xmm0,[r12+FX_SIGMAY]
    call SvgBoxBlurAxis
.done:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgCompositeIso : rcx=Fx ; ISO source-over dans ACCUM, masque par
; clip courant et region (dilatee 1 px, comme librsvg/cairo)
SvgCompositeIso:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,64
    ; -48 Fx -56 y -64 x
    mov [rbp-48],rcx
    cmp qword [rcx+FX_REGIONEMPTY],0
    jne .done
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    shr rax,2
    add rax,1024
    mov rdx,rax
    call SvgBudgetCharge
    test eax,eax
    jz .done
    mov rax,[rbp-48]
    cmp qword [rax+FX_REGIONFULL],0
    jne .comp
    mov rcx,rax
    call SvgRegionMask
    ; dilatation 1 px : copie CLIPTEMP -> SAMPLES puis OR voisins
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    mov rcx,[rbx+CTX_CLIPTEMP]
    mov rdx,[rbx+CTX_SAMPLES]
    xor r8d,r8d
.copyloop:
    cmp r8,rax
    jae .dilate
    movzx r9d,word [rcx+r8*2]
    mov [rdx+r8*2],r9w
    inc r8
    jmp .copyloop
.dilate:
    mov qword [rbp-56],0
.dily:
    mov rax,[rbp-56]
    cmp rax,[rbx+CTX_OUTH]
    jae .comp
    mov qword [rbp-64],0
.dilx:
    mov rax,[rbp-64]
    cmp rax,[rbx+CTX_OUTW]
    jae .dilynext
    mov rax,[rbp-56]
    imul rax,[rbx+CTX_OUTW]
    add rax,[rbp-64]
    mov rcx,[rbx+CTX_SAMPLES]
    movzx r8d,word [rcx+rax*2]
    cmp qword [rbp-64],0
    je .dilleft
    movzx r9d,word [rcx+rax*2-2]
    or r8d,r9d
.dilleft:
    mov rax,[rbp-64]
    inc rax
    cmp rax,[rbx+CTX_OUTW]
    jae .dilright
    mov rax,[rbp-56]
    imul rax,[rbx+CTX_OUTW]
    add rax,[rbp-64]
    movzx r9d,word [rcx+rax*2+2]
    or r8d,r9d
.dilright:
    cmp qword [rbp-56],0
    je .dilup
    mov rax,[rbp-56]
    dec rax
    imul rax,[rbx+CTX_OUTW]
    add rax,[rbp-64]
    movzx r9d,word [rcx+rax*2]
    or r8d,r9d
.dilup:
    mov rax,[rbp-56]
    inc rax
    cmp rax,[rbx+CTX_OUTH]
    jae .dildown
    mov rax,[rbp-56]
    inc rax
    imul rax,[rbx+CTX_OUTW]
    add rax,[rbp-64]
    movzx r9d,word [rcx+rax*2]
    or r8d,r9d
.dildown:
    mov rax,[rbp-56]
    imul rax,[rbx+CTX_OUTW]
    add rax,[rbp-64]
    mov rcx,[rbx+CTX_CLIPTEMP]
    mov [rcx+rax*2],r8w
    inc qword [rbp-64]
    jmp .dilx
.dilynext:
    inc qword [rbp-56]
    jmp .dily
.comp:
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    mov r12,rax                ; pixels
    xor r13d,r13d
.comploop:
    cmp r13,r12
    jae .done
    mov r8d,0xFFFF
    cmp qword [rbx+CTX_CLIPDEPTH],0
    je .maskregion
    mov rcx,[rbx+CTX_CLIPMASK]
    movzx r8d,word [rcx+r13*2]
.maskregion:
    mov rax,[rbp-48]
    cmp qword [rax+FX_REGIONFULL],0
    jne .maskhave
    mov rcx,[rbx+CTX_CLIPTEMP]
    movzx eax,word [rcx+r13*2]
    and r8d,eax
.maskhave:
    test r8d,r8d
    jz .compnext
    popcnt eax,r8d
    cvtsi2ss xmm0,eax
    mov eax,16
    cvtsi2ss xmm1,eax
    divss xmm0,xmm1            ; alpha masque
    mov rax,r13
    shl rax,4
    mov rcx,[rbx+CTX_ISO]
    lea rcx,[rcx+rax]          ; src premult
    movss xmm2,[rcx+12]
    mulss xmm2,xmm0            ; a effectif
    movss xmm1,[svg_f1]
    subss xmm1,xmm2            ; 1-a
    mov rdx,[rbx+CTX_ACCUM]
    lea rdx,[rdx+rax]          ; dst
    xor ecx,ecx
    mov r14,rcx
    ; rcx ecrase : recharger src dans r14
    mov rax,r13
    shl rax,4
    mov r14,[rbx+CTX_ISO]
    add r14,rax
.chanloop:
    cmp rcx,3
    jae .compa
    movss xmm3,[r14+rcx*4]
    mulss xmm3,xmm0
    movss xmm4,[rdx+rcx*4]
    mulss xmm4,xmm1
    addss xmm3,xmm4
    movss [rdx+rcx*4],xmm3
    inc rcx
    jmp .chanloop
.compa:
    movss xmm4,[rdx+12]
    mulss xmm4,xmm1
    addss xmm4,xmm2
    movss [rdx+12],xmm4
.compnext:
    inc r13
    jmp .comploop
.done:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgBeginFx : rcx=Fx -> eax 0 ok / -1 erreur
SvgBeginFx:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,32
    mov r12,rcx
    cmp qword [r12+FX_FILTERID],0
    je .clip
    mov rcx,r12
    call SvgParseFilter
    cmp eax,-1
    je .err
    test eax,eax
    jz .clip
    cmp qword [rbx+CTX_FILTERDEPTH],0
    jne .nested
    ; isolation : zero ISO, accum -> ISO, clip ancetre suspendu
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    shl rax,4
    mov rcx,[rbx+CTX_ISO]
    xor edx,edx
.zeroloop:
    cmp rdx,rax
    jae .zerodone
    mov qword [rcx+rdx],0
    add rdx,8
    jmp .zeroloop
.zerodone:
    mov rax,[rbx+CTX_ACCUM]
    mov [r12+FX_SAVEDACCUM],rax
    mov rax,[rbx+CTX_ISO]
    mov [rbx+CTX_ACCUM],rax
    mov qword [rbx+CTX_FILTERDEPTH],1
    mov rax,[rbx+CTX_CLIPDEPTH]
    mov [r12+FX_SAVEDCLIPDEPTH],rax
    mov qword [rbx+CTX_CLIPDEPTH],0
    mov qword [r12+FX_FILTERACTIVE],1
    xor eax,eax
    jmp .out
.clip:
    mov rcx,r12
    call SvgClipPushFx
    cmp eax,-1
    je .err
    mov [r12+FX_CLIPPUSHED],rax
    xor eax,eax
    jmp .out
.nested:
    mov eax,4
    mov edx,6
    call SvgSetErr
.err:
    mov rax,-1
.out:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgEndFx : rcx=Fx
SvgEndFx:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,32
    mov r12,rcx
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .errpath
    cmp qword [r12+FX_FILTERACTIVE],0
    je .cliponly
    mov rcx,r12
    call SvgBlurIso
    mov rax,[r12+FX_SAVEDACCUM]
    mov [rbx+CTX_ACCUM],rax
    mov qword [rbx+CTX_FILTERDEPTH],0
    mov rax,[r12+FX_SAVEDCLIPDEPTH]
    mov [rbx+CTX_CLIPDEPTH],rax
    cmp rax,0
    je .ownclip
    call SvgClipRecompute
.ownclip:
    mov rcx,r12
    call SvgClipPushFx
    cmp eax,-1
    je .done
    mov [r12+FX_CLIPPUSHED],rax
    mov rcx,r12
    call SvgCompositeIso
    cmp qword [r12+FX_CLIPPUSHED],0
    je .done
    call SvgClipPop
    jmp .done
.cliponly:
    cmp qword [r12+FX_CLIPPUSHED],0
    je .done
    call SvgClipPop
    jmp .done
.errpath:
    cmp qword [r12+FX_FILTERACTIVE],0
    je .errclip
    mov rax,[r12+FX_SAVEDACCUM]
    mov [rbx+CTX_ACCUM],rax
    mov qword [rbx+CTX_FILTERDEPTH],0
    mov rax,[r12+FX_SAVEDCLIPDEPTH]
    mov [rbx+CTX_CLIPDEPTH],rax
.errclip:
    cmp qword [r12+FX_CLIPPUSHED],0
    je .done
    cmp qword [rbx+CTX_CLIPDEPTH],0
    je .done
    dec qword [rbx+CTX_CLIPDEPTH]
.done:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; ---- stroke-dasharray / dashoffset ----
; SvgDashCopy : rcx=src, rdx=dst, r8=octets (multiple de 8)
SvgDashCopy:
    push rsi
    push rdi
    mov rsi,rcx
    mov rdi,rdx
    mov rcx,r8
    shr rcx,3
    cld
    rep movsq
    pop rdi
    pop rsi
    ret

; SvgDashRestore : P restaure depuis GEOMSAVE (apres mode 1)
SvgDashRestore:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov rcx,[rbx+CTX_GEOMSAVE]
    mov rdx,[rbx+CTX_PTS]
    mov r8,[rbx+CTX_DASHSAVENPTS]
    shl r8,4
    call SvgDashCopy
    mov rcx,[rbx+CTX_GEOMSAVE]
    add rcx,SVG_MAX_PTS*16
    mov rdx,[rbx+CTX_SUB]
    mov r8,[rbx+CTX_DASHSAVENSUB]
    shl r8,4
    call SvgDashCopy
    mov rax,[rbx+CTX_DASHSAVENPTS]
    mov [rbx+CTX_NPTS],rax
    mov rax,[rbx+CTX_DASHSAVENSUB]
    mov [rbx+CTX_NSUB],rax
    mov rax,[rbx+CTX_DASHSAVETOT]
    mov [rbx+CTX_TOTPTS],rax
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgDashPrepare : parse le motif de l'etat, decoupe P en sous-chemins
; "on" si besoin. CTX_DASHMODE : 0 plein, 1 P decoupe (restaurer
; apres), 2 plein a alpha module (motif trop fin, DASHDUTY).
SvgDashPrepare:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,320
    ; -48 total -56 period -64 onsum -72 eps -80 steps -88 subidx
    ; -96 segidx -104 segcount -112 x0 -120 y0 -128 dx -136 dy
    ; -144 seglen -152 segpos -160 remaining -168 idx -176 open
    ; -184 start -192 count -200 closed -208 tmp -216 step -224 t
    ; -232 nvals -240 fmod a -248 fmod b
    mov qword [rbx+CTX_DASHMODE],0
    call SvgStatePtr
    cmp qword [rax+ST_DASHPTR],0
    je .done
    mov rcx,[rax+ST_DASHPTR]
    mov [rbx+CTX_VPTR],rcx
    add rcx,[rax+ST_DASHLEN]
    mov [rbx+CTX_VEND],rcx
    mov qword [rbp-232],0
.parseloop:
    call SvgSkipSepV
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .parsedone
    cmp qword [rbp-232],32
    jae .toomany
    call SvgParseLength
    test eax,eax
    jz .done                   ; invalide : plein (regle CSS)
    movsd xmm0,[rbx+CTX_NUM]
    cmp qword [rbx+CTX_LENPCT],0
    je .valhave
    divsd xmm0,[svg_d100]
    mulsd xmm0,[rbx+CTX_DIAG]
.valhave:
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    ja .done                   ; negatif : invalide, plein
    mov rax,[rbp-232]
    lea rcx,[rbx+CTX_DASHVALS]
    movsd [rcx+rax*8],xmm0
    inc qword [rbp-232]
    jmp .parseloop
.toomany:
    mov eax,4
    mov edx,11
    call SvgSetErr
    jmp .done
.parsedone:
    cmp qword [rbp-232],0
    je .done
    ; impair : dupliquer
    test qword [rbp-232],1
    jz .period
    xor ecx,ecx
.duploop:
    cmp rcx,[rbp-232]
    jae .dupdone
    lea rax,[rbx+CTX_DASHVALS]
    mov rdx,[rax+rcx*8]
    mov r8,[rbp-232]
    lea r8,[r8+rcx]
    mov [rax+r8*8],rdx
    inc rcx
    jmp .duploop
.dupdone:
    shl qword [rbp-232],1
.period:
    xorpd xmm0,xmm0
    movsd [rbp-56],xmm0
    movsd [rbp-64],xmm0
    xor ecx,ecx
.periodloop:
    cmp rcx,[rbp-232]
    jae .perioddone
    lea rax,[rbx+CTX_DASHVALS]
    movsd xmm0,[rbp-56]
    addsd xmm0,[rax+rcx*8]
    movsd [rbp-56],xmm0
    test rcx,1
    jnz .periodnext
    movsd xmm0,[rbp-64]
    addsd xmm0,[rax+rcx*8]
    movsd [rbp-64],xmm0
.periodnext:
    inc rcx
    jmp .periodloop
.perioddone:
    xorpd xmm1,xmm1
    movsd xmm0,[rbp-56]
    comisd xmm1,xmm0
    jae .done                  ; periode nulle : plein (spec)
    mov rax,[rbp-232]
    mov [rbx+CTX_DASHN],rax
    movsd xmm0,[rbp-56]
    movsd [rbx+CTX_DASHPERIOD],xmm0
    movsd xmm0,[rbp-64]
    divsd xmm0,[rbp-56]
    movsd [rbx+CTX_DASHDUTY],xmm0
    ; longueur totale des sous-chemins P (fermeture incluse)
    xorpd xmm0,xmm0
    movsd [rbp-48],xmm0
    mov qword [rbp-88],0
.totloop:
    mov rax,[rbp-88]
    cmp rax,[rbx+CTX_NSUB]
    jae .totdone
    shl rax,4
    add rax,[rbx+CTX_SUB]
    mov r13d,[rax]
    mov r14d,[rax+4]
    mov r15d,[rax+8]
    cmp r14d,2
    jb .totnext
    mov qword [rbp-104],0
    lea rax,[r14-1]
    mov [rbp-104],rax
    test r15d,r15d
    jz .totsegs
    inc qword [rbp-104]
.totsegs:
    mov qword [rbp-96],0
.totsegloop:
    mov rax,[rbp-96]
    cmp rax,[rbp-104]
    jae .totnext
    lea rax,[r13+rax]
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd xmm0,[rax]
    movsd [rbp-112],xmm0
    movsd xmm0,[rax+8]
    movsd [rbp-120],xmm0
    mov rax,[rbp-96]
    inc rax
    cmp rax,r14
    jb .totidx
    xor eax,eax
.totidx:
    lea rax,[r13+rax]
    shl rax,4
    add rax,[rbx+CTX_PTS]
    movsd xmm0,[rax]
    subsd xmm0,[rbp-112]
    movsd xmm1,[rax+8]
    subsd xmm1,[rbp-120]
    mulsd xmm0,xmm0
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    comisd xmm0,xmm0
    jp .totsegnext             ; NaN ignore
    addsd xmm0,[rbp-48]
    movsd [rbp-48],xmm0
.totsegnext:
    inc qword [rbp-96]
    jmp .totsegloop
.totnext:
    inc qword [rbp-88]
    jmp .totloop
.totdone:
    movsd xmm0,[rbp-48]
    divsd xmm0,[rbp-56]
    mov eax,4000
    cvtsi2sd xmm1,eax
    comisd xmm1,xmm0
    jb .fine                   ; trop de motifs : plein module
    ; sauvegarde P dans GEOMSAVE
    mov rax,[rbx+CTX_NPTS]
    mov [rbx+CTX_DASHSAVENPTS],rax
    mov rax,[rbx+CTX_NSUB]
    mov [rbx+CTX_DASHSAVENSUB],rax
    mov rax,[rbx+CTX_TOTPTS]
    mov [rbx+CTX_DASHSAVETOT],rax
    mov rcx,[rbx+CTX_PTS]
    mov rdx,[rbx+CTX_GEOMSAVE]
    mov r8,[rbx+CTX_NPTS]
    shl r8,4
    call SvgDashCopy
    mov rcx,[rbx+CTX_SUB]
    mov rdx,[rbx+CTX_GEOMSAVE]
    add rdx,SVG_MAX_PTS*16
    mov r8,[rbx+CTX_NSUB]
    shl r8,4
    call SvgDashCopy
    mov qword [rbx+CTX_NPTS],0
    mov qword [rbx+CTX_NSUB],0
    mov qword [rbx+CTX_TOTPTS],0
    movsd xmm0,[rbp-56]
    movsd xmm1,[svg_d1e_9]
    mulsd xmm1,[svg_d1e_9]
    mulsd xmm0,xmm1            ; eps = periode * 1e-18 borne bas
    movsd xmm1,[svg_d1e_9]
    mulsd xmm1,xmm1
    maxsd xmm0,xmm1
    movsd [rbp-72],xmm0
    mov qword [rbp-80],0       ; steps
    mov qword [rbp-88],0       ; sous-chemin source
.subloop:
    mov rax,[rbp-88]
    cmp rax,[rbx+CTX_DASHSAVENSUB]
    jae .rebuilddone
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .rebuilddone
    shl rax,4
    add rax,[rbx+CTX_GEOMSAVE]
    add rax,SVG_MAX_PTS*16
    mov r13d,[rax]
    mov [rbp-184],r13
    mov r14d,[rax+4]
    mov [rbp-192],r14
    mov r15d,[rax+8]
    mov [rbp-200],r15
    test r14d,r14d
    jz .subnext
    cmp r14d,1
    je .single
    ; position initiale dans le motif : dashoffset mod periode
    call SvgStatePtr
    movsd xmm0,[rax+ST_DASHOFF]
    movsd [rbp-240],xmm0
    movsd xmm0,[rbp-56]
    movsd [rbp-248],xmm0
    fld qword [rbp-248]
    fld qword [rbp-240]
.fpremloop:
    fprem
    fstsw ax
    test ah,4
    jnz .fpremloop
    fstp qword [rbp-208]       ; reste (signe du dividende)
    fstp qword [rbp-240]
    movsd xmm0,[rbp-208]
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jbe .poshave
    addsd xmm0,[rbp-56]
.poshave:
    movsd [rbp-208],xmm0       ; pos dans le motif
    mov qword [rbp-168],0      ; idx
.idxloop:
    mov rax,[rbp-168]
    lea rcx,[rbx+CTX_DASHVALS]
    movsd xmm0,[rbp-208]
    comisd xmm0,[rcx+rax*8]
    jbe .idxdone               ; pos <= val : remaining = val-pos
    subsd xmm0,[rcx+rax*8]
    movsd [rbp-208],xmm0
    inc qword [rbp-168]
    mov rax,[rbp-168]
    cmp rax,[rbp-232]
    jb .idxloop
    mov qword [rbp-168],0
    jmp .idxloop
.idxdone:
    mov rax,[rbp-168]
    lea rcx,[rbx+CTX_DASHVALS]
    movsd xmm0,[rcx+rax*8]
    subsd xmm0,[rbp-208]
    movsd [rbp-160],xmm0       ; remaining
    mov qword [rbp-176],0      ; open
    lea rax,[r14-1]
    mov [rbp-104],rax
    test r15d,r15d
    jz .segs
    inc qword [rbp-104]
.segs:
    mov qword [rbp-96],0
.segloop:
    mov rax,[rbp-96]
    cmp rax,[rbp-104]
    jae .subnext
    mov r13,[rbp-184]
    lea rax,[r13+rax]
    shl rax,4
    add rax,[rbx+CTX_GEOMSAVE]
    movsd xmm0,[rax]
    movsd [rbp-112],xmm0
    movsd xmm0,[rax+8]
    movsd [rbp-120],xmm0
    mov rax,[rbp-96]
    inc rax
    cmp rax,[rbp-192]
    jb .segidx
    xor eax,eax
.segidx:
    lea rax,[r13+rax]
    shl rax,4
    add rax,[rbx+CTX_GEOMSAVE]
    movsd xmm0,[rax]
    subsd xmm0,[rbp-112]
    movsd [rbp-128],xmm0
    movsd xmm0,[rax+8]
    subsd xmm0,[rbp-120]
    movsd [rbp-136],xmm0
    movsd xmm0,[rbp-128]
    mulsd xmm0,xmm0
    movsd xmm1,[rbp-136]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    movsd [rbp-144],xmm0
    comisd xmm0,xmm0
    jp .segnext                ; segment NaN ignore
    xorpd xmm0,xmm0
    movsd [rbp-152],xmm0       ; segpos
.segwhile:
    inc qword [rbp-80]
    cmp qword [rbp-80],300000
    ja .fallback
    test qword [rbp-80],1023
    jnz .stepcheck
    mov edx,16384
    call SvgBudgetCharge
    test eax,eax
    jz .rebuilddone
.stepcheck:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .rebuilddone
    movsd xmm0,[rbp-160]
    comisd xmm0,[rbp-72]
    ja .haveremaining
    ; remaining ~ 0 : avancer dans le motif
    test qword [rbp-168],1
    jnz .advpat                ; fin de "off"
    mov rax,[rbp-168]
    lea rcx,[rbx+CTX_DASHVALS]
    xorpd xmm1,xmm1
    movsd xmm0,[rcx+rax*8]
    comisd xmm1,xmm0
    jne .advpatclose           ; fin de "on" positif : fermer le run
    ; "on" de longueur nulle : point (cap round/square le dessine)
    mov qword [rbp-176],0
    call SvgSubStart
    call .curpoint
    call SvgPtAdd
.advpatclose:
    mov qword [rbp-176],0
.advpat:
    inc qword [rbp-168]
    mov rax,[rbp-168]
    cmp rax,[rbp-232]
    jb .advhave
    mov qword [rbp-168],0
.advhave:
    mov rax,[rbp-168]
    lea rcx,[rbx+CTX_DASHVALS]
    movsd xmm0,[rcx+rax*8]
    movsd [rbp-160],xmm0
    jmp .segwhile
.haveremaining:
    movsd xmm0,[rbp-144]
    comisd xmm0,[rbp-152]
    jbe .segnext               ; segment consomme
    movsd xmm0,[rbp-144]
    subsd xmm0,[rbp-152]       ; reste du segment
    minsd xmm0,[rbp-160]
    movsd [rbp-216],xmm0       ; step
    test qword [rbp-168],1
    jnz .advance               ; "off" : rien a emettre
    cmp qword [rbp-176],0
    jne .emitend
    call SvgSubStart
    call .curpoint
    call SvgPtAdd
    mov qword [rbp-176],1
.emitend:
    movsd xmm0,[rbp-152]
    addsd xmm0,[rbp-216]
    movsd [rbp-224],xmm0
    call .pointat              ; point a [rbp-224]
    call SvgPtAdd
.advance:
    movsd xmm0,[rbp-152]
    addsd xmm0,[rbp-216]
    movsd [rbp-152],xmm0
    movsd xmm0,[rbp-160]
    subsd xmm0,[rbp-216]
    movsd [rbp-160],xmm0
    jmp .segwhile
.segnext:
    inc qword [rbp-96]
    jmp .segloop
.single:
    ; point isole : copie (cap selon linecap, comme sans dash)
    call SvgSubStart
    mov rax,[rbp-184]
    shl rax,4
    add rax,[rbx+CTX_GEOMSAVE]
    movsd xmm0,[rax]
    movsd xmm1,[rax+8]
    call SvgPtAdd
.subnext:
    inc qword [rbp-88]
    jmp .subloop
.rebuilddone:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    mov qword [rbx+CTX_DASHMODE],1
    jmp .done
.fallback:
    call SvgDashRestore
.fine:
    mov qword [rbx+CTX_DASHMODE],2
.done:
    add rsp,320
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret
; sous-routines locales (cadre SvgDashPrepare) : point courant
; (segpos) ou a la distance [rbp-224] -> xmm0,xmm1
.curpoint:
    mov rax,[rbp-152]
    mov [rbp-224],rax
.pointat:
    xorpd xmm2,xmm2
    movsd xmm0,[rbp-144]
    comisd xmm2,xmm0
    jae .pa0
    movsd xmm2,[rbp-224]
    divsd xmm2,xmm0            ; t
.pa0:
    movsd xmm0,[rbp-128]
    mulsd xmm0,xmm2
    addsd xmm0,[rbp-112]
    movsd xmm1,[rbp-136]
    mulsd xmm1,xmm2
    addsd xmm1,[rbp-120]
    ret

; SvgStrokeRaster : contour de stroke (dash applique) + rasterise.
; PAINTA/PAINTMODE deja poses par SvgPaintStroke.
SvgStrokeRaster:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    call SvgDashPrepare
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .restore
    cmp qword [rbx+CTX_DASHMODE],2
    jne .go
    movsd xmm0,[rbx+CTX_PAINTA]
    mulsd xmm0,[rbx+CTX_DASHDUTY]
    movsd [rbx+CTX_PAINTA],xmm0
.go:
    mov qword [rbx+CTX_RASTERULE],1
    call SvgStrokeOutline
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .restore
    cmp qword [rbx+CTX_NPTS2],0
    je .restore
    call SvgTransformQInPlace
    call SvgRaster
.restore:
    cmp qword [rbx+CTX_DASHMODE],1
    jne .done
    call SvgDashRestore
    mov qword [rbx+CTX_DASHMODE],0
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; ---- texte : text/tspan, police vectorielle embarquee ----
; SvgTextGlyphIndex : eax=codepoint -> eax index glyphe, -1 .notdef,
; -2 ignore (combinants, controles, zero-width)
SvgTextGlyphIndex:
    cmp eax,32
    jb .skip
    cmp eax,126
    ja .latin1
    sub eax,32
    ret
.latin1:
    cmp eax,160
    jb .special
    cmp eax,255
    ja .extras
    sub eax,160
    add eax,95
    ret
.special:
    cmp eax,0x2212
    je .minus
    cmp eax,0x300
    jb .notdef
    cmp eax,0x36F
    jbe .skip
    cmp eax,0x200B
    jb .notdef
    cmp eax,0x200F
    jbe .skip
    jmp .notdef
.minus:
    mov eax,13                 ; '-'
    ret
.extras:
    lea rcx,[svg_text_extras]
    xor edx,edx
.extraloop:
    cmp edx,13
    jae .notdef
    movzx r8d,word [rcx+rdx*2]
    cmp eax,r8d
    je .extrafound
    inc edx
    jmp .extraloop
.extrafound:
    lea eax,[rdx+191]
    ret
.skip:
    mov rax,-2
    ret
.notdef:
    mov rax,-1
    ret

; SvgTextGlyphPtr : eax=index, edx=bold -> rax ptr glyphe
; (dw avance/1000em, db ncontours, contours...)
SvgTextGlyphPtr:
    lea rcx,[svg_font_reg_off]
    lea r8,[svg_font_reg_data]
    test edx,edx
    jz .have
    lea rcx,[svg_font_bold_off]
    lea r8,[svg_font_bold_data]
.have:
    movzx eax,word [rcx+rax*2]
    add rax,r8
    ret

; SvgTextDecode : rcx=ptr, rdx=len, r8d=flags espaces (bit0 garder
; l'espace initial, bit1 le final : runs de continuation tspan) ->
; eax nb codepoints dans GEOMSAVE (dwords), espaces collapses,
; entites et UTF-8 decodes.
SvgTextDecode:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,128
    ; -48 ptr -56 end -64 n -72 started -80 pending -88 cp -96 scan
    ; -104 flags espaces
    mov [rbp-48],rcx
    mov [rbp-104],r8          ; flags espaces
    lea rax,[rcx+rdx]
    mov [rbp-56],rax
    mov qword [rbp-64],0
    mov qword [rbp-72],0
    mov qword [rbp-80],0
    mov rax,rdx
    shr rax,3
    lea rdx,[rax+1024]
    call SvgBudgetCharge
    test eax,eax
    jz .done
.loop:
    mov rax,[rbp-48]
    cmp rax,[rbp-56]
    jae .done
    movzx eax,byte [rax]
    cmp eax,'&'
    je .entity
    cmp eax,0x80
    jb .ascii
    ; UTF-8
    mov rcx,[rbp-48]
    cmp eax,0xC2
    jb .badbyte
    cmp eax,0xDF
    jbe .u2
    cmp eax,0xEF
    jbe .u3
    cmp eax,0xF4
    jbe .u4
.badbyte:
    mov qword [rbp-88],0xFFFD
    inc qword [rbp-48]
    jmp .havecp
.u2:
    lea rax,[rcx+2]
    cmp rax,[rbp-56]
    ja .badbyte
    movzx eax,byte [rcx+1]
    mov edx,eax
    and edx,0xC0
    cmp edx,0x80
    jne .badbyte
    movzx eax,byte [rcx]
    and eax,0x1F
    shl eax,6
    movzx edx,byte [rcx+1]
    and edx,0x3F
    or eax,edx
    mov [rbp-88],rax
    add qword [rbp-48],2
    jmp .havecp
.u3:
    lea rax,[rcx+3]
    cmp rax,[rbp-56]
    ja .badbyte
    movzx eax,byte [rcx+1]
    mov edx,eax
    and edx,0xC0
    cmp edx,0x80
    jne .badbyte
    movzx eax,byte [rcx+2]
    mov edx,eax
    and edx,0xC0
    cmp edx,0x80
    jne .badbyte
    movzx eax,byte [rcx]
    and eax,0x0F
    shl eax,12
    movzx edx,byte [rcx+1]
    and edx,0x3F
    shl edx,6
    or eax,edx
    movzx edx,byte [rcx+2]
    and edx,0x3F
    or eax,edx
    cmp eax,0x800
    jb .badbyte                ; surlong
    cmp eax,0xD800
    jb .u3ok
    cmp eax,0xDFFF
    jbe .badbyte               ; surrogate
.u3ok:
    mov [rbp-88],rax
    add qword [rbp-48],3
    jmp .havecp
.u4:
    lea rax,[rcx+4]
    cmp rax,[rbp-56]
    ja .badbyte
    movzx eax,byte [rcx+1]
    mov edx,eax
    and edx,0xC0
    cmp edx,0x80
    jne .badbyte
    movzx eax,byte [rcx+2]
    mov edx,eax
    and edx,0xC0
    cmp edx,0x80
    jne .badbyte
    movzx eax,byte [rcx+3]
    mov edx,eax
    and edx,0xC0
    cmp edx,0x80
    jne .badbyte
    movzx eax,byte [rcx]
    and eax,0x07
    shl eax,18
    movzx edx,byte [rcx+1]
    and edx,0x3F
    shl edx,12
    or eax,edx
    movzx edx,byte [rcx+2]
    and edx,0x3F
    shl edx,6
    or eax,edx
    movzx edx,byte [rcx+3]
    and edx,0x3F
    or eax,edx
    cmp eax,0x10000
    jb .badbyte
    cmp eax,0x10FFFF
    ja .badbyte
    mov [rbp-88],rax
    add qword [rbp-48],4
    jmp .havecp
.ascii:
    mov [rbp-88],rax
    inc qword [rbp-48]
    jmp .havecp
.entity:
    ; chercher ';' dans les 32 octets suivants
    mov rcx,[rbp-48]
    mov qword [rbp-96],1
.escan:
    cmp qword [rbp-96],32
    ja .entitybad
    mov rax,[rbp-96]
    lea rax,[rcx+rax]
    cmp rax,[rbp-56]
    jae .entitybad
    movzx eax,byte [rax]
    cmp eax,';'
    je .entityfound
    cmp eax,'#'
    je .escannext
    cmp eax,'0'
    jb .entitybad
    cmp eax,'9'
    jbe .escannext
    cmp eax,'A'
    jb .entitybad
    cmp eax,'Z'
    jbe .escannext
    cmp eax,'a'
    jb .entitybad
    cmp eax,'z'
    ja .entitybad
.escannext:
    inc qword [rbp-96]
    jmp .escan
.entitybad:
    mov qword [rbp-88],'&'
    inc qword [rbp-48]
    jmp .havecp
.entityfound:
    cmp qword [rbp-96],1
    je .entitybad              ; "&;"
    mov rcx,[rbp-48]
    cmp byte [rcx+1],'#'
    je .entitynum
    ; nomme : scan table, comparaison exacte
    lea r12,[svg_entity_table]
.enloop:
    cmp byte [r12],0
    je .entitybad
    xor r13d,r13d
.enlen:
    cmp byte [r12+r13],0
    je .encompare
    inc r13
    jmp .enlen
.encompare:
    mov rax,[rbp-96]
    dec rax                    ; longueur nom entite
    cmp rax,r13
    jne .ennext
    xor r14d,r14d
.encmp:
    cmp r14,r13
    jae .enfound
    mov rcx,[rbp-48]
    movzx eax,byte [rcx+r14+1]
    cmp al,[r12+r14]
    jne .ennext
    inc r14
    jmp .encmp
.enfound:
    movzx eax,word [r12+r13+1]
    mov [rbp-88],rax
    mov rax,[rbp-96]
    inc rax
    add [rbp-48],rax
    jmp .havecp
.ennext:
    lea r12,[r12+r13+3]
    jmp .enloop
.entitynum:
    mov rcx,[rbp-48]
    xor r12d,r12d              ; valeur
    mov r13,2                  ; index dans l'entite
    xor r14d,r14d              ; hex ?
    cmp qword [rbp-96],2
    je .entitybad
    movzx eax,byte [rcx+2]
    cmp eax,'x'
    je .enhex
    cmp eax,'X'
    jne .endec
.enhex:
    mov r14d,1
    mov r13,3
.endec:
    cmp r13,[rbp-96]
    jae .entitybad             ; aucun chiffre
.enumloop:
    cmp r13,[rbp-96]
    jae .enumdone
    mov rcx,[rbp-48]
    movzx eax,byte [rcx+r13]
    test r14d,r14d
    jnz .enumhexdigit
    cmp eax,'0'
    jb .entitybad
    cmp eax,'9'
    ja .entitybad
    sub eax,'0'
    imul r12d,10
    add r12d,eax
    jmp .enumnext
.enumhexdigit:
    cmp eax,'0'
    jb .enumhexalpha
    cmp eax,'9'
    ja .enumhexalpha
    sub eax,'0'
    jmp .enumhexadd
.enumhexalpha:
    or eax,0x20
    cmp eax,'a'
    jb .entitybad
    cmp eax,'f'
    ja .entitybad
    sub eax,'a'-10
.enumhexadd:
    shl r12d,4
    add r12d,eax
.enumnext:
    cmp r12d,0x110000
    jb .enumok
    mov r12d,0x110000          ; borne, deviendra FFFD
.enumok:
    inc r13
    jmp .enumloop
.enumdone:
    cmp r12d,0
    je .enumrepl
    cmp r12d,0x10FFFF
    ja .enumrepl
    cmp r12d,0xD800
    jb .enumstore
    cmp r12d,0xDFFF
    ja .enumstore
.enumrepl:
    mov r12d,0xFFFD
.enumstore:
    mov [rbp-88],r12
    mov rax,[rbp-96]
    inc rax
    add [rbp-48],rax
.havecp:
    mov rax,[rbp-88]
    cmp eax,32
    je .space
    cmp eax,9
    je .space
    cmp eax,10
    je .space
    cmp eax,13
    je .space
    cmp eax,12
    je .space
    cmp eax,11
    je .space
    cmp qword [rbp-80],0
    je .emit
    mov qword [rbp-80],0
    mov eax,32
    call .emitcp
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
.emit:
    mov rax,[rbp-88]
    call .emitcp
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    mov qword [rbp-72],1
    jmp .loop
.space:
    cmp qword [rbp-72],0
    jne .spacepending
    test qword [rbp-104],1
    jz .loop
.spacepending:
    mov qword [rbp-80],1
    jmp .loop
.done:
    cmp qword [rbp-80],0
    je .ret
    test qword [rbp-104],2
    jz .ret
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .ret
    mov eax,32
    call .emitcp
.ret:
    mov rax,[rbp-64]
    add rsp,128
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret
; local : eax=cp -> buffer (cadre SvgTextDecode)
.emitcp:
    cmp qword [rbp-64],100000
    jae .emitlimit
    mov rcx,[rbx+CTX_GEOMSAVE]
    mov rdx,[rbp-64]
    mov [rcx+rdx*4],eax
    inc qword [rbp-64]
    ret
.emitlimit:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    xor eax,eax
    mov edx,3
    call SvgSetErr
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgTextRun : rcx=ptr, rdx=len ; rend un run de texte a la position
; courante (CTX_TEXTX/Y), avance le curseur.
SvgTextRun:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,256
    ; -48 n -56 fs -64 width -72 penx -80 cos -88 sin -96 scale
    ; -104 bold -112 italic -120 shift -128 i -136 idx -144 adv
    ; -152 savedrule -160 savedcliprule -168 lx -176 ly -184 gx
    ; -192 gy -200 glyphptr -208 ncont -216 contour -224 npts
    ; -232 ptidx -240 origine glyphe (penx au debut du glyphe)
    xor r8d,r8d
    cmp qword [rbx+CTX_TEXTCHUNK],0
    jne .decode
    mov r8d,3                  ; continuation : garder les espaces
.decode:
    call SvgTextDecode
    mov [rbp-48],rax
    test rax,rax
    jz .done
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    inc qword [rbx+CTX_SHAPES]
    cmp qword [rbx+CTX_SHAPES],10000
    ja .limit
    call SvgStatePtr
    movsd xmm0,[rax+ST_FONTSIZE]
    movsd [rbp-56],xmm0
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .advance0              ; font-size nul : rien, curseur inchange
    mov rax,[rax+ST_TEXTFLAGS]
    mov rcx,rax
    and rcx,4
    shr rcx,2
    mov [rbp-104],rcx          ; bold
    mov rcx,rax
    and rcx,8
    shr rcx,3
    mov [rbp-112],rcx          ; italic
    mov rcx,rax
    and rcx,48
    shr rcx,4
    xorpd xmm0,xmm0
    cmp rcx,1
    je .shiftmid
    cmp rcx,2
    je .shifthang
    jmp .shiftstore
.shiftmid:
    movsd xmm0,[svg_d027]      ; middle : demi x-height
    jmp .shiftmul
.shifthang:
    movsd xmm0,[svg_d08]
.shiftmul:
    mulsd xmm0,[rbp-56]
.shiftstore:
    movsd [rbp-120],xmm0
    movsd xmm0,[rbp-56]
    divsd xmm0,[svg_d256]
    movsd [rbp-96],xmm0        ; scale = fs/256
    ; largeur totale
    xorpd xmm0,xmm0
    movsd [rbp-64],xmm0
    mov qword [rbp-128],0
.widthloop:
    mov rax,[rbp-128]
    cmp rax,[rbp-48]
    jae .widthdone
    mov rcx,[rbx+CTX_GEOMSAVE]
    mov eax,[rcx+rax*4]
    call SvgTextGlyphIndex
    mov [rbp-136],rax
    cmp rax,-2
    je .widthnext
    cmp rax,-1
    je .widthnotdef
    mov edx,[rbp-104]
    call SvgTextGlyphPtr
    movzx eax,word [rax]
    jmp .widthadd
.widthnotdef:
    mov eax,600
.widthadd:
    cvtsi2sd xmm0,eax
    mulsd xmm0,[rbp-56]
    divsd xmm0,[svg_d1000]
    addsd xmm0,[rbp-64]
    movsd [rbp-64],xmm0
.widthnext:
    inc qword [rbp-128]
    jmp .widthloop
.widthdone:
    mov rax,[rbp-48]
    shl rax,6
    lea rdx,[rax+1024]
    call SvgBudgetCharge
    test eax,eax
    jz .done
    ; anchor (premier run du chunk seulement)
    xorpd xmm0,xmm0
    movsd [rbp-72],xmm0        ; penx
    cmp qword [rbx+CTX_TEXTCHUNK],0
    je .anchordone
    call SvgStatePtr
    mov rax,[rax+ST_TEXTFLAGS]
    and rax,3
    cmp rax,1
    je .anchormid
    cmp rax,2
    je .anchorend
    jmp .anchordone
.anchormid:
    movsd xmm0,[rbp-64]
    mulsd xmm0,[svg_d05]
    xorpd xmm1,xmm1
    subsd xmm1,xmm0
    movsd [rbp-72],xmm1
    jmp .anchordone
.anchorend:
    xorpd xmm1,xmm1
    subsd xmm1,[rbp-64]
    movsd [rbp-72],xmm1
.anchordone:
    movsd xmm0,[rbx+CTX_TEXTROT]
    call SvgSinCosDeg          ; xmm0=sin xmm1=cos
    movsd [rbp-88],xmm0
    movsd [rbp-80],xmm1
    mov qword [rbx+CTX_NPTS],0
    mov qword [rbx+CTX_NSUB],0
    mov qword [rbp-128],0
.emitloop:
    mov rax,[rbp-128]
    cmp rax,[rbp-48]
    jae .paint
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .paint
    mov rcx,[rbx+CTX_GEOMSAVE]
    mov eax,[rcx+rax*4]
    call SvgTextGlyphIndex
    mov [rbp-136],rax
    cmp rax,-2
    je .emitnext
    mov rax,[rbp-72]
    mov [rbp-240],rax          ; origine du glyphe (rotate par glyphe)
    cmp qword [rbp-136],-1
    je .notdef
    mov eax,[rbp-136]
    mov edx,[rbp-104]
    call SvgTextGlyphPtr
    mov [rbp-200],rax
    movzx eax,word [rax]
    mov [rbp-144],rax          ; avance /1000em
    mov rax,[rbp-200]
    movzx eax,byte [rax+2]
    mov [rbp-208],rax          ; ncontours
    add qword [rbp-200],3
    mov qword [rbp-216],0
.contourloop:
    mov rax,[rbp-216]
    cmp rax,[rbp-208]
    jae .glyphdone
    mov rax,[rbp-200]
    movzx eax,byte [rax]
    mov [rbp-224],rax          ; npts
    mov rax,[rbp-200]
    movsx rax,word [rax+1]
    mov [rbp-184],rax          ; gx
    mov rax,[rbp-200]
    movsx rax,word [rax+3]
    mov [rbp-192],rax          ; gy
    add qword [rbp-200],5
    call SvgSubStart
    call .emitglyphpoint
    mov qword [rbp-232],1
.ptloop:
    mov rax,[rbp-232]
    cmp rax,[rbp-224]
    jae .contourdone
    mov rax,[rbp-200]
    movsx rax,byte [rax]
    add [rbp-184],rax
    mov rax,[rbp-200]
    movsx rax,byte [rax+1]
    add [rbp-192],rax
    add qword [rbp-200],2
    call .emitglyphpoint
    inc qword [rbp-232]
    jmp .ptloop
.contourdone:
    call SvgSubClose
    inc qword [rbp-216]
    jmp .contourloop
.glyphdone:
    mov rax,[rbp-144]
    cvtsi2sd xmm0,eax
    mulsd xmm0,[rbp-56]
    divsd xmm0,[svg_d1000]
    addsd xmm0,[rbp-72]
    movsd [rbp-72],xmm0
    jmp .emitnext
.notdef:
    ; rectangle .notdef 0,08..0,52 em x 0..0,7 em
    call SvgSubStart
    movsd xmm0,[rbp-56]
    mulsd xmm0,[svg_d008]
    addsd xmm0,[rbp-72]
    movsd [rbp-168],xmm0
    movsd xmm0,[rbp-120]
    movsd [rbp-176],xmm0
    call .emitlocal
    movsd xmm0,[rbp-56]
    mulsd xmm0,[svg_d052]
    addsd xmm0,[rbp-72]
    movsd [rbp-168],xmm0
    call .emitlocal
    movsd xmm0,[rbp-56]
    mulsd xmm0,[svg_d07]
    xorpd xmm1,xmm1
    subsd xmm1,xmm0
    addsd xmm1,[rbp-120]
    movsd [rbp-176],xmm1
    call .emitlocal
    movsd xmm0,[rbp-56]
    mulsd xmm0,[svg_d008]
    addsd xmm0,[rbp-72]
    movsd [rbp-168],xmm0
    call .emitlocal
    call SvgSubClose
    movsd xmm0,[rbp-56]
    mulsd xmm0,[svg_d06]
    addsd xmm0,[rbp-72]
    movsd [rbp-72],xmm0
.emitnext:
    inc qword [rbp-128]
    jmp .emitloop
.paint:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .advance
    call SvgStatePtr
    mov rcx,[rax+ST_RULE]
    mov [rbp-152],rcx
    mov rcx,[rax+ST_CLIPRULE]
    mov [rbp-160],rcx
    mov qword [rax+ST_RULE],0  ; contours police : nonzero
    mov qword [rax+ST_CLIPRULE],0
    call SvgPaintShape
    call SvgStatePtr
    mov rcx,[rbp-152]
    mov [rax+ST_RULE],rcx
    mov rcx,[rbp-160]
    mov [rax+ST_CLIPRULE],rcx
.advance:
    ; avance horizontale (rotate tourne chaque glyphe sur place)
    movsd xmm0,[rbp-64]
    addsd xmm0,[rbx+CTX_TEXTX]
    movsd [rbx+CTX_TEXTX],xmm0
.advance0:
    mov qword [rbx+CTX_TEXTCHUNK],0
.done:
    add rsp,256
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret
.limit:
    xor eax,eax
    mov edx,3
    call SvgSetErr
    jmp .done
; local : point glyphe [rbp-184]=gx [rbp-192]=gy (grille 256/em)
.emitglyphpoint:
    cvtsi2sd xmm0,qword [rbp-184]
    mulsd xmm0,[rbp-96]
    addsd xmm0,[rbp-72]
    movsd [rbp-168],xmm0       ; lx
    cvtsi2sd xmm0,qword [rbp-192]
    mulsd xmm0,[rbp-96]
    cmp qword [rbp-112],0
    je .noitalic
    movsd xmm1,xmm0
    mulsd xmm1,[svg_d021]
    addsd xmm1,[rbp-168]
    movsd [rbp-168],xmm1
.noitalic:
    xorpd xmm1,xmm1
    subsd xmm1,xmm0
    addsd xmm1,[rbp-120]
    movsd [rbp-176],xmm1       ; ly
    ; chute dans .emitlocal
; local : [rbp-168]=lx [rbp-176]=ly -> monde -> PtAdd
; rotate tourne autour de l'origine du glyphe ([rbp-240],0)
.emitlocal:
    movsd xmm0,[rbp-168]
    subsd xmm0,[rbp-240]       ; dx relatif a l'origine du glyphe
    movsd xmm2,xmm0
    mulsd xmm0,[rbp-80]
    movsd xmm1,[rbp-176]
    mulsd xmm1,[rbp-88]
    subsd xmm0,xmm1
    addsd xmm0,[rbp-240]
    addsd xmm0,[rbx+CTX_TEXTX]
    movsd xmm1,xmm2
    mulsd xmm1,[rbp-88]
    movsd xmm2,[rbp-176]
    mulsd xmm2,[rbp-80]
    addsd xmm1,xmm2
    addsd xmm1,[rbx+CTX_TEXTY]
    jmp SvgPtAdd

; SvgTextPosition : x/y/dx/dy/rotate des slots courants -> curseur
SvgTextPosition:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov eax,SL_X
    call SvgSlotPresent
    test eax,eax
    jz .y
    mov eax,SL_X
    movsd xmm0,[rbx+CTX_TEXTX]
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbx+CTX_TEXTX],xmm0
    mov qword [rbx+CTX_TEXTCHUNK],1
.y:
    mov eax,SL_Y
    call SvgSlotPresent
    test eax,eax
    jz .dx
    mov eax,SL_Y
    movsd xmm0,[rbx+CTX_TEXTY]
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbx+CTX_TEXTY],xmm0
    mov qword [rbx+CTX_TEXTCHUNK],1
.dx:
    mov eax,SL_DX
    call SvgSlotPresent
    test eax,eax
    jz .dy
    mov eax,SL_DX
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    addsd xmm0,[rbx+CTX_TEXTX]
    movsd [rbx+CTX_TEXTX],xmm0
    mov qword [rbx+CTX_TEXTCHUNK],1
.dy:
    mov eax,SL_DY
    call SvgSlotPresent
    test eax,eax
    jz .rotate
    mov eax,SL_DY
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    addsd xmm0,[rbx+CTX_TEXTY]
    movsd [rbx+CTX_TEXTY],xmm0
    mov qword [rbx+CTX_TEXTCHUNK],1
.rotate:
    mov eax,SL_ROTATE
    call SvgSlotVal
    test rax,rax
    jz .done
    mov [rbx+CTX_VPTR],rax
    lea rax,[rax+rdx]
    mov [rbx+CTX_VEND],rax
    call SvgSkipSepV
    call SvgParseNumber
    test eax,eax
    jz .done
    movsd xmm0,[rbx+CTX_NUM]
    movsd [rbx+CTX_TEXTROT],xmm0
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgRenderTextContent : eax=profondeur recursion tspan. POS apres la
; balise ouvrante text/tspan ; consomme jusqu'a la fermante.
SvgRenderTextContent:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,192
    ; -48 depth -56 savedrot -64 selfclose -72 category
    ; -80 nameptr -88 namelen -96 runstart -104 runlen
    mov [rbp-48],rax
.loop:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    mov rax,[rbx+CTX_POS]
    mov [rbp-96],rax
.scan:
    mov rax,[rbx+CTX_POS]
    cmp rax,[rbx+CTX_LEN]
    jae .eof
    mov rcx,[rbx+CTX_BUF]
    cmp byte [rcx+rax],'<'
    je .tag
    inc qword [rbx+CTX_POS]
    jmp .scan
.eof:
    mov rax,[rbx+CTX_POS]
    sub rax,[rbp-96]
    jz .done
    mov [rbp-104],rax
    mov rcx,[rbx+CTX_BUF]
    add rcx,[rbp-96]
    mov rdx,rax
    call SvgTextRun
    jmp .done
.tag:
    mov rax,[rbx+CTX_POS]
    sub rax,[rbp-96]
    jz .tagdispatch
    mov [rbp-104],rax
    mov rcx,[rbx+CTX_BUF]
    add rcx,[rbp-96]
    mov rdx,rax
    call SvgTextRun
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
.tagdispatch:
    mov rax,[rbx+CTX_POS]
    inc rax
    cmp rax,[rbx+CTX_LEN]
    jae .done
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    cmp eax,'/'
    je .endtag
    cmp eax,'!'
    je .bang
    cmp eax,'?'
    je .special
    ; element enfant
    mov rax,[rbx+CTX_DEPTH]
    inc rax
    imul rax,SVG_SLOT_SIZE
    add rax,[rbx+CTX_SLOTS]
    mov [rbx+CTX_CURSLOTS],rax
    mov rcx,rax
    call SvgClearSlots
    call SvgParseTag
    test eax,eax
    jnz .loop                  ; special/erreur (ERRFLAG teste en tete)
    mov rax,[rbx+CTX_NAMEPTR]
    mov [rbp-80],rax
    mov rax,[rbx+CTX_NAMELEN]
    mov [rbp-88],rax
    mov rax,[rbx+CTX_SELFCLOSE]
    mov [rbp-64],rax
    mov rcx,[rbp-80]
    mov rdx,[rbp-88]
    lea r8,[svg_s_textpath]
    call SvgStrEqCI
    test eax,eax
    jnz .textpath
    mov rcx,[rbp-80]
    mov rdx,[rbp-88]
    call SvgElemCategory
    mov [rbp-72],rax
    cmp rax,24
    je .unsupported
    mov rcx,[rbp-80]
    mov rdx,[rbp-88]
    lea r8,[svg_s_tspan]
    call SvgStrEqCI
    test eax,eax
    jnz .tspan
    mov rcx,[rbp-80]
    mov rdx,[rbp-88]
    lea r8,[svg_s_a]
    call SvgStrEqCI
    test eax,eax
    jnz .tspan
    ; autre element : sauter le sous-arbre
    cmp qword [rbp-64],0
    jne .loop
    mov qword [rbx+CTX_SKIPCHECK],1
    call SvgSkipSubtree
    mov qword [rbx+CTX_SKIPCHECK],0
    jmp .loop
.tspan:
    cmp qword [rbp-64],0
    jne .loop
    cmp qword [rbp-48],40
    jae .toodeep
    call SvgPushState
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    call SvgApplySlots
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .tspanpop
    mov rax,[rbx+CTX_TEXTROT]
    mov [rbp-56],rax
    call SvgTextPosition
    mov rax,[rbp-48]
    inc rax
    call SvgRenderTextContent
    mov rax,[rbp-56]
    mov [rbx+CTX_TEXTROT],rax
.tspanpop:
    call SvgPopState
    jmp .loop
.toodeep:
    xor eax,eax
    mov edx,3
    call SvgSetErr
    jmp .done
.textpath:
    mov eax,4
    mov edx,4
    call SvgSetErr
    jmp .done
.unsupported:
    mov eax,4
    mov edx,10
    call SvgSetErr
    jmp .done
.endtag:
    mov qword [rbx+CTX_CURSLOTS],0
    call SvgParseTag
    jmp .done
.special:
    mov qword [rbx+CTX_CURSLOTS],0
    call SvgParseTag
    jmp .loop
.bang:
    ; CDATA ?
    mov rax,[rbx+CTX_POS]
    lea rcx,[rax+9]
    cmp rcx,[rbx+CTX_LEN]
    ja .special
    mov rcx,[rbx+CTX_BUF]
    lea rcx,[rcx+rax]
    cmp dword [rcx+2],0x54414443    ; "CDAT"
    jne .special
    cmp word [rcx+6],0x5b41         ; "A["
    jne .special
    lea rax,[rax+9]
    mov [rbp-96],rax
    mov [rbx+CTX_POS],rax
    lea rcx,[svg_seq_cdata_end]
    call SvgFindSeq
    test eax,eax
    jz .cdataeof
    mov rax,[rbx+CTX_POS]
    sub rax,3
    sub rax,[rbp-96]
    mov [rbp-104],rax
    mov rcx,[rbx+CTX_BUF]
    add rcx,[rbp-96]
    mov rdx,rax
    call SvgTextRun
    jmp .loop
.cdataeof:
    mov rax,[rbx+CTX_LEN]
    mov [rbx+CTX_POS],rax
    sub rax,[rbp-96]
    jz .done
    mov rcx,[rbx+CTX_BUF]
    add rcx,[rbp-96]
    mov rdx,rax
    call SvgTextRun
.done:
    add rsp,192
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

SvgPaintFill:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,64
    ; -48 facteur opacite -56 kind -64 fbkind
    cmp qword [rbx+CTX_NPTS],0
    je .done
    call SvgStatePtr
    mov rax,[rax+ST_FILLK]
    mov [rbp-56],rax
    test rax,rax
    jz .done
    call SvgStatePtr
    movsd xmm0,[rax+ST_FOP]
    mulsd xmm0,[rax+ST_OP]
    movsd [rbp-48],xmm0
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
    cmp qword [rbp-56],2
    jne .solid
    call SvgShapeBBox
    call SvgStatePtr
    mov rcx,[rax+ST_FILLGRAD]
    mov rdx,[rax+ST_FILLGRADLEN]
    call SvgResolveGradient
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    cmp eax,1
    je .gradient
    test eax,eax
    jz .done                   ; peinture none (aucun stop...)
    ; reference invalide : repli couleur ou detail 5
    call SvgStatePtr
    mov rax,[rax+ST_FILLFB]
    mov [rbp-64],rax
    cmp rax,3
    je .badref
    cmp rax,0
    je .done
    cmp rax,2
    je .fbcurrent
    call SvgStatePtr
    lea rcx,[rax+ST_FILL]
    jmp .fbsolid
.fbcurrent:
    call SvgStatePtr
    lea rcx,[rax+ST_COLOR]
.fbsolid:
    mov rax,[rcx]
    mov [rbx+CTX_PAINTR],rax
    mov rax,[rcx+8]
    mov [rbx+CTX_PAINTG],rax
    mov rax,[rcx+16]
    mov [rbx+CTX_PAINTB],rax
    movsd xmm0,[rbp-48]
    mulsd xmm0,[rcx+24]
    movsd [rbx+CTX_PAINTA],xmm0
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
    call SvgStatePtr
    mov rax,[rax+ST_RULE]
    mov [rbx+CTX_RASTERULE],rax
    call SvgTransformPtoQ
    call SvgRaster
    jmp .done
.badref:
    mov eax,4
    mov edx,5
    call SvgSetErr
    jmp .done
.gradient:
    mov qword [rbx+CTX_PAINTMODE],1
    movsd xmm0,[rbp-48]
    movsd [rbx+CTX_PAINTA],xmm0
    call SvgStatePtr
    mov rax,[rax+ST_RULE]
    mov [rbx+CTX_RASTERULE],rax
    call SvgTransformPtoQ
    call SvgRaster
    mov qword [rbx+CTX_PAINTMODE],0
    jmp .done
.solid:
    call SvgStatePtr
    movsd xmm0,[rbp-48]
    mulsd xmm0,[rax+ST_FILL+24]
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
    movsd [rbx+CTX_PAINTA],xmm0
    mov rcx,[rax+ST_FILL]
    mov [rbx+CTX_PAINTR],rcx
    mov rcx,[rax+ST_FILL+8]
    mov [rbx+CTX_PAINTG],rcx
    mov rcx,[rax+ST_FILL+16]
    mov [rbx+CTX_PAINTB],rcx
    mov rcx,[rax+ST_RULE]
    mov [rbx+CTX_RASTERULE],rcx
    call SvgTransformPtoQ
    call SvgRaster
.done:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

SvgPaintStroke:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,64
    cmp qword [rbx+CTX_NPTS],0
    je .done
    call SvgStatePtr
    mov rax,[rax+ST_STROKEK]
    mov [rbp-56],rax
    test rax,rax
    jz .done
    call SvgStatePtr
    movsd xmm0,[rax+ST_SW]
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
    movsd xmm0,[rax+ST_SOP]
    mulsd xmm0,[rax+ST_OP]
    movsd [rbp-48],xmm0
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
    cmp qword [rbp-56],2
    jne .solid
    call SvgShapeBBox
    call SvgStatePtr
    mov rcx,[rax+ST_STROKEGRAD]
    mov rdx,[rax+ST_STROKEGRADLEN]
    call SvgResolveGradient
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    cmp eax,1
    je .gradient
    test eax,eax
    jz .done
    call SvgStatePtr
    mov rax,[rax+ST_STROKEFB]
    mov [rbp-64],rax
    cmp rax,3
    je .badref
    cmp rax,0
    je .done
    cmp rax,2
    je .fbcurrent
    call SvgStatePtr
    lea rcx,[rax+ST_STROKE]
    jmp .fbsolid
.fbcurrent:
    call SvgStatePtr
    lea rcx,[rax+ST_COLOR]
.fbsolid:
    mov rax,[rcx]
    mov [rbx+CTX_PAINTR],rax
    mov rax,[rcx+8]
    mov [rbx+CTX_PAINTG],rax
    mov rax,[rcx+16]
    mov [rbx+CTX_PAINTB],rax
    movsd xmm0,[rbp-48]
    mulsd xmm0,[rcx+24]
    movsd [rbx+CTX_PAINTA],xmm0
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
    call SvgStrokeRaster
    jmp .done
.badref:
    mov eax,4
    mov edx,5
    call SvgSetErr
    jmp .done
.gradient:
    mov qword [rbx+CTX_PAINTMODE],1
    movsd xmm0,[rbp-48]
    movsd [rbx+CTX_PAINTA],xmm0
    call SvgStrokeRaster
.graddone:
    mov qword [rbx+CTX_PAINTMODE],0
    jmp .done
.solid:
    call SvgStatePtr
    movsd xmm0,[rbp-48]
    mulsd xmm0,[rax+ST_STROKE+24]
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
    movsd [rbx+CTX_PAINTA],xmm0
    mov rcx,[rax+ST_STROKE]
    mov [rbx+CTX_PAINTR],rcx
    mov rcx,[rax+ST_STROKE+8]
    mov [rbx+CTX_PAINTG],rcx
    mov rcx,[rax+ST_STROKE+16]
    mov [rbx+CTX_PAINTB],rcx
    call SvgStrokeRaster
.done:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

SvgPaintShape:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    cmp qword [rbx+CTX_CLIPMODE],0
    jne .clipshape
    call SvgStatePtr
    cmp qword [rax+ST_VIS],0
    je .done
    movsd xmm0,[rax+ST_OP]
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
    cmp qword [rax+ST_PAINTORD],0
    jne .strokeFirst
    call SvgPaintFill
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    call SvgPaintStroke
    jmp .done
.strokeFirst:
    call SvgPaintStroke
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    call SvgPaintFill
    jmp .done
.clipshape:
    ; geometrie seule dans le masque clip (fill/stroke/visibilite
    ; ignores, clip-rule de l'enfant)
    cmp qword [rbx+CTX_NPTS],0
    je .done
    call SvgStatePtr
    mov rax,[rax+ST_CLIPRULE]
    mov [rbx+CTX_RASTERULE],rax
    call SvgTransformPtoQ
    call SvgRaster
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgBuildShape : eax=categorie 10..16 ; construit P puis peint.
; CURSLOTS = attributs de la forme.
SvgBuildShape:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,160
    ; locaux doubles -48.. selon forme
    mov r12,rax
    inc qword [rbx+CTX_SHAPES]
    cmp qword [rbx+CTX_SHAPES],10000
    ja .limit
    mov qword [rbx+CTX_NPTS],0
    mov qword [rbx+CTX_NSUB],0
    call SvgMatScaleApp
    cmp r12,10
    je .rect
    cmp r12,11
    je .circle
    cmp r12,12
    je .ellipse
    cmp r12,13
    je .line
    cmp r12,14
    je .polyline
    cmp r12,15
    je .polygon
    cmp r12,16
    je .path
    jmp .done
.limit:
    xor eax,eax
    mov edx,3
    call SvgSetErr
    jmp .done
.rect:
    mov eax,SL_X
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-48],xmm0        ; x
    mov eax,SL_Y
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-56],xmm0        ; y
    mov eax,SL_W
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-64],xmm0        ; w
    mov eax,SL_H
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-72],xmm0        ; h
    xorpd xmm1,xmm1
    movsd xmm0,[rbp-64]
    comisd xmm1,xmm0
    jae .paint
    movsd xmm0,[rbp-72]
    comisd xmm1,xmm0
    jae .paint
    ; rx/ry avec repli l'un sur l'autre
    mov eax,SL_RX
    call SvgSlotPresent
    mov r13,rax
    mov eax,SL_RY
    call SvgSlotPresent
    mov r14,rax
    mov eax,SL_RX
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-80],xmm0        ; rx
    mov eax,SL_RY
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-88],xmm0        ; ry
    test r13,r13
    jnz .rxhave
    test r14,r14
    jz .rxhave
    movsd xmm0,[rbp-88]
    movsd [rbp-80],xmm0
.rxhave:
    test r14,r14
    jnz .ryhave
    test r13,r13
    jz .ryhave
    movsd xmm0,[rbp-80]
    movsd [rbp-88],xmm0
.ryhave:
    ; bornes rx<=w/2, ry<=h/2, >=0
    xorpd xmm1,xmm1
    movsd xmm0,[rbp-80]
    maxsd xmm0,xmm1
    movsd xmm1,[rbp-64]
    mulsd xmm1,[svg_d05]
    minsd xmm0,xmm1
    movsd [rbp-80],xmm0
    xorpd xmm1,xmm1
    movsd xmm0,[rbp-88]
    maxsd xmm0,xmm1
    movsd xmm1,[rbp-72]
    mulsd xmm1,[svg_d05]
    minsd xmm0,xmm1
    movsd [rbp-88],xmm0
    call SvgSubStart
    xorpd xmm1,xmm1
    movsd xmm0,[rbp-80]
    comisd xmm1,xmm0
    jae .sharp
    movsd xmm0,[rbp-88]
    comisd xmm1,xmm0
    jae .sharp
    ; coins arrondis : segments par quart
    movsd xmm0,[rbp-80]
    maxsd xmm0,[rbp-88]
    call SvgSegCount
    shr eax,2
    cmp eax,4
    jae .segok
    mov eax,4
.segok:
    mov r15,rax
    mov qword [rbx+CTX_TMPI+48],0
    ; coin haut-droit : centre (x+w-rx,y+ry), -90..0, premier inclus
    movsd xmm0,[rbp-48]
    addsd xmm0,[rbp-64]
    subsd xmm0,[rbp-80]
    movsd xmm1,[rbp-56]
    addsd xmm1,[rbp-88]
    movsd xmm2,[rbp-80]
    movsd xmm3,[rbp-88]
    xorpd xmm4,xmm4
    subsd xmm4,[svg_d90]
    xorpd xmm5,xmm5
    mov rax,r15
    mov edx,1
    call SvgEllipseArc
    ; bas-droit 0..90
    movsd xmm0,[rbp-48]
    addsd xmm0,[rbp-64]
    subsd xmm0,[rbp-80]
    movsd xmm1,[rbp-56]
    addsd xmm1,[rbp-72]
    subsd xmm1,[rbp-88]
    movsd xmm2,[rbp-80]
    movsd xmm3,[rbp-88]
    xorpd xmm4,xmm4
    movsd xmm5,[svg_d90]
    mov rax,r15
    mov edx,1
    call SvgEllipseArc
    ; bas-gauche 90..180
    movsd xmm0,[rbp-48]
    addsd xmm0,[rbp-80]
    movsd xmm1,[rbp-56]
    addsd xmm1,[rbp-72]
    subsd xmm1,[rbp-88]
    movsd xmm2,[rbp-80]
    movsd xmm3,[rbp-88]
    movsd xmm4,[svg_d90]
    movsd xmm5,[svg_d180]
    mov rax,r15
    mov edx,1
    call SvgEllipseArc
    ; haut-gauche 180..270
    movsd xmm0,[rbp-48]
    addsd xmm0,[rbp-80]
    movsd xmm1,[rbp-56]
    addsd xmm1,[rbp-88]
    movsd xmm2,[rbp-80]
    movsd xmm3,[rbp-88]
    movsd xmm4,[svg_d180]
    movsd xmm5,[svg_d180]
    addsd xmm5,[svg_d90]
    mov rax,r15
    mov edx,1
    call SvgEllipseArc
    call SvgSubClose
    jmp .paint
.sharp:
    movsd xmm0,[rbp-48]
    movsd xmm1,[rbp-56]
    call SvgPtAdd
    movsd xmm0,[rbp-48]
    addsd xmm0,[rbp-64]
    movsd xmm1,[rbp-56]
    call SvgPtAdd
    movsd xmm0,[rbp-48]
    addsd xmm0,[rbp-64]
    movsd xmm1,[rbp-56]
    addsd xmm1,[rbp-72]
    call SvgPtAdd
    movsd xmm0,[rbp-48]
    movsd xmm1,[rbp-56]
    addsd xmm1,[rbp-72]
    call SvgPtAdd
    call SvgSubClose
    jmp .paint
.circle:
    mov eax,SL_R
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_DIAG]
    call SvgAttrLength
    movsd [rbp-64],xmm0
    movsd [rbp-72],xmm0
    jmp .ellipseCommon
.ellipse:
    mov eax,SL_RX
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-64],xmm0
    mov eax,SL_RY
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-72],xmm0
.ellipseCommon:
    mov eax,SL_CX
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-48],xmm0
    mov eax,SL_CY
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-56],xmm0
    xorpd xmm1,xmm1
    movsd xmm0,[rbp-64]
    comisd xmm1,xmm0
    jae .paint
    movsd xmm0,[rbp-72]
    comisd xmm1,xmm0
    jae .paint
    call SvgSubStart
    movsd xmm0,[rbp-64]
    maxsd xmm0,[rbp-72]
    call SvgSegCount
    mov qword [rbx+CTX_TMPI+48],1
    movsd xmm0,[rbp-48]
    movsd xmm1,[rbp-56]
    movsd xmm2,[rbp-64]
    movsd xmm3,[rbp-72]
    xorpd xmm4,xmm4
    movsd xmm5,[svg_d360]
    mov edx,1
    call SvgEllipseArc
    call SvgSubClose
    jmp .paint
.line:
    mov eax,SL_X1
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-48],xmm0
    mov eax,SL_Y1
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-56],xmm0
    mov eax,SL_X2
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-64],xmm0
    mov eax,SL_Y2
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-72],xmm0
    call SvgSubStart
    movsd xmm0,[rbp-48]
    movsd xmm1,[rbp-56]
    call SvgPtAdd
    movsd xmm0,[rbp-64]
    movsd xmm1,[rbp-72]
    call SvgPtAdd
    jmp .paint
.polyline:
    xor r13d,r13d
    jmp .points
.polygon:
    mov r13d,1
.points:
    mov eax,SL_POINTS
    call SvgSlotVal
    test rax,rax
    jz .paint
    mov [rbx+CTX_VPTR],rax
    lea rax,[rax+rdx]
    mov [rbx+CTX_VEND],rax
    call SvgSubStart
.ptsloop:
    call SvgSkipSepV
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .ptsdone
    call SvgParseNumber
    test eax,eax
    jz .ptsdone
    movsd xmm0,[rbx+CTX_NUM]
    movsd [rbp-48],xmm0
    call SvgSkipSepV
    call SvgParseNumber
    test eax,eax
    jz .ptsdone
    movsd xmm1,[rbx+CTX_NUM]
    movsd xmm0,[rbp-48]
    call SvgPtAdd
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    jmp .ptsloop
.ptsdone:
    test r13d,r13d
    jz .paint
    call SvgSubClose
    jmp .paint
.path:
    mov eax,SL_D
    call SvgSlotVal
    test rax,rax
    jz .paint
    mov rcx,rax
    ; rdx = longueur
    call SvgParsePath
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
.paint:
    cmp qword [rbx+CTX_BUILDONLY],0
    jne .done
    call SvgPaintShape
.done:
    add rsp,160
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgFlattenCubic : xmm0..7 = p0,p1,p2,p3 (x,y), eax=profondeur.
; Subdivision recursive, tolerance 0,35 px en sortie.
SvgFlattenCubic:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,192
    ; -48..-104 points, -112 profondeur, -120.. milieux
    movsd [rbp-48],xmm0
    movsd [rbp-56],xmm1
    movsd [rbp-64],xmm2
    movsd [rbp-72],xmm3
    movsd [rbp-80],xmm4
    movsd [rbp-88],xmm5
    movsd [rbp-96],xmm6
    movsd [rbp-104],xmm7
    mov [rbp-112],rax
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    mov edx,1024                  ; charge every subdivision node, not just opcode
    call SvgBudgetCharge
    test eax,eax
    jz .done
    mov rax,[rbp-112]
    cmp rax,12
    jae .leaf
    ; corde
    movsd xmm0,[rbp-96]
    subsd xmm0,[rbp-48]        ; dx
    movsd xmm1,[rbp-104]
    subsd xmm1,[rbp-56]        ; dy
    movsd [rbp-120],xmm0
    movsd [rbp-128],xmm1
    mulsd xmm0,xmm0
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0           ; longueur corde
    movsd [rbp-136],xmm0
    movsd xmm1,[svg_d1e_9]
    comisd xmm1,xmm0
    jae .distpoints
    ; d1 = |corde x (p1-p0)|/corde
    movsd xmm0,[rbp-120]
    movsd xmm1,[rbp-72]
    subsd xmm1,[rbp-56]
    mulsd xmm0,xmm1
    movsd xmm1,[rbp-128]
    movsd xmm2,[rbp-64]
    subsd xmm2,[rbp-48]
    mulsd xmm1,xmm2
    subsd xmm0,xmm1
    movsd xmm1,[svg_absmask]
    andpd xmm0,xmm1
    divsd xmm0,[rbp-136]
    movsd [rbp-144],xmm0
    movsd xmm0,[rbp-120]
    movsd xmm1,[rbp-88]
    subsd xmm1,[rbp-56]
    mulsd xmm0,xmm1
    movsd xmm1,[rbp-128]
    movsd xmm2,[rbp-80]
    subsd xmm2,[rbp-48]
    mulsd xmm1,xmm2
    subsd xmm0,xmm1
    movsd xmm1,[svg_absmask]
    andpd xmm0,xmm1
    divsd xmm0,[rbp-136]
    maxsd xmm0,[rbp-144]
    jmp .flatcheck
.distpoints:
    movsd xmm0,[rbp-64]
    subsd xmm0,[rbp-48]
    mulsd xmm0,xmm0
    movsd xmm1,[rbp-72]
    subsd xmm1,[rbp-56]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    movsd [rbp-144],xmm0
    movsd xmm0,[rbp-80]
    subsd xmm0,[rbp-48]
    mulsd xmm0,xmm0
    movsd xmm1,[rbp-88]
    subsd xmm1,[rbp-56]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    maxsd xmm0,[rbp-144]
.flatcheck:
    mulsd xmm0,[rbx+CTX_SCALEAPP]
    movsd xmm1,[svg_d035]
    comisd xmm1,xmm0
    jae .leaf
    ; milieux : m01 -152/-160, m12 -168/-176, m23 -184/-192,
    ; m012 et m123 et m0123 reutilisent -120.. apres calcul
    movsd xmm0,[rbp-48]
    addsd xmm0,[rbp-64]
    mulsd xmm0,[svg_d05]
    movsd [rbp-152],xmm0
    movsd xmm0,[rbp-56]
    addsd xmm0,[rbp-72]
    mulsd xmm0,[svg_d05]
    movsd [rbp-160],xmm0
    movsd xmm0,[rbp-64]
    addsd xmm0,[rbp-80]
    mulsd xmm0,[svg_d05]
    movsd [rbp-168],xmm0
    movsd xmm0,[rbp-72]
    addsd xmm0,[rbp-88]
    mulsd xmm0,[svg_d05]
    movsd [rbp-176],xmm0
    movsd xmm0,[rbp-80]
    addsd xmm0,[rbp-96]
    mulsd xmm0,[svg_d05]
    movsd [rbp-184],xmm0
    movsd xmm0,[rbp-88]
    addsd xmm0,[rbp-104]
    mulsd xmm0,[svg_d05]
    movsd [rbp-192],xmm0
    ; m012 dans -120/-128, m123 dans -136/-144, m0123 dans -200/-208
    ; (cadre 192+40 : -232 max, ok)
    movsd xmm0,[rbp-152]
    addsd xmm0,[rbp-168]
    mulsd xmm0,[svg_d05]
    movsd [rbp-120],xmm0
    movsd xmm0,[rbp-160]
    addsd xmm0,[rbp-176]
    mulsd xmm0,[svg_d05]
    movsd [rbp-128],xmm0
    movsd xmm0,[rbp-168]
    addsd xmm0,[rbp-184]
    mulsd xmm0,[svg_d05]
    movsd [rbp-136],xmm0
    movsd xmm0,[rbp-176]
    addsd xmm0,[rbp-192]
    mulsd xmm0,[svg_d05]
    movsd [rbp-144],xmm0
    movsd xmm0,[rbp-120]
    addsd xmm0,[rbp-136]
    mulsd xmm0,[svg_d05]
    movsd [rbp-200],xmm0
    movsd xmm0,[rbp-128]
    addsd xmm0,[rbp-144]
    mulsd xmm0,[svg_d05]
    movsd [rbp-208],xmm0
    ; gauche p0,m01,m012,m0123
    movsd xmm0,[rbp-48]
    movsd xmm1,[rbp-56]
    movsd xmm2,[rbp-152]
    movsd xmm3,[rbp-160]
    movsd xmm4,[rbp-120]
    movsd xmm5,[rbp-128]
    movsd xmm6,[rbp-200]
    movsd xmm7,[rbp-208]
    mov rax,[rbp-112]
    inc rax
    call SvgFlattenCubic
    ; droite m0123,m123,m23,p3
    movsd xmm0,[rbp-200]
    movsd xmm1,[rbp-208]
    movsd xmm2,[rbp-136]
    movsd xmm3,[rbp-144]
    movsd xmm4,[rbp-184]
    movsd xmm5,[rbp-192]
    movsd xmm6,[rbp-96]
    movsd xmm7,[rbp-104]
    mov rax,[rbp-112]
    inc rax
    call SvgFlattenCubic
    jmp .done
.leaf:
    movsd xmm0,[rbp-96]
    movsd xmm1,[rbp-104]
    call SvgPtAdd
.done:
    add rsp,192
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgPathNum : -> xmm0, eax 1 ok / 0
SvgPathNum:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    call SvgSkipSepV
    call SvgParseNumber
    movsd xmm0,[rbx+CTX_NUM]
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgPathFlag : -> eax 0/1, ou -1 si absent (flags d'arc colles)
SvgPathFlag:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    call SvgSkipSepV
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .bad
    movzx eax,byte [rax]
    cmp eax,'0'
    je .zero
    cmp eax,'1'
    je .one
.bad:
    mov eax,-1
    jmp .out
.zero:
    inc qword [rbx+CTX_VPTR]
    xor eax,eax
    jmp .out
.one:
    inc qword [rbx+CTX_VPTR]
    mov eax,1
.out:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgEnsureSub : ouvre un sous-chemin au point courant si besoin
SvgEnsureSub:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    cmp qword [rbx+CTX_PATHOPEN],0
    jne .done
    cmp qword [rbx+CTX_HASCUR],0
    jne .have
    xor eax,eax
    mov [rbx+CTX_CURX],rax
    mov [rbx+CTX_CURY],rax
    mov [rbx+CTX_STARTX],rax
    mov [rbx+CTX_STARTY],rax
    mov qword [rbx+CTX_HASCUR],1
.have:
    call SvgSubStart
    movsd xmm0,[rbx+CTX_CURX]
    movsd xmm1,[rbx+CTX_CURY]
    call SvgPtAdd
    mov qword [rbx+CTX_PATHOPEN],1
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgArcTo : TMPD[16]=rx [17]=ry [18]=rotation deg, TMPI[7]=large,
; TMPI[8]=sweep, TMPD[19]=x2 [20]=y2 ; depuis CUR, ajoute les points,
; met a jour CUR. Conversion endpoint->centre (spec SVG F.6).
SvgArcTo:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,256
    ; -48 x1 -56 y1 -64 x2 -72 y2 -80 rx -88 ry -96 cosphi -104 sinphi
    ; -112 x1p -120 y1p -128 cxp -136 cyp -144 cx -152 cy -160 theta1
    ; -168 dtheta -176 steps -184 i
    movsd xmm0,[rbx+CTX_CURX]
    movsd [rbp-48],xmm0
    movsd xmm0,[rbx+CTX_CURY]
    movsd [rbp-56],xmm0
    movsd xmm0,[rbx+CTX_TMPD+152]
    movsd [rbp-64],xmm0
    movsd xmm0,[rbx+CTX_TMPD+160]
    movsd [rbp-72],xmm0
    movsd xmm0,[rbx+CTX_TMPD+128]
    movsd xmm1,[svg_absmask]
    andpd xmm0,xmm1
    movsd [rbp-80],xmm0
    movsd xmm0,[rbx+CTX_TMPD+136]
    andpd xmm0,xmm1
    movsd [rbp-88],xmm0
    ; meme point : rien
    movsd xmm0,[rbp-48]
    comisd xmm0,[rbp-64]
    jne .notsame
    movsd xmm0,[rbp-56]
    comisd xmm0,[rbp-72]
    je .done
.notsame:
    xorpd xmm1,xmm1
    movsd xmm0,[rbp-80]
    comisd xmm1,xmm0
    jae .line
    movsd xmm0,[rbp-88]
    comisd xmm1,xmm0
    jae .line
    movsd xmm0,[rbx+CTX_TMPD+144]
    call SvgSinCosDeg
    movsd [rbp-104],xmm0       ; sin phi
    movsd [rbp-96],xmm1        ; cos phi
    ; dx,dy demi-differences
    movsd xmm0,[rbp-48]
    subsd xmm0,[rbp-64]
    mulsd xmm0,[svg_d05]
    movsd [rbp-112],xmm0       ; dx temporaire
    movsd xmm0,[rbp-56]
    subsd xmm0,[rbp-72]
    mulsd xmm0,[svg_d05]
    movsd [rbp-120],xmm0       ; dy temporaire
    ; x1' = cos*dx+sin*dy ; y1' = -sin*dx+cos*dy
    movsd xmm0,[rbp-96]
    mulsd xmm0,[rbp-112]
    movsd xmm1,[rbp-104]
    mulsd xmm1,[rbp-120]
    addsd xmm0,xmm1
    movsd xmm1,[rbp-104]
    mulsd xmm1,[rbp-112]
    xorpd xmm2,xmm2
    subsd xmm2,xmm1
    movsd xmm1,[rbp-96]
    mulsd xmm1,[rbp-120]
    addsd xmm2,xmm1
    movsd [rbp-112],xmm0
    movsd [rbp-120],xmm2
    ; lambda
    movsd xmm0,[rbp-112]
    mulsd xmm0,xmm0
    movsd xmm1,[rbp-80]
    mulsd xmm1,xmm1
    divsd xmm0,xmm1
    movsd xmm1,[rbp-120]
    mulsd xmm1,xmm1
    movsd xmm2,[rbp-88]
    mulsd xmm2,xmm2
    divsd xmm1,xmm2
    addsd xmm0,xmm1
    movsd xmm1,[svg_d1]
    comisd xmm1,xmm0
    jae .lambdaok
    sqrtsd xmm0,xmm0
    movsd xmm1,[rbp-80]
    mulsd xmm1,xmm0
    movsd [rbp-80],xmm1
    movsd xmm1,[rbp-88]
    mulsd xmm1,xmm0
    movsd [rbp-88],xmm1
.lambdaok:
    ; coef
    movsd xmm0,[rbp-80]
    mulsd xmm0,xmm0
    movsd [rbp-128],xmm0       ; rx2
    movsd xmm0,[rbp-88]
    mulsd xmm0,xmm0
    movsd [rbp-136],xmm0       ; ry2
    movsd xmm0,[rbp-128]
    mulsd xmm0,[rbp-136]
    movsd xmm1,[rbp-128]
    movsd xmm2,[rbp-120]
    mulsd xmm2,xmm2
    mulsd xmm1,xmm2
    subsd xmm0,xmm1
    movsd xmm1,[rbp-136]
    movsd xmm2,[rbp-112]
    mulsd xmm2,xmm2
    mulsd xmm1,xmm2
    subsd xmm0,xmm1            ; num
    movsd xmm1,[rbp-128]
    movsd xmm2,[rbp-120]
    mulsd xmm2,xmm2
    mulsd xmm1,xmm2
    movsd xmm2,[rbp-136]
    movsd xmm3,[rbp-112]
    mulsd xmm3,xmm3
    mulsd xmm2,xmm3
    addsd xmm1,xmm2            ; den
    xorpd xmm2,xmm2
    comisd xmm2,xmm1
    jae .coef0
    divsd xmm0,xmm1
    xorpd xmm1,xmm1
    maxsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    jmp .coefhave
.coef0:
    xorpd xmm0,xmm0
.coefhave:
    ; signe : + si large != sweep
    mov rax,[rbx+CTX_TMPI+56]
    xor rax,[rbx+CTX_TMPI+64]
    test rax,rax
    jnz .coefpos
    xorpd xmm1,xmm1
    subsd xmm1,xmm0
    movsd xmm0,xmm1
.coefpos:
    movsd [rbp-128],xmm0       ; coef signe (rx2 libre)
    ; cx' = coef*rx*y1'/ry ; cy' = coef*(-ry*x1'/rx)
    mulsd xmm0,[rbp-80]
    mulsd xmm0,[rbp-120]
    divsd xmm0,[rbp-88]
    movsd [rbp-136],xmm0       ; cxp (ry2 libre)
    movsd xmm0,[rbp-128]
    mulsd xmm0,[rbp-88]
    mulsd xmm0,[rbp-112]
    divsd xmm0,[rbp-80]
    xorpd xmm1,xmm1
    subsd xmm1,xmm0
    movsd xmm0,xmm1            ; cyp dans xmm0
    movsd [rbp-128],xmm0       ; cyp (coef libre)
    ; centre : cx = cos*cxp - sin*cyp + (x1+x2)/2
    movsd xmm0,[rbp-96]
    mulsd xmm0,[rbp-136]
    movsd xmm1,[rbp-104]
    mulsd xmm1,[rbp-128]
    subsd xmm0,xmm1
    movsd xmm1,[rbp-48]
    addsd xmm1,[rbp-64]
    mulsd xmm1,[svg_d05]
    addsd xmm0,xmm1
    movsd [rbp-144],xmm0
    movsd xmm0,[rbp-104]
    mulsd xmm0,[rbp-136]
    movsd xmm1,[rbp-96]
    mulsd xmm1,[rbp-128]
    addsd xmm0,xmm1
    movsd xmm1,[rbp-56]
    addsd xmm1,[rbp-72]
    mulsd xmm1,[svg_d05]
    addsd xmm0,xmm1
    movsd [rbp-152],xmm0
    ; theta1 = atan2((y1'-cyp)/ry,(x1'-cxp)/rx)
    movsd xmm0,[rbp-120]
    subsd xmm0,[rbp-128]
    divsd xmm0,[rbp-88]
    movsd xmm1,[rbp-112]
    subsd xmm1,[rbp-136]
    divsd xmm1,[rbp-80]
    call SvgAtan2
    movsd [rbp-160],xmm0
    ; theta2 vecteur (-x1'-cxp, -y1'-cyp)
    xorpd xmm0,xmm0
    subsd xmm0,[rbp-120]
    subsd xmm0,[rbp-128]
    divsd xmm0,[rbp-88]
    xorpd xmm1,xmm1
    subsd xmm1,[rbp-112]
    subsd xmm1,[rbp-136]
    divsd xmm1,[rbp-80]
    call SvgAtan2
    subsd xmm0,[rbp-160]       ; dtheta brut
    cmp qword [rbx+CTX_TMPI+64],0
    je .sweepneg
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jbe .dthave
    addsd xmm0,[svg_d2pi]
    jmp .dthave
.sweepneg:
    xorpd xmm1,xmm1
    comisd xmm0,xmm1
    jbe .dthave
    subsd xmm0,[svg_d2pi]
.dthave:
    movsd [rbp-168],xmm0
    ; pas
    movsd xmm1,[svg_absmask]
    andpd xmm0,xmm1
    movsd xmm1,[rbp-80]
    maxsd xmm1,[rbp-88]
    mulsd xmm0,xmm1
    mulsd xmm0,[rbx+CTX_SCALEAPP]
    movsd xmm1,[svg_d4]
    divsd xmm0,xmm1
    call SvgCeilInt
    cmp rax,2
    jge .st1
    mov eax,2
.st1:
    cmp rax,512
    jle .st2
    mov eax,512
.st2:
    mov [rbp-176],rax
    mov qword [rbp-184],1
.steploop:
    mov rax,[rbp-184]
    cmp rax,[rbp-176]
    ja .stepdone
    cmp rax,[rbp-176]
    je .lastpoint
    cvtsi2sd xmm0,eax
    mov rax,[rbp-176]
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1
    mulsd xmm0,[rbp-168]
    addsd xmm0,[rbp-160]       ; theta
    call SvgSinCosRad
    ; point = c + R(phi)*(rx cos, ry sin)
    mulsd xmm1,[rbp-80]
    movsd [rbp-192],xmm1       ; ex
    mulsd xmm0,[rbp-88]
    movsd [rbp-200],xmm0       ; ey
    movsd xmm0,[rbp-96]
    mulsd xmm0,[rbp-192]
    movsd xmm1,[rbp-104]
    mulsd xmm1,[rbp-200]
    subsd xmm0,xmm1
    addsd xmm0,[rbp-144]
    movsd xmm1,[rbp-104]
    mulsd xmm1,[rbp-192]
    movsd xmm2,[rbp-96]
    mulsd xmm2,[rbp-200]
    addsd xmm1,xmm2
    addsd xmm1,[rbp-152]
    call SvgPtAdd
    jmp .stepnext
.lastpoint:
    movsd xmm0,[rbp-64]
    movsd xmm1,[rbp-72]
    call SvgPtAdd
.stepnext:
    inc qword [rbp-184]
    jmp .steploop
.stepdone:
    jmp .setcur
.line:
    movsd xmm0,[rbp-64]
    movsd xmm1,[rbp-72]
    call SvgPtAdd
.setcur:
    movsd xmm0,[rbp-64]
    movsd [rbx+CTX_CURX],xmm0
    movsd xmm0,[rbp-72]
    movsd [rbx+CTX_CURY],xmm0
.done:
    add rsp,256
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgParsePath : rcx=ptr, rdx=len (attribut d)
; Budget des paths : distinguer opcode et groupe NUMERIQUE (1..7
; arguments). Les groupes repetes sans opcode paient le meme cout. Le
; parcours des separateurs avance dans l'attribut borne par SVG_MAX_FILE.
; Chaque noeud de subdivision cubique est facture dans SvgFlattenCubic.
; Les plafonds de points/sous-ensembles, profondeur, raster, memoire,
; budget global et deadline restent inchanges.
SvgParsePath:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,192
    ; -48 cmd (majuscule) -56 relatif -64.. arguments doubles (8)
    mov [rbx+CTX_VPTR],rcx
    lea rax,[rcx+rdx]
    mov [rbx+CTX_VEND],rax
    mov qword [rbx+CTX_HASCUR],0
    mov qword [rbx+CTX_PATHOPEN],0
    mov qword [rbx+CTX_PREVCMD],0
    xor eax,eax
    mov [rbx+CTX_CURX],rax
    mov [rbx+CTX_CURY],rax
.cmdloop:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    call SvgSkipSepV
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .done
    movzx eax,byte [rax]
    ; lettre de commande ?
    cmp eax,'A'
    jb .bad
    cmp eax,'Z'
    jbe .cmdupper
    cmp eax,'a'
    jb .bad
    cmp eax,'z'
    ja .bad
    mov qword [rbp-56],1
    sub eax,32
    jmp .cmdhave
.cmdupper:
    mov qword [rbp-56],0
.cmdhave:
    mov [rbp-48],rax
    mov edx,1024                  ; actual opcode, not a second argument group
    call SvgBudgetCharge
    test eax,eax
    jz .done
    mov rax,[rbp-48]
    inc qword [rbx+CTX_VPTR]
    cmp eax,'Z'
    je .close
    ; valider commande
    cmp eax,'M'
    je .groups
    cmp eax,'L'
    je .groups
    cmp eax,'H'
    je .groups
    cmp eax,'V'
    je .groups
    cmp eax,'C'
    je .groups
    cmp eax,'S'
    je .groups
    cmp eax,'Q'
    je .groups
    cmp eax,'T'
    je .groups
    cmp eax,'A'
    je .groups
    jmp .bad
.close:
    cmp qword [rbx+CTX_PATHOPEN],0
    je .close2
    call SvgSubClose
    mov qword [rbx+CTX_PATHOPEN],0
.close2:
    mov rax,[rbx+CTX_STARTX]
    mov [rbx+CTX_CURX],rax
    mov rax,[rbx+CTX_STARTY]
    mov [rbx+CTX_CURY],rax
    mov qword [rbx+CTX_PREVCMD],'Z'
    jmp .cmdloop
.groups:
    mov r12d,1                 ; premier groupe
.grouploop:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    call SvgSkipSepV
    mov rax,[rbx+CTX_VPTR]
    cmp rax,[rbx+CTX_VEND]
    jae .cmdloop
    movzx eax,byte [rax]
    cmp eax,'A'
    jb .groupdo
    cmp eax,'Z'
    jbe .cmdloop
    cmp eax,'a'
    jb .groupdo
    cmp eax,'z'
    jbe .cmdloop
.groupdo:
    mov edx,2048                  ; actual argument group only
    call SvgBudgetCharge
    test eax,eax
    jz .done
    mov rax,[rbp-48]
    cmp rax,'M'
    je .gM
    cmp rax,'L'
    je .gL
    cmp rax,'H'
    je .gH
    cmp rax,'V'
    je .gV
    cmp rax,'C'
    je .gC
    cmp rax,'S'
    je .gS
    cmp rax,'Q'
    je .gQ
    cmp rax,'T'
    je .gT
    cmp rax,'A'
    je .gA
    jmp .bad
    ; lecture de 2 nombres -> [rbp-64],[rbp-72], relatif applique si demande
.gM:
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbp-64],xmm0
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbp-72],xmm0
    cmp qword [rbp-56],0
    je .mabs
    cmp qword [rbx+CTX_HASCUR],0
    je .mabs
    movsd xmm0,[rbp-64]
    addsd xmm0,[rbx+CTX_CURX]
    movsd [rbp-64],xmm0
    movsd xmm0,[rbp-72]
    addsd xmm0,[rbx+CTX_CURY]
    movsd [rbp-72],xmm0
.mabs:
    test r12d,r12d
    jz .masline
    ; move
    call SvgSubStart
    movsd xmm0,[rbp-64]
    movsd [rbx+CTX_CURX],xmm0
    movsd [rbx+CTX_STARTX],xmm0
    movsd xmm0,[rbp-72]
    movsd [rbx+CTX_CURY],xmm0
    movsd [rbx+CTX_STARTY],xmm0
    mov qword [rbx+CTX_HASCUR],1
    mov qword [rbx+CTX_PATHOPEN],1
    movsd xmm0,[rbp-64]
    movsd xmm1,[rbp-72]
    call SvgPtAdd
    mov qword [rbx+CTX_PREVCMD],'M'
    jmp .groupnext
.masline:
    ; paires implicites apres M = L (meme relativite)
    call SvgEnsureSub
    movsd xmm0,[rbp-64]
    movsd [rbx+CTX_CURX],xmm0
    movsd xmm0,[rbp-72]
    movsd [rbx+CTX_CURY],xmm0
    movsd xmm0,[rbp-64]
    movsd xmm1,[rbp-72]
    call SvgPtAdd
    mov qword [rbx+CTX_PREVCMD],'L'
    jmp .groupnext
.gL:
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbp-64],xmm0
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbp-72],xmm0
    cmp qword [rbp-56],0
    je .labs
    movsd xmm0,[rbp-64]
    addsd xmm0,[rbx+CTX_CURX]
    movsd [rbp-64],xmm0
    movsd xmm0,[rbp-72]
    addsd xmm0,[rbx+CTX_CURY]
    movsd [rbp-72],xmm0
.labs:
    call SvgEnsureSub
    movsd xmm0,[rbp-64]
    movsd [rbx+CTX_CURX],xmm0
    movsd xmm0,[rbp-72]
    movsd [rbx+CTX_CURY],xmm0
    movsd xmm0,[rbp-64]
    movsd xmm1,[rbp-72]
    call SvgPtAdd
    mov qword [rbx+CTX_PREVCMD],'L'
    jmp .groupnext
.gH:
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbp-64],xmm0
    cmp qword [rbp-56],0
    je .habs
    movsd xmm0,[rbp-64]
    addsd xmm0,[rbx+CTX_CURX]
    movsd [rbp-64],xmm0
.habs:
    call SvgEnsureSub
    movsd xmm0,[rbp-64]
    movsd [rbx+CTX_CURX],xmm0
    movsd xmm1,[rbx+CTX_CURY]
    call SvgPtAdd
    mov qword [rbx+CTX_PREVCMD],'L'
    jmp .groupnext
.gV:
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbp-72],xmm0
    cmp qword [rbp-56],0
    je .vabs
    movsd xmm0,[rbp-72]
    addsd xmm0,[rbx+CTX_CURY]
    movsd [rbp-72],xmm0
.vabs:
    call SvgEnsureSub
    movsd xmm0,[rbp-72]
    movsd [rbx+CTX_CURY],xmm0
    movsd xmm0,[rbx+CTX_CURX]
    movsd xmm1,[rbp-72]
    call SvgPtAdd
    mov qword [rbx+CTX_PREVCMD],'L'
    jmp .groupnext
.gC:
    xor r13d,r13d
.cread:
    cmp r13d,6
    jae .cdone
    call SvgPathNum
    test eax,eax
    jz .bad
    lea rax,[rbp-64]
    mov rcx,r13
    shl rcx,3
    sub rax,rcx
    movsd [rax],xmm0
    inc r13d
    jmp .cread
.cdone:
    cmp qword [rbp-56],0
    je .cabs
    xor r13d,r13d
.crel:
    cmp r13d,6
    jae .cabs
    lea rax,[rbp-64]
    mov rcx,r13
    shl rcx,3
    sub rax,rcx
    movsd xmm0,[rax]
    test r13d,1
    jnz .crely
    addsd xmm0,[rbx+CTX_CURX]
    jmp .crelstore
.crely:
    addsd xmm0,[rbx+CTX_CURY]
.crelstore:
    lea rax,[rbp-64]
    mov rcx,r13
    shl rcx,3
    sub rax,rcx
    movsd [rax],xmm0
    inc r13d
    jmp .crel
.cabs:
    call SvgEnsureSub
    movsd xmm0,[rbx+CTX_CURX]
    movsd xmm1,[rbx+CTX_CURY]
    movsd xmm2,[rbp-64]
    movsd xmm3,[rbp-72]
    movsd xmm4,[rbp-80]
    movsd xmm5,[rbp-88]
    movsd xmm6,[rbp-96]
    movsd xmm7,[rbp-104]
    xor eax,eax
    call SvgFlattenCubic
    movsd xmm0,[rbp-80]
    movsd [rbx+CTX_PCTRX],xmm0
    movsd xmm0,[rbp-88]
    movsd [rbx+CTX_PCTRY],xmm0
    movsd xmm0,[rbp-96]
    movsd [rbx+CTX_CURX],xmm0
    movsd xmm0,[rbp-104]
    movsd [rbx+CTX_CURY],xmm0
    mov qword [rbx+CTX_PREVCMD],'C'
    jmp .groupnext
.gS:
    xor r13d,r13d
.sread:
    cmp r13d,4
    jae .sdone
    call SvgPathNum
    test eax,eax
    jz .bad
    lea rax,[rbp-80]
    mov rcx,r13
    shl rcx,3
    sub rax,rcx
    movsd [rax],xmm0           ; x2 y2 x y dans -80..-104
    inc r13d
    jmp .sread
.sdone:
    cmp qword [rbp-56],0
    je .sabs
    xor r13d,r13d
.srel:
    cmp r13d,4
    jae .sabs
    lea rax,[rbp-80]
    mov rcx,r13
    shl rcx,3
    sub rax,rcx
    movsd xmm0,[rax]
    test r13d,1
    jnz .srely
    addsd xmm0,[rbx+CTX_CURX]
    jmp .srelstore
.srely:
    addsd xmm0,[rbx+CTX_CURY]
.srelstore:
    lea rax,[rbp-80]
    mov rcx,r13
    shl rcx,3
    sub rax,rcx
    movsd [rax],xmm0
    inc r13d
    jmp .srel
.sabs:
    ; x1 = reflexion si precedent C/S
    movsd xmm0,[rbx+CTX_CURX]
    movsd [rbp-64],xmm0
    movsd xmm0,[rbx+CTX_CURY]
    movsd [rbp-72],xmm0
    cmp qword [rbx+CTX_PREVCMD],'C'
    je .srefl
    cmp qword [rbx+CTX_PREVCMD],'S'
    jne .sgo
.srefl:
    movsd xmm0,[rbx+CTX_CURX]
    addsd xmm0,xmm0
    subsd xmm0,[rbx+CTX_PCTRX]
    movsd [rbp-64],xmm0
    movsd xmm0,[rbx+CTX_CURY]
    addsd xmm0,xmm0
    subsd xmm0,[rbx+CTX_PCTRY]
    movsd [rbp-72],xmm0
.sgo:
    call SvgEnsureSub
    movsd xmm0,[rbx+CTX_CURX]
    movsd xmm1,[rbx+CTX_CURY]
    movsd xmm2,[rbp-64]
    movsd xmm3,[rbp-72]
    movsd xmm4,[rbp-80]
    movsd xmm5,[rbp-88]
    movsd xmm6,[rbp-96]
    movsd xmm7,[rbp-104]
    xor eax,eax
    call SvgFlattenCubic
    movsd xmm0,[rbp-80]
    movsd [rbx+CTX_PCTRX],xmm0
    movsd xmm0,[rbp-88]
    movsd [rbx+CTX_PCTRY],xmm0
    movsd xmm0,[rbp-96]
    movsd [rbx+CTX_CURX],xmm0
    movsd xmm0,[rbp-104]
    movsd [rbx+CTX_CURY],xmm0
    mov qword [rbx+CTX_PREVCMD],'S'
    jmp .groupnext
.gQ:
    xor r13d,r13d
.qread:
    cmp r13d,4
    jae .qdone
    call SvgPathNum
    test eax,eax
    jz .bad
    lea rax,[rbp-64]
    mov rcx,r13
    shl rcx,3
    sub rax,rcx
    movsd [rax],xmm0     ; qx qy x y
    inc r13d
    jmp .qread
.qdone:
    cmp qword [rbp-56],0
    je .qabs
    xor r13d,r13d
.qrel:
    cmp r13d,4
    jae .qabs
    lea rax,[rbp-64]
    mov rcx,r13
    shl rcx,3
    sub rax,rcx
    movsd xmm0,[rax]
    test r13d,1
    jnz .qrely
    addsd xmm0,[rbx+CTX_CURX]
    jmp .qrelstore
.qrely:
    addsd xmm0,[rbx+CTX_CURY]
.qrelstore:
    lea rax,[rbp-64]
    mov rcx,r13
    shl rcx,3
    sub rax,rcx
    movsd [rax],xmm0
    inc r13d
    jmp .qrel
.qabs:
    movsd xmm0,[rbp-64]
    movsd [rbx+CTX_PCTRX],xmm0
    movsd xmm0,[rbp-72]
    movsd [rbx+CTX_PCTRY],xmm0
    jmp .quadgo
.gT:
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbp-80],xmm0
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbp-88],xmm0
    cmp qword [rbp-56],0
    je .tabs
    movsd xmm0,[rbp-80]
    addsd xmm0,[rbx+CTX_CURX]
    movsd [rbp-80],xmm0
    movsd xmm0,[rbp-88]
    addsd xmm0,[rbx+CTX_CURY]
    movsd [rbp-88],xmm0
.tabs:
    movsd xmm0,[rbx+CTX_CURX]
    movsd [rbp-64],xmm0
    movsd xmm0,[rbx+CTX_CURY]
    movsd [rbp-72],xmm0
    cmp qword [rbx+CTX_PREVCMD],'Q'
    je .trefl
    cmp qword [rbx+CTX_PREVCMD],'T'
    jne .tgo
.trefl:
    movsd xmm0,[rbx+CTX_CURX]
    addsd xmm0,xmm0
    subsd xmm0,[rbx+CTX_PCTRX]
    movsd [rbp-64],xmm0
    movsd xmm0,[rbx+CTX_CURY]
    addsd xmm0,xmm0
    subsd xmm0,[rbx+CTX_PCTRY]
    movsd [rbp-72],xmm0
.tgo:
    movsd xmm0,[rbp-64]
    movsd [rbx+CTX_PCTRX],xmm0
    movsd xmm0,[rbp-72]
    movsd [rbx+CTX_PCTRY],xmm0
    ; fin dans -80/-88, controle -64/-72 : normaliser vers quadgo
    ; quadgo attend controle -64/-72 et fin -80/-88
    jmp .quadgo2
.quadgo:
    ; Q : fin -80/-88 deja (arguments 3,4), controle -64/-72
.quadgo2:
    call SvgEnsureSub
    ; conversion quad -> cubic : c1=p0+2/3(q-p0), c2=p3+2/3(q-p3)
    movsd xmm0,[rbx+CTX_CURX]
    movsd [rbp-96],xmm0        ; p0x sauvegarde
    movsd xmm0,[rbx+CTX_CURY]
    movsd [rbp-104],xmm0
    movsd xmm2,[rbp-64]
    subsd xmm2,[rbp-96]
    mulsd xmm2,[svg_d23]
    addsd xmm2,[rbp-96]        ; c1x
    movsd xmm3,[rbp-72]
    subsd xmm3,[rbp-104]
    mulsd xmm3,[svg_d23]
    addsd xmm3,[rbp-104]       ; c1y
    movsd xmm4,[rbp-64]
    subsd xmm4,[rbp-80]
    mulsd xmm4,[svg_d23]
    addsd xmm4,[rbp-80]        ; c2x
    movsd xmm5,[rbp-72]
    subsd xmm5,[rbp-88]
    mulsd xmm5,[svg_d23]
    addsd xmm5,[rbp-88]        ; c2y
    movsd xmm0,[rbp-96]
    movsd xmm1,[rbp-104]
    movsd xmm6,[rbp-80]
    movsd xmm7,[rbp-88]
    xor eax,eax
    call SvgFlattenCubic
    movsd xmm0,[rbp-80]
    movsd [rbx+CTX_CURX],xmm0
    movsd xmm0,[rbp-88]
    movsd [rbx+CTX_CURY],xmm0
    cmp qword [rbp-48],'T'
    je .tprev
    mov qword [rbx+CTX_PREVCMD],'Q'
    jmp .groupnext
.tprev:
    mov qword [rbx+CTX_PREVCMD],'T'
    jmp .groupnext
.gA:
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbx+CTX_TMPD+128],xmm0
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbx+CTX_TMPD+136],xmm0
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbx+CTX_TMPD+144],xmm0
    call SvgPathFlag
    cmp eax,-1
    je .bad
    mov [rbx+CTX_TMPI+56],rax
    call SvgPathFlag
    cmp eax,-1
    je .bad
    mov [rbx+CTX_TMPI+64],rax
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbp-64],xmm0
    call SvgPathNum
    test eax,eax
    jz .bad
    movsd [rbp-72],xmm0
    cmp qword [rbp-56],0
    je .aabs
    movsd xmm0,[rbp-64]
    addsd xmm0,[rbx+CTX_CURX]
    movsd [rbp-64],xmm0
    movsd xmm0,[rbp-72]
    addsd xmm0,[rbx+CTX_CURY]
    movsd [rbp-72],xmm0
.aabs:
    movsd xmm0,[rbp-64]
    movsd [rbx+CTX_TMPD+152],xmm0
    movsd xmm0,[rbp-72]
    movsd [rbx+CTX_TMPD+160],xmm0
    call SvgEnsureSub
    call SvgArcTo
    mov qword [rbx+CTX_PREVCMD],'A'
    jmp .groupnext
.groupnext:
    xor r12d,r12d
    jmp .grouploop
.bad:
    mov eax,4
    mov edx,15
    call SvgSetErr
.done:
    add rsp,192
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgElemCategory : rcx=nom, rdx=len -> rax categorie (0 inconnu)
SvgElemCategory:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov r12,rcx
    mov r13,rdx
    lea r14,[svg_elem_table]
.loop:
    cmp qword [r14],0
    je .unknown
    mov rcx,r12
    mov rdx,r13
    mov r8,[r14]
    call SvgStrEqCI
    test eax,eax
    jnz .found
    add r14,16
    jmp .loop
.found:
    mov rax,[r14+8]
    jmp .out
.unknown:
    xor eax,eax
.out:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgAssignSlot : rcx=nom local, rdx=len, r8=valeur, r9=len valeur
SvgAssignSlot:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    cmp qword [rbx+CTX_CURSLOTS],0
    je .done
    mov r12,rcx
    mov r13,rdx
    mov r14,r8
    mov r15,r9
    lea rax,[svg_attr_table]
    mov [rbp-48],rax
.loop:
    mov rax,[rbp-48]
    cmp qword [rax],0
    je .done
    mov rcx,r12
    mov rdx,r13
    mov r8,[rax]
    call SvgStrEqCI
    test eax,eax
    jnz .found
    add qword [rbp-48],16
    jmp .loop
.found:
    mov rax,[rbp-48]
    mov rax,[rax+8]            ; slot
    shl rax,4
    add rax,[rbx+CTX_CURSLOTS]
    cmp qword [rax],0
    jne .done                  ; premier gagne
    mov [rax],r14
    mov [rax+8],r15
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; CSS V84: an explicitly limited local class cascade. Collection/validation
; precedes painting, including sheets that follow the matching geometry.
; No imports, URLs, external CSS, scripts or delegated rendering.
section .data
svg_css_class84 db 'class',0
svg_css_nz84 db 'nonzero',0
svg_namespace84 db 'http://www.w3.org/2000/svg'
svg_htmlns84 db 'http://www.w3.org/1999/xhtml'
align 8
svg_css_props84:
    dq svg_s_fill, SL_FILL, 0
    dq svg_s_stroke, SL_STROKE, 0
    dq svg_s_op, SL_OP, 1
    dq svg_s_fop, SL_FOP, 1
    dq svg_s_sop, SL_SOP, 1
    dq svg_s_sw, SL_SW, 1
    dq svg_s_rule, SL_RULE, 2
    dq svg_s_cliprule, SL_CLIPRULE, 2
    dq svg_s_stopcolor, SL_STOPCOLOR, 0
    dq svg_s_stopop, SL_STOPOP, 1
    dq svg_s_cap, SL_CAP, 3
    dq svg_s_join, SL_JOIN, 4
    dq 0,0,0
section .text

 ; rcx=attribute name, rdx=len, r8=URI, r9=len. Match the root QName's
; *own* binding (default namespace for an unprefixed root, otherwise the
; prefix declared on the root). No declaration remains accepted for legacy SVG.
SvgCheckRootNamespace84:
    cmp rdx,5
    jb .done
    cmp dword [rcx],'xmln'
    jne .done
    cmp byte [rcx+4],'s'
    jne .done
    mov r10,[rbx+CTX_TAGPOS]
    add r10,[rbx+CTX_BUF]
    inc r10
    mov r11,[rbx+CTX_NAMEPTR]
    sub r11,r10
    jnz .prefixed
    cmp rdx,5
    jne .done
    jmp .uri
.prefixed:
    lea rax,[r11+5]
    cmp rax,rdx
    jne .done
    cmp byte [rcx+5],':'
    jne .done
    dec r11                  ; root prefix length without colon
    add rcx,6
    xor eax,eax
.pref:
    cmp rax,r11
    jae .uri
    mov dl,[r10+rax]
    cmp dl,[rcx+rax]
    jne .done
    inc rax
    jmp .pref
.uri:
    test r9,r9
    jz .done
    lea r10,[svg_namespace84]
    mov r11d,svg_htmlns84-svg_namespace84
    cmp r9,r11
    jne .htmluri
    xor eax,eax
.match:
    mov dl,[r8+rax]
    cmp dl,[r10+rax]
    jne .htmluri
    inc rax
    cmp rax,r11
    jb .match
    ret
.htmluri:
    mov ecx,2
    cmp r9,28
    jne .bad
    lea r10,[svg_htmlns84]
    xor eax,eax
.xhtml:
    mov dl,[r8+rax]
    cmp dl,[r10+rax]
    jne .bad
    inc eax
    cmp eax,28
    jb .xhtml
    mov ecx,5
.bad:
    mov [rbx+CTX_ROOTNSBAD84],ecx
.done:
    ret

; XML/CSS ASCII whitespace (no escapes). rbX and all nonvolatiles preserved.
; rcx=cursor, rdx=end; returns rcx.
SvgCssWhitespace84:
    cmp rcx,rdx
    jae .done
    movzx eax,byte [rcx]
    cmp al,32
    je .more
    cmp al,9
    je .more
    cmp al,10
    je .more
    cmp al,13
    jne .done
.more:
    inc rcx
    jmp SvgCssWhitespace84
.done:
    ret

; Sheet text only: allow /* ... */ between tokens, not inside values.
; CF=1 for unclosed comments, never searches beyond end.
SvgCssSkip84:
    sub rsp,40
    call SvgCssWhitespace84
    add rsp,40
    lea rax,[rcx+2]
    cmp rax,rdx
    ja .ok
    cmp word [rcx],0x2a2f
    jne .ok
    add rcx,2
.seek:
    lea rax,[rcx+2]
    cmp rax,rdx
    ja .bad
    cmp word [rcx],0x2f2a
    je .next
    inc rcx
    jmp .seek
.next:
    add rcx,2
    jmp SvgCssSkip84
.ok:
    clc
    ret
.bad:
    stc
    ret

; ASCII class identifiers and property names. rcx advances, eax=len (0/fail).
SvgCssIdent84:
    mov r10,rcx
    cmp rcx,rdx
    jae .no
    movzx eax,byte [rcx]
    cmp al,'_'
    je .inc
    or al,32
    sub al,'a'
    cmp al,25
    ja .no
.inc:
    inc rcx
    cmp rcx,rdx
    jae .done
    movzx eax,byte [rcx]
    cmp al,'_'
    je .inc
    cmp al,'-'
    je .inc
    mov r11d,eax
    sub al,'0'
    cmp al,9
    jbe .inc
    mov eax,r11d
    or al,32
    sub al,'a'
    cmp al,25
    jbe .inc
.done:
    mov rax,rcx
    sub rax,r10
    cmp rax,63
    ja .no
    ret
.no:
    xor eax,eax
    ret

; Read style collected only directly below svg or a direct child defs.
; Returns eax=1 on complete supported sheet, 0 otherwise. 64KiB body,
; max 16 sheets and 128 total declarations, 32 bytes/declaration.
SvgCssCollectSheet84:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,256
    mov rax,[rbx+CTX_CSSNSHEET84]
    cmp rax,16
    jae .no
    mov r12,[rbx+CTX_BUF]
    mov r13,[rbx+CTX_POS]
    add r13,r12      ; first byte after >
    mov r14,[rbx+CTX_LEN]
    add r14,r12      ; file end
    mov rcx,r13
    lea rdx,[r13+65536]
    cmp rdx,r14
    cmova rdx,r14
    call SvgCssWhitespace84
    lea rax,[rcx+8]
    cmp rax,rdx
    ja .checkheader
    cmp dword [rcx],'</st'
    jne .checkheader
    cmp dword [rcx+4],'yle>'
    je .done                   ; empty sheet, metadata cannot affect pixels
.checkheader:
    mov rcx,[rbx+CTX_TAGPOS]
    lea rax,[r12+rcx+512]
    cmp r13,rax
    ja .no
    lea rcx,[r12+rcx+1]
    cmp rcx,[rbx+CTX_NAMEPTR]
    jne .no          ; no implicit interpretation of foreign prefixes
    add rcx,5         ; opening literal style checked by caller
    lea rdx,[r13-1]
    call SvgCssWhitespace84
    cmp rcx,rdx
    je .headerok
    lea rax,[rcx+4]
    cmp rax,rdx
    ja .no
    cmp dword [rcx],'type'
    jne .no
    add rcx,4
    call SvgCssWhitespace84
    cmp rcx,rdx
    jae .no
    cmp byte [rcx],'='
    jne .no
    inc rcx
    call SvgCssWhitespace84
    lea rax,[rcx+10]
    cmp rax,rdx
    ja .no
    mov al,[rcx]
    cmp al,39
    je .qtype
    cmp al,34
    jne .no
.qtype:
    cmp [rcx+9],al
    jne .no
    cmp dword [rcx+1],'text'
    jne .no
    cmp dword [rcx+5],'/css'
    jne .no
    add rcx,10
    call SvgCssWhitespace84
    cmp rcx,rdx
    jne .no
.headerok:
    ; Preserve body start for a size cap inclusive of leading whitespace.
    lea r15,[r13+65536]
    cmp r15,r14
    cmova r15,r14
    mov rcx,r13
    mov rdx,r15
    call SvgCssWhitespace84
    mov r12,rcx
    lea rax,[rcx+9]
    cmp rax,r15
    ja .plain
    cmp dword [rcx],'<![C'
    jne .plain
    cmp dword [rcx+4],'DATA'
    jne .plain
    cmp byte [rcx+8],'['
    jne .plain
    add r12,9
    mov r13,r12
.cdataseek:
    lea rax,[r13+3]
    cmp rax,r15
    ja .no
    cmp word [r13],']]'
    jne .cdnext
    cmp byte [r13+2],'>'
    je .cdfound
.cdnext:
    inc r13
    jmp .cdataseek
.cdfound:
    lea rcx,[r13+3]
    mov rdx,r15
    call SvgCssWhitespace84
    jmp .closecheck
.plain:
    mov r13,r12
.seek:
    cmp r13,r15
    jae .no
    cmp byte [r13],'<'
    je .found
    inc r13
    jmp .seek
.found:
    mov rcx,r13
.closecheck:
    lea rax,[rcx+7]
    cmp rax,r14
    ja .no
    cmp dword [rcx],'</st'
    jne .no
    cmp word [rcx+4],'yl'
    jne .no
    cmp byte [rcx+6],'e'
    jne .no
    add rcx,7
    mov rdx,r14
    call SvgCssWhitespace84
    cmp rcx,rdx
    jae .no
    cmp byte [rcx],'>'
    jne .no
    ; r12/r13 exact CSS byte span.
    mov rdx,r13
    sub rdx,r12
    lea rdx,[rdx*2+32]
    call SvgBudgetCharge
    test eax,eax
    jz .no
.rule:
    mov rcx,r12
    mov rdx,r13
    call SvgCssSkip84
    jc .no
    mov r12,rcx
    cmp r12,r13
    jae .done
    mov qword [rbp-80],0      ; comma-separated list (up to 8 class selectors)
.selector:
    cmp byte [r12],'.'
    jne .no
    cmp qword [rbp-80],8
    jae .no
    inc r12
    mov [rbp-40],r12          ; exact selector (case sensitive)
    mov rcx,r12
    mov rdx,r13
    call SvgCssIdent84
    test eax,eax
    jz .no
    mov r11,[rbp-80]
    shl r11,4
    mov r10,[rbp-40]
    mov [rbp+r11-240],r10
    mov [rbp+r11-232],rax
    inc qword [rbp-80]
    call SvgCssSkip84
    jc .no
    cmp rcx,r13
    jae .no
    cmp byte [rcx],','
    jne .openrule
    inc rcx
    call SvgCssSkip84
    jc .no
    cmp rcx,r13
    jae .no
    mov r12,rcx
    jmp .selector
.openrule:
    cmp byte [rcx],'{'
    jne .no
    lea r12,[rcx+1]
.decl:
    mov rcx,r12
    mov rdx,r13
    call SvgCssSkip84
    jc .no
    cmp rcx,r13
    jae .no
    mov r12,rcx
    cmp byte [r12],'}'
    je .nextrule
    cmp byte [r12],';'
    je .nextdecl
    mov r14,r12
    call SvgCssIdent84
    test eax,eax
    jz .no
    mov r12,rcx
    mov [rbp-56],rax
    ; The supported renderer/reference common subset uses lowercase names.
    xor ecx,ecx
.lowerprop:
    cmp rcx,rax
    jae .lowerok
    mov dl,[r14+rcx]
    sub dl,'A'
    cmp dl,25
    jbe .no
    inc ecx
    jmp .lowerprop
.lowerok:
    lea r15,[svg_css_props84]
.prop:
    mov r8,[r15]
    test r8,r8
    jz .no
    mov rcx,r14
    mov rdx,[rbp-56]
    call SvgStrEqCI
    test eax,eax
    jnz .propok
    add r15,24
    jmp .prop
.propok:
    mov rcx,r12
    mov rdx,r13
    call SvgCssSkip84
    jc .no
    cmp rcx,r13
    jae .no
    cmp byte [rcx],':'
    jne .no
    inc rcx
    call SvgCssSkip84
    jc .no
    mov r14,rcx
    ; Values are deliberately strict single tokens, max 32 bytes.
    ; No parentheses, escapes, imports, "!important" or entity references.
.val:
    cmp rcx,r13
    jae .no
    movzx eax,byte [rcx]
    cmp al,';'
    je .valend
    cmp al,'}'
    je .valend
    cmp al,32
    jbe .valend
    cmp al,'/'
    je .valend
    cmp al,'#'
    je .valnext
    cmp al,'.'
    je .valnext
    mov edx,eax
    sub al,'0'
    cmp al,9
    jbe .valnext
    mov eax,edx
    or al,32
    sub al,'a'
    cmp al,25
    ja .no
.valnext:
    inc rcx
    jmp .val
.valend:
    mov r12,rcx
    mov rax,rcx
    sub rax,r14
    test rax,rax
    jz .no
    cmp rax,32
    ja .no
    mov [rbp-64],rax
    mov rcx,r14
    mov rdx,rax
    cmp qword [r15+16],1
    je .number
    cmp qword [r15+16],2
    je .fillrule
    cmp qword [r15+16],3
    je .capword
    cmp qword [r15+16],4
    je .joinword
    call SvgParseColor
    test eax,eax
    jnz .no
    cmp qword [rbx+CTX_COLKIND],1   ; none / plain colour
    ja .no
    jmp .store
.capword:
    lea r8,[svg_s_square]
    call SvgStrEqCI
    test eax,eax
    jnz .store
    mov rcx,r14
    mov rdx,[rbp-64]
    lea r8,[svg_s_butt]
    jmp .orround
.joinword:
    lea r8,[svg_s_miter]
    call SvgStrEqCI
    test eax,eax
    jnz .store
    mov rcx,r14
    mov rdx,[rbp-64]
    lea r8,[svg_s_bevel]
.orround:
    call SvgStrEqCI
    test eax,eax
    jnz .store
    mov rcx,r14
    mov rdx,[rbp-64]
    lea r8,[svg_s_round]
    call SvgStrEqCI
    test eax,eax
    jz .no
    jmp .store
.fillrule:
    lea r8,[svg_s_evenodd]
    call SvgStrEqCI
    test eax,eax
    jnz .store
    mov rcx,r14
    mov rdx,[rbp-64]
    lea r8,[svg_css_nz84]
    call SvgStrEqCI
    test eax,eax
    jz .no
    jmp .store
.number:
    ; unsigned decimal, optionally a decimal point. No units/percent.
    xor r8d,r8d         ; digits
    xor r9d,r9d         ; dots
.numloop:
    cmp rcx,r12
    jae .numdone
    movzx eax,byte [rcx]
    inc rcx
    cmp al,'.'
    jne .numdigit
    inc r9d
    cmp r9d,1
    ja .no
    jmp .numloop
.numdigit:
    sub al,'0'
    cmp al,9
    ja .no
    inc r8d
    jmp .numloop
.numdone:
    test r8d,r8d
    jz .no
.store:
    xor r8d,r8d
.storeeach:
    cmp r8,[rbp-80]
    jae .stored
    mov rax,[rbx+CTX_CSSNDECL84]
    cmp rax,128
    jae .no
    shl rax,5
    add rax,[rbx+CTX_CSSTAB84]
    mov rcx,r8
    shl rcx,4
    mov rdx,[rbp+rcx-240]
    mov [rax],rdx
    mov ecx,[rbp+rcx-232]
    mov [rax+8],ecx
    mov ecx,[r15+8]
    mov [rax+12],ecx
    mov [rax+16],r14
    mov rcx,[rbp-64]
    mov [rax+24],rcx
    inc qword [rbx+CTX_CSSNDECL84]
    inc r8d
    jmp .storeeach
.stored:
    mov rcx,r12
    mov rdx,r13
    call SvgCssSkip84
    jc .no
    cmp rcx,r13
    jae .no
    mov r12,rcx
    cmp byte [rcx],'}'
    je .nextrule
    cmp byte [rcx],';'
    jne .no
.nextdecl:
    inc r12
    jmp .decl
.nextrule:
    inc r12
    jmp .rule
.done:
    mov rax,[rbx+CTX_CSSNSHEET84]
    mov rcx,[rbx+CTX_TAGPOS]
    mov [rbx+CTX_CSSSHEET84+rax*8],rcx
    inc qword [rbx+CTX_CSSNSHEET84]
    mov eax,1
    jmp .out
.no:
    xor eax,eax
.out:
    add rsp,256
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; Applying matching records in stylesheet order implements equal specificity;
; matching tokens must have equal bytes/length (neither prefix nor substring).
; Inline styles are evaluated later by the existing renderer.
SvgCssApply84:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,64
    mov r12,[rbx+CTX_CURSLOTS]
    test r12,r12
    jz .ok
    mov r13,[r12+SL_CLASS84*16]
    test r13,r13
    jz .ok
    mov rdx,[rbx+CTX_CSSNDECL84]
    test rdx,rdx
    jz .ok                ; unstyled class metadata never affects historical SVG
    mov r14,[r12+SL_CLASS84*16+8]
    cmp r14,512
    ja .unsupported
    lea rax,[r14+24]
    imul rdx,rax
    call SvgBudgetCharge
    test eax,eax
    jz .out
    ; XML entity substitution in class names is not implemented.
    xor ecx,ecx
.ent:
    cmp rcx,r14
    jae .start
    cmp byte [r13+rcx],'&'
    je .unsupported
    inc rcx
    jmp .ent
.start:
    mov r15,[rbx+CTX_CSSTAB84]
    mov rax,[rbx+CTX_CSSNDECL84]
    shl rax,5
    add rax,r15
    mov [rbp-40],rax
.decl:
    cmp r15,[rbp-40]
    jae .ok
    xor ecx,ecx
.token:
    cmp rcx,r14
    jae .advance
    cmp byte [r13+rcx],32
    ja .word
    inc rcx
    jmp .token
.word:
    mov r8,rcx
.endword:
    inc rcx
    cmp rcx,r14
    jae .match
    cmp byte [r13+rcx],32
    ja .endword
.match:
    mov rax,rcx
    sub rax,r8
    cmp eax,[r15+8]
    jne .token
    lea r8,[r13+r8]
    mov r9,[r15]
    xor edx,edx
.cmp:
    cmp rdx,rax
    jae .apply
    mov r10b,[r8+rdx]
    cmp r10b,[r9+rdx]
    jne .token
    inc rdx
    jmp .cmp
.apply:
    mov eax,[r15+12]
    shl eax,4
    mov rdx,[r15+16]
    mov [r12+rax],rdx
    mov rdx,[r15+24]
    mov [r12+rax+8],rdx
.advance:
    add r15,32
    jmp .decl
.ok:
    mov eax,1
    jmp .out
.unsupported:
    mov eax,4
    mov edx,9
    call SvgSetErr
    xor eax,eax
.out:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgClearSlots : rcx=ptr slots
SvgClearSlots:
    xor eax,eax
.loop:
    cmp rax,SVG_SLOT_SIZE
    jae .done
    mov qword [rcx+rax],0
    add rax,8
    jmp .loop
.done:
    ret

; SvgFindSeq : rcx=sequence cstr ; cherche depuis POS, POS apres si
; trouve -> eax 1, sinon eax 0 (POS inchange)
SvgFindSeq:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov r12,rcx
    xor r13d,r13d              ; longueur sequence
.len:
    cmp byte [r12+r13],0
    je .have
    inc r13
    jmp .len
.have:
    mov r14,[rbx+CTX_POS]
.outer:
    mov rax,r14
    add rax,r13
    cmp rax,[rbx+CTX_LEN]
    ja .notfound
    xor r15d,r15d
.inner:
    cmp r15,r13
    jae .found
    mov rax,[rbx+CTX_BUF]
    add rax,r14
    movzx eax,byte [rax+r15]
    cmp al,[r12+r15]
    jne .next
    inc r15
    jmp .inner
.next:
    inc r14
    jmp .outer
.found:
    lea rax,[r14+r13]
    mov [rbx+CTX_POS],rax
    mov eax,1
    jmp .out
.notfound:
    xor eax,eax
.out:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

section .data
svg_seq_comment_end db "-->",0
svg_seq_cdata_end db "]]>",0
svg_seq_pi_end db "?>",0
section .text

; SvgParseTag : POS sur '<'. -> eax 0 balise (NAMEPTR/NAMELEN locaux,
; SELFCLOSE, ENDTAG, slots collectes dans CURSLOTS si non nul),
; 1 special saute (commentaire/PI/DOCTYPE/CDATA), 2 erreur parse.
SvgParseTag:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,96
    ; -48 ptr courant (offset) -56 debut nom -64 fin nom -72 attrs
    mov rax,[rbx+CTX_POS]
    mov [rbx+CTX_TAGPOS],rax
    mov qword [rbx+CTX_SELFCLOSE],0
    mov qword [rbx+CTX_ENDTAG],0
    mov qword [rbp-72],0
    ; bornes
    lea rax,[rax+1]
    cmp rax,[rbx+CTX_LEN]
    jae .parseerr
    mov rcx,[rbx+CTX_BUF]
    add rcx,[rbx+CTX_POS]
    movzx eax,byte [rcx+1]
    cmp eax,'!'
    je .bang
    cmp eax,'?'
    je .pi
    cmp eax,'/'
    je .endtag
    ; balise ouvrante
    mov rax,[rbx+CTX_POS]
    inc rax
    mov [rbp-48],rax
    call .readname
    test eax,eax
    jz .parseerr
.attrloop:
    call .skipws
    mov rax,[rbp-48]
    cmp rax,[rbx+CTX_LEN]
    jae .parseerr
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    cmp eax,'>'
    je .tagdone
    cmp eax,'/'
    je .selfclose
    ; nom attribut
    inc qword [rbp-72]
    cmp qword [rbp-72],512
    ja .parseerr
    mov rax,[rbp-48]
    mov [rbp-56],rax
.anameloop:
    mov rax,[rbp-48]
    cmp rax,[rbx+CTX_LEN]
    jae .parseerr
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    cmp eax,' '
    je .anamedone
    cmp eax,9
    je .anamedone
    cmp eax,10
    je .anamedone
    cmp eax,13
    je .anamedone
    cmp eax,'='
    je .anamedone
    cmp eax,'>'
    je .anamedone
    cmp eax,'/'
    je .anamedone
    inc qword [rbp-48]
    jmp .anameloop
.anamedone:
    mov rax,[rbp-48]
    sub rax,[rbp-56]
    jz .parseerr
    mov [rbp-64],rax           ; longueur nom attribut
    call .skipws
    ; valeur par defaut vide
    mov rax,[rbx+CTX_BUF]
    add rax,[rbp-48]
    mov [rbp-80],rax           ; ptr valeur
    mov qword [rbp-88],0       ; len valeur
    mov rax,[rbp-48]
    cmp rax,[rbx+CTX_LEN]
    jae .parseerr
    mov rcx,[rbx+CTX_BUF]
    cmp byte [rcx+rax],'='
    jne .assign
    inc qword [rbp-48]
    call .skipws
    mov rax,[rbp-48]
    cmp rax,[rbx+CTX_LEN]
    jae .parseerr
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    cmp eax,'"'
    je .quoted
    cmp eax,39
    je .quoted
    ; valeur sans guillemets (tolere)
    mov rax,[rbp-48]
    mov rcx,[rbx+CTX_BUF]
    lea rcx,[rcx+rax]
    mov [rbp-80],rcx
.uqloop:
    mov rax,[rbp-48]
    cmp rax,[rbx+CTX_LEN]
    jae .uqdone
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    cmp eax,' '
    je .uqdone
    cmp eax,9
    je .uqdone
    cmp eax,10
    je .uqdone
    cmp eax,13
    je .uqdone
    cmp eax,'>'
    je .uqdone
    cmp eax,'/'
    je .uqcheck
    inc qword [rbp-48]
    inc qword [rbp-88]
    jmp .uqloop
.uqcheck:
    ; '/' suivi de '>' termine la valeur
    mov rax,[rbp-48]
    inc rax
    cmp rax,[rbx+CTX_LEN]
    jae .uqdone
    mov rcx,[rbx+CTX_BUF]
    cmp byte [rcx+rax],'>'
    je .uqdone
    inc qword [rbp-48]
    inc qword [rbp-88]
    jmp .uqloop
.uqdone:
    jmp .assign
.quoted:
    mov [rbp-96],rax           ; guillemet
    inc qword [rbp-48]
    mov rax,[rbp-48]
    mov rcx,[rbx+CTX_BUF]
    lea rcx,[rcx+rax]
    mov [rbp-80],rcx
.qloop:
    ; SWAR 8 o : les valeurs base64/path/style font l'essentiel des
    ; octets d'un SVG a images embarquees (appart_t : 465 Kio base64
    ; balayes 3 fois octet par octet avant). Jamais hors bornes.
    mov rax,[rbx+CTX_LEN]
    sub rax,[rbp-48]
    cmp rax,8
    jb .qtail
    mov rcx,[rbx+CTX_BUF]
    add rcx,[rbp-48]
    mov rdx,[rcx]
    mov rax,[rbp-96]           ; guillemet
    mov r8,0x0101010101010101
    imul rax,r8                ; diffuse sur 8 octets
    xor rdx,rax
    mov r9,rdx
    sub r9,r8
    not rdx
    and r9,rdx
    mov r8,0x8080808080808080
    test r9,r8
    jnz .qtail
    add qword [rbp-48],8
    add qword [rbp-88],8
    jmp .qloop
.qtail:
    mov rax,[rbp-48]
    cmp rax,[rbx+CTX_LEN]
    jae .parseerr
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    cmp rax,[rbp-96]
    je .qdone
    inc qword [rbp-48]
    inc qword [rbp-88]
    jmp .qloop
.qdone:
    inc qword [rbp-48]         ; guillemet fermant
.assign:
    ; Validate only the explicit namespace binding of the root QName.
    ; Unknown metadata and unrelated xmlns:prefix declarations remain inert.
    lea rax,[rbx+CTX_ROOTSLOTS]
    cmp [rbx+CTX_CURSLOTS],rax
    jne .assignedns84
    mov rcx,[rbx+CTX_BUF]
    add rcx,[rbp-56]
    mov rdx,[rbp-64]
    mov r8,[rbp-80]
    mov r9,[rbp-88]
    call SvgCheckRootNamespace84
.assignedns84:
    ; nom local (apres ':')
    mov rcx,[rbx+CTX_BUF]
    add rcx,[rbp-56]
    mov rdx,[rbp-64]
    call SvgLocalName          ; -> rcx/rdx locaux
    mov r8,[rbp-80]
    mov r9,[rbp-88]
    call SvgAssignSlot
    jmp .attrloop
.selfclose:
    mov rax,[rbp-48]
    inc rax
    cmp rax,[rbx+CTX_LEN]
    jae .parseerr
    mov rcx,[rbx+CTX_BUF]
    cmp byte [rcx+rax],'>'
    jne .parseerr
    mov qword [rbx+CTX_SELFCLOSE],1
    lea rax,[rax+1]
    jmp .startcomplete
.tagdone:
    mov rax,[rbp-48]
    inc rax
.startcomplete:
    mov [rbx+CTX_POS],rax
    cmp qword [rbx+CTX_CSSREADY84],0
    je .startok
    call SvgCssApply84
    test eax,eax
    jz .csserr
.startok:
    xor eax,eax
    jmp .out
.csserr:
    mov eax,2
    jmp .out
.endtag:
    mov qword [rbx+CTX_ENDTAG],1
    mov rax,[rbx+CTX_POS]
    add rax,2
    mov [rbp-48],rax
    call .readname
    test eax,eax
    jz .parseerr
    ; sauter jusqu'a '>'
.etloop:
    mov rax,[rbp-48]
    cmp rax,[rbx+CTX_LEN]
    jae .parseerr
    mov rcx,[rbx+CTX_BUF]
    cmp byte [rcx+rax],'>'
    je .etdone
    inc qword [rbp-48]
    jmp .etloop
.etdone:
    mov rax,[rbp-48]
    inc rax
    mov [rbx+CTX_POS],rax
    xor eax,eax
    jmp .out
.bang:
    ; commentaire, CDATA ou DOCTYPE
    mov rax,[rbx+CTX_POS]
    lea rcx,[rax+4]
    cmp rcx,[rbx+CTX_LEN]
    ja .doctype
    mov rcx,[rbx+CTX_BUF]
    cmp word [rcx+rax+2],0x2d2d    ; "--"
    je .comment
    lea rcx,[rax+9]
    cmp rcx,[rbx+CTX_LEN]
    ja .doctype
    mov rcx,[rbx+CTX_BUF]
    lea rcx,[rcx+rax]
    cmp dword [rcx+2],0x54414443    ; "CDAT" petit-boutiste
    jne .doctype
    cmp word [rcx+6],0x5b41         ; "A["
    jne .doctype
    lea rcx,[svg_seq_cdata_end]
    call SvgFindSeq
    test eax,eax
    jz .parseerr
    mov eax,1
    jmp .out
.comment:
    lea rcx,[svg_seq_comment_end]
    call SvgFindSeq
    test eax,eax
    jz .parseerr
    mov eax,1
    jmp .out
.doctype:
    ; sauter jusqu'a '>' hors subset [ ] et hors guillemets
    mov rax,[rbx+CTX_POS]
    mov [rbp-48],rax
    xor r12d,r12d              ; profondeur crochets
    xor r13d,r13d              ; guillemet courant ou 0
.dtloop:
    mov rax,[rbp-48]
    cmp rax,[rbx+CTX_LEN]
    jae .parseerr
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    test r13d,r13d
    jnz .dtquote
    cmp eax,'"'
    je .dtqopen
    cmp eax,39
    je .dtqopen
    cmp eax,'['
    je .dtbopen
    cmp eax,']'
    je .dtbclose
    cmp eax,'>'
    jne .dtnext
    test r12d,r12d
    jz .dtdone
    jmp .dtnext
.dtqopen:
    mov r13d,eax
    jmp .dtnext
.dtquote:
    cmp eax,r13d
    jne .dtnext
    xor r13d,r13d
    jmp .dtnext
.dtbopen:
    inc r12d
    jmp .dtnext
.dtbclose:
    test r12d,r12d
    jz .dtnext
    dec r12d
.dtnext:
    inc qword [rbp-48]
    jmp .dtloop
.dtdone:
    mov rax,[rbp-48]
    inc rax
    mov [rbx+CTX_POS],rax
    mov eax,1
    jmp .out
.pi:
    lea rcx,[svg_seq_pi_end]
    call SvgFindSeq
    test eax,eax
    jz .parseerr
    mov eax,1
    jmp .out
.parseerr:
    xor eax,eax
    mov edx,1
    call SvgSetErr
    mov eax,2
.out:
    add rsp,96
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret
; sous-routines locales (cadre SvgParseTag, pas de push rbp)
.skipws:
    mov rax,[rbp-48]
.swloop:
    cmp rax,[rbx+CTX_LEN]
    jae .swdone
    mov rcx,[rbx+CTX_BUF]
    movzx edx,byte [rcx+rax]
    cmp edx,' '
    je .swadv
    cmp edx,9
    je .swadv
    cmp edx,10
    je .swadv
    cmp edx,13
    je .swadv
    jmp .swdone
.swadv:
    inc rax
    jmp .swloop
.swdone:
    mov [rbp-48],rax
    ret
.readname:
    ; [rbp-48]=offset debut -> NAMEPTR/NAMELEN locaux, eax 1/0
    mov rax,[rbp-48]
    mov [rbp-56],rax
.rnloop:
    mov rax,[rbp-48]
    cmp rax,[rbx+CTX_LEN]
    jae .rndone
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    cmp eax,' '
    je .rndone
    cmp eax,9
    je .rndone
    cmp eax,10
    je .rndone
    cmp eax,13
    je .rndone
    cmp eax,'>'
    je .rndone
    cmp eax,'/'
    je .rndone
    cmp eax,'='
    je .rndone
    cmp eax,'<'
    je .rndone
    inc qword [rbp-48]
    jmp .rnloop
.rndone:
    mov rax,[rbp-48]
    sub rax,[rbp-56]
    jz .rnbad
    mov rcx,[rbx+CTX_BUF]
    add rcx,[rbp-56]
    mov rdx,rax
    call SvgLocalName
    mov [rbx+CTX_NAMEPTR],rcx
    mov [rbx+CTX_NAMELEN],rdx
    mov eax,1
    ret
.rnbad:
    xor eax,eax
    ret

; SvgLocalName : rcx=ptr, rdx=len -> rcx/rdx apres le premier ':'
SvgLocalName:
    xor eax,eax
.loop:
    cmp rax,rdx
    jae .done
    cmp byte [rcx+rax],':'
    je .found
    inc rax
    jmp .loop
.found:
    lea rcx,[rcx+rax+1]
    sub rdx,rax
    dec rdx
.done:
    ret

; SvgFindNextTag : POS avance jusqu'a '<' -> eax 1, ou EOF eax 0
; Balayage SWAR 8 o (jamais hors [buf,buf+len) : pages de garde).
SvgFindNextTag:
    mov rax,[rbx+CTX_POS]
.loop:
    mov rcx,[rbx+CTX_LEN]
    sub rcx,rax
    cmp rcx,8
    jb .tail
    mov rcx,[rbx+CTX_BUF]
    mov rdx,[rcx+rax]
    mov r8,0x3c3c3c3c3c3c3c3c   ; '<' diffuse
    xor rdx,r8
    mov r8,0x0101010101010101
    mov r9,rdx
    sub r9,r8
    not rdx
    and r9,rdx
    mov r8,0x8080808080808080
    test r9,r8
    jz .adv8
    ; '<' dans ce mot : rebalayer octet par octet (<=8)
.tail:
    cmp rax,[rbx+CTX_LEN]
    jae .eof
    mov rcx,[rbx+CTX_BUF]
    cmp byte [rcx+rax],'<'
    je .found
    inc rax
    jmp .loop
.adv8:
    add rax,8
    jmp .loop
.found:
    mov [rbx+CTX_POS],rax
    mov eax,1
    ret
.eof:
    mov [rbx+CTX_POS],rax
    xor eax,eax
    ret

; SvgSkipSubtree : balise ouvrante deja parsee, non auto-fermante.
; SKIPCHECK=1 : animation/script dedans -> erreur 4/10.
SvgSkipSubtree:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    mov r12d,1                 ; profondeur
.loop:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    call SvgFindNextTag
    test eax,eax
    jz .eof
    mov qword [rbx+CTX_CURSLOTS],0
    call SvgParseTag
    cmp eax,1
    je .loop
    cmp eax,2
    je .done
    cmp qword [rbx+CTX_ENDTAG],0
    jne .end
.depth:
    cmp qword [rbx+CTX_SELFCLOSE],0
    jne .loop
    inc r12d
    cmp r12d,512
    ja .toodeep
    jmp .loop
.end:
    dec r12d
    jnz .loop
    jmp .done
.toodeep:
    xor eax,eax
    mov edx,3
    call SvgSetErr
    jmp .done
.eof:
    xor eax,eax
    mov edx,1
    call SvgSetErr
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgPushState / SvgPopState
SvgPushState:
    cmp qword [rbx+CTX_DEPTH],SVG_MAX_DEPTH
    jae .limit
    mov rax,[rbx+CTX_DEPTH]
    imul rax,SVG_STATE_SIZE
    add rax,[rbx+CTX_STATE]
    lea rcx,[rax+SVG_STATE_SIZE]
    xor edx,edx
.loop:
    cmp rdx,SVG_STATE_SIZE
    jae .done
    mov r8,[rax+rdx]
    mov [rcx+rdx],r8
    add rdx,8
    jmp .loop
.done:
    ; clip-path/filter non herites : effaces dans le nouvel etat
    mov qword [rcx+ST_CLIPPTR],0
    mov qword [rcx+ST_CLIPLEN],0
    mov qword [rcx+ST_FILTERPTR],0
    mov qword [rcx+ST_FILTERLEN],0
    inc qword [rbx+CTX_DEPTH]
    ret
.limit:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    xor eax,eax
    mov edx,3
    call SvgSetErr
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

SvgPopState:
    cmp qword [rbx+CTX_DEPTH],0
    je .done
    dec qword [rbx+CTX_DEPTH]
.done:
    ret

; ---- image embarquee (data: URI) ----
; SvgRenderImage : etat pousse, CURSLOTS = attributs de <image>.
; Couvert : href/xlink:href data: URI (base64 ou percent-encode),
; contenu renifle par magic (PNG/JPEG/GIF) et decode par les
; decodeurs maison de decoders.inc (inclus avant svg.inc dans
; main.asm et les harnais) avec budget/deadline partages info+72/+80.
; x/y/width/height (%, unites), width/height absents = intrinseque
; (un seul absent = ratio conserve, comme librsvg), <=0 = rien.
; preserveAspectRatio meet/slice/none + alignements, clip-path et
; filter feGaussianBlur via Fx (bbox = rect), opacity/visibility,
; transform quelconque (inverse par pixel), image-rendering
; pixelated/optimizeSpeed/crisp-edges = plus proche voisin sans mip.
; Sinon pre-filtrage mip boite 2x2 premultiplie en place jusqu'a
; <=2 px source par px device (moyenne geometrique des echelles
; axes) puis bilineaire : sans mip, une icone 128->6 px aliasait.
; Cache 1 entree exact (memcmp href + niveau mip + thumb JPEG) :
; SweetHome3D repete la meme icone 21 fois (appart_t), le decodage
; PNG domine alors le rendu. Hors canvas / visibility hidden /
; opacity 0 / clipPath : rien, sans decodage ni erreur (librsvg).
; Externe (fichier/http), format inconnu, corrompu, trop gros
; (data >6 Mio, pixels >16 Mio=4 Mpx, work decodeur >18 Mio) :
; retour 4 detail 7 comme avant. Budget depasse : detail 33.
; Locaux : -48 x -56 y -64 w -72 h -80 href -88 hreflen -96 data
; -104 datalen -112 b64 -120 decW -128 decH -136 srcW -144 srcH
; -152 niveau -160 thumbJPEG -168 opacite -176..-200 rect contenu
; -208..-248 matrice -256..-296 inverse u/v -304..-328 bbox device
; -336 nearest -344 wpresent -352 hpresent -360 origDecW -368 origDecH
; Fx en rbp-640, info decodeur en rbp-768.
SvgRenderImage:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,1024
    cmp qword [rbx+CTX_CLIPMODE],0
    jne .done                  ; image dans clipPath : ignoree (librsvg)
    inc qword [rbx+CTX_SHAPES]
    cmp qword [rbx+CTX_SHAPES],10000
    ja .limit
    call SvgStatePtr
    cmp qword [rax+ST_VIS],0
    je .done
    movsd xmm0,[rax+ST_OP]
    call SvgClamp01
    movsd [rbp-952],xmm0
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done                  ; opacite 0 (ou NaN) : rien a peindre
    ; matrice copiee (BeginFx/clip peuvent pousser des etats)
    call SvgStatePtr
    xor ecx,ecx
.matcopy:
    cmp rcx,6
    jae .matdone
    mov rdx,[rax+rcx*8]
    lea r8,[rbp-208]
    mov [r8+rcx*8],rdx
    inc rcx
    jmp .matcopy
.matdone:
    ; x/y/w/h
    mov eax,SL_X
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-48],xmm0
    mov eax,SL_Y
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-56],xmm0
    mov eax,SL_W
    call SvgSlotPresent
    mov [rbp-344],rax
    mov eax,SL_W
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-64],xmm0
    mov eax,SL_H
    call SvgSlotPresent
    mov [rbp-352],rax
    mov eax,SL_H
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-72],xmm0
    ; present et <=0/NaN : desactive (spec), sans erreur
    cmp qword [rbp-344],0
    je .wok
    movsd xmm0,[rbp-64]
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
.wok:
    cmp qword [rbp-352],0
    je .hok
    movsd xmm0,[rbp-72]
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
.hok:
    ; bbox device si w/h connus : hors canvas = rien, sans decodage
    cmp qword [rbp-344],0
    je .href
    cmp qword [rbp-352],0
    je .href
    call .bboxcalc
    test eax,eax
    jz .done
.href:
    mov eax,SL_HREF
    call SvgSlotVal
    test rax,rax
    jz .err7
    mov rcx,rax
    call SvgTrim               ; rdx = len
    test rdx,rdx
    jz .err7
    mov [rbp-80],rcx
    mov [rbp-88],rdx
    cmp rdx,6
    jb .err7
    mov rdx,5
    lea r8,[svg_s_data]
    call SvgStrEqCI            ; rcx deja href, compare 5 car. a "data:"
    test eax,eax
    jz .err7                   ; externe : pas d'E/S dans le decodeur
    ; virgule separatrice (en-tete court, borne 256)
    mov rcx,[rbp-80]
    xor edx,edx
.commaloop:
    cmp rdx,[rbp-88]
    jae .err7
    cmp rdx,256
    jae .err7
    cmp byte [rcx+rdx],','
    je .commafound
    inc rdx
    jmp .commaloop
.commafound:
    mov [rbp-776],rdx          ; position virgule
    mov qword [rbp-112],0
    mov rcx,[rbp-80]
    lea r8,[svg_s_base64]
    call SvgContainsCI         ; rdx = longueur en-tete seulement
    mov [rbp-112],rax
    mov rax,[rbp-776]
    mov rcx,[rbp-80]
    lea rcx,[rcx+rax+1]
    mov [rbp-96],rcx
    mov rax,[rbp-88]
    sub rax,[rbp-776]
    dec rax
    mov [rbp-104],rax
    ; nearest ?
    mov qword [rbp-336],0
    mov eax,SL_IMGRENDER
    call SvgSlotVal
    test rax,rax
    jz .neareststyle
    mov rcx,rax
    lea r8,[svg_s_pixelated]
    call SvgContainsCI
    test eax,eax
    jnz .nearestyes
    mov eax,SL_IMGRENDER
    call SvgSlotVal
    mov rcx,rax
    lea r8,[svg_s_crispspeed]
    call SvgContainsCI
    test eax,eax
    jnz .nearestyes
    mov eax,SL_IMGRENDER
    call SvgSlotVal
    mov rcx,rax
    lea r8,[svg_s_crispedges]
    call SvgContainsCI
    test eax,eax
    jz .neareststyle
.nearestyes:
    mov qword [rbp-336],1
    jmp .thumbcalc
.neareststyle:
    mov eax,SL_STYLE
    call SvgSlotVal
    test rax,rax
    jz .thumbcalc
    mov [rbp-776],rax
    mov [rbp-784],rdx
    mov rcx,rax
    lea r8,[svg_s_imgrender]
    call SvgContainsCI
    test eax,eax
    jz .thumbcalc
    mov rcx,[rbp-776]
    mov rdx,[rbp-784]
    lea r8,[svg_s_pixelated]
    call SvgContainsCI
    test eax,eax
    jnz .nearestyes
    mov rcx,[rbp-776]
    mov rdx,[rbp-784]
    lea r8,[svg_s_crispspeed]
    call SvgContainsCI
    test eax,eax
    jnz .nearestyes
    mov rcx,[rbp-776]
    mov rdx,[rbp-784]
    lea r8,[svg_s_crispedges]
    call SvgContainsCI
    test eax,eax
    jnz .nearestyes
.thumbcalc:
    ; thumb JPEG : 2x le grand cote device (denominateur maison),
    ; borne 16..4096 ; sans bbox connue, 2x la boite vignette
    mov rax,[rbx+CTX_THUMB]
    add rax,rax
    cmp qword [rbp-344],0
    je .thumbset
    cmp qword [rbp-352],0
    je .thumbset
    mov rax,[rbp-320]
    sub rax,[rbp-304]
    mov rcx,[rbp-328]
    sub rcx,[rbp-312]
    cmp rax,rcx
    jae .thumbhave
    mov rax,rcx
.thumbhave:
    add rax,rax
.thumbset:
    cmp rax,16
    jae .thumbmin
    mov eax,16
.thumbmin:
    cmp rax,4096
    jbe .thumbmax
    mov eax,4096
.thumbmax:
    mov [rbp-160],rax
    ; ---- cache exact ? ----
    cmp qword [rbx+CTX_IMGCACHEOK],0
    je .decode
    mov rax,[rbp-88]
    cmp rax,[rbx+CTX_IMGCACHELEN]
    jne .decode
    mov rdx,rax
    shr rdx,3
    add rdx,256
    call SvgBudgetCharge       ; memcmp proportionnel
    test eax,eax
    jz .done
    mov rcx,[rbp-80]
    mov rdx,[rbx+CTX_IMGCACHEPTR]
    xor r8d,r8d
.cachecmp:
    cmp r8,[rbp-88]
    jae .cacheeq
    movzx eax,byte [rcx+r8]
    cmp al,[rdx+r8]
    jne .decode
    inc r8
    jmp .cachecmp
.cacheeq:
    ; niveau desire depuis les dims d'origine en cache
    mov rax,[rbx+CTX_IMGCACHESRCW]
    mov [rbp-136],rax
    mov rax,[rbx+CTX_IMGCACHESRCH]
    mov [rbp-144],rax
    mov rax,[rbx+CTX_IMGCACHEOW]
    mov [rbp-360],rax
    mov rax,[rbx+CTX_IMGCACHEOH]
    mov [rbp-368],rax
    call .fillwh
    call .contentrect
    call .levelcalc
    mov rax,[rbp-152]
    cmp rax,[rbx+CTX_IMGCACHELEVEL]
    jne .decode
    cmp qword [rbx+CTX_IMGCACHEFMT],2
    jne .cachehit              ; thumb ne concerne que JPEG
    mov rax,[rbp-160]
    cmp rax,[rbx+CTX_IMGCACHETHUMB]
    jne .decode
.cachehit:
    mov rax,[rbx+CTX_IMGCACHEW]
    mov [rbp-120],rax
    mov rax,[rbx+CTX_IMGCACHEH]
    mov [rbp-128],rax
    jmp .fx
    ; ---- decodage ----
.decode:
    mov qword [rbx+CTX_IMGCACHEOK],0
    mov rdx,[rbp-88]
    shr rdx,2
    add rdx,1024
    call SvgBudgetCharge
    test eax,eax
    jz .done
    cmp qword [rbx+CTX_IMGPRESENT],0
    je .err7                   ; regions absentes (scan faux negatif)
    call .datadecode           ; -> rax longueur ou -1
    cmp rax,-1
    je .err7
    mov [rbp-776],rax          ; longueur decodee
    cmp rax,8
    jb .err7
    mov rcx,[rbx+CTX_IMGDATA]
    cmp dword [rcx],0x474E5089 ; PNG
    je .png
    cmp word [rcx],0xD8FF      ; JPEG
    je .jpeg
    cmp dword [rcx],0x38464947 ; "GIF8"
    je .gif
    jmp .err7
.png:
    lea r12,[DecodePngNative]
    mov qword [rbp-160],0      ; thumb sans objet (pleine resolution)
    mov qword [rbp-840],1      ; format cache
    jmp .calldec
.jpeg:
    lea r12,[DecodeJpegNative]
    mov qword [rbp-840],2
    jmp .calldec
.gif:
    lea r12,[DecodeGifNative]
    mov qword [rbp-160],0
    mov qword [rbp-840],3
.calldec:
    lea rdi,[rbp-768]
    xor eax,eax
.infozero:
    cmp rax,128
    jae .infozerodone
    mov qword [rdi+rax],0
    add rax,8
    jmp .infozero
.infozerodone:
    mov rax,[rbx+CTX_IMGPIX]
    mov [rbp-768+16],rax
    mov rax,[rbx+CTX_IMGWORK]
    mov [rbp-768+24],rax
    mov qword [rbp-768+32],SVG_IMG_WORK_CAP
    mov qword [rbp-768+48],SVG_IMG_PIX_CAP
    mov rax,[rbx+CTX_BUDGET]
    mov [rbp-768+72],rax
    mov rax,[rbx+CTX_DEADLINE]
    mov [rbp-768+80],rax
    mov rcx,[rbx+CTX_IMGDATA]
    mov rdx,[rbp-776]
    mov r8,[rbp-160]
    lea r9,[rbp-768]
    call r12
    mov r12,rax                ; rc decodeur
    mov rax,[rbp-768+72]
    mov [rbx+CTX_BUDGET],rax   ; budget partage relu dans tous les cas
    cmp r12,1
    je .decok
    mov eax,[rbp-768+64]
    and eax,255
    cmp eax,33
    je .err33
    cmp qword [rbx+CTX_BUDGET],0
    js .err33
    jmp .err7                  ; corrompu / trop gros / variante
.decok:
    mov eax,[rbp-768+8]
    mov [rbp-120],rax
    mov [rbp-360],rax
    mov eax,[rbp-768+12]
    mov [rbp-128],rax
    mov [rbp-368],rax
    mov eax,[rbp-768]
    mov [rbp-136],rax
    mov eax,[rbp-768+4]
    mov [rbp-144],rax
    cmp qword [rbp-120],0
    je .err7
    cmp qword [rbp-128],0
    je .err7
    cmp qword [rbp-136],0
    je .err7
    cmp qword [rbp-144],0
    je .err7
    ; charge pixels decodes : borne les images repetees distinctes
    ; (le decodeur ne charge le budget central que par bloc/chunk)
    mov rdx,[rbp-120]
    imul rdx,[rbp-128]
    add rdx,1024
    call SvgBudgetCharge
    test eax,eax
    jz .done
    call .fillwh
    call .bboxcalc
    test eax,eax
    jz .done                   ; hors canvas (w/h auto)
    call .premultiply
    call .contentrect
    call .levelcalc
    call .mipdown
    ; cache pose
    mov rax,[rbp-80]
    mov [rbx+CTX_IMGCACHEPTR],rax
    mov rax,[rbp-88]
    mov [rbx+CTX_IMGCACHELEN],rax
    mov rax,[rbp-120]
    mov [rbx+CTX_IMGCACHEW],rax
    mov rax,[rbp-128]
    mov [rbx+CTX_IMGCACHEH],rax
    mov rax,[rbp-152]
    mov [rbx+CTX_IMGCACHELEVEL],rax
    mov rax,[rbp-136]
    mov [rbx+CTX_IMGCACHESRCW],rax
    mov rax,[rbp-144]
    mov [rbx+CTX_IMGCACHESRCH],rax
    mov rax,[rbp-360]
    mov [rbx+CTX_IMGCACHEOW],rax
    mov rax,[rbp-368]
    mov [rbx+CTX_IMGCACHEOH],rax
    mov rax,[rbp-160]
    mov [rbx+CTX_IMGCACHETHUMB],rax
    mov rax,[rbp-840]
    mov [rbx+CTX_IMGCACHEFMT],rax
    mov qword [rbx+CTX_IMGCACHEOK],1
.fx:
    call .bboxcalc
    test eax,eax
    jz .done
    lea rcx,[rbp-640]
    call SvgFxInit
    lea rcx,[rbp-640]
    mov rax,[rbp-48]
    mov [rcx+FX_BBOX],rax
    mov rax,[rbp-56]
    mov [rcx+FX_BBOX+8],rax
    mov rax,[rbp-64]
    mov [rcx+FX_BBOX+16],rax
    mov rax,[rbp-72]
    mov [rcx+FX_BBOX+24],rax
    mov qword [rcx+FX_HASBBOX],1
    lea rcx,[rbp-640]
    call SvgBeginFx
    test eax,eax
    jnz .fxend
    call .composite
.fxend:
    lea rcx,[rbp-640]
    call SvgEndFx
    jmp .done
.limit:
    xor eax,eax
    mov edx,3
    call SvgSetErr
    jmp .done
.err33:
    xor eax,eax
    mov edx,33
    call SvgSetErr
    jmp .done
.err7:
    mov eax,4
    mov edx,7
    call SvgSetErr
.done:
    add rsp,1024
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; .fillwh : w/h absents depuis srcW/srcH (ratio si un seul absent)
.fillwh:
    cmp qword [rbp-344],0
    jne .fillh
    cmp qword [rbp-352],0
    jne .fillwonly
    mov rax,[rbp-136]
    cvtsi2sd xmm0,eax
    movsd [rbp-64],xmm0
    mov rax,[rbp-144]
    cvtsi2sd xmm0,eax
    movsd [rbp-72],xmm0
    ret
.fillwonly:
    movsd xmm0,[rbp-72]
    mov rax,[rbp-136]
    cvtsi2sd xmm1,eax
    mulsd xmm0,xmm1
    mov rax,[rbp-144]
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1
    movsd [rbp-64],xmm0
    ret
.fillh:
    cmp qword [rbp-352],0
    jne .filldone
    movsd xmm0,[rbp-64]
    mov rax,[rbp-144]
    cvtsi2sd xmm1,eax
    mulsd xmm0,xmm1
    mov rax,[rbp-136]
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1
    movsd [rbp-72],xmm0
.filldone:
    ret

; .contentrect : rect contenu selon preserveAspectRatio
.contentrect:
    push r12
    call SvgParsePAR           ; TMPD+32/40 align, TMPI mode
    cmp qword [rbx+CTX_TMPI],2
    je .crnone
    movsd xmm0,[rbp-64]
    mov rax,[rbp-136]
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1            ; w/srcW
    movsd xmm2,[rbp-72]
    mov rax,[rbp-144]
    cvtsi2sd xmm1,eax
    divsd xmm2,xmm1            ; h/srcH
    cmp qword [rbx+CTX_TMPI],1
    je .crslice
    minsd xmm0,xmm2
    jmp .crscale
.crslice:
    maxsd xmm0,xmm2
.crscale:
    mov rax,[rbp-136]
    cvtsi2sd xmm1,eax
    mulsd xmm1,xmm0
    movsd [rbp-936],xmm1       ; cw
    mov rax,[rbp-144]
    cvtsi2sd xmm1,eax
    mulsd xmm1,xmm0
    movsd [rbp-944],xmm1       ; ch
    movsd xmm1,[rbp-64]
    subsd xmm1,[rbp-936]
    mulsd xmm1,[rbx+CTX_TMPD+32]
    addsd xmm1,[rbp-48]
    movsd [rbp-920],xmm1       ; cx
    movsd xmm1,[rbp-72]
    subsd xmm1,[rbp-944]
    mulsd xmm1,[rbx+CTX_TMPD+40]
    addsd xmm1,[rbp-56]
    movsd [rbp-928],xmm1       ; cy
    pop r12
    ret
.crnone:
    mov rax,[rbp-48]
    mov [rbp-920],rax
    mov rax,[rbp-56]
    mov [rbp-928],rax
    mov rax,[rbp-64]
    mov [rbp-936],rax
    mov rax,[rbp-72]
    mov [rbp-944],rax
    pop r12
    ret

; .levelcalc : niveau mip depuis echelles device/px source
.levelcalc:
    mov qword [rbp-152],0
    cmp qword [rbp-336],0
    jne .lcdone
    movsd xmm0,[rbp-208]       ; a
    mulsd xmm0,xmm0
    movsd xmm1,[rbp-200]       ; b
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    mulsd xmm0,[rbp-936]       ; longueur device axe contenu x
    mov rax,[rbp-360]
    cvtsi2sd xmm1,eax
    divsd xmm0,xmm1            ; su
    movsd xmm2,[rbp-192]       ; c
    mulsd xmm2,xmm2
    movsd xmm1,[rbp-184]       ; d
    mulsd xmm1,xmm1
    addsd xmm2,xmm1
    sqrtsd xmm2,xmm2
    mulsd xmm2,[rbp-944]
    mov rax,[rbp-368]
    cvtsi2sd xmm1,eax
    divsd xmm2,xmm1            ; sv
    mulsd xmm0,xmm2
    sqrtsd xmm0,xmm0           ; s geometrique
.lcloop:
    cmp qword [rbp-152],12
    jae .lcdone
    movsd xmm1,[svg_d05]
    comisd xmm0,xmm1
    jae .lcdone                ; s>=0.5 (NaN : jb, borne par niveau)
    mov rax,[rbp-360]
    mov rcx,[rbp-152]
    shr rax,cl
    cmp rax,1
    ja .lcgo
    mov rax,[rbp-368]
    mov rcx,[rbp-152]
    shr rax,cl
    cmp rax,1
    jbe .lcdone
.lcgo:
    addsd xmm0,xmm0
    inc qword [rbp-152]
    jmp .lcloop
.lcdone:
    ret

; .bboxcalc : bbox device du rect (x,y,w,h) -> eax 1 non vide
.bboxcalc:
    mov rax,[svg_dinf]
    mov [rbp-776],rax          ; minx
    mov [rbp-784],rax          ; miny
    mov rax,[svg_dninf]
    mov [rbp-792],rax          ; maxx
    mov [rbp-800],rax          ; maxy
    xor r12d,r12d
.bbloop:
    cmp r12,4
    jae .bbdone
    movsd xmm0,[rbp-48]
    test r12,1
    jz .bbx
    addsd xmm0,[rbp-64]
.bbx:
    movsd xmm1,[rbp-56]
    test r12,2
    jz .bby
    addsd xmm1,[rbp-72]
.bby:
    ; px = a*x + c*y + e ; py = b*x + d*y + f
    movsd xmm2,xmm0
    mulsd xmm2,[rbp-208]
    movsd xmm3,xmm1
    mulsd xmm3,[rbp-192]
    addsd xmm2,xmm3
    addsd xmm2,[rbp-176]
    movsd xmm3,xmm0
    mulsd xmm3,[rbp-200]
    movsd xmm4,xmm1
    mulsd xmm4,[rbp-184]
    addsd xmm3,xmm4
    addsd xmm3,[rbp-168]
    comisd xmm2,xmm2
    jp .bbnext
    movsd xmm4,[rbp-776]
    minsd xmm4,xmm2
    movsd [rbp-776],xmm4
    movsd xmm4,[rbp-792]
    maxsd xmm4,xmm2
    movsd [rbp-792],xmm4
    comisd xmm3,xmm3
    jp .bbnext
    movsd xmm4,[rbp-784]
    minsd xmm4,xmm3
    movsd [rbp-784],xmm4
    movsd xmm4,[rbp-800]
    maxsd xmm4,xmm3
    movsd [rbp-800],xmm4
.bbnext:
    inc r12
    jmp .bbloop
.bbdone:
    movsd xmm0,[rbp-776]
    call SvgFloorInt
    test rax,rax
    jns .bbx0a
    xor eax,eax
.bbx0a:
    cmp rax,[rbx+CTX_OUTW]
    jbe .bbx0b
    mov rax,[rbx+CTX_OUTW]
.bbx0b:
    mov [rbp-304],rax
    movsd xmm0,[rbp-792]
    call SvgCeilInt
    test rax,rax
    jns .bbx1a
    xor eax,eax
.bbx1a:
    cmp rax,[rbx+CTX_OUTW]
    jbe .bbx1b
    mov rax,[rbx+CTX_OUTW]
.bbx1b:
    mov [rbp-320],rax
    movsd xmm0,[rbp-784]
    call SvgFloorInt
    test rax,rax
    jns .bby0a
    xor eax,eax
.bby0a:
    cmp rax,[rbx+CTX_OUTH]
    jbe .bby0b
    mov rax,[rbx+CTX_OUTH]
.bby0b:
    mov [rbp-312],rax
    movsd xmm0,[rbp-800]
    call SvgCeilInt
    test rax,rax
    jns .bby1a
    xor eax,eax
.bby1a:
    cmp rax,[rbx+CTX_OUTH]
    jbe .bby1b
    mov rax,[rbx+CTX_OUTH]
.bby1b:
    mov [rbp-328],rax
    mov rax,[rbp-320]
    cmp rax,[rbp-304]
    jbe .bbempty
    mov rax,[rbp-328]
    cmp rax,[rbp-312]
    jbe .bbempty
    mov eax,1
    ret
.bbempty:
    xor eax,eax
    ret

; .datadecode : base64 ou percent -> IMGDATA, rax longueur ou -1
.datadecode:
    push r12
    push r13
    push r14
    push r15
    mov r12,[rbp-96]           ; src
    mov r13,[rbp-104]          ; len
    mov r14,[rbx+CTX_IMGDATA]  ; dst
    xor r15d,r15d              ; out
    cmp qword [rbp-112],0
    je .percent
    xor ecx,ecx                ; i
    xor r8d,r8d                ; accumulateur bits
    xor r9d,r9d                ; bits valides
.b64loop:
    cmp rcx,r13
    jae .b64done
    movzx eax,byte [r12+rcx]
    inc rcx
    cmp eax,' '
    je .b64loop
    cmp eax,9
    je .b64loop
    cmp eax,10
    je .b64loop
    cmp eax,13
    je .b64loop
    cmp eax,'='
    je .b64pad
    cmp eax,'A'
    jb .b64digit
    cmp eax,'Z'
    ja .b64lower
    sub eax,'A'
    jmp .b64have
.b64lower:
    cmp eax,'a'
    jb .b64bad
    cmp eax,'z'
    ja .b64bad
    sub eax,71                 ; 'a'-26
    jmp .b64have
.b64digit:
    cmp eax,'0'
    jb .b64plus
    cmp eax,'9'
    ja .b64bad
    add eax,4                  ; '0'->52
    jmp .b64have
.b64plus:
    cmp eax,'+'
    je .b64p62
    cmp eax,'/'
    je .b64p63
    cmp eax,'-'                ; base64url tolere
    je .b64p62
    cmp eax,'_'
    je .b64p63
    jmp .b64bad
.b64p62:
    mov eax,62
    jmp .b64have
.b64p63:
    mov eax,63
.b64have:
    shl r8d,6
    or r8d,eax
    add r9d,6
    cmp r9d,8
    jb .b64loop
    sub r9d,8
    mov eax,r8d
    mov ecx,ecx                ; i preserve (ecx ecrase par shift)
    push rcx
    mov ecx,r9d
    shr eax,cl
    pop rcx
    cmp r15,SVG_IMG_DATA_CAP
    jae .b64bad
    mov [r14+r15],al
    inc r15
    jmp .b64loop
.b64pad:
    ; padding : seuls blancs/'=' ensuite toleres
.b64padloop:
    cmp rcx,r13
    jae .b64done
    movzx eax,byte [r12+rcx]
    inc rcx
    cmp eax,'='
    je .b64padloop
    cmp eax,' '
    je .b64padloop
    cmp eax,9
    je .b64padloop
    cmp eax,10
    je .b64padloop
    cmp eax,13
    je .b64padloop
    jmp .b64bad
.b64done:
    mov rax,r15
    jmp .ddout
.b64bad:
    mov rax,-1
    jmp .ddout
.percent:
    xor ecx,ecx
.pctloop:
    cmp rcx,r13
    jae .pctdone
    movzx eax,byte [r12+rcx]
    inc rcx
    cmp eax,'%'
    jne .pctstore
    lea rdx,[rcx+2]
    cmp rdx,r13
    ja .b64bad
    movzx eax,byte [r12+rcx]
    call .hexval
    cmp eax,-1
    je .b64bad
    shl eax,4
    mov r8d,eax
    movzx eax,byte [r12+rcx+1]
    call .hexval
    cmp eax,-1
    je .b64bad
    or eax,r8d
    add rcx,2
.pctstore:
    cmp r15,SVG_IMG_DATA_CAP
    jae .b64bad
    mov [r14+r15],al
    inc r15
    jmp .pctloop
.pctdone:
    mov rax,r15
.ddout:
    pop r15
    pop r14
    pop r13
    pop r12
    ret
.hexval:                       ; eax caractere -> eax 0..15 ou -1
    cmp eax,'0'
    jb .hexbad
    cmp eax,'9'
    ja .hexalpha
    sub eax,'0'
    ret
.hexalpha:
    or eax,32
    cmp eax,'a'
    jb .hexbad
    cmp eax,'f'
    ja .hexbad
    sub eax,87                 ; 'a'-10
    ret
.hexbad:
    mov eax,-1
    ret

; .premultiply : BGRA droit -> BGRA premultiplie en place
.premultiply:
    mov rcx,[rbx+CTX_IMGPIX]
    mov rdx,[rbp-120]
    imul rdx,[rbp-128]
    xor r8d,r8d
.pmloop:
    cmp r8,rdx
    jae .pmdone
    mov eax,[rcx+r8*4]
    mov r9d,eax
    shr r9d,24                 ; alpha
    cmp r9d,255
    je .pmnext
    test r9d,r9d
    jnz .pmchan
    mov dword [rcx+r8*4],0
    jmp .pmnext
.pmchan:
    mov qword [rbp-776],0
    xor r10d,r10d              ; resultat
    xor r11d,r11d              ; canal 0..2 (decalage 0/8/16)
.pmcloop:
    cmp r11d,3
    jae .pmstore
    mov eax,[rcx+r8*4]
    mov ecx,r11d
    shl ecx,3
    shr eax,cl
    and eax,255
    imul eax,r9d
    add eax,128
    mov r10d,eax
    shr r10d,8
    add eax,r10d
    shr eax,8                  ; (x*a)/255 arrondi
    mov ecx,r11d
    shl ecx,3
    shl eax,cl
    or [rbp-776],eax           ; accumulateur temporaire (init ci-dessous)
    inc r11d
    mov rcx,[rbx+CTX_IMGPIX]
    jmp .pmcloop
.pmstore:
    mov eax,[rbp-776]
    mov r10d,r9d
    shl r10d,24
    or eax,r10d
    mov rcx,[rbx+CTX_IMGPIX]
    mov [rcx+r8*4],eax
.pmnext:
    mov qword [rbp-776],0
    inc r8
    jmp .pmloop
.pmdone:
    ret

; .mipdown : niveau boites 2x2 premultipliees en place
.mipdown:
    push r12
    push r13
    push r14
    push r15
    mov r15,[rbp-152]          ; niveaux restants
.mdloop:
    test r15,r15
    jz .mddone
    mov r12,[rbp-120]          ; w
    mov r13,[rbp-128]          ; h
    lea rax,[r12+1]
    shr rax,1
    mov [rbp-776],rax          ; wd
    lea rax,[r13+1]
    shr rax,1
    mov [rbp-784],rax          ; hd
    xor r14d,r14d              ; y dest
.mdy:
    cmp r14,[rbp-784]
    jae .mdnext
    xor ecx,ecx                ; x dest
.mdx:
    cmp rcx,[rbp-776]
    jae .mdynext
    ; sources (2x,2y) (2x+1,2y) (2x,2y+1) (2x+1,2y+1) bornees
    lea r8,[rcx*2]
    lea r9,[r8+1]
    cmp r9,r12
    jb .mdx1ok
    mov r9,r8
.mdx1ok:
    lea r10,[r14*2]
    lea r11,[r10+1]
    cmp r11,r13
    jb .mdy1ok
    mov r11,r10
.mdy1ok:
    mov [rbp-792],rcx
    mov [rbp-800],r8
    mov [rbp-808],r9
    mov [rbp-816],r10
    mov [rbp-824],r11
    xor esi,esi                ; canal
    mov qword [rbp-832],0      ; resultat
.mdchan:
    cmp esi,4
    jae .mdstore
    xor eax,eax                ; somme
    mov rdx,[rbp-816]
    imul rdx,r12
    add rdx,[rbp-800]
    mov rdi,[rbx+CTX_IMGPIX]
    mov edx,[rdi+rdx*4]
    mov ecx,esi
    shl ecx,3
    shr edx,cl
    and edx,255
    add eax,edx
    mov rdx,[rbp-816]
    imul rdx,r12
    add rdx,[rbp-808]
    mov edx,[rdi+rdx*4]
    mov ecx,esi
    shl ecx,3
    shr edx,cl
    and edx,255
    add eax,edx
    mov rdx,[rbp-824]
    imul rdx,r12
    add rdx,[rbp-800]
    mov edx,[rdi+rdx*4]
    mov ecx,esi
    shl ecx,3
    shr edx,cl
    and edx,255
    add eax,edx
    mov rdx,[rbp-824]
    imul rdx,r12
    add rdx,[rbp-808]
    mov edx,[rdi+rdx*4]
    mov ecx,esi
    shl ecx,3
    shr edx,cl
    and edx,255
    add eax,edx
    add eax,2
    shr eax,2
    mov ecx,esi
    shl ecx,3
    shl eax,cl
    or [rbp-832],eax
    inc esi
    jmp .mdchan
.mdstore:
    mov rcx,[rbp-792]
    mov rax,r14
    imul rax,[rbp-776]
    add rax,rcx
    mov rdx,[rbp-832]
    mov rdi,[rbx+CTX_IMGPIX]
    mov [rdi+rax*4],edx
    inc rcx
    jmp .mdx
.mdynext:
    inc r14
    jmp .mdy
.mdnext:
    mov rax,[rbp-776]
    mov [rbp-120],rax
    mov rax,[rbp-784]
    mov [rbp-128],rax
    dec r15
    jmp .mdloop
.mddone:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; .composite : echantillonnage inverse + source-over dans ACCUM
.composite:
    push r12
    push r13
    push r14
    push r15
    sub rsp,8
    ; inverse : det = a*d-b*c
    movsd xmm0,[rbp-208]
    mulsd xmm0,[rbp-184]
    movsd xmm1,[rbp-200]
    mulsd xmm1,[rbp-192]
    subsd xmm0,xmm1            ; det
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    je .compdone               ; det 0 ou NaN (comisd egalite)
    movsd [rbp-776],xmm0
    ; iu_x = d/(det*cw) ; iu_y = -c/(det*cw)
    movsd xmm1,xmm0
    mulsd xmm1,[rbp-936]
    movsd xmm2,[rbp-184]
    divsd xmm2,xmm1
    movsd [rbp-256],xmm2
    xorpd xmm2,xmm2
    subsd xmm2,[rbp-192]
    divsd xmm2,xmm1
    movsd [rbp-264],xmm2
    ; iu_0 = ((-d*e+c*f)/det - cx)/cw
    movsd xmm2,[rbp-184]
    mulsd xmm2,[rbp-176]
    xorpd xmm3,xmm3
    subsd xmm3,xmm2
    movsd xmm2,[rbp-192]
    mulsd xmm2,[rbp-168]
    addsd xmm3,xmm2
    divsd xmm3,[rbp-776]
    subsd xmm3,[rbp-920]
    divsd xmm3,[rbp-936]
    movsd [rbp-272],xmm3
    ; iv_x = -b/(det*ch) ; iv_y = a/(det*ch)
    movsd xmm1,[rbp-776]
    mulsd xmm1,[rbp-944]
    xorpd xmm2,xmm2
    subsd xmm2,[rbp-200]
    divsd xmm2,xmm1
    movsd [rbp-280],xmm2
    movsd xmm2,[rbp-208]
    divsd xmm2,xmm1
    movsd [rbp-288],xmm2
    ; iv_0 = ((b*e-a*f)/det - cy)/ch
    movsd xmm3,[rbp-200]
    mulsd xmm3,[rbp-176]
    movsd xmm2,[rbp-208]
    mulsd xmm2,[rbp-168]
    subsd xmm3,xmm2
    divsd xmm3,[rbp-776]
    subsd xmm3,[rbp-928]
    divsd xmm3,[rbp-944]
    movsd [rbp-296],xmm3
    ; marges couverture
    movsd xmm0,[rbp-256]
    movsd xmm1,[svg_absmask]
    andpd xmm0,xmm1
    movsd xmm2,[rbp-264]
    andpd xmm2,xmm1
    addsd xmm0,xmm2
    mulsd xmm0,[svg_d05]
    movsd [rbp-784],xmm0       ; mu
    movsd xmm0,[rbp-280]
    andpd xmm0,xmm1
    movsd xmm2,[rbp-288]
    andpd xmm2,xmm1
    addsd xmm0,xmm2
    mulsd xmm0,[svg_d05]
    movsd [rbp-792],xmm0       ; mv
    ; budget composite
    mov rdx,[rbp-320]
    sub rdx,[rbp-304]
    mov rax,[rbp-328]
    sub rax,[rbp-312]
    imul rdx,rax
    lea rdx,[rdx*2+rdx]
    add rdx,1024
    call SvgBudgetCharge
    test eax,eax
    jz .compdone
    mov r12,[rbp-312]          ; py
.compy:
    cmp r12,[rbp-328]
    jae .compdone
    ; u/v au centre du premier pixel de la ligne
    mov rax,[rbp-304]
    cvtsi2sd xmm0,eax
    addsd xmm0,[svg_d05]
    mov rax,r12
    cvtsi2sd xmm1,eax
    addsd xmm1,[svg_d05]
    movsd xmm2,xmm0
    mulsd xmm2,[rbp-256]
    movsd xmm3,xmm1
    mulsd xmm3,[rbp-264]
    addsd xmm2,xmm3
    addsd xmm2,[rbp-272]
    movsd [rbp-800],xmm2       ; u courant
    movsd xmm2,xmm0
    mulsd xmm2,[rbp-280]
    movsd xmm3,xmm1
    mulsd xmm3,[rbp-288]
    addsd xmm2,xmm3
    addsd xmm2,[rbp-296]
    movsd [rbp-808],xmm2       ; v courant
    mov r13,[rbp-304]          ; px
.compx:
    cmp r13,[rbp-320]
    jae .compynext
    ; couverture rect contenu
    movsd xmm0,[rbp-800]
    movsd xmm1,[rbp-808]
    movsd xmm2,[rbp-784]
    comisd xmm0,xmm2
    jb .compedge
    movsd xmm2,[svg_d1]
    subsd xmm2,[rbp-784]
    comisd xmm2,xmm0
    jb .compedge
    movsd xmm2,[rbp-792]
    comisd xmm1,xmm2
    jb .compedge
    movsd xmm2,[svg_d1]
    subsd xmm2,[rbp-792]
    comisd xmm2,xmm1
    jb .compedge
    movsd xmm4,[svg_d1]        ; couverture 1
    jmp .compclip
.compedge:
    ; rejet rapide hors [-mu,1+mu]x[-mv,1+mv]
    xorpd xmm2,xmm2
    subsd xmm2,[rbp-784]
    comisd xmm0,xmm2
    jb .compxnext
    movsd xmm2,[svg_d1]
    addsd xmm2,[rbp-784]
    comisd xmm2,xmm0
    jb .compxnext
    xorpd xmm2,xmm2
    subsd xmm2,[rbp-792]
    comisd xmm1,xmm2
    jb .compxnext
    movsd xmm2,[svg_d1]
    addsd xmm2,[rbp-792]
    comisd xmm2,xmm1
    jb .compxnext
    ; 4x4 sous-echantillons dans le rect contenu
    xor r14d,r14d              ; compte
    xor r15d,r15d              ; sy 0..3
.compsy:
    cmp r15,4
    jae .compsdone
    xor ecx,ecx                ; sx 0..3
.compsx:
    cmp rcx,4
    jae .compsynext
    mov [rbp-816],rcx
    cvtsi2sd xmm2,ecx
    addsd xmm2,[svg_d05]
    mulsd xmm2,[svg_d025]
    subsd xmm2,[svg_d05]       ; dx -0.375..0.375
    cvtsi2sd xmm3,r15d
    addsd xmm3,[svg_d05]
    mulsd xmm3,[svg_d025]
    subsd xmm3,[svg_d05]       ; dy
    movsd xmm4,xmm2
    mulsd xmm4,[rbp-256]
    movsd xmm5,xmm3
    mulsd xmm5,[rbp-264]
    addsd xmm4,xmm5
    addsd xmm4,[rbp-800]       ; u sous-echantillon
    xorpd xmm5,xmm5
    comisd xmm4,xmm5
    jb .compsnext
    movsd xmm5,[svg_d1]
    comisd xmm5,xmm4
    jb .compsnext
    movsd xmm4,xmm2
    mulsd xmm4,[rbp-280]
    movsd xmm5,xmm3
    mulsd xmm5,[rbp-288]
    addsd xmm4,xmm5
    addsd xmm4,[rbp-808]       ; v sous-echantillon
    xorpd xmm5,xmm5
    comisd xmm4,xmm5
    jb .compsnext
    movsd xmm5,[svg_d1]
    comisd xmm5,xmm4
    jb .compsnext
    inc r14
.compsnext:
    mov rcx,[rbp-816]
    inc rcx
    jmp .compsx
.compsynext:
    inc r15
    jmp .compsy
.compsdone:
    test r14,r14
    jz .compxnext
    cvtsi2sd xmm4,r14d
    mov eax,16
    cvtsi2sd xmm5,eax
    divsd xmm4,xmm5            ; couverture
.compclip:
    cmp qword [rbx+CTX_CLIPDEPTH],0
    je .compfactor
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,r13
    mov rcx,[rbx+CTX_CLIPMASK]
    movzx eax,word [rcx+rax*2]
    popcnt eax,eax
    test eax,eax
    jz .compxnext
    cvtsi2sd xmm5,eax
    mov eax,16
    cvtsi2sd xmm6,eax
    divsd xmm5,xmm6
    mulsd xmm4,xmm5
.compfactor:
    mulsd xmm4,[rbp-952]       ; facteur = couverture*opacite
    movsd [rbp-816],xmm4
    ; echantillon
    cmp qword [rbp-336],0
    jne .compnearest
    ; bilineaire premultiplie : sx = u*decW-0.5
    movsd xmm0,[rbp-800]
    mov rax,[rbp-120]
    cvtsi2sd xmm1,eax
    mulsd xmm0,xmm1
    subsd xmm0,[svg_d05]
    movsd xmm2,[rbp-808]
    mov rax,[rbp-128]
    cvtsi2sd xmm1,eax
    mulsd xmm2,xmm1
    subsd xmm2,[svg_d05]
    movsd [rbp-824],xmm0
    movsd [rbp-832],xmm2
    call SvgFloorInt           ; xmm0 = sx -> rax x0
    mov [rbp-840],rax
    movsd xmm0,[rbp-832]
    call SvgFloorInt
    mov [rbp-848],rax          ; y0
    movsd xmm0,[rbp-824]
    mov rax,[rbp-840]
    cvtsi2sd xmm1,eax
    subsd xmm0,xmm1
    cvtsd2ss xmm0,xmm0
    movss [rbp-856],xmm0       ; fx float
    movsd xmm0,[rbp-832]
    mov rax,[rbp-848]
    cvtsi2sd xmm1,eax
    subsd xmm0,xmm1
    cvtsd2ss xmm0,xmm0
    movss [rbp-860],xmm0       ; fy float
    ; indices bornes x0,x1,y0,y1
    mov rax,[rbp-840]
    call .clampx
    mov [rbp-864],rax
    mov rax,[rbp-840]
    inc rax
    call .clampx
    mov [rbp-872],rax
    mov rax,[rbp-848]
    call .clampy
    mov [rbp-880],rax
    mov rax,[rbp-848]
    inc rax
    call .clampy
    mov [rbp-888],rax
    ; 4 taps -> canaux float premultiplies 0..255 en -912..-900 (B,G,R,A)
    xor r14d,r14d              ; canal
.compchan:
    cmp r14,4
    jae .compblend
    mov rax,[rbp-880]
    imul rax,[rbp-120]
    add rax,[rbp-864]
    mov rcx,[rbx+CTX_IMGPIX]
    mov eax,[rcx+rax*4]
    mov ecx,r14d
    shl ecx,3
    shr eax,cl
    and eax,255
    cvtsi2ss xmm0,eax          ; p00
    mov rax,[rbp-880]
    imul rax,[rbp-120]
    add rax,[rbp-872]
    mov rcx,[rbx+CTX_IMGPIX]
    mov eax,[rcx+rax*4]
    mov ecx,r14d
    shl ecx,3
    shr eax,cl
    and eax,255
    cvtsi2ss xmm1,eax          ; p10
    subss xmm1,xmm0
    mulss xmm1,[rbp-856]
    addss xmm0,xmm1            ; haut
    mov rax,[rbp-888]
    imul rax,[rbp-120]
    add rax,[rbp-864]
    mov rcx,[rbx+CTX_IMGPIX]
    mov eax,[rcx+rax*4]
    mov ecx,r14d
    shl ecx,3
    shr eax,cl
    and eax,255
    cvtsi2ss xmm2,eax          ; p01
    mov rax,[rbp-888]
    imul rax,[rbp-120]
    add rax,[rbp-872]
    mov rcx,[rbx+CTX_IMGPIX]
    mov eax,[rcx+rax*4]
    mov ecx,r14d
    shl ecx,3
    shr eax,cl
    and eax,255
    cvtsi2ss xmm3,eax          ; p11
    subss xmm3,xmm2
    mulss xmm3,[rbp-856]
    addss xmm2,xmm3            ; bas
    subss xmm2,xmm0
    mulss xmm2,[rbp-860]
    addss xmm0,xmm2
    lea rax,[rbp-912]
    movss [rax+r14*4],xmm0
    inc r14
    jmp .compchan
.compnearest:
    movsd xmm0,[rbp-800]
    mov rax,[rbp-120]
    cvtsi2sd xmm1,eax
    mulsd xmm0,xmm1
    call SvgFloorInt
    call .clampx
    mov [rbp-864],rax
    movsd xmm0,[rbp-808]
    mov rax,[rbp-128]
    cvtsi2sd xmm1,eax
    mulsd xmm0,xmm1
    call SvgFloorInt
    call .clampy
    imul rax,[rbp-120]
    add rax,[rbp-864]
    mov rcx,[rbx+CTX_IMGPIX]
    mov eax,[rcx+rax*4]
    xor r14d,r14d
.compnchan:
    cmp r14,4
    jae .compblend
    mov edx,eax
    mov ecx,r14d
    shl ecx,3
    shr edx,cl
    and edx,255
    cvtsi2ss xmm0,edx
    lea rdx,[rbp-912]
    movss [rdx+r14*4],xmm0
    inc r14
    jmp .compnchan
.compblend:
    ; facteur float, alpha source
    movsd xmm4,[rbp-816]
    cvtsd2ss xmm4,xmm4
    movss xmm5,[rbp-900]       ; A echantillon (canal 3 : -912+12)
    mulss xmm5,[svg_f255inv]
    mulss xmm5,xmm4            ; srcA
    xorps xmm6,xmm6
    comiss xmm6,xmm5
    jae .compxnext             ; srcA 0
    movss xmm6,[svg_f1]
    subss xmm6,xmm5            ; 1-srcA
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,r13
    shl rax,4
    add rax,[rbx+CTX_ACCUM]    ; pixel float R,G,B,A
    ; R = canal echantillon 2, G=1, B=0
    movss xmm0,[rbp-904]
    mulss xmm0,[svg_f255inv]
    mulss xmm0,xmm4
    movss xmm1,[rax]
    mulss xmm1,xmm6
    addss xmm0,xmm1
    movss [rax],xmm0
    movss xmm0,[rbp-908]
    mulss xmm0,[svg_f255inv]
    mulss xmm0,xmm4
    movss xmm1,[rax+4]
    mulss xmm1,xmm6
    addss xmm0,xmm1
    movss [rax+4],xmm0
    movss xmm0,[rbp-912]
    mulss xmm0,[svg_f255inv]
    mulss xmm0,xmm4
    movss xmm1,[rax+8]
    mulss xmm1,xmm6
    addss xmm0,xmm1
    movss [rax+8],xmm0
    movss xmm1,[rax+12]
    mulss xmm1,xmm6
    addss xmm1,xmm5
    movss [rax+12],xmm1
.compxnext:
    movsd xmm0,[rbp-800]
    addsd xmm0,[rbp-256]
    movsd [rbp-800],xmm0
    movsd xmm0,[rbp-808]
    addsd xmm0,[rbp-280]
    movsd [rbp-808],xmm0
    inc r13
    jmp .compx
.compynext:
    inc r12
    jmp .compy
.compdone:
    add rsp,8
    pop r15
    pop r14
    pop r13
    pop r12
    ret
.clampx:                       ; rax -> borne 0..decW-1
    test rax,rax
    jns .clampx1
    xor eax,eax
    ret
.clampx1:
    cmp rax,[rbp-120]
    jb .clampx2
    mov rax,[rbp-120]
    dec rax
.clampx2:
    ret
.clampy:
    test rax,rax
    jns .clampy1
    xor eax,eax
    ret
.clampy1:
    cmp rax,[rbp-128]
    jb .clampy2
    mov rax,[rbp-128]
    dec rax
.clampy2:
    ret

; SvgRenderSwitchChildren : premier enfant rendu seulement (les
; autres sont le repli), comme librsvg sans requiredFeatures.
SvgRenderSwitchChildren:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
.loop:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    call SvgFindNextTag
    test eax,eax
    jz .done
    mov rax,[rbx+CTX_POS]
    inc rax
    cmp rax,[rbx+CTX_LEN]
    jae .done
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    cmp eax,'/'
    je .endtag
    cmp eax,'!'
    je .special
    cmp eax,'?'
    je .special
    ; categorie sans consommer : ignorer defs/title/... et continuer
    mov r12,[rbx+CTX_POS]
    mov qword [rbx+CTX_CURSLOTS],0
    call SvgParseTag
    cmp eax,0
    jne .loop                  ; special/erreur (erreur posee si 2)
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    call SvgElemCategory
    cmp rax,4
    je .skipcontinue
    test rax,rax
    jz .skipcontinue
    mov [rbx+CTX_POS],r12
    call SvgRenderElement
    jmp .skiprest
.skipcontinue:
    mov [rbx+CTX_POS],r12
    call SvgRenderElement      ; categorie ignoree : saute le sous-arbre
    jmp .loop
.special:
    mov qword [rbx+CTX_CURSLOTS],0
    call SvgParseTag
    jmp .loop
.endtag:
    mov qword [rbx+CTX_CURSLOTS],0
    call SvgParseTag
    jmp .done
.skiprest:
    ; sauter jusqu'a la fermante du switch (profondeur 1)
    mov r12d,1
.skiploop:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    call SvgFindNextTag
    test eax,eax
    jz .done
    mov qword [rbx+CTX_CURSLOTS],0
    call SvgParseTag
    cmp eax,1
    je .skiploop
    cmp eax,2
    je .done
    cmp qword [rbx+CTX_ENDTAG],0
    jne .skipend
    cmp qword [rbx+CTX_SELFCLOSE],0
    jne .skiploop
    inc r12d
    cmp r12d,512
    ja .done
    jmp .skiploop
.skipend:
    dec r12d
    jnz .skiploop
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgRenderChildren : enfants jusqu'a la balise fermante (toute) ou EOF
; (EOF tolere : document tronque sans fermante rendu quand meme).
SvgRenderChildren:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
.loop:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    call SvgFindNextTag
    test eax,eax
    jz .done
    ; balise fermante ou speciale ?
    mov rax,[rbx+CTX_POS]
    inc rax
    cmp rax,[rbx+CTX_LEN]
    jae .done
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    cmp eax,'/'
    je .endtag
    cmp eax,'!'
    je .special
    cmp eax,'?'
    je .special
    call SvgRenderElement
    jmp .loop
.special:
    mov qword [rbx+CTX_CURSLOTS],0
    call SvgParseTag
    jmp .loop
.endtag:
    mov qword [rbx+CTX_CURSLOTS],0
    call SvgParseTag
.done:
    add rsp,16
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgRenderElement : POS sur '<' d'une balise ouvrante.
SvgRenderElement:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,512
    ; -48 categorie -160 fxerr -464..-208 contexte Fx (256 o) -56 pctw sauve -64 pcth -72 diag -80.. matrice VB
    ; budget total d'elements rendus (use imbriques exponentiels :
    ; g contenant 10 use du niveau suivant x10 niveaux, sans forme,
    ; ne rencontrait aucun plafond et bloquait le worker)
    inc qword [rbx+CTX_ELEMENTS]
    mov edx,1024                  ; budget par element rendu (use inclus)
    call SvgBudgetCharge
    test eax,eax
    jz .done
    cmp qword [rbx+CTX_ELEMENTS],100000
    ja .limit
    cmp qword [rbx+CTX_DEPTH],SVG_MAX_DEPTH
    jae .limit
    mov rax,[rbx+CTX_DEPTH]
    inc rax
    imul rax,SVG_SLOT_SIZE
    add rax,[rbx+CTX_SLOTS]
    mov [rbx+CTX_CURSLOTS],rax
    mov rcx,rax
    call SvgClearSlots
    call SvgParseTag
    cmp eax,0
    jne .done                  ; special/erreur (erreur deja posee)
    mov r12,[rbx+CTX_NAMEPTR]
    mov r13,[rbx+CTX_NAMELEN]
    mov r14,[rbx+CTX_SELFCLOSE]
    mov rcx,r12
    mov rdx,r13
    call SvgElemCategory
    mov [rbp-48],rax
    ; categories ignorees sans appliquer les attributs
    cmp rax,4
    je .skiponly
    test rax,rax
    jz .skiponly
    cmp rax,3
    jne .push
    cmp qword [rbx+CTX_USEFLAG],0
    je .skiponly
.push:
    call SvgPushState
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    ; CURSLOTS pointe deja les slots du nouvel etat (depth+1 avant push)
    call SvgApplySlots
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .popdone
    ; zero contexte Fx (EndFx sans effet si BeginFx non appele)
    lea rcx,[rbp-464]
    xor eax,eax
.fxzero:
    cmp rax,256
    jae .fxzerodone
    mov qword [rcx+rax],0
    add rax,8
    jmp .fxzero
.fxzerodone:
    mov qword [rbp-160],0
    call SvgStatePtr
    cmp qword [rax+ST_DISPLAY],0
    je .displaynone
    cmp qword [rbx+CTX_CLIPMODE],0
    je .dispatch
    ; dans un clipPath : clip/filter imbrique non supporte
    cmp qword [rax+ST_CLIPPTR],0
    jne .clipfxbad
    cmp qword [rax+ST_FILTERPTR],0
    je .dispatch
.clipfxbad:
    mov eax,4
    mov edx,6
    call SvgSetErr
    jmp .popdone
.dispatch:
    mov rax,[rbp-48]
    cmp rax,1
    je .container
    cmp rax,2
    je .nestedsbvg
    cmp rax,3
    je .symbol
    cmp rax,20
    je .use
    cmp rax,21
    je .text
    cmp rax,22
    je .image
    cmp rax,23
    je .style
    cmp rax,25
    je .switch
    ; formes 10..16
    cmp qword [rbx+CTX_CLIPMODE],0
    jne .shapeclip
    mov qword [rbx+CTX_BUILDONLY],1
    mov rax,[rbp-48]
    call SvgBuildShape
    mov qword [rbx+CTX_BUILDONLY],0
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .popdone
    call SvgShapeBBox
    lea rcx,[rbp-464]
    call SvgFxInit
    xor ecx,ecx
.shapebboxcopy:
    cmp rcx,4
    jae .shapebboxdone
    lea rax,[rbx+CTX_SHAPEBBOX]
    mov rax,[rax+rcx*8]
    lea rdx,[rbp-464]
    mov [rdx+FX_BBOX+rcx*8],rax
    inc rcx
    jmp .shapebboxcopy
.shapebboxdone:
    mov rax,[rbx+CTX_HASBBOX]
    lea rcx,[rbp-464]
    mov [rcx+FX_HASBBOX],rax
    lea rcx,[rbp-464]
    call SvgBeginFx
    test eax,eax
    jnz .shapefxerr
    call SvgPaintShape
.shapefxerr:
    lea rcx,[rbp-464]
    call SvgEndFx
    jmp .shapeskip
.shapeclip:
    mov rax,[rbp-48]
    call SvgBuildShape
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .popdone
.shapeskip:
    test r14,r14
    jnz .popdone
    mov qword [rbx+CTX_SKIPCHECK],1
    call SvgSkipSubtree
    mov qword [rbx+CTX_SKIPCHECK],0
    jmp .popdone
.container:
    cmp qword [rbx+CTX_CLIPMODE],0
    jne .containerclip
    lea rcx,[rbp-464]
    call SvgFxInit
    lea rcx,[rbp-464]
    call SvgBeginFx
    test eax,eax
    jnz .containerend
    test r14,r14
    jnz .containerend
    call SvgRenderChildren
.containerend:
    lea rcx,[rbp-464]
    call SvgEndFx
    jmp .popdone
.containerclip:
    test r14,r14
    jnz .popdone
    call SvgRenderChildren
    jmp .popdone
.nestedsbvg:
    ; x/y/width/height + viewBox eventuel
    mov rax,[rbx+CTX_PCTW]
    mov [rbp-56],rax
    mov rax,[rbx+CTX_PCTH]
    mov [rbp-64],rax
    mov rax,[rbx+CTX_DIAG]
    mov [rbp-72],rax
    mov eax,SL_X
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-128],xmm0       ; x
    mov eax,SL_Y
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-136],xmm0       ; y
    mov eax,SL_W
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-144],xmm0       ; w
    mov eax,SL_H
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-152],xmm0       ; h
    cmp qword [rbx+CTX_CLIPMODE],0
    jne .nestedvb
    lea rcx,[rbp-464]
    call SvgFxInit
    lea rcx,[rbp-464]
    mov rax,[rbp-128]
    mov [rcx+FX_BBOX],rax
    mov rax,[rbp-136]
    mov [rcx+FX_BBOX+8],rax
    mov rax,[rbp-144]
    mov [rcx+FX_BBOX+16],rax
    mov rax,[rbp-152]
    mov [rcx+FX_BBOX+24],rax
    xorpd xmm1,xmm1
    movsd xmm0,[rbp-144]
    comisd xmm1,xmm0
    jae .nestedbegin
    movsd xmm0,[rbp-152]
    comisd xmm1,xmm0
    jae .nestedbegin
    mov qword [rcx+FX_HASBBOX],1
.nestedbegin:
    lea rcx,[rbp-464]
    call SvgBeginFx
    mov [rbp-160],rax
.nestedvb:
    ; CURSLOTS restaure par BeginFx : repointer les slots de l'element
    mov rax,[rbx+CTX_DEPTH]
    imul rax,SVG_SLOT_SIZE
    add rax,[rbx+CTX_SLOTS]
    mov [rbx+CTX_CURSLOTS],rax
    cmp qword [rbp-160],0
    jne .nestedrestore
    call SvgParseViewBox
    test eax,eax
    jz .nestednovb
    call SvgParsePAR
    movsd xmm0,[rbp-144]
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jb .ntw
    movsd xmm0,[rbx+CTX_TMPD+16]
.ntw:
    movsd [rbp-144],xmm0
    movsd xmm1,[rbp-152]
    xorpd xmm2,xmm2
    comisd xmm2,xmm1
    jb .nth
    movsd xmm1,[rbx+CTX_TMPD+24]
.nth:
    movsd [rbp-152],xmm1
    movsd xmm0,[rbp-144]
    call SvgBuildVBMatrix      ; MTMP = VB
    ; sauver MTMP en -80..-128? -80..-120 (6 doubles), x/y en -128/-136
    xor ecx,ecx
.nsave:
    cmp rcx,6
    jae .nsaved
    lea rax,[rbx+CTX_MTMP]
    mov rax,[rax+rcx*8]
    lea rdx,[rbp-120]
    mov [rdx+rcx*8],rax
    inc rcx
    jmp .nsave
.nsaved:
    ; translate(x,y)
    lea rcx,[rbx+CTX_MTMP]
    call SvgMatIdentity
    movsd xmm0,[rbp-128]
    movsd [rbx+CTX_MTMP+32],xmm0
    movsd xmm0,[rbp-136]
    movsd [rbx+CTX_MTMP+40],xmm0
    call SvgComposeTmp
    xor ecx,ecx
.nrestore:
    cmp rcx,6
    jae .nrestored
    lea rax,[rbp-120]
    mov rax,[rax+rcx*8]
    lea rdx,[rbx+CTX_MTMP]
    mov [rdx+rcx*8],rax
    inc rcx
    jmp .nrestore
.nrestored:
    call SvgComposeTmp
    movsd xmm0,[rbx+CTX_TMPD+16]
    movsd [rbx+CTX_PCTW],xmm0
    movsd xmm0,[rbx+CTX_TMPD+24]
    movsd [rbx+CTX_PCTH],xmm0
    call SvgUpdateDiag
    jmp .nestedchildren
.nestednovb:
    lea rcx,[rbx+CTX_MTMP]
    call SvgMatIdentity
    movsd xmm0,[rbp-128]
    movsd [rbx+CTX_MTMP+32],xmm0
    movsd xmm0,[rbp-136]
    movsd [rbx+CTX_MTMP+40],xmm0
    call SvgComposeTmp
.nestedchildren:
    test r14,r14
    jnz .nestedrestore
    call SvgRenderChildren
.nestedrestore:
    lea rcx,[rbp-464]
    call SvgEndFx
    mov rax,[rbp-56]
    mov [rbx+CTX_PCTW],rax
    mov rax,[rbp-64]
    mov [rbx+CTX_PCTH],rax
    mov rax,[rbp-72]
    mov [rbx+CTX_DIAG],rax
    jmp .popdone
.symbol:
    cmp qword [rbx+CTX_CLIPMODE],0
    jne .symbolgo
    lea rcx,[rbp-464]
    call SvgFxInit
    lea rcx,[rbp-464]
    xor eax,eax
    mov [rcx+FX_BBOX],rax
    mov [rcx+FX_BBOX+8],rax
    mov rax,[rbx+CTX_USEW]
    mov [rcx+FX_BBOX+16],rax
    mov rax,[rbx+CTX_USEH]
    mov [rcx+FX_BBOX+24],rax
    xorpd xmm1,xmm1
    movsd xmm0,[rbx+CTX_USEW]
    comisd xmm1,xmm0
    jae .symbolbegin
    movsd xmm0,[rbx+CTX_USEH]
    comisd xmm1,xmm0
    jae .symbolbegin
    mov qword [rcx+FX_HASBBOX],1
.symbolbegin:
    lea rcx,[rbp-464]
    call SvgBeginFx
    mov [rbp-160],rax
    mov rax,[rbx+CTX_DEPTH]
    imul rax,SVG_SLOT_SIZE
    add rax,[rbx+CTX_SLOTS]
    mov [rbx+CTX_CURSLOTS],rax
.symbolgo:
    mov qword [rbx+CTX_USEFLAG],0
    mov rax,[rbx+CTX_PCTW]
    mov [rbp-56],rax
    mov rax,[rbx+CTX_PCTH]
    mov [rbp-64],rax
    mov rax,[rbx+CTX_DIAG]
    mov [rbp-72],rax
    call SvgParseViewBox
    test eax,eax
    jz .symbolchildren
    call SvgParsePAR
    movsd xmm0,[rbx+CTX_USEW]
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jb .stw
    movsd xmm0,[rbx+CTX_TMPD+16]
.stw:
    movsd xmm1,[rbx+CTX_USEH]
    xorpd xmm2,xmm2
    comisd xmm2,xmm1
    jb .sth
    movsd xmm1,[rbx+CTX_TMPD+24]
.sth:
    call SvgBuildVBMatrix
    call SvgComposeTmp
    movsd xmm0,[rbx+CTX_TMPD+16]
    movsd [rbx+CTX_PCTW],xmm0
    movsd xmm0,[rbx+CTX_TMPD+24]
    movsd [rbx+CTX_PCTH],xmm0
    call SvgUpdateDiag
.symbolchildren:
    cmp qword [rbp-160],0
    jne .symbolrestore
    test r14,r14
    jnz .symbolrestore
    call SvgRenderChildren
.symbolrestore:
    lea rcx,[rbp-464]
    call SvgEndFx
    mov rax,[rbp-56]
    mov [rbx+CTX_PCTW],rax
    mov rax,[rbp-64]
    mov [rbx+CTX_PCTH],rax
    mov rax,[rbp-72]
    mov [rbx+CTX_DIAG],rax
    jmp .popdone
.use:
    cmp qword [rbx+CTX_CLIPMODE],0
    jne .useclip
    mov eax,SL_X
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-128],xmm0
    mov eax,SL_Y
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-136],xmm0
    mov eax,SL_W
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-144],xmm0
    mov eax,SL_H
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-152],xmm0
    lea rcx,[rbp-464]
    call SvgFxInit
    lea rcx,[rbp-464]
    mov rax,[rbp-128]
    mov [rcx+FX_BBOX],rax
    mov rax,[rbp-136]
    mov [rcx+FX_BBOX+8],rax
    mov rax,[rbp-144]
    mov [rcx+FX_BBOX+16],rax
    mov rax,[rbp-152]
    mov [rcx+FX_BBOX+24],rax
    xorpd xmm1,xmm1
    movsd xmm0,[rbp-144]
    comisd xmm1,xmm0
    jae .usebegin
    movsd xmm0,[rbp-152]
    comisd xmm1,xmm0
    jae .usebegin
    mov qword [rcx+FX_HASBBOX],1
.usebegin:
    lea rcx,[rbp-464]
    call SvgBeginFx
    test eax,eax
    jnz .useend
    mov rax,[rbx+CTX_DEPTH]
    imul rax,SVG_SLOT_SIZE
    add rax,[rbx+CTX_SLOTS]
    mov [rbx+CTX_CURSLOTS],rax
    call SvgDoUse
.useend:
    lea rcx,[rbp-464]
    call SvgEndFx
    jmp .useskip
.useclip:
    call SvgDoUse
.useskip:
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .popdone
    test r14,r14
    jnz .popdone
    mov qword [rbx+CTX_SKIPCHECK],0
    call SvgSkipSubtree
    jmp .popdone
.text:
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_textpath]
    call SvgStrEqCI
    test eax,eax
    jnz .textpathbad
    test r14,r14
    jnz .popdone
    inc qword [rbx+CTX_SHAPES]
    cmp qword [rbx+CTX_SHAPES],10000
    ja .limit
    xor eax,eax
    mov [rbx+CTX_TEXTX],rax
    mov [rbx+CTX_TEXTY],rax
    mov [rbx+CTX_TEXTROT],rax
    mov qword [rbx+CTX_TEXTCHUNK],1
    call SvgTextPosition
    cmp qword [rbx+CTX_CLIPMODE],0
    jne .textclip
    lea rcx,[rbp-464]
    call SvgFxInit
    lea rcx,[rbp-464]
    call SvgBeginFx
    test eax,eax
    jnz .textend
    xor eax,eax
    call SvgRenderTextContent
.textend:
    lea rcx,[rbp-464]
    call SvgEndFx
    jmp .popdone
.textclip:
    xor eax,eax
    call SvgRenderTextContent
    jmp .popdone
.textpathbad:
    mov eax,4
    mov edx,4
    call SvgSetErr
    jmp .popdone
.image:
    call SvgRenderImage
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .popdone
    test r14,r14
    jnz .popdone
    mov qword [rbx+CTX_SKIPCHECK],0
    call SvgSkipSubtree        ; contenu de repli ignore
    jmp .popdone
.switch:
    cmp qword [rbx+CTX_CLIPMODE],0
    jne .switchclip
    lea rcx,[rbp-464]
    call SvgFxInit
    lea rcx,[rbp-464]
    call SvgBeginFx
    test eax,eax
    jnz .switchend
    test r14,r14
    jnz .switchend
    call SvgRenderSwitchChildren
.switchend:
    lea rcx,[rbp-464]
    call SvgEndFx
    jmp .popdone
.switchclip:
    test r14,r14
    jnz .popdone
    call SvgRenderSwitchChildren
    jmp .popdone
.style:
    test r14,r14
    jnz .popdone
    xor ecx,ecx
    mov rdx,[rbx+CTX_TAGPOS]
.csssheet84:
    cmp rcx,[rbx+CTX_CSSNSHEET84]
    jae .oldstyle84
    cmp rdx,[rbx+CTX_CSSSHEET84+rcx*8]
    je .styleempty
    inc rcx
    jmp .csssheet84
.oldstyle84:
    ; contenu non blanc avant '<' -> CSS non supporte
    mov rax,[rbx+CTX_POS]
.styleloop:
    cmp rax,[rbx+CTX_LEN]
    jae .popdone
    mov rcx,[rbx+CTX_BUF]
    movzx ecx,byte [rcx+rax]
    cmp ecx,'<'
    je .styleempty
    cmp ecx,' '
    je .stylenext
    cmp ecx,9
    je .stylenext
    cmp ecx,10
    je .stylenext
    cmp ecx,13
    je .stylenext
    mov eax,4
    mov edx,9
    call SvgSetErr
    jmp .popdone
.stylenext:
    inc rax
    jmp .styleloop
.styleempty:
    mov qword [rbx+CTX_SKIPCHECK],0
    call SvgSkipSubtree
    jmp .popdone
.displaynone:
    test r14,r14
    jnz .popdone
    mov qword [rbx+CTX_SKIPCHECK],0
    call SvgSkipSubtree
    jmp .popdone
.skiponly:
    test r14,r14
    jnz .done
    mov qword [rbx+CTX_SKIPCHECK],0
    call SvgSkipSubtree
    jmp .done
.limit:
    xor eax,eax
    mov edx,3
    call SvgSetErr
    jmp .done
.popdone:
    call SvgPopState
.done:
    add rsp,512
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgUpdateDiag : DIAG = sqrt((PCTW^2+PCTH^2)/2)
SvgUpdateDiag:
    movsd xmm0,[rbx+CTX_PCTW]
    mulsd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    mulsd xmm0,[svg_d05]
    sqrtsd xmm0,xmm0
    movsd [rbx+CTX_DIAG],xmm0
    ret

; SvgDoUse : element use courant (etat pousse, CURSLOTS = ses attributs)
SvgDoUse:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,128
    ; -48 cible tagpos -56 pos sauvee -64 usew -72 useh -80 useflag
    mov eax,SL_HREF
    call SvgSlotVal
    test rax,rax
    jz .done
    mov rcx,rax
    call SvgTrim               ; rdx deja longueur
    test rdx,rdx
    jz .done
    cmp byte [rcx],'#'
    jne .external
    inc rcx
    dec rdx
    jz .external
    mov r12,rcx                ; id ptr
    mov r13,rdx                ; id len
    ; chercher dans la table
    xor r14d,r14d
.findloop:
    cmp r14,[rbx+CTX_NIDS]
    jae .notfound
    mov rax,r14
    shl rax,5
    add rax,[rbx+CTX_IDS]
    cmp r13,[rax+8]
    jne .findnext
    xor ecx,ecx
.cmpbytes:
    cmp rcx,r13
    jae .found
    mov rdx,[rax]
    movzx edx,byte [rdx+rcx]
    cmp dl,[r12+rcx]
    jne .findnext
    inc rcx
    jmp .cmpbytes
.findnext:
    inc r14
    jmp .findloop
.found:
    mov rax,r14
    shl rax,5
    add rax,[rbx+CTX_IDS]
    mov rax,[rax+16]
    mov [rbp-48],rax
    ; cycle / profondeur
    cmp qword [rbx+CTX_USEDEPTH],16
    jae .external
    xor ecx,ecx
.cycleloop:
    cmp rcx,[rbx+CTX_USEDEPTH]
    jae .cycleok
    lea rax,[rbx+CTX_USESTACK]
    mov rax,[rax+rcx*8]
    cmp rax,[rbp-48]
    je .external
    inc rcx
    jmp .cycleloop
.cycleok:
    ; x/y/width/height (CURSLOTS encore ceux du use)
    mov eax,SL_X
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-88],xmm0
    mov eax,SL_Y
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-96],xmm0
    mov eax,SL_W
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTW]
    call SvgAttrLength
    movsd [rbp-104],xmm0
    mov eax,SL_H
    xorpd xmm0,xmm0
    movsd xmm1,[rbx+CTX_PCTH]
    call SvgAttrLength
    movsd [rbp-112],xmm0
    ; translate(x,y)
    lea rcx,[rbx+CTX_MTMP]
    call SvgMatIdentity
    movsd xmm0,[rbp-88]
    movsd [rbx+CTX_MTMP+32],xmm0
    movsd xmm0,[rbp-96]
    movsd [rbx+CTX_MTMP+40],xmm0
    call SvgComposeTmp
    ; sauver contexte, sauter a la cible
    mov rax,[rbx+CTX_POS]
    mov [rbp-56],rax
    mov rax,[rbx+CTX_USEW]
    mov [rbp-64],rax
    mov rax,[rbx+CTX_USEH]
    mov [rbp-72],rax
    mov rax,[rbx+CTX_USEFLAG]
    mov [rbp-80],rax
    movsd xmm0,[rbp-104]
    movsd [rbx+CTX_USEW],xmm0
    movsd xmm0,[rbp-112]
    movsd [rbx+CTX_USEH],xmm0
    mov qword [rbx+CTX_USEFLAG],1
    mov rax,[rbx+CTX_USEDEPTH]
    lea rcx,[rbx+CTX_USESTACK]
    mov rdx,[rbp-48]
    mov [rcx+rax*8],rdx
    inc qword [rbx+CTX_USEDEPTH]
    mov rax,[rbp-48]
    mov [rbx+CTX_POS],rax
    call SvgRenderElement
    dec qword [rbx+CTX_USEDEPTH]
    mov rax,[rbp-56]
    mov [rbx+CTX_POS],rax
    mov rax,[rbp-64]
    mov [rbx+CTX_USEW],rax
    mov rax,[rbp-72]
    mov [rbx+CTX_USEH],rax
    mov rax,[rbp-80]
    mov [rbx+CTX_USEFLAG],rax
    jmp .done
.external:
    mov eax,4
    mov edx,8
    call SvgSetErr
    jmp .done
.notfound:
    mov eax,4
    mov edx,8
    call SvgSetErr
.done:
    add rsp,128
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgCollectIds : balayage complet, id -> offset de balise (premier gagne)
SvgCollectIds:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,64
    mov rax,[rbx+CTX_POS]
    mov [rbp-48],rax
    mov qword [rbx+CTX_POS],0
    mov qword [rbx+CTX_NIDS],0
    mov qword [rbp-64],0        ; XML nesting level
    mov qword [rbp-72],0        ; inside direct root defs
.loop:
    mov edx,4096
    call SvgBudgetCharge
    test eax,eax
    jz .done
    call SvgFindNextTag
    test eax,eax
    jz .done
    mov rax,[rbx+CTX_POS]
    mov [rbp-56],rax           ; tagpos
    mov rax,SVG_MAX_DEPTH
    imul rax,SVG_SLOT_SIZE
    add rax,[rbx+CTX_SLOTS]
    mov [rbx+CTX_CURSLOTS],rax
    mov rcx,rax
    call SvgClearSlots
    ; erreurs de ce balayage ignorees (le rendu les reverra)
    mov qword [rbx+CTX_ERRFLAG],0
    call SvgParseTag
    mov qword [rbx+CTX_ERRFLAG],0
    cmp eax,0
    jne .loopcheck
    cmp qword [rbx+CTX_ENDTAG],0
    je .open84
    cmp qword [rbp-64],0
    je .done
    dec qword [rbp-64]
    cmp qword [rbp-64],2
    jae .loop
    mov qword [rbp-72],0
    cmp qword [rbp-64],0
    jne .loop
    jmp .done                   ; ignore markup beyond the SVG root
.open84:
    mov rax,[rbp-64]
    cmp qword [rbx+CTX_SELFCLOSE],0
    jne .id84
    inc qword [rbp-64]
    cmp rax,1
    je .direct84
    cmp rax,2
    jne .id84
    cmp qword [rbp-72],1
    jne .id84
    jmp .maybe84
.direct84:
    cmp qword [rbx+CTX_NAMELEN],4
    jne .maybe84
    mov rcx,[rbx+CTX_NAMEPTR]
    cmp dword [rcx],'defs'
    jne .id84
    mov rdx,[rbx+CTX_TAGPOS]
    add rdx,[rbx+CTX_BUF]
    inc rdx
    cmp rcx,rdx
    jne .id84
    mov qword [rbp-72],1
    jmp .id84
.maybe84:
    cmp qword [rbx+CTX_NAMELEN],5
    jne .id84
    mov rcx,[rbx+CTX_NAMEPTR]
    cmp dword [rcx],'styl'
    jne .id84
    cmp byte [rcx+4],'e'
    jne .id84
    call SvgCssCollectSheet84
    test eax,eax
    jnz .id84
    mov qword [rbx+CTX_CSSBAD84],9
    cmp qword [rbx+CTX_ERRDET],33
    jne .done
    mov qword [rbx+CTX_CSSBAD84],33
    jmp .done
.id84:
    cmp qword [rbx+CTX_NIDS],SVG_MAX_IDS
    jae .loop
    mov eax,SL_ID
    call SvgSlotVal
    test rax,rax
    jz .loop
    test rdx,rdx
    jz .loop
    cmp rdx,255
    ja .loop
    mov r12,rax
    mov r13,rdx
    ; doublon ?
    xor r14d,r14d
.duploop:
    cmp r14,[rbx+CTX_NIDS]
    jae .store
    mov rax,r14
    shl rax,5
    add rax,[rbx+CTX_IDS]
    cmp r13,[rax+8]
    jne .dupnext
    xor ecx,ecx
.dupcmp:
    cmp rcx,r13
    jae .loop                  ; doublon : premier gagne
    mov rdx,[rax]
    movzx edx,byte [rdx+rcx]
    cmp dl,[r12+rcx]
    jne .dupnext
    inc rcx
    jmp .dupcmp
.dupnext:
    inc r14
    jmp .duploop
.store:
    mov rax,[rbx+CTX_NIDS]
    shl rax,5
    add rax,[rbx+CTX_IDS]
    mov [rax],r12
    mov [rax+8],r13
    mov rcx,[rbp-56]
    mov [rax+16],rcx
    mov qword [rax+24],0
    inc qword [rbx+CTX_NIDS]
    jmp .loop
.loopcheck:
    cmp eax,2
    je .done                   ; parse impossible : arreter le balayage
    jmp .loop
.done:
    mov qword [rbx+CTX_ERRFLAG],0
    mov rax,[rbp-48]
    mov [rbx+CTX_POS],rax
    mov qword [rbx+CTX_CURSLOTS],0
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; SvgRegionAssign : rax=taille, rcx=offset champ ctx, r12=offset courant
; (main uniquement, r12 modifie volontairement)
SvgRegionAssign:
    add r12,63
    and r12,-64
    mov rdx,[rbx+CTX_WORK]
    add rdx,r12
    mov [rbx+rcx],rdx
    add r12,rax
    ret

; DecodeSvgNative(rcx=buf, rdx=len, r8d=thumbSize, r9=info) -> eax
; UTF-16 BOM route, the ordinary UTF-8 path is allocation/copy-free.
; Input, UTF-8 output and scratch are all bounded. Input is never changed.
DecodeSvgNative:
    test rcx,rcx
    jz DecodeSvgUtf8Native
    test r9,r9
    jz DecodeSvgUtf8Native
    cmp rdx,2
    jb DecodeSvgUtf8Native
    movzx eax,word [rcx]
    cmp ax,0xfeff
    je SvgUtf16Native84
    cmp ax,0xfffe
    jne DecodeSvgUtf8Native

SvgUtf16Native84:
    push rbp
    mov rbp,rsp
    sub rsp,112
    mov [rbp-8],r9
    mov [rbp-16],r8
    mov [rbp-24],rdx
    lea r10,[rcx+2]
    mov [rbp-32],r10
    lea r10,[rcx+rdx]
    mov [rbp-40],r10
    xor r8d,r8d
    cmp word [rcx],0xfffe
    sete r8b
    mov [rbp-48],r8
    mov qword [r9+0],0
    mov qword [r9+8],0
    mov dword [r9+40],1
    mov dword [r9+44],'S'
    mov qword [r9+56],0
    mov dword [r9+64],0
    mov dword [r9+88],0
    cmp rdx,SVG_MAX_FILE
    ja .large
    test dl,1
    jnz .encoding
    mov rcx,r9
    call BudgetInit
    mov rdx,[rbp-24]
    shl rdx,2
    call BudgetCharge
    test eax,eax
    jz .budget
    mov rcx,[rbp-32]
    mov rdx,[rbp-40]
    mov r8,[rbp-48]
    xor r9d,r9d
    call SvgUtf16Pass84
    test rax,rax
    js .encoding
    cmp rax,SVG_MAX_FILE
    ja .large
    test rax,rax
    jz .encoding
    mov [rbp-56],rax
    add rax,63
    and rax,-64
    mov [rbp-64],rax
    mov r10,[rbp-8]
    mov rcx,[r10+24]
    mov [rbp-72],rcx
    mov rdx,[r10+32]
    mov [rbp-80],rdx
    test rcx,rcx
    jz .small
    cmp rdx,rax
    jb .small
    mov r9,rcx
    mov rcx,[rbp-32]
    mov rdx,[rbp-40]
    mov r8,[rbp-48]
    call SvgUtf16Pass84
    cmp rax,[rbp-56]
    jne .encoding
    mov rcx,[rbp-72]
    mov rdx,[rbp-56]
    mov r8,[rbp-48]
    call SvgUtf16Decl84
    test eax,eax
    jz .encoding
    mov r9,[rbp-8]
    mov rcx,[rbp-72]
    mov rdx,[rbp-64]
    lea rax,[rcx+rdx]
    mov [r9+24],rax
    mov rax,[rbp-80]
    sub rax,rdx
    mov [r9+32],rax
    mov rdx,[rbp-56]
    mov r8,[rbp-16]
    call DecodeSvgUtf8Native
    mov r10,[rbp-8]
    mov rcx,[rbp-72]
    mov [r10+24],rcx
    mov rcx,[rbp-80]
    mov [r10+32],rcx
    mov rcx,[rbp-64]
    add [r10+56],rcx
    leave
    ret
.small:
    mov [r10+56],rax
    mov eax,3
    leave
    ret
.large:
    mov r9,[rbp-8]
    mov dword [r9+64],3
    xor eax,eax
    leave
    ret
.encoding:
    mov r9,[rbp-8]
    mov dword [r9+64],1
    mov dword [r9+88],4
    xor eax,eax
    leave
    ret
.budget:
    mov r9,[rbp-8]
    mov dword [r9+64],33
    xor eax,eax
    leave
    ret

; rcx=aligned or unaligned UTF-16 byte pointer, rdx=end exclusive,
; r8d=big endian, r9=output or NULL for exact count. BOM removed by caller.
; Reject XML 1.0-invalid control chars, orphan surrogates, FFFE/FFFF.
; Caller owns the stable input buffer across both passes.
SvgUtf16Pass84:
    push rbx
    push rsi
    xor ebx,ebx
.loop:
    cmp rcx,rdx
    jae .done
    movzx eax,word [rcx]
    add rcx,2
    test r8d,r8d
    jz .native
    xchg al,ah
.native:
    cmp eax,0x20
    jae .print
    cmp eax,9
    je .one
    cmp eax,10
    je .one
    cmp eax,13
    jne .invalid
.one:
    test r9,r9
    jz .onecount
    mov [r9+rbx],al
.onecount:
    inc ebx
    jmp .loop
.print:
    cmp eax,0x80
    jb .one
    cmp eax,0x800
    jb .two
    cmp eax,0xd800
    jb .three
    cmp eax,0xe000
    jae .highbmp
    cmp eax,0xdc00
    jae .invalid
    cmp rcx,rdx
    jae .invalid
    movzx r10d,word [rcx]
    add rcx,2
    test r8d,r8d
    jz .low
    ror r10w,8
.low:
    sub r10d,0xdc00
    cmp r10d,1023
    ja .invalid
    sub eax,0xd800
    shl eax,10
    lea eax,[rax+r10+0x10000]
    test r9,r9
    jz .fourcount
    mov esi,eax
    shr esi,18
    or esi,0xf0
    mov [r9+rbx],sil
    mov esi,eax
    shr esi,12
    and esi,63
    or esi,128
    mov [r9+rbx+1],sil
    mov esi,eax
    shr esi,6
    and esi,63
    or esi,128
    mov [r9+rbx+2],sil
    and eax,63
    or eax,128
    mov [r9+rbx+3],al
.fourcount:
    add ebx,4
    jmp .loop
.highbmp:
    cmp eax,0xfffe
    jae .invalid
.three:
    test r9,r9
    jz .threecount
    mov esi,eax
    shr esi,12
    or esi,0xe0
    mov [r9+rbx],sil
    mov esi,eax
    shr esi,6
    and esi,63
    or esi,128
    mov [r9+rbx+1],sil
    and eax,63
    or eax,128
    mov [r9+rbx+2],al
.threecount:
    add ebx,3
    jmp .loop
.two:
    test r9,r9
    jz .twocount
    mov esi,eax
    shr esi,6
    or esi,0xc0
    mov [r9+rbx],sil
    and eax,63
    or eax,128
    mov [r9+rbx+1],al
.twocount:
    add ebx,2
    jmp .loop
.invalid:
    mov rax,-1
    jmp .out
.done:
    mov eax,ebx
.out:
    pop rsi
    pop rbx
    ret

; Optional XML declaration on a BOM-marked UTF-16 document. Accept no
; encoding or an encoding that agrees with the BOM. No charset guessing.
; rcx=UTF-8 converted buffer, rdx=length, r8d=BE flag. Does not read
; usefully past the declaration; bounded first 512 bytes.
SvgUtf16Decl84:
    cmp rdx,6
    jb .ok
    cmp dword [rcx],'<?xm'
    jne .ok
    cmp byte [rcx+4],'l'
    jne .ok
    mov al,[rcx+5]
    cmp al,32
    je .decl
    cmp al,9
    je .decl
    cmp al,10
    je .decl
    cmp al,13
    jne .ok
.decl:
    cmp rdx,512
    jbe .bounded
    mov edx,512
.bounded:
    add rdx,rcx
    add rcx,5
    xor r9d,r9d         ; encoding seen?
.next:
    cmp rcx,rdx
    jae .bad
    mov al,[rcx]
    cmp al,32
    je .ws
    cmp al,9
    je .ws
    cmp al,10
    je .ws
    cmp al,13
    je .ws
    cmp al,'?'
    je .enddecl
    mov r10,rcx
.name:
    cmp rcx,rdx
    jae .bad
    mov al,[rcx]
    or al,32
    sub al,'a'
    cmp al,25
    ja .nameend
    inc rcx
    jmp .name
.nameend:
    cmp rcx,r10
    je .bad
    xor r11d,r11d
    mov rax,rcx
    sub rax,r10
    cmp rax,8
    jne .equal
    cmp dword [r10],'enco'
    jne .equal
    cmp dword [r10+4],'ding'
    jne .equal
    test r9d,r9d
    jnz .bad
    mov r11d,1
    mov r9d,1
.equal:
    cmp rcx,rdx
    jae .bad
    mov al,[rcx]
    inc rcx
    cmp al,'='
    je .quote
    cmp al,32
    je .equal
    cmp al,9
    je .equal
    cmp al,10
    je .equal
    cmp al,13
    je .equal
    jmp .bad
.quote:
    cmp rcx,rdx
    jae .bad
    mov al,[rcx]
    inc rcx
    cmp al,32
    je .quote
    cmp al,9
    je .quote
    cmp al,10
    je .quote
    cmp al,13
    je .quote
    cmp al,39
    je .value
    cmp al,34
    jne .bad
.value:
    mov r10,rcx
.seek:
    cmp rcx,rdx
    jae .bad
    cmp al,[rcx]
    je .valueend
    inc rcx
    jmp .seek
.valueend:
    inc rcx
    test r11d,r11d
    jz .next
    mov rax,rcx
    sub rax,r10
    dec rax
    cmp eax,6
    je .utf
    cmp eax,8
    jne .bad
    movzx r11d,word [r10+6]
    or r11d,0x2020
    test r8d,r8d
    jz .le
    cmp r11d,'be'
    jne .bad
    jmp .utf
.le:
    cmp r11d,'le'
    jne .bad
.utf:
    mov eax,[r10]
    or eax,0x00202020
    cmp eax,'utf-'
    jne .bad
    cmp word [r10+4],'16'
    jne .bad
    jmp .next
.ws:
    inc rcx
    jmp .next
.enddecl:
    inc rcx
    cmp rcx,rdx
    jae .bad
    cmp byte [rcx],'>'
    jne .bad
.ok:
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

DecodeSvgUtf8Native:
    test r9,r9
    jz .nullinfo
    test rcx,rcx
    jz .nullbuf
    push rbx
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    push rdi
    push rsi
    mov rbp,rsp
    sub rsp,5888               ; rsp%16==0 avant les calls, Fx racine en rbp-5632
    lea rbx,[rbp-5376]         ; ctx, root slots isolated from dash/text
    ; zero ctx
    xor eax,eax
.zeroloop:
    cmp rax,5376
    jae .zerodone
    mov qword [rbx+rax],0
    add rax,8
    jmp .zeroloop
.zerodone:
    mov [rbx+CTX_BUF],rcx
    mov [rbx+CTX_LEN],rdx
    mov [rbx+CTX_INFO],r9
    mov rax,[r9+72]               ; budget v32 partage par fichier
    test rax,rax
    jnz .budgethave
    mov rax,300000000
    mov [r9+72],rax
    rdtsc
    shl rdx,32
    or rax,rdx
    mov rdx,10000000000
    add rax,rdx
    mov [r9+80],rax
    mov rax,[r9+72]
    mov rdx,[rbx+CTX_LEN]
.budgethave:
    mov [rbx+CTX_BUDGET],rax
    mov qword [rbx+CTX_RASTERCOMP],1
    mov qword [rbx+CTX_RASTERZERO],1
    mov rax,[r9+80]
    mov [rbx+CTX_DEADLINE],rax
    ; thumb borne
    movsxd rax,r8d
    cmp rax,0
    jg .thumb1
    mov eax,256
.thumb1:
    cmp rax,1024
    jle .thumb2
    mov eax,1024
.thumb2:
    mov [rbx+CTX_THUMB],rax
    ; info par defaut
    mov rax,r9
    mov dword [rax],0
    mov dword [rax+4],0
    mov dword [rax+8],0
    mov dword [rax+12],0
    mov dword [rax+40],1
    mov dword [rax+44],'S'
    mov qword [rax+56],0
    mov dword [rax+64],0
    mov dword [rax+88],0
    cmp qword [rbx+CTX_LEN],SVG_MAX_FILE
    ja .toolarge
    cmp qword [rbx+CTX_LEN],5
    jb .noroot
    ; BOM UTF-8
    mov rcx,[rbx+CTX_BUF]
    cmp byte [rcx],0xEF
    jne .rootscan
    cmp byte [rcx+1],0xBB
    jne .rootscan
    cmp byte [rcx+2],0xBF
    jne .rootscan
    mov qword [rbx+CTX_POS],3
.rootscan:
    call SvgFindNextTag
    test eax,eax
    jz .noroot
    mov rax,[rbx+CTX_POS]
    inc rax
    cmp rax,[rbx+CTX_LEN]
    jae .noroot
    mov rcx,[rbx+CTX_BUF]
    movzx eax,byte [rcx+rax]
    cmp eax,'!'
    je .rootspecial
    cmp eax,'?'
    je .rootspecial
    cmp eax,'/'
    je .noroot
    lea rax,[rbx+CTX_ROOTSLOTS]
    mov [rbx+CTX_CURSLOTS],rax
    mov rcx,rax
    call SvgClearSlots
    call SvgParseTag
    cmp eax,0
    jne .parsefail
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    lea r8,[svg_s_svg]
    call SvgStrEqCI
    test eax,eax
    jz .otherroot
    mov ecx,[rbx+CTX_ROOTNSBAD84]
    test ecx,ecx
    jnz .rootdiag
    mov rax,[rbx+CTX_SELFCLOSE]
    mov [rbx+CTX_TMPI+72],rax  ; racine auto-fermante
    jmp .dims
.rootspecial:
    ; HTML permits omitted html/head/body tags. A literal HTML doctype
    ; wins even if a nested SVG is the first actual element.
    mov rax,[rbx+CTX_POS]
    mov rcx,[rbx+CTX_BUF]
    lea rcx,[rcx+rax]
    mov rdx,[rbx+CTX_LEN]
    sub rdx,rax
    cmp rdx,14
    jb .skipprolog84
    cmp word [rcx],'<!'
    jne .skipprolog84
    mov eax,[rcx+2]
    or eax,0x20202020
    cmp eax,'doct'
    jne .skipprolog84
    mov eax,[rcx+5]
    or eax,0x20202020
    cmp eax,'type'
    jne .skipprolog84
    lea rdx,[rcx+rdx]
    add rcx,9
    mov r8,rcx
    call SvgCssWhitespace84
    cmp rcx,r8
    je .skipprolog84
    lea rax,[rcx+4]
    cmp rax,rdx
    jae .skipprolog84
    mov eax,[rcx]
    or eax,0x20202020
    cmp eax,'html'
    jne .skipprolog84
    mov al,[rcx+4]
    cmp al,'>'
    je .html84
    cmp al,'['
    je .html84
    cmp al,32
    je .html84
    cmp al,9
    je .html84
    cmp al,10
    je .html84
    cmp al,13
    je .html84
.skipprolog84:
    mov qword [rbx+CTX_CURSLOTS],0
    call SvgParseTag
    cmp eax,2
    je .parsefail
    jmp .rootscan
.dims:
    lea rax,[rbx+CTX_ROOTSLOTS]
    mov [rbx+CTX_CURSLOTS],rax
    call SvgParseViewBox
    mov [rbx+CTX_HASVB],rax
    test eax,eax
    jz .novbstore
    mov rax,[rbx+CTX_TMPD]
    mov [rbx+72],rax           ; vbX
    mov rax,[rbx+CTX_TMPD+8]
    mov [rbx+80],rax           ; vbY
    mov rax,[rbx+CTX_TMPD+16]
    mov [rbx+88],rax           ; vbW
    mov rax,[rbx+CTX_TMPD+24]
    mov [rbx+96],rax           ; vbH
.novbstore:
    ; width/height : defaut -1, % donne 0 (reference 0) = absent
    mov eax,SL_W
    movsd xmm0,[svg_d1]
    xorpd xmm1,xmm1
    subsd xmm1,xmm0            ; -1
    movsd xmm0,xmm1
    xorpd xmm1,xmm1
    call SvgAttrLength
    movsd [rbx+CTX_TMPD+64],xmm0   ; w brut
    mov eax,SL_H
    movsd xmm0,[svg_d1]
    xorpd xmm1,xmm1
    subsd xmm1,xmm0
    movsd xmm0,xmm1
    xorpd xmm1,xmm1
    call SvgAttrLength
    movsd [rbx+CTX_TMPD+72],xmm0   ; h brut
    xorpd xmm2,xmm2
    movsd xmm0,[rbx+CTX_TMPD+64]
    comisd xmm2,xmm0
    jae .wabsent
    movsd xmm0,[rbx+CTX_TMPD+72]
    comisd xmm2,xmm0
    jae .habsent
    movsd xmm0,[rbx+CTX_TMPD+64]
    movsd [rbx+CTX_VPW],xmm0
    movsd xmm0,[rbx+CTX_TMPD+72]
    movsd [rbx+CTX_VPH],xmm0
    jmp .dimcheck
.wabsent:
    movsd xmm0,[rbx+CTX_TMPD+72]
    comisd xmm2,xmm0
    jae .bothabsent
    movsd [rbx+CTX_VPH],xmm0
    cmp qword [rbx+CTX_HASVB],0
    je .wdefault
    mulsd xmm0,[rbx+88]
    divsd xmm0,[rbx+96]
    movsd [rbx+CTX_VPW],xmm0
    jmp .dimcheck
.wdefault:
    addsd xmm0,xmm0
    movsd [rbx+CTX_VPW],xmm0
    jmp .dimcheck
.habsent:
    movsd xmm0,[rbx+CTX_TMPD+64]
    movsd [rbx+CTX_VPW],xmm0
    cmp qword [rbx+CTX_HASVB],0
    je .hdefault
    mulsd xmm0,[rbx+96]
    divsd xmm0,[rbx+88]
    movsd [rbx+CTX_VPH],xmm0
    jmp .dimcheck
.hdefault:
    mulsd xmm0,[svg_d05]
    movsd [rbx+CTX_VPH],xmm0
    jmp .dimcheck
.bothabsent:
    cmp qword [rbx+CTX_HASVB],0
    je .default300
    movsd xmm0,[rbx+88]
    movsd [rbx+CTX_VPW],xmm0
    movsd xmm0,[rbx+96]
    movsd [rbx+CTX_VPH],xmm0
    jmp .dimcheck
.default300:
    movsd xmm0,[svg_d300]
    movsd [rbx+CTX_VPW],xmm0
    movsd xmm0,[svg_d150]
    movsd [rbx+CTX_VPH],xmm0
.dimcheck:
    xorpd xmm1,xmm1
    movsd xmm0,[rbx+CTX_VPW]
    comisd xmm1,xmm0
    jae .baddims
    movsd xmm0,[rbx+CTX_VPH]
    comisd xmm1,xmm0
    jae .baddims
    mov eax,1000000
    cvtsi2sd xmm1,eax
    movsd xmm0,[rbx+CTX_VPW]
    comisd xmm1,xmm0
    jb .baddims
    movsd xmm0,[rbx+CTX_VPH]
    comisd xmm1,xmm0
    jb .baddims
    ; src = arrondi, borne 1..16384
    movsd xmm0,[rbx+CTX_VPW]
    addsd xmm0,[svg_d05]
    call SvgFloorInt
    cmp rax,1
    jge .srcw1
    mov eax,1
.srcw1:
    cmp rax,16384
    jle .srcw2
    mov eax,16384
.srcw2:
    mov r12,rax
    movsd xmm0,[rbx+CTX_VPH]
    addsd xmm0,[svg_d05]
    call SvgFloorInt
    cmp rax,1
    jge .srch1
    mov eax,1
.srch1:
    cmp rax,16384
    jle .srch2
    mov eax,16384
.srch2:
    mov r13,rax
    ; sortie fit boite
    movsd xmm0,[rbx+CTX_VPW]
    comisd xmm0,[rbx+CTX_VPH]
    jb .tall
    mov rax,[rbx+CTX_THUMB]
    mov [rbx+CTX_OUTW],rax
    cvtsi2sd xmm0,eax
    mulsd xmm0,[rbx+CTX_VPH]
    divsd xmm0,[rbx+CTX_VPW]
    addsd xmm0,[svg_d05]
    call SvgFloorInt
    jmp .outclamp_h
.tall:
    mov rax,[rbx+CTX_THUMB]
    mov [rbx+CTX_OUTH],rax
    cvtsi2sd xmm0,eax
    mulsd xmm0,[rbx+CTX_VPW]
    divsd xmm0,[rbx+CTX_VPH]
    addsd xmm0,[svg_d05]
    call SvgFloorInt
    cmp rax,1
    jge .outw1
    mov eax,1
.outw1:
    cmp rax,[rbx+CTX_THUMB]
    jle .outw2
    mov rax,[rbx+CTX_THUMB]
.outw2:
    mov [rbx+CTX_OUTW],rax
    jmp .infoset
.outclamp_h:
    cmp rax,1
    jge .outh1
    mov eax,1
.outh1:
    cmp rax,[rbx+CTX_THUMB]
    jle .outh2
    mov rax,[rbx+CTX_THUMB]
.outh2:
    mov [rbx+CTX_OUTH],rax
.infoset:
    mov rax,[rbx+CTX_INFO]
    mov [rax],r12d
    mov [rax+4],r13d
    mov rcx,[rbx+CTX_OUTW]
    mov [rax+8],ecx
    mov rcx,[rbx+CTX_OUTH]
    mov [rax+12],ecx
    ; work : calcul des regions (pointeurs poses, dereferences apres
    ; verification des capacites seulement)
    mov rax,[rbx+CTX_INFO]
    mov rcx,[rax+24]
    mov [rbx+CTX_WORK],rcx
    xor r12d,r12d              ; offset courant
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    shl rax,4
    mov ecx,CTX_ACCUM
    call SvgRegionAssign
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    mov ecx,CTX_COVER
    call SvgRegionAssign
    mov eax,SVG_MAX_PTS*16
    mov ecx,CTX_PTS
    call SvgRegionAssign
    mov eax,SVG_MAX_PTS2*16
    mov ecx,CTX_PTS2
    call SvgRegionAssign
    mov eax,SVG_MAX_SUB*16
    mov ecx,CTX_SUB
    call SvgRegionAssign
    mov eax,SVG_MAX_SUB2*16
    mov ecx,CTX_SUB2
    call SvgRegionAssign
    mov eax,SVG_MAX_PTS2*32
    mov ecx,CTX_INTER
    call SvgRegionAssign
    mov eax,64*SVG_STATE_SIZE
    mov ecx,CTX_STATE
    call SvgRegionAssign
    mov eax,64*SVG_SLOT_SIZE
    mov ecx,CTX_SLOTS
    call SvgRegionAssign
    mov eax,SVG_MAX_IDS*32
    mov ecx,CTX_IDS
    call SvgRegionAssign
    mov eax,128*32
    mov ecx,CTX_CSSTAB84
    call SvgRegionAssign
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    shl rax,1
    mov ecx,CTX_SAMPLES
    call SvgRegionAssign
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    shl rax,1
    mov ecx,CTX_CLIPMASK
    call SvgRegionAssign
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    shl rax,1
    mov ecx,CTX_CLIPTEMP
    call SvgRegionAssign
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    shl rax,4
    mov ecx,CTX_ISO
    call SvgRegionAssign
    mov eax,SVG_SLOT_SIZE
    mov ecx,CTX_DEFSOTS
    call SvgRegionAssign
    mov eax,256*40
    mov ecx,CTX_STOPS
    call SvgRegionAssign
    mov eax,8*112
    mov ecx,CTX_CLIPSTACK
    call SvgRegionAssign
    mov eax,1024*16
    mov ecx,CTX_BLURTMP
    call SvgRegionAssign
    mov eax,SVG_MAX_PTS*16+SVG_MAX_SUB*16
    mov ecx,CTX_GEOMSAVE
    call SvgRegionAssign
    ; regions image seulement si "image" apparait (CI) dans le fichier :
    ; workNeeded inchange pour les SVG sans image (menu/Trixie), +40 Mio
    ; sinon (data 6 + pixels 16 + decodeur 18), grow unique par thread.
    ; Faux positif (texte/base64) = buffer plus grand, sans effet rendu.
    mov qword [rbx+CTX_IMGPRESENT],0
    mov rcx,[rbx+CTX_BUF]
    xor edx,edx
.imgscan:
    lea rax,[rdx+5]
    cmp rax,[rbx+CTX_LEN]
    ja .imgscandone
    movzx eax,byte [rcx+rdx]
    or eax,32
    cmp eax,'i'
    jne .imgscannext
    movzx eax,byte [rcx+rdx+1]
    or eax,32
    cmp eax,'m'
    jne .imgscannext
    movzx eax,byte [rcx+rdx+2]
    or eax,32
    cmp eax,'a'
    jne .imgscannext
    movzx eax,byte [rcx+rdx+3]
    or eax,32
    cmp eax,'g'
    jne .imgscannext
    movzx eax,byte [rcx+rdx+4]
    or eax,32
    cmp eax,'e'
    jne .imgscannext
    mov qword [rbx+CTX_IMGPRESENT],1
    jmp .imgscandone
.imgscannext:
    inc rdx
    jmp .imgscan
.imgscandone:
    cmp qword [rbx+CTX_IMGPRESENT],0
    je .noimgregions
    mov eax,SVG_IMG_DATA_CAP
    mov ecx,CTX_IMGDATA
    call SvgRegionAssign
    mov eax,SVG_IMG_PIX_CAP
    mov ecx,CTX_IMGPIX
    call SvgRegionAssign
    mov eax,SVG_IMG_WORK_CAP
    mov ecx,CTX_IMGWORK
    call SvgRegionAssign
.noimgregions:
    add r12,63
    and r12,-64
    mov rax,[rbx+CTX_INFO]
    mov [rax+56],r12           ; workNeeded
    ; capacite sortie d'abord (retour 2), puis work (retour 3)
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    shl rax,2
    mov rcx,[rbx+CTX_INFO]
    cmp qword [rcx+16],0
    je .outsmall
    cmp rax,[rcx+48]
    ja .outsmall
    cmp qword [rbx+CTX_WORK],0
    je .worksmall
    cmp r12,[rcx+32]
    ja .worksmall
    ; zero accumulateur
    mov rax,[rbx+CTX_OUTW]
    imul rax,[rbx+CTX_OUTH]
    shl rax,4
    mov rcx,[rbx+CTX_ACCUM]
    xor edx,edx
.zloop:
    cmp rdx,rax
    jae .zdone
    mov qword [rcx+rdx],0
    add rdx,8
    jmp .zloop
.zdone:
    ; etat 0 par defaut
    mov qword [rbx+CTX_DEPTH],0
    mov rcx,[rbx+CTX_STATE]
    xor eax,eax
.stzero:
    cmp rax,SVG_STATE_SIZE
    jae .stzerodone
    mov qword [rcx+rax],0
    add rax,8
    jmp .stzero
.stzerodone:
    mov rax,[svg_d1]
    mov rcx,[rbx+CTX_STATE]
    mov [rcx+ST_FILL+24],rax
    mov qword [rcx+ST_FILLK],1
    mov [rcx+ST_STROKE+24],rax
    mov [rcx+ST_FOP],rax
    mov [rcx+ST_SOP],rax
    mov [rcx+ST_OP],rax
    mov [rcx+ST_SW],rax
    mov [rcx+ST_COLOR+24],rax
    mov eax,4
    cvtsi2sd xmm0,eax
    movsd [rcx+ST_MITER],xmm0
    mov qword [rcx+ST_VIS],1
    mov qword [rcx+ST_DISPLAY],1
    mov qword [rcx+ST_FILLFB],3
    mov qword [rcx+ST_STROKEFB],3
    mov rax,[svg_d16]
    mov [rcx+ST_FONTSIZE],rax
    ; references % et diagonale
    cmp qword [rbx+CTX_HASVB],0
    je .pctvp
    movsd xmm0,[rbx+88]
    movsd [rbx+CTX_PCTW],xmm0
    movsd xmm0,[rbx+96]
    movsd [rbx+CTX_PCTH],xmm0
    jmp .diag
.pctvp:
    movsd xmm0,[rbx+CTX_VPW]
    movsd [rbx+CTX_PCTW],xmm0
    movsd xmm0,[rbx+CTX_VPH]
    movsd [rbx+CTX_PCTH],xmm0
.diag:
    call SvgUpdateDiag
    ; matrice viewport
    lea rax,[rbx+CTX_ROOTSLOTS]
    mov [rbx+CTX_CURSLOTS],rax
    cmp qword [rbx+CTX_HASVB],0
    je .matvp
    ; restaurer TMPD viewBox (peut avoir ete ecrase par AttrLength? non,
    ; mais par securite depuis 72..96)
    mov rax,[rbx+72]
    mov [rbx+CTX_TMPD],rax
    mov rax,[rbx+80]
    mov [rbx+CTX_TMPD+8],rax
    mov rax,[rbx+88]
    mov [rbx+CTX_TMPD+16],rax
    mov rax,[rbx+96]
    mov [rbx+CTX_TMPD+24],rax
    call SvgParsePAR
    mov rax,[rbx+CTX_OUTW]
    cvtsi2sd xmm0,eax
    mov rax,[rbx+CTX_OUTH]
    cvtsi2sd xmm1,eax
    call SvgBuildVBMatrix
    mov rcx,[rbx+CTX_STATE]
    xor edx,edx
.matcopy:
    cmp rdx,6
    jae .matdone
    lea rax,[rbx+CTX_MTMP]
    mov rax,[rax+rdx*8]
    mov [rcx+rdx*8],rax
    inc rdx
    jmp .matcopy
.matvp:
    mov rcx,[rbx+CTX_STATE]
    mov rax,[rbx+CTX_OUTW]
    cvtsi2sd xmm0,eax
    divsd xmm0,[rbx+CTX_VPW]
    movsd [rcx],xmm0
    mov rax,[rbx+CTX_OUTH]
    cvtsi2sd xmm0,eax
    divsd xmm0,[rbx+CTX_VPH]
    movsd [rcx+24],xmm0
.matdone:
    call SvgCollectIds
    cmp qword [rbx+CTX_BUDGET],0
    jns .collectok
    xor eax,eax
    mov edx,33
    call SvgSetErr
    jmp .rendererr
.collectok:
    cmp qword [rbx+CTX_CSSBAD84],0
    je .cssready84
    mov eax,4
    mov edx,[rbx+CTX_CSSBAD84]
    cmp edx,33
    jne .csssetbad84
    xor eax,eax
.csssetbad84:
    call SvgSetErr
    jmp .rendererr
.cssready84:
    lea rax,[rbx+CTX_ROOTSLOTS]
    mov [rbx+CTX_CURSLOTS],rax
    cmp qword [rbx+CTX_CSSNDECL84],0
    je .applyroot84
    mov qword [rbx+CTX_CSSREADY84],1
    call SvgCssApply84
    test eax,eax
    jz .rendererr
.applyroot84:
    call SvgApplySlots
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .rendererr
    mov rcx,[rbx+CTX_STATE]
    cmp qword [rcx+ST_DISPLAY],0
    je .convert
    cmp qword [rbx+CTX_TMPI+72],0
    jne .convert
    lea rcx,[rbp-5632]
    call SvgFxInit
    lea rcx,[rbp-5632]
    xor eax,eax
    mov [rcx+FX_BBOX],rax
    mov [rcx+FX_BBOX+8],rax
    mov rax,[rbx+CTX_VPW]
    mov [rcx+FX_BBOX+16],rax
    mov rax,[rbx+CTX_VPH]
    mov [rcx+FX_BBOX+24],rax
    mov qword [rcx+FX_HASBBOX],1
    lea rcx,[rbp-5632]
    call SvgBeginFx
    test eax,eax
    jnz .rootfxerr
    call SvgRenderChildren
.rootfxerr:
    lea rcx,[rbp-5632]
    call SvgEndFx
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .rendererr
.convert:
    mov rdx,[rbx+CTX_OUTW]
    imul rdx,[rbx+CTX_OUTH]
    shr rdx,4
    add rdx,4096
    call SvgBudgetCharge
    test eax,eax
    jz .rendererr
    ; depremultiplication -> BGRA alpha droit
    mov r12,[rbx+CTX_OUTW]
    imul r12,[rbx+CTX_OUTH]    ; pixels
    mov rax,[rbx+CTX_INFO]
    mov r13,[rax+16]           ; outPtr
    mov r14,[rbx+CTX_ACCUM]
    xor r15d,r15d
.convloop:
    cmp r15,r12
    jae .convdone
    mov rax,r15
    shl rax,4
    movss xmm3,[r14+rax+12]    ; A
    xorps xmm4,xmm4
    comiss xmm4,xmm3
    jae .convzero
    ; alpha octet
    movss xmm0,xmm3
    mulss xmm0,[svg_f255]
    addss xmm0,[svg_f05]
    cvttss2si eax,xmm0
    cmp eax,255
    jle .aok
    mov eax,255
.aok:
    test eax,eax
    jns .aok2
    xor eax,eax
.aok2:
    mov rcx,r15
    shl rcx,2
    mov [r13+rcx+3],al
    ; canaux B,G,R depuis accum R,G,B
    xor r8d,r8d                ; canal accum 0=R 1=G 2=B
.chanloop:
    cmp r8d,3
    jae .convnext
    mov rax,r15
    shl rax,4
    lea rax,[r14+rax]
    movss xmm0,[rax+r8*4]
    comiss xmm3,[svg_f1]
    je .nodiv
    divss xmm0,xmm3
.nodiv:
    mulss xmm0,[svg_f255]
    addss xmm0,[svg_f05]
    cvttss2si eax,xmm0
    cmp eax,255
    jle .cok
    mov eax,255
.cok:
    test eax,eax
    jns .cok2
    xor eax,eax
.cok2:
    mov rcx,r15
    shl rcx,2
    mov edx,2
    sub edx,r8d                ; R->2, G->1, B->0
    lea rcx,[r13+rcx]
    mov [rcx+rdx],al
    inc r8d
    jmp .chanloop
.convzero:
    mov rcx,r15
    shl rcx,2
    mov dword [r13+rcx],0
.convnext:
    inc r15
    jmp .convloop
.convdone:
    mov rax,[rbx+CTX_INFO]
    mov dword [rax+64],0
    mov eax,1
    jmp .ret
.rendererr:
    mov rax,[rbx+CTX_INFO]
    mov rcx,[rbx+CTX_ERRDET]
    mov [rax+64],ecx
    cmp rcx,15
    je .errzero
    mov rax,[rbx+CTX_ERRRET]
    jmp .ret
.errzero:
    xor eax,eax
    jmp .ret
.outsmall:
    mov eax,2
    jmp .ret
.worksmall:
    mov eax,3
    jmp .ret
.toolarge:
    mov rax,[rbx+CTX_INFO]
    mov dword [rax+64],3
    xor eax,eax
    jmp .ret
.otherroot:
    cmp qword [rbx+CTX_NAMELEN],4
    jne .nothtml84
    mov rcx,[rbx+CTX_NAMEPTR]
    mov eax,[rcx]
    or eax,0x20202020
    cmp eax,'html'
    je .html84
.nothtml84:
    mov ecx,2
    jmp .rootdiag
.html84:
    mov ecx,5                  ; HTML disguised as an SVG, never rasterize
    jmp .rootdiag
.noroot:
    mov ecx,1
.rootdiag:
    mov rax,[rbx+CTX_INFO]
    mov dword [rax+88],ecx
    mov dword [rax+64],2
    xor eax,eax
    jmp .ret
.baddims:
    mov rax,[rbx+CTX_INFO]
    mov dword [rax+88],3
    mov dword [rax+64],2
    xor eax,eax
    jmp .ret
.parsefail:
    mov rax,[rbx+CTX_INFO]
    mov rcx,[rbx+CTX_ERRDET]
    test rcx,rcx
    jnz .pfhave
    mov ecx,1
.pfhave:
    mov [rax+64],ecx
    xor eax,eax
.ret:
    mov rcx,[rbx+CTX_INFO]
    push rax
    mov rax,[rbx+CTX_BUDGET]
    mov [rcx+72],rax
    pop rax
    mov rsp,rbp
    pop rsi
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rbx
    ret
.nullbuf:
    mov dword [r9],0
    mov dword [r9+4],0
    mov dword [r9+8],0
    mov dword [r9+12],0
    mov dword [r9+40],1
    mov dword [r9+44],'S'
    mov qword [r9+56],0
    mov dword [r9+64],2
.nullinfo:
    xor eax,eax
    ret

%endif
