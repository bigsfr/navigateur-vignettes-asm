; ============================================================================
; sai1.inc - decodeur PaintTool SAI 1 (vignette embarquee) 100% assembleur
; maison, Haswell x86-64. Aucun appel Windows, aucune librairie :
; fonction pure memoire -> BGRA.
; ABI commune : rcx=buf, rdx=len, r8d=thumbSize ignore (la vignette
; embarquee est rendue a sa taille native, le redimensionnement est
; l'affaire de l'appelant), r9=info (INF_* de decoders.inc).
; Retour 1 ok, 0 echec (detail 77|etape<<8), 2 outCap (detail 16),
; 3 workCap (detail 17, INF_WORKNEED pose), 4 non supporte
; (detail 77|etape<<8 : SAI2 "SAI-CANVAS-TYPE0", ou SAI1 sans entree
; "thumbnail" - le composite des calques n'est pas implemente).
; Budget depasse : retour 0, detail 33 (BudgetCharge, decoders.inc).
; INF_FMT='1', INF_SCALE=1. srcW/srcH = dimensions du canvas (entree
; "canvas") si lisibles, sinon celles de la vignette ; outW/outH =
; dimensions de la vignette "thumbnail" (en-tete BM32 + pixels BGRA
; tels que stockes). INF_DIAG0 = taille de l'entree thumbnail,
; INF_DIAG1 = nombre de pages du fichier.
;
; Format (reference de specification : libsai de Wunkolo, licence MIT,
; source/document.cpp, virtualfilesystem.cpp, virtualpage.cpp,
; keys.cpp ; reimplementation assembleur originale, aucun code C++
; copie - seules les constantes de cle du format sont reprises) :
; - fichier = pages de 4096 octets chiffrees, taille multiple de 4096 ;
; - toutes les 512 pages, une page "table" : 512 entrees
;   {checksum u32, nextPage u32} ; dechiffrement table : prev=indice
;   de la table, plain = rol32(prev ^ cur ^ KeySum(prev), 16),
;   prev=cur ; KeySum(p) = somme des 4 octets de p indexes dans la
;   table de cle "User" (256 u32) ;
; - page de donnees : prev=checksum (table), plain = cur - (prev ^
;   KeySum(prev)), prev=cur ; checksum de controle = (rol1 ^ plain)*
;   sur les 1024 mots, |1, doit egaler le checksum de la table ;
; - FAT racine a la page 2 : 64 entrees de 64 octets
;   {flags u32 (0=fin), name[32], pad,pad,type u8 (0x10 dossier,
;   0x80 fichier), pad, pageIndex u32, size u32, timestamp u64, ? u64} ;
;   continuation par le nextPage de la page FAT courante ;
; - entree "canvas" : u32 alignement, u32 largeur, u32 hauteur ;
; - entree "thumbnail" : u32 largeur, u32 hauteur, "BM32", puis
;   largeur*hauteur pixels BGRA, chaine de pages par nextPage.
;
; Bornes / securite : len <= 2^31-1 et multiple de 4096, toute page
; lue est dans [1,pages) et jamais une page table, checksum verifie
; sur chaque page de donnees lue, cycles de chaines (FAT, thumbnail)
; detectes par bitmap des pages visitees, vignette <= 64 Mpx et
; 12+pixels <= taille d'entree declaree, canvas 1..65536 par cote.
; Canvas illisible/corrompu : ignore (src = vignette), la vignette
; reste rendue. Budget : 1024 unites par page dechiffree + forfait.
; work : table dechiffree 4096 o @0, page de donnees 4096 o @4096,
; bitmap visitees @8192 (ceil(pages/8) octets).
; Etapes detail : 1 taille/signature, 2 FAT/entree thumbnail absente,
; 3 reserve canvas, 4 en-tete thumbnail (dims/magic/taille),
; 5 reserve, 6 chaine thumbnail (cycle/checksum/next manquant).
; ============================================================================

%define SAI1_WORKBASE 8192

; Sai1KeySum : eax=prev -> eax = somme des cles des 4 octets de prev.
; Ecrase rcx, r10, r11.
Sai1KeySum:
    lea r10,[Sai1UserKey]
    mov r11d,eax
    movzx ecx,r11b
    mov eax,[r10+rcx*4]
    mov ecx,r11d
    shr ecx,8
    and ecx,255
    add eax,[r10+rcx*4]
    mov ecx,r11d
    shr ecx,16
    and ecx,255
    add eax,[r10+rcx*4]
    mov ecx,r11d
    shr ecx,24
    add eax,[r10+rcx*4]
    ret

; Sai1MarkVisited : eax=indice page -> eax 1 marque / 0 deja visitee
; ou hors bornes. Cadre rbp de l'appelant. Ecrase rcx, rdx, rdi.
Sai1MarkVisited:
    test eax,eax
    jz .bad
    cmp rax,[rbp-40]            ; pages
    jae .bad
    mov ecx,eax
    shr eax,3
    and ecx,7
    mov rdi,[rbp-48]            ; work
    lea rdi,[rdi+SAI1_WORKBASE]
    movzx edx,byte [rdi+rax]
    bt edx,ecx
    jc .bad
    bts edx,ecx
    mov [rdi+rax],dl
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

; Sai1LoadTable : eax=indice page quelconque -> dechiffre sa page
; table (indice & ~511) dans work+0 (cache [rbp-72]).
; -> eax 1 ok / 0 hors bornes / -1 budget. Preserve rbx, r12-r15.
Sai1LoadTable:
    and eax,~511
    cmp rax,[rbp-72]
    je .cached
    cmp rax,[rbp-40]
    jae .bad
    mov [rbp-224],rax           ; tableIdx en cours
    mov rcx,[rbp-24]            ; info
    mov edx,1024
    call BudgetCharge
    test eax,eax
    jz .budget
    mov rax,[rbp-224]
    mov r8d,eax                 ; prev = indice table
    shl rax,12
    mov rsi,[rbp-8]             ; buf
    add rsi,rax                 ; src
    mov rdi,[rbp-48]            ; work+0 dest
    mov r9d,1024
.loop:
    mov edx,[rsi]               ; cur (preserve par Sai1KeySum)
    mov eax,r8d
    call Sai1KeySum
    xor eax,r8d
    xor eax,edx
    rol eax,16
    mov [rdi],eax
    mov r8d,edx                 ; prev = cur
    add rsi,4
    add rdi,4
    dec r9d
    jnz .loop
    mov rax,[rbp-224]
    mov [rbp-72],rax
.cached:
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret
.budget:
    mov eax,-1
    ret

; Sai1LoadData : eax=indice page de donnees -> dechiffre dans
; work+4096, verifie le checksum, pose [rbp-176]=nextPage.
; -> eax 1 ok / 0 invalide ou checksum / -1 budget.
; Preserve rbx, r12-r15.
Sai1LoadData:
    mov [rbp-152],rax           ; curPage
    test eax,eax
    jz .bad
    cmp rax,[rbp-40]
    jae .bad
    test eax,511
    jz .bad                     ; page table, pas de donnees
    call Sai1LoadTable
    test eax,eax
    jz .bad
    js .budget
    mov rcx,[rbp-24]
    mov edx,1024
    call BudgetCharge
    test eax,eax
    jz .budget
    mov rax,[rbp-152]
    and eax,511
    shl rax,3                   ; offset entree table
    mov rdi,[rbp-48]
    mov r8d,[rdi+rax]           ; prev = checksum declare
    mov [rbp-232],r8            ; checksum attendu
    mov eax,[rdi+rax+4]
    mov [rbp-176],rax           ; nextPage
    mov rax,[rbp-152]
    shl rax,12
    mov rsi,[rbp-8]
    add rsi,rax                 ; src
    lea rdi,[rdi+4096]          ; dest work+4096
    mov qword [rbp-216],0       ; checksum calcule
    mov r9d,1024
.loop:
    mov edx,[rsi]               ; cur
    mov eax,r8d
    call Sai1KeySum
    xor eax,r8d
    mov ecx,edx
    sub ecx,eax                 ; plain = cur - (prev ^ KeySum(prev))
    mov [rdi],ecx
    mov eax,[rbp-216]
    rol eax,1
    xor eax,ecx
    mov [rbp-216],rax
    mov r8d,edx                 ; prev = cur
    add rsi,4
    add rdi,4
    dec r9d
    jnz .loop
    mov eax,[rbp-216]
    or eax,1
    cmp rax,[rbp-232]
    jne .bad
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret
.budget:
    mov eax,-1
    ret

; Locaux DecodeSai1Native :
; -8 buf -16 len -24 info -32 thumbSize -40 pages -48 work -56 outPtr
; -64 etape -72 tableCacheIdx -80 thumbPage -88 thumbSizeEntree
; -96 canvasPage -104 canvasSizeEntree -112 canvasW -120 canvasH
; -128 thumbW -136 thumbH -144 pixBytes -152 curPage (helpers)
; -160 remaining -168 outOffset -176 nextPage -184 fatPage
; -192 skip -200 visitedBytes -208 workNeed -216 csum (helper)
; -224 tableIdx (helper) -232 csum attendu (helper)
DecodeSai1Native:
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
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r9
    mov eax,r8d
    mov [rbp-32],rax
    test r9,r9
    jz .ret0
    mov rcx,r9
    call BudgetInit
    mov rax,[rbp-24]
    mov dword [rax+INF_SRCW],0
    mov dword [rax+INF_SRCH],0
    mov dword [rax+INF_OUTW],0
    mov dword [rax+INF_OUTH],0
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],'1'
    mov qword [rax+INF_WORKNEED],0
    mov dword [rax+INF_DETAIL],77+(1<<8)
    mov qword [rax+INF_DIAG0],0
    mov qword [rax+INF_DIAG1],0
    mov qword [rbp-64],1        ; etape
    mov qword [rbp-72],-1       ; cache table vide
    mov qword [rbp-80],0
    mov qword [rbp-88],0
    mov qword [rbp-96],0
    mov qword [rbp-104],0
    mov qword [rbp-112],0
    mov qword [rbp-120],0
    cmp qword [rbp-8],0
    je .fail
    cmp qword [rbp-16],12288    ; au moins table0 + page1 + FAT page2
    jb .fail
    cmp qword [rbp-16],2147483647
    ja .fail
    test qword [rbp-16],4095
    jnz .fail                   ; taille non multiple de 4096
    ; SAI2 : signature en clair, variante non supportee (retour 4)
    mov rax,[rbp-8]
    cmp dword [rax],'SAI-'
    jne .not2
    cmp dword [rax+4],'CANV'
    jne .not2
    cmp dword [rax+8],'AS-T'
    jne .not2
    cmp dword [rax+12],'YPE0'
    je .unsupported
