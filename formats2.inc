; ============================================================================
; formats2.inc - decodeurs HDR/DDS/PCD/PES/MNG/PICT 100% assembleur
; maison, Haswell x86-64, aucune librairie, aucun appel Windows :
; fonction pure memoire -> BGRA, meme ABI que decoders.inc/pcxpsd.inc
; (rcx=buf, rdx=len, r8d=thumbSize ignore : sortie pleine resolution,
; r9=info ; retour 1 ok, 0 echec format reconnu mais invalide ou
; variante non supportee, 2 outCap insuffisant (srcW/H poses),
; 3 workCap insuffisant (workNeeded pose), 4 signature inconnue).
; Inclure APRES decoders.inc (INF_*, BudgetInit/BudgetCharge,
; DecodePngNative reutilise pour MNG). Registres preserves :
; rbx, rbp, rdi, rsi, r12-r15 (convention Win64).
; Detail (info+64) : 60 | format<<8 | contexte<<16, format =
; 1 HDR, 2 DDS, 3 PCD, 4 PES, 5 MNG, 6 PICT, 0 inconnu ;
; contexte par format (voir chaque section). Exceptions communes :
; octet bas 16 outCap, 17 workCap, 33 budget depasse, contexte
; conserve. INF_FMT : 'H' HDR, 'X' DDS, 'K' PCD, 'E' PES, 'M' MNG,
; 'Q' PICT. INF_SCALE=1. Dimensions <= 262144 par axe, <= 64 Mpx.
; Budget dur : BudgetCharge proportionnel aux pixels/lignes/blocs/
; chunks/opcodes ; depassement = retour 0 detail 33. Toutes les
; lectures sont bornees par len, toutes les ecritures par outCap
; (verifie avant decodage) et workSize (verifie avant usage).
;
; HDR Radiance RGBE/XYZE (contexte = 0 rgbe, 1 xyze, 2 en-tete/
; FORMAT invalide, 3 resolution invalide) : en-tete "#?" + lignes
; jusqu'a ligne vide, FORMAT=32-bit_rle_rgbe ou 32-bit_rle_xyze
; (absent = rgbe tolere, autre valeur refusee), ligne resolution
; les 8 orientations (+-X/+-Y dans les deux ordres). Scanlines
; RLE nouveau (2,2,hi,lo, largeur 8..32767) et plat/ancien RLE
; (1,1,1,n repete le pixel precedent, traversant les scanlines).
; Conversion lineaire documentee, sans gamma ni tone-mapping
; (en-tete GAMMA/EXPOSURE ignore) : v = clamp(c * 2^(e-128)),
; arrondi au plus proche en decalage a droite, e=0 ou c=0 -> 0.
; XYZE tolere en traitant X,Y,Z comme R,G,B (aucune conversion
; colorimetrique). Alpha 255. work : 4 plans de scanline.
;
; DDS (contexte = dxgiFormat&0xFF si DX10, sinon code interne :
; 1 BC1, 2 BC2, 3 BC3, 4 BC4, 5 BC5, bitcount si non compresse,
; 0xF0 fourcc inconnu) : en-tete 124 + pf 32, premier niveau de
; mipmap seulement. Non compresse 8/16/24/32 bpp par masques
; contigus generiques (RGB/RGBA/BGR/BGRA/565/5551/4444...),
; luminance et A8 (blanc + alpha), pitch respecte si declare et
; suffisant. DXT1/DXT2/DXT3/DXT4/DXT5 = BC1/BC2/BC3, ATI1/BC4U,
; ATI2/BC5U. DX10 : BC1/2/3/4/5 UNORM+SRGB (SRGB decode comme
; UNORM, valeurs verbatim), R8G8B8A8, B8G8R8A8/X8, R8, R8G8, A8.
; BC7 (dxgi 98/99) et BC6H (95/96) REFUSES proprement (retour 0,
; contexte = dxgi) : non implementes, voir rapport. SNORM BC4/BC5
; (81/84) refuses de meme. BC1 : expansion 565 par replication,
; interpolation (2a+b)/3 plancher (pixel-exact Pillow sur sample),
; c0<=c1 = 3 couleurs + transparent. BC2 alpha 4 bits x17,
; BC3 alpha bloc BC4, BC4 gris, BC5 R/G avec B=0. work : 0.
; Le sample_640_426.dds du corpus est DXT1 (pas DX10).
;
; PCD Kodak PhotoCD (contexte = 0 Base 768x512, 1 Base/4 384x256,
; 2 Base/16 192x128) : signature "PCD_" secteur 1, image YCC
; planaire entrelacee par paires de lignes (Y,Y,C1,C2, chroma
; 2x2), non compressee (pas de Huffman aux resolutions Base et
; inferieures). Offsets verifies sur sample : Base/16 secteur 4,
; Base/4 secteur 23, Base secteur 96 (secteurs de 2048). Plus
; grande resolution entierement presente choisie (repli Base/4
; puis Base/16 si fichier tronque). Conversion PhotoYCC spec
; Kodak en virgule fixe : L=1.3584*Y, C1=2.2179*(c1-156),
; C2=1.8215*(c2-137), R=L+C2, G=L-0.194*C1-0.509*C2, B=L+C1,
; clamp. Orientation (octet secteur1+1538 & 3) appliquee comme
; Pillow (1 = rotation 90 deg anti-horaire, 3 = horaire).
; Resolutions 4Base/16Base/64Base (Huffman proprietaire) non
; decodees. work : 0.
;
; PES Brother (contexte = nombre de couleurs) : miniature PEC
; extraite, pas de rendu des points de broderie. #PESxxxx (offset
; PEC u32 a +8), #PECxxxx (PEC a +8) ou "LA:" (PEC a 0). PEC :
; stride miniature a +34, hauteur a +35, couleurs-1 a +48,
; indices palette a +49.., offset graphique 3 octets LE a
; PEC+514 (relatif PEC+512). Masques 1bpp MSB d'abord : un
; masque global (ignore) + un par couleur, peints dans l'ordre
; sur fond blanc avec la palette fils Brother PEC 64 couleurs
; ci-dessous (indices 1..64, hors plage = magenta). Sample :
; 48x38, 11 couleurs. work : 0.
;
; MNG (contexte = detail bas du decodeur PNG interne, 0xF1 si
; premiere image JNG/JHDR, 0xF2 si pas d'IHDR/IDAT) : premiere
; image IHDR/PLTE/tRNS/IDAT/IEND reconstruite en PNG dans work
; puis DecodePngNative de decoders.inc (meme info copiee, work
; decale apres le PNG reconstruit). Chunks ancillaires avant/
; entre ignores, CRC non verifies (comme le decodeur PNG).
; workNeeded = taille PNG reconstruit + 65536 + H*(1+ligne brute
; max). Delta-PNG (DHDR/PPLT...), JNG, images suivantes : non
; supportes (refus si JHDR avant IHDR, sinon premiere image PNG
; seulement).
;
; PICT QuickDraw (contexte = opcode bitmap bas, 0xF0 si aucun
; bitmap/unsupported) : en-tete 512 octets optionnel detecte,
; v2 (opcodes 16 bits, alignement mot) et v1 (8 bits). Opcodes
; d'etat/dessin courants sautes avec leurs tailles connues,
; premier bitmap decode : BitsRect/Rgn, PackBitsRect/Rgn,
; DirectBitsRect/Rgn. BitMap 1bpp noir/blanc, PixMap indexe
; 1/2/4/8bpp + table de couleurs, direct 16bpp A1R5G5B5 et
; 32bpp XRGB packType 0/1/2/3/4 (4 = plans R,G,B PackBits,
; 3 = PackBits mots 16 bits, 2 = RGB brut 3 o/px, 1/rowBytes<8
; = brut). Sortie = rectangle bounds du PixMap/BitMap (srcRect/
; dstRect/mode/region masque ignores, documente). QuickTime
; compresse (8200/8201), opcodes inconnus avant bitmap, texte/
; vecteurs seuls : refus propre. work : ligne decodee + palette.
; ============================================================================

section .data
; Palette fils Brother PEC, indices 1..64, BGRA (alpha 255).
F2PecPal:
    dd 0xFF1A0A94,0xFF0F75FF,0xFF00934C,0xFFBABDFE ; 1-4
    dd 0xFFEC0000,0xFFE4995A,0xFFCC48AB,0xFFFDC4FA ; 5-8
    dd 0xFFDD84CD,0xFF6BD38A,0xFFE4A945,0xFFFFBD42 ; 9-12
    dd 0xFFFFE600,0xFF6CD900,0xFFC1A941,0xFFB5AD97 ; 13-16
    dd 0xFFBA9C5F,0xFFFAF59E,0xFF808080,0xFF000000 ; 17-20
    dd 0xFF001CDF,0xFFDF00B8,0xFF626262,0xFF69260D ; 21-24
    dd 0xFFFF0060,0xFFBF8200,0xFFF39178,0xFFFF6805 ; 25-28
    dd 0xFFF0F0F0,0xFFC832CD,0xFFB0BF9B,0xFF65BFEB ; 29-32
    dd 0xFFFFBA04,0xFFFFF06C,0xFFFECA15,0xFFF38101 ; 33-36
    dd 0xFF37A923,0xFF23465F,0xFFA6A695,0xFFCEBFA6 ; 37-40
    dd 0xFF96AA02,0xFFFFE3C6,0xFFFF99D7,0xFF007004 ; 41-44
    dd 0xFFEDCCFB,0xFFC089D8,0xFFE7D9B4,0xFFE90E86 ; 45-48
    dd 0xFFCF6829,0xFF408615,0xFFDB1797,0xFFFFA704 ; 49-52
    dd 0xFFB9FFFF,0xFF228927,0xFFB612CD,0xFF00AA00 ; 53-56
    dd 0xFFFEA9DC,0xFFFED510,0xFF0097DF,0xFFFFFF84 ; 57-60
    dd 0xFFCFE774,0xFFFFC864,0xFFFFC8C8,0xFFFFC8C8 ; 61-64
section .text

; Locaux cadre DecodeFormats2Native (rbp-).
%define F2_BUF    8
%define F2_LEN    16
%define F2_THUMB  24
%define F2_INFO   32
%define F2_W      40
%define F2_H      48
%define F2_POS    56
%define F2_FMTID  64
%define F2_SUBCTX 72
%define F2_T1     80
%define F2_T2     88
%define F2_T3     96
%define F2_T4     104
%define F2_T5     112
%define F2_T6     120
%define F2_T7     128
%define F2_T8     136
%define F2_T9     144
%define F2_T10    152
%define F2_T11    160
%define F2_T12    168
%define F2_T13    176
%define F2_T14    184
%define F2_T15    192
%define F2_T16    200
%define F2_T17    208
%define F2_T18    216
%define F2_T19    224
%define F2_T20    232
%define F2_T21    240
%define F2_T22    248
%define F2_T23    256
%define F2_T24    264
%define F2_T25    272
%define F2_T26    280
%define F2_T27    288
%define F2_T28    296
%define F2_T29    304
%define F2_T30    312
%define F2_T31    320
%define F2_T32    328
%define F2_X      336
%define F2_Y      344
; zones tableau locaux : palette BC 4 dwords rbp-368, alpha BC
; 8 octets rbp-384, alpha2 rbp-392, copie info MNG rbp-504 (128 o)

; F2SetDetail : detail = 60 | fmtid<<8 | subctx<<16. Ecrase rax.
F2SetDetail:
    mov rax,[rbp-F2_SUBCTX]
    and eax,0xFF
    shl eax,16
    mov rcx,[rbp-F2_FMTID]
    and ecx,0xFF
    shl ecx,8
    or eax,ecx
    or eax,60
    mov rcx,[rbp-F2_INFO]
    mov [rcx+INF_DETAIL],eax
    ret

; F2Setup(ecx=caractere fmt, rdx=workNeeded) -> eax 1 ok / 0 dims
; invalides / 2 outCap / 3 workCap / 0 budget (detail 33).
; Pose src/out/scale/fmt/detail, r14=outPtr, r15=workPtr.
; Preserve rbx,rbp,rdi,rsi,r12,r13 ; ecrase rax,rcx,rdx,r8-r11,r14,r15.
F2Setup:
    mov [rbp-F2_T32],rcx          ; fmt char
    mov [rbp-F2_T31],rdx          ; workNeeded
    call F2SetDetail
    mov rax,[rbp-F2_W]
    test rax,rax
    jz F2SetupBad
    cmp rax,262144
    ja F2SetupBad
    mov rax,[rbp-F2_H]
    test rax,rax
    jz F2SetupBad
    cmp rax,262144
    ja F2SetupBad
    mov rax,[rbp-F2_W]
    imul rax,[rbp-F2_H]
    cmp rax,67108864              ; 64 Mpx
    ja F2SetupBad
    mov rcx,[rbp-F2_INFO]
    mov edx,[rbp-F2_W]
    mov [rcx+INF_SRCW],edx
    mov [rcx+INF_OUTW],edx
    mov edx,[rbp-F2_H]
    mov [rcx+INF_SRCH],edx
    mov [rcx+INF_OUTH],edx
    mov dword [rcx+INF_SCALE],1
    mov edx,[rbp-F2_T32]
    mov [rcx+INF_FMT],edx
    mov r14,[rcx+INF_OUTPTR]
    mov r15,[rcx+INF_WORKPTR]
    mov rax,[rbp-F2_W]
    imul rax,[rbp-F2_H]
    shl rax,2
    cmp rax,[rcx+INF_OUTCAP]
    ja F2SetupOut
    test r14,r14
    jz F2SetupOut
    mov rax,[rbp-F2_T31]
    cmp rax,[rcx+INF_WORKSIZE]
    ja F2SetupWork
    test rax,rax
    jz F2SetupBudget
    test r15,r15
    jz F2SetupWork
F2SetupBudget:
    mov rcx,[rbp-F2_INFO]
    mov rdx,[rbp-F2_W]
    imul rdx,[rbp-F2_H]
    shr rdx,3
    add rdx,4096
    call BudgetCharge
    test eax,eax
    jz F2SetupBad                 ; detail 33 pose par BudgetCharge
    mov eax,1
    ret
F2SetupBad:
    xor eax,eax
    ret
F2SetupOut:
    mov rcx,[rbp-F2_INFO]
    mov byte [rcx+INF_DETAIL],16
    mov eax,2
    ret
F2SetupWork:
    mov rcx,[rbp-F2_INFO]
    mov byte [rcx+INF_DETAIL],17
    mov rax,[rbp-F2_T31]
    mov [rcx+INF_WORKNEED],rax
    mov eax,3
    ret

; F2Charge(rdx=unites) -> eax 1/0 (detail 33 si depasse)
F2Charge:
    call F2SetDetail
    mov rcx,[rbp-F2_INFO]
    call BudgetCharge
    ret

; F2BE16(rcx=offset) -> eax ; F2BE32, F2LE16, F2LE32 idem.
; L'appelant garantit les bornes. Ecrase rax,rcx.
F2BE16:
    add rcx,[rbp-F2_BUF]
    movzx eax,byte [rcx]
    shl eax,8
    movzx ecx,byte [rcx+1]
    or eax,ecx
    ret
F2BE32:
    add rcx,[rbp-F2_BUF]
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+2]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+3]
    or eax,edx
    ret
F2LE16:
    add rcx,[rbp-F2_BUF]
    movzx eax,word [rcx]
    ret
F2LE32:
    add rcx,[rbp-F2_BUF]
    mov eax,[rcx]
    ret

