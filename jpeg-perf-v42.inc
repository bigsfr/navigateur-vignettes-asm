; ============================================================================
; jpeg-perf-v42.inc - prototype performance JPEG v42 (NE PAS inclure seul)
; A inclure APRES decoders.inc (main.asm : juste apres la ligne
; %include "decoders.inc"), avec le patch jpeg-perf-v42.patch applique
; a decoders.inc + main.asm. Voir RAPPORT-JPEG-PERF-V42.md.
;
; Principe : le decodage vignette (thumb 160) est domine par l'entropie
; (IDCT/couleur AVX2 v20 deja en place, mesures ablation dans le rapport).
;  1. JPGR42_ENSURE32 + reception combinee : 25 bits garantis avant le
;     symbole Huffman, code (<=10, lookahead) + bits de valeur (<=15)
;     consommes sans second controle de refill. Chemin lent (>10 bits,
;     ~1 % des symboles mesures) inchange via JpegHuffDecode.
;  2. Baseline : boucle "tail" des que k > kmax(denominateur) : plus de
;     lecture keep/zigzag/quant, plus d'extend/store, juste Huffman +
;     saut des bits de valeur ; EOB rapide, IDCT n=1 inline (denom 8).
;  3. Progressif : coefficients compacts du seul coin garde n x n
;     (128/32/8/2 octets par bloc selon denominateur, patch allocation
;     + finition) + masque 64 bits des coefficients non nuls par bloc
;     (plan dedie, composant+144), maintenu par DC/AC-premier.
;     Raffinement AC : seuls les non-nuls du coin sont visites un par
;     un, les bits hors coin sont comptes en popcnt et consommes en
;     vrac, positions de zeros par PDEP sur le masque (avant : balayage
;     k=Ss..Se par bloc, 7,87 M iterations sur 2048x1536 denom 4).
;  4. JpegDecodeScanV42 : flux entropie en registres pendant tout le
;     scan, composants/tables/quant en cache cadre, budget charge par
;     MCU (entrelace) / par ligne (composant unique) au lieu d'un appel
;     BudgetCharge par bloc et par scan, dispatch direct.
;  5. Patchs associes : div par bloc supprimee (table jpgDenomToN),
;     recherche de marqueur du scan saute (denom 8 progressif) en AVX2,
;     stride compact JpegCoeffPtr/finition.
; Semantique : memes coefficients, meme IDCT, meme couleur -> sortie
; bit-identique a v41 sur tout le corpus + fuzz (voir test). Seule
; difference observable : granularite du budget (detail 33) a l'MCU /
; la ligne pres, total d'unites inchange.
; Registres : r12 = cadre JPEG (rbp de DecodeJpegNative), comme
; decoders.inc. Flux entropie en r13=pos, r14=bitbuf, r15=bitcnt.
; ============================================================================

%ifndef JPEG_PERF_V42_INCLUDED
%define JPEG_PERF_V42_INCLUDED
section .data
align 32
jpgFF32    times 32 db 0xFF
; denominateur (1,2,4,8) -> n IDCT ; index direct par denominateur
jpgDenomToN dd 0,8,4,0,2,0,0,0,1
; denominateur -> plus grand k zigzag garde (coin n x n, n=8/denom)
; denom 2 (n=4) : k<=24 ; denom 4 (n=2) : k<=4 ; denom 8 (n=1) : k=0
jpgDenomKmax dd 0,63,24,0,4,0,0,0,0
; octets coefficients compacts par bloc (coin n x n int16) par denom.
jpgDenomCoeffBytes dd 0,128,32,0,8,0,0,0,2
; slot compact par k zigzag et denominateur : slot = y*n+x si le
; coefficient est dans le coin garde, -1 sinon (jamais stocke, seul
; le masque non-nul le suit). Tables indexees par denominateur :
; jpgSlotTables[denom] -> table 64 octets signes.
jpgSlotD1 db 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63
jpgSlotD2 db 0,1,4,8,5,2,3,6,9,12,-1,13,10,7,-1,-1,-1,11,14,-1,-1,-1,-1,-1,15,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
jpgSlotD4 db 0,1,2,-1,3,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
jpgSlotD8 db 0,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1
align 8
jpgSlotTables dq 0,jpgSlotD1,jpgSlotD2,0,jpgSlotD4,0,0,0,jpgSlotD8
section .text

; JPGR42_ENSURE32 : garantir >=25 bits, ecrase rax,rcx,rdx.
; Meme refill que JPGR_ENSURE (32 bits SWAR sans FF, sinon octet par
; octet, bourrage FF00, marqueur en attente [r12-64], pad bits 1 a EOF)
; mais seuil 32 : bitcnt<32 + 32 <= 63, jamais de debordement bitbuf.
%macro JPGR42_ENSURE32 0
%%loop:
    cmp r15,25
    jae %%done
    cmp qword [r12-64],0
    jne %%pad
    lea rcx,[r13+4]
    cmp rcx,[r12-16]
    ja %%slow
    mov rcx,[r12-8]
    mov eax,[rcx+r13]
    mov edx,eax
    not edx
    mov ecx,edx
    sub ecx,0x01010101
    not edx
    and ecx,edx
    test ecx,0x80808080
    jnz %%slow
    bswap eax
    mov ecx,32
    sub rcx,r15
    shl rax,cl
    or r14,rax
    add r15,32
    add r13,4
    jmp %%loop
%%slow:
    cmp r13,[r12-16]
    jae %%eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+r13]
    inc r13
    cmp eax,0xFF
    jne %%byte
    cmp r13,[r12-16]
    jae %%eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+r13]
    cmp eax,0
    je %%stuffed
    cmp eax,0xFF
    je %%loop
    inc r13
    mov [r12-64],rax
    jmp %%pad
%%stuffed:
    inc r13
    mov eax,0xFF
%%byte:
    mov ecx,56
    sub rcx,r15
    shl rax,cl
    or r14,rax
    add r15,8
    jmp %%loop
%%eof:
    mov qword [r12-64],0xD9
%%pad:
    mov rax,-1
    mov rcx,r15
    shr rax,cl
    or r14,rax
    mov r15,64
%%done:
%endmacro

; JPGR42_HUFF_RECV : table r11 -> rax=symbole (ou -1), rdx=valeur brute
; des (symbole&15) bits suivants, r10=nombre de bits recus.
; Ecrase rcx. Preserve rbx,rsi,rdi,r8,r9,r11.
; Rapide : 25 bits garantis, code<=10 + valeur<=15 <= 25, aucun refill
; entre code et valeur. Lent : JpegHuffDecode puis refill variable.
; NB : la valeur est recue avant les controles appelant (symbole>15,
; k hors bloc...) ; en cas d'echec aucun coefficient n'est stocke,
; rc/detail/sortie inchanges (verifie corpus + fuzz).
%macro JPGR42_HUFF_RECV 0
    JPGR42_ENSURE32
    mov rax,r14
    shr rax,54
    movzx edx,word [r11+rax*2+1408]
    test edx,edx
    jz %%slow
    mov eax,edx
    shr eax,4                      ; symbole
    and edx,15                     ; longueur code
    mov r10d,eax
    and r10d,15                    ; n bits valeur
    mov rcx,rdx
    shl r14,cl
    sub r15,rdx
    test r10,r10
    jz %%zero
    mov rdx,r14
    mov rcx,64
    sub rcx,r10
    shr rdx,cl
    mov rcx,r10
    shl r14,cl
    sub r15,r10
    jmp %%done
%%zero:
    xor edx,edx
    jmp %%done
%%slow:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    mov rcx,r11
    call JpegHuffDecode
    mov r13,[r12-40]
    mov r14,[r12-48]
    mov r15,[r12-56]
    cmp rax,-1
    je %%fail
    mov r10d,eax
    and r10d,15
    test r10,r10
    jz %%zero2
    push rax
    JPGR_ENSURE_VAR
    mov rdx,r14
    mov rcx,64
    sub rcx,r10
    shr rdx,cl
    mov rcx,r10
    shl r14,cl
    sub r15,r10
    pop rax
    jmp %%done
%%zero2:
    xor edx,edx
    jmp %%done
%%fail:
    xor edx,edx
    xor r10d,r10d
%%done:
%endmacro

; JPGR42_HUFF32 : table r11 -> rax=symbole (ou -1), r10d=0 rapide
; (>=15 bits garantis apres le code : bit signe / EOB-run sans refill)
; ou 1 lent (refill a faire par l'appelant). Ecrase rcx,rdx.
%macro JPGR42_HUFF32 0
    JPGR42_ENSURE32
    mov rax,r14
    shr rax,54
    movzx edx,word [r11+rax*2+1408]
    test edx,edx
    jz %%slow
    mov eax,edx
    shr eax,4
    and edx,15
    mov rcx,rdx
    shl r14,cl
    sub r15,rdx
    xor r10d,r10d
    jmp %%done
%%slow:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    mov rcx,r11
    call JpegHuffDecode
    mov r13,[r12-40]
    mov r14,[r12-48]
    mov r15,[r12-56]
    mov r10d,1
%%done:
%endmacro

; JPGR42_EXTEND : valeur brute rdx, n=r10 -> rax signe. Ecrase rcx,rdx.
; Sans branche (inspire du principe libjpeg-turbo, code original) :
; seuil = 1<<(n-1) ; si brut < seuil, sbb donne le masque -1 et on
; retranche (2^n-1) = 2*seuil-1, sinon masque 0 et rien n'est retranche.
; n=0 : brut=0, sortie directe (le decalage n-1 serait indefini).
; n<=15 partout (categorie DC controlee <=15, taille AC = quartet).
%macro JPGR42_EXTEND 0
    mov rax,rdx
    test r10,r10
    jz %%done
    lea rcx,[r10-1]
    mov rdx,1
    shl rdx,cl                     ; seuil 2^(n-1)
    cmp rax,rdx
    sbb rcx,rcx                    ; -1 si brut < seuil, sinon 0
    lea rdx,[rdx+rdx-1]            ; 2^n-1
    and rdx,rcx
    sub rax,rdx
%%done:
%endmacro

; ---------------------------------------------------------------- baseline
; JpegDecodeBlockBaselineV42(rcx=composant, rdx=bx, r8=by,
;   r9=table DC, r10=table AC, r11=quant) -> eax 1/0
; Flux entropie r13/r14/r15 en entree/sortie (persiste dans le scan,
; synchronise par JpegDecodeScanV42). rbx=composant rsi=bloc rdi=quant.
    align 16
JpegDecodeBlockBaselineV42:
    push rbp
    mov rbp,rsp
    push rbx
    sub rsp,104
    mov qword [rbp-96],0           ; drapeau |coeff dequantise|>=2048
    mov rbx,rcx
    mov rax,[rbx+152]
    mov [rbp-88],rax               ; v43 : table multi AC ou 0
    mov [rbp-48],rdx
    mov [rbp-56],r8
    mov [rbp-64],r10               ; table AC
    mov rdi,r11                    ; quant
    mov r11,r9                     ; table DC
    mov rax,[r12-32]
    mov rax,[rax+INF_WORKPTR]
    lea rsi,[rax+JPG_BLOCK]
    vpxor ymm0,ymm0,ymm0
    cmp qword [r12-128],8
    je .zskip
    vmovdqu [rsi],ymm0
    vmovdqu [rsi+32],ymm0
    cmp qword [r12-128],4
    jae .zskip
    vmovdqu [rsi+64],ymm0
    vmovdqu [rsi+96],ymm0
    cmp qword [r12-128],2
    jae .zskip
    vmovdqu [rsi+128],ymm0
    vmovdqu [rsi+160],ymm0
    vmovdqu [rsi+192],ymm0
    vmovdqu [rsi+224],ymm0
.zskip:
    vzeroupper
    JPGR42_HUFF_RECV
    cmp rax,15
    ja .fail                       ; -1 ou categorie >15
    JPGR42_EXTEND
    add [rbx+64],rax
    mov rax,[rbx+64]
    movzx ecx,word [rdi]
    imul rax,rcx
    mov [rsi],eax
    lea rcx,[rax+2047]             ; garde IDCT int32 : DC hors
    cmp rcx,4094                   ; [-2047,2047] (64 bits, dcPred
    jbe .dcok                      ; peut depasser int32 en crafted)
    mov qword [rbp-96],1
.dcok:
    mov r11,[rbp-64]               ; table AC
    mov rax,[r12-128]
    lea rcx,[jpgDenomKmax]
    mov eax,[rcx+rax*4]
    mov [rbp-72],rax               ; kmax
    lea rax,[jpgKeep2]
    cmp qword [r12-128],2
    je .keepset
    lea rax,[jpgKeep4]
    cmp qword [r12-128],4
    je .keepset
    lea rax,[jpgKeep8]
.keepset:
    mov [rbp-80],rax               ; keep (denom 1 : inutilise)
    mov r9d,1
    cmp qword [r12-128],1
    je .acfull
    ; ---- coin garde, k<=kmax
    align 16
.acloop:
    cmp r9d,64
    jae .idct
    cmp r9,[rbp-72]
    ja .tail
    JPGR42_HUFF_RECV
    cmp rax,-1
    je .fail
    mov r8d,eax
    shr r8d,4                      ; run
    test r10,r10
    jnz .acval
    cmp r8d,15
    jne .idct                      ; EOB
    add r9d,16                     ; ZRL
    jmp .acloop
.acval:
    add r9d,r8d
    cmp r9d,64
    jae .fail
    cmp r9,[rbp-72]
    ja .tailnext                   ; valeur deja consommee, coef saute
    mov rcx,[rbp-80]
    cmp byte [rcx+r9],0
    je .acskip
    JPGR42_EXTEND
    lea rcx,[jpgZigzag]
    movzx ecx,byte [rcx+r9]
    movzx edx,word [rdi+rcx*2]
    imul rax,rdx
    mov [rsi+rcx*4],eax
    add eax,2047                   ; garde : |AC|<=32767 (taille<=15)
    cmp eax,4094                   ; et quant<=65535, produit int32
    jbe .acskip                    ; exact, test non signe suffisant
    mov qword [rbp-96],1
.acskip:
    inc r9d
    jmp .acloop
.tailnext:
    inc r9d
    ; ---- tail : k>kmax, aucun coefficient garde, saut pur
    ; v43 : table multi 12 bits (jpeg-perf-v43.inc) si presente.
    ; Entree prise seulement si k+dk<=64, sinon repli single sans
    ; bit consomme (semantique echec/ZRL/EOB v42 exacte), et repli
    ; si k+dk=64 avec EOB (v42 termine a k=64 sans consommer l'EOB).
    ; Boucles separees : aucun test du pointeur multi par symbole
    ; (denom 2 sans multi ne doit pas regresser).
.tail:
    cmp r9d,64
    jae .idct
    mov r10,[rbp-88]
    test r10,r10
    jz .tailsingle_loop
    align 16
.tailmulti:
    cmp r9d,64
    jae .idct
    JPGR42_ENSURE32
    mov rax,r14
    shr rax,52                     ; 12 prochains bits
    movzx eax,word [r10+rax*2]
    test eax,eax
    jz .tailsingle_once            ; repli (code long/invalide)
    mov edx,eax
    shr edx,5
    and edx,63                     ; dk total
    lea r8d,[r9+rdx]
    cmp r8d,64
    ja .tailsingle_once            ; repli exact pres du bord
    jne .multitake
    test eax,0x1000                ; statut EOB (bit 12) ?
    jnz .tailsingle_once           ; k+dk=64 + EOB : voir ci-dessus
.multitake:
    mov ecx,eax
    and ecx,31                     ; bits a consommer (<=25)
    shl r14,cl
    sub r15,rcx
    mov r9d,r8d
    shr eax,11
    cmp eax,2
    je .idct                       ; EOB dans la sequence
    jmp .tailmulti
.tailsingle_once:
    JPGR42_HUFF_RECV
    test eax,eax
    jz .idct                       ; EOB (symbole 0, cas frequent)
    cmp rax,-1
    je .fail
    shr eax,4                      ; run (taille deja consommee)
    test r10,r10
    jnz .tailval_once
    cmp eax,15
    jne .idct                      ; EOB
    add r9d,16
    jmp .tail
.tailval_once:
    add r9d,eax
    cmp r9d,64
    jae .fail
    inc r9d
    jmp .tail
    align 16
.tailsingle_loop:
    cmp r9d,64
    jae .idct
    JPGR42_HUFF_RECV
    test eax,eax
    jz .idct                       ; EOB (symbole 0, cas frequent)
    cmp rax,-1
    je .fail
    shr eax,4                      ; run (taille deja consommee)
    test r10,r10
    jnz .tailval
    cmp eax,15
    jne .idct                      ; EOB
    add r9d,16
    jmp .tail
.tailval:
    add r9d,eax
    cmp r9d,64
    jae .fail
    inc r9d
    jmp .tail
    ; ---- denom 1 : tout est garde
    align 16
.acfull:
    cmp r9d,64
    jae .idct
    JPGR42_HUFF_RECV
    cmp rax,-1
    je .fail
    mov r8d,eax
    shr r8d,4
    test r10,r10
    jnz .fullval
    cmp r8d,15
    jne .idct
    add r9d,16
    jmp .acfull
.fullval:
    add r9d,r8d
    cmp r9d,64
    jae .fail
    JPGR42_EXTEND
    lea rcx,[jpgZigzag]
    movzx ecx,byte [rcx+r9]
    movzx edx,word [rdi+rcx*2]
    imul rax,rdx
    mov [rsi+rcx*4],eax
    add eax,2047                   ; garde IDCT int32 (voir .acval)
    cmp eax,4094
    jbe .fullok
    mov qword [rbp-96],1
.fullok:
    inc r9d
    jmp .acfull
.idct:
    cmp qword [r12-128],8
    jne .idctcall
    movsxd rax,dword [rsi]         ; DC dequantise, n=1 inline
    add rax,4
    sar rax,3
    add rax,128
    xor ecx,ecx
    cmp rax,0
    cmovl rax,rcx
    mov ecx,255
    cmp rax,255
    cmovg rax,rcx
    mov rcx,[rbx+80]               ; planeW
    imul rcx,[rbp-56]              ; by
    add rcx,[rbp-48]               ; bx
    add rcx,[rbx+72]               ; planePtr
    mov [rcx],al
    mov eax,1
    jmp .out
.idctcall:
    xor r10d,r10d                  ; mode 0 int64 si garde levee
    cmp qword [rbp-96],0
    jne .modeok
    mov r10d,2                     ; mode 2 : int32 sans test (dense)
    cmp qword [r12-128],1
    jne .modeok                    ; denom2 (n=4) : sans test toujours
                                   ; gagnant mesure, meme image plate
    cmp r9d,8
    ja .modeok                     ; k final >8 : bloc dense presume
    mov r10d,1                     ; mode 1 : int32 saut des nuls (creux)
.modeok:
    mov rcx,rbx
    mov rdx,[rbp-48]
    mov r8,[rbp-56]
    mov r9,rsi
    call JpegIdctBlock
    mov eax,1
    jmp .out
.fail:
    xor eax,eax
.out:
    add rsp,104
    pop rbx
    pop rbp
    ret

; ---------------------------------------------------------------- DC prog.
; JpegBlockDCV42(rcx=composant, rdx=bx, r8=by, r9=table DC) -> eax 1/0
; Coefficient DC compact slot 0, masque bit0 maintenu. Flux r13-15.
JpegBlockDCV42:
    push rbp
    mov rbp,rsp
    push rbx
    sub rsp,72
    mov rbx,rcx
    mov [rbp-64],r9                ; table DC
    mov rax,[rbx+104]              ; planeBlocksX
    imul rax,r8
    add rax,rdx                    ; index bloc
    mov [rbp-48],rax
    mov rax,[r12-128]
    lea rcx,[jpgDenomCoeffBytes]
    mov ecx,[rcx+rax*4]
    mov rax,[rbp-48]
    imul rax,rcx
    add rax,[rbx+96]
    mov rsi,rax                    ; coeff compact
    mov qword [rbp-56],0           ; adresse masque ou 0
    mov rax,[rbx+144]
    test rax,rax
    jz .nomask
    mov rcx,[rbp-48]
    lea rax,[rax+rcx*8]
    mov [rbp-56],rax
.nomask:
    cmp qword [r12-184],0          ; Ah
    jne .refine
    mov r11,[rbp-64]
    JPGR42_HUFF_RECV
    cmp rax,15
    ja .fail
    JPGR42_EXTEND
    mov rcx,[r12-192]              ; Al
    shl rax,cl
    add [rbx+64],rax
    mov rax,[rbx+64]
    mov [rsi],ax
    jmp .maskupd
.refine:
    JPGR_ENSURE 1
    mov rax,r14
    shl r14,1
    dec r15
    test rax,rax
    jns .ok                        ; bit 0 : rien
    movsx eax,word [rsi]
    mov rdx,1
    mov ecx,[r12-192]
    shl rdx,cl
    or rax,rdx
    mov [rsi],ax
    mov [rbx+64],rax
.maskupd:
    mov rcx,[rbp-56]
    test rcx,rcx
    jz .ok
    movsx eax,word [rsi]
    test eax,eax
    jz .maskclr
    or qword [rcx],1
    jmp .ok
.maskclr:
    and qword [rcx],-2
.ok:
    mov eax,1
    jmp .out
.fail:
    xor eax,eax
.out:
    add rsp,72
    pop rbx
    pop rbp
    ret


; --- macros raffinement inline (cadre rbp de JpegBlockACV42) ---
; Registres : rbx=masque rsi=coeff r8=p1 r9=k r11=table rdi=rangeMask
; flux r13/r14/r15. Locaux : -112 zeros -120 valeur -136 bits intervalle
; -168 slots -184 bits vrac -192 kmax -200 fin intervalle.
; JPGR42_REFINE_ONE : rcx=k non nul <=kmax, consomme 1 bit dans l'ordre.
; Raffinement sans branche : le bit consomme, la validite du slot et
; l'absence du bit Al deviennent trois masques ANDes ; le delta signe
; (+/-p1 selon le signe du coefficient, formule xor/sub) est masque a
; zero des qu'une condition tombe, et le stockage final reecrit alors
; la valeur inchangee (slot -1 ramene a 0 par le masque de validite :
; coeff[0] relu puis reecrit a l'identique, aucun effet observable,
; mono-thread par bloc). Locaux libres du cadre : [rbp-128] masque
; bit, [rbp-144] coefficient relu. Ecrase rax,rcx,rdx,r10 comme avant
; (r10 servait deja de sauvegarde de k), preserve rbx,rsi,rdi,r8,r9,r11.
%macro JPGR42_REFINE_ONE 0
    mov r10,rcx
    JPGR_ENSURE 1
    mov rax,r14
    shl r14,1
    dec r15
    sar rax,63                     ; masque bit de raffinement (-1/0)
    mov [rbp-128],rax
    mov rcx,[rbp-168]
    movsx rcx,byte [rcx+r10]       ; slot compact ou -1 (k<=kmax, hors coin)
    mov rdx,rcx
    sar rdx,63
    not rdx                        ; masque slot valide
    and rcx,rdx                    ; slot 0 si hors coin
    movsx rax,word [rsi+rcx*2]
    mov [rbp-144],rax
    mov r10,rax
    and r10,r8
    neg r10
    sar r10,63
    not r10                        ; masque bit Al absent
    and rdx,r10
    and rdx,[rbp-128]              ; masque total des trois conditions
    sar rax,63                     ; signe du coefficient (-1/0)
    mov r10,r8
    xor r10,rax
    sub r10,rax                    ; delta signe : -p1 si negatif, +p1 sinon
    and r10,rdx
    mov rax,[rbp-144]
    add rax,r10
    mov [rsi+rcx*2],ax
%endmacro
; JPGR42_REFINE_INTERVAL : non-nuls de [r9,[rbp-200]) dans [Ss..Se].
; Prefixe k<=kmax un par un, reste compte en popcnt dans [rbp-184]
; (consomme en vrac par l'appelant avant le prochain symbole Huffman :
; l'ordre des bits est preserve, les gardes precedent les hors-coin).
%macro JPGR42_REFINE_INTERVAL 0
    cmp r9,63
    ja %%done
    mov rax,rbx
    and rax,rdi
    mov rcx,r9
    mov rdx,-1
    shl rdx,cl
    and rax,rdx
    cmp qword [rbp-200],64
    jae %%nomask
    mov rcx,[rbp-200]
    mov rdx,1
    shl rdx,cl
    dec rdx
    and rax,rdx
%%nomask:
    mov [rbp-136],rax
%%loop:
    mov rax,[rbp-136]
    test rax,rax
    jz %%bulk
    tzcnt rcx,rax
    cmp rcx,[rbp-192]
    ja %%bulk
    blsr rax,rax
    mov [rbp-136],rax
    JPGR42_REFINE_ONE
    jmp %%loop
%%bulk:
    mov rax,[rbp-136]
    popcnt rax,rax
    add [rbp-184],rax
%%done:
%endmacro
; JPGR42_ADVANCE_ZEROS : saute [rbp-112] nuls depuis r9 en raffinant
; les non-nuls rencontres. Arrivee par PDEP sur le masque des zeros.
; eax=1, r9 apres le dernier zero compte ; eax=0 si Se depasse.
%macro JPGR42_ADVANCE_ZEROS 0
    cmp qword [rbp-112],0
    je %%ok
    cmp r9,[r12-176]
    ja %%over
    mov rax,rbx
    not rax
    and rax,rdi
    mov rcx,r9
    mov rdx,-1
    shl rdx,cl
    and rax,rdx                    ; zeros >= r9 dans [Ss..Se]
    popcnt rcx,rax
    cmp rcx,[rbp-112]
    jb %%overrun
    mov rcx,[rbp-112]
    mov rdx,1
    shl rdx,cl
    dec rdx
    pdep rdx,rdx,rax
    bsr rax,rdx
    lea rax,[rax+1]
    mov [rbp-200],rax
    JPGR42_REFINE_INTERVAL
    mov r9,[rbp-200]
    jmp %%ok
%%overrun:
    mov rax,[r12-176]
    inc rax
    mov [rbp-200],rax
    JPGR42_REFINE_INTERVAL
    mov r9,[rbp-200]
%%over:
    xor eax,eax
    jmp %%done
%%ok:
    mov eax,1
%%done:
%endmacro
; JPGR42_FIND_LANDING : r9 jusqu'au prochain nul <=Se, raffine les
; non-nuls. eax=1 si trouve, 0 si k>Se.
%macro JPGR42_FIND_LANDING 0
    cmp r9,[r12-176]
    ja %%over
    mov rax,rbx
    not rax
    and rax,rdi
    mov rcx,r9
    mov rdx,-1
    shl rdx,cl
    and rax,rdx
    test rax,rax
    jz %%none
    tzcnt rax,rax
    mov [rbp-200],rax
    JPGR42_REFINE_INTERVAL
    mov r9,[rbp-200]
    mov eax,1
    jmp %%done
%%none:
    mov rax,[r12-176]
    inc rax
    mov [rbp-200],rax
    JPGR42_REFINE_INTERVAL
    mov r9,[rbp-200]
%%over:
    xor eax,eax
%%done:
%endmacro
; JPGR42_CONSUME_BULK_IF : consomme les bits vrac accumules.
%macro JPGR42_CONSUME_BULK_IF 0
    cmp qword [rbp-184],0
    je %%skip
    call .consume_bulk
%%skip:
%endmacro

; ---------------------------------------------------------------- AC prog.
; JpegBlockACV42(rcx=composant, rdx=bx, r8=by, r10=table AC) -> eax 1/0
; Premier scan : reception combinee, stockage compact du coin garde
; (slot y*n+x), masque maintenu. Raffinement : masque des non-nuls,
; seuls les coefficients non nuls sont visites, et seuls les gardes
; touchent le plan coefficients (trafic memoire /16 en denom 4).
; Exige le plan masque (patch allocation, composant+144) : absent =
; echec propre. Flux entropie r13/r14/r15 en entree/sortie.
; Registres raffinement : rbx=masque rsi=coeff r8=p1 r9=k r11=table
; rdi=masque [Ss..Se], flux r13/r14/r15.
JpegBlockACV42:
    push rbp
    mov rbp,rsp
    push rbx
    sub rsp,216
    mov [rbp-48],rcx
    mov [rbp-176],r10              ; table AC
    mov rax,[rcx+104]
    imul rax,r8
    add rax,rdx
    mov [rbp-64],rax               ; index bloc
    mov rax,[r12-128]
    lea rcx,[jpgDenomCoeffBytes]
    mov ecx,[rcx+rax*4]
    mov rax,[rbp-64]
    imul rax,rcx
    mov rcx,[rbp-48]
    add rax,[rcx+96]
    mov rsi,rax                    ; coeff compact
    mov [rbp-72],rax
    mov rax,[r12-128]
    lea rcx,[jpgSlotTables]
    mov rax,[rcx+rax*8]
    mov [rbp-168],rax              ; table slots du denominateur
    mov rcx,[rbp-48]
    mov rax,[rcx+144]              ; plan masque
    test rax,rax
    jz .failnomask
    mov rcx,[rbp-64]
    lea rax,[rax+rcx*8]
    mov [rbp-80],rax               ; adresse masque
    cmp qword [r12-184],0          ; Ah
    jne .refine
    ; ---- AC premier
    cmp qword [r12-216],0          ; eobrun
    je .first
    dec qword [r12-216]
    mov eax,1
    jmp .out
.first:
    mov rbx,[rbp-80]
    mov rbx,[rbx]                  ; masque
    mov r11,[rbp-176]
    mov r9,[r12-168]               ; k=Ss
.floop:
    cmp r9,[r12-176]
    ja .fok
    JPGR42_HUFF_RECV
    cmp rax,-1
    je .ffail
    mov r8d,eax
    shr r8d,4                      ; run
    test r10,r10
    jnz .fval
    cmp r8d,15
    je .fzrl
    mov eax,1                      ; EOB run
    mov ecx,r8d
    shl rax,cl
    mov [r12-216],rax
    test r8d,r8d
    je .feob
    mov r10d,r8d
    JPGR_ENSURE_VAR
    mov rax,r14
    mov rcx,64
    sub rcx,r10
    shr rax,cl
    mov rcx,r10
    shl r14,cl
    sub r15,r10
    add [r12-216],rax
.feob:
    dec qword [r12-216]
    jmp .fok
.fzrl:
    add r9,16
    jmp .floop
.fval:
    JPGR42_EXTEND
    mov rcx,[r12-192]              ; Al
    shl rax,cl
    add r9,r8
    cmp r9,[r12-176]
    ja .ffail
    bts rbx,r9
    mov rcx,[rbp-168]
    movsx ecx,byte [rcx+r9]        ; slot compact ou -1
    test ecx,ecx
    js .fnostore
    mov [rsi+rcx*2],ax
.fnostore:
    inc r9
    jmp .floop
.fok:
    mov rax,[rbp-80]
    mov [rax],rbx
    mov eax,1
    jmp .out
.ffail:
    mov rax,[rbp-80]
    mov [rax],rbx
    xor eax,eax
    jmp .out
    ; ---- AC raffinement par masque
.refine:
    mov rbx,[rbp-80]
    mov rbx,[rbx]                  ; masque
    mov eax,1
    mov ecx,[r12-192]
    shl rax,cl
    mov r8,rax                     ; p1 = 1<<Al
    mov rdi,-1
    mov rcx,[r12-168]
    shl rdi,cl                     ; bits >= Ss
    mov rax,-1
    mov rcx,63
    sub rcx,[r12-176]
    shr rax,cl                     ; bits <= Se
    and rdi,rax                    ; rangeMask
    mov rax,[r12-128]
    lea rcx,[jpgDenomKmax]
    mov eax,[rcx+rax*4]
    mov [rbp-192],rax              ; kmax garde
    mov qword [rbp-184],0          ; bits raffinement en vrac
    cmp qword [r12-216],0
    je .rscan
    mov r9,[r12-168]
    mov rax,[r12-176]
    inc rax
    mov [rbp-200],rax
    JPGR42_REFINE_INTERVAL
    dec qword [r12-216]
    jmp .rok
.rscan:
    mov r11,[rbp-176]
    mov r9,[r12-168]               ; k=Ss
.rloop:
    cmp r9,[r12-176]
    ja .rok
    JPGR42_HUFF32                  ; rax=sym, r10d=0 rapide / 1 lent
    cmp rax,-1
    je .rfail
    mov [rbp-152],r10              ; drapeau lent
    mov edx,eax
    shr edx,4                      ; run
    and eax,15                     ; taille
    mov [rbp-160],rdx              ; run
    test eax,eax
    jnz .rval
    cmp edx,15
    je .rzrl
    ; EOB run : eobrun = (1<<run) + receive(run)
    mov eax,1
    mov ecx,edx
    shl rax,cl
    mov [r12-216],rax
    test edx,edx
    je .reob
    mov r10,[rbp-160]
    cmp qword [rbp-152],0
    je .reobfast                   ; >=15 bits garantis, run<=14
    JPGR_ENSURE_VAR
.reobfast:
    mov rax,r14
    mov rcx,64
    sub rcx,r10
    shr rax,cl
    mov rcx,r10
    shl r14,cl
    sub r15,r10
    add [r12-216],rax
.reob:
    mov rax,[r12-176]
    inc rax
    mov [rbp-200],rax
    JPGR42_REFINE_INTERVAL         ; non-nuls restants k..Se
    dec qword [r12-216]
    jmp .rok
.rzrl:
    mov qword [rbp-112],16
    JPGR42_ADVANCE_ZEROS
    JPGR42_CONSUME_BULK_IF
    jmp .rloop                     ; r9>Se termine via controle tete
.rval:
    cmp eax,1
    jne .rfail
    cmp qword [rbp-152],0
    je .rsignfast
    JPGR_ENSURE 1
.rsignfast:
    mov rax,r14
    shr rax,63                     ; bit signe : 1 = positif
    shl r14,1
    dec r15
    mov rcx,r8
    test rax,rax
    jnz .rsignpos
    neg rcx
.rsignpos:
    mov [rbp-120],rcx              ; nouvelle valeur +/-p1
    mov rax,[rbp-160]
    mov [rbp-112],rax              ; zeros a sauter
    JPGR42_ADVANCE_ZEROS
    test eax,eax
    jz .rok                        ; k>Se pendant le placement : ok
    JPGR42_FIND_LANDING
    test eax,eax
    jz .rok
    bts rbx,r9
    mov rcx,[rbp-168]
    movsx ecx,byte [rcx+r9]
    test ecx,ecx
    js .rnostore
    mov rax,[rbp-120]
    mov [rsi+rcx*2],ax
.rnostore:
    inc r9
    JPGR42_CONSUME_BULK_IF
    jmp .rloop
.rok:
    JPGR42_CONSUME_BULK_IF
    mov rax,[rbp-80]
    mov [rax],rbx
    mov eax,1
    jmp .out
.rfail:
    mov rax,[rbp-80]
    mov [rax],rbx
    xor eax,eax
    jmp .out
.failnomask:
    xor eax,eax
.out:
    add rsp,216
    pop rbx
    pop rbp
    ret

; .consume_bulk : consomme [rbp-184] bits de raffinement hors coin
; garde en vrac (leur valeur ne sert a aucun coefficient stocke).
; Ecrase rax,rcx,rdx. Preserve rbx,rsi,r8,r9,r11,rdi.
.consume_bulk:
.cb_loop:
    cmp qword [rbp-184],0
    je .cb_done
    mov rax,[rbp-184]
    cmp rax,r15
    jae .cb_refill
    mov rcx,rax
    shl r14,cl
    sub r15,rax
    mov qword [rbp-184],0
    ret
.cb_refill:
    sub [rbp-184],r15
    xor r14d,r14d
    xor r15d,r15d
    JPGR42_ENSURE32
    jmp .cb_loop
.cb_done:
    ret

; ---------------------------------------------------------------- scan
; JpegDecodeScanV42 -> eax 1/0. Meme contrat que JpegDecodeScan.
; Cache cadre : composants [rbp-160..], tables DC [rbp-192..], tables
; AC [rbp-224..], quant [rbp-256..] (4 entrees, croissant) ; budget par MCU/ligne (total
; d'unites identique : 64 par bloc) ; flux entropie en r13/r14/r15
; pendant tout le scan, synchronise memoire aux restart/fin/echec ;
; dispatch direct v42.
JpegDecodeScanV42:
    push rbp
    mov rbp,rsp
    push rbx
    push r13
    push r14
    push r15
    sub rsp,384
    mov qword [r12-216],0
    xor r10d,r10d
.resetpred:
    cmp r10,[r12-88]
    jae .preddone
    mov rcx,r10
    mov [rbp-40],r10
    call JpegCompPtr
    mov qword [rax+64],0
    mov r10,[rbp-40]
    inc r10
    jmp .resetpred
.preddone:
    ; cache composants/tables/quant du scan + unites budget par MCU
    mov rax,[r12-32]
    mov rax,[rax+INF_WORKPTR]
    mov [rbp-280],rax              ; work
    mov qword [rbp-272],0          ; unites par MCU
    mov qword [rbp-288],0          ; v43 : masque tables multi construites
    xor r10d,r10d
.cacheloop:
    cmp r10,[r12-160]
    jae .cachedone
    lea rcx,[r12-264]
    mov rcx,[rcx+r10*8]
    mov [rbp-40],r10
    call JpegCompPtr
    mov r10,[rbp-40]
    lea rcx,[rbp-160]
    mov [rcx+r10*8],rax
    mov rcx,[rax+8]
    imul rcx,[rax+16]
    shl rcx,6                      ; 64 unites par bloc
    add [rbp-272],rcx
    mov rcx,[rax+32]
    shl rcx,12
    mov rdx,[rbp-280]
    lea rcx,[rdx+rcx+JPG_HDC]
    lea rdx,[rbp-192]
    mov [rdx+r10*8],rcx
    mov rcx,[rax+40]
    shl rcx,12
    mov rdx,[rbp-280]
    lea rcx,[rdx+rcx+JPG_HAC]
    lea rdx,[rbp-224]
    mov [rdx+r10*8],rcx
    mov rcx,[rax+24]
    shl rcx,7
    mov rdx,[rbp-280]
    lea rcx,[rdx+rcx+JPG_QUANT]
    lea rdx,[rbp-256]
    mov [rdx+r10*8],rcx
    ; v43 : table multi AC (baseline, denom>=4, >=512 MCU seulement ;
    ; sinon comp+152=0 et boucle tail v42 inchangee)
    lea rcx,[rbp-160]
    mov rax,[rcx+r10*8]            ; composant
    mov qword [rax+152],0
    cmp qword [r12-96],0           ; progressif ?
    jne .nomulti
    cmp qword [r12-128],4          ; denominateur >= 4 ?
    jb .nomulti
    mov rax,[r12-320]
    imul rax,[r12-328]             ; MCU total
    cmp rax,512
    jb .nomulti
    lea rcx,[rbp-160]
    mov rax,[rcx+r10*8]
    mov rcx,[rax+40]               ; index table AC 0..3
    mov rax,rcx
    shl rax,13                     ; slot * 8192
    add rax,[rbp-280]              ; work
    add rax,JPG_MULTI
    lea rdx,[rbp-160]
    mov rdx,[rdx+r10*8]
    mov [rdx+152],rax              ; comp+152 = table multi
    mov rax,1
    shl rax,cl                     ; bit slot (rcx=index AC)
    test [rbp-288],rax
    jnz .nomulti                   ; deja construite (Cb/Cr partages)
    or [rbp-288],rax
    mov [rbp-40],r10
    lea rcx,[rbp-224]
    mov rcx,[rcx+r10*8]            ; table AC
    lea rdx,[rbp-160]
    mov rdx,[rdx+r10*8]
    mov rdx,[rdx+152]              ; dest multi
    lea rax,[rbp-160]
    mov rax,[rax+r10*8]
    mov r8,[rax+40]                ; index table AC : slot du cache builder
    call JpegBuildMulti43
    mov r10,[rbp-40]
.nomulti:
    inc r10
    jmp .cacheloop
.cachedone:
    mov r13,[r12-40]
    mov r14,[r12-48]
    mov r15,[r12-56]
    mov rax,[r12-104]
    mov [rbp-48],rax               ; compte a rebours restart
    mov qword [rbp-56],0           ; unites decodees (MCU ou blocs)
    cmp qword [r12-160],1
    je .single
    mov qword [rbp-64],0           ; my
.myloop:
    mov rax,[rbp-64]
    cmp rax,[r12-328]
    jae .done
    mov qword [rbp-72],0           ; mx
.mxloop:
    mov rax,[rbp-72]
    cmp rax,[r12-320]
    jae .mxdone
    call .restartcheck
    test eax,eax
    jz .fail
    mov rcx,[r12-32]
    mov rdx,[rbp-272]
    call BudgetCharge
    test eax,eax
    jz .fail
    mov qword [rbp-80],0
.comploop:
    mov rax,[rbp-80]
    cmp rax,[r12-160]
    jae .compdone
    lea rcx,[rbp-160]
    mov rax,[rcx+rax*8]
    mov [rbp-88],rax
    mov qword [rbp-96],0           ; v
.vloop:
    mov rax,[rbp-88]
    mov rax,[rax+16]
    cmp [rbp-96],rax
    jae .vdone
    mov qword [rbp-104],0           ; h
.hloop:
    mov rax,[rbp-88]
    mov rax,[rax+8]
    cmp [rbp-104],rax
    jae .hdone
    mov rax,[rbp-88]
    mov rax,[rax+8]
    imul rax,[rbp-72]
    add rax,[rbp-104]
    mov [rbp-112],rax               ; bx
    mov rax,[rbp-88]
    mov rax,[rax+16]
    imul rax,[rbp-64]
    add rax,[rbp-96]
    mov [rbp-120],rax               ; by
    mov rcx,[rbp-88]
    mov rdx,[rbp-112]
    mov r8,[rbp-120]
    mov rax,[rbp-80]
    lea r9,[rbp-192]
    mov r9,[r9+rax*8]
    lea r10,[rbp-224]
    mov r10,[r10+rax*8]
    lea r11,[rbp-256]
    mov r11,[r11+rax*8]
    call .oneblock
    test eax,eax
    jz .fail
    inc qword [rbp-104]
    jmp .hloop
.hdone:
    inc qword [rbp-96]
    jmp .vloop
.vdone:
    inc qword [rbp-80]
    jmp .comploop
.compdone:
    inc qword [rbp-56]
    cmp qword [r12-104],0
    je .norst1
    dec qword [rbp-48]
.norst1:
    inc qword [rbp-72]
    jmp .mxloop
.mxdone:
    inc qword [rbp-64]
    jmp .myloop
.single:
    mov rax,[rbp-160]
    mov [rbp-88],rax
    mov qword [rbp-120],0           ; by
.syloop:
    mov rax,[rbp-88]
    mov rax,[rax+56]
    cmp [rbp-120],rax
    jae .done
    mov rcx,[r12-32]
    mov rax,[rbp-88]
    mov rdx,[rax+48]
    shl rdx,6                      ; 64 unites par bloc, une ligne
    call BudgetCharge
    test eax,eax
    jz .fail
    mov qword [rbp-112],0           ; bx
.sxloop:
    mov rax,[rbp-88]
    mov rax,[rax+48]
    cmp [rbp-112],rax
    jae .sxdone
    call .restartcheck
    test eax,eax
    jz .fail
    mov rcx,[rbp-88]
    mov rdx,[rbp-112]
    mov r8,[rbp-120]
    mov r9,[rbp-192]
    mov r10,[rbp-224]
    mov r11,[rbp-256]
    call .oneblock
    test eax,eax
    jz .fail
    inc qword [rbp-56]
    cmp qword [r12-104],0
    je .norst2
    dec qword [rbp-48]
.norst2:
    inc qword [rbp-112]
    jmp .sxloop
.sxdone:
    inc qword [rbp-120]
    jmp .syloop
.done:
    mov [r12-40],r13
    mov qword [r12-48],0
    mov qword [r12-56],0
    mov eax,1
    jmp .out
.fail:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    xor eax,eax
.out:
    add rsp,384
    pop r15
    pop r14
    pop r13
    pop rbx
    pop rbp
    ret
.restartcheck:
    cmp qword [r12-104],0
    je .rcok
    cmp qword [rbp-56],0
    je .rcok
    cmp qword [rbp-48],0
    jne .rcok
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    call JpegRestart
    mov r13,[r12-40]
    mov r14,[r12-48]
    mov r15,[r12-56]
    test eax,eax
    jz .rcfail
    mov rax,[r12-104]
    mov [rbp-48],rax
.rcok:
    mov eax,1
    ret
.rcfail:
    xor eax,eax
    ret
.oneblock:
    cmp qword [r12-96],0           ; progressif ?
    je JpegDecodeBlockBaselineV42
    cmp qword [r12-168],0          ; Ss
    je JpegBlockDCV42
    jmp JpegBlockACV42

%endif ; JPEG_PERF_V42_INCLUDED