.not2:
    mov rax,[rbp-16]
    shr rax,12
    mov [rbp-40],rax            ; pages
    mov rcx,[rbp-24]
    mov [rcx+INF_DIAG1],rax
    lea rax,[rax+7]
    shr rax,3
    mov [rbp-200],rax           ; visitedBytes
    lea rax,[rax+SAI1_WORKBASE+63]
    and rax,-64
    mov [rbp-208],rax           ; workNeed
    mov rcx,[rbp-24]
    mov [rcx+INF_WORKNEED],rax
    mov rax,[rcx+INF_WORKPTR]
    mov [rbp-48],rax
    mov rax,[rcx+INF_OUTPTR]
    mov [rbp-56],rax
    cmp qword [rbp-48],0
    je .workcap
    mov rax,[rbp-208]
    cmp rax,[rcx+INF_WORKSIZE]
    ja .workcap
    ; budget forfait : bitmap + FAT/canvas/en-tete
    mov rdx,[rbp-200]
    lea rdx,[rdx+rdx+8192]
    mov rcx,[rbp-24]
    call BudgetCharge
    test eax,eax
    jz .budgetfail
    ; bitmap visitees a zero
    mov rdi,[rbp-48]
    lea rdi,[rdi+SAI1_WORKBASE]
    mov rcx,[rbp-200]
    xor eax,eax
    rep stosb
    ; ---- FAT racine (page 2, continuation par nextPage)
    mov qword [rbp-64],2
    mov qword [rbp-184],2