; F2Clamp(eax signe) -> eax 0..255. Ecrase rax seulement.
F2Clamp:
    test eax,eax
    jns F2ClampHi
    xor eax,eax
    ret
F2ClampHi:
    cmp eax,255
    jbe F2ClampOk
    mov eax,255
F2ClampOk:
    ret

; ------------------------------------------------------------------
; DecodeFormats2Native(rcx=buf, rdx=len, r8d=thumb, r9=info)
DecodeFormats2Native:
    push rbp
    mov rbp,rsp
    sub rsp,512
    push rbx
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    mov [rbp-F2_BUF],rcx
    mov [rbp-F2_LEN],rdx
    mov [rbp-F2_THUMB],r8
    mov [rbp-F2_INFO],r9
    mov rbx,rcx                   ; buf
    mov r13,rdx                   ; len
    mov r12,r9                    ; info
    test rcx,rcx
    jz F2Fail0
    test r9,r9
    jz F2Fail0
    mov rcx,r9
    call BudgetInit
    mov qword [rbp-F2_FMTID],0
    mov qword [rbp-F2_SUBCTX],0
    mov qword [rbp-F2_W],0
    mov qword [rbp-F2_H],0
    mov qword [rbp-F2_POS],0
    call F2SetDetail
    ; --- signatures
    cmp r13,4
    jb F2TryPict
    cmp word [rbx],0x3F23         ; "#?"
    je F2Hdr
    cmp dword [rbx],0x20534444    ; "DDS "
    je F2Dds
    cmp dword [rbx],0x474E4D8A    ; 8A "MNG"
    je F2MngCheck
    cmp dword [rbx],0x53455023    ; "#PES"
    je F2Pes
    cmp dword [rbx],0x43455023    ; "#PEC"
    je F2Pes
    cmp r13,4096
    jb F2TryPesLa
    cmp dword [rbx+2048],0x5F444350 ; "PCD_"
    je F2Pcd
F2TryPesLa:
    cmp word [rbx],0x414C         ; "LA" + ':' verifie dans F2Pes
    je F2PesLaCheck
F2TryPict:
    jmp F2Pict                    ; detection PICT ou retour 4
F2MngCheck:
    cmp r13,8
    jb F2Fail
    cmp dword [rbx+4],0x0A1A0A0D
    jne F2Fail
    jmp F2Mng
F2PesLaCheck:
    cmp byte [rbx+2],':'
    jne F2TryPict
    jmp F2Pes

F2Ok:
    mov eax,1
    jmp F2Exit
F2Fail:
    call F2SetDetail
    xor eax,eax
    jmp F2Exit
F2Fail0:
    xor eax,eax
    jmp F2Exit
F2NoDecoder:
    mov qword [rbp-F2_FMTID],0
    mov qword [rbp-F2_SUBCTX],0
    call F2SetDetail
    mov eax,4
F2Exit:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbx
    leave
    ret

; External validated BC payload (KTX/PVR): no synthetic DDS copy.
; rcx=payload, rdx=exact level bytes, r8=height<<32|width, r9=info,
; [rsp+40]=kind 1/2/3/4/5/7/8/9/10 (8/9 signed, 10 opaque BC1). All container parsing and alpha semantics
; remain in the caller. Reuse exactly the DDS pixel pipeline.
DecodeBcBlocksNative:
    push rbp
    mov rbp,rsp
    sub rsp,512
    push rbx
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    mov [rbp-F2_BUF],rcx
    mov [rbp-F2_LEN],rdx
    mov [rbp-F2_INFO],r9
    mov rbx,rcx
    mov r13,rdx
    mov r12,r9
    test rcx,rcx
    jz F2Fail0
    test r9,r9
    jz F2Fail0
    mov eax,r8d
    mov [rbp-F2_W],rax
    shr r8,32
    mov [rbp-F2_H],r8
    mov qword [rbp-F2_FMTID],2
    mov eax,[rbp+48]
    mov [rbp-F2_SUBCTX],rax
    mov qword [rbp-F2_T3],0
    mov qword [rbp-F2_T28],1 ; straight alpha
    mov qword [rbp-F2_T27],0 ; unsigned BC4/5
    cmp eax,10
    jne .rgtc
    mov eax,1
    mov qword [rbp-F2_T28],3 ; BC1 RGB opaque even index3
    jmp .kind
.rgtc:
    cmp eax,8
    je .signed
    cmp eax,9
    jne .kind
.signed:
    sub eax,4
    mov qword [rbp-F2_T27],1
.kind:
    mov [rbp-F2_T1],rax
    mov qword [rbp-F2_T2],16
    cmp eax,1
    je .small
    cmp eax,4
    jne .large
.small:
    mov qword [rbp-F2_T2],8
    jmp .havekind
.large:
    cmp eax,2
    je .havekind
    cmp eax,3
    je .havekind
    cmp eax,5
    je .havekind
    cmp eax,7
    jne F2Fail
.havekind:
    mov rcx,r9
    call BudgetInit
    jmp F2DdsBcSetup

; ================================================================== HDR
; T1=Da T2=Db T3=axeA(0=X,1=Y) T4=signeA T5=signeB T6=xyze
; T7=run restant (ancien RLE) T8=pixel precedent T9=canal T10=rempli
F2Hdr:
    mov qword [rbp-F2_FMTID],1
    mov qword [rbp-F2_SUBCTX],2
    mov qword [rbp-F2_T6],0
    mov qword [rbp-F2_POS],0
    mov qword [rbp-F2_T7],0
    mov qword [rbp-F2_T8],0
    mov qword [rbp-F2_T20],0      ; FORMAT vu
    mov qword [rbp-F2_T21],0      ; lignes
    mov qword [rbp-F2_T19],0      ; pixel precedent vu
F2HdrLine:
    ; trouver fin de ligne depuis POS, borne 1 Mio d'en-tete
    mov rax,[rbp-F2_POS]
    cmp rax,1048576
    jae F2Fail
    cmp rax,r13
    jae F2Fail
    inc qword [rbp-F2_T21]
    cmp qword [rbp-F2_T21],4096
    ja F2Fail
    mov rdx,16384
    call F2Charge
    test eax,eax
    jz F2Exit                     ; eax=0, detail 33
    mov rcx,[rbp-F2_POS]          ; debut ligne
    mov r8,rcx
F2HdrScan:
    cmp r8,r13
    jae F2Fail
    cmp byte [rbx+r8],10
    je F2HdrEol
    inc r8
    mov rax,r8
    sub rax,rcx
    cmp rax,8192
    ja F2Fail
    jmp F2HdrScan
F2HdrEol:
    mov rax,r8
    sub rax,rcx                   ; longueur ligne sans \n
    test rax,rax
    jz F2HdrResol                 ; ligne vide : resolution suit
    cmp rax,1
    jne F2HdrNotEmptyCr
    cmp byte [rbx+rcx],13
    je F2HdrResol
F2HdrNotEmptyCr:
    ; FORMAT= ?
    cmp rax,18
    jb F2HdrNextLine
    cmp dword [rbx+rcx],0x4D524F46 ; "FORM"
    jne F2HdrNextLine
    cmp word [rbx+rcx+4],0x5441   ; "AT"
    jne F2HdrNextLine
    cmp byte [rbx+rcx+6],'='
    jne F2HdrNextLine
    ; "32-bit_rle_" a +7 (11 car.) puis rgbe/xyze
    cmp dword [rbx+rcx+7],0x622D3233  ; "32-b"
    jne F2Fail
    ; "it_" : comparaison 3 octets via masque
    mov edx,[rbx+rcx+11]
    and edx,0x00FFFFFF
    cmp edx,0x5F7469              ; "it_"
    jne F2Fail
    cmp dword [rbx+rcx+14],0x5F656C72 ; "rle_"
    jne F2Fail
    cmp dword [rbx+rcx+18],0x65626772 ; "rgbe"
    je F2HdrFmtRgbe
    cmp dword [rbx+rcx+18],0x657A7978 ; "xyze"
    jne F2Fail
    mov qword [rbp-F2_T6],1
    mov qword [rbp-F2_SUBCTX],1
F2HdrFmtRgbe:
    mov qword [rbp-F2_T20],1
F2HdrNextLine:
    lea rax,[r8+1]
    mov [rbp-F2_POS],rax
    jmp F2HdrLine
F2HdrResol:
    lea rax,[r8+1]
    mov [rbp-F2_POS],rax
    mov qword [rbp-F2_SUBCTX],3
    ; parse axe A puis B : [+-][XY] espace nombre
    mov rcx,[rbp-F2_POS]
    lea r10,[rbp-F2_T3]           ; destinations axe/signe/dim A
    lea r11,[rbp-F2_T4]
    lea r9,[rbp-F2_T1]
    call F2HdrAxis
    test eax,eax
    jz F2Fail
    mov [rbp-F2_POS],rcx
    ; espace(s)
    call F2HdrSpaces
    test eax,eax
    jz F2Fail
    mov [rbp-F2_POS],rcx
    lea r10,[rbp-F2_T22]          ; axe B temporaire
    lea r11,[rbp-F2_T5]
    lea r9,[rbp-F2_T2]
    call F2HdrAxis
    test eax,eax
    jz F2Fail
    mov [rbp-F2_POS],rcx
    mov rax,[rbp-F2_T22]
    cmp rax,[rbp-F2_T3]
    je F2Fail                     ; axes identiques
    ; fin de ligne resolution
    mov rcx,[rbp-F2_POS]
F2HdrResolEol:
    cmp rcx,r13
    jae F2Fail
    cmp byte [rbx+rcx],10
    je F2HdrResolDone
    cmp byte [rbx+rcx],' '
    je F2HdrResolSkip
    cmp byte [rbx+rcx],13
    jne F2Fail
F2HdrResolSkip:
    inc rcx
    jmp F2HdrResolEol
F2HdrResolDone:
    inc rcx
    mov [rbp-F2_POS],rcx
    ; W/H selon axe A
    cmp qword [rbp-F2_T3],1       ; A=Y ?
    je F2HdrAY
    mov rax,[rbp-F2_T1]           ; A=X : W=Da, H=Db
    mov [rbp-F2_W],rax
    mov rax,[rbp-F2_T2]
    mov [rbp-F2_H],rax
    jmp F2HdrSetup
F2HdrAY:
    mov rax,[rbp-F2_T2]
    mov [rbp-F2_W],rax
    mov rax,[rbp-F2_T1]
    mov [rbp-F2_H],rax
F2HdrSetup:
    mov rax,[rbp-F2_T6]
    mov [rbp-F2_SUBCTX],rax       ; contexte 0 rgbe / 1 xyze
    mov rdx,[rbp-F2_T2]
    shl rdx,2
    add rdx,64
    mov ecx,'H'
    call F2Setup
    cmp eax,1
    jne F2Exit
    mov qword [rbp-F2_Y],0        ; scanline s
F2HdrScanline:
    mov rax,[rbp-F2_Y]
    cmp rax,[rbp-F2_T1]
    jae F2Ok
    mov rdx,[rbp-F2_T2]
    shr rdx,4
    add rdx,256
    call F2Charge
    test eax,eax
    jz F2Exit
    ; RLE nouveau ?
    cmp qword [rbp-F2_T2],8
    jb F2HdrFlat
    cmp qword [rbp-F2_T2],32767
    ja F2HdrFlat
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+4]
    cmp rax,r13
    ja F2Fail
    cmp byte [rbx+rcx],2
    jne F2HdrFlat
    cmp byte [rbx+rcx+1],2
    jne F2HdrFlat
    cmp byte [rbx+rcx+2],0x80
    jae F2HdrFlat                 ; ancien RLE / plat
    movzx eax,byte [rbx+rcx+2]
    shl eax,8
    movzx edx,byte [rbx+rcx+3]
    or eax,edx
    cmp rax,[rbp-F2_T2]
    jne F2Fail
    add qword [rbp-F2_POS],4
    mov qword [rbp-F2_T9],0       ; canal
F2HdrChan:
    cmp qword [rbp-F2_T9],4
    jae F2HdrScatter
    mov qword [rbp-F2_T10],0      ; rempli
F2HdrRle:
    mov rax,[rbp-F2_T10]
    cmp rax,[rbp-F2_T2]
    jae F2HdrChanNext
    mov rcx,[rbp-F2_POS]
    cmp rcx,r13
    jae F2Fail
    movzx eax,byte [rbx+rcx]
    inc qword [rbp-F2_POS]
    cmp eax,128
    ja F2HdrRun
    ; litteral eax octets (0 tolere ? non : compte 0 = invalide)
    test eax,eax
    jz F2Fail
    mov rdx,[rbp-F2_T10]
    add rdx,rax
    cmp rdx,[rbp-F2_T2]
    ja F2Fail
    mov rcx,[rbp-F2_POS]
    add rcx,rax
    cmp rcx,r13
    ja F2Fail
    ; copie vers work[canal*Db+rempli]
    mov rsi,[rbp-F2_POS]
    add rsi,rbx
    mov rdi,[rbp-F2_T9]
    imul rdi,[rbp-F2_T2]
    add rdi,[rbp-F2_T10]
    add rdi,r15
    mov rcx,rax
    rep movsb
    add [rbp-F2_POS],rax
    add [rbp-F2_T10],rax
    jmp F2HdrRle
F2HdrRun:
    sub eax,128                   ; repetitions
    mov rdx,[rbp-F2_T10]
    add rdx,rax
    cmp rdx,[rbp-F2_T2]
    ja F2Fail
    mov rcx,[rbp-F2_POS]
    cmp rcx,r13
    jae F2Fail
    movzx edx,byte [rbx+rcx]
    inc qword [rbp-F2_POS]
    mov [rbp-F2_T11],rax          ; repetitions
    mov rdi,[rbp-F2_T9]
    imul rdi,[rbp-F2_T2]
    add rdi,[rbp-F2_T10]
    add rdi,r15
    mov rcx,rax
    mov eax,edx
    rep stosb
    mov rax,[rbp-F2_T11]
    add [rbp-F2_T10],rax
    jmp F2HdrRle
F2HdrChanNext:
    inc qword [rbp-F2_T9]
    jmp F2HdrChan
F2HdrFlat:
    ; plat / ancien RLE : remplir les 4 plans pixel par pixel
    mov qword [rbp-F2_X],0
F2HdrFlatPx:
    mov rax,[rbp-F2_X]
    cmp rax,[rbp-F2_T2]
    jae F2HdrScatter
    cmp qword [rbp-F2_T7],0
    je F2HdrFlatRead
    dec qword [rbp-F2_T7]
    mov eax,[rbp-F2_T8]
    jmp F2HdrFlatStore
F2HdrFlatRead:
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+4]
    cmp rax,r13
    ja F2Fail
    mov eax,[rbx+rcx]
    add qword [rbp-F2_POS],4
    cmp eax,0x00010101            ; octets 1,1,1,n (n en octet haut)
    jb F2HdrFlatNormal
    mov edx,eax
    and edx,0x00FFFFFF
    cmp edx,0x00010101
    jne F2HdrFlatNormal
    ; marqueur repetition : n = octet 3, pixel precedent requis
    cmp qword [rbp-F2_T19],0
    je F2Fail
    shr eax,24
    test eax,eax
    jz F2Fail
    mov [rbp-F2_T7],rax
    dec qword [rbp-F2_T7]
    mov eax,[rbp-F2_T8]
    jmp F2HdrFlatStore
F2HdrFlatNormal:
    mov [rbp-F2_T8],eax
    mov qword [rbp-F2_T19],1
