; ============================================================================
; jxl.inc - wrapper JPEG XL v56, 100% assembleur maison Haswell, aucune
; librairie. Inclure APRES decoders.inc (INF_*, BudgetInit/BudgetCharge),
; jxl_container.inc et jxl_modular.inc, puis jxl_vardct_native.inc
; pour activer le candidat VarDCT SDR dans cette copie.
;
; Candidat VarDCT SDR : si JXL_VARDCT_NATIVE est defini, le refus Modular
; est examine par JxlVarDctProbe. Une geometrie et un en-tete compatibles
; declenchent le chemin VarDCT borne, 48 Mio de work + reassemblage/pad.
; Les etapes diagnostiques VarDCT sont en contexte 64+stage. Les variantes
; non prises en charge ne produisent pas de vignette. Voir RAPPORT-JXL-VARDCT-NATIVE.md.
;
; ABI projet :
;   DecodeJxlNative(rcx=buf, rdx=len, r8d=thumb, r9=info128) -> eax
;   1 ok : BGRA pleine resolution srcW*srcH*4 dans INF_OUTPTR,
;          INF_SRCW/H = INF_OUTW/H, INF_SCALE=1, INF_FMT='L'
;          (thumb ignore : MakeThumb reduit, comme AVIF)
;   0 echec decodeur (placeholder raison 3, detail pose)
;   2 outCap insuffisant (INF_OUTW/H poses)
;   3 work insuffisant (INF_WORKNEED pose, strictement croissant)
;   4 variante valide hors sous-ensemble prouve (placeholder raison 7
;     via la voie 'L' dans DecodeViaDecoder, jamais de faux pixel)
;
; Chaine : JxlContainerExtract (nu FF 0A, jxlc contigu zero copie, ou
; jxlp reassemble par JxlContainerCopy en tete du work) puis
; JxlModularDecode sur le codestream nu. Sous-ensemble pixel = celui de
; jxl_modular.inc (Modular 8 bits gris/RGB + alpha, voir
; RAPPORT-JXL-MODULAR.md) : VarDCT/XYB/YCbCr/ICC, animation, preview,
; profondeur != 8 bits (16 bits inclus), orientation != 1, LZ77
; entropique, etc. = retour 4. Les refus propres retour 0 du module
; Modular (efforts 2/3 RGB/RGBA detail 13, certains multi-groupes
; detail 1) sont preserves tels quels : raison 3, detail distinct.
;
; detail = 71 | contexte<<8 :
;   contexte 1..7   code JxlContainerExtract/Copy (1 pas JXL,
;                   2 tronque, 3 conteneur invalide, 4 non supporte,
;                   5 >64 segments jxlp, 6 en-tete invalide, 7 arg)
;   contexte 8      wrapper/budget (budget depasse : octet bas 33,
;                   contexte 8 conserve par BudgetCharge)
;   contexte 16+d   detail d de JxlModularDecode (JXLM_D_* :
;                   1 header, 2 dims, 3 meta, 4 frame, 5 TOC,
;                   6 entropie, 7 ANS, 8 prefix, 9 ctxmap, 10 arbre,
;                   11 transform, 12 canal, 13 etat final, 14 palette,
;                   15 squeeze, 16 groupe, 17 work, 18 outCap,
;                   19 LZ77, 20 couleur)
; INF_DIAG0 = drapeaux conteneur JXLC_F_* (0 si extract en echec avant),
; INF_DIAG1 = code conteneur ou detail Modular selon le contexte.
;
; Work : [reassemblage jxlp aligne 16 si non contigu][work Modular].
; La struct conteneur (1152 o) et l'info Modular (128 o, ABI differente
; de l'info projet) vivent sur la pile. Estimation initiale du besoin
; Modular : 1 Mio + 68 o/pixel (rapport Modular) ; si le module demande
; plus (retour 3), INF_WORKNEED = offset + besoin module, force
; strictement superieur au workSize courant pour garantir la progression
; des relances DecodeViaDecoder (4 essais max).
; Budget : charge len/16 + 1024 avant l'extract, puis 8 unites/pixel
; avant le decode Modular (le module ne verifie pas la deadline pendant
; son execution : bornes structurelles len<=256 Mio, <=8192/axe,
; <=16 Mpx ; limite documentee dans RAPPORT-JXL-V56.md).
; Registres callee-saved preserves (aucun utilise hors pile).
; ============================================================================