.fatloop:
    mov eax,[rbp-184]
    call Sai1MarkVisited
    test eax,eax
    jz .fail                    ; cycle FAT / page invalide
    mov eax,[rbp-184]
    call Sai1LoadData
    test eax,eax
    jz .fail
    js .budgetfail
    mov r12,[rbp-48]
    lea r12,[r12+4096]          ; entrees FAT dechiffrees
    xor r13,r13                 ; index entree
    xor r14,r14                 ; terminateur flags==0 vu
.fatentry:
    cmp r13,64
    jae .fatnext
    ; entree = r12 + r13*64
    mov rax,r13
    shl rax,6
    lea rsi,[r12+rax]
    cmp dword [rsi],0
    je .fatend
    cmp byte [rsi+38],0x80      ; type fichier seulement
    jne .fatskip
    ; "thumbnail\0" ?
    cmp dword [rsi+4],'thum'
    jne .trycanvas
    cmp dword [rsi+8],'bnai'
    jne .fatskip
    cmp byte [rsi+12],'l'
    jne .fatskip
    cmp byte [rsi+13],0
    jne .fatskip
    cmp qword [rbp-80],0
    jne .fatskip                ; premiere occurrence gagne
    mov eax,[rsi+40]
    mov [rbp-80],rax            ; thumbPage
    mov eax,[rsi+44]
    mov [rbp-88],rax            ; thumbSizeEntree
    jmp .fatskip