F2HdrFlatStore:
    ; eax = R | G<<8 | B<<16 | E<<24 -> plans
    mov rcx,[rbp-F2_X]
    mov [r15+rcx],al
    shr eax,8
    mov rdx,[rbp-F2_T2]
    lea rdi,[r15+rdx]
    mov [rdi+rcx],al
    shr eax,8
    lea rdi,[r15+rdx*2]
    mov [rdi+rcx],al
    shr eax,8
    lea rdi,[r15+rdx*2]
    add rdi,rdx
    mov [rdi+rcx],al
    inc qword [rbp-F2_X]
    jmp F2HdrFlatPx
F2HdrScatter:
    mov qword [rbp-F2_X],0
F2HdrScatterPx:
    mov rax,[rbp-F2_X]
    cmp rax,[rbp-F2_T2]
    jae F2HdrScanNext
    ; coordonnees : cb selon signeB, ca selon signeA
    mov rcx,rax                   ; cb = i si signeB>0
    cmp qword [rbp-F2_T5],0
    jg F2HdrCbOk
    mov rcx,[rbp-F2_T2]
    dec rcx
    sub rcx,rax
F2HdrCbOk:
    mov rdx,[rbp-F2_Y]            ; ca = s si signeA<0
    cmp qword [rbp-F2_T4],0
    jl F2HdrCaOk
    mov rdx,[rbp-F2_T1]
    dec rdx
    sub rdx,[rbp-F2_Y]
F2HdrCaOk:
    cmp qword [rbp-F2_T3],1       ; A=Y : x=cb y=ca
    je F2HdrXY1
    mov r8,rdx                    ; x=ca
    mov r9,rcx                    ; y=cb
    jmp F2HdrXYDone
F2HdrXY1:
    mov r8,rcx
    mov r9,rdx
