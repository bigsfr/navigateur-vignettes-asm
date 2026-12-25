; ============================================================================
; avif2.inc - AVIF maison phase 2 (copie isolee navigateur-vignettes-avif2,
; 2026-12-24) : briques du decodeur AV1 intra + porte de couverture.
; 100% assembleur x64 NASM, aucune librairie, aucun appel externe.
; A inclure APRES avif.inc (utilise les %define AV_* de la structure info).
;
; ETAT (v48 : tuile decodee par avif3.inc, voir RAPPORT-AVIF-V48.md ;
; ce fichier fournit entropie/couverture/YUV->BGRA) : il ne decode PAS
; a lui seul une tuile AV1 complete (syntaxe partition/modes/coefficients +
; tables CDF par defaut spec 9.4 + directionnels/CfL/palette + deblock/
; CDEF/restoration restent a faire, ~plusieurs milliers de lignes).
; Il fournit, prouves exacts contre une reference Python ecrite depuis la
; specification AV1 (tests/avif/test_avif2.py, MAE=0 sur les primitives) :
;   1. Decodeur entropique multi-symbole CDF adaptatif (spec 8.2 :
;      init_symbol / read_symbol / read_bool / read_literal / exit check).
;   2. Prediction intra 8 bits DC / V / H / PAETH (spec 7.11.2, modes
;      0/1/2/12 ; directionnels 3-8, smooth 9-11, CfL, palette, filter
;      intra NON implementes : retour erreur propre, jamais de faux pixel).
;   3. Transformees inverses exactes : identite (toutes tailles, decalage
;      spec), Walsh-Hadamard 4x4 (lossless). DCT/ADST NON implementees.
;   4. Addition residu + clip 8 bits.
;   5. Conversion YUV 4:2:0 / mono -> BGRA (BT.601 / BT.709, range
;      limite/plein, chroma nearest ; fonction historique 8 bits,
;      GBR/422/444/10-12 bits refuses ici, voir Av1YuvToBgra16).
;   6. Avif2Coverage : masque de blocages d'un fichier parse par la
;      phase 1 vis-a-vis du sous-ensemble vise par la phase 2. Tant que
;      le decodeur de tuile n'est pas branche, l'appelant DOIT garder le
;      placeholder raison=7 pour tout fichier, meme masque=0.
;
; Convention d'appel : Win64 (rcx, rdx, r8, r9), registres preserves
; rbx/rbp/rsi/rdi/r12-r15. Aucun etat global : tout est dans les
; structures fournies par l'appelant (thread-safe entre workers).
; Toutes les lectures sur donnees non fiables sont bornees ; toute
; entree invalide donne un code d'erreur, jamais un acces hors bornes.
; ============================================================================