.trycanvas:
    cmp dword [rsi+4],'canv'
    jne .fatskip
    cmp word [rsi+8],'as'
    jne .fatskip
    cmp byte [rsi+10],0
    jne .fatskip
    cmp qword [rbp-96],0
    jne .fatskip
    mov eax,[rsi+40]
    mov [rbp-96],rax            ; canvasPage
    mov eax,[rsi+44]
    mov [rbp-104],rax           ; canvasSizeEntree
.fatskip:
    inc r13
    jmp .fatentry
.fatend:
    mov r14,1
.fatnext:
    cmp qword [rbp-80],0
    je .fatcont
    cmp qword [rbp-96],0
    jne .fatdone                ; thumbnail + canvas trouves
.fatcont:
    test r14,r14
    jnz .fatdone                ; terminateur : pas de continuation
    cmp qword [rbp-176],0
    je .fatdone
    mov rax,[rbp-176]
    mov [rbp-184],rax
    jmp .fatloop
.fatdone:
    cmp qword [rbp-80],0
    je .unsupported             ; SAI1 sans vignette : retour 4
    mov rax,[rbp-88]
    mov rcx,[rbp-24]
    mov [rcx+INF_DIAG0],rax
    ; ---- canvas (optionnel, erreurs ignorees)
    cmp qword [rbp-96],0
    je .canvasdone
    cmp qword [rbp-104],12
    jb .canvasdone
    mov eax,[rbp-96]
    call Sai1MarkVisited
    test eax,eax
    jz .canvasdone
    mov eax,[rbp-96]
    call Sai1LoadData
    test eax,eax
    jz .canvasdone
    js .budgetfail
    mov rsi,[rbp-48]
    mov eax,[rsi+4096+4]        ; canvasW
    mov [rbp-112],rax
    mov eax,[rsi+4096+8]        ; canvasH
    mov [rbp-120],rax
    cmp qword [rbp-112],1
    jb .canvasbad
    cmp qword [rbp-112],65536
    ja .canvasbad
    cmp qword [rbp-120],1
    jb .canvasbad
    cmp qword [rbp-120],65536
    ja .canvasbad
    jmp .canvasdone