F2HdrXYDone:
    mov rax,r9
    imul rax,[rbp-F2_W]
    add rax,r8
    lea rdi,[r14+rax*4]           ; destination BGRA
    mov rcx,[rbp-F2_X]
    mov rdx,[rbp-F2_T2]
    lea rsi,[r15+rdx*2]
    add rsi,rdx                   ; plan E
    movzx r10d,byte [rsi+rcx]     ; exposant
    ; B
    lea rsi,[r15+rdx*2]
    movzx eax,byte [rsi+rcx]
    mov edx,r10d
    call F2RgbeConv
    mov [rdi],al
    ; G (rcx ecrase par F2RgbeConv : recharger l'index)
    mov rcx,[rbp-F2_X]
    mov rdx,[rbp-F2_T2]
    lea rsi,[r15+rdx]
    movzx eax,byte [rsi+rcx]
    mov edx,r10d
    call F2RgbeConv
    mov [rdi+1],al
    ; R
    mov rcx,[rbp-F2_X]
    movzx eax,byte [r15+rcx]
    mov edx,r10d
    call F2RgbeConv
    mov [rdi+2],al
    mov byte [rdi+3],255
    inc qword [rbp-F2_X]
    jmp F2HdrScatterPx
F2HdrScanNext:
    inc qword [rbp-F2_Y]
    jmp F2HdrScanline

; F2HdrAxis(rcx=pos, r10=&axe, r11=&signe, r9=&dim) -> eax 1/0,
; rcx avance apres le nombre. Preserve rbx,r12-r15,rbp.
F2HdrAxis:
    lea rax,[rcx+4]
    cmp rax,r13
    ja F2HdrAxisBad
    movzx eax,byte [rbx+rcx]
    cmp eax,'-'
    je F2HdrAxisNeg
    cmp eax,'+'
    jne F2HdrAxisBad
    mov qword [r11],1
    jmp F2HdrAxisLetter
F2HdrAxisNeg:
    mov qword [r11],-1
F2HdrAxisLetter:
    movzx eax,byte [rbx+rcx+1]
    cmp eax,'X'
    je F2HdrAxisX
    cmp eax,'Y'
    jne F2HdrAxisBad
    mov qword [r10],1
    jmp F2HdrAxisSpace
F2HdrAxisX:
    mov qword [r10],0
F2HdrAxisSpace:
    add rcx,2
    cmp byte [rbx+rcx],' '
    jne F2HdrAxisBad
    inc rcx
    ; nombre decimal
    xor eax,eax
    xor edx,edx                   ; chiffres vus
F2HdrAxisNum:
    cmp rcx,r13
    jae F2HdrAxisNumDone
    movzx r8d,byte [rbx+rcx]
    cmp r8d,'0'
    jb F2HdrAxisNumDone
    cmp r8d,'9'
    ja F2HdrAxisNumDone
    imul rax,10
    lea rax,[rax+r8-48]
    cmp rax,1048576
    ja F2HdrAxisBad
    inc rcx
    inc edx
    jmp F2HdrAxisNum
F2HdrAxisNumDone:
    test edx,edx
    jz F2HdrAxisBad
    test rax,rax
    jz F2HdrAxisBad
    mov [r9],rax
    mov eax,1
    ret
F2HdrAxisBad:
    xor eax,eax
    ret

; F2HdrSpaces(rcx=pos) -> eax 1 si au moins un espace, rcx avance
F2HdrSpaces:
    xor eax,eax
F2HdrSpacesLoop:
    cmp rcx,r13
    jae F2HdrSpacesDone
    cmp byte [rbx+rcx],' '
    jne F2HdrSpacesDone
    inc rcx
    mov eax,1
    jmp F2HdrSpacesLoop
F2HdrSpacesDone:
    ret

; F2RgbeConv(eax=mantisse, edx=exposant) -> eax 0..255
; v = clamp(mantisse * 2^(e-128)), arrondi en decalage droite.
; Ecrase rax,rcx,rdx.
F2RgbeConv:
    test eax,eax
    jz F2RgbeZero
    test edx,edx
    jz F2RgbeZero
    mov ecx,edx
    sub ecx,128                   ; decalage signe
    test ecx,ecx
    js F2RgbeRight
    cmp ecx,8
    jae F2Rgbe255
    shl eax,cl
    cmp eax,255
    jbe F2RgbeDone
F2Rgbe255:
    mov eax,255
F2RgbeDone:
    ret
F2RgbeRight:
    neg ecx                       ; k = 128-e
    cmp ecx,8
    ja F2RgbeZero
    mov edx,1
    dec ecx
    shl edx,cl                    ; 1<<(k-1)
    inc ecx
    add eax,edx
    shr eax,cl
    ret
F2RgbeZero:
    xor eax,eax
    ret

; ================================================================== DDS
; T1=type (0 masques,1 BC1,2 BC2,3 BC3,4 BC4,5 BC5,6 A8)
; T2=taille bloc ou octets/px, T3=offset donnees, T4=pitch
; masques : T10..T13 masques R,G,B,A ; T14..T17 decalages ;
; T18..T21 bits. Palette BC locale rbp-368 (4 dwords),
; alpha BC rbp-384 (8 o), alpha2 rbp-392 (8 o).
F2Dds:
    mov qword [rbp-F2_T27],0 ; unsigned BC4/5
    mov qword [rbp-F2_T28],0 ; historical DDS BC1 alpha interpretation
    mov qword [rbp-F2_FMTID],2
    mov qword [rbp-F2_SUBCTX],0xF0
    cmp r13,128
    jb F2Fail
    cmp dword [rbx+4],124         ; dwSize
    jne F2Fail
    cmp dword [rbx+76],32         ; pf dwSize
    jne F2Fail
    mov eax,[rbx+16]              ; largeur
    mov [rbp-F2_W],rax
    mov eax,[rbx+12]              ; hauteur
    mov [rbp-F2_H],rax
    mov qword [rbp-F2_T3],128
    mov eax,[rbx+84]              ; fourcc
    cmp eax,0x30315844            ; "DX10"
    je F2DdsDx10
    test dword [rbx+80],0x4       ; DDPF_FOURCC
    jnz F2DdsFourcc
    jmp F2DdsUncomp
F2DdsDx10:
    cmp r13,148
    jb F2Fail
    mov qword [rbp-F2_T3],148
    mov eax,[rbx+128]             ; dxgiFormat
    mov [rbp-F2_T20],rax
    and eax,0xFF
    mov [rbp-F2_SUBCTX],rax
    mov rax,[rbp-F2_T20]
    cmp eax,71
    je F2DdsKind1
    cmp eax,72
    je F2DdsKind1
    cmp eax,74
    je F2DdsKind2
    cmp eax,75
    je F2DdsKind2
    cmp eax,77
    je F2DdsKind3
    cmp eax,78
    je F2DdsKind3
    cmp eax,80
    je F2DdsKind4
    cmp eax,83
    je F2DdsKind5
    cmp eax,81
    je F2DdsSigned4Dx10
    cmp eax,84
    je F2DdsSigned5Dx10
    cmp eax,28                    ; R8G8B8A8
    je F2DdsDx10Rgba
    cmp eax,29
    je F2DdsDx10Rgba
    cmp eax,87                    ; B8G8R8A8
    je F2DdsDx10Bgra
    cmp eax,91                    ; B8G8R8A8_UNORM_SRGB
    je F2DdsDx10Bgra
    cmp eax,88                    ; B8G8R8X8_UNORM
    je F2DdsDx10Bgrx
    cmp eax,93                    ; B8G8R8X8_UNORM_SRGB; 92 is TYPELESS
    je F2DdsDx10Bgrx
    cmp eax,61                    ; R8
    je F2DdsDx10R8
    cmp eax,49                    ; R8G8
    je F2DdsDx10Rg8
    cmp eax,65                    ; A8
    je F2DdsKind6
    cmp eax,98                    ; BC7 UNORM
    je F2DdsKind7
    cmp eax,99                    ; BC7 UNORM SRGB
    je F2DdsKind7
    jmp F2Fail                    ; BC6H, autres
F2DdsSigned4Dx10:
    call F2DdsValidateSignedDx10
    jmp F2DdsSigned4
F2DdsSigned5Dx10:
    call F2DdsValidateSignedDx10
    jmp F2DdsSigned5
; Failure jumps through a helper return address: discard it to preserve
; F2Exit's fixed-frame stack.
F2DdsValidateSignedDx10:
    test dword [rbx+80],4
    jz .bad
    cmp dword [rbx+132],3
    jne .bad
    cmp dword [rbx+136],0
    jne .bad
    cmp dword [rbx+140],1
    jne .bad
    cmp dword [rbx+144],4
    ja .bad
    jmp .check2d
.bad:
    add rsp,8
    jmp F2Fail
.check2d:
    cmp dword [rbx+24],1
    ja .bad
    test dword [rbx+112],0x0020fe00
    jnz .bad
    ret
F2DdsSigned4:
    call F2DdsValidateSignedDx10.check2d
    mov qword [rbp-F2_T27],1
    jmp F2DdsKind4
F2DdsSigned5:
    call F2DdsValidateSignedDx10.check2d
    mov qword [rbp-F2_T27],1
    jmp F2DdsKind5
F2DdsKind7:
    ; New BC7 subset only: ordinary 2D single texture. Premultiplied and
    ; custom alpha modes are refused rather than displayed incorrectly.
    test dword [rbx+80],4
    jz F2Fail
    cmp dword [rbx+132],3
    jne F2Fail
    cmp dword [rbx+136],0
    jne F2Fail
    cmp dword [rbx+140],1
    jne F2Fail
    cmp dword [rbx+24],1
    ja F2Fail
    test dword [rbx+112],0x0020fe00
    jnz F2Fail
    mov eax,[rbx+144]
    cmp eax,3
    ja F2Fail
    cmp eax,2
    je F2Fail
    mov [rbp-F2_T28],rax ; alpha declaration, 0 unknown, 1 straight, 3 opaque
    mov qword [rbp-F2_T1],7
    mov qword [rbp-F2_T2],16
    jmp F2DdsBcSetup
F2DdsDx10Rgba:
    mov qword [rbp-F2_T10],0x000000FF
    mov qword [rbp-F2_T11],0x0000FF00
    mov qword [rbp-F2_T12],0x00FF0000
    mov dword [rbp-F2_T13],0xFF000000
    mov dword [rbp-F2_T13+4],0
    mov qword [rbp-F2_T2],4
    jmp F2DdsMaskSetup
F2DdsDx10Bgra:
    mov qword [rbp-F2_T10],0x00FF0000
    mov qword [rbp-F2_T11],0x0000FF00
    mov qword [rbp-F2_T12],0x000000FF
    mov dword [rbp-F2_T13],0xFF000000
    mov dword [rbp-F2_T13+4],0
    mov qword [rbp-F2_T2],4
    jmp F2DdsMaskSetup
F2DdsDx10Bgrx:
    mov qword [rbp-F2_T10],0x00FF0000
    mov qword [rbp-F2_T11],0x0000FF00
    mov qword [rbp-F2_T12],0x000000FF
    mov qword [rbp-F2_T13],0
    mov qword [rbp-F2_T2],4
    jmp F2DdsMaskSetup
F2DdsDx10R8:
    mov qword [rbp-F2_T10],0xFF
    mov qword [rbp-F2_T11],0xFF
    mov qword [rbp-F2_T12],0xFF
    mov qword [rbp-F2_T13],0
    mov qword [rbp-F2_T2],1
    jmp F2DdsMaskSetup
F2DdsDx10Rg8:
    mov qword [rbp-F2_T10],0x00FF
    mov qword [rbp-F2_T11],0xFF00
    mov qword [rbp-F2_T12],0
    mov qword [rbp-F2_T13],0
    mov qword [rbp-F2_T2],2
    jmp F2DdsMaskSetup
F2DdsFourcc:
    cmp eax,0x31545844            ; DXT1
    je F2DdsKind1
    cmp eax,0x32545844            ; DXT2
    je F2DdsKind2
    cmp eax,0x33545844            ; DXT3
    je F2DdsKind2
    cmp eax,0x34545844            ; DXT4
    je F2DdsKind3
    cmp eax,0x35545844            ; DXT5
    je F2DdsKind3
    cmp eax,0x31495441            ; ATI1
    je F2DdsKind4
    cmp eax,0x55344342            ; BC4U
    je F2DdsKind4
    cmp eax,0x32495441            ; ATI2
    je F2DdsKind5
    cmp eax,0x55354342            ; BC5U
    je F2DdsKind5
    cmp eax,'BC4S'
    je F2DdsSigned4
    cmp eax,'BC5S'
    je F2DdsSigned5
    jmp F2Fail
F2DdsKind1:
    mov qword [rbp-F2_T1],1
    mov qword [rbp-F2_T2],8
    cmp qword [rbp-F2_T3],128
    jne F2DdsBcSetup
    mov qword [rbp-F2_SUBCTX],1
    jmp F2DdsBcSetup
F2DdsKind2:
    mov qword [rbp-F2_T1],2
    mov qword [rbp-F2_T2],16
    cmp qword [rbp-F2_T3],128
    jne F2DdsBcSetup
    mov qword [rbp-F2_SUBCTX],2
    jmp F2DdsBcSetup
F2DdsKind3:
    mov qword [rbp-F2_T1],3
    mov qword [rbp-F2_T2],16
    cmp qword [rbp-F2_T3],128
    jne F2DdsBcSetup
    mov qword [rbp-F2_SUBCTX],3
    jmp F2DdsBcSetup
F2DdsKind4:
    mov qword [rbp-F2_T1],4
    mov qword [rbp-F2_T2],8
    cmp qword [rbp-F2_T3],128
    jne F2DdsBcSetup
    mov qword [rbp-F2_SUBCTX],4
    jmp F2DdsBcSetup
F2DdsKind5:
    mov qword [rbp-F2_T1],5
    mov qword [rbp-F2_T2],16
    cmp qword [rbp-F2_T3],128
    jne F2DdsBcSetup
    mov qword [rbp-F2_SUBCTX],5
    jmp F2DdsBcSetup
F2DdsKind6:
    mov qword [rbp-F2_T1],6
    mov qword [rbp-F2_T2],1
    jmp F2DdsMaskSetup
F2DdsUncomp:
    mov eax,[rbx+88]              ; RGBBitCount
    mov [rbp-F2_SUBCTX],rax
    cmp eax,8
    je F2DdsBppOk
    cmp eax,16
    je F2DdsBppOk
    cmp eax,24
    je F2DdsBppOk
    cmp eax,32
    jne F2Fail
F2DdsBppOk:
    shr eax,3
    mov [rbp-F2_T2],rax           ; octets/px
    test dword [rbx+80],0x20000   ; DDPF_LUMINANCE
    jnz F2DdsLum
    test dword [rbx+80],0x2       ; DDPF_ALPHA (A8 seul)
    jz F2DdsRgbMasks
    test dword [rbx+80],0x40      ; DDPF_RGB present aussi ?
    jnz F2DdsRgbMasks
    cmp qword [rbp-F2_T2],1
    jne F2Fail
    mov qword [rbp-F2_T1],6
    jmp F2DdsMaskSetup
F2DdsLum:
    mov eax,[rbx+92]
    mov [rbp-F2_T10],rax
    mov [rbp-F2_T11],rax
    mov [rbp-F2_T12],rax
    mov eax,[rbx+104]
    mov [rbp-F2_T13],rax
    jmp F2DdsMaskSetup
F2DdsRgbMasks:
    mov eax,[rbx+92]
    mov [rbp-F2_T10],rax
    mov eax,[rbx+96]
    mov [rbp-F2_T11],rax
    mov eax,[rbx+100]
    mov [rbp-F2_T12],rax
    mov eax,[rbx+104]
    mov [rbp-F2_T13],rax
    ; masques tous nuls : deviner selon bpp (32 BGRA, 24 BGR,
    ; 16 565, 8 gris) - tolerance fichiers anciens
    mov rax,[rbp-F2_T10]
    or rax,[rbp-F2_T11]
    or rax,[rbp-F2_T12]
    jnz F2DdsMaskSetup
    cmp qword [rbp-F2_T2],4
    je F2DdsGuess32
    cmp qword [rbp-F2_T2],3
    je F2DdsGuess24
    cmp qword [rbp-F2_T2],2
    je F2DdsGuess16
    mov qword [rbp-F2_T10],0xFF
    mov qword [rbp-F2_T11],0xFF
    mov qword [rbp-F2_T12],0xFF
    jmp F2DdsMaskSetup
F2DdsGuess32:
    mov qword [rbp-F2_T10],0x00FF0000
    mov qword [rbp-F2_T11],0x0000FF00
    mov qword [rbp-F2_T12],0x000000FF
    mov dword [rbp-F2_T13],0xFF000000
    mov dword [rbp-F2_T13+4],0
    jmp F2DdsMaskSetup
F2DdsGuess24:
    mov qword [rbp-F2_T10],0xFF0000
    mov qword [rbp-F2_T11],0x00FF00
    mov qword [rbp-F2_T12],0x0000FF
    jmp F2DdsMaskSetup
F2DdsGuess16:
    mov qword [rbp-F2_T10],0xF800
    mov qword [rbp-F2_T11],0x07E0
    mov qword [rbp-F2_T12],0x001F
F2DdsMaskSetup:
    cmp qword [rbp-F2_T1],6
    je F2DdsPitch
    mov qword [rbp-F2_T1],0
    ; decalages/bits par masque, contiguite verifiee
    lea r10,[rbp-F2_T10]
    lea r11,[rbp-F2_T14]
    lea r9,[rbp-F2_T18]
    mov qword [rbp-F2_T24],0
F2DdsMaskLoop:
    cmp qword [rbp-F2_T24],4
    jae F2DdsMaskDone
    mov rax,[r10]
    test rax,rax
    jz F2DdsMaskZero
    tzcnt rcx,rax
    mov [r11],rcx
    shr rax,cl
    ; rax = 2^bits-1 si contigu
    lea rcx,[rax+1]
    mov rdx,rcx
    dec rdx
    and rdx,rcx
    jnz F2Fail                    ; masque non contigu
    popcnt rcx,rax
    mov [r9],rcx
    jmp F2DdsMaskNext
F2DdsMaskZero:
    mov qword [r11],0
    mov qword [r9],0
F2DdsMaskNext:
    sub r10,8
    sub r11,8                     ; T14,T15.. adresses decroissantes
    sub r9,8
    inc qword [rbp-F2_T24]
    jmp F2DdsMaskLoop
F2DdsMaskDone:
    mov rax,[rbp-F2_T10]
    or rax,[rbp-F2_T11]
    or rax,[rbp-F2_T12]
    jz F2Fail
F2DdsPitch:
    mov rax,[rbp-F2_W]
    imul rax,[rbp-F2_T2]          ; ligne minimale
    mov [rbp-F2_T4],rax
    cmp qword [rbp-F2_T3],128
    jne F2DdsDataCheck
    test dword [rbx+8],0x8        ; DDSD_PITCH
    jz F2DdsDataCheck
    mov eax,[rbx+20]
    cmp rax,[rbp-F2_T4]
    jb F2DdsDataCheck
    cmp rax,16777216
    ja F2Fail
    mov [rbp-F2_T4],rax
F2DdsDataCheck:
    ; donnees requises : pitch*(H-1)+ligneMin (H>=1 verifie au setup,
    ; mais borne fichier avant setup : H=0 -> echec propre ici)
    cmp qword [rbp-F2_H],0
    je F2Fail
    cmp qword [rbp-F2_W],0
    je F2Fail
    cmp qword [rbp-F2_W],262144
    ja F2Fail
    cmp qword [rbp-F2_H],262144
    ja F2Fail
    mov rax,[rbp-F2_H]
    dec rax
    imul rax,[rbp-F2_T4]
    mov rcx,[rbp-F2_W]
    imul rcx,[rbp-F2_T2]
    add rax,rcx
    add rax,[rbp-F2_T3]
    cmp rax,r13
    ja F2Fail
    xor edx,edx                   ; work 0
    mov ecx,'X'
    call F2Setup
    cmp eax,1
    jne F2Exit
    mov qword [rbp-F2_Y],0
F2DdsRow:
    mov rax,[rbp-F2_Y]
    cmp rax,[rbp-F2_H]
    jae F2Ok
    mov rdx,[rbp-F2_W]
    shr rdx,4
    add rdx,128
    call F2Charge
    test eax,eax
    jz F2Exit
    mov qword [rbp-F2_X],0
F2DdsPx:
    mov rax,[rbp-F2_X]
    cmp rax,[rbp-F2_W]
    jae F2DdsRowNext
    mov rcx,[rbp-F2_Y]
    imul rcx,[rbp-F2_T4]
    add rcx,[rbp-F2_T3]
    mov rax,[rbp-F2_X]
    imul rax,[rbp-F2_T2]
    add rcx,rax                   ; offset pixel
    cmp qword [rbp-F2_T2],4
    je F2DdsLoad4
    cmp qword [rbp-F2_T2],3
    je F2DdsLoad3
    cmp qword [rbp-F2_T2],2
    je F2DdsLoad2
    movzx eax,byte [rbx+rcx]
    jmp F2DdsLoaded
F2DdsLoad4:
    mov eax,[rbx+rcx]
    jmp F2DdsLoaded
F2DdsLoad3:
    movzx eax,word [rbx+rcx]
    movzx edx,byte [rbx+rcx+2]
    shl edx,16
    or eax,edx
    jmp F2DdsLoaded
F2DdsLoad2:
    movzx eax,word [rbx+rcx]
F2DdsLoaded:
    mov [rbp-F2_T24],rax          ; pixel brut
    mov rax,[rbp-F2_Y]
    imul rax,[rbp-F2_W]
    add rax,[rbp-F2_X]
    lea rdi,[r14+rax*4]
    cmp qword [rbp-F2_T1],6
    je F2DdsA8
    ; B (masque T12), G (T11), R (T10), A (T13)
    mov eax,[rbp-F2_T24]
    mov rcx,[rbp-F2_T12]
    mov rdx,[rbp-F2_T16]
    mov r8,[rbp-F2_T20]           ; bits B
    push rdi
    call F2MaskVal
    pop rdi
    mov [rdi],al
    mov eax,[rbp-F2_T24]
    mov rcx,[rbp-F2_T11]
    mov rdx,[rbp-F2_T15]
    mov r8,[rbp-F2_T19]
    push rdi
    call F2MaskVal
    pop rdi
    mov [rdi+1],al
    mov eax,[rbp-F2_T24]
    mov rcx,[rbp-F2_T10]
    mov rdx,[rbp-F2_T14]
    mov r8,[rbp-F2_T18]
    push rdi
    call F2MaskVal
    pop rdi
    mov [rdi+2],al
    cmp qword [rbp-F2_T13],0
    je F2DdsAlpha255
    mov eax,[rbp-F2_T24]
    mov rcx,[rbp-F2_T13]
    mov rdx,[rbp-F2_T17]
    mov r8,[rbp-F2_T21]
    push rdi
    call F2MaskVal
    pop rdi
    mov [rdi+3],al
    jmp F2DdsPxNext
F2DdsAlpha255:
    mov byte [rdi+3],255
    jmp F2DdsPxNext
F2DdsA8:
    mov eax,[rbp-F2_T24]
    mov byte [rdi],255
    mov byte [rdi+1],255
    mov byte [rdi+2],255
    mov [rdi+3],al
F2DdsPxNext:
    inc qword [rbp-F2_X]
    jmp F2DdsPx
F2DdsRowNext:
    inc qword [rbp-F2_Y]
    jmp F2DdsRow

; F2MaskVal(eax=pixel, rcx=masque, rdx=decalage, r8=bits) -> eax 0..255
; masque 0 -> 0. Ecrase rax,rcx,rdx,r8-r11.
F2MaskVal:
    test rcx,rcx
    jz F2MaskZero
    and eax,ecx
    mov rcx,rdx
    shr eax,cl
    cmp r8,8
    je F2MaskDone
    jb F2MaskUp
    mov rcx,r8
    sub rcx,8
    shr eax,cl
    ret
F2MaskUp:
    ; v*255/((1<<bits)-1)
    mov r9d,eax
    mov eax,1
    mov rcx,r8
    shl eax,cl
    dec eax                       ; max
    mov r10d,eax
    mov eax,r9d
    imul eax,255
    xor edx,edx
    div r10d
F2MaskDone:
    ret
F2MaskZero:
    xor eax,eax
    ret

F2DdsBcSetup:
    cmp qword [rbp-F2_W],0
    je F2Fail
    cmp qword [rbp-F2_H],0
    je F2Fail
    cmp qword [rbp-F2_W],262144
    ja F2Fail
    cmp qword [rbp-F2_H],262144
    ja F2Fail
    mov rax,[rbp-F2_W]
    add rax,3
    shr rax,2
    mov [rbp-F2_T10],rax          ; blocs X
    mov rax,[rbp-F2_H]
    add rax,3
    shr rax,2
    mov [rbp-F2_T11],rax          ; blocs Y
    imul rax,[rbp-F2_T10]
    imul rax,[rbp-F2_T2]
    add rax,[rbp-F2_T3]
    cmp rax,r13
    ja F2Fail
    xor edx,edx
    mov ecx,'X'
    call F2Setup
    cmp eax,1
    jne F2Exit
    mov qword [rbp-F2_Y],0        ; bloc Y
F2DdsBcRow:
    mov rax,[rbp-F2_Y]
    cmp rax,[rbp-F2_T11]
    jae F2Ok
    mov rdx,[rbp-F2_T10]
    shl rdx,2
    add rdx,128
    call F2Charge
    test eax,eax
    jz F2Exit
    mov qword [rbp-F2_X],0        ; bloc X
F2DdsBcBlock:
    mov rax,[rbp-F2_X]
    cmp rax,[rbp-F2_T10]
    jae F2DdsBcRowNext
    mov rax,[rbp-F2_Y]
    imul rax,[rbp-F2_T10]
    add rax,[rbp-F2_X]
    imul rax,[rbp-F2_T2]
    add rax,[rbp-F2_T3]
    lea rsi,[rbx+rax]             ; bloc source
    mov [rbp-F2_T20],rsi
    cmp qword [rbp-F2_T1],7
    je F2DdsBc7Block
    cmp qword [rbp-F2_T1],4
    je F2DdsBc4Block
    cmp qword [rbp-F2_T1],5
    je F2DdsBc5Block
    cmp qword [rbp-F2_T1],1
    je F2DdsBc1Block
    cmp qword [rbp-F2_T1],3
    je F2DdsBc3Block
    ; BC2 : alpha nibbles a +0, couleur a +8 forcee 4 couleurs
    lea rcx,[rsi+8]
    mov edx,1
    call F2BcColorPal
    jmp F2DdsBcPixels
F2DdsBc7Block:
    mov rcx,rsi
    lea rdx,[rbp-504] ; 16 BGRA pixels in unused MNG info region
    call DecodeBc7Block
    test eax,eax
    jnz F2DdsBcPixels
    ; Reserved mode in any block invalidates the whole thumbnail.
    call F2SetDetail
    mov eax,4
    jmp F2Exit
F2DdsBc1Block:
    mov rcx,rsi
    xor edx,edx
    call F2BcColorPal
    cmp qword [rbp-F2_T28],3
    jne .pixels
    or dword [rbp-356],0xff000000 ; black index 3 opaque for RGB DXT1
.pixels:
    jmp F2DdsBcPixels
F2DdsBc3Block:
    mov rcx,rsi
    lea rdx,[rbp-384]
    call F2Bc4Vals
    mov rsi,[rbp-F2_T20]
    lea rcx,[rsi+8]
    mov edx,1
    call F2BcColorPal
    jmp F2DdsBcPixels
F2DdsBc4Block:
    mov rcx,rsi
    lea rdx,[rbp-384]
    call F2Bc4PaletteForMode
    jmp F2DdsBcPixels
F2DdsBc5Block:
    mov rcx,rsi
    lea rdx,[rbp-384]
    call F2Bc4PaletteForMode
    mov rsi,[rbp-F2_T20]
    lea rcx,[rsi+8]
    lea rdx,[rbp-392]
    call F2Bc4PaletteForMode
F2DdsBcPixels:
    mov qword [rbp-F2_T21],0      ; i 0..15
F2DdsBcPx:
    cmp qword [rbp-F2_T21],16
    jae F2DdsBcBlockNext
    mov rax,[rbp-F2_T21]
    and eax,3
    mov rcx,[rbp-F2_X]
    shl rcx,2
    add rcx,rax                   ; x
    cmp rcx,[rbp-F2_W]
    jae F2DdsBcPxNext
    mov [rbp-F2_T22],rcx
    mov rax,[rbp-F2_T21]
    shr eax,2
    mov rcx,[rbp-F2_Y]
    shl rcx,2
    add rcx,rax                   ; y
    cmp rcx,[rbp-F2_H]
    jae F2DdsBcPxNext
    imul rcx,[rbp-F2_W]
    add rcx,[rbp-F2_T22]
    lea rdi,[r14+rcx*4]
    mov rsi,[rbp-F2_T20]
    cmp qword [rbp-F2_T1],7
    je F2DdsBc7Px
    cmp qword [rbp-F2_T1],4
    je F2DdsBc4Px
    cmp qword [rbp-F2_T1],5
    je F2DdsBc5Px
    ; index couleur 2 bits : offset indices selon type
    mov rcx,4
    cmp qword [rbp-F2_T1],1
    je F2DdsBcIdx
    mov rcx,12
F2DdsBcIdx:
    mov eax,[rsi+rcx]
    mov rcx,[rbp-F2_T21]
    shl rcx,1
    shr eax,cl
    and eax,3
    lea rcx,[rbp-368]
    mov eax,[rcx+rax*4]
    mov [rdi],eax
    cmp qword [rbp-F2_T1],2
    je F2DdsBc2Alpha
    cmp qword [rbp-F2_T1],3
    je F2DdsBc3Alpha
    jmp F2DdsBcPxNext
F2DdsBc2Alpha:
    mov rax,[rbp-F2_T21]
    shr rax,1
    movzx eax,byte [rsi+rax]
    test qword [rbp-F2_T21],1
    jz F2DdsBc2Lo
    shr eax,4
    jmp F2DdsBc2Store
F2DdsBc2Lo:
    and eax,15
F2DdsBc2Store:
    imul eax,17
    mov [rdi+3],al
    jmp F2DdsBcPxNext
F2DdsBc3Alpha:
    mov rax,[rsi]                 ; 48 bits indices a +2
    shr rax,16
    mov rcx,[rbp-F2_T21]
    lea rcx,[rcx+rcx*2]           ; i*3
    shr rax,cl
    and eax,7
    lea rcx,[rbp-384]
    movzx eax,byte [rcx+rax]
    mov [rdi+3],al
    jmp F2DdsBcPxNext
F2DdsBc7Px:
    mov rcx,[rbp-F2_T21]
    mov eax,[rbp+rcx*4-504]
    cmp qword [rbp-F2_T28],3
    jne .store
    or eax,0xff000000
.store:
    mov [rdi],eax
    jmp F2DdsBcPxNext
F2DdsBc4Px:
    mov rax,[rsi]
    shr rax,16
    mov rcx,[rbp-F2_T21]
    lea rcx,[rcx+rcx*2]
    shr rax,cl
    and eax,7
    lea rcx,[rbp-384]
    movzx eax,byte [rcx+rax]
    mov [rdi],al
    mov [rdi+1],al
    mov [rdi+2],al
    mov byte [rdi+3],255
    jmp F2DdsBcPxNext
F2DdsBc5Px:
    mov rax,[rsi]
    shr rax,16
    mov rcx,[rbp-F2_T21]
    lea rcx,[rcx+rcx*2]
    shr rax,cl
    and eax,7
    lea rcx,[rbp-384]
    movzx eax,byte [rcx+rax]
    mov [rdi+2],al                ; R
    mov rax,[rsi+8]
    shr rax,16
    mov rcx,[rbp-F2_T21]
    lea rcx,[rcx+rcx*2]
    shr rax,cl
    and eax,7
    lea rcx,[rbp-392]
    movzx eax,byte [rcx+rax]
    mov [rdi+1],al                ; G
    mov byte [rdi],0              ; B
    mov byte [rdi+3],255
F2DdsBcPxNext:
    inc qword [rbp-F2_T21]
    jmp F2DdsBcPx
F2DdsBcBlockNext:
    inc qword [rbp-F2_X]
    jmp F2DdsBcBlock
F2DdsBcRowNext:
    inc qword [rbp-F2_Y]
    jmp F2DdsBcRow

F2Bc4PaletteForMode:
    cmp qword [rbp-F2_T27],0
    jne DecodeBc4SignedPalette
    jmp F2Bc4Vals

; F2Bc4Vals(rcx=bloc 8 o, rdx=dest 8 octets) : valeurs BC4/alpha BC3
; Ecrase rax,rcx,rdx,r8-r11. Preserve le reste.
F2Bc4Vals:
    movzx r8d,byte [rcx]          ; a0
    movzx r9d,byte [rcx+1]        ; a1
    mov [rdx],r8b
    mov [rdx+1],r9b
    cmp r8d,r9d
    ja F2Bc4Eight
    ; 6 valeurs : ((5-i)*a0 + i*a1)/5 i=1..4, puis 0,255
    mov r10d,1
F2Bc4SixLoop:
    cmp r10d,5
    jae F2Bc4SixTail
    mov eax,5
    sub eax,r10d
    imul eax,r8d
    mov r11d,r10d
    imul r11d,r9d
    add eax,r11d
    push rdx
    xor edx,edx
    mov r11d,5
    div r11d
    pop rdx
    lea rcx,[r10+1]
    mov [rdx+rcx],al
    inc r10d
    jmp F2Bc4SixLoop
F2Bc4SixTail:
    mov byte [rdx+6],0
    mov byte [rdx+7],255
    ret
F2Bc4Eight:
    mov r10d,1
F2Bc4EightLoop:
    cmp r10d,7
    jae F2Bc4Done
    mov eax,7
    sub eax,r10d
    imul eax,r8d
    mov r11d,r10d
    imul r11d,r9d
    add eax,r11d
    push rdx
    xor edx,edx
    mov r11d,7
    div r11d
    pop rdx
    lea rcx,[r10+1]
    mov [rdx+rcx],al
    inc r10d
    jmp F2Bc4EightLoop
F2Bc4Done:
    ret

; F2BcColorPal(rcx=ptr c0,c1 565, edx=force4) : palette BGRA locale
; rbp-368, 4 dwords. Ecrase rax,rcx,rdx,r8-r11.
F2BcColorPal:
    movzx r8d,word [rcx]          ; c0
    movzx r9d,word [rcx+2]        ; c1
    mov [rbp-F2_T30],rdx          ; force4 (local libre ici)
    mov eax,r8d
    call F2Expand565
    lea rcx,[rbp-368]
    mov [rcx],eax
    mov eax,r9d
    call F2Expand565
    lea rcx,[rbp-368]
    mov [rcx+4],eax
    cmp qword [rbp-F2_T30],0
    jne F2BcPal4
    cmp r8d,r9d
    ja F2BcPal4
    ; 3 couleurs : (c0+c1)/2 par canal, index3 transparent
    lea rcx,[rbp-368]
    mov eax,[rcx]
    mov edx,[rcx+4]
    call F2BcAvg
    lea rcx,[rbp-368]
    mov [rcx+8],eax
    mov dword [rcx+12],0
    ret
F2BcPal4:
    lea rcx,[rbp-368]
    mov eax,[rcx]
    mov edx,[rcx+4]
    call F2BcInterp21             ; (2a+b)/3
    lea rcx,[rbp-368]
    mov [rcx+8],eax
    mov eax,[rcx+4]
    mov edx,[rcx]
    call F2BcInterp21
    lea rcx,[rbp-368]
    mov [rcx+12],eax
    ret

; F2Expand565(eax=565) -> eax BGRA alpha 255, replication bits
F2Expand565:
    mov ecx,eax
    shr ecx,11
    and ecx,31
    mov edx,ecx
    shl edx,3
    shr ecx,2
    or edx,ecx                    ; R8
    mov r10d,edx
    mov ecx,eax
    shr ecx,5
    and ecx,63
    mov edx,ecx
    shl edx,2
    shr ecx,4
    or edx,ecx                    ; G8
    mov r11d,edx
    and eax,31
    mov edx,eax
    shl edx,3
    shr eax,2
    or edx,eax                    ; B8
    mov eax,edx
    shl r11d,8
    or eax,r11d
    shl r10d,16
    or eax,r10d
    or eax,0xFF000000
    ret

; F2BcInterp21(eax=BGRA a, edx=BGRA b) -> eax (2a+b)/3 par canal B,G,R
F2BcInterp21:
    mov r8d,eax
    mov r9d,edx
    xor r10d,r10d                 ; resultat
    xor ecx,ecx                   ; decalage canal
F2BcInterpLoop:
    cmp ecx,24
    jae F2BcInterpDone
    mov eax,r8d
    shr eax,cl
    and eax,0xFF
    lea eax,[rax+rax]
    mov edx,r9d
    shr edx,cl
    and edx,0xFF
    add eax,edx
    push rcx
    xor edx,edx
    mov r11d,3
    div r11d
    pop rcx
    shl eax,cl
    or r10d,eax
    add ecx,8
    jmp F2BcInterpLoop
F2BcInterpDone:
    mov eax,r10d
    or eax,0xFF000000
    ret

; F2BcAvg(eax=BGRA a, edx=BGRA b) -> eax (a+b)/2 par canal
F2BcAvg:
    mov r8d,eax
    mov r9d,edx
    xor r10d,r10d
    xor ecx,ecx
F2BcAvgLoop:
    cmp ecx,24
    jae F2BcAvgDone
    mov eax,r8d
    shr eax,cl
    and eax,0xFF
    mov edx,r9d
    shr edx,cl
    and edx,0xFF
    add eax,edx
    shr eax,1
    shl eax,cl
    or r10d,eax
    add ecx,8
    jmp F2BcAvgLoop
F2BcAvgDone:
    mov eax,r10d
    or eax,0xFF000000
    ret

; ================================================================== PCD
; T1=largeur entree T2=hauteur entree T3=offset T4=orientation
F2Pcd:
    mov qword [rbp-F2_FMTID],3
    mov qword [rbp-F2_SUBCTX],0
    cmp r13,196608+589824
    jae F2PcdBase
    cmp r13,47104+147456
    jae F2PcdBase4
    cmp r13,8192+36864
    jae F2PcdBase16
    jmp F2Fail
F2PcdBase:
    mov qword [rbp-F2_T1],768
    mov qword [rbp-F2_T2],512
    mov qword [rbp-F2_T3],196608
    mov qword [rbp-F2_SUBCTX],0
    jmp F2PcdOrient
F2PcdBase4:
    mov qword [rbp-F2_T1],384
    mov qword [rbp-F2_T2],256
    mov qword [rbp-F2_T3],47104
    mov qword [rbp-F2_SUBCTX],1
    jmp F2PcdOrient
F2PcdBase16:
    mov qword [rbp-F2_T1],192
    mov qword [rbp-F2_T2],128
    mov qword [rbp-F2_T3],8192
    mov qword [rbp-F2_SUBCTX],2
F2PcdOrient:
    movzx eax,byte [rbx+2048+1538]
    and eax,3
    mov [rbp-F2_T4],rax
    cmp eax,1
    je F2PcdSwap
    cmp eax,3
    je F2PcdSwap
    mov rax,[rbp-F2_T1]
    mov [rbp-F2_W],rax
    mov rax,[rbp-F2_T2]
    mov [rbp-F2_H],rax
    jmp F2PcdSetup
F2PcdSwap:
    mov rax,[rbp-F2_T2]
    mov [rbp-F2_W],rax
    mov rax,[rbp-F2_T1]
    mov [rbp-F2_H],rax
F2PcdSetup:
    xor edx,edx
    mov ecx,'K'
    call F2Setup
    cmp eax,1
    jne F2Exit
    mov qword [rbp-F2_Y],0
F2PcdRow:
    mov rax,[rbp-F2_Y]
    cmp rax,[rbp-F2_T2]
    jae F2Ok
    mov rdx,[rbp-F2_T1]
    shr rdx,4
    add rdx,128
    call F2Charge
    test eax,eax
    jz F2Exit
    mov qword [rbp-F2_X],0
F2PcdPx:
    mov rax,[rbp-F2_X]
    cmp rax,[rbp-F2_T1]
    jae F2PcdRowNext
    ; bloc paire de lignes : base + (y/2)*3W
    mov rax,[rbp-F2_Y]
    shr rax,1
    mov rcx,[rbp-F2_T1]
    lea rcx,[rcx+rcx*2]           ; 3W
    imul rax,rcx
    add rax,[rbp-F2_T3]
    lea rsi,[rbx+rax]             ; bloc
    mov rax,[rbp-F2_Y]
    and eax,1
    imul rax,[rbp-F2_T1]
    add rax,[rbp-F2_X]
    movzx r8d,byte [rsi+rax]      ; Y
    mov rax,[rbp-F2_T1]
    lea rax,[rax+rax]             ; 2W
    mov rcx,[rbp-F2_X]
    shr rcx,1
    add rax,rcx
    movzx r9d,byte [rsi+rax]      ; C1
    mov rax,[rbp-F2_T1]
    lea rax,[rax+rax]
    mov rcx,[rbp-F2_T1]
    shr rcx,1
    add rax,rcx
    mov rcx,[rbp-F2_X]
    shr rcx,1
    add rax,rcx
    movzx r10d,byte [rsi+rax]     ; C2
    ; virgule fixe x1024 : L=Y*1391, C1=(c1-156)*2271,
    ; C2=(c2-137)*1865
    mov eax,r8d
    imul eax,1391
    mov r11d,eax                  ; L10
    mov eax,r9d
    sub eax,156
    imul eax,2271
    mov [rbp-F2_T20],rax          ; C1_10 (signe)
    mov eax,r10d
    sub eax,137
    imul eax,1865
    mov [rbp-F2_T21],rax          ; C2_10
    ; destination selon orientation
    mov rax,[rbp-F2_T4]
    cmp rax,1
    je F2PcdRot1
    cmp rax,3
    je F2PcdRot3
    cmp rax,2
    je F2PcdRot2
    mov rcx,[rbp-F2_X]            ; xout
    mov rdx,[rbp-F2_Y]            ; yout
    jmp F2PcdDest
F2PcdRot1:
    ; PIL rotate(90) anti-horaire : xout=y, yout=W-1-x
    mov rcx,[rbp-F2_Y]
    mov rdx,[rbp-F2_T1]
    dec rdx
    sub rdx,[rbp-F2_X]
    jmp F2PcdDest
F2PcdRot3:
    ; horaire : xout=H-1-y, yout=x
    mov rcx,[rbp-F2_T2]
    dec rcx
    sub rcx,[rbp-F2_Y]
    mov rdx,[rbp-F2_X]
    jmp F2PcdDest
F2PcdRot2:
    mov rcx,[rbp-F2_T1]
    dec rcx
    sub rcx,[rbp-F2_X]
    mov rdx,[rbp-F2_T2]
    dec rdx
    sub rdx,[rbp-F2_Y]
F2PcdDest:
    imul rdx,[rbp-F2_W]
    add rdx,rcx
    lea rdi,[r14+rdx*4]
    ; B = (L + C1 + 512) >> 10
    mov eax,r11d
    add eax,[rbp-F2_T20]
    add eax,512
    sar eax,10
    call F2Clamp
    mov [rdi],al
    ; G = (L - 0.194*C1 - 0.509*C2 + 512) >> 10
    mov eax,[rbp-F2_T20]
    imul eax,199
    sar eax,10
    mov edx,eax
    mov eax,[rbp-F2_T21]
    imul eax,521
    sar eax,10
    add edx,eax
    mov eax,r11d
    sub eax,edx
    add eax,512
    sar eax,10
    call F2Clamp
    mov [rdi+1],al
    ; R = (L + C2 + 512) >> 10
    mov eax,r11d
    add eax,[rbp-F2_T21]
    add eax,512
    sar eax,10
    call F2Clamp
    mov [rdi+2],al
    mov byte [rdi+3],255
    inc qword [rbp-F2_X]
    jmp F2PcdPx
F2PcdRowNext:
    inc qword [rbp-F2_Y]
    jmp F2PcdRow

; ================================================================== PES
; T1=offset PEC T2=stride T3=hauteur T4=nb couleurs T5=offset masques
F2Pes:
    mov qword [rbp-F2_FMTID],4
    mov qword [rbp-F2_SUBCTX],0
    cmp dword [rbx],0x53455023    ; "#PES"
    je F2PesHeader
    cmp dword [rbx],0x43455023    ; "#PEC"
    je F2PesPec8
    mov qword [rbp-F2_T1],0       ; "LA:" direct
    jmp F2PesParse
F2PesHeader:
    cmp r13,12
    jb F2Fail
    mov eax,[rbx+8]
    mov [rbp-F2_T1],rax
    jmp F2PesParse
F2PesPec8:
    mov qword [rbp-F2_T1],8
F2PesParse:
    mov rcx,[rbp-F2_T1]
    lea rax,[rcx+512]
    cmp rax,r13
    ja F2Fail
    cmp word [rbx+rcx],0x414C     ; "LA"
    jne F2Fail
    cmp byte [rbx+rcx+2],':'
    jne F2Fail
    movzx eax,byte [rbx+rcx+34]   ; stride miniature (octets)
    test eax,eax
    jz F2Fail
    cmp eax,64
    ja F2Fail
    mov [rbp-F2_T2],rax
    movzx eax,byte [rbx+rcx+35]   ; hauteur miniature
    test eax,eax
    jz F2Fail
    mov [rbp-F2_T3],rax
    movzx eax,byte [rbx+rcx+48]   ; couleurs-1
    cmp eax,0xFF
    je F2Fail
    inc eax
    cmp eax,128
    ja F2Fail
    mov [rbp-F2_T4],rax
    mov [rbp-F2_SUBCTX],rax
    ; offset graphique 3 octets LE a PEC+514, relatif PEC+512
    mov rcx,[rbp-F2_T1]
    movzx eax,word [rbx+rcx+514]
    movzx edx,byte [rbx+rcx+516]
    shl edx,16
    or eax,edx
    add rax,512
    add rax,[rbp-F2_T1]
    mov [rbp-F2_T5],rax
    ; masques requis : (couleurs+1)*stride*hauteur
    mov rax,[rbp-F2_T4]
    inc rax
    imul rax,[rbp-F2_T2]
    imul rax,[rbp-F2_T3]
    add rax,[rbp-F2_T5]
    cmp rax,r13
    ja F2Fail
    mov rax,[rbp-F2_T2]
    shl rax,3
    mov [rbp-F2_W],rax
    mov rax,[rbp-F2_T3]
    mov [rbp-F2_H],rax
    xor edx,edx
    mov ecx,'E'
    call F2Setup
    cmp eax,1
    jne F2Exit
    ; fond blanc
    mov rdi,r14
    mov rcx,[rbp-F2_W]
    imul rcx,[rbp-F2_H]
    mov eax,0xFFFFFFFF
    rep stosd
    mov qword [rbp-F2_T20],0      ; couleur i
F2PesColor:
    mov rax,[rbp-F2_T20]
    cmp rax,[rbp-F2_T4]
    jae F2Ok
    mov rdx,[rbp-F2_W]
    imul rdx,[rbp-F2_H]
    shr rdx,4
    add rdx,128
    call F2Charge
    test eax,eax
    jz F2Exit
    ; indice palette
    mov rcx,[rbp-F2_T1]
    add rcx,49
    add rcx,[rbp-F2_T20]
    movzx eax,byte [rbx+rcx]
    cmp eax,1
    jb F2PesMagenta
    cmp eax,64
    ja F2PesMagenta
    dec eax
    lea rcx,[F2PecPal]
    mov eax,[rcx+rax*4]
    jmp F2PesColorOk
F2PesMagenta:
    mov eax,0xFFFF00FF
F2PesColorOk:
    mov [rbp-F2_T21],rax          ; BGRA
    ; masque i+1
    mov rax,[rbp-F2_T20]
    inc rax
    imul rax,[rbp-F2_T2]
    imul rax,[rbp-F2_T3]
    add rax,[rbp-F2_T5]
    lea rsi,[rbx+rax]             ; masque
    mov [rbp-F2_T22],rsi
    mov qword [rbp-F2_Y],0
F2PesRow:
    mov rax,[rbp-F2_Y]
    cmp rax,[rbp-F2_H]
    jae F2PesColorNext
    mov qword [rbp-F2_X],0
F2PesPx:
    mov rax,[rbp-F2_X]
    cmp rax,[rbp-F2_W]
    jae F2PesRowNext
    mov rcx,[rbp-F2_Y]
    imul rcx,[rbp-F2_T2]
    mov rax,[rbp-F2_X]
    shr rax,3
    add rcx,rax
    mov rsi,[rbp-F2_T22]
    movzx eax,byte [rsi+rcx]
    mov rcx,[rbp-F2_X]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    jz F2PesPxNext
    mov rax,[rbp-F2_Y]
    imul rax,[rbp-F2_W]
    add rax,[rbp-F2_X]
    mov edx,[rbp-F2_T21]
    mov [r14+rax*4],edx
F2PesPxNext:
    inc qword [rbp-F2_X]
    jmp F2PesPx
F2PesRowNext:
    inc qword [rbp-F2_Y]
    jmp F2PesRow
F2PesColorNext:
    inc qword [rbp-F2_T20]
    jmp F2PesColor

; ================================================================== MNG
; T1=longueur PNG reconstruit T3=profondeur T4=type couleur
; T5=etat (0 avant IHDR, 1 dans image) T6=IDAT vu T8=len chunk
; T9=type chunk T10=ligne brute T11=workNeeded total
; T12=passe (0 scan, 1 copie) T13=curseur ecriture work
F2Mng:
    mov qword [rbp-F2_FMTID],5
    mov qword [rbp-F2_SUBCTX],0xF2
    mov qword [rbp-F2_T12],0
    mov qword [rbp-F2_T1],8       ; signature PNG
    mov qword [rbp-F2_T5],0
    mov qword [rbp-F2_T6],0
    mov qword [rbp-F2_W],0
    mov qword [rbp-F2_H],0
F2MngPass:
    mov qword [rbp-F2_POS],8
    mov qword [rbp-F2_T20],0      ; chunks vus
    cmp qword [rbp-F2_T12],0
    je F2MngChunk
    ; passe copie : signature PNG dans work
    mov rax,r15
    mov dword [rax],0x474E5089
    mov dword [rax+4],0x0A1A0A0D
    mov qword [rbp-F2_T13],8
F2MngChunk:
    inc qword [rbp-F2_T20]
    cmp qword [rbp-F2_T20],1000000
    ja F2Fail
    mov rdx,4096
    call F2Charge
    test eax,eax
    jz F2Exit
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+8]
    cmp rax,r13
    ja F2Fail
    mov rcx,[rbp-F2_POS]
    call F2BE32
    mov [rbp-F2_T8],rax           ; longueur chunk
    cmp rax,0x7FFFFFFF
    ja F2Fail
    mov rcx,[rbp-F2_POS]
    add rcx,12
    add rcx,rax
    cmp rcx,r13
    ja F2Fail                     ; chunk tronque
    mov rcx,[rbp-F2_POS]
    mov eax,[rbx+rcx+4]
    mov [rbp-F2_T9],rax           ; type (dword LE)
    cmp eax,0x52444849            ; IHDR
    je F2MngIhdr
    cmp eax,0x54414449            ; IDAT
    je F2MngKeep
    cmp eax,0x45544C50            ; PLTE
    je F2MngKeep
    cmp eax,0x534E5274            ; tRNS
    je F2MngKeep
    cmp eax,0x444E4549            ; IEND
    je F2MngIend
    cmp eax,0x5244484A            ; JHDR
    je F2MngJng
    cmp eax,0x444E454D            ; MEND
    je F2Fail
    jmp F2MngSkip
