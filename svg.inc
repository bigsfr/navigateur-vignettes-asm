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
;   Retour eax : 1 ok, 0 echec (parse/limite/dims), 2 outCap insuffisant
;                (srcW/H et outW/H poses), 3 workSize insuffisant
;                (workNeeded pose, reessayer depuis le debut),
;                4 non supporte propre (detail = raison, sortie indefinie)
;   detail : 0 aucun, 1 parse XML/structure, 2 racine svg/dimensions
;            invalides, 3 limite anti-amplification, 4 texte,
;            5 paint-server url() (gradient/pattern sans repli couleur),
;            6 filtre/clip-path/mask/marker, 7 image,
;            8 use externe/introuvable/cycle/trop profond,
;            9 element <style> non vide (CSS en feuille),
;            10 animation/script/foreignObject/switch,
;            11 propriete non supportee (stroke-dasharray, vector-effect),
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
; (attribut et style), use interne (#id, x/y/width/height, cycles bornes).
; Non supporte (retour 4) : texte, image, gradients/patterns references,
; filtres/clip/mask/markers references, use externe, <style> non vide,
; animation, script, foreignObject, switch, dasharray. Les elements
; inconnus et les definitions non referencees (defs, gradient non
; reference...) sont ignores sans echec. Une valeur de presentation
; invalide est ignoree (regle CSS), pas fatale.
; Limites anti-amplification : fichier <= 16 Mio, profondeur <= 63,
; formes <= 10000, elements rendus <= 100000 (use exponentiels),
; points aplanis par forme <= 65536 et au total
; <= 2000000, sous-chemins <= 8192/forme, ids <= 1024, use <= 16,
; budget de rasterisation borne (retour 0, detail 3 au-dela),
; tri des intersections en fusion O(n log n), modulo HSL en O(1),
; repli url() iteratif (aucune recursion non bornee).
; workNeeded = 17*outW*outH (accum float premult 16 o/px + couverture
; 1 o/px) + ~7,8 Mio fixes (polygones, intersections+tampon tri,
; etats, ids),
; arrondi par region a 64 o. Formule exacte dans le code.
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
%define SVG_SLOT_SIZE  768
%define SVG_STATE_SIZE 256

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
%define CTX_ROOTSLOTS 2048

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

section .data
align 8
svg_d0    dq 0.0
svg_d1    dq 1.0
svg_d2    dq 2.0
svg_d05   dq 0.5
svg_d025  dq 0.25
svg_d035  dq 0.35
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
    dq SL_DASH, svg_s_dash
    dq SL_FILTER, svg_s_filter
    dq SL_CLIP, svg_s_clip
    dq SL_MASK, svg_s_mask
    dq SL_MARKER, svg_s_marker
    dq SL_VECTOREFF, svg_s_vectoreff
    dq SL_TRANSFORM, svg_s_transform
    dq -1,0
; categories d'elements : 1 conteneur, 2 svg, 3 symbol, 4 ignore,
; 10 rect,11 circle,12 ellipse,13 line,14 polyline,15 polygon,16 path,
; 20 use, 21 texte, 22 image, 23 style, 24 non supporte(10)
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
    dq svg_s_script,24
    dq svg_s_foreign,24
    dq svg_s_animate,24
    dq svg_s_animtr,24
    dq svg_s_animmo,24
    dq svg_s_animco,24
    dq svg_s_set,24
    dq svg_s_switch,24
    dq svg_s_mpath,24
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
    shl rax,8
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
    mov qword [rbp-64],0       ; 1 si repli url() en cours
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
    inc rcx
    lea rax,[r12+rcx]
    mov rdx,r13
    sub rdx,rcx
    mov rcx,rax
    call SvgTrim
    test rdx,rdx
    jz .urlbad
    ; repli : re-parser ITERATIVEMENT (chaque tour consomme au moins
    ; "url()" ; la recursion explosait la pile sur url(#a) repete)
    mov qword [rbp-64],1
    mov r12,rcx
    mov r13,rdx
    jmp .dispatch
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
    cmp qword [rbp-64],0
    je .ok2
    cmp qword [rbx+CTX_COLKIND],1
    je .ok2
    cmp qword [rbx+CTX_COLKIND],2
    je .ok2
    jmp .urlbad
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
    lea r8,[svg_s_filter]
    call SvgStrEqCI
    test eax,eax
    jnz .fx
    mov rcx,r12
    mov rdx,r13
    lea r8,[svg_s_clip]
    call SvgStrEqCI
    test eax,eax
    jnz .fx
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
    cmp qword [rbx+CTX_COLKIND],3
    jae .ok                    ; inherit/invalide : inchange
    call SvgStatePtr
    mov r12,rax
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
.dash:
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
    sub rsp,160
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
    add [rbx+CTX_RASTERCOST],rax
    cmp qword [rbx+CTX_RASTERCOST],250000000
    ja .limit
    mov rdx,rax
    shr rdx,4
    add rdx,1024
    call SvgBudgetCharge
    test eax,eax
    jz .done
    ; zero couverture bbox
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
.sweepnext:
    inc r12
    jmp .sweeploop
.sweepdone:
    inc qword [rbp-80]
    jmp .syloop
.sydone:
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
    movss [rbp-116],xmm0       ; a par unite couverture
    movsd xmm0,[rbx+CTX_PAINTA]
    cvtsd2ss xmm0,xmm0
    movss [rbp-120],xmm0       ; alpha peinture float
    mov r12,[rbx+CTX_BBY0]
.compy:
    cmp r12,[rbx+CTX_BBY1]
    jae .done
    mov r13,[rbx+CTX_BBX0]
.compx:
    cmp r13,[rbx+CTX_BBX1]
    jae .compynext
    mov rax,r12
    imul rax,[rbx+CTX_OUTW]
    add rax,r13
    mov rcx,[rbx+CTX_COVER]
    movzx eax,byte [rcx+rax]
    test eax,eax
    jz .compxnext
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
.compxnext:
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
    add rsp,160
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
SvgPaintFill:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    sub rsp,16
    cmp qword [rbx+CTX_NPTS],0
    je .done
    call SvgStatePtr
    cmp qword [rax+ST_FILLK],0
    je .done
    movsd xmm0,[rax+ST_FOP]
    mulsd xmm0,[rax+ST_OP]
    movsd xmm1,[rax+ST_FILL+24]
    mulsd xmm0,xmm1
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
    add rsp,16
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
    sub rsp,16
    cmp qword [rbx+CTX_NPTS],0
    je .done
    call SvgStatePtr
    cmp qword [rax+ST_STROKEK],0
    je .done
    movsd xmm0,[rax+ST_SW]
    xorpd xmm1,xmm1
    comisd xmm1,xmm0
    jae .done
    movsd xmm0,[rax+ST_SOP]
    mulsd xmm0,[rax+ST_OP]
    movsd xmm1,[rax+ST_STROKE+24]
    mulsd xmm0,xmm1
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
    mov qword [rbx+CTX_RASTERULE],1
    call SvgStrokeOutline
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .done
    cmp qword [rbx+CTX_NPTS2],0
    je .done
    call SvgTransformQInPlace
    call SvgRaster
.done:
    add rsp,16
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
    mov edx,4096
    call SvgBudgetCharge
    test eax,eax
    jz .done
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
    mov edx,2048
    call SvgBudgetCharge
    test eax,eax
    jz .done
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
    mov [rbx+CTX_POS],rax
    xor eax,eax
    jmp .out
.tagdone:
    mov rax,[rbp-48]
    inc rax
    mov [rbx+CTX_POS],rax
    xor eax,eax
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
SvgFindNextTag:
    mov rax,[rbx+CTX_POS]
.loop:
    cmp rax,[rbx+CTX_LEN]
    jae .eof
    mov rcx,[rbx+CTX_BUF]
    cmp byte [rcx+rax],'<'
    je .found
    inc rax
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
    cmp qword [rbx+CTX_SKIPCHECK],0
    je .depth
    mov rcx,[rbx+CTX_NAMEPTR]
    mov rdx,[rbx+CTX_NAMELEN]
    call SvgElemCategory
    cmp rax,24
    je .anim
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
.anim:
    mov eax,4
    mov edx,10
    call SvgSetErr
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
    shl rax,8
    add rax,[rbx+CTX_STATE]
    lea rcx,[rax+256]
    xor edx,edx
.loop:
    cmp rdx,256
    jae .done
    mov r8,[rax+rdx]
    mov [rcx+rdx],r8
    add rdx,8
    jmp .loop
.done:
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
    sub rsp,192
    ; -48 categorie -56 pctw sauve -64 pcth -72 diag -80.. matrice VB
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
    call SvgStatePtr
    cmp qword [rax+ST_DISPLAY],0
    je .displaynone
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
    cmp rax,24
    je .unsupported
    ; formes 10..16
    mov rax,[rbp-48]
    call SvgBuildShape
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .popdone
    test r14,r14
    jnz .popdone
    mov qword [rbx+CTX_SKIPCHECK],1
    call SvgSkipSubtree
    mov qword [rbx+CTX_SKIPCHECK],0
    jmp .popdone
.container:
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
    mov rax,[rbp-56]
    mov [rbx+CTX_PCTW],rax
    mov rax,[rbp-64]
    mov [rbx+CTX_PCTH],rax
    mov rax,[rbp-72]
    mov [rbx+CTX_DIAG],rax
    jmp .popdone
.symbol:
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
    test r14,r14
    jnz .symbolrestore
    call SvgRenderChildren
.symbolrestore:
    mov rax,[rbp-56]
    mov [rbx+CTX_PCTW],rax
    mov rax,[rbp-64]
    mov [rbx+CTX_PCTH],rax
    mov rax,[rbp-72]
    mov [rbx+CTX_DIAG],rax
    jmp .popdone
.use:
    call SvgDoUse
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .popdone
    test r14,r14
    jnz .popdone
    mov qword [rbx+CTX_SKIPCHECK],0
    call SvgSkipSubtree
    jmp .popdone
.text:
    mov eax,4
    mov edx,4
    call SvgSetErr
    jmp .popdone
.image:
    mov eax,4
    mov edx,7
    call SvgSetErr
    jmp .popdone
.unsupported:
    mov eax,4
    mov edx,10
    call SvgSetErr
    jmp .popdone
.style:
    test r14,r14
    jnz .popdone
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
    add rsp,192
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
    jne .loop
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
DecodeSvgNative:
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
    sub rsp,4104               ; rsp%16==0 avant les calls
    lea rbx,[rbp-4096]         ; ctx
    ; zero ctx
    xor eax,eax
.zeroloop:
    cmp rax,4096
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
    jz .noroot
    mov rax,[rbx+CTX_SELFCLOSE]
    mov [rbx+CTX_TMPI+72],rax  ; racine auto-fermante
    jmp .dims
.rootspecial:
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
    cmp rax,256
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
    lea rax,[rbx+CTX_ROOTSLOTS]
    mov [rbx+CTX_CURSLOTS],rax
    call SvgApplySlots
    cmp qword [rbx+CTX_ERRFLAG],0
    jne .rendererr
    mov rcx,[rbx+CTX_STATE]
    cmp qword [rcx+ST_DISPLAY],0
    je .convert
    cmp qword [rbx+CTX_TMPI+72],0
    jne .convert
    call SvgRenderChildren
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
.noroot:
    mov rax,[rbx+CTX_INFO]
    mov dword [rax+64],2
    xor eax,eax
    jmp .ret
.baddims:
    mov rax,[rbx+CTX_INFO]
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
