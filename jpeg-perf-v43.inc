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
; existant, avec cache entre images a cle exacte (voir plus bas).
; Entree : bits 0-4 = bits a consommer (code+valeur de tous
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

; ---------------------------------------------------------------- cache
; Cache du builder multi entre images : la table multi ne depend que
; du lookahead 10 bits de la table AC (1024 mots a +1408, seuls lus
; par le builder), et les tables Huffman standard se repetent d'une
; photo a l'autre. Cle exacte : copie integrale du lookahead (2 Kio)
; comparee octet par octet, aucun hash, aucune collision possible ;
; un slot par index de table AC (0..3, passe par l'appelant), la
; derniere table vue pour cet index ecrase la precedente.
; Concurrence : les workers (jusqu'a 4) partagent ce cache statique.
; Un spinlock (xchg atomique + pause) protege comparaison, copie
; sortante (8 Kio) et publication (cle+table) ; la construction
; elle-meme se fait HORS verrou dans le tampon de l'appelant, donc
; deux workers sur la meme table nouvelle construisent en parallele
; le meme resultat et publient a tour de role un contenu identique.
; Aucun appel, aucun echec possible sous verrou : pas de blocage
; durable. Sur x86-64, le xchg d'acquisition et le store de
; liberation suffisent (ordre memoire TSO), aucun mfence requis.
section .bss
alignb 32
jpgMultiCacheLock  resd 1
alignb 8
jpgMultiCacheValid resb 4
alignb 32
jpgMultiCacheKey   resb 4*2048     ; lookahead exact par slot
jpgMultiCacheData  resb 4*8192     ; table multi construite par slot
section .text

; JpegBuildMulti43(rcx=table AC, rdx=dest u16[4096], r8=index AC 0..3)
; Meme contrat registres que le builder brut : ecrase rax,rcx,rdx,
; r8,r9,r10 ; preserve rbx,rsi,rdi,r11,r12-r15.
JpegBuildMulti43:
    push rbx
    push rsi
    push rdi
    sub rsp,24
    mov rbx,rcx                    ; table AC
    mov rsi,rdx                    ; dest
    mov rdi,r8
    and rdi,3                      ; slot (appelant : index AC 0..3)
    call .lock
    lea rax,[jpgMultiCacheValid]
    cmp byte [rax+rdi],0
    je .miss
    lea rax,[jpgMultiCacheKey]
    mov rcx,rdi
    shl rcx,11                     ; slot * 2048
    add rax,rcx                    ; cle du slot
    xor ecx,ecx
.cmpkey:
    vmovdqu ymm0,[rbx+rcx+1408]    ; lookahead de la table courante
    vpcmpeqb ymm0,ymm0,[rax+rcx]
    vpmovmskb edx,ymm0
    cmp edx,-1
    jne .miss                      ; cle differente : reconstruire
    add rcx,32
    cmp rcx,2048
    jb .cmpkey
    lea rax,[jpgMultiCacheData]
    mov rcx,rdi
    shl rcx,13                     ; slot * 8192
    add rax,rcx
    xor ecx,ecx
.copyout:
    vmovdqu ymm0,[rax+rcx]
    vmovdqu [rsi+rcx],ymm0
    add rcx,32
    cmp rcx,8192
    jb .copyout
    call .unlock
    vzeroupper
    add rsp,24
    pop rdi
    pop rsi
    pop rbx
    ret
.miss:
    call .unlock
    mov rcx,rbx
    mov rdx,rsi
    call JpegBuildMulti43Raw       ; construction hors verrou
    call .lock
    lea rax,[jpgMultiCacheKey]
    mov rcx,rdi
    shl rcx,11
    add rax,rcx
    xor ecx,ecx
.copykey:
    vmovdqu ymm0,[rbx+rcx+1408]
    vmovdqu [rax+rcx],ymm0
    add rcx,32
    cmp rcx,2048
    jb .copykey
    lea rax,[jpgMultiCacheData]
    mov rcx,rdi
    shl rcx,13
    add rax,rcx
    xor ecx,ecx
.copyin:
    vmovdqu ymm0,[rsi+rcx]
    vmovdqu [rax+rcx],ymm0
    add rcx,32
    cmp rcx,8192
    jb .copyin
    lea rax,[jpgMultiCacheValid]
    mov byte [rax+rdi],1           ; valide en dernier, sous verrou
    call .unlock
    vzeroupper
    add rsp,24
    pop rdi
    pop rsi
    pop rbx
    ret
.lock:
    mov eax,1
    xchg [jpgMultiCacheLock],eax   ; acquisition atomique
    test eax,eax
    jz .lockdone
    pause
    jmp .lock
.lockdone:
    ret
.unlock:
    mov dword [jpgMultiCacheLock],0
    ret

; JpegBuildMulti43Raw(rcx=table AC, rdx=dest u16[4096])
; Construit la table multi 12 bits depuis le lookahead 10 bits de la
; table (mot len|symbole<<4 a +1408). Ecrase rax,rcx,rdx,r8,r9,r10.
; Preserve rbx,rsi,rdi,r11,r12-r15.
JpegBuildMulti43Raw:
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