F2MngJng:
    cmp qword [rbp-F2_T5],0
    jne F2MngSkip
    mov qword [rbp-F2_SUBCTX],0xF1
    jmp F2Fail
F2MngIhdr:
    cmp qword [rbp-F2_T5],0
    jne F2MngSkip                 ; IHDR suivant : ignore (1re image)
    cmp qword [rbp-F2_T8],13
    jb F2Fail
    mov qword [rbp-F2_T5],1
    cmp qword [rbp-F2_T12],0
    jne F2MngKeep
    mov rcx,[rbp-F2_POS]
    add rcx,8
    call F2BE32
    mov [rbp-F2_W],rax
    mov rcx,[rbp-F2_POS]
    add rcx,12
    call F2BE32
    mov [rbp-F2_H],rax
    mov rcx,[rbp-F2_POS]
    movzx eax,byte [rbx+rcx+16]   ; profondeur
    mov [rbp-F2_T3],rax
    movzx eax,byte [rbx+rcx+17]   ; type couleur
    mov [rbp-F2_T4],rax
    jmp F2MngKeep
F2MngKeep:
    cmp qword [rbp-F2_T5],0
    je F2MngSkip                  ; PLTE/IDAT avant IHDR : ignore
    cmp dword [rbp-F2_T9],0x54414449
    jne F2MngKeep2
    mov qword [rbp-F2_T6],1