section .text

; DecodeJxlNative(rcx=buf, rdx=len, r8d=thumb, r9=info128) -> eax
; Locaux : -8 buf, -16 len, -24 thumb, -32 info,
;   info Modular [rbp-192..rbp-65], struct conteneur [rbp-1344..rbp-193],
;   -1352 csPtr, -1360 csLen, -1368 modOffset, -1376 pixels,
;   -1384 workAligne, -1392 padAlign
DecodeJxlNative:
    push rbp
    mov rbp,rsp
    sub rsp,2048
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov [rbp-1400],rdi          ; preserve Win64 nonvolatile REP destination
    test r9,r9
    jz .ret0
    mov rcx,r9
    call BudgetInit
    mov rax,[rbp-32]
    mov dword [rax+INF_SRCW],0
    mov dword [rax+INF_SRCH],0
    mov dword [rax+INF_OUTW],0
    mov dword [rax+INF_OUTH],0
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],'L'
    mov qword [rax+INF_WORKNEED],0
    mov dword [rax+INF_DETAIL],71+(8<<8)
    mov dword [rax+INF_DIAG0],0
    mov dword [rax+INF_DIAG1],0
    cmp qword [rbp-8],0
    je .argfail
    ; budget parse : len/16 + 1024 (modele JP2/AVIF)
    mov rdx,[rbp-16]
    shr rdx,4
    add rdx,1024
    mov rcx,[rbp-32]
    call BudgetCharge
    test eax,eax
    jz .ret0                    ; detail 33|(8<<8) pose par BudgetCharge
    ; --- conteneur / identification (struct 1152 o sur pile)
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    lea r8,[rbp-1344]
    call JxlContainerExtract
    test eax,eax
    jnz .containerfail
    lea rax,[rbp-1344]
    mov ecx,[rax+JXLC_FLAGS]
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG0],ecx
    mov ecx,[rax+JXLC_WIDTH]
    mov [rdx+INF_SRCW],ecx
    mov [rdx+INF_OUTW],ecx
    mov ecx,[rax+JXLC_HEIGHT]
    mov [rdx+INF_SRCH],ecx
    mov [rdx+INF_OUTH],ecx
    mov rcx,[rax+JXLC_CS_LEN]
    mov [rbp-1360],rcx
    mov rcx,[rax+JXLC_CS_PTR]
    mov [rbp-1352],rcx
    ; --- bornes du sous-ensemble Modular, refus retour 4 honnete
    cmp qword [rbp-1360],268435456
    ja .unsup_header            ; codestream > 256 Mio (borne Modular)
    lea rax,[rbp-1344]
    mov eax,[rax+JXLC_WIDTH]
    test eax,eax
    jz .unsup_dims
    cmp eax,8192
    ja .unsup_dims
    lea rax,[rbp-1344]
    mov eax,[rax+JXLC_HEIGHT]
    test eax,eax
    jz .unsup_dims
    cmp eax,8192
    ja .unsup_dims
    lea rcx,[rbp-1344]
    mov eax,[rcx+JXLC_WIDTH]
    mov ecx,[rcx+JXLC_HEIGHT]
    imul rax,rcx                ; pixels (<= 8192*8192, pas de debordement)
    cmp rax,16777216
    ja .unsup_dims
    mov [rbp-1376],rax
    lea rax,[rbp-1344]
    test dword [rax+JXLC_FLAGS],JXLC_F_ANIMATED|JXLC_F_PREVIEW
    jnz .unsup_frame            ; animation/preview : jamais la 1re frame
    cmp dword [rax+JXLC_ORIENTATION],1
    jne .unsup_meta             ; orientation != 1 (pas de rotation maison)
