; ============================================================================
; webp.inc - decodeur WebP lossless (VP8L) complet, 100% assembleur maison
; NASM x86-64 Haswell, aucun appel Windows, aucune librairie : fonction pure
; memoire -> BGRA. Code original d'apres la specification publique du
; bitstream WebP Lossless (VP8L).
;
; Interface (identique aux autres decodeurs de decoders.inc) :
;   DecodeWebpNative(rcx=buf, rdx=len, r8d=thumbSize, r9=info)
;   info : +0 srcW +4 srcH +8 outW +12 outH (dwords)
;          +16 outPtr (BGRA pleine resolution) +24 workPtr +32 workSize
;          +40 scaleDenom (=1) +44 format (='W') +48 outCap +56 workNeeded
;   Retour eax : 1 ok, 0 refus/echec, 2 outCap insuffisant (src/out poses),
;                3 workSize insuffisant (workNeeded pose, reessayer),
;                4 sans decodeur (VP8 lossy / animation : conteneur
;                RIFF/WEBP valide mais aucun chunk VP8L de premier niveau ;
;                l'appelant mappe raison=7, jamais raison=3)
;   info+64 detail : sous-code | code chunk image<<8 | flags VP8X<<16 |
;       masque vu<<24 (1 anim, 2 VP8, 4 ALPH, 8 VP8X, 16 VP8L).
;       Codes chunk : 1 VP8, 2 VP8L, 3 VP8X, 4 ALPH, 5 ANIM, 6 ANMF,
;       7 ICCP, 8 EXIF, 9 XMP, 10 autre. Sous-codes : 16 outCap,
;       17 workCap, 27 sans decodeur, 28 conteneur invalide,
;       29 chunk tronque avant image, 30 VP8L en-tete/dims,
;       31 VP8L decode. srcW/H = canvas VP8X si present, sinon VP8L.
;   Classification robuste : borne RIFF declaree respectee (garbage
;       apres RIFF ignore), chunk tronque apres VP8/ANIM/ANMF vu ou
;       ALPH tronque = sans decodeur (4), chunk tronque apres VP8L vu
;       ignore (decode VP8L). Avant : ces cas retournaient 0 =
;       raison=3 (ajimg-141922.webp du log v28, VP8X+ALPH+VP8).
;       v30 : ICCP tronque avant le chunk image (ajimg du log v29,
;       VP8X flags 0x38, canvas 2048x2048, detail 0x0838031D) =
;       retour 4 sans decodeur, detail 29 conserve : le chunk image
;       est inaccessible derriere le profil tronque, placeholder
;       raison=7, pas un refus decodeur raison=3.
; Pleine resolution toujours (MakeThumb reduit ensuite), plafond 64 Mpx.
; Conteneur RIFF/WEBP : chunk VP8L cherche parmi les chunks de premier
; niveau (donc VP8X + VP8L accepte ; VP8 lossy, VP8X+ALPH+VP8 et
; animation -> retour 4 sans decodeur, v27 : le dispatch ne testait que
; le premier chunk, un VP8X lossy tombait ici en refus 0 = raison 3).
;
; VP8L couvert integralement :
;  - en-tete signature 0x2f, dimensions 14 bits, alpha, version 0
;  - 4 transforms, dans n'importe quel ordre, chacun au plus une fois :
;    predicteur (14 modes + 14/15 = noir comme libwebp), cross-color,
;    subtract-green, color-index (palette delta, indices packs 1/2/4/8 bpp)
;  - meta Huffman (image d'entropie, jusqu'a 4096 groupes)
;  - Huffman simple et normal (code lengths, repetitions 16/17/18,
;    max_symbol tronque, symbole unique sans bits, Kraft verifie)
;  - LZ77 (longueurs 1..4096, distances codees prefixe, table des 120
;    distances spatiales + distances scan-line)
;  - cache couleurs 1..11 bits (hash 0x1e35a7bd)
; Les sous-images (tuiles predicteur/cross-color, palette, entropie) sont
; decodees par le meme moteur entropique (cache + 5 codes + LZ77).
;
; Performance : table de Huffman 10 bits par code (repli bit a bit pour les
; codes > 10 bits), lecteur de bits 64 bits recharge par qword, predicteur
; et additions par canal en SWAR quand possible.
;
; Memoire work (calculee depuis W,H ; retour 3 + workNeeded si trop petit,
; l'appelant agrandit et rappelle depuis le debut) :
;   bufA pixels ARGB W*H*4, tuiles predicteur/cross/entropie
;   3 * ceil(W/4)*ceil(H/4)*4, palette 1 Kio, cache 8 Kio, scratch 8 Kio,
;   groupes Huffman 27472 octets/groupe, bufB (expansion palette seulement,
;   demande en retour 3 au moment de l'inversion si absent).
; ============================================================================
%ifndef WEBP_INC_INCLUDED
%define WEBP_INC_INCLUDED

%define WL_GROUP_SIZE   27472
%define WL_OFF_RED      8960
%define WL_OFF_BLUE     13696
%define WL_OFF_ALPHA    18432
%define WL_OFF_DIST     23168
; structure d'un code Huffman : table 1024*4 @0, counts u16[16] @4096,
; firstcode u16[16] @4128, firstidx u16[16] @4160, single i32 @4192,
; alphabet i32 @4196, symboles tries u16[] @4200
%define WL_CODE_COUNTS  4096
%define WL_CODE_FIRST   4128
%define WL_CODE_FIDX    4160
%define WL_CODE_SINGLE  4192
%define WL_CODE_ALPHA   4196
%define WL_CODE_SYMS    4200
; scratch : code CL @0 (4304), longueurs @4304 (2328), longueurs CL @6656
%define WL_SCR_LENGTHS  4304
%define WL_SCR_CLLEN    6656

section .data
wl_cl_order db 17,18,0,1,2,3,4,5,16,6,7,8,9,10,11,12,13,14,15
; 120 distances spatiales (xi,yi) signees, code 1..120
wl_dist_table db 0,1, 1,0, 1,1, -1,1, 0,2, 2,0, 1,2, -1,2, 2,1, -2,1
              db 2,2, -2,2, 0,3, 3,0, 1,3, -1,3, 3,1, -3,1, 2,3, -2,3
              db 3,2, -3,2, 0,4, 4,0, 1,4, -1,4, 4,1, -4,1, 3,3, -3,3
              db 2,4, -2,4, 4,2, -4,2, 0,5, 3,4, -3,4, 4,3, -4,3, 5,0
              db 1,5, -1,5, 5,1, -5,1, 2,5, -2,5, 5,2, -5,2, 4,4, -4,4
              db 3,5, -3,5, 5,3, -5,3, 0,6, 6,0, 1,6, -1,6, 6,1, -6,1
              db 2,6, -2,6, 6,2, -6,2, 4,5, -4,5, 5,4, -5,4, 3,6, -3,6
              db 6,3, -6,3, 0,7, 7,0, 1,7, -1,7, 5,5, -5,5, 7,1, -7,1
              db 4,6, -4,6, 6,4, -6,4, 2,7, -2,7, 7,2, -7,2, 3,7, -3,7
              db 7,3, -7,3, 5,6, -5,6, 6,5, -6,5, 8,0, 4,7, -4,7, 7,4
              db -7,4, 8,1, 8,2, 6,6, -6,6, 8,3, 5,7, -5,7, 7,5, -7,5
              db 8,4, 6,7, -6,7, 7,6, -7,6, 8,5, 7,7, -7,7, 8,6, 8,7
align 32
wl_subgreen_shuffle:
    db 1,0x80,1,0x80,5,0x80,5,0x80,9,0x80,9,0x80,13,0x80,13,0x80
    db 1,0x80,1,0x80,5,0x80,5,0x80,9,0x80,9,0x80,13,0x80,13,0x80
section .text

; ----------------------------------------------------------------------------
; Etat partage : rbx = rbp du cadre DecodeWebpNative. Tous les helpers
; preserves rbx, rbp, rdi, rsi, r12-r15 ; detruisent rax, rcx, rdx, r8-r11.
; Offsets etat (depuis rbx) :
;  -8 buf  -16 len  -24 info  -32 chunk  -40 chunkLen  -48 bitPtr
;  -56 bitEnd  -64 bitBuf  -72 bitCnt  -80 consumed  -88 totalBits  -96 err
;  -104 W  -112 H  -120 curW  -128 workPtr  -136 workCap  -144 pixPtr
;  -152 pixCap  -160 bufA  -168 predTiles  -176 crossTiles  -184 entropy
;  -192 palette  -200 cache  -208 scratch  -216 groups  -224 groupsOff
;  -232 fixedNeed  -240 nTrans  -248 seen  descripteurs @-408 (4*40)
;  -416 mainCacheBits  -424 metaBits  -432 entropyTilesX  -440 entropyTilesY
;  -448 numGroups  -456 greenAlpha  -464 imgW  -472 imgH  -480 imgDest
;  -488 imgCacheBits  -496 imgMeta  -504 retTmp  -512 tileMax
; ----------------------------------------------------------------------------

; v32 budget dur par fichier (meme contrat que decoders.inc) :
; info+72 unites, info+80 deadline rdtsc, depassement detail 33.
WlBudgetInit:
    cmp qword [rcx+72],0
    jne .done
    push rcx
    push rdx
    mov qword [rcx+72],300000000
    rdtsc
    shl rdx,32
    or rax,rdx
    mov rdx,10000000000
    add rax,rdx
    mov rcx,[rsp+8]
    mov [rcx+80],rax
    pop rdx
    pop rcx
.done:
    ret
WlBudgetCharge:                 ; rcx=info rdx=unites -> eax 1/0
    push rcx
    push rdx
    push r8
    push r9
    mov rax,[rcx+72]
    mov r8,rax
    sub rax,rdx
    mov [rcx+72],rax
    test rax,rax
    js .over
    mov r9,rax
    shr r8,20
    shr r9,20
    cmp r8,r9
    je .ok
    cmp qword [rcx+80],0
    je .ok
    mov r8,rcx
    rdtsc
    shl rdx,32
    or rax,rdx
    cmp rax,[r8+80]
    jae .over2
.ok:
    mov eax,1
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret
.over2:
    mov rcx,r8
.over:
    mov byte [rcx+64],33
    xor eax,eax
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret

; WlRefill : recharge bitBuf (bits valides = bitCnt, zeros au-dessus)
WlRefill:
    cmp qword [rbx-72],56
    ja .done
    mov rax,[rbx-48]
    cmp rax,[rbx-56]
    jae .done
    mov rcx,[rbx-56]
    sub rcx,rax                 ; octets disponibles
    mov rdx,64
    sub rdx,[rbx-72]
    shr rdx,3                   ; octets chargeables
    cmp rcx,rdx
    cmova rcx,rdx               ; rcx = nbytes (1..8)
    mov r9,rcx
    cmp qword [rbx-56],0        ; (garde les flags propres, sans effet)
    mov rdx,[rbx-56]
    sub rdx,rax
    cmp rdx,8
    jb .bytes
    mov rax,[rax]               ; qword brut
    mov r8,r9
    shl r8,3                    ; bits charges
    mov rdx,-1
    mov rcx,64
    sub rcx,r8
    shr rdx,cl                  ; masque nbytes*8 bits
    and rax,rdx
    mov rcx,[rbx-72]
    shl rax,cl
    or [rbx-64],rax
    add [rbx-48],r9
    add [rbx-72],r8
    ret
.bytes:
    ; fin de flux : octet par octet
    xor r8d,r8d                 ; bits charges
.bloop:
    test r9,r9
    jz .bdone
    mov rax,[rbx-48]
    movzx eax,byte [rax]
    mov rcx,[rbx-72]
    add rcx,r8
    shl rax,cl
    or [rbx-64],rax
    inc qword [rbx-48]
    add r8,8
    dec r9
    jmp .bloop
.bdone:
    add [rbx-72],r8
.done:
    ret

; WlReadBits(ecx=n 0..18) -> eax valeur ; pose err si depasse le chunk
WlReadBits:
    push rbp
    mov rbp,rsp
    push r12
    sub rsp,8
    mov r12d,ecx
    call WlRefill
    mov eax,1
    mov ecx,r12d
    shl eax,cl
    dec eax
    and eax,[rbx-64]
    mov r8,[rbx-64]
    mov ecx,r12d
    shr r8,cl
    mov [rbx-64],r8
    mov edx,r12d
    sub [rbx-72],rdx
    add [rbx-80],rdx
    mov rdx,[rbx-80]
    cmp rdx,[rbx-88]
    jbe .ok
    mov qword [rbx-96],1
.ok:
    add rsp,8
    pop r12
    pop rbp
    ret

; WlHuffDecode(rsi=code) -> eax symbole ; err pose si tronque/invalide
WlHuffDecode:
    mov eax,[rsi+WL_CODE_SINGLE]
    test eax,eax
    js .many
    ret
.many:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    sub rsp,32
    mov r12,rsi
    cmp qword [rbx-72],10
    jae .peek10
    call WlRefill
.peek10:
    mov rax,[rbx-64]
    and eax,1023
    mov eax,[r12+rax*4]         ; entree sym | len<<16
    test eax,eax
    jz .slow
    mov r13d,eax
    shr eax,16                  ; len
    cmp rax,[rbx-72]
    ja .trunc                   ; plus de bits que le flux n'en contient
    mov r8,[rbx-64]
    mov ecx,eax
    shr r8,cl
    mov [rbx-64],r8
    mov edx,eax
    sub [rbx-72],rdx
    add [rbx-80],rdx
    mov rdx,[rbx-80]
    cmp rdx,[rbx-88]
    ja .trunc
    mov eax,r13d
    and eax,0xffff
    jmp .ret
.slow:
    ; codes > 10 bits : canonique bit a bit
    mov qword [rbp-32],0        ; code courant
    mov qword [rbp-40],1        ; longueur
.sloop:
    cmp qword [rbp-40],15
    ja .trunc
    mov ecx,1
    call WlReadBits
    mov rdx,[rbp-32]
    shl rdx,1
    or rdx,rax
    mov [rbp-32],rdx
    mov rcx,[rbp-40]
    movzx eax,word [r12+WL_CODE_COUNTS+rcx*2]
    movzx edx,word [r12+WL_CODE_FIRST+rcx*2]
    mov r8,[rbp-32]
    sub r8,rdx                  ; index dans la longueur
    cmp r8,rax
    jae .snext
    movzx eax,word [r12+WL_CODE_FIDX+rcx*2]
    add rax,r8
    movzx eax,word [r12+WL_CODE_SYMS+rax*2]
    jmp .ret
.snext:
    inc qword [rbp-40]
    jmp .sloop
.trunc:
    mov qword [rbx-96],1
    xor eax,eax
.ret:
    add rsp,32
    pop r13
    pop r12
    pop rbp
    ret

; WlBuildCode(rsi=dest, rdx=longueurs byte[], ecx=alphabet) -> eax 1/0
; Construit table 10 bits + structures canoniques. Verifie Kraft.
WlBuildCode:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    push rdi
    sub rsp,120                 ; next_code u16[16] @rbp-88, off @rbp-120
    mov r12,rsi                 ; dest
    mov r13,rdx                 ; longueurs
    mov r14d,ecx                ; alphabet
    ; zero table + counts/first/fidx
    xor eax,eax
    mov rdi,r12
    mov ecx,1024
    rep stosd
    lea rdi,[r12+WL_CODE_COUNTS]
    mov ecx,24
    rep stosd                   ; 48 u16
    mov dword [r12+WL_CODE_SINGLE],-1
    mov [r12+WL_CODE_ALPHA],r14d
    ; comptage
    xor r15d,r15d               ; total symboles
    xor r8d,r8d                 ; i
.count:
    cmp r8d,r14d
    jae .counted
    movzx eax,byte [r13+r8]
    cmp eax,15
    ja .fail
    test eax,eax
    jz .cnext
    inc word [r12+WL_CODE_COUNTS+rax*2]
    inc r15d
.cnext:
    inc r8d
    jmp .count
.counted:
    test r15d,r15d
    jz .fail
    cmp r15d,1
    je .single
    ; Kraft : left = 1 ; pour len 1..15 : left = 2*left - counts[len]
    mov r8d,1
    mov r9d,1
.kraft:
    cmp r9d,15
    ja .kraftdone
    shl r8d,1
    movzx eax,word [r12+WL_CODE_COUNTS+r9*2]
    sub r8d,eax
    js .fail
    inc r9d
    jmp .kraft
.kraftdone:
    test r8d,r8d
    jnz .fail
    ; firstcode / firstidx / next_code / off
    xor r8d,r8d                 ; code
    xor r9d,r9d                 ; index symbole trie
    mov r10d,1                  ; len
.first:
    cmp r10d,15
    ja .firstdone
    mov [r12+WL_CODE_FIRST+r10*2],r8w
    mov [rbp-88+r10*2],r8w      ; next_code[len]
    mov [r12+WL_CODE_FIDX+r10*2],r9w
    mov [rbp-120+r10*2],r9w     ; off[len]
    movzx eax,word [r12+WL_CODE_COUNTS+r10*2]
    add r9d,eax
    add r8d,eax
    shl r8d,1
    inc r10d
    jmp .first
.firstdone:
    ; attribution des codes, symboles tries, table
    xor r8d,r8d                 ; symbole i
.assign:
    cmp r8d,r14d
    jae .ok
    movzx r9d,byte [r13+r8]     ; len
    test r9d,r9d
    jz .anext
    movzx eax,word [rbp-88+r9*2] ; code
    inc word [rbp-88+r9*2]
    movzx edx,word [rbp-120+r9*2]
    inc word [rbp-120+r9*2]
    mov [r12+WL_CODE_SYMS+rdx*2],r8w
    cmp r9d,10
    ja .anext
    ; index table = code renverse sur len bits (bit0 = premier bit lu)
    xor edx,edx                 ; rev
    mov r10d,eax                ; code tmp
    mov r11d,r9d
.rev:
    shl edx,1
    mov eax,r10d
    and eax,1
    or edx,eax
    shr r10d,1
    dec r11d
    jnz .rev
    mov eax,r9d
    shl eax,16
    or eax,r8d                  ; entree sym | len<<16
    mov r10d,1
    mov ecx,r9d
    shl r10d,cl                 ; pas = 1<<len
.fill:
    cmp edx,1024
    jae .anext
    mov [r12+rdx*4],eax
    add edx,r10d
    jmp .fill
.anext:
    inc r8d
    jmp .assign
.single:
    xor r8d,r8d
.find:
    cmp r8d,r14d
    jae .fail
    movzx eax,byte [r13+r8]
    test eax,eax
    jnz .found
    inc r8d
    jmp .find
.found:
    cmp eax,1
    jne .fail                   ; symbole unique : longueur 1 imposee
    mov [r12+WL_CODE_SINGLE],r8d
.ok:
    mov eax,1
    jmp .ret
.fail:
    xor eax,eax
.ret:
    add rsp,120
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; WlReadCode(rsi=dest, ecx=alphabet) -> eax 1/0
; Code simple (1 bit =1) ou normal (longueurs codees, RLE 16/17/18).
WlReadCode:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    sub rsp,72                  ; locaux @rbp-40..
    mov r12,rsi                 ; dest
    mov r13d,ecx                ; alphabet
    mov rax,[rbx-208]
    lea r14,[rax+WL_SCR_LENGTHS] ; longueurs
    ; zero longueurs
    xor r8d,r8d
.zlen:
    cmp r8d,r13d
    jae .zlend
    mov byte [r14+r8],0
    inc r8d
    jmp .zlen
.zlend:
    mov ecx,1
    call WlReadBits
    cmp qword [rbx-96],0
    jne .fail
    test eax,eax
    jnz .simple
    ; --- normal : longueurs des longueurs de code
    mov rax,[rbx-208]
    lea rax,[rax+WL_SCR_CLLEN]
    mov [rbp-40],rax            ; cl_lengths
    xor r8d,r8d
.zcl:
    cmp r8d,19
    jae .zclend
    mov rax,[rbp-40]
    mov byte [rax+r8],0
    inc r8d
    jmp .zcl
.zclend:
    mov ecx,4
    call WlReadBits
    add eax,4
    mov [rbp-48],rax            ; num_cl
    mov qword [rbp-56],0        ; i
.clloop:
    mov rax,[rbp-56]
    cmp rax,[rbp-48]
    jae .cldone
    mov ecx,3
    call WlReadBits
    mov rcx,[rbp-56]
    lea rdx,[rel wl_cl_order]
    movzx edx,byte [rdx+rcx]
    mov rcx,[rbp-40]
    mov [rcx+rdx],al
    inc qword [rbp-56]
    jmp .clloop
.cldone:
    mov rsi,[rbx-208]           ; code CL dans scratch @0
    mov rdx,[rbp-40]
    mov ecx,19
    call WlBuildCode
    test eax,eax
    jz .fail
    ; max_symbol
    mov ecx,1
    call WlReadBits
    test eax,eax
    jz .maxalpha
    mov ecx,3
    call WlReadBits             ; x
    lea ecx,[rax*2+2]           ; length_nbits
    call WlReadBits
    add eax,2
    cmp eax,r13d
    ja .fail
    mov [rbp-64],rax            ; max_symbol
    jmp .declen
.maxalpha:
    mov eax,r13d
    mov [rbp-64],rax
.declen:
    mov qword [rbp-56],0        ; i
    mov qword [rbp-72],8        ; prev_len
    mov qword [rbp-80],0        ; tokens lus (max_symbol = nombre de tokens)
.dloop:
    mov rax,[rbp-56]
    cmp rax,r13
    jae .build
    mov rax,[rbp-80]
    cmp rax,[rbp-64]
    jae .build
    inc qword [rbp-80]
    mov rsi,[rbx-208]
    call WlHuffDecode
    cmp qword [rbx-96],0
    jne .fail
    cmp eax,16
    jb .dlit
    je .drep16
    cmp eax,17
    je .drep17
    cmp eax,18
    je .drep18
    jmp .fail
.dlit:
    mov rcx,[rbp-56]
    mov [r14+rcx],al
    inc qword [rbp-56]
    test eax,eax
    jz .dloop
    mov [rbp-72],rax            ; prev_len
    jmp .dloop
.drep16:
    mov ecx,2
    call WlReadBits
    add eax,3
    mov rdx,[rbp-72]            ; valeur = prev_len
    jmp .dfill
.drep17:
    mov ecx,3
    call WlReadBits
    add eax,3
    xor edx,edx
    jmp .dfill
.drep18:
    mov ecx,7
    call WlReadBits
    add eax,11
    xor edx,edx
.dfill:
    ; eax = repetitions, edx = valeur
    mov rcx,[rbp-56]
    mov r8,rcx
    add r8,rax
    cmp r8,r13                 ; ne doit pas depasser l'alphabet
    ja .fail
    xor r9d,r9d
.floop:
    cmp r9,rax
    jae .fdone
    mov [r14+rcx],dl
    inc rcx
    inc r9
    jmp .floop
.fdone:
    mov [rbp-56],rcx
    jmp .dloop
.build:
    cmp qword [rbx-96],0
    jne .fail
    mov rsi,r12
    mov rdx,r14
    mov ecx,r13d
    call WlBuildCode
    jmp .ret
    ; --- simple
.simple:
    mov ecx,1
    call WlReadBits
    mov [rbp-48],rax            ; num_syms-1
    mov ecx,1
    call WlReadBits
    test eax,eax
    jz .sym1bit
    mov ecx,8
    jmp .symread
.sym1bit:
    mov ecx,1
.symread:
    call WlReadBits
    mov [rbp-56],rax            ; sym0
    cmp eax,r13d
    jae .fail
    mov byte [r14+rax],1
    cmp qword [rbp-48],0
    je .build
    mov ecx,8
    call WlReadBits             ; sym1
    cmp eax,r13d
    jae .fail
    mov byte [r14+rax],1
    jmp .build
.fail:
    xor eax,eax
.ret:
    add rsp,72
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; WlPrefixValue(ecx=prefixe) -> eax valeur (longueur ou code distance)
WlPrefixValue:
    push rbp
    mov rbp,rsp
    push r12
    sub rsp,24
    cmp ecx,4
    jae .big
    lea eax,[rcx+1]
    jmp .ret
.big:
    mov r12d,ecx
    mov eax,ecx
    sub eax,2
    shr eax,1                   ; extra
    mov [rbp-24],rax
    mov edx,r12d
    and edx,1
    add edx,2
    mov ecx,eax
    shl edx,cl                  ; offset
    mov [rbp-32],rdx
    mov ecx,[rbp-24]
    call WlReadBits
    add eax,[rbp-32]
    inc eax
.ret:
    add rsp,24
    pop r12
    pop rbp
    ret

; WlCacheInsert(edx=pixel, ecx=cacheBits) ; detruit rax, rcx
WlCacheInsert:
    test ecx,ecx
    jz .done
    mov eax,edx
    imul eax,eax,0x1e35a7bd
    neg ecx
    add ecx,32
    shr eax,cl
    mov rcx,[rbx-200]
    mov [rcx+rax*4],edx
.done:
    ret

; WlDecodePixels : parametres dans l'etat (-464 imgW, -472 imgH, -480 dest,
; -488 cacheBits, -496 meta). -> eax 1/0
WlDecodePixels:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    push rdi
    push rsi
    sub rsp,96                  ; locaux @rbp-72..
    xor r12d,r12d               ; pos
    xor r13d,r13d               ; x
    xor r14d,r14d               ; y
    mov rax,[rbx-464]
    imul rax,[rbx-472]
    mov r15,rax                 ; total
    mov rdi,[rbx-480]           ; dest
.loop:
    cmp r12,r15
    jae .done
    ; groupe Huffman courant
    cmp qword [rbx-496],0
    je .single
    mov eax,r13d
    mov ecx,[rbx-424]
    shr eax,cl
    mov edx,r14d
    shr edx,cl
    imul rdx,[rbx-432]          ; entropyTilesX
    add rdx,rax
    mov rax,[rbx-184]
    mov eax,[rax+rdx*4]
    shr eax,8
    and eax,0xffff
    cmp rax,[rbx-448]
    jae .fail
    imul rax,rax,WL_GROUP_SIZE
    add rax,[rbx-216]
    mov [rbp-72],rax            ; groupe
    jmp .green
.single:
    mov rax,[rbx-216]
    mov [rbp-72],rax
.green:
    mov rsi,[rbp-72]
    call WlHuffDecode
    cmp qword [rbx-96],0
    jne .fail
    cmp eax,256
    jb .literal
    cmp eax,280
    jb .lz
    ; --- cache couleurs
    sub eax,280
    mov ecx,[rbx-488]
    test ecx,ecx
    jz .fail
    mov edx,1
    shl edx,cl
    cmp eax,edx
    jae .fail
    mov rcx,[rbx-200]
    mov edx,[rcx+rax*4]
    jmp .store
.literal:
    mov [rbp-80],rax            ; green
    mov rsi,[rbp-72]
    add rsi,WL_OFF_RED
    call WlHuffDecode
    mov [rbp-88],rax            ; red
    mov rsi,[rbp-72]
    add rsi,WL_OFF_BLUE
    call WlHuffDecode
    mov [rbp-96],rax            ; blue
    mov rsi,[rbp-72]
    add rsi,WL_OFF_ALPHA
    call WlHuffDecode
    cmp qword [rbx-96],0
    jne .fail
    shl eax,24
    mov edx,[rbp-88]
    shl edx,16
    or eax,edx
    mov edx,[rbp-80]
    shl edx,8
    or eax,edx
    or eax,[rbp-96]
    mov edx,eax
.store:
    mov [rdi+r12*4],edx
    mov ecx,[rbx-488]
    call WlCacheInsert
    inc r12
    inc r13
    cmp r13,[rbx-464]
    jb .loop
    xor r13d,r13d
    inc r14
    mov rcx,[rbx-24]              ; budget par ligne decodee
    mov rdx,[rbx-464]
    shl rdx,2
    call WlBudgetCharge
    test eax,eax
    jz .fail
    jmp .loop
.lz:
    sub eax,256
    mov ecx,eax
    call WlPrefixValue
    mov [rbp-80],rax            ; longueur
    add rax,r12
    cmp rax,r15
    ja .fail
    mov rsi,[rbp-72]
    add rsi,WL_OFF_DIST
    call WlHuffDecode
    cmp qword [rbx-96],0
    jne .fail
    mov ecx,eax
    call WlPrefixValue          ; code distance
    cmp eax,120
    ja .scandist
    lea rcx,[rel wl_dist_table]
    mov edx,eax
    dec edx
    movsx r8,byte [rcx+rdx*2]       ; xi (64 bits signe)
    movsx r9,byte [rcx+rdx*2+1]     ; yi
    mov rax,r9
    imul rax,[rbx-464]
    add rax,r8
    cmp rax,1
    jge .distok
    mov eax,1
    jmp .distok
.scandist:
    sub eax,120
.distok:
    cmp rax,1
    jb .fail
    cmp rax,r12
    ja .fail
    mov [rbp-88],rax            ; distance
.copy:
    cmp qword [rbp-80],0
    je .loop
    mov rax,r12
    sub rax,[rbp-88]
    mov edx,[rdi+rax*4]
    mov [rdi+r12*4],edx
    mov ecx,[rbx-488]
    call WlCacheInsert
    dec qword [rbp-80]
    inc r12
    inc r13
    cmp r13,[rbx-464]
    jb .copy
    xor r13d,r13d
    inc r14
    mov rcx,[rbx-24]
    mov rdx,[rbx-464]
    shl rdx,2
    call WlBudgetCharge
    test eax,eax
    jz .fail
    jmp .copy
.done:
    cmp qword [rbx-96],0
    jne .fail
    mov eax,1
    jmp .ret
.fail:
    xor eax,eax
.ret:
    add rsp,96
    pop rsi
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; WlReadGroupCodes(rsi=groupe, ecx=alphabet green) -> eax 1/0
WlReadGroupCodes:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    sub rsp,16
    mov r12,rsi
    mov r13d,ecx                  ; argument sauve avant charge
    mov rcx,[rbx-24]              ; budget : construction 5 codes
    mov edx,16384
    call WlBudgetCharge
    test eax,eax
    jz .fail
    mov rsi,r12
    mov ecx,r13d
    call WlReadCode
    test eax,eax
    jz .fail
    lea rsi,[r12+WL_OFF_RED]
    mov ecx,256
    call WlReadCode
    test eax,eax
    jz .fail
    lea rsi,[r12+WL_OFF_BLUE]
    mov ecx,256
    call WlReadCode
    test eax,eax
    jz .fail
    lea rsi,[r12+WL_OFF_ALPHA]
    mov ecx,256
    call WlReadCode
    test eax,eax
    jz .fail
    lea rsi,[r12+WL_OFF_DIST]
    mov ecx,40
    call WlReadCode
    test eax,eax
    jz .fail
    mov eax,1
    jmp .ret
.fail:
    xor eax,eax
.ret:
    add rsp,16
    pop r13
    pop r12
    pop rbp
    ret

; WlDecodeEntropyImage(ecx=w, edx=h, r8=dest) -> eax 1/0
; Sous-image entropique : info cache + 5 codes (1 groupe) + pixels.
WlDecodeEntropyImage:
    push rbp
    mov rbp,rsp
    push r12
    sub rsp,24
    mov [rbx-464],rcx
    mov [rbx-472],rdx
    mov [rbx-480],r8
    mov qword [rbx-496],0
    mov ecx,1
    call WlReadBits
    test eax,eax
    jz .nocache
    mov ecx,4
    call WlReadBits
    cmp eax,1
    jb .fail
    cmp eax,11
    ja .fail
    mov [rbx-488],rax
    ; zero cache
    mov ecx,eax
    mov edx,1
    shl edx,cl
    mov rax,[rbx-200]
    xor r8d,r8d
.zcache:
    cmp r8d,edx
    jae .codes
    mov dword [rax+r8*4],0
    inc r8d
    jmp .zcache
.nocache:
    mov qword [rbx-488],0
.codes:
    cmp qword [rbx-96],0
    jne .fail
    mov ecx,280
    cmp qword [rbx-488],0
    je .alphaok
    mov edx,1
    mov rax,[rbx-488]
    mov ecx,eax
    shl edx,cl
    lea ecx,[rdx+280]
.alphaok:
    mov rsi,[rbx-216]
    call WlReadGroupCodes
    test eax,eax
    jz .fail
    call WlDecodePixels
    jmp .ret
.fail:
    xor eax,eax
.ret:
    add rsp,24
    pop r12
    pop rbp
    ret

; WlAvg2(eax=a, edx=b) -> eax moyenne par canal (plancher)
WlAvg2:
    mov ecx,eax
    and ecx,edx
    and ecx,0x01010101
    shr eax,1
    and eax,0x7f7f7f7f
    shr edx,1
    and edx,0x7f7f7f7f
    add eax,edx
    add eax,ecx
    ret

; WlPredict(eax=L, edx=T, ecx=TL, r8d=TR, r9d=mode) -> eax prediction
WlPredict:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rax
    mov [rbp-16],rdx
    mov [rbp-24],rcx
    mov [rbp-32],r8
    cmp r9d,1
    je .mL
    cmp r9d,2
    je .mT
    cmp r9d,3
    je .mTR
    cmp r9d,4
    je .mTL
    cmp r9d,5
    je .m5
    cmp r9d,6
    je .m6
    cmp r9d,7
    je .m7
    cmp r9d,8
    je .m8
    cmp r9d,9
    je .m9
    cmp r9d,10
    je .m10
    cmp r9d,11
    je .m11
    cmp r9d,12
    je .m12
    cmp r9d,13
    je .m13
    mov eax,0xff000000          ; modes 0, 14, 15 : noir opaque
    jmp .ret
.mL:
    mov eax,[rbp-8]
    jmp .ret
.mT:
    mov eax,[rbp-16]
    jmp .ret
.mTR:
    mov eax,[rbp-32]
    jmp .ret
.mTL:
    mov eax,[rbp-24]
    jmp .ret
.m5:                            ; Avg2(Avg2(L,TR),T)
    mov eax,[rbp-8]
    mov edx,[rbp-32]
    call WlAvg2
    mov edx,[rbp-16]
    call WlAvg2
    jmp .ret
.m6:                            ; Avg2(L,TL)
    mov eax,[rbp-8]
    mov edx,[rbp-24]
    call WlAvg2
    jmp .ret
.m7:                            ; Avg2(L,T)
    mov eax,[rbp-8]
    mov edx,[rbp-16]
    call WlAvg2
    jmp .ret
.m8:                            ; Avg2(TL,T)
    mov eax,[rbp-24]
    mov edx,[rbp-16]
    call WlAvg2
    jmp .ret
.m9:                            ; Avg2(T,TR)
    mov eax,[rbp-16]
    mov edx,[rbp-32]
    call WlAvg2
    jmp .ret
.m10:                           ; Avg2(Avg2(L,TL),Avg2(T,TR))
    mov eax,[rbp-8]
    mov edx,[rbp-24]
    call WlAvg2
    mov [rbp-40],rax
    mov eax,[rbp-16]
    mov edx,[rbp-32]
    call WlAvg2
    mov edx,eax
    mov eax,[rbp-40]
    call WlAvg2
    jmp .ret
.m11:
    ; Sum of 4 byte absolute differences; upper bytes of VMOVD are zero.
    vmovd xmm0,dword [rbp-16]    ; T
    vmovd xmm1,dword [rbp-24]    ; TL
    vpsadbw xmm2,xmm0,xmm1
    vmovd xmm0,dword [rbp-8]     ; L
    vpsadbw xmm3,xmm0,xmm1
    vmovd eax,xmm2
    vmovd edx,xmm3
    cmp eax,edx
    jb .mL
    jmp .mT                     ; preserve exact tie rule
.m12:
    ; Signed word intermediate in [-255,510], saturating pack clamps.
    vmovd xmm0,dword [rbp-8]
    vmovd xmm1,dword [rbp-16]
    vmovd xmm2,dword [rbp-24]
    vpmovzxbw xmm0,xmm0
    vpmovzxbw xmm1,xmm1
    vpmovzxbw xmm2,xmm2
    vpaddw xmm0,xmm0,xmm1
    vpsubw xmm0,xmm0,xmm2
    vpackuswb xmm0,xmm0,xmm0
    vmovd eax,xmm0
    jmp .ret
.m13:
    ; Avg2 as before, then (a-TL)/2 truncated toward zero per signed word.
    mov eax,[rbp-8]
    mov edx,[rbp-16]
    call WlAvg2
    vmovd xmm0,eax
    vmovd xmm1,dword [rbp-24]
    vpmovzxbw xmm0,xmm0
    vpmovzxbw xmm1,xmm1
    vpsubw xmm1,xmm0,xmm1
    vpsrlw xmm2,xmm1,15
    vpaddw xmm1,xmm1,xmm2
    vpsraw xmm1,xmm1,1
    vpaddw xmm0,xmm0,xmm1
    vpackuswb xmm0,xmm0,xmm0
    vmovd eax,xmm0
.ret:
    add rsp,64
    pop rbp
    ret

; rcx=ARGB/BGRA memory, rdx=pixel count. Restore R and B by adding G
; modulo 256; G/A stay unchanged. No reads past the last full vector.
WlInverseSubtractGreen:
    cmp rdx,8
    jb .tail
    vmovdqu ymm2,[wl_subgreen_shuffle]
.vec:
    vmovdqu ymm0,[rcx]
    vpshufb ymm1,ymm0,ymm2
    vpaddb ymm0,ymm0,ymm1
    vmovdqu [rcx],ymm0
    add rcx,32
    sub rdx,8
    cmp rdx,8
    jae .vec
    vzeroupper
.tail:
    test rdx,rdx
    jz .done
    mov eax,[rcx]
    mov r8d,eax
    shr r8d,8
    and r8d,255
    mov r9d,eax
    add r9d,r8d
    and r9d,255
    mov r10d,eax
    shr r10d,16
    add r10d,r8d
    and r10d,255
    shl r10d,16
    and eax,0xff00ff00
    or eax,r9d
    or eax,r10d
    mov [rcx],eax
    add rcx,4
    dec rdx
    jmp .tail
.done:
    ret

; rcx=BGRA pixels, rdx=count in one color tile, r8d=tile coefficients
; independent pixels: restore R, then B with signed red/green and arithmetic
; shift exactly matching scalar. Wrap each result modulo 256, preserve G/A.
WlInverseCrossColor:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],r8d
    cmp rdx,8
    jb .tail
.vec:
    vmovdqu ymm0,[rcx]
    vpslld ymm1,ymm0,16
    vpsrad ymm1,ymm1,24          ; signed green
    mov eax,255
    vmovd xmm5,eax
    vpbroadcastd ymm5,xmm5
    movsx eax,byte [rbp-8]
    vmovd xmm2,eax
    vpbroadcastd ymm2,xmm2
    vpmulld ymm2,ymm2,ymm1
    vpsrad ymm2,ymm2,5
    vpsrld ymm3,ymm0,16
    vpaddd ymm3,ymm3,ymm2
    vpand ymm3,ymm3,ymm5         ; restored red
    movsx eax,byte [rbp-7]
    vmovd xmm2,eax
    vpbroadcastd ymm2,xmm2
    vpmulld ymm4,ymm2,ymm1
    vpsrad ymm4,ymm4,5
    movsx eax,byte [rbp-6]
    vmovd xmm1,eax
    vpbroadcastd ymm1,xmm1
    vpslld ymm2,ymm3,24
    vpsrad ymm2,ymm2,24
    vpmulld ymm2,ymm2,ymm1
    vpsrad ymm2,ymm2,5
    vpaddd ymm4,ymm4,ymm2
    vpaddd ymm4,ymm4,ymm0
    vpand ymm4,ymm4,ymm5         ; restored blue
    vpslld ymm3,ymm3,16
    mov eax,0xff00ff00
    vmovd xmm2,eax
    vpbroadcastd ymm2,xmm2
    vpand ymm0,ymm0,ymm2
    vpor ymm0,ymm0,ymm3
    vpor ymm0,ymm0,ymm4
    vmovdqu [rcx],ymm0
    add rcx,32
    sub rdx,8
    cmp rdx,8
    jae .vec
    vzeroupper
.tail:
    test rdx,rdx
    jz .done
    mov r8d,[rcx]
    mov r9d,r8d
    shr r9d,8
    movsx r9d,r9b
    movsx eax,byte [rbp-8]
    imul eax,r9d
    sar eax,5
    mov r10d,r8d
    shr r10d,16
    add eax,r10d
    and eax,255
    mov r11d,eax                 ; restored red
    movsx eax,byte [rbp-7]
    imul eax,r9d
    sar eax,5
    mov r10d,eax
    movsx eax,byte [rbp-6]
    movsx r9d,r11b
    imul eax,r9d
    sar eax,5
    add eax,r10d
    add eax,r8d
    and eax,255
    shl r11d,16
    and r8d,0xff00ff00
    or eax,r11d
    or eax,r8d
    mov [rcx],eax
    add rcx,4
    dec rdx
    jmp .tail
.done:
    leave
    ret

; WlInverseTransforms -> eax 1 ok, 3 work insuffisant (workNeeded pose), 0
; Descripteurs @rbx-408, 40 octets : +0 type +8 bits +16 data +24 aux
; +32 aux2. Inversion en ordre inverse de lecture.
WlInverseTransforms:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    push r14
    push r15
    push rdi
    push rsi
    sub rsp,96                  ; locaux @rbp-72..
    mov r12,[rbx-240]           ; nTrans
.tloop:
    test r12,r12
    jz .ok
    dec r12
    mov rcx,[rbx-24]              ; budget : passe inverse pleine image
    mov rdx,[rbx-120]
    imul rdx,[rbx-112]
    shr rdx,4
    add rdx,4096
    call WlBudgetCharge
    test eax,eax
    jz .fail
    lea rax,[rbx-408]
    mov rcx,r12
    imul rcx,rcx,40
    add rax,rcx
    mov [rbp-72],rax            ; descripteur
    mov rax,[rax]
    cmp rax,2
    je .subgreen
    cmp rax,1
    je .cross
    cmp rax,0
    je .predictor
    cmp rax,3
    je .colorindex
    jmp .fail
    ; ---------- subtract-green (eight ARGB pixels per AVX2 lane pair)
.subgreen:
    mov rdx,[rbx-120]
    imul rdx,[rbx-112]
    mov rcx,[rbx-160]
    call WlInverseSubtractGreen
    jmp .tloop
    ; ---------- cross-color
.cross:
    xor r14d,r14d               ; y
.cry:
    cmp r14,[rbx-112]
    jae .tloop
    xor r15d,r15d               ; x (tile boundaries)
.crx:
    cmp r15,[rbx-120]
    jae .crynext
    mov rax,[rbp-72]
    mov ecx,[rax+8]
    mov edx,r14d
    shr edx,cl
    imul rdx,[rax+24]
    mov r8d,r15d
    shr r8d,cl
    add rdx,r8
    mov rax,[rax+16]
    mov r8d,[rax+rdx*4]         ; coefficients for tile
    mov edx,1
    shl edx,cl                  ; tile width, x always at a boundary
    mov rax,[rbx-120]
    sub rax,r15
    cmp rdx,rax
    cmova rdx,rax               ; short last tile
    mov [rbp-80],rdx
    mov rax,r14
    imul rax,[rbx-120]
    add rax,r15
    mov rcx,[rbx-160]
    lea rcx,[rcx+rax*4]
    call WlInverseCrossColor
    add r15,[rbp-80]
    jmp .crx
.crynext:
    inc r14
    jmp .cry
    ; ---------- predicteur
.predictor:
    xor r14d,r14d               ; y
.pry:
    cmp r14,[rbx-112]
    jae .tloop
    xor r15d,r15d               ; x
.prx:
    cmp r15,[rbx-120]
    jae .prynext
    mov rax,r14
    imul rax,[rbx-120]
    add rax,r15
    mov [rbp-80],rax            ; index pixel
    mov rsi,[rbx-160]
    mov eax,[rsi+rax*4]
    mov [rbp-88],rax            ; residu
    test r14,r14
    jnz .prnotop
    test r15,r15
    jz .prblack
    mov rax,[rbp-80]
    mov eax,[rsi+rax*4-4]       ; L
    jmp .pradd
.prblack:
    mov eax,0xff000000
    jmp .pradd
.prnotop:
    test r15,r15
    jnz .prmode
    mov rax,[rbp-80]
    sub rax,[rbx-120]
    mov eax,[rsi+rax*4]         ; T
    jmp .pradd
.prmode:
    ; mode depuis tuile
    mov rax,[rbp-72]
    mov ecx,[rax+8]
    mov edx,r14d
    shr edx,cl
    imul rdx,[rax+24]
    mov r8d,r15d
    shr r8d,cl
    add rdx,r8
    mov rax,[rax+16]
    mov eax,[rax+rdx*4]
    shr eax,8
    and eax,0xf
    mov [rbp-96],rax            ; mode
    mov rsi,[rbx-160]
    mov rax,[rbp-80]
    mov edx,[rsi+rax*4-4]       ; L -> [rbp-104]
    mov [rbp-104],rdx
    mov rax,[rbp-80]
    sub rax,[rbx-120]
    mov edx,[rsi+rax*4]         ; T
    mov [rbp-112],rdx
    mov edx,[rsi+rax*4-4]       ; TL
    mov [rbp-120],rdx
    ; TR : x+1 ligne du dessus, sauf derniere colonne = debut ligne courante
    mov rax,[rbx-120]
    dec rax
    cmp r15,rax
    jae .prtrwrap
    mov rax,[rbp-80]
    sub rax,[rbx-120]
    mov edx,[rsi+rax*4+4]
    jmp .prtrdone
.prtrwrap:
    mov rax,r14
    imul rax,[rbx-120]
    mov edx,[rsi+rax*4]
.prtrdone:
    mov [rbp-128],rdx           ; TR
    mov eax,[rbp-104]
    mov edx,[rbp-112]
    mov ecx,[rbp-120]
    mov r8d,[rbp-128]
    mov r9d,[rbp-96]
    call WlPredict
.pradd:
    ; resultat = residu + prediction par canal (SWAR)
    mov edx,[rbp-88]
    mov ecx,edx
    and ecx,0x7f7f7f7f
    mov r8d,eax
    and r8d,0x7f7f7f7f
    add ecx,r8d
    xor edx,eax
    and edx,0x80808080
    xor ecx,edx
    mov rax,[rbp-80]
    mov rsi,[rbx-160]
    mov [rsi+rax*4],ecx
    inc r15
    jmp .prx
.prynext:
    inc r14
    jmp .pry
    ; ---------- color-index
.colorindex:
    mov rax,[rbp-72]
    mov rcx,[rax+32]            ; largeur avant indexation
    imul rcx,[rbx-112]
    shl rcx,2                   ; octets bufB
    mov rdx,[rbx-448]
    imul rdx,rdx,WL_GROUP_SIZE
    add rdx,[rbx-224]           ; offset bufB = groupsOff + groupes
    add rdx,rcx                 ; besoin total
    cmp rdx,[rbx-136]
    ja .needwork
    mov rax,[rbx-448]
    imul rax,rax,WL_GROUP_SIZE
    add rax,[rbx-224]
    add rax,[rbx-128]
    mov [rbp-80],rax            ; bufB dest
    xor r14d,r14d               ; y
.ciy:
    cmp r14,[rbx-112]
    jae .cidone
    xor r15d,r15d               ; x destination
.cix:
    mov rax,[rbp-72]
    cmp r15,[rax+32]
    jae .ciynext
    ; pixel stocke
    mov ecx,[rax+8]             ; width_bits
    mov rdx,r15
    shr rdx,cl
    mov rax,r14
    imul rax,[rbx-120]          ; curW stockee
    add rax,rdx
    mov rsi,[rbx-160]
    mov eax,[rsi+rax*4]
    shr eax,8
    and eax,255                 ; green = indices packs
    mov rcx,[rbp-72]
    mov ecx,[rcx+8]
    test ecx,ecx
    jz .ciidx
    ; bpp = 8>>width_bits ; decalage = (x & ((1<<wb)-1)) * bpp
    mov edx,8
    shr edx,cl                  ; bpp
    mov r8d,1
    shl r8d,cl
    dec r8d
    and r8d,r15d
    imul r8d,edx
    mov ecx,r8d
    shr eax,cl
    mov ecx,1
    mov r8d,edx
    mov edx,1
    ; masque = (1<<bpp)-1
    push rcx
    mov ecx,r8d
    shl edx,cl
    dec edx
    pop rcx
    and eax,edx
.ciidx:
    mov rcx,[rbp-72]
    cmp rax,[rcx+24]            ; num_colors
    jae .cizero
    mov rcx,[rcx+16]            ; palette
    mov eax,[rcx+rax*4]
    jmp .cistore
.cizero:
    xor eax,eax
.cistore:
    mov rcx,[rbp-72]
    mov rdx,r14
    imul rdx,[rcx+32]
    add rdx,r15
    mov rcx,[rbp-80]
    mov [rcx+rdx*4],eax
    inc r15
    jmp .cix
.ciynext:
    inc r14
    jmp .ciy
.cidone:
    mov rax,[rbp-80]
    mov [rbx-160],rax           ; bufA = bufB
    mov rax,[rbp-72]
    mov rax,[rax+32]
    mov [rbx-120],rax           ; curW = largeur restauree
    jmp .tloop
.needwork:
    mov rax,[rbx-24]
    mov [rax+56],rdx
    mov eax,3
    jmp .ret
.ok:
    mov eax,1
    jmp .ret
.fail:
    xor eax,eax
.ret:
    add rsp,96
    pop rsi
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    ret

; WlChunkCode(eax=FourCC) -> eax code chunk (voir en-tete), preserve
; rcx, rdx, r12-r14 ; ecrase r8.
WlChunkCode:
    cmp eax,0x20385056          ; "VP8 "
    je .c1
    cmp eax,0x4c385056          ; "VP8L"
    je .c2
    cmp eax,0x58385056          ; "VP8X"
    je .c3
    cmp eax,0x48504c41          ; "ALPH"
    je .c4
    cmp eax,0x4d494e41          ; "ANIM"
    je .c5
    cmp eax,0x464d4e41          ; "ANMF"
    je .c6
    cmp eax,0x50434349          ; "ICCP"
    je .c7
    cmp eax,0x46495845          ; "EXIF"
    je .c8
    cmp eax,0x20504d58          ; "XMP "
    je .c9
    mov eax,10
    ret
.c1:
    mov eax,1
    ret
.c2:
    mov eax,2
    ret
.c3:
    mov eax,3
    ret
.c4:
    mov eax,4
    ret
.c5:
    mov eax,5
    ret
.c6:
    mov eax,6
    ret
.c7:
    mov eax,7
    ret
.c8:
    mov eax,8
    ret
.c9:
    mov eax,9
    ret

; WlSetDetail(eax=sous-code) : info+64 = sous-code | code chunk<<8 |
; flags VP8X<<16 | masque vu<<24. Cadre rbx=rbp, etat -520 flags,
; -528 masque, -536 dernier chunk, -560 chunk image. Ecrase rax,rcx,rdx.
WlSetDetail:
    mov rcx,[rbx-560]
    test rcx,rcx
    jnz .imgok
    mov rcx,[rbx-536]
.imgok:
    shl ecx,8
    or eax,ecx
    mov rcx,[rbx-520]
    shl ecx,16
    or eax,ecx
    mov rcx,[rbx-528]
    shl ecx,24
    or eax,ecx
    mov rcx,[rbx-24]
    test rcx,rcx
    jz .done
    mov [rcx+64],eax
.done:
    ret

; ----------------------------------------------------------------------------
; DecodeWebpNative(rcx=buf, rdx=len, r8d=thumbSize, r9=info) -> eax
; 1 ok / 0 refus / 2 outCap / 3 workSize / 4 sans decodeur (lossy/anime)
DecodeWebpNative:
    push rbp
    mov rbp,rsp
    sub rsp,1024
    ; registres preserves sauves en bas du cadre (l'etat occupe -8..-512)
    mov [rbp-1016],rbx
    mov [rbp-1008],r12
    mov [rbp-1000],r13
    mov [rbp-992],r14
    mov [rbp-984],r15
    mov [rbp-976],rdi
    mov [rbp-968],rsi
    mov rbx,rbp
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r9
    mov qword [rbp-96],0        ; err
    mov qword [rbp-32],0        ; chunk VP8L
    mov qword [rbp-40],0
    mov qword [rbp-240],0       ; nTrans
    mov qword [rbp-248],0       ; seen
    mov qword [rbp-448],1       ; numGroups
    mov qword [rbp-424],0       ; metaBits
    mov qword [rbp-520],0       ; flags VP8X
    mov qword [rbp-528],0       ; masque vu
    mov qword [rbp-536],0       ; dernier chunk (code)
    mov qword [rbp-544],rdx     ; fin effective (borne RIFF)
    mov qword [rbp-560],0       ; chunk image (code)
    mov qword [rbp-568],0       ; chunk VP8 lossy (v35)
    mov qword [rbp-576],0
    mov qword [rbp-584],0       ; chunk ALPH
    mov qword [rbp-592],0
    test r9,r9
    jz .fail
    mov rcx,r9
    call WlBudgetInit
    mov eax,28
    call WlSetDetail            ; conteneur invalide par defaut
    mov rcx,[rbp-8]             ; WlSetDetail ecrase rcx/rdx
    mov rdx,[rbp-16]
    test rcx,rcx
    jz .fail
    cmp rdx,21
    jb .fail
    cmp dword [rcx],0x46464952  ; "RIFF"
    jne .fail
    cmp dword [rcx+8],0x50424557 ; "WEBP"
    jne .fail
    ; borne RIFF declaree : garbage apres le RIFF ignore si la borne
    ; est plausible (>=25 et < len) ; sinon longueur fichier entiere
    mov eax,[rcx+4]             ; taille RIFF (zero-etendue)
    add rax,8
    cmp rax,25
    jb .riffdone
    cmp rax,[rbp-16]
    jae .riffdone
    mov [rbp-544],rax
.riffdone:
    ; parcours des chunks de premier niveau
    mov r12,12                  ; position
    xor r13d,r13d               ; animation vue (1) / VP8 lossy vu (2)
.chunkloop:
    mov rcx,[rbp-24]
    mov edx,4096
    call WlBudgetCharge
    test eax,eax
    jz .fail
    mov rax,r12
    add rax,8
    cmp rax,[rbp-544]
    ja .chunkdone
    mov rcx,[rbp-8]
    add rcx,r12
    mov eax,[rcx]               ; FourCC
    call WlChunkCode
    mov [rbp-536],rax           ; dernier chunk
    mov edx,[rcx+4]             ; taille (zero-etendue)
    mov r14,rdx
    lea rax,[r12+8]
    add rax,r14
    cmp rax,[rbp-544]
    ja .chunktrunc              ; chunk tronque
    mov eax,[rcx]
    cmp eax,0x4c385056          ; "VP8L"
    je .foundvp8l
    cmp eax,0x4d494e41          ; "ANIM"
    je .anim
    cmp eax,0x464d4e41          ; "ANMF"
    je .anmf
    cmp eax,0x20385056          ; "VP8 " lossy
    je .lossy
    cmp eax,0x48504c41          ; "ALPH" (alpha du lossy)
    je .alph
    cmp eax,0x58385056          ; "VP8X"
    je .vp8x
    jmp .chunknext
.anim:
    or r13d,1
    or qword [rbp-528],1
    mov qword [rbp-560],5
    jmp .chunknext
.anmf:
    or r13d,1
    or qword [rbp-528],1
    mov qword [rbp-560],6
    jmp .chunknext
.lossy:
    or r13d,2
    or qword [rbp-528],2
    mov qword [rbp-560],1
    cmp qword [rbp-568],0
    jne .chunknext
    lea rax,[rcx+8]
    mov [rbp-568],rax
    mov [rbp-576],r14
    jmp .chunknext
.alph:
    or qword [rbp-528],4
    cmp qword [rbp-584],0
    jne .chunknext
    lea rax,[rcx+8]
    mov [rbp-584],rax
    mov [rbp-592],r14
    jmp .chunknext
.vp8x:
    or qword [rbp-528],8
    cmp qword [rbp-560],0
    jne .vp8xdata
    mov qword [rbp-560],3
.vp8xdata:
    cmp r14,10
    jb .chunknext               ; VP8X court : pas de canvas lisible
    movzx eax,byte [rcx+8]      ; flags (anim 2, alpha 16, iccp 32...)
    mov [rbp-520],rax
    movzx eax,byte [rcx+12]     ; canvasW-1, 24 bits LE
    movzx edx,byte [rcx+13]
    shl edx,8
    or eax,edx
    movzx edx,byte [rcx+14]
    shl edx,16
    or eax,edx
    inc eax
    mov rdx,[rbp-24]
    mov [rdx],eax               ; srcW canvas
    movzx eax,byte [rcx+15]     ; canvasH-1
    movzx edx,byte [rcx+16]
    shl edx,8
    or eax,edx
    movzx edx,byte [rcx+17]
    shl edx,16
    or eax,edx
    inc eax
    mov rdx,[rbp-24]
    mov [rdx+4],eax             ; srcH canvas
    jmp .chunknext
.chunktrunc:
    ; chunk tronque : lossy/anime deja vu, ou chunk image lossy/alpha
    ; tronque = sans decodeur (4), jamais refus decodeur (0).
    ; VP8L deja vu : chunk suivant tronque ignore, on decode le VP8L.
    ; Avant : ALPH/EXIF/garbage tronque apres VP8 (ou EXIF apres
    ; VP8L) retournait 0 = raison=3 au lieu de 7 (ou du decode).
    test r13d,r13d
    jnz .nodecoder              ; anim/lossy deja vu
    cmp qword [rbp-32],0
    jne .chunkdone              ; VP8L vu : ignorer la queue tronquee
    mov eax,[rcx]
    cmp eax,0x20385056          ; "VP8 "
    je .trunclossy
    cmp eax,0x48504c41          ; "ALPH" implique VP8 lossy
    je .truncalph
    cmp eax,0x4d494e41          ; "ANIM"
    je .truncanim
    cmp eax,0x464d4e41          ; "ANMF"
    je .truncanim
    cmp eax,0x50434349          ; "ICCP" tronque avant image :
    je .nodecoder29             ; sans decodeur (4), detail 29 conserve
    jmp .fail29                 ; autre chunk tronque avant image
.trunclossy:
    or qword [rbp-528],2
    mov qword [rbp-560],1
    jmp .nodecoder
.truncalph:
    or qword [rbp-528],4
    mov qword [rbp-560],4
    jmp .nodecoder
.truncanim:
    or qword [rbp-528],1
    mov rax,[rbp-536]
    mov [rbp-560],rax
    jmp .nodecoder
.foundvp8l:
    or qword [rbp-528],16
    mov qword [rbp-560],2
    cmp qword [rbp-32],0
    jne .chunknext              ; premier VP8L seulement
    lea rax,[rcx+8]
    mov [rbp-32],rax
    mov [rbp-40],r14
.chunknext:
    lea r12,[r12+8]
    add r12,r14
    mov rax,r14
    and rax,1
    add r12,rax
    jmp .chunkloop
.chunkdone:
    test r13d,1
    jnz .nodecoder              ; animation : sans decodeur (raison 7)
    cmp qword [rbp-32],0
    jne .vp8ldecode
    cmp qword [rbp-568],0
    je .nodecoder               ; ni VP8L ni VP8
    ; v35 : VP8 lossy maison (+ ALPH eventuel)
    push qword [rbp-592]
    mov rcx,[rbp-568]
    mov rdx,[rbp-576]
    mov r8,[rbp-24]
    mov r9,[rbp-584]
    call DecodeVp8Native
    add rsp,8
    cmp eax,1
    je .vp8ok
    cmp eax,2
    je .vp8ret
    cmp eax,3
    je .vp8ret
    ; echec : detail 34 sauf budget 33 deja pose
    mov rcx,[rbp-24]
    cmp byte [rcx+64],33
    je .vp8ret0
    push rax
    mov eax,34
    call WlSetDetail
    pop rax
.vp8ret0:
    xor eax,eax
    jmp .vp8ret
.vp8ok:
    mov rcx,[rbp-24]
    cmp byte [rcx+64],35
    je .vp8ret                  ; alpha degrade signale
    push rax
    xor eax,eax
    call WlSetDetail
    pop rax
.vp8ret:
    jmp .retcode
.vp8ldecode:
    cmp qword [rbp-40],5
    jb .fail30                  ; VP8L trop court
    ; lecteur de bits sur le chunk
    mov rax,[rbp-32]
    mov [rbp-48],rax
    add rax,[rbp-40]
    mov [rbp-56],rax
    mov qword [rbp-64],0
    mov qword [rbp-72],0
    mov qword [rbp-80],0
    mov rax,[rbp-40]
    shl rax,3
    mov [rbp-88],rax
    mov ecx,8
    call WlReadBits
    cmp eax,0x2f
    jne .fail30                 ; signature VP8L
    mov ecx,14
    call WlReadBits
    inc eax
    mov [rbp-104],rax           ; W
    mov ecx,14
    call WlReadBits
    inc eax
    mov [rbp-112],rax           ; H
    mov ecx,1
    call WlReadBits             ; alpha_is_used (indicatif)
    mov ecx,3
    call WlReadBits
    test eax,eax
    jnz .fail30                 ; version != 0
    cmp qword [rbp-96],0
    jne .fail30                 ; en-tete tronque
    ; info source/sortie
    mov rax,[rbp-24]
    mov edx,[rbp-104]
    mov [rax],edx
    mov edx,[rbp-112]
    mov [rax+4],edx
    mov edx,[rbp-104]
    mov [rax+8],edx
    mov edx,[rbp-112]
    mov [rax+12],edx
    mov dword [rax+40],1        ; scaleDenom
    mov dword [rax+44],'W'
    mov rax,[rbp-104]
    imul rax,[rbp-112]
    cmp rax,67108864            ; plafond 64 Mpx
    ja .fail30
    mov [rbp-504],rax           ; pixels
    mov eax,31
    call WlSetDetail            ; decode VP8L (echec suivant = 31)
    ; buffers appelant
    mov rax,[rbp-24]
    mov rcx,[rax+16]
    mov [rbp-144],rcx           ; pixPtr
    mov rcx,[rax+48]
    mov [rbp-152],rcx           ; pixCap
    mov rcx,[rax+24]
    mov [rbp-128],rcx           ; workPtr
    mov rcx,[rax+32]
    mov [rbp-136],rcx           ; workCap
    mov rax,[rbp-504]
    shl rax,2
    cmp rax,[rbp-152]
    ja .needpix
    cmp qword [rbp-144],0
    je .needpix
    ; disposition work
    mov rax,[rbp-104]
    add rax,3
    shr rax,2
    mov rcx,[rbp-112]
    add rcx,3
    shr rcx,2
    imul rax,rcx
    mov [rbp-512],rax           ; tileMax
    mov rax,[rbp-504]
    shl rax,2                   ; offset predTiles
    mov rcx,[rbp-512]
    shl rcx,2                   ; taille tuiles
    lea rdx,[rax+rcx]           ; offset crossTiles
    lea r8,[rdx+rcx]            ; offset entropy
    lea r9,[r8+rcx]             ; offset palette
    lea r10,[r9+1024]           ; offset cache
    lea r11,[r10+8192]          ; offset scratch
    lea rax,[r11+8192]
    add rax,15
    and rax,-16                 ; offset groupes
    mov [rbp-224],rax
    add rax,WL_GROUP_SIZE
    mov [rbp-232],rax           ; fixedNeed (1 groupe)
    cmp rax,[rbp-136]
    ja .needwork
    cmp qword [rbp-128],0
    je .needwork
    ; pointeurs work
    mov rax,[rbp-128]
    mov [rbp-160],rax           ; bufA
    mov rax,[rbp-504]
    shl rax,2
    add rax,[rbp-128]
    mov [rbp-168],rax           ; predTiles
    mov rcx,[rbp-512]
    shl rcx,2
    add rax,rcx
    mov [rbp-176],rax           ; crossTiles
    add rax,rcx
    mov [rbp-184],rax           ; entropy
    add rax,rcx
    mov [rbp-192],rax           ; palette
    add rax,1024
    mov [rbp-200],rax           ; cache
    add rax,8192
    mov [rbp-208],rax           ; scratch
    mov rax,[rbp-224]
    add rax,[rbp-128]
    mov [rbp-216],rax           ; groupes
    mov rax,[rbp-104]
    mov [rbp-120],rax           ; curW = W
    ; ---------- transforms
.transloop:
    mov ecx,1
    call WlReadBits
    cmp qword [rbp-96],0
    jne .fail
    test eax,eax
    jz .transdone
    cmp qword [rbp-240],4
    jae .fail
    mov ecx,2
    call WlReadBits
    mov r12,rax                 ; type
    mov ecx,eax
    mov eax,1
    shl eax,cl
    test [rbp-248],rax
    jnz .fail                   ; type en double
    or [rbp-248],rax
    lea rax,[rbp-408]
    mov rcx,[rbp-240]
    imul rcx,rcx,40
    add rax,rcx
    mov r13,rax                 ; descripteur
    mov [r13],r12
    mov qword [r13+8],0
    mov qword [r13+16],0
    mov qword [r13+24],0
    mov qword [r13+32],0
    inc qword [rbp-240]
    cmp r12,2
    je .transloop               ; subtract-green : aucune donnee
    cmp r12,3
    je .trindex
    ; predicteur (0) ou cross-color (1)
    mov ecx,3
    call WlReadBits
    add eax,2
    mov [r13+8],rax             ; size_bits
    mov ecx,eax
    mov rax,[rbp-120]
    mov edx,1
    shl edx,cl
    dec edx
    add rax,rdx
    shr rax,cl
    mov [r13+24],rax            ; tilesX
    mov r14,rax
    mov rax,[rbp-112]
    add rax,rdx
    shr rax,cl
    mov r15,rax                 ; tilesY
    cmp r12,0
    je .trpred
    mov rax,[rbp-176]
    jmp .trdata
.trpred:
    mov rax,[rbp-168]
.trdata:
    mov [r13+16],rax
    mov ecx,r14d
    mov edx,r15d
    mov r8,rax
    call WlDecodeEntropyImage
    test eax,eax
    jz .fail
    jmp .transloop
.trindex:
    mov ecx,8
    call WlReadBits
    inc eax
    mov [r13+24],rax            ; num_colors
    mov r14,rax
    mov rax,[rbp-192]
    mov [r13+16],rax            ; palette
    mov rax,[rbp-120]
    mov [r13+32],rax            ; largeur avant
    mov ecx,r14d
    mov edx,1
    mov r8,[rbp-192]
    call WlDecodeEntropyImage
    test eax,eax
    jz .fail
    ; palette delta -> absolue, par canal
    mov rsi,[rbp-192]
    mov r14,1
.palloop:
    cmp r14,[r13+24]
    jae .paldone
    mov eax,[rsi+r14*4]
    mov edx,[rsi+r14*4-4]
    mov ecx,eax
    and ecx,0x7f7f7f7f
    mov r8d,edx
    and r8d,0x7f7f7f7f
    add ecx,r8d
    xor eax,edx
    and eax,0x80808080
    xor ecx,eax
    mov [rsi+r14*4],ecx
    inc r14
    jmp .palloop
.paldone:
    ; width_bits selon nombre de couleurs
    mov rax,[r13+24]
    cmp rax,2
    jbe .wb3
    cmp rax,4
    jbe .wb2
    cmp rax,16
    jbe .wb1
    xor eax,eax
    jmp .wbdone
.wb3:
    mov eax,3
    jmp .wbdone
.wb2:
    mov eax,2
    jmp .wbdone
.wb1:
    mov eax,1
.wbdone:
    mov [r13+8],rax
    mov ecx,eax
    mov rax,[rbp-120]
    mov edx,1
    shl edx,cl
    dec edx
    add rax,rdx
    shr rax,cl
    mov [rbp-120],rax           ; curW reduite
    jmp .transloop
.transdone:
    ; ---------- image principale : cache, meta, groupes, pixels
    mov ecx,1
    call WlReadBits
    test eax,eax
    jz .mainnocache
    mov ecx,4
    call WlReadBits
    cmp eax,1
    jb .fail
    cmp eax,11
    ja .fail
    mov [rbp-416],rax           ; mainCacheBits
    jmp .meta
.mainnocache:
    mov qword [rbp-416],0
.meta:
    mov ecx,1
    call WlReadBits
    test eax,eax
    jz .groups
    mov ecx,3
    call WlReadBits
    add eax,2
    mov [rbp-424],rax           ; precision meta
    mov ecx,eax
    mov rax,[rbp-120]
    mov edx,1
    shl edx,cl
    dec edx
    add rax,rdx
    shr rax,cl
    mov [rbp-432],rax           ; entropyTilesX
    mov r14,rax
    mov rax,[rbp-112]
    add rax,rdx
    shr rax,cl
    mov [rbp-440],rax
    mov r15,rax
    mov ecx,r14d
    mov edx,r15d
    mov r8,[rbp-184]
    call WlDecodeEntropyImage
    test eax,eax
    jz .fail
    ; numGroups = max index + 1
    mov rax,[rbp-432]
    imul rax,[rbp-440]
    mov r14,rax
    mov rsi,[rbp-184]
    xor r15d,r15d
    xor ecx,ecx
.gmax:
    cmp rcx,r14
    jae .gmaxdone
    mov eax,[rsi+rcx*4]
    shr eax,8
    and eax,0xffff
    cmp rax,r15
    cmova r15,rax
    inc rcx
    jmp .gmax
.gmaxdone:
    inc r15
    cmp r15,4096
    ja .fail                    ; borne groupes (encodeurs reels : <<)
    mov [rbp-448],r15
.groups:
    cmp qword [rbp-96],0
    jne .fail
    mov rax,[rbp-448]
    imul rax,rax,WL_GROUP_SIZE
    add rax,[rbp-224]
    test qword [rbp-248],8      ; color-index : reserver aussi bufB
    jz .groupsneed
    mov rcx,[rbp-504]
    shl rcx,2
    add rax,rcx
.groupsneed:
    cmp rax,[rbp-136]
    ja .needwork2
    ; alphabet green principal
    mov ecx,280
    cmp qword [rbp-416],0
    je .galpha
    mov edx,1
    mov rax,[rbp-416]
    mov ecx,eax
    shl edx,cl
    lea ecx,[rdx+280]
.galpha:
    mov [rbp-456],rcx
    ; zero cache principal
    cmp qword [rbp-416],0
    je .readgroups
    mov ecx,[rbp-416]
    mov edx,1
    shl edx,cl
    mov rax,[rbp-200]
    xor r8d,r8d
.zmain:
    cmp r8d,edx
    jae .readgroups
    mov dword [rax+r8*4],0
    inc r8d
    jmp .zmain
.readgroups:
    xor r12d,r12d
.rgloop:
    cmp r12,[rbp-448]
    jae .decode
    mov rax,r12
    imul rax,rax,WL_GROUP_SIZE
    add rax,[rbp-216]
    mov rsi,rax
    mov ecx,[rbp-456]
    call WlReadGroupCodes
    test eax,eax
    jz .fail
    inc r12
    jmp .rgloop
.decode:
    mov rax,[rbp-120]
    mov [rbp-464],rax           ; imgW = curW
    mov rax,[rbp-112]
    mov [rbp-472],rax
    mov rax,[rbp-160]
    mov [rbp-480],rax           ; dest bufA
    mov rax,[rbp-416]
    mov [rbp-488],rax
    cmp qword [rbp-424],0
    je .nometa
    mov qword [rbp-496],1
    jmp .dopixels
.nometa:
    mov qword [rbp-496],0
.dopixels:
    call WlDecodePixels
    test eax,eax
    jz .fail
    call WlInverseTransforms
    cmp eax,1
    je .copyout
    cmp eax,3
    je .needwork3
    jmp .fail
.needwork3:
    mov eax,17
    call WlSetDetail            ; workCap (bufB color-index)
    mov eax,3
    jmp .retcode
.copyout:
    ; ARGB dword == BGRA memoire : copie directe
    mov rsi,[rbp-160]
    mov rdi,[rbp-144]
    mov rcx,[rbp-504]
    rep movsd
    mov eax,1
    jmp .retcode
.needpix:
    mov eax,16
    call WlSetDetail            ; outCap
    mov eax,2
    jmp .retcode
.needwork:
    mov rax,[rbp-232]
    mov rcx,[rbp-24]
    mov [rcx+56],rax
    mov eax,17
    call WlSetDetail            ; workCap
    mov eax,3
    jmp .retcode
.needwork2:
    mov rcx,[rbp-24]
    mov [rcx+56],rax
    mov eax,17
    call WlSetDetail
    mov eax,3
    jmp .retcode
.nodecoder:
    mov eax,27
    call WlSetDetail            ; sans decodeur lossy/anime
    mov eax,4                   ; raison 7, pas 3
    jmp .retcode
.nodecoder29:
    mov eax,29
    call WlSetDetail            ; ICCP tronque avant image (detail 29)
    mov eax,4                   ; sans decodeur : raison 7, pas 3
    jmp .retcode
.fail29:
    mov eax,29
    call WlSetDetail            ; chunk tronque avant image
    jmp .fail
.fail30:
    mov eax,30
    call WlSetDetail            ; VP8L en-tete/dims
    jmp .fail
.fail:
    xor eax,eax
.retcode:
    mov rbx,[rbp-1016]
    mov r12,[rbp-1008]
    mov r13,[rbp-1000]
    mov r14,[rbp-992]
    mov r15,[rbp-984]
    mov rdi,[rbp-976]
    mov rsi,[rbp-968]
    add rsp,1024
    pop rbp
    ret
%endif