F2MngKeep2:
    cmp qword [rbp-F2_T12],0
    je F2MngKeepScan
    ; copie verbatim du chunk dans work[T13]
    mov rsi,[rbp-F2_POS]
    add rsi,rbx
    mov rdi,r15
    add rdi,[rbp-F2_T13]
    mov rcx,[rbp-F2_T8]
    add rcx,12
    mov rdx,rcx
    shr rdx,4
    add rdx,64
    push rcx
    push rsi
    push rdi
    call F2Charge
    pop rdi
    pop rsi
    pop rcx
    test eax,eax
    jz F2Exit
    add [rbp-F2_T13],rcx
    rep movsb
    jmp F2MngSkip
F2MngKeepScan:
    mov rax,[rbp-F2_T8]
    add rax,12
    add [rbp-F2_T1],rax
    mov rdx,rax
    shr rdx,4
    add rdx,64
    call F2Charge
    test eax,eax
    jz F2Exit
F2MngSkip:
    mov rax,[rbp-F2_T8]
    add rax,12
    add [rbp-F2_POS],rax
    jmp F2MngChunk
F2MngIend:
    cmp qword [rbp-F2_T5],0
    je F2MngSkip                  ; IEND sans image : continuer
    ; garder IEND puis terminer la passe
    cmp qword [rbp-F2_T12],0
    je F2MngIendScan
    mov rsi,[rbp-F2_POS]
    add rsi,rbx
    mov rdi,r15
    add rdi,[rbp-F2_T13]
    mov rcx,[rbp-F2_T8]
    add rcx,12
    add [rbp-F2_T13],rcx
    rep movsb
    jmp F2MngCopyDone
F2MngIendScan:
    mov rax,[rbp-F2_T8]
    add rax,12
    add [rbp-F2_T1],rax
    cmp qword [rbp-F2_T6],0
    je F2Fail                     ; pas d'IDAT
    ; canaux selon type couleur
    mov rax,[rbp-F2_T4]
    cmp rax,2
    je F2MngCh3
    cmp rax,4
    je F2MngCh2
    cmp rax,6
    je F2MngCh4
    mov qword [rbp-F2_T10],1
    jmp F2MngRowBytes
F2MngCh3:
    mov qword [rbp-F2_T10],3
    jmp F2MngRowBytes
F2MngCh2:
    mov qword [rbp-F2_T10],2
    jmp F2MngRowBytes
F2MngCh4:
    mov qword [rbp-F2_T10],4
F2MngRowBytes:
    mov rax,[rbp-F2_T3]           ; profondeur
    cmp rax,1
    je F2MngDepthOk
    cmp rax,2
    je F2MngDepthOk
    cmp rax,4
    je F2MngDepthOk
    cmp rax,8
    je F2MngDepthOk
    cmp rax,16
    je F2MngDepthOk
    mov qword [rbp-F2_T3],8       ; invalide : PNG refusera
F2MngDepthOk:
    mov rax,[rbp-F2_T10]
    imul rax,[rbp-F2_T3]          ; bits/px
    imul rax,[rbp-F2_W]
    add rax,7
    shr rax,3
    mov [rbp-F2_T10],rax          ; ligne brute max
    mov rax,[rbp-F2_H]
    mov rcx,[rbp-F2_T10]
    inc rcx
    imul rax,rcx                  ; brut max (borne sup. Adam7)
    add rax,65536                 ; tables PNG (PNG_RAW)
    add rax,[rbp-F2_T1]           ; PNG reconstruit
    add rax,64
    mov [rbp-F2_T11],rax
    mov qword [rbp-F2_SUBCTX],0
    mov rdx,rax
    mov ecx,'M'
    call F2Setup
    cmp eax,1
    jne F2Exit
    mov qword [rbp-F2_T12],1
    mov qword [rbp-F2_T5],0
    mov qword [rbp-F2_T6],0
    jmp F2MngPass
F2MngCopyDone:
    ; copie info a rbp-504, work decale apres PNG reconstruit
    mov rsi,[rbp-F2_INFO]
    lea rdi,[rbp-504]
    mov ecx,128
    rep movsb
    lea rax,[rbp-504]
    mov rcx,r15
    add rcx,[rbp-F2_T1]
    mov [rax+INF_WORKPTR],rcx
    mov rcx,[r12+INF_WORKSIZE]
    sub rcx,[rbp-F2_T1]
    mov [rax+INF_WORKSIZE],rcx
    mov dword [rax+INF_DETAIL],0
    mov rcx,r15                   ; PNG reconstruit
    mov rdx,[rbp-F2_T1]
    mov r8,[rbp-F2_THUMB]
    lea r9,[rbp-504]
    call DecodePngNative
    mov [rbp-F2_T20],rax          ; rc PNG
    lea rax,[rbp-504]
    mov rcx,[rax+INF_BUDGET]
    mov [r12+INF_BUDGET],rcx      ; budget partage
    mov ecx,[rax+INF_DETAIL]
    and ecx,0xFF
    mov [rbp-F2_SUBCTX],rcx
    mov ecx,[rax+INF_SRCW]
    mov [r12+INF_SRCW],ecx
    mov ecx,[rax+INF_SRCH]
    mov [r12+INF_SRCH],ecx
    mov ecx,[rax+INF_OUTW]
    mov [r12+INF_OUTW],ecx
    mov ecx,[rax+INF_OUTH]
    mov [r12+INF_OUTH],ecx
    mov ecx,[rax+INF_SCALE]
    mov [r12+INF_SCALE],ecx
    mov dword [r12+INF_FMT],'M'
    cmp qword [rbp-F2_T20],3
    jne F2MngDetail
    lea rax,[rbp-504]
    mov rcx,[rax+INF_WORKNEED]
    add rcx,[rbp-F2_T1]
    mov [r12+INF_WORKNEED],rcx
F2MngDetail:
    call F2SetDetail
    cmp qword [rbp-F2_T20],2
    je F2MngLow16
    cmp qword [rbp-F2_T20],3
    je F2MngLow17
    mov rax,[rbp-F2_T20]
    jmp F2Exit
F2MngLow16:
    mov byte [r12+INF_DETAIL],16
    mov eax,2
    jmp F2Exit
F2MngLow17:
    mov byte [r12+INF_DETAIL],17
    mov eax,3
    jmp F2Exit