%ifdef JXL_DC_PREVIEW_EXPERIMENT
    ; Thumbnail-enabled callers: reduced DC preview, unchanged Modular.
    ; Contiguous raw/jxlc only. Full-size caller (thumb=0) stays ordinary.
    mov rcx,[rbp-32]
    cmp qword [rbp-1352],0
    je .ordinary_decode
    cmp qword [rbp-1360],0x1000000
    ja .ordinary_decode
    mov eax,[rcx+INF_SRCW]
    mov edx,[rcx+INF_SRCH]
    cmp eax,edx
    cmovb eax,edx
    cmp eax,512
    jbe .ordinary_decode
    mov edx,[rbp-24]
    cmp edx,64
    jb .ordinary_decode
    cmp edx,256
    ja .ordinary_decode
    mov rax,[rcx+INF_WORKPTR]
    test rax,rax
    jz .ordinary_decode
    test al,15
    jnz .ordinary_decode
    cmp qword [rcx+INF_WORKSIZE],JXVH_EXT_SIZE
    jb .ordinary_decode
    ; Header probe and budget check first; no full-raster reservation.
    mov r8,rax
    mov r9d,JXVH_EXT_SIZE
    mov rcx,[rbp-1352]
    mov rdx,[rbp-1360]
    call JxlVarDctProbe
    cmp eax,1
    jne .ordinary_decode
    mov rcx,[rbp-32]
    mov rax,[rcx+INF_WORKPTR]
    cmp dword [rax+8],8
    jne .ordinary_decode
    cmp dword [rax+16],2
    jb .ordinary_decode
    cmp dword [rax+20],16
    ja .ordinary_decode
    mov eax,[rcx+INF_SRCW]
    or eax,[rcx+INF_SRCH]
    test eax,7
    jnz .ordinary_decode
    mov eax,[rcx+INF_SRCW]
    mov edx,[rcx+INF_SRCH]
    cmp eax,edx
    cmovb eax,edx
    mov edx,[rbp-24]
    shl edx,3
    cmp eax,edx
    jb .dc_grid_too_small
    ; Only once full bounded scratch is provided charge decode budget.
    cmp qword [rcx+INF_WORKSIZE],JVT_NEED
    jb .thumb_call
    mov rdx,[rbp-1376]
    shr rdx,1
    call BudgetCharge
    test eax,eax
    jz .ret0
.thumb_call:
    mov rcx,[rbp-32]
    lea rax,[rbp-1544]
    mov rdx,[rcx+INF_OUTCAP]
    mov [rax+16],rdx
    mov rdx,[rcx+INF_WORKPTR]
    mov [rax+24],rdx
    mov rdx,[rcx+INF_WORKSIZE]
    mov [rax+32],rdx
    mov edx,[rbp-24]
    mov [rax+48],edx
    mov r8,[rcx+INF_OUTPTR]
    mov rcx,[rbp-1352]
    mov rdx,[rbp-1360]
    mov r9,rax
    call JxlVarDctThumbDC
    mov rcx,[rbp-32]
    mov edx,[rbp-1544+8]
    test edx,edx
    jz .thumb_fail
    mov [rcx+INF_OUTW],edx
    mov edx,[rbp-1544+12]
    mov [rcx+INF_OUTH],edx
    cmp eax,1
    je .thumb_ok
    cmp eax,2
    je .thumb_out
    cmp eax,3
    je .thumb_work
.thumb_fail:
    mov edx,[rbp-1544+52]
    mov [rcx+INF_DIAG1],edx
    mov eax,edx
    add eax,80
    shl eax,8
    or eax,71
    mov [rcx+INF_DETAIL],eax
    mov eax,4
    jmp .ret
.thumb_work:
    mov rax,[rbp-1544+40]
    jmp .workneed
.thumb_out:
    mov dword [rcx+INF_DETAIL],71+((16+18)<<8)
    mov eax,2
    jmp .ret