.canvasbad:
    mov qword [rbp-112],0
    mov qword [rbp-120],0
.canvasdone:
    ; ---- en-tete thumbnail (premiere page)
    mov qword [rbp-64],4
    cmp qword [rbp-88],12
    jb .fail
    mov eax,[rbp-80]
    call Sai1MarkVisited
    test eax,eax
    jz .fail
    mov eax,[rbp-80]
    call Sai1LoadData
    test eax,eax
    jz .fail
    js .budgetfail
    mov rsi,[rbp-48]
    mov eax,[rsi+4096]          ; thumbW
    mov [rbp-128],rax
    mov eax,[rsi+4096+4]        ; thumbH
    mov [rbp-136],rax
    cmp dword [rsi+4096+8],'BM32'
    jne .fail
    cmp qword [rbp-128],1
    jb .fail
    cmp qword [rbp-128],16384
    ja .fail
    cmp qword [rbp-136],1
    jb .fail
    cmp qword [rbp-136],16384
    ja .fail
    mov rax,[rbp-128]
    imul rax,[rbp-136]
    cmp rax,67108864            ; 64 Mpx
    ja .fail
    shl rax,2
    mov [rbp-144],rax           ; pixBytes
    lea rax,[rax+12]
    cmp rax,[rbp-88]
    ja .fail                    ; entree trop courte pour les pixels
    ; src/out poses avant outCap (retry appelant)
    mov rcx,[rbp-24]
    mov eax,[rbp-128]
    mov [rcx+INF_OUTW],eax
    mov eax,[rbp-136]
    mov [rcx+INF_OUTH],eax
    cmp qword [rbp-112],0
    je .srcfromthumb
    mov eax,[rbp-112]
    mov [rcx+INF_SRCW],eax
    mov eax,[rbp-120]
    mov [rcx+INF_SRCH],eax
    jmp .srcdone
.srcfromthumb:
    mov eax,[rbp-128]
    mov [rcx+INF_SRCW],eax
    mov eax,[rbp-136]
    mov [rcx+INF_SRCH],eax
.srcdone:
    cmp qword [rbp-56],0
    je .outcap
    mov rax,[rbp-144]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outcap
    ; ---- pixels : chaine de pages, bitmap remise a zero
    mov qword [rbp-64],6
    mov rdi,[rbp-48]
    lea rdi,[rdi+SAI1_WORKBASE]
    mov rcx,[rbp-200]
    xor eax,eax
    rep stosb
    mov rax,[rbp-144]
    lea rax,[rax+12]
    mov [rbp-160],rax           ; remaining (en-tete + pixels)
    mov qword [rbp-168],0       ; outOffset
    mov qword [rbp-192],12      ; skip en-tete sur la 1re page
    mov rax,[rbp-80]
    mov [rbp-184],rax           ; page courante
.pixloop:
    cmp qword [rbp-160],0
    je .done
    mov eax,[rbp-184]
    call Sai1MarkVisited
    test eax,eax
    jz .fail                    ; cycle dans la chaine
    mov eax,[rbp-184]
    call Sai1LoadData
    test eax,eax
    jz .fail                    ; checksum / page invalide
    js .budgetfail
    mov rax,[rbp-160]
    cmp rax,4096
    jbe .chunkok
    mov rax,4096