; ================================================================= PICT
; T1=base (0/512) T2=version T3=opcode T4=rowBytes T5=pixmap
; T6=packType T7=pixelSize T8=cmpCount T14=ligne decodee (D)
; T15=planeW T16=mode donnees T17=packed? T18=mot16?
; T20=pos table couleurs T21=rempli T22=fin source ligne
; modes : 0 bitmap1, 1 indexe, 2 direct16, 3 direct32 plans,
; 4 direct32 chunky XRGB, 5 direct32 RGB brut
F2Pict:
    mov qword [rbp-F2_FMTID],6
    mov qword [rbp-F2_SUBCTX],0xF0
    mov ecx,512
    call F2PictPlausible
    test eax,eax
    jnz F2PictBase512
    xor ecx,ecx
    call F2PictPlausible
    test eax,eax
    jz F2NoDecoder
    mov qword [rbp-F2_T1],0
    jmp F2PictParse
F2PictBase512:
    mov qword [rbp-F2_T1],512
F2PictParse:
    mov rax,[rbp-F2_T1]
    add rax,10
    mov [rbp-F2_POS],rax
    mov rcx,rax
    call F2BE16
    cmp eax,0x0011
    je F2PictV2
    ; v1 : opcode 0x11, version 0x01
    mov qword [rbp-F2_T2],1
    add qword [rbp-F2_POS],2
    jmp F2PictLoop
F2PictV2:
    mov qword [rbp-F2_T2],2
    mov rcx,[rbp-F2_POS]
    add rcx,2
    call F2BE16
    cmp eax,0x02FF
    jne F2Fail
    add qword [rbp-F2_POS],4
F2PictLoop:
    mov rdx,1024
    call F2Charge
    test eax,eax
    jz F2Exit
    cmp qword [rbp-F2_T2],2
    jne F2PictOpRead
    mov rax,[rbp-F2_POS]
    sub rax,[rbp-F2_T1]
    test rax,1
    jz F2PictOpRead
    inc qword [rbp-F2_POS]        ; alignement mot v2
F2PictOpRead:
    mov rcx,[rbp-F2_POS]
    cmp qword [rbp-F2_T2],2
    je F2PictOp16
    cmp rcx,r13
    jae F2Fail
    movzx eax,byte [rbx+rcx]
    inc qword [rbp-F2_POS]
    jmp F2PictOpGot
F2PictOp16:
    lea rax,[rcx+2]
    cmp rax,r13
    ja F2Fail
    call F2BE16
    add qword [rbp-F2_POS],2
F2PictOpGot:
    mov [rbp-F2_T3],rax
    and eax,0xFF
    mov [rbp-F2_SUBCTX],rax
    mov rax,[rbp-F2_T3]
    cmp eax,0x0090
    je F2PictBitmap
    cmp eax,0x0091
    je F2PictBitmap
    cmp eax,0x0098
    je F2PictBitmap
    cmp eax,0x0099
    je F2PictBitmap
    cmp eax,0x009A
    je F2PictBitmap
    cmp eax,0x009B
    je F2PictBitmap
    cmp eax,0x00FF
    je F2Fail                     ; fin sans bitmap
    cmp eax,0x8200
    je F2PictQt
    cmp eax,0x8201
    je F2PictQt
    ; tailles fixes / plages
    cmp eax,0x0000
    je F2PictLoop
    cmp eax,0x001C
    je F2PictLoop
    cmp eax,0x001E
    je F2PictLoop
    cmp eax,0x0038
    jb F2PictNotSame1
    cmp eax,0x003C
    jbe F2PictLoop
F2PictNotSame1:
    cmp eax,0x0048
    jb F2PictNotSame2
    cmp eax,0x004C
    jbe F2PictLoop
F2PictNotSame2:
    cmp eax,0x0058
    jb F2PictNotSame3
    cmp eax,0x005C
    jbe F2PictLoop
F2PictNotSame3:
    cmp eax,0x0068
    jb F2PictNotSame4
    cmp eax,0x006C
    jbe F2PictLoop
F2PictNotSame4:
    cmp eax,0x0078
    jb F2PictNotSame5
    cmp eax,0x007C
    jbe F2PictLoop
F2PictNotSame5:
    cmp eax,0x0088
    jb F2PictNotSame6
    cmp eax,0x008C
    jbe F2PictLoop
F2PictNotSame6:
    cmp eax,0x0001
    je F2PictRegion
    cmp eax,0x0080
    jb F2PictNotRgn
    cmp eax,0x0084
    jbe F2PictRegion
F2PictNotRgn:
    cmp eax,0x0070
    jb F2PictNotPoly
    cmp eax,0x0074
    jbe F2PictRegion              ; poly : meme prefixe taille
F2PictNotPoly:
    cmp eax,0x0C00
    je F2PictSkip24
    cmp eax,0x00A0
    je F2PictSkip2
    cmp eax,0x00A1
    je F2PictLongComment
    cmp eax,0x0028
    je F2PictLongText
    cmp eax,0x0029
    je F2PictDhText
    cmp eax,0x002A
    je F2PictDhText
    cmp eax,0x002B
    je F2PictDhdvText
    ; 8 octets
    cmp eax,0x0002
    je F2PictSkip8
    cmp eax,0x0009
    je F2PictSkip8
    cmp eax,0x000A
    je F2PictSkip8
    cmp eax,0x0010
    je F2PictSkip8
    cmp eax,0x0020
    je F2PictSkip8
    cmp eax,0x0030
    jb F2PictNot8a
    cmp eax,0x0034
    jbe F2PictSkip8
F2PictNot8a:
    cmp eax,0x0040
    jb F2PictNot8b
    cmp eax,0x0044
    jbe F2PictSkip8
F2PictNot8b:
    cmp eax,0x0050
    jb F2PictNot8c
    cmp eax,0x0054
    jbe F2PictSkip8
F2PictNot8c:
    cmp eax,0x0060
    jb F2PictNot12
    cmp eax,0x0064
    jbe F2PictSkip12
F2PictNot12:
    ; 6 octets
    cmp eax,0x001A
    je F2PictSkip6
    cmp eax,0x001B
    je F2PictSkip6
    cmp eax,0x001D
    je F2PictSkip6
    cmp eax,0x001F
    je F2PictSkip6
    cmp eax,0x0022
    je F2PictSkip6
    ; 4 octets
    cmp eax,0x0006
    je F2PictSkip4
    cmp eax,0x0007
    je F2PictSkip4
    cmp eax,0x000B
    je F2PictSkip4
    cmp eax,0x000C
    je F2PictSkip4
    cmp eax,0x000E
    je F2PictSkip4
    cmp eax,0x000F
    je F2PictSkip4
    cmp eax,0x0021
    je F2PictSkip4
    ; 2 octets (0004 TxFace : 1 octet en v1, padde en v2)
    cmp eax,0x0004
    je F2PictSkipTxFace
    cmp eax,0x0003
    je F2PictSkip2
    cmp eax,0x0005
    je F2PictSkip2
    cmp eax,0x0008
    je F2PictSkip2
    cmp eax,0x000D
    je F2PictSkip2
    cmp eax,0x0015
    je F2PictSkip2
    cmp eax,0x0016
    je F2PictSkip2
    cmp eax,0x0023
    je F2PictSkip2
    cmp eax,0x0011
    je F2PictSkip2
    jmp F2Fail                    ; opcode inconnu/non supporte
F2PictQt:
    mov qword [rbp-F2_SUBCTX],0xF1
    jmp F2Fail
F2PictSkip24:
    mov rax,24
    jmp F2PictSkip
F2PictSkip12:
    mov rax,12
    jmp F2PictSkip
F2PictSkip8:
    mov rax,8
    jmp F2PictSkip
F2PictSkip6:
    mov rax,6
    jmp F2PictSkip
F2PictSkip4:
    mov rax,4
    jmp F2PictSkip
F2PictSkip2:
    mov rax,2
    jmp F2PictSkip
F2PictSkipTxFace:
    mov rax,1
    cmp qword [rbp-F2_T2],2
    jne F2PictSkip
    mov rax,2
F2PictSkip:
    add rax,[rbp-F2_POS]
    cmp rax,r13
    ja F2Fail
    mov [rbp-F2_POS],rax
    jmp F2PictLoop
F2PictRegion:
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+2]
    cmp rax,r13
    ja F2Fail
    call F2BE16                   ; taille totale region/poly
    cmp eax,2
    jb F2Fail
    add rax,[rbp-F2_POS]
    cmp rax,r13
    ja F2Fail
    mov [rbp-F2_POS],rax
    jmp F2PictLoop
F2PictLongComment:
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+4]
    cmp rax,r13
    ja F2Fail
    add rcx,2
    call F2BE16                   ; taille donnees
    add rax,4
    add rax,[rbp-F2_POS]
    cmp rax,r13
    ja F2Fail
    mov [rbp-F2_POS],rax
    jmp F2PictLoop
F2PictLongText:
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+5]
    cmp rax,r13
    ja F2Fail
    movzx eax,byte [rbx+rcx+4]
    add rax,5
    jmp F2PictTextSkip
F2PictDhText:
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+2]
    cmp rax,r13
    ja F2Fail
    movzx eax,byte [rbx+rcx+1]
    add rax,2
    jmp F2PictTextSkip
F2PictDhdvText:
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+3]
    cmp rax,r13
    ja F2Fail
    movzx eax,byte [rbx+rcx+2]
    add rax,3
F2PictTextSkip:
    add rax,[rbp-F2_POS]
    cmp rax,r13
    ja F2Fail
    mov [rbp-F2_POS],rax
    jmp F2PictLoop

; F2PictPlausible(rcx=base) -> eax 1/0. Preserve rbx,r12-r15,rbp.
F2PictPlausible:
    lea rax,[rcx+12]
    cmp rax,r13
    ja F2PictPlausNo
    mov [rbp-F2_T30],rcx
    lea rcx,[rcx+2]
    call F2BE16
    movsx r8,ax                   ; top
    mov rcx,[rbp-F2_T30]
    lea rcx,[rcx+4]
    call F2BE16
    movsx r9,ax                   ; left
    mov rcx,[rbp-F2_T30]
    lea rcx,[rcx+6]
    call F2BE16
    movsx r10,ax                  ; bottom
    mov rcx,[rbp-F2_T30]
    lea rcx,[rcx+8]
    call F2BE16
    movsx r11,ax                  ; right
    cmp r10,r8
    jle F2PictPlausNo
    cmp r11,r9
    jle F2PictPlausNo
    sub r10,r8
    cmp r10,32767
    ja F2PictPlausNo
    sub r11,r9
    cmp r11,32767
    ja F2PictPlausNo
    mov rcx,[rbp-F2_T30]
    lea rcx,[rcx+10]
    call F2BE16
    cmp eax,0x0011
    je F2PictPlausYes
    cmp eax,0x1101                ; v1 : 11 01
    je F2PictPlausYes
F2PictPlausNo:
    xor eax,eax
    ret
F2PictPlausYes:
    mov eax,1
    ret

; F2PictBE16s(rcx=offset) -> rax signe. Ecrase rax,rcx.
F2PictBE16s:
    call F2BE16
    movsx rax,ax
    ret

F2PictBitmap:
    ; direct : baseAddr 4 octets avant rowBytes
    cmp qword [rbp-F2_T3],0x009A
    je F2PictDirectAddr
    cmp qword [rbp-F2_T3],0x009B
    jne F2PictRowBytes
F2PictDirectAddr:
    add qword [rbp-F2_POS],4
F2PictRowBytes:
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+10]
    cmp rax,r13
    ja F2Fail
    call F2BE16
    mov [rbp-F2_T5],rax
    and qword [rbp-F2_T5],0x8000
    and eax,0x3FFF
    mov [rbp-F2_T4],rax           ; rowBytes
    test eax,eax
    jz F2Fail
    ; bounds
    mov rcx,[rbp-F2_POS]
    add rcx,2
    call F2PictBE16s
    mov [rbp-F2_T10],rax          ; top
    mov rcx,[rbp-F2_POS]
    add rcx,4
    call F2PictBE16s
    mov [rbp-F2_T11],rax          ; left
    mov rcx,[rbp-F2_POS]
    add rcx,6
    call F2PictBE16s
    sub rax,[rbp-F2_T10]
    mov [rbp-F2_H],rax
    mov rcx,[rbp-F2_POS]
    add rcx,8
    call F2PictBE16s
    sub rax,[rbp-F2_T11]
    mov [rbp-F2_W],rax
    cmp qword [rbp-F2_W],0
    jle F2Fail
    cmp qword [rbp-F2_H],0
    jle F2Fail
    mov qword [rbp-F2_T20],0      ; pas de table couleurs
    cmp qword [rbp-F2_T5],0
    je F2PictBitMap
    ; PixMap 46 octets
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+46]
    cmp rax,r13
    ja F2Fail
    lea rcx,[rcx+12]
    call F2BE16
    mov [rbp-F2_T6],rax           ; packType
    mov rcx,[rbp-F2_POS]
    lea rcx,[rcx+28]
    call F2BE16
    mov [rbp-F2_T7],rax           ; pixelSize
    mov rcx,[rbp-F2_POS]
    lea rcx,[rcx+30]
    call F2BE16
    mov [rbp-F2_T8],rax           ; cmpCount
    add qword [rbp-F2_POS],46
    cmp qword [rbp-F2_T3],0x009A
    je F2PictSrcRect
    cmp qword [rbp-F2_T3],0x009B
    je F2PictSrcRect
    ; table de couleurs
    mov rax,[rbp-F2_POS]
    mov [rbp-F2_T20],rax
    lea rax,[rax+8]
    cmp rax,r13
    ja F2Fail
    mov rcx,[rbp-F2_POS]
    add rcx,6
    call F2BE16                   ; ctSize = entrees-1
    inc rax
    cmp rax,1024
    ja F2Fail
    mov [rbp-F2_T23],rax          ; entrees
    shl rax,3
    add rax,8
    add rax,[rbp-F2_POS]
    cmp rax,r13
    ja F2Fail
    mov [rbp-F2_POS],rax
    jmp F2PictSrcRect
F2PictBitMap:
    mov qword [rbp-F2_T6],0
    mov qword [rbp-F2_T7],1
    mov qword [rbp-F2_T8],1
    add qword [rbp-F2_POS],10
F2PictSrcRect:
    mov rax,[rbp-F2_POS]
    add rax,18                    ; srcRect+dstRect+mode
    cmp rax,r13
    ja F2Fail
    mov [rbp-F2_POS],rax
    test qword [rbp-F2_T3],1      ; variantes Rgn
    jz F2PictMode
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+2]
    cmp rax,r13
    ja F2Fail
    call F2BE16
    cmp eax,2
    jb F2Fail
    add rax,[rbp-F2_POS]
    cmp rax,r13
    ja F2Fail
    mov [rbp-F2_POS],rax
F2PictMode:
    ; mode donnees + D + packed
    mov qword [rbp-F2_T17],0      ; packed
    mov qword [rbp-F2_T18],0      ; mots 16 bits
    cmp qword [rbp-F2_T7],32
    je F2Pict32
    cmp qword [rbp-F2_T7],16
    je F2Pict16
    cmp qword [rbp-F2_T7],1
    je F2PictIndexed
    cmp qword [rbp-F2_T7],2
    je F2PictIndexed
    cmp qword [rbp-F2_T7],4
    je F2PictIndexed
    cmp qword [rbp-F2_T7],8
    jne F2Fail
F2PictIndexed:
    cmp qword [rbp-F2_T5],0
    je F2PictBitmap1
    mov qword [rbp-F2_T16],1
    cmp qword [rbp-F2_T20],0
    je F2Fail                     ; indexe sans table
    jmp F2PictRowCheck
F2PictBitmap1:
    mov qword [rbp-F2_T16],0
