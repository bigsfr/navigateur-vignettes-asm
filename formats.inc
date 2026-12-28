; Table des formats IMAGE uniquement : extension, route (lettre historique,
; le dispatch reel se fait par signature dans main.asm/decoders*.inc).
; 514 extensions reconnues (inventaire, non nombre de decodeurs) (revue secu :
; .scr retire, voir ci-dessous ; v53 : .nc retire, G-code CNC pas une
; image, NetCDF reste reconnu via .cdf). Reconnu != decode : les formats sans
; decodeur maison donnent un placeholder raison=7 (voir README).
; Aucun format non-image, aucun repli icone. Variantes comptees une fois.
; SECURITE : ne jamais ajouter d'extension executable/script ici
; (.scr/.exe/.bat/... liste complete dans securite.inc) : le double-clic
; ouvre le fichier via ShellExecute, un .scr Windows est un executable.
fmtTable:
    ; AliceSoft visual novel standalone image codecs
    db "qnt",0,"S"
    db "pms",0,"S"
    db "gga",0,"S"
    db "ggs",0,"S"
    db "vrs",0,"S"
    db "pdt",0,"S"
    db "rc8",0,"S"
    db "tlg",0,"S"
    db "tlg5",0,"S"
    db "tlg6",0,"S"
    db "hg2",0,"S"
    db "hg3",0,"S"
    db "g00",0,"S"
    db "lgf",0,"S"
    db "vsp",0,"S"
    db "rct",0,"S"
    db "crx",0,"S"
    db "lfg",0,"S"
    db "wcg",0,"S"
    db "wip",0,"S"
    db "gal",0,"S"
    db "drg",0,"S"
    db "ggd",0,"S"
    db "dgd",0,"S"
    db "wi0",0,"S"
    db "msk",0,"S"
    ; Photo / web / general - JPEG
    db "jpg",0
    db "G"
    db "jpeg",0
    db "G"
    db "jpe",0
    db "G"
    db "jfif",0
    db "G"
    db "pjpeg",0
    db "G"
    ; Photo / web / general - JPS JPEG stereo (vue gauche)
    db "jps",0
    db "G"
    ; Photo / web / general - PNG
    db "png",0
    db "G"
    ; Photo / web / general - APNG
    db "apng",0
    db "S"
    ; Photo / web / general - GIF
    db "gif",0
    db "G"
    ; Photo / web / general - WebP
    db "webp",0
    db "S"
    ; Photo / web / general - AVIF
    db "avif",0
    db "S"
    db "avifs",0
    db "S"
    ; Photo / web / general - HEIF/HEIC
    db "heic",0
    db "S"
    db "heif",0
    db "S"
    db "heics",0
    db "S"
    db "heifs",0
    db "S"
    ; Photo / web / general - JPEG XL
    db "jxl",0
    db "S"
    ; Photo / web / general - JPEG 2000
    db "jp2",0
    db "S"
    db "j2k",0
    db "S"
    db "jpf",0
    db "S"
    db "jpx",0
    db "S"
    db "jpm",0
    db "S"
    db "mjp2",0
    db "S"
    db "j2c",0
    db "S"
    db "jpc",0
    db "S"
    ; Photo / web / general - HTJ2K
    db "jph",0
    db "S"
    db "jhc",0
    db "S"
    ; Photo / web / general - JPEG XR
    db "jxr",0
    db "S"
    db "hdp",0
    db "S"
    db "wdp",0
    db "S"
    ; Photo / web / general - JPEG LS
    db "jls",0
    db "S"
    ; Photo / web / general - JPEG XS
    db "jxs",0
    db "S"
    ; Photo / web / general - FLIF
    db "flif",0
    db "S"
    ; Photo / web / general - BPG
    db "bpg",0
    db "S"
    ; Photo / web / general - PGF
    db "pgf",0
    db "S"
    ; Photo / web / general - QOI
    db "qoi",0
    db "N"
    ; Photo / web / general - farbfeld
    db "ff",0
    db "N"
    db "farbfeld",0
    db "N"
    ; Photo / web / general - WBMP
    db "wbmp",0
    db "S"
    ; Photo / web / general - JNG
    db "jng",0
    db "S"
    ; Photo / web / general - MNG
    db "mng",0
    db "S"
    ; Photo / web / general - SPIFF
    db "spiff",0
    db "S"
    db "spf",0
    db "S"
    ; Photo / web / general - TIFF (sous-ensemble natif maison par signature : strips, palette/RGB/gris, PackBits)
    db "tif",0
    db "G"
    db "tiff",0
    db "G"
    ; Photo / web / general - BigTIFF
    db "btf",0
    db "S"
    ; Photo / web / general - Pyramid TIFF
    db "ptif",0
    db "S"
    ; Photo / web / general - BMP
    db "bmp",0
    db "N"
    db "dib",0
    db "N"
    ; Photo / web / general - TGA
    db "tga",0
    db "N"
    db "icb",0
    db "N"
    db "vda",0
    db "N"
    db "vst",0
    db "N"
    ; Photo / web / general - PCX
    db "pcx",0
    db "N"
    ; Photo / web / general - DCX
    db "dcx",0
    db "S"
    ; Photo / web / general - PPM
    db "ppm",0
    db "N"
    ; Photo / web / general - PGM
    db "pgm",0
    db "N"
    ; Photo / web / general - PBM
    db "pbm",0
    db "N"
    ; Photo / web / general - PAM
    db "pam",0
    db "N"
    ; Photo / web / general - PNM Netpbm generique P1-P7
    db "pnm",0
    db "N"
    ; Broderie - PES miniature PEC
    db "pes",0
    db "N"
    ; Photo / web / general - XBM
    db "xbm",0
    db "N"
    ; Photo / web / general - XPM
    db "xpm",0
    db "N"
    ; Photo / web / general - XWD
    db "xwd",0
    db "S"
    ; Photo / web / general - Sun Raster
    db "ras",0
    db "S"
    db "sun",0
    db "S"
    ; Photo / web / general - SGI RGB
    db "sgi",0
    db "S"
    db "rgb",0
    db "S"
    db "rgba",0
    db "S"
    db "bw",0
    db "S"
    db "inta",0
    db "S"
    ; Photo / web / general - Alias PIX
    db "pix",0
    db "S"
    ; Photo / web / general - Alias RLA
    db "rla",0
    db "S"
    ; Photo / web / general - Utah RLE
    db "rle",0
    db "S"
    ; Photo / web / general - Khoros VIFF
    db "viff",0
    db "S"
    db "xv",0
    db "S"
    ; Photo / web / general - PhotoCD
    db "pcd",0
    db "S"
    ; Photo / web / general - FlashPix
    db "fpx",0
    db "S"
    ; Photo / web / general - PICT
    db "pict",0
    db "S"
    db "pct",0
    db "S"
    db "pntg",0
    db "S"
    db "mac",0
    db "S"
    ; Photo / web / general - QuickTime Image
    db "qif",0
    db "S"
    db "qti",0
    db "S"
    db "qtif",0
    db "S"
    ; Photo / web / general - Scitex CT
    db "sct",0
    db "S"
    db "ct",0
    db "S"
    ; Photo / web / general - Seattle FilmWorks
    db "sfw",0
    db "S"
    ; Photo / web / general - AOL ART
    db "art",0
    db "S"
    ; Photo / web / general - Dr Halo CUT
    db "cut",0
    db "S"
    ; Photo / web / general - Picon
    db "picon",0
    db "S"
    ; Photo / web / general - THM vignette JPEG
    db "thm",0
    db "S"
    ; Photo / web / general - YUV brut
    db "yuv",0
    db "S"
    ; Photo / web / general - YCbCr brut
    db "ycbcr",0
    db "S"
    ; Photo / web / general - UYVY brut
    db "uyvy",0
    db "S"
    ; Photo / web / general - GRAY brut
    db "gray",0
    db "S"
    db "grey",0
    db "S"
    ; Photo / web / general - MONO brut
    db "mono",0
    db "S"
    ; Photo / web / general - DjVu
    db "djvu",0
    db "S"
    db "djv",0
    db "S"
    ; Photo / web / general - JBIG
    db "jbig",0
    db "S"
    db "jbg",0
    db "S"
    ; Photo / web / general - JBIG2
    db "jb2",0
    db "S"
    db "jbig2",0
    db "S"
    ; Photo / web / general - CCITT Groupe 3
    db "g3",0
    db "S"
    ; Photo / web / general - CCITT Groupe 4
    db "g4",0
    db "S"
    ; Photo / web / general - CALS
    db "cals",0
    db "S"
    db "cal",0
    db "S"
    ; Photo / web / general - LuraWave
    db "lwf",0
    db "S"
    ; Photo / web / general - MrSID
    db "sid",0
    db "S"
    ; Photo / web / general - ECW
    db "ecw",0
    db "S"
    ; Photo / web / general - AVS X image
    db "aai",0,"S" ; Dune AAI raster
    db "cel",0,"S" ; KiSS color CEL, strict signature gate
    db "avs",0
    db "S"
    ; Photo / web / general - EPT EPS+TIFF
    db "ept",0
    db "S"
    ; Photo / web / general - FAX Groupe 3
    db "fax",0
    db "S"
    ; Photo / web / general - HALD CLUT
    db "hald",0
    db "S"
    ; Photo / web / general - HRZ slow-scan TV
    db "hrz",0
    db "S"
    ; Photo / web / general - MATLAB MAT image
    db "mat",0
    db "S"
    ; Photo / web / general - MIFF Magick
    db "miff",0
    db "S"
    db "mif",0
    db "S"
    ; Photo / web / general - MPC Magick cache
    db "mpc",0
    db "S"
    ; Photo / web / general - MTV raytracer
    db "mtv",0
    db "S"
    ; Photo / web / general - OTB Nokia bitmap
    db "otb",0
    db "S"
    ; Photo / web / general - Palm Pixmap
    db "palm",0
    db "S"
    ; Photo / web / general - Palm PDB image
    db "pdb",0
    db "S"
    ; Photo / web / general - Sixel
    db "sixel",0
    db "S"
    db "six",0
    db "S"
    ; Photo / web / general - Motif UIL
    db "uil",0
    db "S"
    ; Photo / web / general - VICAR NASA
    db "vicar",0
    db "S"
    db "vic",0
    db "S"
    ; Photo / web / general - PDS NASA
    db "pds",0
    db "S"
    ; Photo / web / general - ISIS cube
    db "cub",0
    db "S"
    ; Photo / web / general - IRAF IMH
    db "imh",0
    db "S"
    ; Photo / web / general - MIDAS BDF
    db "bdf",0
    db "S"
    ; Photo / web / general - Starlink SDF
    db "sdf",0
    db "S"
    ; Photo / web / general - UVFITS
    db "uvfits",0
    db "S"
    ; Photo / web / general - Casio QV CAM
    db "cam",0
    db "S"
    ; Photo / web / general - Windows Clipboard CLP
    db "clp",0
    db "S"
    ; Photo / web / general - Nokia Logo NLM
    db "nlm",0
    db "S"
    ; Photo / web / general - Structured Fax SFF
    db "sff",0
    db "S"
    ; Photo / web / general - LuraDocument LDF
    db "ldf",0
    db "S"
    ; RAW photo - Canon CRW
    db "crw",0
    db "S"
    ; RAW photo - Canon CR2
    db "cr2",0
    db "S"
    ; RAW photo - Canon CR3
    db "cr3",0
    db "S"
    ; RAW photo - Nikon NEF
    db "nef",0
    db "S"
    ; RAW photo - Nikon NRW
    db "nrw",0
    db "S"
    ; RAW photo - Sony ARW
    db "arw",0
    db "S"
    ; RAW photo - Sony SRF
    db "srf",0
    db "S"
    ; RAW photo - Sony SR2
    db "sr2",0
    db "S"
    ; RAW photo - Adobe DNG
    db "dng",0
    db "S"
    ; RAW photo - Fujifilm RAF
    db "raf",0
    db "S"
    ; RAW photo - Olympus ORF
    db "orf",0
    db "S"
    ; RAW photo - Olympus ORI
    db "ori",0
    db "S"
    ; RAW photo - Panasonic RW2
    db "rw2",0
    db "S"
    ; RAW photo - Panasonic RW1
    db "rw1",0
    db "S"
    ; RAW photo - Pentax PEF
    db "pef",0
    db "S"
    ; RAW photo - Pentax PTX
    db "ptx",0
    db "S"
    ; RAW photo - Epson ERF
    db "erf",0
    db "S"
    ; RAW photo - Kodak KDC
    db "kdc",0
    db "S"
    ; RAW photo - Kodak DCR
    db "dcr",0
    db "S"
    ; RAW photo - Kodak K25
    db "k25",0
    db "S"
    ; RAW photo - Kodak DCS
    db "dcs",0
    db "S"
    ; RAW photo - Kodak DRF
    db "drf",0
    db "S"
    ; RAW photo - Leaf MOS
    db "mos",0
    db "S"
    ; RAW photo - Leaf IA
    db "ia",0
    db "S"
    ; RAW photo - Minolta MRW
    db "mrw",0
    db "S"
    ; RAW photo - Minolta MDC
    db "mdc",0
    db "S"
    ; RAW photo - Sigma X3F
    db "x3f",0
    db "S"
    ; RAW photo - Phase One IIQ
    db "iiq",0
    db "S"
    ; RAW photo - Phase One CAP
    db "cap",0
    db "S"
    ; RAW photo - Phase One EIP
    db "eip",0
    db "S"
    ; RAW photo - Hasselblad 3FR
    db "3fr",0
    db "S"
    ; RAW photo - Hasselblad FFF
    db "fff",0
    db "S"
    ; RAW photo - Mamiya MEF
    db "mef",0
    db "S"
    ; RAW photo - Mamiya MFW
    db "mfw",0
    db "S"
    ; RAW photo - Leica RWL
    db "rwl",0
    db "S"
    ; RAW photo - Samsung SRW
    db "srw",0
    db "S"
    ; RAW photo - Casio BAY
    db "bay",0
    db "S"
    ; RAW photo - GoPro GPR
    db "gpr",0
    db "S"
    ; RAW photo - Logitech PXN
    db "pxn",0
    db "S"
    ; RAW photo - Apple QuickTake QTK
    db "qtk",0
    db "S"
    ; RAW photo - Ricoh RDC
    db "rdc",0
    db "S"
    ; RAW photo - Ricoh J6I
    db "j6i",0
    db "S"
    ; RAW photo - Rawzor RWZ
    db "rwz",0
    db "S"
    ; RAW photo - Sinar CS1
    db "cs1",0
    db "S"
    ; RAW photo - Sinar STI
    db "sti",0
    db "S"
    ; RAW photo - NuCore BMQ
    db "bmq",0
    db "S"
    ; RAW photo - Lytro LFP
    db "lfp",0
    db "S"
    ; RAW photo - Lytro LFR
    db "lfr",0
    db "S"
    ; RAW photo - Olympus OBM
    db "obm",0
    db "S"
    ; RAW photo - RAW generique
    db "raw",0
    db "S"
    ; Graphique pro / peinture - PSD/PSB Photoshop
    db "psd",0
    db "S"
    db "psb",0
    db "S"
    ; Graphique pro / peinture - PDD PhotoDeluxe
    db "pdd",0
    db "S"
    ; Graphique pro / peinture - XCF GIMP
    db "xcf",0
    db "S"
    ; Graphique pro / peinture - KRA Krita
    db "kra",0
    db "S"
    ; Graphique pro / peinture - ORA OpenRaster
    db "ora",0
    db "S"
    ; Graphique pro / peinture - SAI PaintTool
    db "sai",0
    db "S"
    ; Graphique pro / peinture - SAI2
    db "sai2",0
    db "S"
    ; GRP SZDD (BMP compresse)
    db "grp",0
    db "S"
    ; Graphique pro / peinture - CLIP Studio
    db "clip",0
    db "S"
    db "csp",0
    db "S"
    ; Graphique pro / peinture - MDP FireAlpaca/MediBang
    db "mdp",0
    db "S"
    ; Graphique pro / peinture - CPT Corel PhotoPaint
    db "cpt",0
    db "S"
    ; Graphique pro / peinture - PSP Paint Shop Pro
    db "psp",0
    db "S"
    db "pspimage",0
    db "S"
    db "tub",0
    db "S"
    ; Graphique pro / peinture - PDN Paint.NET
    db "pdn",0
    db "S"
    ; Graphique pro / peinture - AFPHOTO Affinity Photo
    db "afphoto",0
    db "S"
    ; Graphique pro / peinture - UFO PhotoImpact
    db "ufo",0
    db "S"
    ; Graphique pro / peinture - SK1
    db "sk1",0
    db "S"
    ; Graphique pro / peinture - AZP AzPainter
    db "azp",0
    db "S"
    ; Graphique pro / peinture - IPG iPhotoDraw
    db "ipg",0
    db "S"
    ; Graphique pro / peinture - PNT MacPaint
    db "pnt",0
    db "S"
    ; Graphique pro / peinture - GBR brosse GIMP
    db "gbr",0
    db "S"
    ; Graphique pro / peinture - GIH brosse animee GIMP
    db "gih",0
    db "S"
    ; Graphique pro / peinture - PAT motif GIMP
    db "pat",0
    db "S"
    ; Graphique pro / peinture - VBR brosse vectorielle GIMP
    db "vbr",0
    db "S"
    ; Graphique pro / peinture - ABR brosses Photoshop
    db "abr",0
    db "S"
    ; Vectoriel / dessin - SVG
    db "svg",0
    db "S"
    db "svgz",0
    db "S"
    ; Vectoriel / dessin - EMF
    db "emf",0
    db "G"
    db "emz",0
    db "G"
    ; Vectoriel / dessin - WMF
    db "wmf",0
    db "G"
    ; Vectoriel / dessin - AI Illustrator
    db "ai",0
    db "S"
    ; Vectoriel / dessin - EPS (apercu TIFF DOS natif maison par signature, anieps.inc)
    db "eps",0
    db "S"
    db "epsf",0
    db "S"
    db "epsi",0
    db "S"
    ; Vectoriel / dessin - PostScript
    db "ps",0
    db "S"
    ; Vectoriel / dessin - CDR CorelDRAW
    db "cdr",0
    db "S"
    ; Vectoriel / dessin - CMX Corel
    db "cmx",0
    db "S"
    ; Vectoriel / dessin - CGM
    db "cgm",0
    db "S"
    ; Vectoriel / dessin - DXF dessin
    db "dxf",0
    db "S"
    ; Vectoriel / dessin - HPGL
    db "plt",0
    db "S"
    db "hpgl",0
    db "S"
    db "hgl",0
    db "S"
    ; Vectoriel / dessin - Xfig FIG
    db "fig",0
    db "S"
    ; Vectoriel / dessin - GEM Metafile
    db "gem",0
    db "S"
    ; Vectoriel / dessin - ODG OpenDocument Drawing
    db "odg",0
    db "S"
    ; Vectoriel / dessin - SXD StarDraw
    db "sxd",0
    db "S"
    ; Vectoriel / dessin - WPG WordPerfect Graphics
    db "wpg",0
    db "S"
    ; Vectoriel / dessin - DRW Micrografx
    db "drw",0
    db "S"
    ; Vectoriel / dessin - MET OS/2 Metafile
    db "met",0
    db "S"
    ; Vectoriel / dessin - PIC Lotus
    db "pic",0
    db "S"
    ; Vectoriel / dessin - DWF Autodesk
    db "dwf",0
    db "S"
    ; Vectoriel / dessin - DWFX
    db "dwfx",0
    db "S"
    ; Vectoriel / dessin - VSD Visio dessin
    db "vsd",0
    db "S"
    db "vsdx",0
    db "S"
    ; Vectoriel / dessin - SKETCH Sketch app
    db "sketch",0
    db "S"
    ; Vectoriel / dessin - XD Adobe XD
    db "xd",0
    db "S"
    ; Vectoriel / dessin - AFDESIGN Affinity Designer
    db "afdesign",0
    db "S"
    ; Retro / ordinateurs anciens - IFF/ILBM Amiga
    db "ce1",0
    db "S"
    db "tg1",0
    db "S"
    db "coke",0
    db "S"
    db "iff",0
    db "S"
    db "info",0
    db "S"
    db "deep",0
    db "S"
    db "ilbm",0
    db "S"
    db "lbm",0
    db "S"
    ; Retro / ordinateurs anciens - Amiga HAM
    db "ham6",0
    db "S"
    db "ham8",0
    db "S"
    db "256",0
    db "S"
    db "ham",0
    db "S"
    ; Retro / ordinateurs anciens - Amiga SHAM
    db "sham",0
    db "S"
    ; Retro / ordinateurs anciens - Amiga ACBM
    db "acbm",0
    db "S"
    ; Retro / ordinateurs anciens - Amiga RGB8
    db "rgb8",0
    db "S"
    ; Retro / ordinateurs anciens - Amiga RGBN
    db "rgbn",0
    db "S"
    ; Retro / ordinateurs anciens - CDXL Amiga
    db "cdxl",0
    db "S"
    ; Retro / ordinateurs anciens - IFF ANIM
    db "anim",0
    db "S"
    ; Retro / ordinateurs anciens - DEGAS Atari ST
    db "pi1",0
    db "S"
    db "pi2",0
    db "S"
    db "pi3",0
    db "S"
    db "pc1",0,"S"
    db "pc2",0,"S"
    db "pc3",0,"S"
    db "spu",0,"S"
    db "ximg",0,"S"
    db "doo",0,"S"
    db "sd0",0,"S"
    db "sd1",0,"S"
    db "sd2",0,"S"
    db "ca1",0,"S"
    db "ca2",0,"S"
    db "ca3",0,"S"
    db "lpk",0,"S"
    db "mpk",0,"S"
    db "hpk",0,"S"
    db "tn4",0,"S"
    db "tn5",0,"S"
    db "tn6",0,"S"
    db "tny",0,"S"
    db "tn1",0,"S"
    db "tn2",0,"S"
    db "tn3",0,"S"
    ; Retro / ordinateurs anciens - NEOchrome Atari
    db "neo",0
    db "S"
    ; Retro / ordinateurs anciens - Atari Spectrum
    db "spc",0
    db "S"
    db "sps",0
    db "S"
    ; Retro / ordinateurs anciens - ZX Spectrum SCR : RETIRE (revue
    ; secu). Sous Windows .scr = ecran de veille = executable PE ;
    ; le lister exposait a l'execution au double-clic (ShellExecute).
    ; Le format ZX Spectrum n'avait pas de decodeur (placeholder) :
    ; aucun pixel perdu. Garde supplementaire : securite.inc.
    ; Atari Imagic image V82
    db "ic1",0,"S"
    db "ic2",0,"S"
    db "ic3",0,"S"
    ; Commodore Plus/4 bitmap V82
    db "p4i",0,"S"
    ; C64 / C128 formats V77
    db "p64",0
    db "S"
    db "hbm",0
    db "S"
    db "hir",0
    db "S"
    db "hpi",0
    db "S"
    db "fgs",0
    db "S"
    db "ami",0
    db "S"
    db "vbm",0
    db "S"
    db "bm",0
    db "S"
    ; Retro / ordinateurs anciens - C64 Koala
    db "koa",0
    db "S"
    db "kla",0
    db "S"
    ; Retro / ordinateurs anciens - C64 Doodle
    db "dd",0
    db "S"
    db "ddl",0
    db "S"
    ; Retro / ordinateurs anciens - C64 Art Studio
    db "aas",0
    db "S"
    ; Retro / ordinateurs anciens - MSX SC2
    db "sc2",0
    db "S"
    ; Retro / ordinateurs anciens - MSX SC5
    db "sc5",0
    db "S"
    db "sc6",0,"S"
    ; KaGuYa AP standalone art, conservative extension list
    db "cgw",0,"S"
    ; Retro / ordinateurs anciens - MSX SC7
    db "sc7",0
    db "S"
    ; Retro / ordinateurs anciens - MSX SC8
    db "sc8",0
    db "S"
    ; Retro / ordinateurs anciens - MSX GE5
    db "ge5",0
    db "S"
    ; Retro / ordinateurs anciens - Amstrad CPC ecran
    db "sgx",0,"S"
    db "cpc",0
    db "S"
    ; Retro / ordinateurs anciens - Apple II HGR
    db "apf",0,"S"
    db "dhr",0,"S"
    db "dhgr",0,"S"
    db "3200",0,"S"
    db "sh3",0,"S"
    db "hgr",0
    db "S"
    ; Retro / ordinateurs anciens - Apple II SHR
    db "shr",0
    db "S"
    ; Retro / ordinateurs anciens - MacPaint
    db "macp",0
    db "S"
    db "mpnt",0
    db "S"
    ; Retro / ordinateurs anciens - GEM IMG
    db "img",0
    db "S"
    ; Retro / ordinateurs anciens - PC-98 MAG
    db "arv",0,"S"
    db "kty",0,"S"
    db "kt4",0,"S"
    db "ebd",0,"S"
    db "nl3",0,"S"
    db "mki",0,"S"
    db "mag",0
    db "S"
    ; Retro / ordinateurs anciens - PC-98 Pi (decodeur natif PiDecode)
    db "pi",0
    db "N"
    ; Retro / ordinateurs anciens - FLI animation Autodesk
    db "fli",0
    db "S"
    ; Retro / ordinateurs anciens - FLC animation Autodesk
    db "flc",0
    db "S"
    ; Retro / ordinateurs anciens - NES CHR tuiles
    db "chr",0
    db "S"
    ; Retro / ordinateurs anciens - Game Boy tuiles
    db "gbt",0
    db "S"
    ; Retro / ordinateurs anciens - Atari Falcon XGA
    db "xga",0
    db "S"
    ; Jeux / textures - DDS DirectDraw
    db "dds",0
    db "S"
    ; Jeux / textures - VTF Valve
    db "vtf",0
    db "S"
    ; Jeux / textures - BLP Blizzard
    db "blp",0
    db "S"
    ; Jeux / textures - KTX
    db "ktx",0
    db "S"
    ; Jeux / textures - KTX2
    db "ktx2",0
    db "S"
    ; Jeux / textures - ASTC
    db "astc",0
    db "S"
    ; Jeux / textures - PVR PowerVR
    db "pvr",0
    db "S"
    ; Jeux / textures - PKM ETC1
    db "pkm",0
    db "S"
    ; Jeux / textures - Basis Universal
    db "basis",0
    db "S"
    ; Jeux / textures - TIM PlayStation
    db "tim",0
    db "S"
    ; Jeux / textures - TIM2 PlayStation 2
    db "tm2",0
    db "S"
    ; Jeux / textures - GIM PSP
    db "gim",0
    db "S"
    ; Jeux / textures - BTI GameCube
    db "bti",0
    db "S"
    ; Jeux / textures - TPL Wii
    db "tpl",0
    db "S"
    ; Jeux / textures - GTX Wii U
    db "gtx",0
    db "S"
    ; Jeux / textures - NUT Namco
    db "nut",0
    db "S"
    ; Jeux / textures - TXD GTA RenderWare
    db "txd",0
    db "S"
    ; Jeux / textures - WTD GTA IV
    db "wtd",0
    db "S"
    ; Jeux / textures - YTD GTA V
    db "ytd",0
    db "S"
    ; Jeux / textures - WAL Quake II
    db "wal",0
    db "S"
    ; Jeux / textures - M8 Heretic II
    db "m8",0
    db "S"
    ; Jeux / textures - LMP Doom
    db "lmp",0
    db "S"
    ; Jeux / textures - IWI Call of Duty
    db "iwi",0
    db "S"
    ; Jeux / textures - FSH EA
    db "fsh",0
    db "S"
    ; Jeux / textures - QFS EA
    db "qfs",0
    db "S"
    ; Jeux / textures - PAA Arma
    db "paa",0
    db "S"
    ; Jeux / textures - PAC Arma
    db "pac",0
    db "S"
    ; Jeux / textures - TEX texture generique
    db "tex",0
    db "S"
    ; Jeux / textures - MIP Grand Prix
    db "mip",0
    db "S"
    ; Jeux / textures - SPR sprite GoldSrc
    db "spr",0
    db "S"
    ; Jeux / textures - WAD texture Doom
    db "wad",0
    db "S"
    ; Jeux / textures - FTX texture
    db "ftx",0
    db "S"
    ; Jeux / textures - BC7 brut
    db "bc7",0
    db "S"
    ; Jeux / textures - BC1 brut
    db "bc1",0
    db "S"
    ; Jeux / textures - ETC2 brut
    db "etc2",0
    db "S"
    ; Jeux / textures - PVRTC brut
    db "pvrtc",0
    db "S"
    ; Jeux / textures - XPR Xbox
    db "xpr",0
    db "S"
    ; Jeux / textures - XTF Xbox
    db "xtf",0
    db "S"
    ; Jeux / textures - GNF PS4
    db "gnf",0
    db "S"
    ; Jeux / textures - GXT PS Vita
    db "gxt",0
    db "S"
    ; Jeux / textures - MTEX
    db "mtex",0
    db "S"
    ; Jeux / textures - ATF Adobe Texture
    db "atf",0
    db "S"
    ; Scientifique / medical - DICOM
    db "dcm",0
    db "S"
    db "dicom",0
    db "S"
    db "dic",0
    db "S"
    ; Scientifique / medical - NIfTI
    db "nii",0
    db "S"
    ; Scientifique / medical - FITS
    db "fits",0
    db "S"
    db "fit",0
    db "S"
    db "fts",0
    db "S"
    ; Scientifique / medical - HDF5 image
    db "h5",0
    db "S"
    db "hdf5",0
    db "S"
    db "he5",0
    db "S"
    ; Scientifique / medical - HDF4
    db "hdf",0
    db "S"
    db "h4",0
    db "S"
    ; Scientifique / medical - MRC cryo-EM
    db "mrc",0
    db "S"
    ; Scientifique / medical - CCP4 map
    db "map",0
    db "S"
    db "ccp4",0
    db "S"
    ; Scientifique / medical - EM image
    db "em",0
    db "S"
    ; Scientifique / medical - Gatan DM3
    db "dm3",0
    db "S"
    ; Scientifique / medical - Gatan DM4
    db "dm4",0
    db "S"
    ; Scientifique / medical - SER TIA
    db "ser",0
    db "S"
    ; Scientifique / medical - Zeiss CZI
    db "czi",0
    db "S"
    ; Scientifique / medical - Leica LIF
    db "lif",0
    db "S"
    ; Scientifique / medical - Nikon ND2
    db "nd2",0
    db "S"
    ; Scientifique / medical - Olympus OIB
    db "oib",0
    db "S"
    ; Scientifique / medical - Olympus OIF
    db "oif",0
    db "S"
    ; Scientifique / medical - Zeiss LSM
    db "lsm",0
    db "S"
    ; Scientifique / medical - Zeiss ZVI
    db "zvi",0
    db "S"
    ; Scientifique / medical - ICS/IDS
    db "ics",0
    db "S"
    db "ids",0
    db "S"
    ; Scientifique / medical - Aperio SVS
    db "svs",0
    db "S"
    ; Scientifique / medical - Hamamatsu NDPI
    db "ndpi",0
    db "S"
    ; Scientifique / medical - Leica SCN
    db "scn",0
    db "S"
    ; Scientifique / medical - Ventana BIF
    db "bif",0
    db "S"
    ; Scientifique / medical - QPTIFF
    db "qptiff",0
    db "S"
    db "qpi",0
    db "S"
    ; Scientifique / medical - Mirax MRXS
    db "mrxs",0
    db "S"
    ; Scientifique / medical - Olympus VSI
    db "vsi",0
    db "S"
    ; Scientifique / medical - SIS Olympus
    db "sis",0
    db "S"
    ; Scientifique / medical - Imaris IMS
    db "ims",0
    db "S"
    ; Scientifique / medical - Andor SIF
    db "sif",0
    db "S"
    ; Scientifique / medical - Hamamatsu HIS
    db "his",0
    db "S"
    ; Scientifique / medical - DeltaVision DV
    db "dv",0
    db "S"
    ; Scientifique / medical - IPLab IPL
    db "ipl",0
    db "S"
    ; Scientifique / medical - Metamorph STK
    db "stk",0
    db "S"
    ; Scientifique / medical - Openlab LIFF
    db "liff",0
    db "S"
    ; Scientifique / medical - Zarr image
    db "zarr",0
    db "S"
    ; SIG / cartographie - NITF
    db "ntf",0
    db "S"
    db "nitf",0
    db "S"
    ; SIG / cartographie - GRIB
    db "grib",0
    db "S"
    db "grb",0
    db "S"
    db "grib2",0
    db "S"
    ; SIG / cartographie - NetCDF (.nc retire v53 : G-code CNC)
    db "cdf",0
    db "S"
    ; SIG / cartographie - BIL raster
    db "bil",0
    db "S"
    ; SIG / cartographie - BIP raster
    db "bip",0
    db "S"
    ; SIG / cartographie - BSQ raster
    db "bsq",0
    db "S"
    ; SIG / cartographie - Erdas LAN
    db "lan",0
    db "S"
    ; SIG / cartographie - DEM elevation
    db "dem",0
    db "S"
    ; SIG / cartographie - DTED
    db "dted",0
    db "S"
    db "dt0",0
    db "S"
    db "dt1",0
    db "S"
    db "dt2",0
    db "S"
    ; SIG / cartographie - SRTM HGT
    db "hgt",0
    db "S"
    ; SIG / cartographie - XYZ grille
    db "xyz",0
    db "S"
    ; SIG / cartographie - ASCII Grid
    db "asc",0
    db "S"
    ; SIG / cartographie - GMT Grid
    db "grd",0
    db "S"
    ; SIG / cartographie - IDRISI raster
    db "rst",0
    db "S"
    ; SIG / cartographie - SAGA Grid
    db "sdat",0
    db "S"
    ; SIG / cartographie - MBTiles tuiles
    db "mbtiles",0
    db "S"
    ; SIG / cartographie - GeoPackage raster
    db "gpkg",0
    db "S"
    ; SIG / cartographie - HDF-EOS
    db "he2",0
    db "S"
    ; SIG / cartographie - OziExplorer map
    db "ozf",0
    db "S"
    db "ozf2",0
    db "S"
    db "ozf3",0
    db "S"
    db "ozf4",0
    db "S"
    ; HDR / cinema - OpenEXR
    db "exr",0
    db "S"
    ; HDR / cinema - Radiance HDR
    db "hdr",0
    db "S"
    db "rgbe",0
    db "S"
    db "xyze",0
    db "S"
    ; HDR / cinema - PFM
    db "fl32",0,"S" ; FilmLight float raster
    db "pfm",0
    db "S"
    ; HDR / cinema - DPX
    db "dpx",0
    db "S"
    ; HDR / cinema - Cineon
    db "cin",0
    db "S"
    db "cineon",0
    db "S"
    ; Icones / curseurs - ICO (decodeur natif maison par signature, anieps.inc)
    db "ico",0
    db "G"
    ; Icones / curseurs - CUR (decodeur natif maison par signature)
    db "cur",0
    db "G"
    ; Icones / curseurs - ANI curseur anime (1re frame, decodeur natif maison par signature)
    db "ani",0
    db "S"
    ; Icones / curseurs - ICNS macOS
    db "icns",0
    db "S"
    ; Icones / curseurs - ICL bibliotheque icones
    db "icl",0
    db "S"
    ; Fax / archivage image - AWD fax Microsoft
    db "awd",0
    db "S"
    ; Fax / archivage image - QFX QuickLink fax
    db "qfx",0
    db "S"
    ; Fax / archivage image - FXM fax
    db "fxm",0
    db "S"
    ; Fax / archivage image - TIFF-FX
    db "tfx",0
    db "S"
    ; Fax / archivage image - CBZ comic image
    db "cbz",0
    db "S"
    ; Fax / archivage image - CBR comic image
    db "cbr",0
    db "S"
    ; Fax / archivage image - CB7 comic image
    db "cb7",0
    db "S"
    ; Fax / archivage image - CBT comic image
    db "cbt",0
    db "S"
    ; Fax / archivage image - CBA comic image
    db "cba",0
    db "S"
    ; Retro / jeu - IAF (BMP 8bpp, LZSS Okumura bit31=0 / RLE bit31=1, decodeur natif)
    db "iaf",0
    db "N"
    ; Retro / jeu - GRA Pi JAST (16 couleurs, decodeur natif v9)
    db "gra",0
    db "N"
    ; Retro / calculatrice - Picture TI-89/92+/V200 1 bit (natif v11)
    db "9xi",0
    db "N"
    db "89i",0
    db "N"
    db "v2i",0
    db "N"
    db 0
fmtTableEnd:
