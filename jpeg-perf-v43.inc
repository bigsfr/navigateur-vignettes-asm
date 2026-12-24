; ============================================================================
; jpeg-perf-v43.inc - prototype JPEG baseline multi-symbole (v43, /tmp)
; A inclure APRES jpeg-perf-v42.inc, avec les patchs v43 appliques a
; decoders.inc (JPG_PLANES) et jpeg-perf-v42.inc (scan + boucle tail).
; Voir RAPPORT-JPEG-V43.md.
;
; Principe : en vignette (denom 4/8), l'essentiel des symboles AC tombe
; dans la boucle "tail" de v42 (k>kmax, aucun coefficient garde, seuls
; run+size comptent pour avancer k). Symboles courts : 5,3-5,9 bits
; en moyenne (code+valeur), donc un lookahead 12 bits contient souvent
; 2-3 symboles complets. Table multi par table AC : 4096 entrees u16
; indexees par les 12 prochains bits, construite au debut du scan
; baseline (gate : denom>=4, >=512 MCU) depuis le lookahead 10 bits
; existant. Entree : bits 0-4 = bits a consommer (code+valeur de tous
; les symboles, <=25, garanti par JPGR42_ENSURE32), bits 5-10 = dk
; total, bits 11-12 = statut (1=continuer, 2=EOB). 0 = repli chemin
; v42 symbole par symbole (code long/invalide, depassement...).
; Exactitude : la sequence s'arrete a EOB/ZRL (jamais de symbole apres),
; et la boucle tail ne prend l'entree que si k+dk<=64, sinon repli
; v42 sans avoir consomme un bit : les cas d'echec (atterrissage
; k>=64), ZRL depassant et EOB gardent exactement la semantique v42.
; Cas limite trouve au harnais : k+dk=64 avec EOB en fin de sequence
; replie aussi, car v42 termine le bloc a k=64 sans consommer l'EOB
; (les bits suivants sont le DC du bloc suivant).
; Stockage : work+JPG_MULTI, 4 slots de 8 Kio (index table AC 0..3),
; pointeur par composant en comp+152 (libre, stride 160).
; ============================================================================

%ifndef JPEG_PERF_V43_INCLUDED
%define JPEG_PERF_V43_INCLUDED

; JPG_MULTI (45056) est defini dans decoders.inc (patch v43), avant
; jpeg-perf-v42.inc qui l'utilise dans le cache du scan.

section .text

; JpegBuildMulti43(rcx=table AC, rdx=dest u16[4096])
; Construit la table multi 12 bits depuis le lookahead 10 bits de la
; table (mot len|symbole<<4 a +1408). Ecrase rax,rcx,rdx,r8,r9,r10.
; Preserve rbx,rsi,rdi,r11,r12-r15.
JpegBuildMulti43:
    push rbp
    mov rbp,rsp
    push rbx
    push rsi
    push rdi
    sub rsp,72
    mov rbx,rcx                    ; table AC
    mov rdi,rdx                    ; dest
    xor esi,esi                    ; prefixe p 0..4095
.prefix:
    mov qword [rbp-40],0           ; pos (bits avant le symbole courant)
    mov qword [rbp-48],0           ; dk accumule
    mov qword [rbp-56],0           ; consume (0 = aucun symbole accepte)
    mov qword [rbp-64],1           ; statut : 1 continuer, 2 EOB
.sym:
    cmp qword [rbp-40],12
    jae .finish                    ; prochain code hors prefixe
    ; index lookahead 10 bits : ((p<<pos)&0xFFF)>>2 (bourrage zeros a
    ; droite : un code <= bits restants est le vrai code, prefixe libre)
    mov eax,esi
    mov rcx,[rbp-40]
    shl eax,cl
    and eax,0xFFF
    shr eax,2
    movzx eax,word [rbx+rax*2+1408]
    test eax,eax
    jz .finish                     ; code >10 bits ou invalide : repli
    mov ecx,eax
    and ecx,15                     ; longueur code
    mov rdx,[rbp-40]
    add rdx,rcx                    ; pos+len
    cmp rdx,12
    ja .finish                     ; code pas entierement dans le prefixe
    shr eax,4                      ; symbole
    mov r8d,eax
    shr r8d,4                      ; run
    and eax,15                     ; size
    test eax,eax
    jnz .val
    cmp r8d,15
    je .zrl
    ; EOB (size 0, run<15, semantique v42) : terminal
    mov [rbp-56],rdx               ; consume = pos+len
    mov qword [rbp-64],2
    jmp .finish
.zrl:
    mov rax,[rbp-48]
    add rax,16
    cmp rax,63
    ja .finish                     ; dk hors champ 6 bits : arret avant
    mov [rbp-48],rax
    mov [rbp-56],rdx               ; consume = pos+len, statut continuer
    jmp .finish                    ; terminal (controle k<64 en tete v42)
.val:
    mov r9,[rbp-48]
    lea r9,[r9+r8+1]               ; nouveau dk = dk+run+1
    cmp r9,63
    ja .finish
    lea r10,[rdx+rax]              ; total = pos+len+size
    cmp r10,25
    ja .finish                     ; garanti par ENSURE32 (>=25 bits)
    mov [rbp-48],r9
    mov [rbp-40],r10               ; pos = total
    mov [rbp-56],r10               ; consume = total
    jmp .sym
.finish:
    mov rax,[rbp-56]
    test rax,rax
    jz .zero                       ; aucun symbole : entree 0 = repli
    mov rcx,[rbp-48]
    shl rcx,5
    or rax,rcx
    mov rcx,[rbp-64]
    shl rcx,11
    or rax,rcx
.zero:
    mov [rdi+rsi*2],ax
    inc esi
    cmp esi,4096
    jb .prefix
    add rsp,72
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret

%endif ; JPEG_PERF_V43_INCLUDED