F2PictRowCheck:
    ; rowBytes >= ceil(W*pixelSize/8)
    mov rax,[rbp-F2_W]
    imul rax,[rbp-F2_T7]
    add rax,7
    shr rax,3
    cmp [rbp-F2_T4],rax
    jb F2Fail
    mov rax,[rbp-F2_T4]
    mov [rbp-F2_T14],rax          ; D = rowBytes
    cmp qword [rbp-F2_T3],0x0090
    je F2PictSetup                ; BitsRect brut
    cmp qword [rbp-F2_T3],0x0091
    je F2PictSetup
    cmp qword [rbp-F2_T4],8
    jb F2PictSetup                ; rowBytes<8 brut
    cmp qword [rbp-F2_T6],1
    je F2PictSetup                ; packType 1 brut
    cmp qword [rbp-F2_T6],0
    jne F2Fail
    mov qword [rbp-F2_T17],1
    jmp F2PictSetup
F2Pict16:
    mov qword [rbp-F2_T16],2
    mov rax,[rbp-F2_W]
    shl rax,1
    cmp [rbp-F2_T4],rax
    jb F2Fail
    mov rax,[rbp-F2_T4]
    mov [rbp-F2_T14],rax
    cmp qword [rbp-F2_T6],1
    je F2PictSetup
    cmp qword [rbp-F2_T6],3
    je F2Pict16Packed
    cmp qword [rbp-F2_T6],0
    jne F2Fail
F2Pict16Packed:
    cmp qword [rbp-F2_T4],8
    jb F2PictSetup
    mov qword [rbp-F2_T17],1
    mov qword [rbp-F2_T18],1
    jmp F2PictSetup
F2Pict32:
    mov rax,[rbp-F2_T4]
    shr rax,2
    mov [rbp-F2_T15],rax          ; planeW
    cmp rax,[rbp-F2_W]
    jb F2Fail
    cmp qword [rbp-F2_T6],2
    je F2Pict32Rgb
    cmp qword [rbp-F2_T6],1
    je F2Pict32Chunky
    cmp qword [rbp-F2_T6],4
    je F2Pict32Planes
    cmp qword [rbp-F2_T6],0
    jne F2Fail
F2Pict32Planes:
    mov qword [rbp-F2_T16],3
    mov rax,[rbp-F2_T15]
    cmp qword [rbp-F2_T8],4
    je F2Pict32Planes4
    cmp qword [rbp-F2_T8],3
    jne F2Fail
    lea rax,[rax+rax*2]           ; 3*planeW
    jmp F2Pict32PlanesD
F2Pict32Planes4:
    shl rax,2
F2Pict32PlanesD:
    mov [rbp-F2_T14],rax
    cmp qword [rbp-F2_T4],8
    jb F2PictSetup
    mov qword [rbp-F2_T17],1
    jmp F2PictSetup
F2Pict32Rgb:
    mov qword [rbp-F2_T16],5
    mov rax,[rbp-F2_W]
    lea rax,[rax+rax*2]
    mov [rbp-F2_T14],rax
    jmp F2PictSetup
F2Pict32Chunky:
    mov qword [rbp-F2_T16],4
    mov rax,[rbp-F2_T4]
    mov [rbp-F2_T14],rax
F2PictSetup:
    mov rdx,[rbp-F2_T14]
    cmp rdx,[rbp-F2_T4]
    jae F2PictWork
    mov rdx,[rbp-F2_T4]
F2PictWork:
    add rdx,1024+64
    mov ecx,'Q'
    call F2Setup
    cmp eax,1
    jne F2Exit
    ; palette indexee dans work[0..1024)
    cmp qword [rbp-F2_T16],1
    jne F2PictRows
    mov rdi,r15
    mov ecx,256
    mov eax,0xFF000000
    rep stosd
    mov rcx,[rbp-F2_T20]
    add rcx,4
    call F2BE16                   ; ctFlags
    mov [rbp-F2_T24],rax
    mov qword [rbp-F2_T21],0      ; i entree
F2PictPalLoop:
    mov rax,[rbp-F2_T21]
    cmp rax,[rbp-F2_T23]
    jae F2PictRows
    mov rcx,[rbp-F2_T20]
    add rcx,8
    mov rax,[rbp-F2_T21]
    shl rax,3
    add rcx,rax                   ; entree
    mov [rbp-F2_T25],rcx
    call F2BE16                   ; value
    test qword [rbp-F2_T24],0x8000
    jz F2PictPalIndex
    mov rax,[rbp-F2_T21]          ; sequentiel si device
F2PictPalIndex:
    and eax,0xFF
    mov [rbp-F2_T26],rax
    mov rcx,[rbp-F2_T25]
    add rcx,2
    call F2BE16
    shr eax,8                     ; R
    mov [rbp-F2_T27],rax
    mov rcx,[rbp-F2_T25]
    add rcx,4
    call F2BE16
    shr eax,8                     ; G
    mov [rbp-F2_T28],rax
    mov rcx,[rbp-F2_T25]
    add rcx,6
    call F2BE16
    shr eax,8                     ; B
    mov rcx,[rbp-F2_T28]
    shl rcx,8
    or rax,rcx
    mov rcx,[rbp-F2_T27]
    shl rcx,16
    or rax,rcx
    or eax,0xFF000000
    mov rcx,[rbp-F2_T26]
    mov [r15+rcx*4],eax
    inc qword [rbp-F2_T21]
    jmp F2PictPalLoop
F2PictRows:
    mov qword [rbp-F2_Y],0
F2PictRow:
    mov rax,[rbp-F2_Y]
    cmp rax,[rbp-F2_H]
    jae F2Ok
    mov rdx,[rbp-F2_W]
    shr rdx,4
    add rdx,256
    call F2Charge
    test eax,eax
    jz F2Exit
    cmp qword [rbp-F2_T17],0
    je F2PictRowRaw
    ; byteCount prefixe
    cmp qword [rbp-F2_T4],250
    ja F2PictCount16
    mov rcx,[rbp-F2_POS]
    cmp rcx,r13
    jae F2Fail
    movzx eax,byte [rbx+rcx]
    inc qword [rbp-F2_POS]
    jmp F2PictCountGot
F2PictCount16:
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+2]
    cmp rax,r13
    ja F2Fail
    call F2BE16
    add qword [rbp-F2_POS],2
F2PictCountGot:
    mov rcx,[rbp-F2_POS]
    add rcx,rax
    cmp rcx,r13
    ja F2Fail
    mov [rbp-F2_T22],rcx          ; fin source
    mov qword [rbp-F2_T21],0      ; rempli
F2PictPack:
    mov rax,[rbp-F2_T21]
    cmp rax,[rbp-F2_T14]
    jae F2PictPackDone
    mov rcx,[rbp-F2_POS]
    cmp rcx,[rbp-F2_T22]
    jae F2Fail
    movsx eax,byte [rbx+rcx]
    inc qword [rbp-F2_POS]
    cmp eax,-128
    je F2PictPack                 ; nop
    test eax,eax
    js F2PictPackRun
    inc eax                       ; litteraux
    mov [rbp-F2_T23],rax
    cmp qword [rbp-F2_T18],0
    je F2PictPackLitBytes
    shl rax,1                     ; mots 16 bits
F2PictPackLitBytes:
    mov rdx,[rbp-F2_T21]
    add rdx,rax
    cmp rdx,[rbp-F2_T14]
    ja F2Fail
    mov rcx,[rbp-F2_POS]
    add rcx,rax
    cmp rcx,[rbp-F2_T22]
    ja F2Fail
    mov rsi,[rbp-F2_POS]
    add rsi,rbx
    lea rdi,[r15+1024]
    add rdi,[rbp-F2_T21]
    mov rcx,rax
    rep movsb
    add [rbp-F2_POS],rax
    add [rbp-F2_T21],rax
    jmp F2PictPack
F2PictPackRun:
    ; token relu : POS-1
    mov rcx,[rbp-F2_POS]
    movsx eax,byte [rbx+rcx-1]
    mov edx,1
    sub edx,eax                   ; repetitions
    mov [rbp-F2_T23],rdx
    cmp qword [rbp-F2_T18],0
    je F2PictPackRunBytes
    ; run de mots BE
    mov rax,rdx
    shl rax,1
    mov rdx,[rbp-F2_T21]
    add rdx,rax
    cmp rdx,[rbp-F2_T14]
    ja F2Fail
    mov rcx,[rbp-F2_POS]
    lea rax,[rcx+2]
    cmp rax,[rbp-F2_T22]
    ja F2Fail
    movzx eax,word [rbx+rcx]      ; mot brut (ordre conserve)
    add qword [rbp-F2_POS],2
    lea rdi,[r15+1024]
    add rdi,[rbp-F2_T21]
    mov rcx,[rbp-F2_T23]
    rep stosw
    mov rax,[rbp-F2_T23]
    shl rax,1
    add [rbp-F2_T21],rax
    jmp F2PictPack
F2PictPackRunBytes:
    mov rdx,[rbp-F2_T21]
    add rdx,[rbp-F2_T23]
    cmp rdx,[rbp-F2_T14]
    ja F2Fail
    mov rcx,[rbp-F2_POS]
    cmp rcx,[rbp-F2_T22]
    ja F2Fail
    movzx eax,byte [rbx+rcx]
    inc qword [rbp-F2_POS]
    lea rdi,[r15+1024]
    add rdi,[rbp-F2_T21]
    mov rcx,[rbp-F2_T23]
    rep stosb
    mov rax,[rbp-F2_T23]
    add [rbp-F2_T21],rax
    jmp F2PictPack
F2PictPackDone:
    mov rax,[rbp-F2_T22]
    mov [rbp-F2_POS],rax          ; sauter reliquat eventuel
    jmp F2PictConvert
F2PictRowRaw:
    mov rcx,[rbp-F2_POS]
    add rcx,[rbp-F2_T14]
    cmp rcx,r13
    ja F2Fail
    mov rsi,[rbp-F2_POS]
    add rsi,rbx
    lea rdi,[r15+1024]
    mov rcx,[rbp-F2_T14]
    rep movsb
    mov rax,[rbp-F2_T14]
    add [rbp-F2_POS],rax
F2PictConvert:
    mov qword [rbp-F2_X],0
F2PictPx:
    mov rax,[rbp-F2_X]
    cmp rax,[rbp-F2_W]
    jae F2PictRowNext
    mov rax,[rbp-F2_Y]
    imul rax,[rbp-F2_W]
    add rax,[rbp-F2_X]
    lea rdi,[r14+rax*4]
    lea rsi,[r15+1024]            ; ligne decodee
    mov rax,[rbp-F2_T16]
    cmp rax,0
    je F2PictPxBitmap
    cmp rax,1
    je F2PictPxIndexed
    cmp rax,2
    je F2PictPx16
    cmp rax,3
    je F2PictPxPlanes
    cmp rax,4
    je F2PictPxChunky
    ; RGB brut triplets
    mov rcx,[rbp-F2_X]
    lea rcx,[rcx+rcx*2]
    movzx eax,byte [rsi+rcx]
    mov [rdi+2],al
    movzx eax,byte [rsi+rcx+1]
    mov [rdi+1],al
    movzx eax,byte [rsi+rcx+2]
    mov [rdi],al
    mov byte [rdi+3],255
    jmp F2PictPxNext
F2PictPxChunky:
    mov rcx,[rbp-F2_X]
    shl rcx,2
    movzx eax,byte [rsi+rcx+1]    ; R (X ignore)
    mov [rdi+2],al
    movzx eax,byte [rsi+rcx+2]
    mov [rdi+1],al
    movzx eax,byte [rsi+rcx+3]
    mov [rdi],al
    mov byte [rdi+3],255
    jmp F2PictPxNext
F2PictPxPlanes:
    mov rcx,[rbp-F2_X]
    movzx eax,byte [rsi+rcx]      ; R
    mov [rdi+2],al
    mov rdx,[rbp-F2_T15]
    lea rax,[rsi+rdx]
    movzx eax,byte [rax+rcx]
    mov [rdi+1],al
    lea rax,[rsi+rdx*2]
    movzx eax,byte [rax+rcx]
    mov [rdi],al
    cmp qword [rbp-F2_T8],4
    je F2PictPxAlpha4
    mov byte [rdi+3],255
    jmp F2PictPxNext
F2PictPxAlpha4:
    lea rax,[rsi+rdx*2]
    add rax,rdx
    movzx eax,byte [rax+rcx]
    mov [rdi+3],al
    jmp F2PictPxNext
F2PictPx16:
    mov rcx,[rbp-F2_X]
    shl rcx,1
    movzx eax,byte [rsi+rcx]
    shl eax,8
    movzx edx,byte [rsi+rcx+1]
    or eax,edx                    ; A1R5G5B5
    mov ecx,eax
    shr ecx,10
    and ecx,31
    mov edx,ecx
    shl edx,3
    shr ecx,2
    or edx,ecx
    mov [rdi+2],dl                ; R
    mov ecx,eax
    shr ecx,5
    and ecx,31
    mov edx,ecx
    shl edx,3
    shr ecx,2
    or edx,ecx
    mov [rdi+1],dl                ; G
    mov ecx,eax
    and ecx,31
    mov edx,ecx
    shl edx,3
    shr ecx,2
    or edx,ecx
    mov [rdi],dl                  ; B
    mov byte [rdi+3],255
    jmp F2PictPxNext
F2PictPxBitmap:
    mov rcx,[rbp-F2_X]
    shr rcx,3
    movzx eax,byte [rsi+rcx]
    mov rcx,[rbp-F2_X]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    jnz F2PictPxBlack
    mov dword [rdi],0xFFFFFFFF
    jmp F2PictPxNext
F2PictPxBlack:
    mov dword [rdi],0xFF000000
    jmp F2PictPxNext
F2PictPxIndexed:
    cmp qword [rbp-F2_T7],8
    je F2PictIdx8
    cmp qword [rbp-F2_T7],4
    je F2PictIdx4
    cmp qword [rbp-F2_T7],2
    je F2PictIdx2
    ; 1bpp indexe
    mov rcx,[rbp-F2_X]
    shr rcx,3
    movzx eax,byte [rsi+rcx]
    mov rcx,[rbp-F2_X]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    jmp F2PictIdxStore
F2PictIdx2:
    mov rcx,[rbp-F2_X]
    shr rcx,2
    movzx eax,byte [rsi+rcx]
    mov rcx,[rbp-F2_X]
    and ecx,3
    shl ecx,1
    mov edx,6
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,3
    jmp F2PictIdxStore
F2PictIdx4:
    mov rcx,[rbp-F2_X]
    shr rcx,1
    movzx eax,byte [rsi+rcx]
    test qword [rbp-F2_X],1
    jnz F2PictIdx4Lo
    shr eax,4
    jmp F2PictIdx4Done
F2PictIdx4Lo:
    and eax,15
F2PictIdx4Done:
    and eax,15
    jmp F2PictIdxStore
F2PictIdx8:
    mov rcx,[rbp-F2_X]
    movzx eax,byte [rsi+rcx]
F2PictIdxStore:
    mov eax,[r15+rax*4]
    mov [rdi],eax
F2PictPxNext:
    inc qword [rbp-F2_X]
    jmp F2PictPx
F2PictRowNext:
    inc qword [rbp-F2_Y]
    jmp F2PictRow

%include "bc7_single.inc" ; V78 BC7 modes 4-6
%include "bc7_partitioned.inc" ; V78 BC7 modes 0-3 and 7

%include "bc4_signed.inc" ; V78 signed normalized BC4/5