.thumb_ok:
    ; Distinct diagnostic tag. Full AC is deliberately unvalidated.
    mov dword [rcx+INF_DIAG1],0x4a584c44 ; JXLD: DC-only preview
    mov dword [rcx+INF_DETAIL],71+(80<<8)
    mov dword [rcx+INF_SCALE],8
    mov edx,1048576
    call BudgetCharge
    test eax,eax
    jz .ret0
    mov eax,1
    jmp .ret
.dc_grid_too_small:
    ; Confirmed VarDCT >512 cannot use bounded full PR11 decoder.
    ; Avoid allocating the full raster solely to report this refusal.
    mov dword [rcx+INF_DETAIL],71+(79<<8)
    mov eax,4
    jmp .ret
.ordinary_decode:
%endif
    ; A validated jxlp sequence may contain just one non-empty extent.
    ; Avoid staging this extent in work memory. Multiple extents still copy.
    ; Select here, after the DC decision: quality and cache keys stay unchanged.
    cmp qword [rbp-1352],0
    jne .cs_ready85
    cmp dword [rbp-1344+JXLC_N_SEGMENTS],1
    jne .cs_ready85
    mov rcx,[rbp-8]
    add rcx,[rbp-1344+JXLC_SEGMENTS_OFF]
    mov [rbp-1352],rcx
.cs_ready85:
    ; --- outCap (avant work, modele JP2 : growpix puis growwork)
    mov rax,[rbp-1376]
    shl rax,2
    mov rcx,[rbp-32]
    cmp qword [rcx+INF_OUTPTR],0
    je .outsmall
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    ; --- budget pixel avant decode (8 unites/pixel)
    mov rdx,[rbp-1376]
    shl rdx,3
    mov rcx,[rbp-32]
    mov dword [rcx+INF_DETAIL],71+(8<<8)
    call BudgetCharge
    test eax,eax
    jz .ret0                    ; detail 33|(8<<8)
    ; --- layout work : [jxlp reassemble][Modular], base alignee 16
    mov rax,[rbp-32]
    mov rax,[rax+INF_WORKPTR]
    test rax,rax
    jz .workestimate0
    lea rcx,[rax+15]
    and rcx,-16
    mov [rbp-1384],rcx          ; work aligne
    sub rcx,rax
    mov [rbp-1392],rcx          ; pad d'alignement
    cmp qword [rbp-1352],0
    jne .contigu
    mov rax,[rbp-1360]          ; csLen a reassembler
    add rax,15
    and rax,-16
    add rax,[rbp-1392]
    mov [rbp-1368],rax          ; modOffset
    jmp .workcheck
.contigu:
    mov rax,[rbp-1392]
    mov [rbp-1368],rax
.workcheck:
    ; estimation Modular : 1 Mio + 68 o/pixel
    mov rax,[rbp-1376]
    imul rax,rax,68
    add rax,1048576
    add rax,[rbp-1368]
    mov rcx,[rbp-32]
    cmp rax,[rcx+INF_WORKSIZE]
    ja .workneed                ; rax = besoin total estime
    ; --- reassemblage jxlp si non contigu
    cmp qword [rbp-1352],0
    jne .havecs
    mov rcx,[rbp-8]
    lea rdx,[rbp-1344]
    mov r8,[rbp-1384]
    mov r9,[rbp-1360]
    call JxlContainerCopy
    test eax,eax
    jnz .containerfail
    mov rax,[rbp-1384]
    mov [rbp-1352],rax
.havecs:
    ; --- info Modular (128 o, ABI propre) zeroee sur pile
    lea rdi,[rbp-192]
    xor eax,eax
    mov ecx,16
    rep stosq
    lea rax,[rbp-192]
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_OUTCAP]
    mov [rax+16],rcx            ; outCap Modular
    mov rcx,[rbp-1384]
    add rcx,[rbp-1368]
    sub rcx,[rbp-1392]          ; workPtr + modOffset (pad deja compte)
    mov [rax+24],rcx            ; workPtr Modular (aligne 16)
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKSIZE]
    sub rcx,[rbp-1368]
    mov [rax+32],rcx            ; workSize Modular
    mov rcx,[rbp-1352]
    mov rdx,[rbp-1360]
    mov rax,[rbp-32]
    mov r8,[rax+INF_OUTPTR]
    lea r9,[rbp-192]
    call JxlModularDecode
    ; --- traduction retour/detail Modular -> projet
    lea rcx,[rbp-192]
    mov ecx,[rcx+48]            ; detail Modular JXLM_D_*
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG1],ecx
    cmp eax,1
    je .modok
    cmp eax,2
    je .modout
    cmp eax,3
    je .modwork
    cmp eax,4