.chunkok:                       ; rax = octets d'entree sur cette page
    mov rcx,rax
    sub rcx,[rbp-192]           ; octets pixels a copier
    mov rsi,[rbp-48]
    lea rsi,[rsi+4096]
    add rsi,[rbp-192]
    mov rdi,[rbp-56]
    add rdi,[rbp-168]
    add [rbp-168],rcx
    sub [rbp-160],rax
    mov qword [rbp-192],0
    rep movsb
    cmp qword [rbp-160],0
    je .done
    cmp qword [rbp-176],0
    je .fail                    ; chaine coupee avant la fin
    mov rax,[rbp-176]
    mov [rbp-184],rax
    jmp .pixloop
.done:
    mov rcx,[rbp-24]
    mov dword [rcx+INF_DETAIL],77
    mov eax,1
    jmp .out
.outcap:
    mov rcx,[rbp-24]
    mov dword [rcx+INF_DETAIL],16
    mov eax,2
    jmp .out
.workcap:
    mov rcx,[rbp-24]
    mov dword [rcx+INF_DETAIL],17
    mov rax,[rbp-208]
    mov [rcx+INF_WORKNEED],rax
    mov eax,3
    jmp .out
.unsupported:
    mov rax,[rbp-64]
    shl rax,8
    or rax,77
    mov rcx,[rbp-24]
    mov [rcx+INF_DETAIL],eax
    mov eax,4
    jmp .out
.budgetfail:
    mov eax,0                   ; detail 33 deja pose par BudgetCharge
    jmp .out
.fail:
    mov rax,[rbp-64]
    shl rax,8
    or rax,77
    mov rcx,[rbp-24]
    mov [rcx+INF_DETAIL],eax
    xor eax,eax
    jmp .out
.ret0:
    xor eax,eax
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbx
    leave
    ret

