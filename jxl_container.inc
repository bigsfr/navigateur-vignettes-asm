; ============================================================================
; jxl_container.inc - conteneur JPEG XL (ISO/IEC 18181-2) + identification
; de la tete du codestream (ISO/IEC 18181-1), 100% assembleur maison,
; Haswell x86-64, aucune librairie, aucun appel Windows, aucun code tiers :
; fonction pure memoire -> struct. Chantier JXL D (v55), integre en
; v56 via jxl.inc (voir RAPPORT-JXL-CONTAINER.md et RAPPORT-JXL-V56.md).
;
; Ce fichier NE decode AUCUN pixel. Il fait exactement trois choses :
;   1. reconnaitre un fichier JPEG XL, nu (FF 0A) ou conteneur ISOBMFF
;      (signature box "JXL ", ftyp brand "jxl ", boxes) ;
;   2. localiser le codestream : une box jxlc, ou la suite des boxes jxlp
;      (index 0..n-1, bit haut sur la derniere) decrite comme une table de
;      segments (offset,longueur) dans le buffer d'entree, a reassembler
;      par JxlContainerCopy dans un buffer de l'appelant ;
;   3. identifier la premiere frame au sens de l'en-tete : SizeHeader
;      (largeur/hauteur), puis dans ImageMetadata jusqu'a have_animation
;      inclus (orientation, taille intrinseque, preview, animation
;      tps/loops/timecodes). Le reste d'ImageMetadata (bit depth, canaux
;      supplementaires, couleur, ICC), CustomTransformData et le
;      FrameHeader de la premiere frame sont le chantier suivant : ils ne
;      sont ni lus ni valides ici. Une preview eventuelle precede la
;      premiere vraie frame : le drapeau JXLC_F_PREVIEW le signale, le
;      decodeur devra la sauter ou la decoder.
;
; API (convention Win64, registres preserves : rbx, rbp, rdi, rsi,
; r12-r15 ; aucun argument pile, aucun appel, rsp inchange au retour) :
;
;   JxlContainerExtract(rcx=buf, rdx=len, r8=out) -> eax code
;     buf : fichier entier en memoire, jamais modifie, jamais lu hors
;           [buf, buf+len). len peut depasser 4 Gio (qword).
;     out : struct de JXLC_STRUCT_SIZE (1152) octets, alignement 8,
;           entierement reecrite (zeroe) a chaque appel si non nulle.
;   JxlContainerCopy(rcx=buf, rdx=out, r8=dst, r9=dst_cap) -> eax code
;     Reassemble le codestream (segments jxlp dans l'ordre, ou copie du
;     jxlc / du codestream nu) dans dst. Rien n'est ecrit si dst_cap <
;     cs_len. out doit venir d'un JxlContainerExtract reussi sur le meme
;     buf (les offsets de segments sont revalides en somme, pas contre
;     une longueur de buf que cette fonction ne connait pas).
;   JxlContainerIsJxl(rcx=buf, rdx=len) -> eax 0 non / 1 nu / 2 conteneur
;     Reconnaissance sur la tete seule (12 octets suffisent), pour le
;     dispatch : ne valide ni ftyp ni les boxes. FF 0A seul est court :
;     n'accepter la forme nue que si l'extension est .jxl ou apres echec
;     des autres signatures (voir carte d'integration du rapport).
;
; Codes de retour (eax) de Extract/Copy :
;   0  OK
;   1  NOT_JXL        ni FF 0A ni signature box (Extract seulement)
;   2  TRUNCATED      box au-dela de len, ftyp absent, en-tete codestream
;                     au-dela de la fin du codestream ; Copy : dst_cap
;                     insuffisant (cs_len dans la struct = besoin)
;   3  BAD_CONTAINER  ftyp invalide, jxlc+jxlp melanges, jxlc double,
;                     jxlp hors sequence / sans derniere / apres derniere,
;                     jxll double, tardif, taille != 1 ou valeur hors
;                     {5,10}, brob trop court ou enveloppant un type
;                     jamais compresse (jxl*, JXL*, jbrd, ftyp), uuid
;                     trop court, signature/ftyp repetes, octets
;                     residuels < 8 apres la derniere box, aucun
;                     codestream ; Copy : struct incoherente
;   4  UNSUPPORTED    reserve (aucun cas actuel : brob de metadonnees est
;                     ignore proprement, niveau 10 est signale pas refuse)
;   5  TOO_MANY_PARTS plus de 64 segments jxlp non vides (limite de la
;                     struct fixe, voir Limites)
;   6  BAD_HEAD       codestream sans FF 0A, vide, ou dimensions nulles
;   7  ARG            buf ou out (ou dst si cs_len > 0) nul
; En cas d'erreur, seuls error_off et les champs deja remplis avant le
; point d'echec sont significatifs ; cs_ptr/segments ne doivent pas etre
; utilises. Mapping propose cote main : detail = 71 | code<<8, raison 7
; (placeholder) tant que le decodeur pixel n'existe pas, raison 3 ensuite
; pour les codes 2/3/5/6 sur un fichier annonce .jxl (voir rapport).
;
; Struct out (offsets en octets, qword sauf mention dword) :
;   +0   cs_len        longueur du codestream reassemble (FF 0A inclus)
;   +8   cs_ptr        pointeur direct si contigu (nu ou jxlc), sinon 0
;   +16  width  (d)    SizeHeader ; +20 height (d)
;   +24  intr_w (d)    taille intrinseque, 0 si absente ; +28 intr_h (d)
;   +32  prev_w (d)    taille preview, 0 si absente ; +36 prev_h (d)
;   +40  flags  (d)    JXLC_F_* ci-dessous
;   +44  level  (d)    5 par defaut, valeur jxll si presente (5 ou 10)
;   +48  orientation(d) 1..8 (1 par defaut, sens Exif)
;   +52  tps_num (d)   animation : ticks/seconde = num/den, 0 si fixe
;   +56  tps_den (d)
;   +60  num_loops (d) 0 = boucle infinie (si anime)
;   +64  n_segments(d) segments valides a +128 (0..64)
;   +68  n_boxes   (d) boxes a en-tete valide, signature et ftyp incluses
;                      (0 pour un codestream nu)
;   +72  n_brob    (d) boxes brob vues (metadonnees compressees ignorees)
;   +76  n_jxlp    (d) boxes jxlp vues, pieces vides incluses
;   +80  first_cs_off  offset dans buf du premier octet du codestream
;   +88  hdr_bits      bits consommes apres FF 0A jusqu'a la fin de
;                      l'identification (have_animation/animation)
;   +96  box_mask      bits JXLC_B_* des types de boxes vus
;   +104 brob_inner(d) type interne du premier brob (4CC en memoire), 0 sinon
;   +108 reserve (d)   zero
;   +112 error_off     offset dans buf du point d'echec (0 si OK)
;   +120 reserve       zero
;   +128 segments[64]  {off qword, len qword} dans buf, ordre codestream ;
;                      les pieces jxlp vides n'y figurent pas
;
; Regles conteneur appliquees (strictes la ou le pixel en depend,
; tolerantes la ou il n'en depend pas) :
;   - signature box : les 12 octets exacts 00 00 00 0C "JXL " 0D 0A 87 0A ;
;   - ftyp obligatoire en deuxieme box : taille >= 20, multiple de 4,
;     major brand "jxl ", minor 0 ou 1, "jxl " parmi les brands
;     compatibles. La forme largesize (taille 1) est acceptee partout,
;     taille 0 = jusqu'a la fin du fichier (jxlc final typique) ;
;   - jxll : au plus une, avant le codestream (position libre avant lui,
;     tolerance documentee), 1 octet, 5 ou 10. Niveau 10 signale par
;     JXLC_F_LEVEL10, pas refuse : c'est au decodeur de refuser ce qu'il
;     ne sait pas faire. Dimensions depassant les limites niveau 5
;     (cote > 262144 ou > 268435456 pixels) signalees par
;     JXLC_F_NEEDS_L10, pas refusees non plus ;
;   - jxlc xor jxlp : jamais les deux, jamais deux jxlc, aucun jxlp/jxlc
;     apres la derniere piece jxlp ; metadonnees apres le codestream
;     tolerees et signalees ;
;   - jxlp : index bas 31 bits strictement sequentiel depuis 0 (la forme
;     hors ordre des fichiers minor 1 est refusee proprement, code 3),
;     bit haut sur la derniere piece, derniere piece obligatoire ;
;     metadonnees entre pieces tolerees ;
;   - brob : type interne lu ; Exif/xml /jumb/uuid internes positionnent
;     le drapeau de metadonnee correspondant plus JXLC_F_BROB, et le
;     contenu Brotli est IGNORE (pas de decodeur Brotli requis pour les
;     pixels, Exif/XMP ne servent pas a la vignette ; l'orientation du
;     codestream prime de toute facon sur Exif). Un brob enveloppant
;     jxl*/JXL*/jbrd/ftyp est contraire a la spec (ces boxes ne sont
;     jamais compressees) : refus code 3, jamais un faux pixel ;
;   - Exif, xml , jumb, uuid (>= 16 octets de type utilisateur), jbrd
;     (reconstruction JPEG, ignoree : les pixels viennent du codestream),
;     jxli (index de frames, ignore : on ne cherche que la 1re frame) :
;     signales et sautes. Tout autre type : JXLC_F_UNKNOWN_BOX, saute,
;     sans validation du charset du 4CC ;
;   - codestream nu : FF 0A en tete, tout le fichier est le codestream.
;
; Limites honnetes :
;   - 64 segments jxlp non vides maximum (struct fixe sans allocation) ;
;     au-dela code 5. Les animations longues decoupees en > 64 pieces
;     seront en placeholder tant que l'appelant ne fournit pas de table
;     plus grande (extension future : champ segments_ptr, voir rapport) ;
;   - identification d'en-tete seulement : bit depth, canaux alpha/extra,
;     xyb_encoded, couleur/ICC, preview frame et FrameHeader ne sont pas
;     lus. width/height sont les dimensions codees (avant orientation) ;
;   - aucune validation du codestream au-dela de FF 0A + SizeHeader +
;     debut d'ImageMetadata : un fichier tronque apres l'en-tete passe
;     Extract et echouera au decodeur pixel, comme il se doit ;
;   - complexite O(n_boxes + segments x bits d'en-tete), aucune
;     allocation, aucune ecriture dans buf, lectures bornees par len et
;     par les segments (prouve par harnais guard, tests/jxl).
; ============================================================================

%define JXLC_STRUCT_SIZE   1152
%define JXLC_MAX_SEGMENTS  64
%define JXLC_SEGMENTS_OFF  128

%define JXLC_CS_LEN        0
%define JXLC_CS_PTR        8
%define JXLC_WIDTH         16
%define JXLC_HEIGHT        20
%define JXLC_INTR_W        24
%define JXLC_INTR_H        28
%define JXLC_PREV_W        32
%define JXLC_PREV_H        36
%define JXLC_FLAGS         40
%define JXLC_LEVEL         44
%define JXLC_ORIENTATION   48
%define JXLC_TPS_NUM       52
%define JXLC_TPS_DEN       56
%define JXLC_NUM_LOOPS     60
%define JXLC_N_SEGMENTS    64
%define JXLC_N_BOXES       68
%define JXLC_N_BROB        72
%define JXLC_N_JXLP        76
%define JXLC_FIRST_CS_OFF  80
%define JXLC_HDR_BITS      88
%define JXLC_BOX_MASK      96
%define JXLC_BROB_INNER    104
%define JXLC_ERROR_OFF     112

%define JXLC_OK            0
%define JXLC_NOT_JXL       1
%define JXLC_TRUNCATED     2
%define JXLC_BAD_CONTAINER 3
%define JXLC_UNSUPPORTED   4
%define JXLC_TOO_MANY      5
%define JXLC_BAD_HEAD      6
%define JXLC_ARG           7

%define JXLC_F_CONTAINER   0x00000001
%define JXLC_F_NAKED       0x00000002
%define JXLC_F_ANIMATED    0x00000004
%define JXLC_F_PREVIEW     0x00000008
%define JXLC_F_INTRINSIC   0x00000010
%define JXLC_F_EXIF        0x00000020
%define JXLC_F_XML         0x00000040
%define JXLC_F_JUMB        0x00000080
%define JXLC_F_UUID        0x00000100
%define JXLC_F_JBRD        0x00000200
%define JXLC_F_JXLI        0x00000400
%define JXLC_F_BROB        0x00000800
%define JXLC_F_LEVEL10     0x00001000
%define JXLC_F_ALL_DEFAULT 0x00002000
%define JXLC_F_EXTRA       0x00004000
%define JXLC_F_TIMECODE    0x00008000
%define JXLC_F_UNKNOWN_BOX 0x00010000
%define JXLC_F_MINOR1      0x00020000
%define JXLC_F_SMALL_HDR   0x00040000
%define JXLC_F_NEEDS_L10   0x00080000
%define JXLC_F_ORIENT      0x00100000
%define JXLC_F_JXLP        0x00200000

%define JXLC_B_SIG         0x01
%define JXLC_B_FTYP        0x02
%define JXLC_B_JXLL        0x04
%define JXLC_B_JXLC        0x08
%define JXLC_B_JXLP        0x10
%define JXLC_B_BROB        0x20
%define JXLC_B_EXIF        0x40
%define JXLC_B_XML         0x80
%define JXLC_B_JUMB        0x100
%define JXLC_B_UUID        0x200
%define JXLC_B_JBRD        0x400
%define JXLC_B_JXLI        0x800
%define JXLC_B_UNKNOWN     0x1000

section .rdata
align 8
; Distributions U32 du codestream : 4 entrees {dword nbits, dword base},
; nbits = -1 => constante base, sinon lire nbits et ajouter base.
JxlcDistSize:    dd 9,1, 13,1, 18,1, 30,1          ; SizeHeader x/y
JxlcDistPrev8:   dd -1,16, -1,32, 5,1, 9,33        ; PreviewHeader div8
JxlcDistPrev:    dd 6,1, 8,65, 10,321, 12,1345     ; PreviewHeader brut
JxlcDistTpsNum:  dd -1,100, -1,1000, 10,1, 30,1
JxlcDistTpsDen:  dd -1,1, -1,1001, 8,1, 10,1
JxlcDistLoops:   dd -1,0, 3,0, 16,0, 32,0
; Ratios largeur:hauteur, index 1..7 (paires num,den en octets).
JxlcRatios:      db 0,0, 1,1, 12,10, 4,3, 3,2, 16,9, 5,4, 2,1
JxlcSignature:   db 0x00,0x00,0x00,0x0C,'J','X','L',' ',0x0D,0x0A,0x87,0x0A

section .text

; ----------------------------------------------------------------------------
; JxlcRdBits(rcx=buf, rdx=out, r8=&bitpos, r9d=nbits 0..32) -> rax valeur
; Lecture LSB-first a travers la table de segments : l'en-tete peut etre
; a cheval sur une frontiere jxlp (piece d'un octet comprise). bitpos est
; absolu dans le codestream reassemble. CF=1 si fin du codestream.
; Preserve rbx, rbp, rdi, rsi, r12-r15. Bit a bit : l'identification lit
; moins de 400 bits, la simplicite prime, aucun enjeu de performance.
; ----------------------------------------------------------------------------
JxlcRdBits:
    push rbx
    push r12
    push r13
    push r14
    mov rbx,rcx                 ; buf
    mov r12,rdx                 ; out
    mov r13,r8                  ; &bitpos
    mov r14d,r9d                ; nbits
    xor r10d,r10d               ; valeur
    xor esi,esi                 ; i
.bitloop:
    cmp esi,r14d
    jae .done
    mov rax,[r13]
    mov r11,rax
    shr r11,3                   ; index octet dans le codestream
    mov ecx,[r12+JXLC_N_SEGMENTS]
    lea rdx,[r12+JXLC_SEGMENTS_OFF]
    xor r8d,r8d                 ; cumul des longueurs de segments
.segscan:
    test ecx,ecx
    jz .eof
    mov rax,[rdx+8]             ; longueur segment
    lea r9,[r8+rax]
    cmp r11,r9
    jb .found
    mov r8,r9
    add rdx,16
    dec ecx
    jmp .segscan
.found:
    mov rax,[rdx]               ; offset segment dans buf
    sub r11,r8
    add rax,r11
    movzx eax,byte [rbx+rax]
    mov rcx,[r13]
    and ecx,7
    shr eax,cl
    and eax,1
    mov ecx,esi
    shl rax,cl
    or r10,rax
    inc qword [r13]
    inc esi
    jmp .bitloop
.done:
    mov rax,r10
    clc
    jmp .out
.eof:
    xor eax,eax
    stc
.out:
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

; ----------------------------------------------------------------------------
; JxlcRdU32(rcx=buf, rdx=out, r8=&bitpos, r9=table distribution) -> rax
; Selecteur 2 bits puis constante ou BitsOffset. CF=1 si EOF.
; Preserve rbx, rbp, rdi, rsi, r12-r15 (via JxlcRdBits et ses push).
; ----------------------------------------------------------------------------
JxlcRdU32:
    push rbx
    push r12
    push r13
    push r14
    mov rbx,rcx
    mov r12,rdx
    mov r13,r8
    mov r14,r9                  ; table
    mov r9d,2
    call JxlcRdBits             ; rcx/rdx/r8 deja en place
    jc .out
    lea r14,[r14+rax*8]         ; entree choisie
    mov eax,[r14]               ; nbits
    cmp eax,-1
    je .const
    mov rcx,rbx
    mov rdx,r12
    mov r8,r13
    mov r9d,eax
    call JxlcRdBits
    jc .out
    mov edx,[r14+4]             ; base (zero-etendue)
    add rax,rdx
    clc
    jmp .out
.const:
    mov eax,[r14+4]
    clc
.out:
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

; ----------------------------------------------------------------------------
; JxlcRdSize(rcx=buf, rdx=out, r8=&bitpos, r9=&{dword w, dword h},
;            r10d=0 SizeHeader / 1 PreviewHeader) -> eax div8/small
; CF=1 si EOF (w/h non significatifs). Preserve les registres callee-saved.
; ----------------------------------------------------------------------------
JxlcRdSize:
    push rbx
    push r12
    push r13
    push r14
    push r15
    sub rsp,32                  ; [rsp]=h [rsp+8]=ratio [rsp+16]=div8
    mov rbx,rcx
    mov r12,rdx
    mov r13,r8
    mov r14,r9
    mov r15d,r10d
    mov r9d,1
    call JxlcRdBits             ; div8 / small
    jc .out
    mov [rsp+16],rax
    ; --- hauteur
    test r15d,r15d
    jnz .prev_h
    cmp qword [rsp+16],0
    je .size_h_u32
    mov rcx,rbx
    mov rdx,r12
    mov r8,r13
    mov r9d,5
    call JxlcRdBits
    jc .out
    inc rax
    shl rax,3                   ; (v+1)*8
    jmp .have_h
.size_h_u32:
    mov rcx,rbx
    mov rdx,r12
    mov r8,r13
    lea r9,[JxlcDistSize]
    call JxlcRdU32
    jc .out
    jmp .have_h
.prev_h:
    mov rcx,rbx
    mov rdx,r12
    mov r8,r13
    lea r9,[JxlcDistPrev]
    cmp qword [rsp+16],0
    je .prev_h_go
    lea r9,[JxlcDistPrev8]
.prev_h_go:
    call JxlcRdU32
    jc .out
    cmp qword [rsp+16],0
    je .have_h
    shl rax,3                   ; valeur div8 * 8
.have_h:
    mov [rsp],rax               ; h
    mov rcx,rbx
    mov rdx,r12
    mov r8,r13
    mov r9d,3
    call JxlcRdBits             ; ratio
    jc .out
    mov [rsp+8],rax
    test rax,rax
    jnz .ratio_w
    ; --- largeur codee, meme forme que la hauteur
    test r15d,r15d
    jnz .prev_w
    cmp qword [rsp+16],0
    je .size_w_u32
    mov rcx,rbx
    mov rdx,r12
    mov r8,r13
    mov r9d,5
    call JxlcRdBits
    jc .out
    inc rax
    shl rax,3
    jmp .have_w
.size_w_u32:
    mov rcx,rbx
    mov rdx,r12
    mov r8,r13
    lea r9,[JxlcDistSize]
    call JxlcRdU32
    jc .out
    jmp .have_w
.prev_w:
    mov rcx,rbx
    mov rdx,r12
    mov r8,r13
    lea r9,[JxlcDistPrev]
    cmp qword [rsp+16],0
    je .prev_w_go
    lea r9,[JxlcDistPrev8]
.prev_w_go:
    call JxlcRdU32
    jc .out
    cmp qword [rsp+16],0
    je .have_w
    shl rax,3
    jmp .have_w
.ratio_w:
    ; w = floor(h * num / den), h <= 2^30, num <= 16 : tient en 64 bits
    lea rcx,[JxlcRatios]
    mov rax,[rsp+8]
    movzx edx,byte [rcx+rax*2]      ; num
    movzx ecx,byte [rcx+rax*2+1]    ; den
    mov rax,[rsp]
    imul rax,rdx
    xor edx,edx
    div rcx
.have_w:
    mov [r14],eax               ; w (<= 2^31 par construction)
    mov rax,[rsp]
    mov [r14+4],eax             ; h
    mov eax,[rsp+16]            ; div8/small
    clc
.out:
    lea rsp,[rsp+32]
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

; ----------------------------------------------------------------------------
; JxlContainerIsJxl(rcx=buf, rdx=len) -> eax 0/1 nu/2 conteneur
; ----------------------------------------------------------------------------
JxlContainerIsJxl:
    test rcx,rcx
    jz .no
    cmp rdx,2
    jb .no
    cmp word [rcx],0x0AFF       ; FF 0A en memoire
    je .naked
    cmp rdx,12
    jb .no
    lea r8,[JxlcSignature]
    xor eax,eax
.cmp:
    cmp eax,12
    jae .container
    movzx edx,byte [rcx+rax]
    cmp dl,[r8+rax]
    jne .no
    inc eax
    jmp .cmp
.container:
    mov eax,2
    ret
.naked:
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; ----------------------------------------------------------------------------
; JxlContainerExtract(rcx=buf, rdx=len, r8=out) -> eax code
; Locaux : -8..-56 registres callee-saved sauvegardes, -64 buf, -72 len,
; -80 out, -88 pos, -96 etat codestream (0 aucun, 1 jxlc, 2 jxlp ouvert,
; 3 jxlp termine), -104 index jxlp attendu, -112 jxll vu, -120 bitpos,
; -128 taille box totale, -136 offset payload, -144 longueur payload,
; -152 type box (dword), -160 paire w/h temporaire, -168 brouillon.
; Registres de travail : rbx=buf, r12=len, r13=out, r14=pos, r15d=etat.
; ----------------------------------------------------------------------------
JxlContainerExtract:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rbx
    mov [rbp-16],r12
    mov [rbp-24],r13
    mov [rbp-32],r14
    mov [rbp-40],r15
    mov [rbp-48],rdi
    mov [rbp-56],rsi
    test r8,r8
    jz .arg_noout
    mov rbx,rcx
    mov r12,rdx
    mov r13,r8
    mov [rbp-64],rcx
    mov [rbp-72],rdx
    mov [rbp-80],r8
    ; zeroer la struct entiere
    mov rdi,r13
    mov ecx,JXLC_STRUCT_SIZE/8
    xor eax,eax
    rep stosq
    mov dword [r13+JXLC_LEVEL],5
    mov dword [r13+JXLC_ORIENTATION],1
    test rbx,rbx
    jz .err_arg
    test r12,r12
    jz .err_trunc0              ; fichier vide : tronque, pas "autre format"
    ; --- codestream nu ?
    cmp r12,2
    jb .short
    cmp word [rbx],0x0AFF
    je .naked
    ; --- signature conteneur ?
    cmp r12,12
    jb .short
    lea rsi,[JxlcSignature]
    xor ecx,ecx
.sigcmp:
    cmp ecx,12
    jae .container
    movzx eax,byte [rbx+rcx]
    cmp al,[rsi+rcx]
    jne .err_notjxl
    inc ecx
    jmp .sigcmp
.short:
    ; len < 12 et pas FF 0A : prefixe de signature ou de FF 0A => tronque,
    ; sinon ce n'est pas du JPEG XL.
    cmp byte [rbx],0xFF
    je .err_trunc0              ; FF seul (len 1) : debut possible de FF 0A
    lea rsi,[JxlcSignature]
    xor ecx,ecx
.shortcmp:
    cmp rcx,r12
    jae .err_trunc0             ; prefixe exact de la signature
    movzx eax,byte [rbx+rcx]
    cmp al,[rsi+rcx]
    jne .err_notjxl
    inc ecx
    jmp .shortcmp

.naked:
    or dword [r13+JXLC_FLAGS],JXLC_F_NAKED
    mov [r13+JXLC_CS_LEN],r12
    mov [r13+JXLC_CS_PTR],rbx
    mov dword [r13+JXLC_N_SEGMENTS],1
    mov qword [r13+JXLC_SEGMENTS_OFF],0
    mov [r13+JXLC_SEGMENTS_OFF+8],r12
    mov qword [r13+JXLC_FIRST_CS_OFF],0
    jmp .head

.container:
    or dword [r13+JXLC_FLAGS],JXLC_F_CONTAINER
    or qword [r13+JXLC_BOX_MASK],JXLC_B_SIG
    mov dword [r13+JXLC_N_BOXES],1
    mov r14,12                  ; pos apres signature
    mov qword [rbp-96],0        ; etat
    mov qword [rbp-104],0       ; index jxlp attendu
    mov qword [rbp-112],0       ; jxll vu
    xor r15d,r15d
    ; --- ftyp obligatoire
    mov rax,r12
    sub rax,r14
    cmp rax,8
    jb .err_trunc_pos           ; signature seule ou ftyp tronque
    call .box_header            ; -> [rbp-128] totale, -136/-144 payload, -152 type
    jc .err_from_header
    cmp dword [rbp-152],'ftyp'
    jne .err_bad_pos
    cmp qword [rbp-144],12       ; major, minor and one compatible brand
    jb .err_bad_pos
    mov rax,[rbp-144]
    and eax,3
    jnz .err_bad_pos            ; taille ftyp multiple de 4
    mov rax,[rbp-136]
    cmp dword [rbx+rax],'jxl '  ; major brand
    jne .err_bad_pos
    mov eax,[rbx+rax+4]
    bswap eax                   ; minor version BE
    cmp eax,1
    ja .err_bad_pos
    test eax,eax
    jz .minor_ok
    or dword [r13+JXLC_FLAGS],JXLC_F_MINOR1
.minor_ok:
    ; "jxl " parmi les brands compatibles (payload+8, pas de 4)
    mov rcx,[rbp-136]
    add rcx,8
    mov rdx,[rbp-136]
    add rdx,[rbp-144]
.brandscan:
    cmp rcx,rdx
    jae .err_bad_pos            ; brand compatible jxl absent
    cmp dword [rbx+rcx],'jxl '
    je .brand_ok
    add rcx,4
    jmp .brandscan
.brand_ok:
    or qword [r13+JXLC_BOX_MASK],JXLC_B_FTYP
    inc dword [r13+JXLC_N_BOXES]
    add r14,[rbp-128]

    ; --- boucle boxes
.boxloop:
    cmp r14,r12
    jae .boxes_done
    mov rax,r12
    sub rax,r14
    cmp rax,8
    jb .err_bad_pos             ; residu < 8 octets : pas une box
    call .box_header
    jc .err_from_header
    inc dword [r13+JXLC_N_BOXES]
    mov eax,[rbp-152]
    cmp eax,'jxlc'
    je .box_jxlc
    cmp eax,'jxlp'
    je .box_jxlp
    cmp eax,'jxll'
    je .box_jxll
    cmp eax,'brob'
    je .box_brob
    cmp eax,'Exif'
    je .box_exif
    cmp eax,'xml '
    je .box_xml
    cmp eax,'jumb'
    je .box_jumb
    cmp eax,'uuid'
    je .box_uuid
    cmp eax,'jbrd'
    je .box_jbrd
    cmp eax,'jxli'
    je .box_jxli
    cmp eax,'JXL '
    je .err_bad_pos             ; signature repetee
    cmp eax,'ftyp'
    je .err_bad_pos             ; ftyp repete
    or dword [r13+JXLC_FLAGS],JXLC_F_UNKNOWN_BOX
    or qword [r13+JXLC_BOX_MASK],JXLC_B_UNKNOWN
    jmp .box_next

.box_jxlc:
    test r15d,r15d
    jnz .err_bad_pos            ; jxlc double ou melange jxlp
    mov r15d,1
    or qword [r13+JXLC_BOX_MASK],JXLC_B_JXLC
    mov rax,[rbp-136]
    mov [r13+JXLC_FIRST_CS_OFF],rax
    lea rax,[rbx+rax]
    mov [r13+JXLC_CS_PTR],rax
    mov rcx,[rbp-136]
    mov rdx,[rbp-144]
    call .add_segment           ; CF=1 si trop de segments (impossible ici)
    jc .err_toomany_pos
    jmp .box_next

.box_jxlp:
    cmp r15d,1
    je .err_bad_pos             ; melange jxlc + jxlp
    cmp r15d,3
    je .err_bad_pos             ; piece apres la derniere
    cmp qword [rbp-144],4
    jb .err_bad_pos             ; pas de place pour l'index
    mov rax,[rbp-136]
    mov eax,[rbx+rax]
    bswap eax                   ; index BE, bit haut = derniere piece
    mov edx,eax
    and edx,0x7FFFFFFF
    cmp rdx,[rbp-104]
    jne .err_bad_pos            ; hors sequence (minor 1 compris : refuse)
    inc qword [rbp-104]
    inc dword [r13+JXLC_N_JXLP]
    or dword [r13+JXLC_FLAGS],JXLC_F_JXLP
    or qword [r13+JXLC_BOX_MASK],JXLC_B_JXLP
    mov r15d,2
    test eax,eax
    jns .jxlp_payload
    mov r15d,3                  ; derniere piece
.jxlp_payload:
    cmp qword [rbp-144],4
    je .box_next                ; piece vide : compte, pas de segment
    cmp qword [r13+JXLC_CS_LEN],0
    jne .jxlp_add
    mov rax,[rbp-136]
    add rax,4
    mov [r13+JXLC_FIRST_CS_OFF],rax
.jxlp_add:
    mov rcx,[rbp-136]
    add rcx,4
    mov rdx,[rbp-144]
    sub rdx,4
    call .add_segment
    jc .err_toomany_pos
    jmp .box_next

.box_jxll:
    cmp qword [rbp-112],0
    jne .err_bad_pos            ; jxll double
    test r15d,r15d
    jnz .err_bad_pos            ; jxll apres le codestream
    cmp qword [rbp-144],1
    jne .err_bad_pos
    mov rax,[rbp-136]
    movzx eax,byte [rbx+rax]
    cmp eax,5
    je .jxll_ok
    cmp eax,10
    jne .err_bad_pos
    or dword [r13+JXLC_FLAGS],JXLC_F_LEVEL10
.jxll_ok:
    mov [r13+JXLC_LEVEL],eax
    mov qword [rbp-112],1
    or qword [r13+JXLC_BOX_MASK],JXLC_B_JXLL
    jmp .box_next

.box_brob:
    inc dword [r13+JXLC_N_BROB]
    or dword [r13+JXLC_FLAGS],JXLC_F_BROB
    or qword [r13+JXLC_BOX_MASK],JXLC_B_BROB
    cmp qword [rbp-144],4
    jb .err_bad_pos             ; pas de type interne
    mov rax,[rbp-136]
    mov eax,[rbx+rax]           ; type interne (4CC en memoire)
    cmp dword [r13+JXLC_N_BROB],1
    jne .brob_inner_done
    mov [r13+JXLC_BROB_INNER],eax
.brob_inner_done:
    mov edx,eax
    and edx,0x00FFFFFF
    cmp edx,'jxl'
    je .err_bad_pos             ; jamais compresse selon la spec
    cmp edx,'JXL'
    je .err_bad_pos
    cmp eax,'jbrd'
    je .err_bad_pos
    cmp eax,'ftyp'
    je .err_bad_pos
    ; metadonnee compressee : signalee, contenu Brotli ignore (voir en-tete)
    cmp eax,'Exif'
    je .brob_exif
    cmp eax,'xml '
    je .brob_xml
    cmp eax,'jumb'
    je .brob_jumb
    cmp eax,'uuid'
    je .brob_uuid
    or dword [r13+JXLC_FLAGS],JXLC_F_UNKNOWN_BOX
    or qword [r13+JXLC_BOX_MASK],JXLC_B_UNKNOWN
    jmp .box_next
.brob_exif:
    or dword [r13+JXLC_FLAGS],JXLC_F_EXIF
    or qword [r13+JXLC_BOX_MASK],JXLC_B_EXIF
    jmp .box_next
.brob_xml:
    or dword [r13+JXLC_FLAGS],JXLC_F_XML
    or qword [r13+JXLC_BOX_MASK],JXLC_B_XML
    jmp .box_next
.brob_jumb:
    or dword [r13+JXLC_FLAGS],JXLC_F_JUMB
    or qword [r13+JXLC_BOX_MASK],JXLC_B_JUMB
    jmp .box_next
.brob_uuid:
    or dword [r13+JXLC_FLAGS],JXLC_F_UUID
    or qword [r13+JXLC_BOX_MASK],JXLC_B_UUID
    jmp .box_next

.box_exif:
    or dword [r13+JXLC_FLAGS],JXLC_F_EXIF
    or qword [r13+JXLC_BOX_MASK],JXLC_B_EXIF
    jmp .box_next
.box_xml:
    or dword [r13+JXLC_FLAGS],JXLC_F_XML
    or qword [r13+JXLC_BOX_MASK],JXLC_B_XML
    jmp .box_next
.box_jumb:
    or dword [r13+JXLC_FLAGS],JXLC_F_JUMB
    or qword [r13+JXLC_BOX_MASK],JXLC_B_JUMB
    jmp .box_next
.box_uuid:
    cmp qword [rbp-144],16
    jb .err_bad_pos             ; type utilisateur 16 octets obligatoire
    or dword [r13+JXLC_FLAGS],JXLC_F_UUID
    or qword [r13+JXLC_BOX_MASK],JXLC_B_UUID
    jmp .box_next
.box_jbrd:
    or dword [r13+JXLC_FLAGS],JXLC_F_JBRD
    or qword [r13+JXLC_BOX_MASK],JXLC_B_JBRD
    jmp .box_next
.box_jxli:
    or dword [r13+JXLC_FLAGS],JXLC_F_JXLI
    or qword [r13+JXLC_BOX_MASK],JXLC_B_JXLI
    jmp .box_next

.box_next:
    add r14,[rbp-128]
    jmp .boxloop

.boxes_done:
    test r15d,r15d
    jz .err_bad_eof             ; aucun codestream
    cmp r15d,2
    je .err_bad_eof             ; jxlp sans derniere piece

    ; --- identification de la tete du codestream
.head:
    cmp qword [r13+JXLC_CS_LEN],2
    jb .err_badhead
    ; deux premiers octets via les segments (frontiere jxlp possible)
    mov qword [rbp-120],0       ; bitpos
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    mov r9d,16
    call JxlcRdBits
    jc .err_badhead
    cmp eax,0x0AFF              ; FF puis 0A, LSB-first
    jne .err_badhead
    ; SizeHeader
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    lea r9,[r13+JXLC_WIDTH]
    xor r10d,r10d
    call JxlcRdSize
    jc .err_trunc_head
    test eax,eax
    jz .not_small
    or dword [r13+JXLC_FLAGS],JXLC_F_SMALL_HDR
.not_small:
    cmp dword [r13+JXLC_WIDTH],0
    je .err_badhead
    cmp dword [r13+JXLC_HEIGHT],0
    je .err_badhead
    ; limites niveau 5 : signalees, pas refusees
    cmp dword [r13+JXLC_WIDTH],262144
    ja .needs_l10
    cmp dword [r13+JXLC_HEIGHT],262144
    ja .needs_l10
    mov eax,[r13+JXLC_WIDTH]
    mov edx,[r13+JXLC_HEIGHT]
    imul rax,rdx
    cmp rax,268435456
    jbe .dims_ok
.needs_l10:
    or dword [r13+JXLC_FLAGS],JXLC_F_NEEDS_L10
.dims_ok:
    ; ImageMetadata : all_default ?
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    mov r9d,1
    call JxlcRdBits
    jc .err_trunc_head
    test eax,eax
    jz .not_all_default
    or dword [r13+JXLC_FLAGS],JXLC_F_ALL_DEFAULT
    jmp .head_done
.not_all_default:
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    mov r9d,1
    call JxlcRdBits             ; extra_fields
    jc .err_trunc_head
    test eax,eax
    jz .head_done
    or dword [r13+JXLC_FLAGS],JXLC_F_EXTRA
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    mov r9d,3
    call JxlcRdBits             ; orientation - 1
    jc .err_trunc_head
    inc eax
    mov [r13+JXLC_ORIENTATION],eax
    cmp eax,1
    je .orient_ok
    or dword [r13+JXLC_FLAGS],JXLC_F_ORIENT
.orient_ok:
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    mov r9d,1
    call JxlcRdBits             ; have_intrinsic_size
    jc .err_trunc_head
    test eax,eax
    jz .no_intrinsic
    or dword [r13+JXLC_FLAGS],JXLC_F_INTRINSIC
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    lea r9,[r13+JXLC_INTR_W]
    xor r10d,r10d
    call JxlcRdSize
    jc .err_trunc_head
.no_intrinsic:
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    mov r9d,1
    call JxlcRdBits             ; have_preview
    jc .err_trunc_head
    test eax,eax
    jz .no_preview
    or dword [r13+JXLC_FLAGS],JXLC_F_PREVIEW
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    lea r9,[r13+JXLC_PREV_W]
    mov r10d,1
    call JxlcRdSize
    jc .err_trunc_head
.no_preview:
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    mov r9d,1
    call JxlcRdBits             ; have_animation : identification 1re frame
    jc .err_trunc_head
    test eax,eax
    jz .head_done
    or dword [r13+JXLC_FLAGS],JXLC_F_ANIMATED
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    lea r9,[JxlcDistTpsNum]
    call JxlcRdU32
    jc .err_trunc_head
    mov [r13+JXLC_TPS_NUM],eax
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    lea r9,[JxlcDistTpsDen]
    call JxlcRdU32
    jc .err_trunc_head
    mov [r13+JXLC_TPS_DEN],eax
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    lea r9,[JxlcDistLoops]
    call JxlcRdU32
    jc .err_trunc_head
    mov [r13+JXLC_NUM_LOOPS],eax
    mov rcx,rbx
    mov rdx,r13
    lea r8,[rbp-120]
    mov r9d,1
    call JxlcRdBits             ; have_timecodes
    jc .err_trunc_head
    test eax,eax
    jz .head_done
    or dword [r13+JXLC_FLAGS],JXLC_F_TIMECODE
.head_done:
    mov rax,[rbp-120]
    sub rax,16                  ; bits apres FF 0A
    mov [r13+JXLC_HDR_BITS],rax
    xor eax,eax
    jmp .ret

    ; --- sous-routine locale : en-tete de box a r14
    ; Entree : rbx=buf r12=len r14=pos, reste >= 8 garanti par l'appelant.
    ; Sortie : [rbp-128]=taille totale, [rbp-136]=offset payload,
    ; [rbp-144]=longueur payload, [rbp-152]=type ; CF=1 + eax=code si
    ; erreur (2 tronque, 3 mauvais). Preserve rbx, r12-r15.
.box_header:
    mov eax,[rbx+r14]
    bswap eax                   ; taille 32 bits BE
    mov edx,[rbx+r14+4]
    mov [rbp-152],edx           ; type
    cmp eax,1
    je .bh_large
    test eax,eax
    jz .bh_to_eof
    cmp eax,8
    jb .bh_bad
    mov [rbp-128],rax           ; zero-etendue par bswap dans eax
    lea rax,[r14+8]
    mov [rbp-136],rax
    mov rax,[rbp-128]
    sub rax,8
    mov [rbp-144],rax
    jmp .bh_check
.bh_to_eof:
    mov rax,r12
    sub rax,r14
    mov [rbp-128],rax
    lea rax,[r14+8]
    mov [rbp-136],rax
    mov rax,[rbp-128]
    sub rax,8
    mov [rbp-144],rax
    jmp .bh_check
.bh_large:
    mov rax,r12
    sub rax,r14
    cmp rax,16
    jb .bh_trunc
    mov rax,[rbx+r14+8]
    bswap rax                   ; largesize BE 64 bits
    cmp rax,16
    jb .bh_bad
    mov [rbp-128],rax
    lea rax,[r14+16]
    mov [rbp-136],rax
    mov rax,[rbp-128]
    sub rax,16
    mov [rbp-144],rax
.bh_check:
    mov rax,r12
    sub rax,r14                 ; reste
    cmp [rbp-128],rax
    ja .bh_trunc
    clc
    ret
.bh_trunc:
    mov eax,JXLC_TRUNCATED
    stc
    ret
.bh_bad:
    mov eax,JXLC_BAD_CONTAINER
    stc
    ret

    ; --- sous-routine locale : ajouter un segment (rcx=off, rdx=len)
    ; Longueur 0 : rien (piece vide ou jxlc vide, cs_len reste 0 et la
    ; tete echouera en code 6). CF=1 si table pleine. Preserve rbx, r12-r15.
.add_segment:
    test rdx,rdx
    jz .as_ok
    mov eax,[r13+JXLC_N_SEGMENTS]
    cmp eax,JXLC_MAX_SEGMENTS
    jae .as_full
    lea r8,[r13+JXLC_SEGMENTS_OFF]
    lea r8,[r8+rax*8]
    lea r8,[r8+rax*8]           ; &segments[n], entree de 16 octets
    mov [r8],rcx
    mov [r8+8],rdx
    inc dword [r13+JXLC_N_SEGMENTS]
    add [r13+JXLC_CS_LEN],rdx
.as_ok:
    clc
    ret
.as_full:
    stc
    ret

    ; --- erreurs : error_off puis code dans eax
.err_from_header:
    mov [r13+JXLC_ERROR_OFF],r14
    jmp .ret                    ; eax deja pose par .box_header
.err_trunc_pos:
    mov [r13+JXLC_ERROR_OFF],r14
    mov eax,JXLC_TRUNCATED
    jmp .ret
.err_bad_pos:
    mov [r13+JXLC_ERROR_OFF],r14
    mov eax,JXLC_BAD_CONTAINER
    jmp .ret
.err_toomany_pos:
    mov [r13+JXLC_ERROR_OFF],r14
    mov eax,JXLC_TOO_MANY
    jmp .ret
.err_bad_eof:
    mov [r13+JXLC_ERROR_OFF],r12
    mov eax,JXLC_BAD_CONTAINER
    jmp .ret
.err_badhead:
    mov rax,[r13+JXLC_FIRST_CS_OFF]
    mov [r13+JXLC_ERROR_OFF],rax
    mov eax,JXLC_BAD_HEAD
    jmp .ret
.err_trunc_head:
    mov [r13+JXLC_ERROR_OFF],r12
    mov eax,JXLC_TRUNCATED
    jmp .ret
.err_notjxl:
    mov qword [r13+JXLC_ERROR_OFF],0
    mov eax,JXLC_NOT_JXL
    jmp .ret
.err_trunc0:
    mov qword [r13+JXLC_ERROR_OFF],0
    mov eax,JXLC_TRUNCATED
    jmp .ret
.err_arg:
    mov eax,JXLC_ARG
    jmp .ret
.arg_noout:
    mov eax,JXLC_ARG
    ; restaurer sans struct : memes locaux
.ret:
    mov rbx,[rbp-8]
    mov r12,[rbp-16]
    mov r13,[rbp-24]
    mov r14,[rbp-32]
    mov r15,[rbp-40]
    mov rdi,[rbp-48]
    mov rsi,[rbp-56]
    leave
    ret

; ----------------------------------------------------------------------------
; JxlContainerCopy(rcx=buf, rdx=out, r8=dst, r9=dst_cap) -> eax code
; Reassemblage jxlp (ou copie contiguë) dans dst, rien ecrit si cap < cs_len.
; La somme des segments est revalidee contre cs_len (struct incoherente :
; code 3, dst partiellement ecrit dans ce seul cas d'abus d'API).
; ----------------------------------------------------------------------------
JxlContainerCopy:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rbx
    mov [rbp-16],r12
    mov [rbp-24],r13
    mov [rbp-32],rdi
    mov [rbp-40],rsi
    test rcx,rcx
    jz .arg
    test rdx,rdx
    jz .arg
    mov rbx,rcx                 ; buf
    mov r12,rdx                 ; out
    mov r13,r8                  ; dst courant
    cmp qword [r12+JXLC_CS_LEN],0
    je .ok                      ; rien a copier, dst peut etre nul
    test r8,r8
    jz .arg
    cmp r9,[r12+JXLC_CS_LEN]
    jb .cap
    cmp dword [r12+JXLC_N_SEGMENTS],JXLC_MAX_SEGMENTS
    ja .bad
    xor r10d,r10d               ; total copie
    xor r11d,r11d               ; i segment
.segloop:
    cmp r11d,[r12+JXLC_N_SEGMENTS]
    jae .check_total
    lea rax,[r12+JXLC_SEGMENTS_OFF]
    lea rax,[rax+r11*8]
    lea rax,[rax+r11*8]         ; &segments[i]
    mov rsi,[rax]
    add rsi,rbx                 ; source
    mov rcx,[rax+8]             ; longueur
    add r10,rcx
    cmp r10,[r12+JXLC_CS_LEN]
    ja .bad                     ; somme incoherente : stop avant debordement
    mov rdi,r13
    rep movsb
    mov r13,rdi
    inc r11d
    jmp .segloop
.check_total:
    cmp r10,[r12+JXLC_CS_LEN]
    jne .bad
.ok:
    xor eax,eax
    jmp .ret
.cap:
    mov eax,JXLC_TRUNCATED
    jmp .ret
.bad:
    mov eax,JXLC_BAD_CONTAINER
    jmp .ret
.arg:
    mov eax,JXLC_ARG
.ret:
    mov rbx,[rbp-8]
    mov r12,[rbp-16]
    mov r13,[rbp-24]
    mov rdi,[rbp-32]
    mov rsi,[rbp-40]
    leave
    ret