%ifdef JXL_VARDCT_NATIVE
    je .tryvardct
%else
    je .modunsup
%endif
    ; retour 0 (ou inconnu) : echec decodeur, raison 3, detail distinct
    mov eax,ecx
    add eax,16
    shl eax,8
    or eax,71
    mov [rdx+INF_DETAIL],eax
    xor eax,eax
    jmp .ret
.modok:
    lea rcx,[rbp-192]
    mov eax,[rcx]               ; width Modular
    cmp eax,[rdx+INF_SRCW]
    jne .mismatch
    mov eax,[rcx+4]             ; height Modular
    cmp eax,[rdx+INF_SRCH]
    jne .mismatch
    mov eax,[rdx+INF_SRCW]
    mov [rdx+INF_OUTW],eax
    mov eax,[rdx+INF_SRCH]
    mov [rdx+INF_OUTH],eax
    mov dword [rdx+INF_DETAIL],71
    mov dword [rdx+INF_DIAG1],0
    mov eax,1
    jmp .ret
.mismatch:
    ; dimensions Modular != conteneur : jamais de faux pixel
    mov dword [rdx+INF_DETAIL],71+((16+1)<<8)
    mov dword [rdx+INF_DIAG1],1
    xor eax,eax
    jmp .ret
.modout:
    mov eax,ecx
    add eax,16
    shl eax,8
    or eax,71
    mov [rdx+INF_DETAIL],eax
    mov eax,2
    jmp .ret
.modwork:
    mov eax,ecx
    add eax,16
    shl eax,8
    or eax,71
    mov [rdx+INF_DETAIL],eax
    lea rcx,[rbp-192]
    mov rax,[rcx+40]            ; workNeeded Modular
    add rax,[rbp-1368]          ; + offset reassemblage/pad
    cmp rax,[rdx+INF_WORKSIZE]
    ja .modworkset
    mov rax,[rdx+INF_WORKSIZE]  ; progression garantie des relances
    add rax,1048576
.modworkset:
    mov [rdx+INF_WORKNEED],rax
    mov eax,3
    jmp .ret
%ifdef JXL_VARDCT_NATIVE
.tryvardct:
    ; Keep original Modular refusal unless the separate header probe identifies
    ; a supported SDR XYB VarDCT shape. No alteration to Modular decoding.
    mov [rbp-1408],ecx
    cmp dword [rdx+INF_SRCW],512
    ja .vardctoriginal
    cmp dword [rdx+INF_SRCH],512
    ja .vardctoriginal
    mov eax,[rdx+INF_SRCW]
    or eax,[rdx+INF_SRCH]
    test eax,7
    jnz .vardctoriginal
    cmp qword [rbp-1360],0x1000000
    ja .vardctoriginal
    mov rcx,[rbp-1352]
    mov rdx,[rbp-1360]
    mov r8,[rbp-192+24]
    mov r9d,32832
    call JxlVarDctProbe
    cmp eax,1
    jne .vardctoriginal
    mov rax,[rbp-192+24]
    cmp dword [rax+8],8
    jne .vardctoriginal
    cmp dword [rax+20],1
    jne .vardctoriginal
    cmp dword [rax+16],2
    jb .vardctoriginal
    cmp dword [rax+16],4
    ja .vardctoriginal
    cmp dword [rax+36],1
    ja .vardctoriginal
    mov rcx,[rbp-32]
    mov rax,JVW_NEED
    add rax,[rbp-1368]
    cmp rax,[rcx+INF_WORKSIZE]
    ja .workneed
    ; Bound the cost before entering the complete pixel path and check again
    ; on return. Only bounded images (<=512 squared) reach this branch.
    mov rdx,[rbp-1376]
    shl rdx,8
    call BudgetCharge
    test eax,eax
    jz .ret0
    mov rax,[rbp-32]
    mov rcx,[rax+INF_OUTCAP]
    mov [rbp-1464+8],rcx
    mov rcx,[rbp-192+24]
    mov [rbp-1464+16],rcx
    mov rcx,[rbp-192+32]
    mov [rbp-1464+24],rcx
    mov r8,[rax+INF_OUTPTR]
    mov rcx,[rbp-1352]
    mov rdx,[rbp-1360]
    lea r9,[rbp-1464]
    call JxlVarDctDecodeRaw
    mov rdx,[rbp-32]
    mov ecx,[rbp-1464+40]
    mov [rdx+INF_DIAG1],ecx
    cmp eax,1
    jne .vardctfail
    mov eax,[rbp-1464]
    cmp eax,[rdx+INF_SRCW]
    jne .mismatch
    mov eax,[rbp-1464+4]
    cmp eax,[rdx+INF_SRCH]
    jne .mismatch
    mov rcx,rdx
    mov edx,1048576
    call BudgetCharge
    test eax,eax
    jz .ret0
    mov rdx,[rbp-32]
    mov dword [rdx+INF_DETAIL],71
    mov dword [rdx+INF_DIAG1],0
    mov eax,1
    jmp .ret