section .rdata
align 4
; Table de cle "User" du format SAI1 (constantes du format,
; reference libsai MIT de Wunkolo, source/keys.cpp).
Sai1UserKey:
    dd 0x9913D29E,0x83F58D3D,0xD0BE1526,0x86442EB7,0x7EC69BFB,0x89D75F64,0xFB51B239,0xFF097C56
    dd 0xA206EF1E,0x973D668D,0xC383770D,0x1CB4CCEB,0x36F7108B,0x40336BCD,0x84D123BD,0xAFEF5DF3
    dd 0x90326747,0xCBFFA8DD,0x25B94703,0xD7C5A4BA,0xE40A17A0,0xEADAE6F2,0x6B738250,0x76ECF24A
    dd 0x6F2746CC,0x9BF95E24,0x1ECA68C5,0xE71C5929,0x7817E56C,0x2F99C471,0x395A32B9,0x61438343
    dd 0x5E3E4F88,0x80A9332C,0x1879C69F,0x7A03D354,0x12E89720,0xF980448E,0x03643576,0x963C1D7B
    dd 0xBBED01D6,0xC512A6B1,0x51CB492B,0x44BADEC9,0xB2D54BC1,0x4E7C2893,0x1531C9A3,0x43A32CA5
    dd 0x55B25A87,0x70D9FA79,0xEF5B4AE3,0x8AE7F495,0x923A8505,0x1D92650C,0xC94A9A5C,0x27D4BB14
    dd 0x1372A9F7,0x0C19A7FE,0x64FA1A53,0xF1A2EB6D,0x9FEB910F,0x4CE10C4E,0x20825601,0x7DFC98C4
    dd 0xA046C808,0x8E90E7BE,0x601DE357,0xF360F37C,0x00CD6F77,0xCC6AB9D4,0x24CC4E78,0xAB1E0BFC
    dd 0x6A8BC585,0xFD70ABF0,0xD4A75261,0x1ABF5834,0x45DCFE17,0x5F67E136,0x948FD915,0x65AD9EF5
    dd 0x81AB20E9,0xD36EAF42,0x0F7F45C7,0x1BAE72D9,0xBE116AC6,0xDF58B4D5,0x3F0B960E,0xC2613F98
    dd 0xB065F8B0,0x6259F975,0xC49AEE84,0x29718963,0x0B6D991D,0x09CF7A37,0x692A6DF8,0x67B68B02
    dd 0x2E10DBC2,0x6C34E93C,0xA84B50A1,0xAC6FC0BB,0x5CA6184C,0x34E46183,0x42B379A9,0x79883AB6
    dd 0x08750921,0x35AF2B19,0xF7AA886A,0x49F281D3,0xA1768059,0x14568CFD,0x8B3625F6,0x3E1B2D9D
    dd 0xF60E14CE,0x1157270A,0xDB5C7EB3,0x738A0AFA,0x19C248E5,0x590CBD62,0x7B37C312,0xFC00B148
    dd 0xD808CF07,0xD6BD1C82,0xBD50F1D8,0x91DEA3B8,0xFA86B340,0xF5DF2A80,0x9A7BEA6E,0x1720B8F1
    dd 0xED94A56B,0xBF02BE28,0x0D419FA8,0x073B4DBC,0x829E3144,0x029F43E1,0x71E6D51F,0xA9381F09
    dd 0x583075E0,0xE398D789,0xF0E31106,0x75073EB5,0x5704863E,0x6EF1043B,0xBC407F33,0x8DBCFB25
    dd 0x886C8F22,0x5AF4DD7A,0x2CEACA35,0x8FC969DC,0x9DB8D6B4,0xC65EDC2F,0xE60F9316,0x0A84519A
    dd 0x3A294011,0xDCF3063F,0x41621623,0x228CB75B,0x28E9D166,0xAE631B7F,0x06D8C267,0xDA693C94
    dd 0x54A5E860,0x7C2170F4,0xF2E294CB,0x5B77A0F9,0xB91522A6,0xEC549500,0x10DD78A7,0x3823E458
    dd 0x77D3635A,0x018E3069,0xE039D055,0xD5C341BF,0x9C2400EA,0x85C0A1D1,0x66059C86,0x0416FF1A
    dd 0xE27E05C8,0xB19C4C2D,0xFE4DF58F,0xD2F0CE2A,0x32E013C0,0xEED637D7,0xE9FEC1E8,0xA4890DCA
    dd 0xF4180313,0x7291738C,0xE1B053A2,0x9801267E,0x2DA15BDB,0xADC4DA4F,0xCF95D474,0xC0265781
    dd 0x1F226CED,0xA7472952,0x3C5F0273,0xC152BA68,0xDD66F09B,0x93C7EDCF,0x4F147404,0x3193425D
    dd 0x26B5768A,0x0E683B2E,0x952FDF30,0x2A6BAE46,0xA3559270,0xB781D897,0xEB4ECB51,0xDE49394D
    dd 0x483F629C,0x2153845E,0xB40D64E2,0x47DB0ED0,0x302D8E4B,0x4BF8125F,0x2BD2B0AC,0x3DC836EC
    dd 0xC7871965,0xB64C5CDE,0x9EA8BC27,0xD1853490,0x3B42EC6F,0x63A4FD91,0xAA289D18,0x4D2B1E49
    dd 0xB8A060AD,0xB5F6C799,0x6D1F7D1C,0xBA8DAAE6,0xE51A0FC3,0xD94890E7,0x167DF6D2,0x879BCD41
    dd 0x5096AC1B,0x05ACB5DA,0x375D24EE,0x7F2EB6AA,0xA535F738,0xCAD0AD10,0xF8456E3A,0x23FD5492
    dd 0xB3745532,0x53C1A272,0x469DFCDF,0xE897BF7D,0xA6BBE2AE,0x68CE38AF,0x5D783D0B,0x524F21E4
    dd 0x4A257B31,0xCE7A07B2,0x562CE045,0x33B708A4,0x8CEE8AEF,0xC8FB71FF,0x74E52FAB,0xCDB18796
section .text