; ---- Etat decodeur entropique (64 octets, fourni par l'appelant) ----
%define EC_BUF      0           ; q pointeur tuile
%define EC_LEN      8           ; q longueur tuile en octets
%define EC_BITPOS   16          ; q bits consommes depuis EC_BUF
%define EC_VALUE    24          ; d SymbolValue
%define EC_RANGE    28          ; d SymbolRange
%define EC_MAXBITS  32          ; q signe SymbolMaxBits
%define EC_DISABLE  40          ; d disable_cdf_update
%define EC_ERR      44          ; d 0 ok, 1 argument, 2 CDF invalide
%define EC_STATE_SIZE 64

; ---- Masque Avif2Coverage (bits) ----
%define AV2_BLK_DEPTH      1        ; depth hors {8,10,12} (v51)
%define AV2_BLK_CHROMA     2        ; chroma 4:4:0/invalide, combinaison
                                    ; profil invalide, matrice identite
                                    ; non conforme (v55 GBR : cp=1/tc=13/
                                    ; mc=0/plein/444 acceptee)
%define AV2_BLK_NOTKEY     4        ; pas keyframe intra montree / show_existing
%define AV2_BLK_TILES      8        ; tuiles non localisees ou total > 32 (v51 multi-tuiles accepte)
%define AV2_BLK_SUPERRES   16       ; superres actif
%define AV2_BLK_GRAIN      32       ; v55 : grain a appliquer mais
                                    ; parametres absents/non conformes
                                    ; (update_grain=0, limites/x) ;
                                    ; grain conforme accepte (7.18)
%define AV2_BLK_SEG        64       ; segmentation active
%define AV2_BLK_CDEF       128      ; historique : CDEF accepte v50, bit jamais pose
%define AV2_BLK_LR         256      ; historique : restoration acceptee v51, bit jamais pose
%define AV2_BLK_DEBLOCK    512      ; historique : deblock accepte v50, bit jamais pose
%define AV2_BLK_DELTA_LF   131072   ; historique : delta_lf accepte v51, bit jamais pose
%define AV2_BLK_SCT        1024     ; historique : SCT accepte v55, bit jamais pose
%define AV2_BLK_ALPHA      2048     ; historique : alpha compose v51, bit jamais pose
%define AV2_BLK_QMATRIX    4096     ; qmatrix utilisee
%define AV2_BLK_RENDER     8192     ; render != frame (resize)
%define AV2_BLK_DIMS       16384    ; dimensions nulles ou > 16384
%define AV2_BLK_FILTERINTRA 32768   ; historique : filter-intra+edge acceptes depuis v49, bit jamais pose
%define AV2_BLK_EDGEFILTER 32768    ; alias historique, meme bit (jamais pose v49)
%define AV2_BLK_INTRABC    65536    ; historique : intrabc accepte v55, bit jamais pose

; ============================================================================
; Entropie AV1 (spec 8.2). EC_PROB_SHIFT=6, EC_MIN_PROB=4.
; ============================================================================

; Av1EcReadBits interne : rcx=etat, edx=n (0..15) -> eax bits MSB-first.
; Au-dela de la fin du buffer, bits a 0 (bourrage spec) sans acces memoire.
Av1EcReadBits:
    xor eax,eax
    test edx,edx
    jz .done
    push rbx
    push rsi
    mov rbx,rcx
    mov esi,edx
.loop:
    shl eax,1
    mov rcx,[rbx+EC_BITPOS]
    mov rdx,[rbx+EC_LEN]
    shl rdx,3
    cmp rcx,rdx
    jae .pad                    ; hors buffer : bit 0, pas d'acces
    mov rdx,rcx
    shr rdx,3                   ; index octet
    mov r8,[rbx+EC_BUF]
    movzx edx,byte [r8+rdx]
    and ecx,7
    mov r8d,7
    sub r8d,ecx
    mov ecx,r8d
    shr edx,cl
    and edx,1
    or eax,edx
.pad:
    inc qword [rbx+EC_BITPOS]
    dec esi
    jnz .loop
    pop rsi
    pop rbx
.done:
    ret

; Av1EcInit(rcx=etat, rdx=buf, r8=len, r9d=disable_cdf_update) -> eax 0/1
; init_symbol(sz) spec 8.2.2.
Av1EcInit:
    test rcx,rcx
    jz .err
    test rdx,rdx
    jz .err
    cmp r8,0x40000000           ; garde fuzz : tuile > 1 Gio refusee
    ja .err
    push rbx
    mov rbx,rcx
    mov [rbx+EC_BUF],rdx
    mov [rbx+EC_LEN],r8
    mov qword [rbx+EC_BITPOS],0
    mov [rbx+EC_DISABLE],r9d
    mov dword [rbx+EC_ERR],0
    mov rax,r8
    shl rax,3                   ; sz*8
    mov rcx,rax
    cmp rcx,15
    jbe .nb
    mov ecx,15
.nb:                            ; ecx = numBits = Min(sz*8,15)
    push rcx
    mov edx,ecx
    mov rcx,rbx
    call Av1EcReadBits          ; eax = buf
    pop rcx
    mov edx,15
    sub edx,ecx                 ; 15-numBits
    mov ecx,edx
    shl eax,cl                  ; paddedBuf
    xor eax,0x7FFF              ; SymbolValue = ((1<<15)-1) ^ paddedBuf
    mov [rbx+EC_VALUE],eax
    mov dword [rbx+EC_RANGE],1<<15
    mov rax,[rbx+EC_LEN]
    shl rax,3
    sub rax,15
    mov [rbx+EC_MAXBITS],rax    ; SymbolMaxBits = 8*sz-15
    xor eax,eax
    pop rbx
    ret
.err:
    mov eax,1
    ret

; Av1EcReadSymbol(rcx=etat, rdx=cdf u16[N+1], r8d=N) -> eax symbole 0..N-1
; read_symbol(cdf) spec 8.2.6, adaptation incluse sauf disable.
; CDF invalide (N hors 2..16, cdf[N-1]!=32768, non croissante) :
; EC_ERR=2, retour 0, etat entropique inchange (garde fuzz).
Av1EcReadSymbol:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    mov rbx,rcx                 ; etat
    mov rsi,rdx                 ; cdf
    mov r12d,r8d                ; N
    test rbx,rbx
    jz .bad
    test rsi,rsi
    jz .bad
    cmp r12d,2
    jb .bad
    cmp r12d,16
    ja .bad
    movzx eax,word [rsi+r12*2-2]
    cmp eax,32768
    jne .bad
    xor ecx,ecx                 ; validation croissante stricte-ish
    xor edx,edx                 ; precedent
.val:
    cmp ecx,r12d
    jae .valok
    movzx eax,word [rsi+rcx*2]
    cmp eax,edx
    jb .bad                     ; decroissante = invalide
    cmp eax,32768
    ja .bad
    mov edx,eax
    inc ecx
    jmp .val
.valok:
    mov r13d,[rbx+EC_RANGE]     ; SymbolRange
    mov edi,[rbx+EC_VALUE]      ; SymbolValue
    mov ecx,r13d                ; cur = SymbolRange
    xor r8d,r8d                 ; symbol = 0 (boucle do-while spec)
    xor r9d,r9d                 ; prev
.find:
    mov r9d,ecx                 ; prev = cur
    movzx eax,word [rsi+r8*2]   ; cdf[symbol]
    mov edx,32768
    sub edx,eax                 ; f = (1<<15)-cdf[symbol]
    shr edx,6                   ; f >> EC_PROB_SHIFT
    mov eax,r13d
    shr eax,8                   ; SymbolRange >> 8
    imul eax,edx
    shr eax,1                   ; >> (7-EC_PROB_SHIFT)
    mov ecx,r12d
    sub ecx,r8d
    dec ecx                     ; N-symbol-1
    shl ecx,2                   ; EC_MIN_PROB * (N-symbol-1)
    add ecx,eax                 ; cur
    cmp edi,ecx
    jae .found                  ; while (SymbolValue < cur) continue
    inc r8d
    cmp r8d,r12d
    jb .find
    ; ne devrait pas arriver (cdf[N-1]=32768 => cur=0) ; garde dure
    mov r8d,r12d
    dec r8d
    xor ecx,ecx
.found:
    mov eax,r9d
    sub eax,ecx                 ; SymbolRange = prev-cur
    sub edi,ecx                 ; SymbolValue -= cur
    ; renormalisation : bits = 15 - FloorLog2(SymbolRange)
    test eax,eax
    jz .badstate                ; range nul = CDF degeneres, refus
    bsr edx,eax                 ; FloorLog2
    mov ecx,15
    sub ecx,edx                 ; bits
    shl eax,cl                  ; SymbolRange <<= bits
    mov [rbx+EC_RANGE],eax
    ; numBits = Min(bits, Max(0, SymbolMaxBits))
    mov rax,[rbx+EC_MAXBITS]
    test rax,rax
    jns .mbpos
    xor eax,eax
.mbpos:
    cmp rax,rcx
    jbe .nb2
    mov rax,rcx
.nb2:                           ; rax=numBits, rcx=bits
    push rcx
    push r8
    mov edx,eax
    push rax
    mov rcx,rbx
    call Av1EcReadBits          ; eax=newData
    pop rdx                     ; numBits
    pop r8
    pop rcx                     ; bits
    push rcx
    sub ecx,edx                 ; bits-numBits
    shl eax,cl                  ; paddedData
    pop rcx
    lea edx,[rdi+1]
    shl edx,cl                  ; (SymbolValue+1) << bits
    dec edx
    xor eax,edx                 ; SymbolValue = paddedData ^ (...)
    mov [rbx+EC_VALUE],eax
    mov rax,rcx
    sub [rbx+EC_MAXBITS],rax    ; SymbolMaxBits -= bits
    ; adaptation CDF sauf disable_cdf_update
    cmp dword [rbx+EC_DISABLE],0
    jne .done
    movzx eax,word [rsi+r12*2]  ; cdf[N] compteur
    mov ecx,3
    cmp eax,15
    jbe .r1
    inc ecx
.r1:
    cmp eax,31
    jbe .r2
    inc ecx
.r2:
    bsr edx,r12d                ; FloorLog2(N)
    cmp edx,2
    jbe .r3
    mov edx,2
.r3:
    add ecx,edx                 ; rate
    xor edx,edx                 ; tmp = 0
    xor edi,edi                 ; i = 0
.adapt:
    lea eax,[r12-1]
    cmp edi,eax
    jae .adaptend
    cmp edi,r8d
    jne .notmp
    mov edx,32768               ; tmp = (i==symbol) ? 1<<15 : tmp
.notmp:
    movzx eax,word [rsi+rdi*2]  ; cdf[i]
    cmp edx,eax
    jae .up
    mov r9d,eax
    sub r9d,edx
    push rcx
    shr r9d,cl
    pop rcx
    sub eax,r9d                 ; cdf[i] -= (cdf[i]-tmp)>>rate
    jmp .store
.up:
    mov r9d,edx
    sub r9d,eax
    push rcx
    shr r9d,cl
    pop rcx
    add eax,r9d                 ; cdf[i] += (tmp-cdf[i])>>rate
.store:
    mov [rsi+rdi*2],ax
    inc edi
    jmp .adapt
.adaptend:
    movzx eax,word [rsi+r12*2]
    cmp eax,32
    jae .done
    inc eax
    mov [rsi+r12*2],ax          ; cdf[N] += (cdf[N] < 32)
.done:
    mov eax,r8d
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
.badstate:
    mov dword [rbx+EC_ERR],2
    xor eax,eax
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
.bad:
    test rbx,rbx
    jz .bad2
    mov dword [rbx+EC_ERR],2
.bad2:
    xor eax,eax
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; Av1EcReadBool(rcx=etat) -> eax 0/1 (spec 8.2.3, cdf equiprobable)
Av1EcReadBool:
    sub rsp,40
    mov word [rsp],1<<14
    mov word [rsp+2],1<<15
    mov word [rsp+4],0
    lea rdx,[rsp]
    mov r8d,2
    call Av1EcReadSymbol
    add rsp,40
    ret

; Av1EcReadLiteral(rcx=etat, edx=n 0..31) -> eax (spec 8.2.5)
Av1EcReadLiteral:
    push rbx
    push rsi
    push rdi
    mov rbx,rcx
    mov esi,edx
    xor edi,edi
    cmp esi,31
    ja .bad
.loop:
    test esi,esi
    jz .done
    mov rcx,rbx
    call Av1EcReadBool
    shl edi,1
    or edi,eax
    dec esi
    jmp .loop
.done:
    mov eax,edi
    pop rdi
    pop rsi
    pop rbx
    ret
.bad:
    mov dword [rbx+EC_ERR],1
    xor eax,eax
    pop rdi
    pop rsi
    pop rbx
    ret

; Av1EcExitCheck(rcx=etat) -> eax 0 si SymbolMaxBits >= -14 (conformite
; exit_symbol spec 8.2.4), 1 sinon. Ne consomme rien.
Av1EcExitCheck:
    mov rax,[rcx+EC_MAXBITS]
    cmp rax,-14
    jl .bad
    xor eax,eax
    ret
.bad:
    mov eax,1
    ret

; ============================================================================
; Porte de couverture phase 2.
; Avif2Coverage(rcx=info phase1 8192 o) -> eax masque AV2_BLK_*.
; 0 = fichier dans le sous-ensemble vise (v51 fusion + v55
; SCT/grain/GBR : 8/10/12 bits, mono/420/422/444 selon profil
; 0/1/2, keyframe, multi-tuiles <=32 localisees, SB64/128,
; lossless, alpha compose par le wrapper, film grain 7.18
; conforme, SCT palette + intra block copy acceptes (bits
; 1024/65536 jamais poses), sans superres/seg/qmatrix/resize ;
; filter-intra, intra-edge-filter (v49), CDEF et deblocking (v50),
; loop restoration et delta_q/delta_lf (v51) acceptes, bits
; 128/256/512/2048/131072 jamais poses ; 4:4:0 refuse (bit
; chroma). Matrice identite GBR acceptee (v55) seulement dans
; sa forme conforme spec 5.5.2 : cp=1 (BT.709), tc=13 (sRGB),
; mc=0, plein range, subsampling 0/0 (4:4:4), non mono ; la
; combinaison profil/profondeur ci-dessous borne a profil 1
; 8/10 bits et profil 2 12 bits. Tout autre mc=0 bloque.
; Alpha hors sous-ensemble
; (non mono/8 bits/dims differentes) refuse par le wrapper, jamais
; ignore : ce masque ne le signale plus.
; ============================================================================
Avif2Coverage:
    push rbx
    mov rbx,rcx
    xor eax,eax
    cmp dword [rbx+AV_DEPTH],8
    je .c1
    cmp dword [rbx+AV_DEPTH],10
    je .c1
    cmp dword [rbx+AV_DEPTH],12
    je .c1
    or eax,AV2_BLK_DEPTH
.c1:
    ; chroma/profil/profondeur (v51) : mono/420/422/444 valides selon
    ; profil ; 440 (code 4) et combinaison invalide bloques.
    ; v55 GBR : mc=0 accepte seulement si cp=1, tc=13, plein range,
    ; subsampling 0/0 et chroma 444 (forme conforme, deja forcee par
    ; le parseur avif.inc ; controle defensif ici, info non fiable).
    cmp dword [rbx+AV_MONO],0
    jne .mcok                   ; mono (dont alpha) : mc sans objet
    cmp dword [rbx+AV_MC],0
    jne .mcok
    cmp dword [rbx+AV_CP],1
    jne .chromablk
    cmp dword [rbx+AV_TC],13
    jne .chromablk
    cmp dword [rbx+AV_FULL_RANGE],1
    jne .chromablk
    cmp dword [rbx+AV_SUBSX],0
    jne .chromablk
    cmp dword [rbx+AV_SUBSY],0
    jne .chromablk
    cmp dword [rbx+AV_CHROMA],3
    jne .chromablk
.mcok:
    cmp dword [rbx+AV_PROFILE],2
    ja .chromablk
    cmp dword [rbx+AV_MONO],0
    jne .mono
    mov ecx,[rbx+AV_CHROMA]
    cmp ecx,1
    jb .chromablk               ; code 0 sans mono = incoherent
    cmp ecx,3
    ja .chromablk               ; 440 et au-dela
    cmp dword [rbx+AV_PROFILE],0
    je .p0
    cmp dword [rbx+AV_PROFILE],1
    je .p1
    ; profil 2 : 422 (8/10/12), 420/444 en 12 bits seulement
    cmp ecx,2
    je .c2
    cmp dword [rbx+AV_DEPTH],12
    je .c2
    jmp .chromablk
.p0:
    cmp ecx,1
    jne .chromablk
    cmp dword [rbx+AV_DEPTH],12
    je .chromablk
    jmp .c2
.p1:
    cmp ecx,3
    jne .chromablk
    cmp dword [rbx+AV_DEPTH],12
    je .chromablk
    jmp .c2
.mono:
    cmp dword [rbx+AV_PROFILE],1
    je .chromablk
    jmp .c2
.chromablk:
    or eax,AV2_BLK_CHROMA
.c2:
    cmp dword [rbx+AV_FRAME_TYPE],0
    jne .notkey
    cmp dword [rbx+AV_FRAME_NON_INTRA],0
    jne .notkey
    cmp dword [rbx+AV_SHOW_EXISTING],0
    jne .notkey
    cmp dword [rbx+AV_SHOW_FRAME],0
    jne .c3
.notkey:
    or eax,AV2_BLK_NOTKEY
.c3:
    ; v51 : multi-tuiles accepte, table info = 32 tuiles max
    cmp dword [rbx+AV_TILE_COLS],1
    jb .tiles
    cmp dword [rbx+AV_TILE_COLS],64
    ja .tiles
    cmp dword [rbx+AV_TILE_ROWS],1
    jb .tiles
    cmp dword [rbx+AV_TILE_ROWS],64
    ja .tiles
    mov ecx,[rbx+AV_TILE_COLS]
    imul ecx,[rbx+AV_TILE_ROWS]
    cmp ecx,32
    ja .tiles
    cmp [rbx+AV_TILES_LOCATED],ecx
    je .c4
.tiles:
    or eax,AV2_BLK_TILES
.c4:
    cmp dword [rbx+AV_SUPERRES_DENOM],8
    je .c5
    or eax,AV2_BLK_SUPERRES
.c5:
    cmp dword [rbx+AV_APPLY_GRAIN],0
    je .c6
    cmp dword [rbx+AV_GRAIN_VALID],0
    jne .c6                     ; v55 : grain conforme accepte
    or eax,AV2_BLK_GRAIN        ; parametres absents/non conformes
.c6:
    cmp dword [rbx+AV_SEG_ENABLED],0
    je .c7
    or eax,AV2_BLK_SEG
.c7:
    ; v50 : CDEF accepte (read_cdef + filtre 7.15 dans avif3.inc),
    ; aucun blocage pose ici, bit 128 jamais pose. Deblock (c9)
    ; accepte aussi v50.
.c8:
    ; v51 : loop restoration acceptee (read_lr + filtre 7.17 dans
    ; avif3.inc), bit 256 jamais pose, meme si UsesLr.
.c9:
    ; v50 : loop filter (deblocking) accepte, aucun blocage pose ici.
    ; v51 : delta_q/delta_lf par superbloc acceptes (read_delta_qindex
    ; + read_delta_lf), bit 131072 jamais pose.
.c10:
    ; v55 : allow_screen_content_tools accepte (palette intra
    ; 5.11.46/5.11.49 + prediction 7.11.2.6 dans avif3.inc),
    ; aucun blocage pose ici, bit 1024 jamais pose.
.c11:
    ; v51 : alpha accepte (decode mono + composition BGRA wrapper),
    ; aucun blocage pose ici, bit 2048 jamais pose.
.c12:
    cmp dword [rbx+AV_USING_QMATRIX],0
    je .c13
    or eax,AV2_BLK_QMATRIX
.c13:
    mov ecx,[rbx+AV_RENDER_W]
    cmp ecx,[rbx+AV_FRAME_W]
    jne .render
    mov ecx,[rbx+AV_RENDER_H]
    cmp ecx,[rbx+AV_FRAME_H]
    je .c14
.render:
    or eax,AV2_BLK_RENDER
.c14:
    mov ecx,[rbx+AV_FRAME_W]
    test ecx,ecx
    jz .dims
    cmp ecx,16384
    ja .dims
    mov ecx,[rbx+AV_FRAME_H]
    test ecx,ecx
    jz .dims
    cmp ecx,16384
    jbe .c15
.dims:
    or eax,AV2_BLK_DIMS
.c15:
    ; v49 : enable_filter_intra (bit0) et enable_intra_edge_filter
    ; (bit1) acceptes, aucun blocage pose ici. CDEF (c7), deblock
    ; (c9), restoration (c8) et delta_q/delta_lf acceptes v50/v51.
.c16:
    ; v55 : allow_intrabc accepte (use_intrabc, pile DV 7.10.2,
    ; prediction copie 7.11.3, var-tx/transform_tree, tx types
    ; inter dans avif3.inc), bit 65536 jamais pose. Le parseur
    ; avif.inc desactive deja loop filter/CDEF/LR/delta_lf quand
    ; allow_intrabc (spec frame header), avif3 garde en plus.
.done:
    pop rbx
    ret

; ============================================================================
; Prediction intra 8 bits (spec 7.11.2). Parametres via structure :
;   +0 dst q, +8 stride d, +12 w d, +16 h d, +20 mode d,
;   +24 above q (w octets), +32 left q (h octets), +40 corner d,
;   +44 availU d, +48 availL d
; Modes : 0 DC, 1 V, 2 H, 12 PAETH. Autres : retour 1 (non implemente).
; Bords indisponibles : construction spec 7.11.2.1 (corrige v48,
; defauts signales par le chantier A) : sans above mais avec left,
; AboveRow est constant = left[0] (et symetriquement LeftCol =
; above[0]) ; sans aucun bord above=127, left=129, corner=128 ;
; corner = above[0] si seul above, left[0] si seul left.
; DC sans bord = 128.
; Retour eax 0 ok, 1 mode non implemente, 2 arguments invalides.
; ============================================================================
%define IP_DST 0
%define IP_STRIDE 8
%define IP_W 12
%define IP_H 16
%define IP_MODE 20
%define IP_ABOVE 24
%define IP_LEFT 32
%define IP_CORNER 40
%define IP_AVAILU 44
%define IP_AVAILL 48

; lecture bord : entree rbx=params, ecx=index, edx=0 above/1 left -> eax
Av1IntraEdge:
    test edx,edx
    jnz .left
    cmp dword [rbx+IP_AVAILU],0
    je .noabove
    mov rax,[rbx+IP_ABOVE]
    movzx eax,byte [rax+rcx]
    ret
.noabove:                       ; spec : AboveRow = left[0] si left dispo
    cmp dword [rbx+IP_AVAILL],0
    je .fillu
    mov rax,[rbx+IP_LEFT]
    movzx eax,byte [rax]
    ret
.fillu:
    mov eax,127
    ret
.left:
    cmp dword [rbx+IP_AVAILL],0
    je .noleft
    mov rax,[rbx+IP_LEFT]
    movzx eax,byte [rax+rcx]
    ret
.noleft:                        ; spec : LeftCol = above[0] si above dispo
    cmp dword [rbx+IP_AVAILU],0
    je .filll
    mov rax,[rbx+IP_ABOVE]
    movzx eax,byte [rax]
    ret
.filll:
    mov eax,129
    ret

Av1IntraPred:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    mov rbx,rcx
    test rbx,rbx
    jz .badarg
    cmp qword [rbx+IP_DST],0
    je .badarg
    mov eax,[rbx+IP_W]
    test eax,eax
    jz .badarg
    cmp eax,128
    ja .badarg
    mov eax,[rbx+IP_H]
    test eax,eax
    jz .badarg
    cmp eax,128
    ja .badarg
    mov eax,[rbx+IP_STRIDE]
    cmp eax,[rbx+IP_W]
    jb .badarg
    cmp dword [rbx+IP_AVAILU],0
    je .chkleft
    cmp qword [rbx+IP_ABOVE],0
    je .badarg
.chkleft:
    cmp dword [rbx+IP_AVAILL],0
    je .mode
    cmp qword [rbx+IP_LEFT],0
    je .badarg
.mode:
    mov eax,[rbx+IP_MODE]
    cmp eax,0
    je .dc
    cmp eax,1
    je .vpred
    cmp eax,2
    je .hpred
    cmp eax,12
    je .paeth
    mov eax,1                   ; directionnel/smooth/CfL : non implemente
    jmp .out
.dc:
    xor r12d,r12d               ; somme
    xor r13d,r13d               ; compte
    cmp dword [rbx+IP_AVAILU],0
    je .dcleft
    xor ecx,ecx
.dcu:
    cmp ecx,[rbx+IP_W]
    jae .dcleft
    mov rax,[rbx+IP_ABOVE]
    movzx eax,byte [rax+rcx]
    add r12d,eax
    inc r13d
    inc ecx
    jmp .dcu
.dcleft:
    cmp dword [rbx+IP_AVAILL],0
    je .dcval
    xor ecx,ecx
.dcl:
    cmp ecx,[rbx+IP_H]
    jae .dcval
    mov rax,[rbx+IP_LEFT]
    movzx eax,byte [rax+rcx]
    add r12d,eax
    inc r13d
    inc ecx
    jmp .dcl
.dcval:
    test r13d,r13d
    jnz .dcavg
    mov r12d,128
    jmp .fill
.dcavg:
    mov eax,r13d
    shr eax,1
    add eax,r12d
    xor edx,edx
    div r13d
    mov r12d,eax
.fill:                          ; remplir tout le bloc avec r12b
    xor r14d,r14d               ; y
.filly:
    cmp r14d,[rbx+IP_H]
    jae .ok
    mov rax,[rbx+IP_DST]
    mov ecx,r14d
    imul ecx,[rbx+IP_STRIDE]
    add rax,rcx
    xor ecx,ecx
.fillx:
    cmp ecx,[rbx+IP_W]
    jae .fillnext
    mov [rax+rcx],r12b
    inc ecx
    jmp .fillx
.fillnext:
    inc r14d
    jmp .filly
.vpred:
    xor r14d,r14d
.vy:
    cmp r14d,[rbx+IP_H]
    jae .ok
    xor r15d,r15d
.vx:
    cmp r15d,[rbx+IP_W]
    jae .vnext
    mov ecx,r15d
    xor edx,edx
    call Av1IntraEdge
    mov rcx,[rbx+IP_DST]
    mov edx,r14d
    imul edx,[rbx+IP_STRIDE]
    add rcx,rdx
    mov [rcx+r15],al
    inc r15d
    jmp .vx
.vnext:
    inc r14d
    jmp .vy
.hpred:
    xor r14d,r14d
.hy:
    cmp r14d,[rbx+IP_H]
    jae .ok
    mov ecx,r14d
    mov edx,1
    call Av1IntraEdge
    mov r12d,eax
    mov rax,[rbx+IP_DST]
    mov ecx,r14d
    imul ecx,[rbx+IP_STRIDE]
    add rax,rcx
    xor ecx,ecx
.hx:
    cmp ecx,[rbx+IP_W]
    jae .hnext
    mov [rax+rcx],r12b
    inc ecx
    jmp .hx
.hnext:
    inc r14d
    jmp .hy
.paeth:
    ; pred = argmin |base - candidat|, base = above[x]+left[y]-corner,
    ; candidats left,above,corner ; egalites : left d'abord (spec).
    xor r14d,r14d               ; y
.py:
    cmp r14d,[rbx+IP_H]
    jae .ok
    xor r15d,r15d               ; x
.px:
    cmp r15d,[rbx+IP_W]
    jae .pnext
    mov ecx,r15d
    xor edx,edx
    call Av1IntraEdge
    mov r12d,eax                ; above
    mov ecx,r14d
    mov edx,1
    call Av1IntraEdge
    mov r13d,eax                ; left
    mov esi,[rbx+IP_CORNER]
    cmp dword [rbx+IP_AVAILU],0
    je .pnoabove
    cmp dword [rbx+IP_AVAILL],0
    jne .pcorner                ; les deux bords : corner fourni
    mov rax,[rbx+IP_ABOVE]      ; seul above : corner = above[0]
    movzx esi,byte [rax]
    jmp .pcorner
.pnoabove:
    cmp dword [rbx+IP_AVAILL],0
    je .pnobord
    mov rax,[rbx+IP_LEFT]       ; seul left : corner = left[0]
    movzx esi,byte [rax]
    jmp .pcorner
.pnobord:
    mov esi,128                 ; aucun bord : corner spec = 128
.pcorner:
    and esi,255
    lea eax,[r12+r13]
    sub eax,esi                 ; base
    mov ecx,eax
    sub ecx,r12d
    test ecx,ecx
    jns .d1
    neg ecx
.d1:                            ; ecx = pAbove
    mov edx,eax
    sub edx,r13d
    test edx,edx
    jns .d2
    neg edx
.d2:                            ; edx = pLeft
    mov edi,eax
    sub edi,esi
    test edi,edi
    jns .d3
    neg edi
.d3:                            ; edi = pCorner
    ; ordre spec 7.11.2.2 (corrige v48) : left si pLeft<=pTop et
    ; pLeft<=pCorner (egalite pLeft=pTop -> Left), sinon top si
    ; pTop<=pCorner, sinon corner.
    cmp edx,ecx
    ja .chkabove                ; pLeft > pAbove
    cmp edx,edi
    ja .chkabove                ; pLeft > pCorner
    mov eax,r13d                ; left
    jmp .store
.chkabove:
    cmp ecx,edi
    ja .choosecorner            ; pAbove > pCorner
    mov eax,r12d                ; above
    jmp .store
.choosecorner:
    mov eax,esi
.store:
    mov rcx,[rbx+IP_DST]
    mov edx,r14d
    imul edx,[rbx+IP_STRIDE]
    add rcx,rdx
    mov [rcx+r15],al
    inc r15d
    jmp .px
.pnext:
    inc r14d
    jmp .py
.ok:
    xor eax,eax
    jmp .out
.badarg:
    mov eax,2
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; ============================================================================
; Transformees inverses exactes + residu.
; Av1InvIdentity(rcx=coeffs i32*, edx=w, r8d=h, r9d=shift) en place :
; coeff = (x + (1<<(s-1))) >> s arithmetique, s=0 identite.
; Le shift spec selon la taille (7.13.3) est fourni par l'appelant.
Av1InvIdentity:
    push rbx
    push rsi
    push rdi
    test rcx,rcx
    jz .bad
    cmp edx,1
    jb .bad
    cmp edx,64
    ja .bad
    cmp r8d,1
    jb .bad
    cmp r8d,64
    ja .bad
    cmp r9d,15
    ja .bad
    mov rbx,rcx
    mov eax,edx
    imul eax,r8d
    mov esi,eax                 ; n
    test r9d,r9d
    jz .ok
    mov edi,1
    mov ecx,r9d
    dec ecx
    shl edi,cl                  ; round = 1<<(shift-1)
    xor edx,edx
.loop:
    cmp edx,esi
    jae .ok
    mov eax,[rbx+rdx*4]
    add eax,edi
    mov ecx,r9d
    sar eax,cl
    mov [rbx+rdx*4],eax
    inc edx
    jmp .loop
.ok:
    xor eax,eax
    pop rdi
    pop rsi
    pop rbx
    ret
.bad:
    mov eax,2
    pop rdi
    pop rsi
    pop rbx
    ret

; Av1InvWht4(rcx=coeffs i32[16] ligne-major, edx=shift ligne,
; r8d=clamp hi entre passes) en place. Clamp spec 7.13.3 :
; Clip3(-(1<<(colClampRange-1)), (1<<(colClampRange-1))-1, .) avec
; colClampRange = Max(BitDepth+6,16) : hi=32767 (8/10 bits),
; hi=131071 (12 bits, v51 fusion).
; Walsh-Hadamard inverse 4x4 spec 7.13.2.10 + 7.13.3 (lossless) :
; 1D : a=T0>>s, c=T1>>s, d=T2>>s, b=T3>>s ; a+=c ; d-=b ;
; e=(a-d)>>1 ; b=e-b ; c=e-c ; a-=b ; d+=c ; T=[a,b,c,d].
; Lignes avec s=edx (spec : 2), clamp intermediaire +-32768
; (colClampRange=16 a 8 bits), colonnes avec s=0. Aucun Round2
; final (rowShift=colShift=0 en lossless). Prouve MAE=0 v51 sur
; corpus lossless libaom reel + genere (const/gradient/bruit/420).
Av1InvWht4:
    push rbx
    push rsi
    push rdi
    test rcx,rcx
    jz .bad
    cmp edx,15
    ja .bad
    mov rbx,rcx
    mov esi,edx                 ; shift ligne
    push r8                     ; clamp hi (r8 ecrase par les lignes)
    xor edi,edi                 ; r
.row:
    cmp edi,4
    jae .clamp
    mov edx,edi
    shl edx,2                   ; base
    mov eax,[rbx+rdx*4]
    mov ecx,esi
    sar eax,cl                  ; x0
    mov r8d,[rbx+rdx*4+4]
    mov ecx,esi
    sar r8d,cl                  ; x1 = c
    mov r9d,[rbx+rdx*4+8]
    mov ecx,esi
    sar r9d,cl                  ; x2
    mov r10d,[rbx+rdx*4+12]
    mov ecx,esi
    sar r10d,cl                 ; x3 = b
    add eax,r8d                 ; a = x0+x1
    sub r9d,r10d                ; d = x2-x3
    mov r11d,eax
    sub r11d,r9d
    sar r11d,1                  ; e = (a-d)>>1
    mov ecx,r11d
    sub ecx,r10d                ; b = e-x3
    sub r11d,r8d                ; c = e-x1
    sub eax,ecx                 ; a -= b
    add r9d,r11d                ; d += c
    mov [rbx+rdx*4],eax
    mov [rbx+rdx*4+4],ecx
    mov [rbx+rdx*4+8],r11d
    mov [rbx+rdx*4+12],r9d
    inc edi
    jmp .row
.clamp:
    xor edx,edx
.cloop:
    cmp edx,16
    jae .cols
    mov eax,[rbx+rdx*4]
    cmp eax,[rsp]               ; clamp hi
    jle .c1
    mov eax,[rsp]
.c1:
    mov ecx,[rsp]
    neg ecx
    dec ecx                     ; lo = -(hi+1)
    cmp eax,ecx
    jge .c2
    mov eax,ecx
.c2:
    mov [rbx+rdx*4],eax
    inc edx
    jmp .cloop
.cols:
    xor edi,edi                 ; c
.col:
    cmp edi,4
    jae .ok
    mov eax,[rbx+rdi*4]         ; x0
    mov r8d,[rbx+rdi*4+16]      ; x1
    mov r9d,[rbx+rdi*4+32]      ; x2
    mov r10d,[rbx+rdi*4+48]     ; x3
    add eax,r8d                 ; a
    sub r9d,r10d                ; d
    mov r11d,eax
    sub r11d,r9d
    sar r11d,1                  ; e
    mov ecx,r11d
    sub ecx,r10d                ; b
    sub r11d,r8d                ; c
    sub eax,ecx                 ; a
    add r9d,r11d                ; d
    mov [rbx+rdi*4],eax
    mov [rbx+rdi*4+16],ecx
    mov [rbx+rdi*4+32],r11d
    mov [rbx+rdi*4+48],r9d
    inc edi
    jmp .col
.ok:
    pop rax                     ; clamp hi empile
    xor eax,eax
    pop rdi
    pop rsi
    pop rbx
    ret
.bad:
    mov eax,2
    pop rdi
    pop rsi
    pop rbx
    ret

; Av1AddResidualClip(rcx=dst u8*, edx=stride, r8=residu i32* ligne-major
;   w*h, r9d=w, [rsp+40]=h apres push...) -- API simple via structure :
; Av1AddResidual(rcx=params) : +0 dst q, +8 stride d, +12 w d, +16 h d,
;   +24 residu q (i32, pas = w). dst = clip255(dst + residu).
Av1AddResidual:
    push rbx
    push rsi
    push rdi
    push r12
    mov rbx,rcx
    test rbx,rbx
    jz .bad
    cmp qword [rbx],0
    je .bad
    cmp qword [rbx+24],0
    je .bad
    mov eax,[rbx+12]
    test eax,eax
    jz .bad
    cmp eax,128
    ja .bad
    mov eax,[rbx+16]
    test eax,eax
    jz .bad
    cmp eax,128
    ja .bad
    xor r12d,r12d               ; y
.y:
    cmp r12d,[rbx+16]
    jae .ok
    xor esi,esi                 ; x
.x:
    cmp esi,[rbx+12]
    jae .next
    mov rax,[rbx]
    mov ecx,r12d
    imul ecx,[rbx+8]
    add rax,rcx
    movzx eax,byte [rax+rsi]
    mov rcx,[rbx+24]
    mov edx,r12d
    imul edx,[rbx+12]
    add edx,esi
    add eax,[rcx+rdx*4]
    test eax,eax
    jns .hi
    xor eax,eax
.hi:
    cmp eax,255
    jbe .store
    mov eax,255
.store:
    mov rcx,[rbx]
    mov edx,r12d
    imul edx,[rbx+8]
    add rcx,rdx
    mov [rcx+rsi],al
    inc esi
    jmp .x
.next:
    inc r12d
    jmp .y
.ok:
    xor eax,eax
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
.bad:
    mov eax,2
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; ============================================================================
; Conversion couleur 8 bits YUV 4:2:0 / mono -> BGRA.
; Av1Yuv420ToBgra(rcx=params) :
;   +0 y q, +8 ystride d, +12 w d, +16 h d, +24 u q, +32 v q,
;   +40 cstride d, +44 matrix d (6=BT.601, 1=BT.709, 2=non specifie->601),
;   +48 full_range d, +56 dst q BGRA, +64 dststride d (octets),
;   +68 mono d (u/v ignores, gris)
; Chroma nearest (echantillon (x/2,y/2)). Coefficients entiers x256 :
;   limite 601 : R=1.164(Y-16)+1.596(V-128) etc.
;   plein  601 : R=Y+1.402(V-128), G=Y-0.344(U-128)-0.714(V-128),
;                B=Y+1.772(U-128)
;   limite 709 : R=1.164(Y-16)+1.793(V-128), G=...-0.213(U-128)-0.533(V-128)
;                B=...+2.115(U-128)
;   plein  709 : R=Y+1.575(V-128), G=Y-0.187(U-128)-0.468(V-128),
;                B=Y+1.856(U-128)
; Retour 0 ok, 1 matrice non supportee (GBR/2020/...), 2 arguments.
; ============================================================================
Av1Yuv420ToBgra:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    mov rbx,rcx
    test rbx,rbx
    jz .bad
    cmp qword [rbx],0
    je .bad
    cmp qword [rbx+56],0
    je .bad
    mov eax,[rbx+12]
    test eax,eax
    jz .bad
    cmp eax,16384
    ja .bad
    mov eax,[rbx+16]
    test eax,eax
    jz .bad
    cmp eax,16384
    ja .bad
    cmp dword [rbx+68],0
    jne .matrix
    cmp qword [rbx+24],0
    je .bad
    cmp qword [rbx+32],0
    je .bad
.matrix:
    mov eax,[rbx+44]
    cmp eax,6
    je .coeff
    cmp eax,2
    je .coeff                   ; non specifie : 601 (defaut AVIF usuel)
    cmp eax,1
    je .coeff
    mov eax,1
    jmp .out
.coeff:
    ; selection coefficients dans r12..r15 + base Y dans pile
    ; r12=cy, r13=cRv, r14=cGu, r15=cGv, [rsp]=cBu, [rsp+8]=yoff
    sub rsp,16
    cmp dword [rbx+48],0
    jne .full
    mov r12d,298                ; 1.164*256
    mov qword [rsp+8],16
    cmp dword [rbx+44],1
    je .lim709
    mov r13d,409                ; 1.596*256
    mov r14d,-100               ; -0.392*256 (601 limite G,U)
    mov r15d,-208               ; -0.813*256
    mov qword [rsp],517         ; 2.018*256
    jmp .go
.lim709:
    mov r13d,459                ; 1.793*256
    mov r14d,-55                ; -0.213*256
    mov r15d,-136               ; -0.533*256
    mov qword [rsp],541         ; 2.115*256
    jmp .go
.full:
    mov r12d,256
    mov qword [rsp+8],0
    cmp dword [rbx+44],1
    je .full709
    mov r13d,359                ; 1.402*256
    mov r14d,-88                ; -0.344*256
    mov r15d,-183               ; -0.714*256
    mov qword [rsp],454         ; 1.772*256
    jmp .go
.full709:
    mov r13d,403                ; 1.575*256
    mov r14d,-48                ; -0.187*256
    mov r15d,-120               ; -0.468*256
    mov qword [rsp],475         ; 1.856*256
.go:
    xor r8d,r8d                 ; y
.yloop:
    cmp r8d,[rbx+16]
    jae .ok
    xor r9d,r9d                 ; x
.xloop:
    cmp r9d,[rbx+12]
    jae .ynext
    mov rax,[rbx]
    mov ecx,r8d
    imul ecx,[rbx+8]
    add rax,rcx
    movzx eax,byte [rax+r9]
    sub rax,[rsp+8]
    imul eax,r12d               ; cy*(Y-yoff)
    mov r10d,eax                ; base
    xor r11d,r11d               ; U-128
    xor esi,esi                 ; V-128
    cmp dword [rbx+68],0
    jne .rgb
    mov rax,[rbx+24]
    mov ecx,r8d
    shr ecx,1
    imul ecx,[rbx+40]
    add rax,rcx
    mov ecx,r9d
    shr ecx,1
    movzx eax,byte [rax+rcx]
    lea r11d,[rax-128]
    mov rax,[rbx+32]
    mov ecx,r8d
    shr ecx,1
    imul ecx,[rbx+40]
    add rax,rcx
    mov ecx,r9d
    shr ecx,1
    movzx eax,byte [rax+rcx]
    lea esi,[rax-128]
.rgb:
    ; R
    mov eax,esi
    imul eax,r13d
    add eax,r10d
    add eax,128
    sar eax,8
    call .clip
    mov edi,eax                 ; R
    ; G
    mov eax,r11d
    imul eax,r14d
    mov ecx,esi
    imul ecx,r15d
    add eax,ecx
    add eax,r10d
    add eax,128
    sar eax,8
    call .clip
    push rax                    ; G
    ; B
    mov eax,r11d
    imul eax,[rsp+8]            ; cBu (pile decalee par push)
    add eax,r10d
    add eax,128
    sar eax,8
    call .clip
    mov ecx,eax                 ; B
    pop rax                     ; G
    mov rdx,[rbx+56]
    push rcx
    mov ecx,r8d
    imul ecx,[rbx+64]
    add rdx,rcx
    pop rcx
    lea rdx,[rdx+r9*4]
    mov [rdx],cl                ; B
    mov [rdx+1],al              ; G
    mov [rdx+2],dil             ; R
    mov byte [rdx+3],255        ; A
    inc r9d
    jmp .xloop
.ynext:
    inc r8d
    jmp .yloop
.ok:
    add rsp,16
    xor eax,eax
    jmp .out
.clip:                          ; eax -> clip 0..255, preserve tout sauf eax
    test eax,eax
    jns .cliphi
    xor eax,eax
    ret
.cliphi:
    cmp eax,255
    jbe .clipdone
    mov eax,255
.clipdone:
    ret
.bad:
    mov eax,2
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; ============================================================================
; Conversion couleur uint16 natif YUV mono/420/422/444, 8/10/12 bits
; -> BGRA (v51). Av1YuvToBgra16(rcx=params) : meme structure que
; Av1Yuv420ToBgra (strides en echantillons uint16) plus :
;   +72 depth d (8/10/12), +76 subx d, +80 suby d.
; Reduction profondeur documentee : v8 = (v + (1<<(shift-1)))>>shift,
; shift=depth-8 (identite en 8 bits), puis memes coefficients x256
; et matrices 601/709/non-specifiee->601 que la conversion 8 bits.
; Chroma nearest : echantillon (x>>subx, y>>suby).
; v55 matrice identite GBR (matrix=0) : acceptee seulement non
; mono, subx=suby=0 (4:4:4) et plein range ; plans AV1 dans
; l'ordre G (plan 0, parametre y), B (plan 1, u), R (plan 2, v),
; aucune matrice appliquee : BGRA = clip(red(B)), clip(red(G)),
; clip(red(R)), 255, red = reduction profondeur ci-dessus.
; Retour 0 ok, 1 matrice non supportee (2020/... ou identite
; hors forme conforme), 2 arguments (dont 4:4:0, controle avant
; la matrice).
; La preuve MAE=0 du decodeur porte sur les plans natifs ; cette
; conversion est exacte par rapport a la formule ci-dessus.
; ============================================================================
Av1YuvToBgra16:
    push rbx
    push rsi
    push rdi
    push rbp
    push r12
    push r13
    push r14
    push r15
    mov rbp,rsp
    sub rsp,40
    mov rbx,rcx
    test rbx,rbx
    jz .bad
    cmp qword [rbx],0
    je .bad
    cmp qword [rbx+56],0
    je .bad
    mov eax,[rbx+12]
    test eax,eax
    jz .bad
    cmp eax,16384
    ja .bad
    mov eax,[rbx+16]
    test eax,eax
    jz .bad
    cmp eax,16384
    ja .bad
    cmp dword [rbx+72],8
    je .depthok
    cmp dword [rbx+72],10
    je .depthok
    cmp dword [rbx+72],12
    jne .bad
.depthok:
    cmp dword [rbx+76],1
    ja .bad
    cmp dword [rbx+80],1
    ja .bad
    cmp dword [rbx+76],0
    jne .subsok
    cmp dword [rbx+80],0
    jne .bad                    ; 4:4:0 refuse
.subsok:
    cmp dword [rbx+68],0
    jne .matrix
    cmp qword [rbx+24],0
    je .bad
    cmp qword [rbx+32],0
    je .bad
    cmp dword [rbx+40],0
    je .bad
.matrix:
    mov eax,[rbx+44]
    cmp eax,0
    je .gbrchk
    cmp eax,6
    je .coeff
    cmp eax,2
    je .coeff
    cmp eax,1
    je .coeff
    mov eax,1
    jmp .out
.gbrchk:                        ; identite conforme seulement (v55)
    cmp dword [rbx+68],0
    jne .badmatrix              ; mono : pas de GBR a 1 plan
    cmp dword [rbx+76],0
    jne .badmatrix              ; subx != 0
    cmp dword [rbx+80],0
    jne .badmatrix              ; suby != 0 (4:4:0 inclus)
    cmp dword [rbx+48],0
    je .badmatrix               ; identite = plein range obligatoire
    jmp .coeff
.badmatrix:
    mov eax,1
    jmp .out
.coeff:
    ; r12=cy, r13=cRv, r14=cGu, r15=cGv, [rbp-8]=cBu, [rbp-16]=yoff,
    ; [rbp-24]=shift, [rbp-32]=arrondi reduction
    mov eax,[rbx+72]
    sub eax,8
    mov [rbp-24],eax
    xor eax,eax
    cmp dword [rbp-24],0
    je .roundok
    mov ecx,[rbp-24]
    dec ecx
    mov eax,1
    shl eax,cl
.roundok:
    mov [rbp-32],eax
    cmp dword [rbx+44],0
    je .gbrgo                   ; v55 : pas de coefficients, plans G/B/R
    cmp dword [rbx+48],0
    jne .full
    mov r12d,298
    mov qword [rbp-16],16
    cmp dword [rbx+44],1
    je .lim709
    mov r13d,409
    mov r14d,-100
    mov r15d,-208
    mov qword [rbp-8],517
    jmp .go
.lim709:
    mov r13d,459
    mov r14d,-55
    mov r15d,-136
    mov qword [rbp-8],541
    jmp .go
.full:
    mov r12d,256
    mov qword [rbp-16],0
    cmp dword [rbx+44],1
    je .full709
    mov r13d,359
    mov r14d,-88
    mov r15d,-183
    mov qword [rbp-8],454
    jmp .go
.full709:
    mov r13d,403
    mov r14d,-48
    mov r15d,-120
    mov qword [rbp-8],475
.go:
    xor r8d,r8d                 ; y
.yloop:
    cmp r8d,[rbx+16]
    jae .ok
    xor r9d,r9d                 ; x
.xloop:
    cmp r9d,[rbx+12]
    jae .ynext
    mov rax,[rbx]
    mov ecx,r8d
    imul ecx,[rbx+8]
    add ecx,r9d
    movzx eax,word [rax+rcx*2]
    call .red
    sub rax,[rbp-16]
    imul eax,r12d
    mov r10d,eax                ; base
    xor r11d,r11d               ; U-128
    xor esi,esi                 ; V-128
    cmp dword [rbx+68],0
    jne .rgb
    mov ecx,[rbx+80]
    mov eax,r8d
    shr eax,cl                  ; cy = y>>suby
    imul eax,[rbx+40]
    mov ecx,[rbx+76]
    mov edx,r9d
    shr edx,cl                  ; cx = x>>subx
    add eax,edx
    mov rcx,[rbx+24]
    movzx eax,word [rcx+rax*2]
    call .red
    lea r11d,[rax-128]
    mov ecx,[rbx+80]
    mov eax,r8d
    shr eax,cl
    imul eax,[rbx+40]
    mov ecx,[rbx+76]
    mov edx,r9d
    shr edx,cl
    add eax,edx
    mov rcx,[rbx+32]
    movzx eax,word [rcx+rax*2]
    call .red
    lea esi,[rax-128]
.rgb:
    mov eax,esi
    imul eax,r13d
    add eax,r10d
    add eax,128
    sar eax,8
    call .clip
    mov edi,eax                 ; R
    mov eax,r11d
    imul eax,r14d
    mov ecx,esi
    imul ecx,r15d
    add eax,ecx
    add eax,r10d
    add eax,128
    sar eax,8
    call .clip
    push rax                    ; G
    mov eax,r11d
    imul eax,[rbp-8]            ; cBu
    add eax,r10d
    add eax,128
    sar eax,8
    call .clip
    mov ecx,eax                 ; B
    pop rax                     ; G
    mov rdx,[rbx+56]
    push rcx
    mov ecx,r8d
    imul ecx,[rbx+64]
    add rdx,rcx
    pop rcx
    lea rdx,[rdx+r9*4]
    mov [rdx],cl
    mov [rdx+1],al
    mov [rdx+2],dil
    mov byte [rdx+3],255
    inc r9d
    jmp .xloop
.ynext:
    inc r8d
    jmp .yloop
.ok:
    xor eax,eax
    jmp .out
.gbrgo:                         ; v55 identite : G=plan0 B=plan1 R=plan2
    xor r8d,r8d                 ; y
.gbyloop:
    cmp r8d,[rbx+16]
    jae .ok
    xor r9d,r9d                 ; x
.gbxloop:
    cmp r9d,[rbx+12]
    jae .gbynext
    mov rax,[rbx]               ; plan 0 = G, stride ystride
    mov ecx,r8d
    imul ecx,[rbx+8]
    add ecx,r9d
    movzx eax,word [rax+rcx*2]
    call .red
    call .clip
    mov esi,eax                 ; G
    mov rax,[rbx+24]            ; plan 1 = B, stride cstride
    mov ecx,r8d
    imul ecx,[rbx+40]
    add ecx,r9d
    movzx eax,word [rax+rcx*2]
    call .red
    call .clip
    mov edi,eax                 ; B
    mov rax,[rbx+32]            ; plan 2 = R, stride cstride
    mov ecx,r8d
    imul ecx,[rbx+40]
    add ecx,r9d
    movzx eax,word [rax+rcx*2]
    call .red
    call .clip                  ; eax = R
    mov rdx,[rbx+56]
    push rax
    mov ecx,r8d
    imul ecx,[rbx+64]
    add rdx,rcx
    pop rax
    lea rdx,[rdx+r9*4]
    mov [rdx],dil               ; B
    mov [rdx+1],sil             ; G
    mov [rdx+2],al              ; R
    mov byte [rdx+3],255        ; A (alpha compose ensuite si present)
    inc r9d
    jmp .gbxloop
.gbynext:
    inc r8d
    jmp .gbyloop
.red:                           ; eax natif -> eax 8 bits (v51)
    cmp dword [rbp-24],0
    je .reddone
    add eax,[rbp-32]
    mov ecx,[rbp-24]
    shr eax,cl
.reddone:
    ret
.clip:
    test eax,eax
    jns .cliphi
    xor eax,eax
    ret
.cliphi:
    cmp eax,255
    jbe .clipdone
    mov eax,255
.clipdone:
    ret
.bad:
    mov eax,2
.out:
    add rsp,40
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbp
    pop rdi
    pop rsi
    pop rbx
    ret