.vardctfail:
    mov eax,ecx
    add eax,64
    shl eax,8
    or eax,71
    mov [rdx+INF_DETAIL],eax
    mov eax,4
    jmp .ret
.vardctoriginal:
    mov ecx,[rbp-1408]
    mov rdx,[rbp-32]
%endif
.modunsup:
    mov eax,ecx
    add eax,16
    shl eax,8
    or eax,71
    mov [rdx+INF_DETAIL],eax
    mov eax,4
    jmp .ret
.containerfail:
    ; eax = code conteneur 1..7 ; 4 = non supporte -> retour 4
    mov ecx,eax
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG1],ecx
    shl eax,8
    or eax,71
    mov [rdx+INF_DETAIL],eax
    cmp ecx,4
    je .ret4
    xor eax,eax
    jmp .ret
.unsup_header:
    mov ecx,1
    jmp .unsup
.unsup_dims:
    mov ecx,2
    jmp .unsup
.unsup_meta:
    mov ecx,3
    jmp .unsup
.unsup_frame:
    mov ecx,4
.unsup:
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG1],ecx
    mov eax,ecx
    add eax,16
    shl eax,8
    or eax,71
    mov [rdx+INF_DETAIL],eax
.ret4:
    mov eax,4
    jmp .ret
.outsmall:
    mov rdx,[rbp-32]
    mov dword [rdx+INF_DETAIL],71+((16+18)<<8)
    mov dword [rdx+INF_DIAG1],18
    mov eax,2
    jmp .ret
.workestimate0:
    ; workPtr nul : besoin = reassemblage eventuel + estimation Modular
    mov qword [rbp-1392],0
    cmp qword [rbp-1352],0
    jne .westcontigu
    mov rax,[rbp-1360]
    add rax,15
    and rax,-16
    mov [rbp-1368],rax
    jmp .west
.westcontigu:
    mov qword [rbp-1368],0
.west:
    mov rax,[rbp-1376]
    imul rax,rax,68
    add rax,1048576
    add rax,[rbp-1368]
.workneed:
    mov rcx,[rbp-32]
    cmp rax,[rcx+INF_WORKSIZE]
    ja .workneedset
    mov rax,[rcx+INF_WORKSIZE]
    add rax,1048576
.workneedset:
    mov [rcx+INF_WORKNEED],rax
    mov dword [rcx+INF_DETAIL],71+((16+17)<<8)
    mov dword [rcx+INF_DIAG1],17
    mov eax,3
    jmp .ret
.argfail:
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],71+(7<<8)
    mov dword [rax+INF_DIAG1],7
.ret0:
    xor eax,eax
.ret:
    mov rdi,[rbp-1400]
    leave
    ret
