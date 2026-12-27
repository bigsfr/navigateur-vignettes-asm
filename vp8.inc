; ============================================================================
; vp8.inc - decodeur WebP lossy (VP8 keyframe intra) complet, 100% asm maison
; NASM x86-64 Haswell, aucun appel Windows, aucune librairie.
; Code original d'apres RFC 6386 (VP8 Data Format and Decoding Guide).
; Interface interne :
;   DecodeVp8Native(rcx=chunk VP8, rdx=len, r8=info, r9=chunk ALPH ou 0,
;                   [rsp+8 avant call]=longueur ALPH)
;   info comme DecodeWebpNative (webp.inc). Retour 1 ok / 0 refus /
;   2 outCap / 3 workSize (workNeeded pose).
;   detail sous-codes : 34 en-tete VP8 invalide, 35 alpha illisible
;   (alpha opaque de repli, image quand meme livree si rc=1 avec
;   detail 35 dans info+64 octet bas - voir webp.inc).
; Couvert : bool decoder, segmentation, quantificateurs par segment,
;   modes intra 16x16/4x4 (10 modes), chroma 8x8, coefficients
;   DCT/WHT + probabilites contextuelles + mises a jour, partitions
;   token 1/2/4/8, loop filter normal + simple, YUV420 -> BGRA
;   (chroma bilineaire 9/3/3/1, BT.601 limite fixe), alpha ALPH
;   brut ou VP8L + filtres horizontal/vertical/gradient.
; Budget dur v32 respecte (WlBudgetCharge par rangee de macroblocs).
; ============================================================================
%ifndef VP8_INC_INCLUDED
%define VP8_INC_INCLUDED

section .data
%include "vp8_table_bmode.inc"
%include "vp8_table_default.inc"
%include "vp8_table_update.inc"
vp8_dc_q dw 4,5,6,7,8,9,10,10,11,12,13,14,15,16,17,17,18,19,20,20,21,21,22,22,23,23,24,25,25,26,27,28,29,30,31,32,33,34,35,36,37,37,38,39,40,41,42,43,44,45,46,46,47,48,49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,64,65,66,67,68,69,70,71,72,73,74,75,76,76,77,78,79,80,81,82,83,84,85,86,87,88,89,91,93,95,96,98,100,101,102,104,106,108,110,112,114,116,118,122,124,126,128,130,132,134,136,138,140,143,145,148,151,154,157
vp8_ac_q dw 4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,60,62,64,66,68,70,72,74,76,78,80,82,84,86,88,90,92,94,96,98,100,102,104,106,108,110,112,114,116,119,122,125,128,131,134,137,140,143,146,149,152,155,158,161,164,167,170,173,177,181,185,189,193,197,201,205,209,213,217,221,225,229,234,239,245,249,254,259,264,269,274,279,284
vp8_bands db 0,1,2,3,6,4,5,6,6,6,6,6,6,6,6,7
vp8_zig db 0,1,4,8,5,2,3,6,9,12,13,10,7,11,14,15
vp8_cat_base db 5,7,11,19,35,67
vp8_cat_probs db 159,0,0,0,0,0,0,0,0,0,0,0
              db 165,145,0,0,0,0,0,0,0,0,0,0
              db 173,148,140,0,0,0,0,0,0,0,0,0
              db 176,155,140,135,0,0,0,0,0,0,0,0
              db 180,157,141,134,130,0,0,0,0,0,0,0
              db 254,254,243,230,196,177,153,140,133,130,129,0
vp8_coeff_tree db -11,2,0,4,-1,6,8,12,-2,10,-3,-4,14,16,-5,-6,18,20,-7,-8,-9,-10
vp8_ymode_tree db -4,2,4,6,0,-1,-2,-3
vp8_ymode_probs db 145,156,163,128
vp8_uv_tree db 0,2,-1,4,-2,-3
vp8_uv_probs db 142,114,183
vp8_bmode_tree db 0,2,-1,4,-2,6,8,12,-3,10,-5,-6,-4,14,-7,16,-8,-9
vp8_seg_tree db 2,4,0,-1,-2,-3
vp8_bmode_map db 0,2,3,1
align 32
vp86_center   db 2,3,2,3,4,5,4,5,6,7,6,7,8,9,8,9
vp86_neighbor db 0,1,4,5,2,3,6,7,4,5,8,9,6,7,10,11
vp86_round8w  times 8 dw 8
vp86_128w     times 8 dw 128
vp86_y        times 8 dd 19077
vp86_ybias    times 8 dd 8192-16*19077
vp86_bu       times 8 dd 33050
vp86_rv       times 8 dd 26149
vp86_gu       times 8 dd -6419
vp86_gv       times 8 dd -13320
section .text

; ----------------------------------------------------------------------------
; Bool decoder : struct 40 octets {+0 ptr,+8 end,+16 value,+20 range,+24 bc}
; Helpers : preservent rbx,rbp,r12-r15,rdi,rsi ; detruisent rax,rcx,rdx,r8-r11
; (sauf ceux qui sauvent explicitement).
Vp8BoolInit:                    ; rcx=dec rdx=ptr r8=end
    mov [rcx],rdx
    mov [rcx+8],r8
    mov dword [rcx+20],255
    mov dword [rcx+24],0
    xor eax,eax
    cmp rdx,r8
    jae .b1
    movzx eax,byte [rdx]
    shl eax,8
    inc rdx
    mov [rcx],rdx
.b1:
    cmp rdx,r8
    jae .done
    movzx edx,byte [rdx]
    or eax,edx
    inc qword [rcx]
.done:
    mov [rcx+16],eax
    ret

Vp8BoolRead:                    ; rcx=dec edx=prob -> eax bit
    mov r8d,[rcx+20]            ; range
    lea eax,[r8-1]
    imul eax,edx
    shr eax,8
    inc eax                     ; split
    mov r9d,[rcx+16]            ; value
    mov r10d,eax
    shl r10d,8                  ; split<<8
    cmp r9d,r10d
    jae .one
    mov [rcx+20],eax            ; range=split
    xor r11d,r11d
    jmp .renorm
.one:
    sub r8d,eax
    mov [rcx+20],r8d
    sub r9d,r10d
    mov [rcx+16],r9d
    mov r11d,1
.renorm:
    cmp dword [rcx+20],128
    jae .done
    mov eax,[rcx+16]
    add eax,eax
    mov [rcx+16],eax
    shl dword [rcx+20],1
    inc dword [rcx+24]
    cmp dword [rcx+24],8
    jb .renorm
    mov dword [rcx+24],0
    mov rax,[rcx]
    cmp rax,[rcx+8]
    jae .renorm                 ; hors flux : zeros
    movzx eax,byte [rax]
    inc qword [rcx]
    or [rcx+16],eax
    jmp .renorm
.done:
    mov eax,r11d
    ret

Vp8Lit:                         ; rcx=dec edx=n -> eax
    push r12
    push r13
    push r14
    mov r12,rcx
    mov r13d,edx
    xor r14d,r14d
.loop:
    test r13d,r13d
    jz .done
    mov rcx,r12
    mov edx,128
    call Vp8BoolRead
    lea r14d,[r14+r14]
    or r14d,eax
    dec r13d
    jmp .loop
.done:
    mov eax,r14d
    pop r14
    pop r13
    pop r12
    ret

Vp8Signed:                      ; rcx=dec edx=n -> eax signe (magnitude puis signe)
    push r12
    push r13
    mov r12,rcx
    call Vp8Lit
    mov r13d,eax
    mov rcx,r12
    mov edx,128
    call Vp8BoolRead
    test eax,eax
    mov eax,r13d
    jz .done
    neg eax
.done:
    pop r13
    pop r12
    ret

Vp8Tree:                        ; rcx=dec rdx=tree r8=probs -> eax
    push r12
    push r13
    push r14
    push r15
    mov r12,rcx
    mov r13,rdx
    mov r14,r8
    xor r15d,r15d               ; node
.loop:
    mov eax,r15d
    shr eax,1
    movzx edx,byte [r14+rax]
    mov rcx,r12
    call Vp8BoolRead
    lea rax,[r15+rax]
    movsx r15d,byte [r13+rax]
    test r15d,r15d
    jg .loop
    mov eax,r15d
    neg eax
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; Vp8Clamp255(eax) -> eax ; detruit seulement eax
Vp8Clamp255:
    test eax,eax
    jns .hi
    xor eax,eax
    ret
.hi:
    cmp eax,255
    jbe .ok
    mov eax,255
.ok:
    ret

; ----------------------------------------------------------------------------
; Cadre DecodeVp8Native : rbx=rbp. Offsets (qwords sauf mention) :
;  -8 buf -16 len -24 info -32 alph -40 alphlen -48 W -56 H -64 mbW
;  -72 mbH -80 pw -88 ph -96 firstSize -104 nparts -112 filterType
;  -120 lfLevel -128 sharpness -136 segEnabled -144 segUpdateMap
;  -152 segFeatureMode -160 baseQ -168 ydcD -176 y2dcD -184 y2acD
;  -192 uvdcD -200 uvacD -208 mbNoSkip -216 probSkip -224 lfDeltaEn
;  -232 segQuant[4]d -248 segLf[4]d -264 segProbs[3]d -276 refLf[4]d
;  -292 modeLf[4]d -308 workPtr -316 workCap -324 probsPtr
;  -332 mbInfoPtr -340 aboveCtxPtr -348 aboveBmodePtr -356 Y -364 U
;  -372 V -380 alphaScratch -388 workNeeded -396 mx -404 my -412 mb
;  -420 td -428 coeffs[16]w -460 dq[16]w -492 residue[16]w
;  -524 y2vals[16]w -556 detail -564..-588 tmp -596 firstDec(40)
;  -640 tokenDecs[8](320) -968 leftCtx[9] -977 leftBmode[4]
;  -981 yNz[16] -997 chromaNz[4] -1004 dequant[6]d -1028 Abuf[16]
;  -1044 Lbuf[16] -1060 Pval -1068 Bbuf[16] -1084 Ebuf[9] -1096 pts[8]
;  -1104 interior -1112 limit -1120 hevThr -1128 isMb -1136 vertical
;  -1144 lfPlane -1152 lfPw -1160 lfX -1168 lfY -1176 caP1 -1184 caP0
;  -1192 caQ0 -1200 caQ1 -1208 caOuter -1216 caA -1224 caNewP0
;  -1232 caNewQ0 -1240 info2[128] -1376 regs sauves
; ----------------------------------------------------------------------------

; Vp8DecodeBlock : entrees cadre -564 plane, -572 first, -580 ctx ;
; td = [rbx-428], coeffs -> [rbx-460..], retour eax = nz (0/1).
; Preserve rbx,rbp,r12-r15,rdi,rsi.
Vp8DecodeBlock:
    push r12
    push r13
    push r14
    push r15
    push rdi
    push rsi
    ; coeffs = 0
    lea rdi,[rbx-460]
    xor eax,eax
    mov ecx,4
    rep stosq
    mov r12,[rbx-580]           ; i = first
    mov r13,[rbx-588]           ; ctx3
    xor r14d,r14d               ; prevZero
    xor r15d,r15d               ; nz
.loop:
    cmp r12,16
    jae .done
    lea rax,[vp8_bands]
    movzx eax,byte [rax+r12]    ; band
    mov rcx,[rbx-572]           ; plane
    shl rcx,3
    add rcx,rax
    lea rcx,[rcx+rcx*2]         ; *3
    add rcx,r13
    imul rcx,11
    add rcx,[rbx-332]           ; probs base
    mov rsi,rcx                 ; probs ptr
    ; tree walk, node = prevZero ? 2 : 0
    xor edi,edi
    test r14d,r14d
    jz .node
    mov edi,2
.node:
    mov eax,edi
    shr eax,1
    movzx edx,byte [rsi+rax]
    mov rcx,[rbx-428]
    call Vp8BoolRead
    lea rax,[rdi+rax]
    lea rcx,[vp8_coeff_tree]
    movsx edi,byte [rcx+rax]
    test edi,edi
    jg .node
    neg edi                     ; token
    cmp edi,11
    je .done                    ; EOB
    test edi,edi
    jz .zero
    mov r15d,1
    cmp edi,4
    jbe .small
    ; categorie edi-5
    lea rax,[vp8_cat_base]
    movzx r8d,byte [rax+rdi-5]
    lea rax,[vp8_cat_probs]
    lea r9,[rdi-5]
    imul r9,12
    add rax,r9                  ; probs extra
    xor r10d,r10d               ; v extra
    xor r11d,r11d               ; index prob
.extra:
    movzx edx,byte [rax+r11]
    test edx,edx
    jz .extradone
    push rax
    push r8
    push r10
    push r11
    mov rcx,[rbx-428]
    call Vp8BoolRead
    pop r11
    pop r10
    pop r8
    lea r10d,[r10+r10]
    or r10d,eax
    pop rax
    inc r11d
    jmp .extra
.extradone:
    lea edi,[r8+r10]            ; abs value
    jmp .sign
.small:
    ; edi = valeur
.sign:
    push rdi
    mov rcx,[rbx-428]
    mov edx,128
    call Vp8BoolRead
    pop rdi
    test eax,eax
    jz .store
    neg edi
.store:
    lea rax,[vp8_zig]
    movzx eax,byte [rax+r12]
    mov [rbx-460+rax*2],di
    mov eax,edi
    test eax,eax
    jns .absok
    neg eax
.absok:
    cmp eax,1
    je .ctx1
    mov r13d,2
    jmp .next
.ctx1:
    mov r13d,1
    jmp .next
.zero:
    xor r13d,r13d
.next:
    ; prevZero = (valeur == 0)
    xor r14d,r14d
    test edi,edi
    jnz .nzflag
    mov r14d,1
.nzflag:
    inc r12
    jmp .loop
.done:
    mov eax,r15d
    pop rsi
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; Vp8Idct : dq[16]w [rbx-492] -> residue[16]w [rbx-524]. Preserve r12-r15.
; tmp dans y2vals [rbx-556] (libre pendant IDCT sauf Y2 deja consomme :
; attention, y2vals sert de DC par bloc, donc tmp ailleurs : coeffs
; [rbx-460] libre apres dequant). tmp = coeffs.
Vp8Idct:
    push r12
    push r13
    xor r12d,r12d               ; i colonne
.col:
    lea rax,[rbx-492]
    movsx r8d,word [rax+r12*2]          ; ip0
    movsx r9d,word [rax+8+r12*2]        ; ip1 (ligne1)
    movsx r10d,word [rax+16+r12*2]      ; ip2
    movsx r11d,word [rax+24+r12*2]      ; ip3
    ; a1=ip0+ip2 b1=ip0-ip2
    lea eax,[r8+r10]
    mov r13d,eax                        ; a1
    mov eax,r8d
    sub eax,r10d
    push rax                            ; b1
    ; c1 = (ip1*35468>>16) - (ip3 + (ip3*20091>>16))
    mov eax,r9d
    imul eax,35468
    sar eax,16
    mov ecx,r11d
    imul ecx,20091
    sar ecx,16
    add ecx,r11d
    sub eax,ecx
    push rax                            ; c1
    ; d1 = ip1+(ip1*20091>>16) + (ip3*35468>>16)
    mov eax,r9d
    imul eax,20091
    sar eax,16
    add eax,r9d
    mov ecx,r11d
    imul ecx,35468
    sar ecx,16
    add eax,ecx                         ; d1
    lea rcx,[rbx-460]
    lea edx,[r13+rax]
    mov [rcx+r12*2],dx                  ; tmp[0][i]=a1+d1
    mov edx,r13d
    sub edx,eax
    mov [rcx+24+r12*2],dx               ; tmp[3][i]=a1-d1
    pop rcx                             ; c1
    pop rax                             ; b1
    lea rdx,[rbx-460]
    lea r8d,[rax+rcx]
    mov [rdx+8+r12*2],r8w               ; tmp[1][i]=b1+c1
    sub eax,ecx
    mov [rdx+16+r12*2],ax               ; tmp[2][i]=b1-c1
    inc r12d
    cmp r12d,4
    jb .col
    xor r12d,r12d               ; i ligne
.row:
    lea rax,[rbx-460]
    lea rax,[rax+r12*8]
    movsx r8d,word [rax]
    movsx r9d,word [rax+2]
    movsx r10d,word [rax+4]
    movsx r11d,word [rax+6]
    lea eax,[r8+r10]
    mov r13d,eax
    mov eax,r8d
    sub eax,r10d
    push rax
    mov eax,r9d
    imul eax,35468
    sar eax,16
    mov ecx,r11d
    imul ecx,20091
    sar ecx,16
    add ecx,r11d
    sub eax,ecx
    push rax
    mov eax,r9d
    imul eax,20091
    sar eax,16
    add eax,r9d
    mov ecx,r11d
    imul ecx,35468
    sar ecx,16
    add eax,ecx                         ; d1
    lea rcx,[rbx-524]
    lea rcx,[rcx+r12*8]
    lea edx,[r13+rax+4]
    sar edx,3
    mov [rcx],dx
    mov edx,r13d
    sub edx,eax
    add edx,4
    sar edx,3
    mov [rcx+6],dx
    pop rcx
    pop rax
    lea rdx,[rbx-524]
    lea rdx,[rdx+r12*8]
    lea r8d,[rax+rcx+4]
    sar r8d,3
    mov [rdx+2],r8w
    sub eax,ecx
    add eax,4
    sar eax,3
    mov [rdx+4],ax
    inc r12d
    cmp r12d,4
    jb .row
    pop r13
    pop r12
    ret

; Vp8Iwht : dq[16]w -> y2vals[16]w. tmp = coeffs.
Vp8Iwht:
    push r12
    xor r12d,r12d
.col:
    lea rax,[rbx-492]
    movsx r8d,word [rax+r12*2]
    movsx r9d,word [rax+8+r12*2]
    movsx r10d,word [rax+16+r12*2]
    movsx r11d,word [rax+24+r12*2]
    lea eax,[r8+r11]            ; a1
    lea ecx,[r9+r10]            ; b1
    mov edx,r9d
    sub edx,r10d                ; c1
    mov r8d,r8d
    sub r8d,r11d                ; d1 (r8 ecrase ip0, ok)
    lea r9,[rbx-460]
    lea r10d,[rax+rcx]
    mov [r9+r12*2],r10w
    lea r10d,[rdx+r8]
    mov [r9+8+r12*2],r10w
    sub eax,ecx
    mov [r9+16+r12*2],ax
    sub r8d,edx
    mov [r9+24+r12*2],r8w
    inc r12d
    cmp r12d,4
    jb .col
    xor r12d,r12d
.row:
    lea rax,[rbx-460]
    lea rax,[rax+r12*8]
    movsx r8d,word [rax]
    movsx r9d,word [rax+2]
    movsx r10d,word [rax+4]
    movsx r11d,word [rax+6]
    lea eax,[r8+r11]
    lea ecx,[r9+r10]
    mov edx,r9d
    sub edx,r10d
    sub r8d,r11d
    lea r9,[rbx-556]
    lea r9,[r9+r12*8]
    lea r10d,[rax+rcx+3]
    sar r10d,3
    mov [r9],r10w
    lea r10d,[rdx+r8+3]
    sar r10d,3
    mov [r9+2],r10w
    sub eax,ecx
    add eax,3
    sar eax,3
    mov [r9+4],ax
    sub r8d,edx
    add r8d,3
    sar r8d,3
    mov [r9+6],r8w
    inc r12d
    cmp r12d,4
    jb .row
    pop r12
    ret

; Vp8PredictPlane : entrees cadre -564 plane, -572 pw, -580 x, -588 y,
; tmp2 supplementaire : -556 size, -1060 mode (reutilise Pval apres).
; Utilise Abuf/Lbuf. Preserve r12-r15,rdi,rsi.
Vp8PredictPlane:
    push r12
    push r13
    push r14
    push r15
    push rdi
    push rsi
    mov r12,[rbx-572]           ; plane
    mov r13,[rbx-580]           ; pw
    mov r14,[rbx-588]           ; x
    mov r15,[rbx-596]           ; y
    ; Abuf
    xor ecx,ecx
.aloop:
    cmp rcx,[rbx-564]
    jae .adone
    test r15,r15
    jz .a127
    mov rax,r15
    dec rax
    imul rax,r13
    add rax,r14
    add rax,rcx
    movzx eax,byte [r12+rax]
    jmp .astore
.a127:
    mov eax,127
.astore:
    lea rdx,[rbx-1029]
    mov [rdx+rcx],al
    inc rcx
    jmp .aloop
.adone:
    xor ecx,ecx
.lloop:
    cmp rcx,[rbx-564]
    jae .ldone
    test r14,r14
    jz .l129
    mov rax,r15
    add rax,rcx
    imul rax,r13
    add rax,r14
    dec rax
    movzx eax,byte [r12+rax]
    jmp .lstore
.l129:
    mov eax,129
.lstore:
    lea rdx,[rbx-1045]
    mov [rdx+rcx],al
    inc rcx
    jmp .lloop
.ldone:
    ; P
    test r15,r15
    jz .p127
    test r14,r14
    jz .p129
    mov rax,r15
    dec rax
    imul rax,r13
    add rax,r14
    dec rax
    movzx eax,byte [r12+rax]
    jmp .pstore
.p127:
    mov eax,127
    jmp .pstore
.p129:
    mov eax,129
.pstore:
    mov [rbx-1053],rax
    mov rax,[rbx-572+0]         ; (plane, deja r12)
    ; mode passe en -1240 (info2 libre pendant prediction)
    mov rax,[rbx-1358]
    cmp rax,0
    je .dc
    cmp rax,1
    je .vert
    cmp rax,2
    je .horiz
    ; TM
    xor r8d,r8d                 ; r
.tmrow:
    cmp r8,[rbx-564]
    jae .done
    xor r9d,r9d
.tmcol:
    cmp r9,[rbx-564]
    jae .tmnext
    lea rax,[rbx-1045]
    movzx eax,byte [rax+r8]
    lea rcx,[rbx-1029]
    movzx ecx,byte [rcx+r9]
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    mov rcx,r15
    add rcx,r8
    imul rcx,r13
    add rcx,r14
    add rcx,r9
    mov [r12+rcx],al
    inc r9
    jmp .tmcol
.tmnext:
    inc r8
    jmp .tmrow
.dc:
    test r14,r14
    jnz .dcx
    test r15,r15
    jnz .dconlyl
    mov eax,128
    jmp .dcfill
.dcx:
    test r15,r15
    jz .dconlyl
    ; moyenne A+L
    xor eax,eax
    xor ecx,ecx
.dcsum:
    cmp rcx,[rbx-564]
    jae .dcsumdone
    lea rdx,[rbx-1029]
    movzx edx,byte [rdx+rcx]
    add eax,edx
    lea rdx,[rbx-1045]
    movzx edx,byte [rdx+rcx]
    add eax,edx
    inc rcx
    jmp .dcsum
.dcsumdone:
    cmp qword [rbx-564],16
    je .dc16
    add eax,8
    shr eax,4
    jmp .dcfill
.dc16:
    add eax,16
    shr eax,5
    jmp .dcfill
.dconlyl:
    ; y==0,x>0 : moyenne L ; x==0,y>0 : moyenne A (choisi par test)
    lea rsi,[rbx-1045]
    test r15,r15
    jz .dconlysum
    lea rsi,[rbx-1029]
.dconlysum:
    xor eax,eax
    xor ecx,ecx
.dcol:
    cmp rcx,[rbx-564]
    jae .dcoldone
    movzx edx,byte [rsi+rcx]
    add eax,edx
    inc rcx
    jmp .dcol
.dcoldone:
    cmp qword [rbx-564],16
    je .dcol16
    add eax,4
    shr eax,3
    jmp .dcfill
.dcol16:
    add eax,8
    shr eax,4
.dcfill:
    xor r8d,r8d
.dcrow:
    cmp r8,[rbx-564]
    jae .done
    xor r9d,r9d
.dccol:
    cmp r9,[rbx-564]
    jae .dcnext
    mov rcx,r15
    add rcx,r8
    imul rcx,r13
    add rcx,r14
    add rcx,r9
    mov [r12+rcx],al
    inc r9
    jmp .dccol
.dcnext:
    inc r8
    jmp .dcrow
.vert:
    xor r8d,r8d
.vrow:
    cmp r8,[rbx-564]
    jae .done
    xor r9d,r9d
.vcol:
    cmp r9,[rbx-564]
    jae .vnext
    lea rax,[rbx-1029]
    movzx eax,byte [rax+r9]
    mov rcx,r15
    add rcx,r8
    imul rcx,r13
    add rcx,r14
    add rcx,r9
    mov [r12+rcx],al
    inc r9
    jmp .vcol
.vnext:
    inc r8
    jmp .vrow
.horiz:
    xor r8d,r8d
.hrow:
    cmp r8,[rbx-564]
    jae .done
    lea rax,[rbx-1045]
    movzx eax,byte [rax+r8]
    xor r9d,r9d
.hcol:
    cmp r9,[rbx-564]
    jae .hnext
    mov rcx,r15
    add rcx,r8
    imul rcx,r13
    add rcx,r14
    add rcx,r9
    mov [r12+rcx],al
    inc r9
    jmp .hcol
.hnext:
    inc r8
    jmp .hrow
.done:
    pop rsi
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; Vp8Avg3 : eax=x edx=y ecx=z -> eax (x+2y+z+2)>>2
Vp8Avg3:
    lea eax,[rax+rdx*2]
    add eax,r8d
    add eax,2
    shr eax,2
    ret
; Vp8Avg2 : eax=x edx=y -> eax
Vp8Avg2:
    add eax,edx
    inc eax
    shr eax,1
    ret

; Vp8PredictSub : entrees -564 j, -572 mode, -580 useResidue(0/1)
; mx=[rbx-404] my=[rbx-412]. Abuf[0..7]=A8, Lbuf[0..3]=L, P=-1060,
; Bbuf sortie puis ecrit dans Y (+ residue si demande).
%macro V85_ADD_CLIP4 1
    vpmovzxbw ymm0,xmm0
    ; saturating word add is equivalent before final [0,255] clamp, even at 32767+255.
    vpaddsw ymm0,ymm0,[%1-524]
    vextracti128 xmm1,ymm0,1
    vpackuswb xmm0,xmm0,xmm1
    vzeroupper
%endmacro
%macro V85_STORE4 0
    lea rax,[r10+r11*2]
    vmovd [r10],xmm0
    vpextrd [r10+r11],xmm0,1
    vpextrd [rax],xmm0,2
    vpextrd [rax+r11],xmm0,3
%endmacro
Vp8PredictSub:
    push r12
    push r13
    push r14
    push r15
    push rdi
    push rsi
    mov rax,[rbx-572]
    mov r12,rax
    shr r12,2                   ; r
    mov r13,rax
    and r13,3                   ; c
    mov r14,[rbx-404]
    shl r14,4
    lea r14,[r14+r13*4]         ; x
    mov r15,[rbx-412]
    shl r15,4
    lea r15,[r15+r12*4]         ; y
    ; A8[0..3]
    xor ecx,ecx
.a1:
    cmp ecx,4
    jae .a1done
    test r15,r15
    jz .a127
    mov rax,r15
    dec rax
    imul rax,[rbx-80]
    add rax,r14
    add rax,rcx
    mov rdx,[rbx-364]
    movzx eax,byte [rdx+rax]
    jmp .as1
.a127:
    mov eax,127
.as1:
    lea rdx,[rbx-1029]
    mov [rdx+rcx],al
    inc ecx
    jmp .a1
.a1done:
    ; A8[4..7]
    xor ecx,ecx
.a2:
    cmp ecx,4
    jae .a2done
    cmp r13,3
    je .aright
    test r15,r15
    jz .a2127
    mov rax,r15
    dec rax
    imul rax,[rbx-80]
    add rax,r14
    lea rax,[rax+rcx+4]
    mov rdx,[rbx-364]
    movzx eax,byte [rdx+rax]
    jmp .as2
.aright:
    cmp qword [rbx-412],0
    je .a2127
    mov rax,[rbx-404]
    shl rax,4
    lea rax,[rax+rcx+16]        ; xx
    mov rdx,[rbx-80]
    dec rdx                     ; pw-1
    cmp rax,rdx
    cmova rax,rdx
    mov rdx,[rbx-412]
    shl rdx,4
    dec rdx                     ; my*16-1
    imul rdx,[rbx-80]
    add rax,rdx
    mov rdx,[rbx-364]
    movzx eax,byte [rdx+rax]
    jmp .as2
.a2127:
    mov eax,127
.as2:
    lea rdx,[rbx-1029]
    mov [rdx+rcx+4],al
    inc ecx
    jmp .a2
.a2done:
    ; L + P
    xor ecx,ecx
.ll:
    cmp ecx,4
    jae .ldone
    test r14,r14
    jz .l129
    mov rax,r15
    add rax,rcx
    imul rax,[rbx-80]
    add rax,r14
    dec rax
    mov rdx,[rbx-364]
    movzx eax,byte [rdx+rax]
    jmp .ls
.l129:
    mov eax,129
.ls:
    lea rdx,[rbx-1045]
    mov [rdx+rcx],al
    inc ecx
    jmp .ll
.ldone:
    test r15,r15
    jz .p127
    test r14,r14
    jz .p129
    mov rax,r15
    dec rax
    imul rax,[rbx-80]
    add rax,r14
    dec rax
    mov rdx,[rbx-364]
    movzx eax,byte [rdx+rax]
    jmp .ps
.p127:
    mov eax,127
    jmp .ps
.p129:
    mov eax,129
.ps:
    mov [rbx-1053],rax
    ; Ebuf = L3 L2 L1 L0 P A0 A1 A2 A3
    lea rdi,[rbx-1078]
    lea rsi,[rbx-1045]
    movzx eax,byte [rsi+3]
    mov [rdi],al
    movzx eax,byte [rsi+2]
    mov [rdi+1],al
    movzx eax,byte [rsi+1]
    mov [rdi+2],al
    movzx eax,byte [rsi]
    mov [rdi+3],al
    mov rax,[rbx-1053]
    mov [rdi+4],al
    lea rsi,[rbx-1029]
    mov eax,[rsi]
    mov [rdi+5],eax
    ; dispatch mode
    mov rax,[rbx-580]
    cmp rax,0
    je .m_dc
    cmp rax,1
    je .m_tm
    cmp rax,2
    je .m_ve
    cmp rax,3
    je .m_he
    cmp rax,4
    je .m_ld
    cmp rax,5
    je .m_rd
    cmp rax,6
    je .m_vr
    cmp rax,7
    je .m_vl
    cmp rax,8
    je .m_hd
    jmp .m_hu
; macros acces prediction 4x4 (eax resultat, detruisent rcx)
%macro V8A 1
    %if %1 = -1
        mov rax,[rbx-1053]
    %else
        lea rcx,[rbx-1029]
        movzx eax,byte [rcx+%1]
    %endif
%endmacro
%macro V8E 1
    lea rcx,[rbx-1078]
    movzx eax,byte [rcx+%1]
%endmacro
%macro V8L 1
    lea rcx,[rbx-1045]
    movzx eax,byte [rcx+%1]
%endmacro
%macro V8B 2
    lea rcx,[rbx-1069]
    mov [rcx+%1*4+%2],al
%endmacro
; avg3p sur A(i) : avg3(A[i-1],A[i],A[i+1]) ; i 0..6 (A[7] existe)
%macro V8AVG3A 1
    V8A %1+1
    mov r8d,eax
    V8A %1
    mov edx,eax
    V8A %1-1
    call Vp8Avg3
%endmacro
%macro V8AVG2A 1
    V8A %1+1
    mov edx,eax
    V8A %1
    call Vp8Avg2
%endmacro
%macro V8AVG3E 1
    V8E %1+1
    mov r8d,eax
    V8E %1
    mov edx,eax
    V8E %1-1
    call Vp8Avg3
%endmacro
%macro V8AVG2E 1
    V8E %1+1
    mov edx,eax
    V8E %1
    call Vp8Avg2
%endmacro
.m_dc:
    xor eax,eax
    lea rcx,[rbx-1029]
    movzx edx,byte [rcx+0]
    add eax,edx
    lea rcx,[rbx-1045]
    movzx edx,byte [rcx+0]
    add eax,edx
    lea rcx,[rbx-1029]
    movzx edx,byte [rcx+1]
    add eax,edx
    lea rcx,[rbx-1045]
    movzx edx,byte [rcx+1]
    add eax,edx
    lea rcx,[rbx-1029]
    movzx edx,byte [rcx+2]
    add eax,edx
    lea rcx,[rbx-1045]
    movzx edx,byte [rcx+2]
    add eax,edx
    lea rcx,[rbx-1029]
    movzx edx,byte [rcx+3]
    add eax,edx
    lea rcx,[rbx-1045]
    movzx edx,byte [rcx+3]
    add eax,edx
    add eax,4
    shr eax,3
    V8B 0,0
    V8B 0,1
    V8B 0,2
    V8B 0,3
    V8B 1,0
    V8B 1,1
    V8B 1,2
    V8B 1,3
    V8B 2,0
    V8B 2,1
    V8B 2,2
    V8B 2,3
    V8B 3,0
    V8B 3,1
    V8B 3,2
    V8B 3,3
    jmp .write
.m_tm:
    V8L 0
    push rax
    V8A 0
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 0,0
    V8L 0
    push rax
    V8A 1
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 0,1
    V8L 0
    push rax
    V8A 2
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 0,2
    V8L 0
    push rax
    V8A 3
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 0,3
    V8L 1
    push rax
    V8A 0
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 1,0
    V8L 1
    push rax
    V8A 1
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 1,1
    V8L 1
    push rax
    V8A 2
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 1,2
    V8L 1
    push rax
    V8A 3
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 1,3
    V8L 2
    push rax
    V8A 0
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 2,0
    V8L 2
    push rax
    V8A 1
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 2,1
    V8L 2
    push rax
    V8A 2
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 2,2
    V8L 2
    push rax
    V8A 3
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 2,3
    V8L 3
    push rax
    V8A 0
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 3,0
    V8L 3
    push rax
    V8A 1
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 3,1
    V8L 3
    push rax
    V8A 2
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 3,2
    V8L 3
    push rax
    V8A 3
    pop rcx
    add eax,ecx
    sub rax,[rbx-1053]
    call Vp8Clamp255
    V8B 3,3
    jmp .write
.m_ve:
    V8AVG3A 0
    V8B 0,0
    V8B 1,0
    V8B 2,0
    V8B 3,0
    V8AVG3A 1
    V8B 0,1
    V8B 1,1
    V8B 2,1
    V8B 3,1
    V8AVG3A 2
    V8B 0,2
    V8B 1,2
    V8B 2,2
    V8B 3,2
    V8AVG3A 3
    V8B 0,3
    V8B 1,3
    V8B 2,3
    V8B 3,3
    jmp .write
.m_he:
    V8L 1
    mov r8d,eax
    V8L 0
    mov edx,eax
    mov rax,[rbx-1053]
    call Vp8Avg3
    V8B 0,0
    V8B 0,1
    V8B 0,2
    V8B 0,3
    V8L 2
    mov r8d,eax
    V8L 1
    mov edx,eax
    V8L 0
    call Vp8Avg3
    V8B 1,0
    V8B 1,1
    V8B 1,2
    V8B 1,3
    V8L 3
    mov r8d,eax
    V8L 2
    mov edx,eax
    V8L 1
    call Vp8Avg3
    V8B 2,0
    V8B 2,1
    V8B 2,2
    V8B 2,3
    V8L 3
    mov r8d,eax
    V8L 3
    mov edx,eax
    V8L 2
    call Vp8Avg3
    V8B 3,0
    V8B 3,1
    V8B 3,2
    V8B 3,3
    jmp .write
.m_ld:
    V8AVG3A 1
    V8B 0,0
    V8AVG3A 2
    V8B 0,1
    V8B 1,0
    V8AVG3A 3
    V8B 0,2
    V8B 1,1
    V8B 2,0
    V8AVG3A 4
    V8B 0,3
    V8B 1,2
    V8B 2,1
    V8B 3,0
    V8AVG3A 5
    V8B 1,3
    V8B 2,2
    V8B 3,1
    V8AVG3A 6
    V8B 2,3
    V8B 3,2
    V8A 7
    mov r8d,eax
    V8A 7
    mov edx,eax
    V8A 6
    call Vp8Avg3
    V8B 3,3
    jmp .write
.m_rd:
    V8AVG3E 1
    V8B 3,0
    V8AVG3E 2
    V8B 2,0
    V8B 3,1
    V8AVG3E 3
    V8B 1,0
    V8B 2,1
    V8B 3,2
    V8AVG3E 4
    V8B 0,0
    V8B 1,1
    V8B 2,2
    V8B 3,3
    V8AVG3E 5
    V8B 0,1
    V8B 1,2
    V8B 2,3
    V8AVG3E 6
    V8B 0,2
    V8B 1,3
    V8AVG3E 7
    V8B 0,3
    jmp .write
.m_vr:
    V8AVG3E 2
    V8B 3,0
    V8AVG3E 3
    V8B 2,0
    V8AVG3E 4
    V8B 3,1
    V8B 1,0
    V8AVG2E 4
    V8B 2,1
    V8B 0,0
    V8AVG3E 5
    V8B 3,2
    V8B 1,1
    V8AVG2E 5
    V8B 2,2
    V8B 0,1
    V8AVG3E 6
    V8B 3,3
    V8B 1,2
    V8AVG2E 6
    V8B 2,3
    V8B 0,2
    V8AVG3E 7
    V8B 1,3
    V8AVG2E 7
    V8B 0,3
    jmp .write
.m_vl:
    V8AVG2A 0
    V8B 0,0
    V8AVG3A 1
    V8B 1,0
    V8AVG2A 1
    V8B 2,0
    V8B 0,1
    V8AVG3A 2
    V8B 1,1
    V8B 3,0
    V8AVG2A 2
    V8B 2,1
    V8B 0,2
    V8AVG3A 3
    V8B 3,1
    V8B 1,2
    V8AVG2A 3
    V8B 2,2
    V8B 0,3
    V8AVG3A 4
    V8B 3,2
    V8B 1,3
    V8AVG3A 5
    V8B 2,3
    V8AVG3A 6
    V8B 3,3
    jmp .write
.m_hd:
    V8AVG2E 0
    V8B 3,0
    V8AVG3E 1
    V8B 3,1
    V8AVG2E 1
    V8B 2,0
    V8B 3,2
    V8AVG3E 2
    V8B 2,1
    V8B 3,3
    V8AVG2E 2
    V8B 2,2
    V8B 1,0
    V8AVG3E 3
    V8B 2,3
    V8B 1,1
    V8AVG2E 3
    V8B 1,2
    V8B 0,0
    V8AVG3E 4
    V8B 1,3
    V8B 0,1
    V8AVG3E 5
    V8B 0,2
    V8AVG3E 6
    V8B 0,3
    jmp .write
.m_hu:
    V8L 1
    mov edx,eax
    V8L 0
    call Vp8Avg2
    V8B 0,0
    V8L 2
    mov r8d,eax
    V8L 1
    mov edx,eax
    V8L 0
    call Vp8Avg3
    V8B 0,1
    V8L 2
    mov edx,eax
    V8L 1
    call Vp8Avg2
    V8B 0,2
    V8B 1,0
    V8L 3
    mov r8d,eax
    V8L 2
    mov edx,eax
    V8L 1
    call Vp8Avg3
    V8B 0,3
    V8B 1,1
    V8L 3
    mov edx,eax
    V8L 2
    call Vp8Avg2
    V8B 1,2
    V8B 2,0
    V8L 3
    mov r8d,eax
    V8L 3
    mov edx,eax
    V8L 2
    call Vp8Avg3
    V8B 1,3
    V8B 2,1
    V8L 3
    V8B 2,2
    V8B 2,3
    V8B 3,0
    V8B 3,1
    V8B 3,2
    V8B 3,3
    jmp .write
.write:
    ; r10 = four destination rows, r11 = plane pitch. Predictions are packed.
    mov r11,[rbx-80]
    mov r10,r15
    imul r10,r11
    add r10,r14
    add r10,[rbx-364]
    vmovdqu xmm0,[rbx-1069]
    cmp qword [rbx-588],0
    je .store4
    V85_ADD_CLIP4 rbx
.store4:
    V85_STORE4
.done:
    pop rsi
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; Vp8CommonAdjust : entrees caP1/caP0/caQ0/caQ1/caOuter (valeurs pixel)
; sorties caNewP0/caNewQ0/caA. Detruit rax,rcx,rdx,r8-r11.
Vp8CommonAdjust:
    mov rax,[rbx-1166]
    sub rax,128                 ; p1s
    mov rcx,[rbx-1174]
    sub rcx,128                 ; p0s
    mov rdx,[rbx-1182]
    sub rdx,128                 ; q0s
    mov r8,[rbx-1190]
    sub r8,128                  ; q1s
    xor r9d,r9d
    cmp qword [rbx-1198],0
    je .noouter
    mov r9,rax
    sub r9,r8
    ; c8(r9)
    cmp r9,-128
    jge .o1
    mov r9,-128
.o1:
    cmp r9,127
    jle .noouter
    mov r9,127
.noouter:
    mov rax,rdx
    sub rax,rcx
    lea rax,[rax+rax*2]         ; 3*(q0-p0)
    add rax,r9
    ; a=c8(...)
    cmp rax,-128
    jge .a1
    mov rax,-128
.a1:
    cmp rax,127
    jle .a2
    mov rax,127
.a2:
    mov r10,rax
    add r10,3
    cmp r10,-128
    jge .b1
    mov r10,-128
.b1:
    cmp r10,127
    jle .b2
    mov r10,127
.b2:
    sar r10,3                   ; b
    add rax,4
    cmp rax,-128
    jge .c1
    mov rax,-128
.c1:
    cmp rax,127
    jle .c2
    mov rax,127
.c2:
    sar rax,3                   ; a
    mov [rbx-1206],rax
    mov r11,rdx
    sub r11,rax
    add r11,128
    mov rax,r11
    call Vp8Clamp255
    mov [rbx-1222],rax          ; newQ0
    mov rax,rcx
    add rax,r10
    add rax,128
    call Vp8Clamp255
    mov [rbx-1214],rax          ; newP0
    ret

; Vp8FilterSegment : entrees lfPlane/lfPw/lfX/lfY/vertical/isMb/
; interior/limit/hevThr + filterType global. pts[0..7]=p3..q3.
Vp8FilterSegment:
    push r12
    push r13
    push r14
    push r15
    ; gather
    xor ecx,ecx
.gather:
    cmp ecx,8
    jae .gdone
    lea rax,[rcx-4]             ; k
    cmp qword [rbx-1126],0
    je .horiz
    mov rdx,[rbx-1158]
    imul rdx,[rbx-1142]
    add rdx,[rbx-1150]
    add rdx,rax
    jmp .gload
.horiz:
    mov rdx,[rbx-1158]
    add rdx,rax
    imul rdx,[rbx-1142]
    add rdx,[rbx-1150]
.gload:
    mov rax,[rbx-1134]
    movzx eax,byte [rax+rdx]
    lea rdx,[rbx-1086]
    mov [rdx+rcx],al
    inc ecx
    jmp .gather
.gdone:
    cmp qword [rbx-112],1
    je .simple
    ; filter_yes
    lea r12,[rbx-1086]
    movzx eax,byte [r12+3]
    movzx ecx,byte [r12+4]
    sub eax,ecx
    call Vp8AbsEax
    lea eax,[rax+rax]
    mov r13d,eax
    movzx eax,byte [r12+2]
    movzx ecx,byte [r12+5]
    sub eax,ecx
    call Vp8AbsEax
    shr eax,1
    add eax,r13d
    cmp rax,[rbx-1102]
    ja .done
    ; interior diffs paires (0,1)(1,2)(2,3)(5,6)(6,7)(4,5)
    mov ecx,0
    call Vp8LfDiff
    cmp rax,[rbx-1094]
    ja .done
    mov ecx,1
    call Vp8LfDiff
    cmp rax,[rbx-1094]
    ja .done
    mov ecx,2
    call Vp8LfDiff
    cmp rax,[rbx-1094]
    ja .done
    mov ecx,4
    call Vp8LfDiff
    cmp rax,[rbx-1094]
    ja .done
    mov ecx,5
    call Vp8LfDiff
    cmp rax,[rbx-1094]
    ja .done
    mov ecx,6
    call Vp8LfDiff
    cmp rax,[rbx-1094]
    ja .done
    ; hev
    xor r14d,r14d
    mov ecx,2
    call Vp8LfDiff
    cmp rax,[rbx-1110]
    ja .hevyes
    mov ecx,4
    call Vp8LfDiff
    cmp rax,[rbx-1110]
    jbe .hevno
.hevyes:
    mov r14d,1
.hevno:
    cmp qword [rbx-1118],0
    jne .mb
    ; subblock
    mov rax,r14
    mov [rbx-1198],rax
    call Vp8LfLoadCa
    call Vp8CommonAdjust
    mov eax,3
    mov rcx,[rbx-1214]
    call Vp8LfPut
    mov eax,4
    mov rcx,[rbx-1222]
    call Vp8LfPut
    test r14d,r14d
    jnz .done
    mov rax,[rbx-1206]
    inc rax
    sar rax,1                   ; a2
    lea rcx,[rbx-1086]
    movzx ecx,byte [rcx+5]
    sub rcx,rax
    push rax
    mov rax,rcx
    call Vp8Clamp255
    mov rcx,rax
    mov eax,5
    call Vp8LfPut
    pop rax
    lea rcx,[rbx-1086]
    movzx ecx,byte [rcx+2]
    add rcx,rax
    mov rax,rcx
    call Vp8Clamp255
    mov rcx,rax
    mov eax,2
    call Vp8LfPut
    jmp .done
.mb:
    test r14d,r14d
    jnz .mbhev
    ; w = c8(c8(p1-q1)+3*(q0-p0)) en signe
    lea r12,[rbx-1086]
    movzx eax,byte [r12+2]
    movzx ecx,byte [r12+5]
    sub eax,ecx                 ; p1-q1 (meme en signe)
    call Vp8C8Eax
    mov r13d,eax
    movzx eax,byte [r12+4]
    movzx ecx,byte [r12+3]
    sub eax,ecx
    lea eax,[rax+rax*2]
    add eax,r13d
    call Vp8C8Eax
    mov r13d,eax                ; w
    ; a27
    mov eax,r13d
    imul eax,27
    add eax,63
    sar eax,7
    call Vp8C8Eax
    mov r14d,eax
    lea rcx,[rbx-1086]
    movzx ecx,byte [rcx+4]
    sub ecx,r14d
    mov eax,ecx
    call Vp8Clamp255
    mov rcx,rax
    mov eax,4
    call Vp8LfPut
    lea rcx,[rbx-1086]
    movzx ecx,byte [rcx+3]
    add ecx,r14d
    mov eax,ecx
    call Vp8Clamp255
    mov rcx,rax
    mov eax,3
    call Vp8LfPut
    mov eax,r13d
    imul eax,18
    add eax,63
    sar eax,7
    call Vp8C8Eax
    mov r14d,eax
    lea rcx,[rbx-1086]
    movzx ecx,byte [rcx+5]
    sub ecx,r14d
    mov eax,ecx
    call Vp8Clamp255
    mov rcx,rax
    mov eax,5
    call Vp8LfPut
    lea rcx,[rbx-1086]
    movzx ecx,byte [rcx+2]
    add ecx,r14d
    mov eax,ecx
    call Vp8Clamp255
    mov rcx,rax
    mov eax,2
    call Vp8LfPut
    mov eax,r13d
    imul eax,9
    add eax,63
    sar eax,7
    call Vp8C8Eax
    mov r14d,eax
    lea rcx,[rbx-1086]
    movzx ecx,byte [rcx+6]
    sub ecx,r14d
    mov eax,ecx
    call Vp8Clamp255
    mov rcx,rax
    mov eax,6
    call Vp8LfPut
    lea rcx,[rbx-1086]
    movzx ecx,byte [rcx+1]
    add ecx,r14d
    mov eax,ecx
    call Vp8Clamp255
    mov rcx,rax
    mov eax,1
    call Vp8LfPut
    jmp .done
.mbhev:
    mov qword [rbx-1198],1
    call Vp8LfLoadCa
    call Vp8CommonAdjust
    mov eax,3
    mov rcx,[rbx-1214]
    call Vp8LfPut
    mov eax,4
    mov rcx,[rbx-1222]
    call Vp8LfPut
    jmp .done
.simple:
    lea r12,[rbx-1086]
    movzx eax,byte [r12+3]
    movzx ecx,byte [r12+4]
    sub eax,ecx
    call Vp8AbsEax
    lea eax,[rax+rax]
    mov r13d,eax
    movzx eax,byte [r12+2]
    movzx ecx,byte [r12+5]
    sub eax,ecx
    call Vp8AbsEax
    shr eax,1
    add eax,r13d
    cmp rax,[rbx-1102]
    ja .done
    mov qword [rbx-1198],1
    call Vp8LfLoadCa
    call Vp8CommonAdjust
    mov eax,3
    mov rcx,[rbx-1214]
    call Vp8LfPut
    mov eax,4
    mov rcx,[rbx-1222]
    call Vp8LfPut
.done:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

Vp8AbsEax:
    test eax,eax
    jns .ok
    neg eax
.ok:
    ret
Vp8C8Eax:
    cmp eax,-128
    jge .hi
    mov eax,-128
    ret
.hi:
    cmp eax,127
    jle .ok
    mov eax,127
.ok:
    ret
; Vp8LfDiff(ecx=i) -> eax |pts[i]-pts[i+1]| ; detruit rcx,rdx
Vp8LfDiff:
    lea rdx,[rbx-1086]
    movzx eax,byte [rdx+rcx]
    movzx ecx,byte [rdx+rcx+1]
    sub eax,ecx
    jmp Vp8AbsEax
Vp8LfLoadCa:
    lea rax,[rbx-1086]
    movzx ecx,byte [rax+2]
    mov [rbx-1166],rcx
    movzx ecx,byte [rax+3]
    mov [rbx-1174],rcx
    movzx ecx,byte [rax+4]
    mov [rbx-1182],rcx
    movzx ecx,byte [rax+5]
    mov [rbx-1190],rcx
    ret
; Vp8LfPut(eax=index 0..7, rcx=valeur)
Vp8LfPut:
    push r12
    mov r12,rcx
    lea rcx,[rax-4]
    cmp qword [rbx-1126],0
    je .horiz
    mov rax,[rbx-1158]
    imul rax,[rbx-1142]
    add rax,[rbx-1150]
    add rax,rcx
    jmp .store
.horiz:
    mov rax,[rbx-1158]
    add rax,rcx
    imul rax,[rbx-1142]
    add rax,[rbx-1150]
.store:
    mov rcx,[rbx-1134]
    mov [rcx+rax],r12b
    pop r12
    ret

; ----------------------------------------------------------------------------
DecodeVp8Native:
    push rbp
    mov rbp,rsp
    sub rsp,1536
    mov [rbp-1406],rbx
    mov [rbp-1414],r12
    mov [rbp-1422],r13
    mov [rbp-1430],r14
    mov [rbp-1438],r15
    mov [rbp-1446],rdi
    mov [rbp-1454],rsi
    mov rbx,rbp
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+16]
    mov [rbp-40],rax
    mov qword [rbp-564],34
    test r8,r8
    jz .fail
    test rcx,rcx
    jz .fail
    cmp rdx,10
    jb .fail
    mov rcx,r8
    call WlBudgetInit
    mov rax,[rbp-8]
    movzx eax,byte [rax]
    test eax,1
    jnz .fail                   ; pas keyframe
    mov rcx,[rbp-8]
    movzx eax,byte [rcx]
    movzx edx,byte [rcx+1]
    shl edx,8
    or eax,edx
    movzx edx,byte [rcx+2]
    shl edx,16
    or eax,edx                  ; tag
    shr eax,5
    and eax,0x7FFFF
    mov [rbp-96],rax            ; firstSize
    mov rax,[rbp-8]
    cmp byte [rax+3],0x9d
    jne .fail
    cmp byte [rax+4],0x01
    jne .fail
    cmp byte [rax+5],0x2a
    jne .fail
    movzx eax,word [rax+6]
    and eax,0x3FFF
    mov [rbp-48],rax
    mov rax,[rbp-8]
    movzx eax,word [rax+8]
    and eax,0x3FFF
    mov [rbp-56],rax
    cmp qword [rbp-48],0
    je .fail
    cmp qword [rbp-56],0
    je .fail
    mov rax,[rbp-48]
    imul rax,[rbp-56]
    cmp rax,67108864
    ja .fail
    mov rax,[rbp-96]
    add rax,10
    cmp rax,[rbp-16]
    ja .fail
    ; mbW/mbH/pw/ph
    mov rax,[rbp-48]
    add rax,15
    shr rax,4
    mov [rbp-64],rax
    shl rax,4
    mov [rbp-80],rax
    mov rax,[rbp-56]
    add rax,15
    shr rax,4
    mov [rbp-72],rax
    shl rax,4
    mov [rbp-88],rax
    ; info src/out
    mov rcx,[rbp-24]
    mov eax,[rbp-48]
    mov [rcx],eax
    mov [rcx+8],eax
    mov eax,[rbp-56]
    mov [rcx+4],eax
    mov [rcx+12],eax
    mov dword [rcx+40],1
    mov dword [rcx+44],'W'
    ; V84: impossibility preflight. Compare (do not debit) the exact minimum
    ; *unconditional* VP8 charges: mode+reconstruction rows and payload reserve.
    ; 14-bit dimensions and the existing 64 Mpixel guard bound the 64-bit math.
    ; No alpha included; ALPH can only consume more when processed later.
    mov rax,[rbp-64]
    imul rax,[rbp-72]            ; mbCount
    imul rdx,rax,6656
    mov r8,[rbp-16]              ; validated VP8 payload length
    shl r8,5
    cmp r8,rdx
    cmova r8,rdx
    mov [rbp-1462],r8            ; same reserve debited at .partsdone after sizing
    imul rdx,rax,13824           ; mode 1024 + reconstruction 12800 per MB
    mov rax,[rbp-72]
    shl rax,13                  ; two row fees of 4096 each
    add rdx,rax
    add rdx,r8
    cmp [rcx+72],rdx
    jge .budgetpossible          ; equality is admissible, never a false rejection
    call WlBudgetCharge          ; guaranteed refusal, standard detail 33 + debit
    jmp .fail
.budgetpossible:
    ; outCap
    mov rax,[rbp-48]
    imul rax,[rbp-56]
    shl rax,2
    cmp rax,[rcx+48]
    ja .outcap
    ; workNeeded
    mov rax,[rbp-80]
    imul rax,[rbp-88]           ; pw*ph
    mov rcx,rax
    shr rcx,1
    add rax,rcx                 ; Y+U+V
    mov rcx,[rbp-64]
    imul rcx,[rbp-72]
    shl rcx,5                   ; mbInfo 32/MB
    add rax,rcx
    mov rcx,[rbp-64]
    imul rcx,13
    add rax,rcx
    add rax,8192
    cmp qword [rbp-32],0
    je .noalpha
    mov rcx,[rbp-48]
    imul rcx,[rbp-56]
    imul rcx,12
    add rcx,1048576
    add rax,rcx
.noalpha:
    mov [rbp-396],rax
    mov rcx,[rbp-24]
    mov rax,[rcx+24]
    mov [rbp-316],rax
    mov rax,[rcx+32]
    mov [rbp-324],rax
    cmp rax,[rbp-396]
    jb .workcap
    test qword [rbp-316],-1
    jz .workcap
    ; layout work
    mov rax,[rbp-316]
    mov [rbp-332],rax           ; probs 1056
    add rax,1056
    mov [rbp-340],rax           ; mbInfo
    mov rcx,[rbp-64]
    imul rcx,[rbp-72]
    shl rcx,5
    add rax,rcx
    mov [rbp-348],rax           ; aboveCtx
    mov rcx,[rbp-64]
    imul rcx,9
    add rax,rcx
    add rax,64
    mov [rbp-356],rax           ; aboveBmode
    mov rcx,[rbp-64]
    shl rcx,2
    add rax,rcx
    add rax,64
    mov [rbp-364],rax           ; Y
    mov rcx,[rbp-80]
    imul rcx,[rbp-88]
    add rax,rcx
    mov [rbp-372],rax           ; U
    shr rcx,2
    add rax,rcx
    mov [rbp-380],rax           ; V
    add rax,rcx
    add rax,64
    mov [rbp-388],rax           ; alphaScratch
    ; zero aboveCtx + aboveBmode
    mov rdi,[rbp-348]
    mov rcx,[rbp-64]
    imul rcx,13
    add rcx,128
    xor eax,eax
    rep stosb
    ; probs = default
    lea rsi,[vp8_default_coeff_probs]
    mov rdi,[rbp-332]
    mov ecx,1056
    rep movsb
    ; first partition decoder
    lea rcx,[rbp-636]
    mov rdx,[rbp-8]
    add rdx,10
    mov r8,rdx
    add r8,[rbp-96]
    call Vp8BoolInit
    ; header
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit                 ; color space
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit                 ; clamping
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    mov [rbp-136],rax           ; segEnabled
    mov qword [rbp-144],0
    mov qword [rbp-152],0
    lea rdi,[rbp-276]
    mov eax,255
    mov [rdi],eax
    mov [rdi+4],eax
    mov [rdi+8],eax
    xor eax,eax
    mov [rbp-248],rax
    mov [rbp-240],rax
    mov [rbp-264],rax
    mov [rbp-256],rax                   ; segQuant+segLf (32 octets)
    cmp qword [rbp-136],0
    je .segdone
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    mov [rbp-144],rax
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    test eax,eax
    jz .segmap
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    mov [rbp-152],rax
    xor r12d,r12d
.segq:
    cmp r12d,4
    jae .seglf
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    test eax,eax
    jz .segqnext
    lea rcx,[rbp-636]
    mov edx,7
    call Vp8Signed
    lea rcx,[rbp-248]
    mov [rcx+r12*4],eax
.segqnext:
    inc r12d
    jmp .segq
.seglf:
    xor r12d,r12d
.seglfloop:
    cmp r12d,4
    jae .segmap
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    test eax,eax
    jz .seglfnext
    lea rcx,[rbp-636]
    mov edx,6
    call Vp8Signed
    lea rcx,[rbp-264]
    mov [rcx+r12*4],eax
.seglfnext:
    inc r12d
    jmp .seglfloop
.segmap:
    cmp qword [rbp-144],0
    je .segdone
    xor r12d,r12d
.segprob:
    cmp r12d,3
    jae .segdone
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    test eax,eax
    jz .segprobnext
    lea rcx,[rbp-636]
    mov edx,8
    call Vp8Lit
    lea rcx,[rbp-276]
    mov [rcx+r12*4],eax
.segprobnext:
    inc r12d
    jmp .segprob
.segdone:
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    mov [rbp-112],rax           ; filterType
    lea rcx,[rbp-636]
    mov edx,6
    call Vp8Lit
    mov [rbp-120],rax
    lea rcx,[rbp-636]
    mov edx,3
    call Vp8Lit
    mov [rbp-128],rax
    xor eax,eax
    mov [rbp-292],rax
    mov [rbp-284],rax
    mov [rbp-308],rax
    mov [rbp-300],rax                   ; refLf+modeLf
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    mov [rbp-224],rax
    test eax,eax
    jz .lfdone
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    test eax,eax
    jz .lfdone
    xor r12d,r12d
.refd:
    cmp r12d,8
    jae .lfdone
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    test eax,eax
    jz .refnext
    lea rcx,[rbp-636]
    mov edx,6
    call Vp8Signed
    cmp r12d,4
    jae .moded
    lea rcx,[rbp-292]
    mov [rcx+r12*4],eax
    jmp .refnext
.moded:
    lea rcx,[rbp-308]
    mov edx,r12d
    sub edx,4
    mov [rcx+rdx*4],eax
.refnext:
    inc r12d
    jmp .refd
.lfdone:
    lea rcx,[rbp-636]
    mov edx,2
    call Vp8Lit
    mov ecx,eax
    mov eax,1
    shl eax,cl
    mov [rbp-104],rax           ; nparts
    lea rcx,[rbp-636]
    mov edx,7
    call Vp8Lit
    mov [rbp-160],rax
    ; 5 deltas quant
    lea r12,[rbp-168]
    xor r13d,r13d
.qd:
    cmp r13d,5
    jae .qdone
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    test eax,eax
    jz .qd0
    lea rcx,[rbp-636]
    mov edx,4
    call Vp8Signed
    movsxd rax,eax
    mov [r12],rax
    jmp .qdnext
.qd0:
    mov qword [r12],0
.qdnext:
    sub r12,8                   ; deltas -168,-176,-184,-192,-200
    inc r13d
    jmp .qd
.qdone:
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit                 ; refresh_entropy (ignore)
    ; coeff prob updates
    xor r12d,r12d
.upd:
    cmp r12d,1056
    jae .upddone
    lea rax,[vp8_coeff_update_probs]
    movzx edx,byte [rax+r12]
    lea rcx,[rbp-636]
    call Vp8BoolRead
    test eax,eax
    jz .updnext
    lea rcx,[rbp-636]
    mov edx,8
    call Vp8Lit
    mov rcx,[rbp-332]
    mov [rcx+r12],al
.updnext:
    inc r12d
    jmp .upd
.upddone:
    lea rcx,[rbp-636]
    mov edx,1
    call Vp8Lit
    mov [rbp-208],rax
    mov qword [rbp-216],0
    test eax,eax
    jz .skipdone
    lea rcx,[rbp-636]
    mov edx,8
    call Vp8Lit
    mov [rbp-216],rax
.skipdone:
    ; token partitions
    mov rax,[rbp-8]
    add rax,10
    add rax,[rbp-96]            ; rest ptr
    mov rcx,[rbp-16]
    sub rcx,10
    sub rcx,[rbp-96]            ; rest len
    cmp qword [rbp-104],1
    je .onepart
    ; sizes 3*(n-1)
    mov rdx,[rbp-104]
    dec rdx
    lea rdx,[rdx+rdx*2]
    cmp rcx,rdx
    jb .fail
    mov r12,rax                 ; sizes ptr
    lea r13,[rax+rdx]           ; data ptr
    mov r14,rcx
    sub r14,rdx                 ; data len restant
    xor r15d,r15d
.partloop:
    cmp r15,[rbp-104]
    jae .partsdone
    mov rax,r15
    inc rax
    cmp rax,[rbp-104]
    je .lastpart
    movzx eax,byte [r12+r15*2]
    ; taille 24 bits a r12 + r15*3
    lea rcx,[r15+r15*2]
    movzx eax,byte [r12+rcx]
    movzx edx,byte [r12+rcx+1]
    shl edx,8
    or eax,edx
    movzx edx,byte [r12+rcx+2]
    shl edx,16
    or eax,edx
    cmp rax,r14
    ja .fail
    lea rcx,[rbp-956]
    lea rcx,[rcx+r15*8]
    ; dec struct = base + r15*40 : calculer
    mov rcx,r15
    imul rcx,40
    lea rcx,[rbp-956+rcx]
    mov rdx,r13
    mov r8,r13
    add r8,rax
    push rax
    call Vp8BoolInit
    pop rax
    add r13,rax
    sub r14,rax
    inc r15
    jmp .partloop
.lastpart:
    mov rcx,r15
    imul rcx,40
    lea rcx,[rbp-956+rcx]
    mov rdx,r13
    mov r8,r13
    add r8,r14
    call Vp8BoolInit
    jmp .partsdone
.onepart:
    lea rcx,[rbp-956]
    mov rdx,rax
    mov r8,rax
    add r8,rcx
    ; rcx ecrase : refaire
    lea rcx,[rbp-956]
    mov r8,rdx
    mov rax,[rbp-16]
    sub rax,10
    sub rax,[rbp-96]
    add r8,rax
    call Vp8BoolInit
.partsdone:
    ; V84: keep the original global deadline/work cap. Reserve a complexity
    ; supplement for the actual VP8 payload once, after scratch/output sizing:
    ; min(32 * payload bytes, 6656 * macroblocks). 13824 + 6656 = the V83
    ; upper charge of 20480/MB, so previously affordable VP8s cost no more.
    mov rdx,[rbp-1462]
    mov rcx,[rbp-24]
    call WlBudgetCharge
    test eax,eax
    jz .fail
    ; ---- modes macroblocs ----
    mov qword [rbp-412],0       ; my
.modeloop_y:
    mov rax,[rbp-412]
    cmp rax,[rbp-72]
    jae .modesdone
    mov rcx,[rbp-24]
    ; V84: mode syntax: at most 16 intra4 mode trees per macroblock.
    ; 1024 units/MB plus row overhead; reconstruction billed separately.
    mov rdx,[rbp-64]
    shl rdx,10
    add rdx,4096
    call WlBudgetCharge
    test eax,eax
    jz .fail
    ; leftBmode = 0
    lea rdi,[rbp-969]
    xor eax,eax
    mov [rdi],eax
    mov qword [rbp-404],0
.modeloop_x:
    mov rax,[rbp-404]
    cmp rax,[rbp-64]
    jae .mode_nexty
    ; mb ptr
    mov rax,[rbp-412]
    imul rax,[rbp-64]
    add rax,[rbp-404]
    shl rax,5
    add rax,[rbp-340]
    mov [rbp-420],rax
    mov byte [rax],0
    cmp qword [rbp-136],0
    je .noseg
    cmp qword [rbp-144],0
    je .noseg
    ; seg probs bytes temporaires dans Abuf
    lea rdi,[rbp-1029]
    lea rsi,[rbp-276]
    mov eax,[rsi]
    mov [rdi],al
    mov eax,[rsi+4]
    mov [rdi+1],al
    mov eax,[rsi+8]
    mov [rdi+2],al
    lea rcx,[rbp-636]
    lea rdx,[vp8_seg_tree]
    lea r8,[rbp-1029]
    call Vp8Tree
    mov rcx,[rbp-420]
    mov [rcx],al
.noseg:
    mov rcx,[rbp-420]
    mov byte [rcx+1],0
    cmp qword [rbp-208],0
    je .noskip
    lea rcx,[rbp-636]
    mov rdx,[rbp-216]
    call Vp8BoolRead
    mov rcx,[rbp-420]
    mov [rcx+1],al
.noskip:
    lea rcx,[rbp-636]
    lea rdx,[vp8_ymode_tree]
    lea r8,[vp8_ymode_probs]
    call Vp8Tree
    mov rcx,[rbp-420]
    mov [rcx+2],al
    cmp eax,4
    je .bpred
    lea rcx,[vp8_bmode_map]
    movzx eax,byte [rcx+rax]
    mov rcx,[rbp-420]
    lea rdi,[rcx+4]
    mov ecx,16
    rep stosb
    jmp .uvmode
.bpred:
    xor r12d,r12d               ; j
.bloop:
    cmp r12d,16
    jae .uvmode
    mov eax,r12d
    shr eax,2                   ; r
    mov ecx,r12d
    and ecx,3                   ; c
    ; A
    test eax,eax
    jnz .b_a_in
    mov rax,[rbp-356]
    mov rdx,[rbp-404]
    shl rdx,2
    add rax,rdx
    movzx eax,byte [rax+rcx]
    jmp .b_a_done
.b_a_in:
    mov rax,[rbp-420]
    lea rax,[rax+4]
    movzx eax,byte [rax+r12-4]
.b_a_done:
    push rax
    push rcx
    ; L
    mov eax,r12d
    and eax,3
    test eax,eax
    jnz .b_l_in
    mov eax,r12d
    shr eax,2
    lea rcx,[rbp-969]
    movzx eax,byte [rcx+rax]
    jmp .b_l_done
.b_l_in:
    mov rax,[rbp-420]
    lea rax,[rax+4]
    movzx eax,byte [rax+r12-1]
.b_l_done:
    pop rcx
    pop rdx                     ; A
    ; probs = bmode_prob[(A*10+L)*9]
    imul rdx,10
    add rdx,rax
    imul rdx,9
    lea r8,[vp8_kf_bmode_prob]
    add r8,rdx
    lea rcx,[rbp-636]
    lea rdx,[vp8_bmode_tree]
    call Vp8Tree
    mov rcx,[rbp-420]
    mov [rcx+4+r12],al
    inc r12d
    jmp .bloop
.uvmode:
    lea rcx,[rbp-636]
    lea rdx,[vp8_uv_tree]
    lea r8,[vp8_uv_probs]
    call Vp8Tree
    mov rcx,[rbp-420]
    mov [rcx+3],al
    mov byte [rcx+20],0
    ; aboveBmode[mx*4+c]=bmodes[12+c], leftBmode[r]=bmodes[r*4+3]
    xor ecx,ecx
.abupd:
    cmp ecx,4
    jae .abdone
    mov rax,[rbp-420]
    movzx eax,byte [rax+4+12+rcx]
    mov rdx,[rbp-356]
    mov r8,[rbp-404]
    shl r8,2
    add rdx,r8
    mov [rdx+rcx],al
    mov rax,[rbp-420]
    lea rdx,[rcx*4+3]
    movzx eax,byte [rax+4+rdx]
    lea rdx,[rbp-969]
    mov [rdx+rcx],al
    inc ecx
    jmp .abupd
.abdone:
    inc qword [rbp-404]
    jmp .modeloop_x
.mode_nexty:
    inc qword [rbp-412]
    jmp .modeloop_y
.modesdone:
    ; ---- reconstruction ----
    mov qword [rbp-412],0
.recon_y:
    mov rax,[rbp-412]
    cmp rax,[rbp-72]
    jae .recondone
    ; budget par rangee
    mov rcx,[rbp-24]
    mov rdx,[rbp-64]
    ; 24 Y/U/V blocks plus the optional Y2 DC block per macroblock.
    ; Charge 25 * 512 units even when coefficients are skipped.
    imul rdx,12800
    add rdx,4096
    call WlBudgetCharge
    test eax,eax
    jz .fail
    ; td = tokenDecs[my % nparts]
    mov rax,[rbp-412]
    xor edx,edx
    div qword [rbp-104]
    mov rax,rdx
    imul rax,40
    lea rax,[rbp-956+rax]
    mov [rbp-428],rax
    ; leftCtx = 0
    lea rdi,[rbp-965]
    xor eax,eax
    mov [rdi],rax
    mov byte [rdi+8],0
    mov qword [rbp-404],0
.recon_x:
    mov rax,[rbp-404]
    cmp rax,[rbp-64]
    jae .recon_nexty
    mov rax,[rbp-412]
    imul rax,[rbp-64]
    add rax,[rbp-404]
    shl rax,5
    add rax,[rbp-340]
    mov [rbp-420],rax
    call Vp8DequantFactors
    ; prediction Y16 si ymode != 4
    mov rax,[rbp-420]
    cmp byte [rax+2],4
    je .pred_uv
    mov rax,[rbp-364]
    mov [rbp-572],rax
    mov rax,[rbp-80]
    mov [rbp-580],rax
    mov rax,[rbp-404]
    shl rax,4
    mov [rbp-588],rax
    mov rax,[rbp-412]
    shl rax,4
    mov [rbp-596],rax
    mov qword [rbp-564],16
    mov rax,[rbp-420]
    movzx eax,byte [rax+2]
    mov [rbp-1358],rax
    call Vp8PredictPlane
.pred_uv:
    mov rax,[rbp-372]
    mov [rbp-572],rax
    mov rax,[rbp-80]
    shr rax,1
    mov [rbp-580],rax
    mov rax,[rbp-404]
    shl rax,3
    mov [rbp-588],rax
    mov rax,[rbp-412]
    shl rax,3
    mov [rbp-596],rax
    mov qword [rbp-564],8
    mov rax,[rbp-420]
    movzx eax,byte [rax+3]
    mov [rbp-1358],rax
    call Vp8PredictPlane
    mov rax,[rbp-380]
    mov [rbp-572],rax
    call Vp8PredictPlane
    ; skip ?
    mov rax,[rbp-420]
    cmp byte [rax+1],0
    je .noskipmb
    ; reset ctx 0..8 (Y2 inclus, v36)
    mov rax,[rbp-348]
    mov rcx,[rbp-404]
    imul rcx,9
    add rax,rcx
    xor ecx,ecx
.skipreset:
    cmp ecx,9
    jae .skipresetdone
    mov byte [rax+rcx],0
    lea rdx,[rbp-965]
    mov byte [rdx+rcx],0
    inc ecx
    jmp .skipreset
.skipresetdone:
    mov rax,[rbp-420]
    cmp byte [rax+2],4
    jne .mbdone
    xor r12d,r12d
.skippred:
    cmp r12d,16
    jae .mbdone
    mov [rbp-572],r12
    mov rax,[rbp-420]
    movzx eax,byte [rax+4+r12]
    mov [rbp-580],rax
    mov qword [rbp-588],0
    call Vp8PredictSub
    inc r12d
    jmp .skippred
.noskipmb:
    ; Y2 si ymode != 4
    mov rax,[rbp-420]
    cmp byte [rax+2],4
    je .yblocks
    mov qword [rbp-572],1
    mov qword [rbp-580],0
    mov rax,[rbp-348]
    mov rcx,[rbp-404]
    imul rcx,9
    movzx eax,byte [rax+rcx+8]
    lea rcx,[rbp-965]
    movzx ecx,byte [rcx+8]
    add eax,ecx
    mov [rbp-588],rax
    call Vp8DecodeBlock
    mov rcx,[rbp-348]
    mov rdx,[rbp-404]
    imul rdx,9
    mov [rcx+rdx+8],al
    lea rcx,[rbp-965]
    mov [rcx+8],al
    ; dq Y2
    xor ecx,ecx
.y2dq:
    cmp ecx,16
    jae .y2done
    lea rax,[rbp-460]
    movsx eax,word [rax+rcx*2]
    test ecx,ecx
    jnz .y2ac
    lea rdx,[rbp-1013]
    imul eax,[rdx+8]            ; y2dc
    jmp .y2store
.y2ac:
    lea rdx,[rbp-1013]
    imul eax,[rdx+12]
.y2store:
    lea rdx,[rbp-492]
    mov [rdx+rcx*2],ax
    inc ecx
    jmp .y2dq
.y2done:
    call Vp8Iwht
.yblocks:
    lea rdi,[rbp-985]
    xor eax,eax
    mov [rdi],rax
    mov [rdi+8],rax
    xor r12d,r12d               ; j
.yloop:
    cmp r12d,16
    jae .chroma
    mov eax,r12d
    shr eax,2                   ; r
    mov ecx,r12d
    and ecx,3                   ; c
    ; ctxA
    test eax,eax
    jnz .yctxa_in
    mov rax,[rbp-348]
    mov rdx,[rbp-404]
    imul rdx,9
    add rax,rdx
    movzx eax,byte [rax+rcx]
    jmp .yctxa_done
.yctxa_in:
    lea rax,[rbp-985]
    movzx eax,byte [rax+r12-4]
.yctxa_done:
    push rax
    push rcx
    mov eax,r12d
    and eax,3
    test eax,eax
    jnz .yctxl_in
    mov eax,r12d
    shr eax,2
    lea rcx,[rbp-965]
    movzx eax,byte [rcx+rax]
    jmp .yctxl_done
.yctxl_in:
    lea rax,[rbp-985]
    movzx eax,byte [rax+r12-1]
.yctxl_done:
    pop rcx
    pop rdx
    add eax,edx
    mov [rbp-588],rax
    mov rax,[rbp-420]
    cmp byte [rax+2],4
    je .yplane3
    mov qword [rbp-572],0
    mov qword [rbp-580],1
    jmp .ydecode
.yplane3:
    mov qword [rbp-572],3
    mov qword [rbp-580],0
.ydecode:
    call Vp8DecodeBlock
    lea rcx,[rbp-985]
    mov [rcx+r12],al
    test eax,eax
    jz .ynoeob
    mov rcx,[rbp-420]
    mov byte [rcx+20],1
.ynoeob:
    mov eax,r12d
    shr eax,2
    cmp eax,3
    jne .ynotbottom
    mov ecx,r12d
    and ecx,3
    lea rax,[rbp-985]
    movzx eax,byte [rax+r12]
    mov rdx,[rbp-348]
    mov r8,[rbp-404]
    imul r8,9
    add rdx,r8
    mov [rdx+rcx],al
.ynotbottom:
    mov eax,r12d
    and eax,3
    cmp eax,3
    jne .ynotright
    mov eax,r12d
    shr eax,2
    lea rcx,[rbp-985]
    movzx ecx,byte [rcx+r12]
    lea rdx,[rbp-965]
    mov [rdx+rax],cl
.ynotright:
    ; dq Y
    xor ecx,ecx
.ydq:
    cmp ecx,16
    jae .ydqdone
    test ecx,ecx
    jnz .ydqac
    mov rax,[rbp-420]
    cmp byte [rax+2],4
    je .ydqdc
    lea rax,[rbp-556]
    movsx eax,word [rax+r12*2]
    lea rdx,[rbp-492]
    mov [rdx],ax
    jmp .ydqnext
.ydqdc:
    lea rax,[rbp-460]
    movsx eax,word [rax]
    lea rdx,[rbp-1013]
    imul eax,[rdx]
    lea rdx,[rbp-492]
    mov [rdx],ax
    jmp .ydqnext
.ydqac:
    lea rax,[rbp-460]
    movsx eax,word [rax+rcx*2]
    lea rdx,[rbp-1013]
    imul eax,[rdx+4]
    lea rdx,[rbp-492]
    mov [rdx+rcx*2],ax
.ydqnext:
    inc ecx
    jmp .ydq
.ydqdone:
    call Vp8Idct
    mov rax,[rbp-420]
    cmp byte [rax+2],4
    jne .yadd
    mov [rbp-572],r12
    movzx eax,byte [rax+4+r12]
    mov [rbp-580],rax
    mov qword [rbp-588],1
    call Vp8PredictSub
    jmp .ynext
.yadd:
    mov rax,[rbp-364]
    mov [rbp-572],rax
    mov rax,[rbp-80]
    mov [rbp-580],rax
    mov eax,r12d
    and eax,3
    shl eax,2
    mov rcx,[rbp-404]
    shl rcx,4
    add rax,rcx
    mov [rbp-588],rax
    mov eax,r12d
    shr eax,2
    shl eax,2
    mov rcx,[rbp-412]
    shl rcx,4
    add rax,rcx
    mov [rbp-596],rax
    call Vp8AddResidue
.ynext:
    inc r12d
    jmp .yloop
.chroma:
    xor r13d,r13d               ; plane index 0 U 1 V
.chromaloop:
    cmp r13d,2
    jae .mbdone
    lea rdi,[rbp-989]
    xor eax,eax
    mov [rdi],eax
    xor r12d,r12d
.cloop:
    cmp r12d,4
    jae .cnextplane
    mov eax,r12d
    shr eax,1
    mov ecx,r12d
    and ecx,1
    test eax,eax
    jnz .cctxa_in
    mov rax,[rbp-348]
    mov rdx,[rbp-404]
    imul rdx,9
    add rax,rdx
    lea rdx,[r13*2+4]
    add rax,rdx
    movzx eax,byte [rax+rcx]
    jmp .cctxa_done
.cctxa_in:
    lea rax,[rbp-989]
    movzx eax,byte [rax+r12-2]
.cctxa_done:
    push rax
    mov eax,r12d
    and eax,1
    test eax,eax
    jnz .cctxl_in
    mov eax,r12d
    shr eax,1
    lea rcx,[rbp-965]
    lea rdx,[r13*2+4]
    add rcx,rdx
    movzx eax,byte [rcx+rax]
    jmp .cctxl_done
.cctxl_in:
    lea rax,[rbp-989]
    movzx eax,byte [rax+r12-1]
.cctxl_done:
    pop rdx
    add eax,edx
    mov [rbp-588],rax
    mov qword [rbp-572],2
    mov qword [rbp-580],0
    call Vp8DecodeBlock
    lea rcx,[rbp-989]
    mov [rcx+r12],al
    test eax,eax
    jz .cnoeob
    mov rcx,[rbp-420]
    mov byte [rcx+20],1
.cnoeob:
    mov eax,r12d
    shr eax,1
    cmp eax,1
    jne .cnotbottom
    mov ecx,r12d
    and ecx,1
    lea rax,[rbp-989]
    movzx eax,byte [rax+r12]
    mov rdx,[rbp-348]
    mov r8,[rbp-404]
    imul r8,9
    add rdx,r8
    lea r8,[r13*2+4]
    add rdx,r8
    mov [rdx+rcx],al
.cnotbottom:
    mov eax,r12d
    and eax,1
    cmp eax,1
    jne .cnotright
    mov eax,r12d
    shr eax,1
    lea rcx,[rbp-989]
    movzx ecx,byte [rcx+r12]
    lea rdx,[rbp-965]
    lea r8,[r13*2+4]
    add rdx,r8
    mov [rdx+rax],cl
.cnotright:
    xor ecx,ecx
.cdq:
    cmp ecx,16
    jae .cdqdone
    lea rax,[rbp-460]
    movsx eax,word [rax+rcx*2]
    test ecx,ecx
    jnz .cdqac
    lea rdx,[rbp-1013]
    imul eax,[rdx+16]
    jmp .cdqstore
.cdqac:
    lea rdx,[rbp-1013]
    imul eax,[rdx+20]
.cdqstore:
    lea rdx,[rbp-492]
    mov [rdx+rcx*2],ax
    inc ecx
    jmp .cdq
.cdqdone:
    call Vp8Idct
    test r13d,r13d
    jnz .cplanev
    mov rax,[rbp-372]
    jmp .cplaneset
.cplanev:
    mov rax,[rbp-380]
.cplaneset:
    mov [rbp-572],rax
    mov rax,[rbp-80]
    shr rax,1
    mov [rbp-580],rax
    mov eax,r12d
    and eax,1
    shl eax,2
    mov rcx,[rbp-404]
    shl rcx,3
    add rax,rcx
    mov [rbp-588],rax
    mov eax,r12d
    shr eax,1
    shl eax,2
    mov rcx,[rbp-412]
    shl rcx,3
    add rax,rcx
    mov [rbp-596],rax
    call Vp8AddResidue
    inc r12d
    jmp .cloop
.cnextplane:
    inc r13d
    jmp .chromaloop
.mbdone:
    inc qword [rbp-404]
    jmp .recon_x
.recon_nexty:
    inc qword [rbp-412]
    jmp .recon_y
.recondone:
    call Vp8LoopFilterAll
    call Vp8Convert
    ; V84: RGB is now in the separate output buffer. Probability tables,
    ; macroblock modes, Y/U/V and filter scratch are dead. Give compressed
    ; alpha the whole existing work allocation, not only its tail.
    mov rax,[rbp-316]
    mov [rbp-388],rax
    call Vp8Alpha
    cmp eax,3
    je .workcap
    test eax,eax
    jz .fail
    mov eax,1
    jmp .exit
.outcap:
    mov eax,2
    jmp .exit
.workcap:
    mov rcx,[rbp-24]
    mov rax,[rbp-396]
    mov [rcx+56],rax
    mov eax,3
    jmp .exit
.fail:
    xor eax,eax
.exit:
    mov rbx,[rbp-1406]
    mov r12,[rbp-1414]
    mov r13,[rbp-1422]
    mov r14,[rbp-1430]
    mov r15,[rbp-1438]
    mov rdi,[rbp-1446]
    mov rsi,[rbp-1454]
    add rsp,1536
    pop rbp
    ret

; Vp8DequantFactors : mb courant -> dequant[6]d a -1004
; [ydc,yac,y2dc,y2ac,uvdc,uvac]
Vp8DequantFactors:
    push r12
    push r13
    mov rax,[rbp-160]           ; baseQ
    cmp qword [rbp-136],0
    je .qi
    mov rcx,[rbp-420]
    movzx ecx,byte [rcx]
    lea rdx,[rbp-248]
    movsxd rcx,dword [rdx+rcx*4]
    cmp qword [rbp-152],1
    je .abs
    add rax,rcx
    jmp .qi
.abs:
    mov rax,rcx
.qi:
    cmp rax,0
    jge .qi1
    xor eax,eax
.qi1:
    cmp rax,127
    jle .qi2
    mov eax,127
.qi2:
    mov r12,rax                 ; qi
    ; ydc
    mov rax,r12
    add rax,[rbp-168]
    call Vp8ClampQ
    lea rcx,[vp8_dc_q]
    movzx eax,word [rcx+rax*2]
    lea rcx,[rbp-1013]
    mov [rcx],eax
    lea rcx,[vp8_ac_q]
    movzx eax,word [rcx+r12*2]
    lea rcx,[rbp-1013]
    mov [rcx+4],eax
    mov rax,r12
    add rax,[rbp-176]
    call Vp8ClampQ
    lea rcx,[vp8_dc_q]
    movzx eax,word [rcx+rax*2]
    lea eax,[rax+rax]
    lea rcx,[rbp-1013]
    mov [rcx+8],eax
    mov rax,r12
    add rax,[rbp-184]
    call Vp8ClampQ
    lea rcx,[vp8_ac_q]
    movzx eax,word [rcx+rax*2]
    imul eax,155
    mov ecx,100
    xor edx,edx
    div ecx
    cmp eax,8
    jae .y2acok
    mov eax,8
.y2acok:
    lea rcx,[rbp-1013]
    mov [rcx+12],eax
    mov rax,r12
    add rax,[rbp-192]
    call Vp8ClampQ
    lea rcx,[vp8_dc_q]
    movzx eax,word [rcx+rax*2]
    cmp eax,132
    jbe .uvdcok
    mov eax,132
.uvdcok:
    lea rcx,[rbp-1013]
    mov [rcx+16],eax
    mov rax,r12
    add rax,[rbp-200]
    call Vp8ClampQ
    lea rcx,[vp8_ac_q]
    movzx eax,word [rcx+rax*2]
    lea rcx,[rbp-1013]
    mov [rcx+20],eax
    pop r13
    pop r12
    ret
Vp8ClampQ:
    cmp rax,0
    jge .hi
    xor eax,eax
    ret
.hi:
    cmp rax,127
    jle .ok
    mov eax,127
.ok:
    ret

; Add a signed 4x4 residual to four strided rows; read/write exactly 4 bytes per row.
Vp8AddResidue:
    mov r11,[rbp-580]
    mov r10,[rbp-596]
    imul r10,r11
    add r10,[rbp-588]
    add r10,[rbp-572]
    lea rax,[r10+r11*2]
    vmovd xmm0,[r10]
    vpinsrd xmm0,xmm0,[r10+r11],1
    vpinsrd xmm0,xmm0,[rax],2
    vpinsrd xmm0,xmm0,[rax+r11],3
    V85_ADD_CLIP4 rbp
    V85_STORE4
    ret

; Vp8LoopFilterAll
Vp8LoopFilterAll:
    push r12
    push r13
    push r14
    push r15
    mov qword [rbp-412],0
.y:
    mov rax,[rbp-412]
    cmp rax,[rbp-72]
    jae .done
    mov qword [rbp-404],0
.x:
    mov rax,[rbp-404]
    cmp rax,[rbp-64]
    jae .nexty
    mov rax,[rbp-412]
    imul rax,[rbp-64]
    add rax,[rbp-404]
    shl rax,5
    add rax,[rbp-340]
    mov [rbp-420],rax
    ; niveau
    mov rax,[rbp-120]
    cmp qword [rbp-136],0
    je .lvl1
    mov rcx,[rbp-420]
    movzx ecx,byte [rcx]
    lea rdx,[rbp-264]
    movsxd rcx,dword [rdx+rcx*4]
    cmp qword [rbp-152],1
    je .lvlabs
    add rax,rcx
    jmp .lvl1
.lvlabs:
    mov rax,rcx
.lvl1:
    cmp qword [rbp-224],0
    je .lvl2
    lea rcx,[rbp-292]
    movsxd rcx,dword [rcx]
    add rax,rcx
    mov rcx,[rbp-420]
    cmp byte [rcx+2],4
    jne .lvl2
    lea rcx,[rbp-308]
    movsxd rcx,dword [rcx]
    add rax,rcx
.lvl2:
    cmp rax,0
    jge .lvl3
    xor eax,eax
.lvl3:
    cmp rax,63
    jle .lvl4
    mov eax,63
.lvl4:
    test eax,eax
    jz .nextx
    mov [rbp-1358],rax          ; lvl
    mov rcx,rax                 ; interior
    cmp qword [rbp-128],0
    je .int1
    cmp qword [rbp-128],4
    ja .intshift2
    shr rcx,1
    jmp .intcap
.intshift2:
    shr rcx,2
.intcap:
    mov rax,9
    sub rax,[rbp-128]
    cmp rcx,rax
    jbe .int1
    mov rcx,rax
.int1:
    test rcx,rcx
    jnz .int2
    mov ecx,1
.int2:
    mov [rbp-1094],rcx
    ; hev thr
    xor eax,eax
    cmp qword [rbp-1358],40
    jb .hev1
    mov eax,2
    jmp .hevdone
.hev1:
    cmp qword [rbp-1358],15
    jb .hevdone
    mov eax,1
.hevdone:
    mov [rbp-1110],rax
    ; skip_sub dans -1248
    mov qword [rbp-1366],0
    mov rax,[rbp-420]
    cmp byte [rax+2],4
    je .skipdone
    cmp byte [rax+1],0
    jne .skipyes
    cmp byte [rax+20],0
    jne .skipdone
.skipyes:
    mov qword [rbp-1366],1
.skipdone:
    ; 4 etapes : r12 = etape 0..3
    xor r12d,r12d
.stage:
    cmp r12d,4
    jae .nextx
    cmp r12d,0
    je .st0
    cmp r12d,1
    je .st1
    cmp r12d,2
    je .st2
    ; etape3 horiz sub
    cmp qword [rbp-1366],0
    jne .stagenext
    mov qword [rbp-1126],0
    mov qword [rbp-1118],0
    mov rax,[rbp-1358]
    lea rax,[rax+rax]
    add rax,[rbp-1094]
    mov [rbp-1102],rax
    jmp .planes
.st0:
    cmp qword [rbp-404],0
    je .stagenext
    mov qword [rbp-1126],1
    mov qword [rbp-1118],1
    mov rax,[rbp-1358]
    add rax,2
    lea rax,[rax+rax]
    add rax,[rbp-1094]
    mov [rbp-1102],rax
    jmp .planes
.st1:
    cmp qword [rbp-1366],0
    jne .stagenext
    mov qword [rbp-1126],1
    mov qword [rbp-1118],0
    mov rax,[rbp-1358]
    lea rax,[rax+rax]
    add rax,[rbp-1094]
    mov [rbp-1102],rax
    jmp .planes
.st2:
    cmp qword [rbp-412],0
    je .stagenext
    mov qword [rbp-1126],0
    mov qword [rbp-1118],1
    mov rax,[rbp-1358]
    add rax,2
    lea rax,[rax+rax]
    add rax,[rbp-1094]
    mov [rbp-1102],rax
.planes:
    xor r13d,r13d               ; plane 0 Y 1 U 2 V
.planeloop:
    cmp r13d,3
    jae .stagenext
    cmp qword [rbp-112],1
    jne .planeok
    test r13d,r13d
    jnz .stagenext              ; simple : Y seulement
.planeok:
    ; plane ptr/pw/size
    test r13d,r13d
    jnz .chroma
    mov rax,[rbp-364]
    mov [rbp-1134],rax
    mov rax,[rbp-80]
    mov [rbp-1142],rax
    mov qword [rbp-572],16
    jmp .edges
.chroma:
    cmp r13d,1
    je .pu
    mov rax,[rbp-380]
    jmp .pset
.pu:
    mov rax,[rbp-372]
.pset:
    mov [rbp-1134],rax
    mov rax,[rbp-80]
    shr rax,1
    mov [rbp-1142],rax
    mov qword [rbp-572],8
.edges:
    cmp qword [rbp-1118],1
    je .mbedge
    ; subblock edges offset 4,8,... <size
    mov r14,4
.subedge:
    cmp r14,[rbp-572]
    jae .planenext
    call Vp8LfOneEdge           ; r14=offset, r12=etape
    add r14,4
    jmp .subedge
.mbedge:
    xor r14d,r14d
    call Vp8LfOneEdge
.planenext:
    inc r13d
    jmp .planeloop
.stagenext:
    inc r12d
    jmp .stage
.nextx:
    inc qword [rbp-404]
    jmp .x
.nexty:
    inc qword [rbp-412]
    jmp .y
.done:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; Vp8LfOneEdge : r12 etape (0 vert MB,1 vert sub,2 horiz MB,3 horiz sub)
; r14 offset sub (0 si MB), -564 size. Preserve r12-r15.
Vp8LfOneEdge:
    push r12
    push r13
    push r14
    push r15
    xor r15d,r15d               ; i
.loop:
    cmp r15,[rbp-572]
    jae .done
    cmp qword [rbp-1126],1
    je .vert
    ; horiz : x=mx*size+i, y=my*size+offset
    mov rax,[rbp-404]
    imul rax,[rbp-572]
    add rax,r15
    mov [rbp-1150],rax
    mov rax,[rbp-412]
    imul rax,[rbp-572]
    add rax,r14
    mov [rbp-1158],rax
    jmp .call
.vert:
    mov rax,[rbp-404]
    imul rax,[rbp-572]
    add rax,r14
    mov [rbp-1150],rax
    mov rax,[rbp-412]
    imul rax,[rbp-572]
    add rax,r15
    mov [rbp-1158],rax
.call:
    call Vp8FilterSegment
    inc r15
    jmp .loop
.done:
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; Vp8ChromaSample : -564 plane U/V, -572 x, -580 y -> eax valeur bilineaire
Vp8ChromaSample:
    push r12
    push r13
    push r14
    push r15
    mov r12,[rbp-580]
    shr r12,1                   ; cx
    mov r13,[rbp-588]
    shr r13,1                   ; cy
    ; dx voisin
    mov rax,[rbp-580]
    test eax,1
    jz .dxm
    lea r14,[r12+1]
    jmp .dxdone
.dxm:
    lea r14,[r12-1]
.dxdone:
    mov rax,[rbp-588]
    test eax,1
    jz .dym
    lea r15,[r13+1]
    jmp .dydone
.dym:
    lea r15,[r13-1]
.dydone:
    ; clamp cx2 0..pw/2-1, cy2 0..ph/2-1
    mov rax,[rbp-80]
    shr rax,1
    dec rax
    cmp r14,0
    jge .cx1
    xor r14d,r14d
.cx1:
    cmp r14,rax
    jle .cx2
    mov r14,rax
.cx2:
    mov rax,[rbp-88]
    shr rax,1
    dec rax
    cmp r15,0
    jge .cy1
    xor r15d,r15d
.cy1:
    cmp r15,rax
    jle .cy2
    mov r15,rax
.cy2:
    ; somme 9*c +3*h +3*v +1*d
    mov rax,[rbp-80]
    shr rax,1                   ; cw
    mov rcx,r13
    imul rcx,rax
    add rcx,r12
    mov rdx,[rbp-572]
    movzx ecx,byte [rdx+rcx]
    lea ecx,[rcx+rcx*8]         ; 9c
    push rcx
    push rax
    mov rcx,r13
    imul rcx,rax
    add rcx,r14
    movzx ecx,byte [rdx+rcx]
    lea ecx,[rcx+rcx*2]
    pop rax
    pop rdx
    add ecx,edx
    push rcx
    push rax
    mov rcx,r15
    imul rcx,rax
    add rcx,r12
    mov rdx,[rbp-572]
    movzx ecx,byte [rdx+rcx]
    lea ecx,[rcx+rcx*2]
    pop rax
    pop rdx
    add ecx,edx
    push rcx
    mov rcx,r15
    imul rcx,rax
    add rcx,r14
    mov rdx,[rbp-572]
    movzx ecx,byte [rdx+rcx]
    pop rdx
    lea eax,[rcx+rdx+8]
    shr eax,4
    pop r15
    pop r14
    pop r13
    pop r12
    ret

; Vp8Convert : YUV -> BGRA outPtr, alpha 255
Vp8Convert:
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    xor r12d,r12d               ; y
.y:
    cmp r12,[rbp-56]
    jae .done
    mov rsi,r12
    shr rsi,1
    lea rdi,[rsi-1]
    lea rcx,[rsi+1]
    test r12b,1
    cmovnz rdi,rcx
    xor eax,eax
    cmp rdi,rax
    cmovl rdi,rax
    mov rcx,[rbp-88]
    shr rcx,1
    dec rcx
    cmp rdi,rcx
    cmovg rdi,rcx
    mov rcx,[rbp-80]
    shr rcx,1
    imul rsi,rcx
    imul rdi,rcx
    xor r13d,r13d               ; x
.x:
    cmp r13,[rbp-48]
    jae .nexty
    ; V86: eight interior pixels, same V85 9:3:3:1 and BT.601.
    ; First pair, short spans and right-edge loads remain scalar.
    test r13d,1
    jnz .pixel_scalar
    test r13,r13
    jz .pixel_scalar
    lea rax,[r13+8]
    cmp rax,[rbp-48]
    ja .pixel_scalar
    mov r10,r13
    shr r10,1
    mov rcx,[rbp-80]
    shr rcx,1
    lea rax,[r10+6]
    cmp rax,rcx
    jae .pixel_scalar             ; 8-byte load at c-1..c+6 must fit padded row
%macro V86_CHROMA8 2
    mov rax,[rbp-%1]
    add rax,r10
    vpmovzxbw xmm0,qword [rax+rsi-1]
    vpmovzxbw xmm1,qword [rax+rdi-1]
    vpsllw xmm2,xmm0,1
    vpaddw xmm0,xmm0,xmm2
    vpaddw xmm0,xmm0,xmm1         ; z = 3*currentRow + adjacentRow
    vpshufb xmm1,xmm0,[rel vp86_center]
    vpshufb xmm0,xmm0,[rel vp86_neighbor]
    vpaddw xmm0,xmm0,xmm1
    vpsllw xmm1,xmm1,1
    vpaddw xmm0,xmm0,xmm1
    vpaddw xmm0,xmm0,[rel vp86_round8w]
    vpsrlw xmm0,xmm0,4
    vpsubw xmm0,xmm0,[rel vp86_128w]
    vpmovsxwd %2,xmm0
%endmacro
    V86_CHROMA8 372,ymm4
    V86_CHROMA8 380,ymm5
%unmacro V86_CHROMA8 2
    mov rax,r12
    imul rax,[rbp-80]
    add rax,[rbp-364]
    vpmovzxbd ymm0,qword [rax+r13]
    vpmulld ymm0,ymm0,[rel vp86_y]
    vpaddd ymm0,ymm0,[rel vp86_ybias]
    vpmulld ymm1,ymm4,[rel vp86_bu]
    vpaddd ymm1,ymm1,ymm0
    vpmulld ymm2,ymm5,[rel vp86_rv]
    vpaddd ymm2,ymm2,ymm0
    vpmulld ymm4,ymm4,[rel vp86_gu]
    vpmulld ymm5,ymm5,[rel vp86_gv]
    vpaddd ymm4,ymm4,ymm5
    vpaddd ymm4,ymm4,ymm0
    vpsrad ymm1,ymm1,14
    vpsrad ymm2,ymm2,14
    vpsrad ymm4,ymm4,14
    vpxor ymm3,ymm3,ymm3
    vpmaxsd ymm1,ymm1,ymm3
    vpmaxsd ymm2,ymm2,ymm3
    vpmaxsd ymm4,ymm4,ymm3
    vpcmpeqd ymm3,ymm3,ymm3
    vpsrld ymm3,ymm3,24
    vpminsd ymm1,ymm1,ymm3
    vpminsd ymm2,ymm2,ymm3
    vpminsd ymm4,ymm4,ymm3
    vpslld ymm2,ymm2,16
    vpslld ymm4,ymm4,8
    vpslld ymm3,ymm3,24
    vpor ymm1,ymm1,ymm2
    vpor ymm4,ymm4,ymm3
    vpor ymm1,ymm1,ymm4
    mov rax,r12
    imul rax,[rbp-48]
    add rax,r13
    mov rcx,[rbp-24]
    mov rcx,[rcx+16]
    vmovdqu [rcx+rax*4],ymm1
    add r13,8
    jmp .x
.pixel_scalar:
    vzeroupper                    ; scalar fallback below uses legacy SSE
    mov r10,r13
    shr r10,1
    lea r11,[r10-1]
    lea rcx,[r10+1]
    test r13b,1
    cmovnz r11,rcx
    xor eax,eax
    cmp r11,rax
    cmovl r11,rax
    mov rcx,[rbp-80]
    shr rcx,1
    dec rcx
    cmp r11,rcx
    cmovg r11,rcx
    mov rcx,[rbp-372]
    lea rax,[rcx+rsi]
    add rcx,rdi
    movzx edx,byte [rax+r10]
    lea edx,[rdx+rdx*8]
    movzx eax,byte [rax+r11]
    movzx r8d,byte [rcx+r10]
    add eax,r8d
    lea eax,[rax+rax*2]
    movzx ecx,byte [rcx+r11]
    add eax,edx
    lea r14d,[rax+rcx+8]
    shr r14d,4
    mov rcx,[rbp-380]
    lea rax,[rcx+rsi]
    add rcx,rdi
    movzx edx,byte [rax+r10]
    lea edx,[rdx+rdx*8]
    movzx eax,byte [rax+r11]
    movzx r8d,byte [rcx+r10]
    add eax,r8d
    lea eax,[rax+rax*2]
    movzx ecx,byte [rcx+r11]
    add eax,edx
    lea r15d,[rax+rcx+8]
    shr r15d,4
    mov rax,r12
    imul rax,[rbp-80]
    add rax,r13
    mov rcx,[rbp-364]
    movzx eax,byte [rcx+rax]
    sub eax,16
    imul eax,19077
    lea r8d,[eax+8192]
    sub r14d,128
    sub r15d,128
    imul eax,r15d,26149
    add eax,r8d
    sar eax,14
    movd xmm0,eax
    imul eax,r14d,-6419
    imul edx,r15d,-13320
    add eax,edx
    add eax,r8d
    sar eax,14
    movd xmm1,eax
    imul eax,r14d,33050
    add eax,r8d
    sar eax,14
    movd xmm2,eax
    pcmpeqd xmm3,xmm3
    psrld xmm3,24
    punpckldq xmm2,xmm1
    punpckldq xmm0,xmm3
    punpcklqdq xmm2,xmm0
    packssdw xmm2,xmm2
    packuswb xmm2,xmm2
    mov rcx,r12
    imul rcx,[rbp-48]
    add rcx,r13
    mov rdx,[rbp-24]
    mov rdx,[rdx+16]
    movd [rdx+rcx*4],xmm2
    inc r13
    jmp .x
.nexty:
    inc r12
    jmp .y
.done:
    vzeroupper
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    ret

; Vp8Alpha : applique ALPH si present. Echec -> alpha opaque, detail 35.
; En-tete ALPH : bits 0-1 compression, 2-3 filtre, 4-5 pretraitement,
; 6-7 reserves. Conformite RFC 9649 : les bits reserves sont ignores
; par les lecteurs (libwebp a retire son rejet en dec. 2026) ; on ne
; lit donc que compression et filtre, jamais les bits 4-7. Prouve par
; tests/test_webp_alph_reserved.py (BGRA identique bits a 1).
Vp8Alpha:
    push r12
    push r13
    push r14
    push r15
    push rdi
    push rsi
    cmp qword [rbp-32],0
    je .done
    cmp qword [rbp-40],1
    jb .fail
    mov rax,[rbp-32]
    movzx eax,byte [rax]
    mov ecx,eax
    and ecx,3
    mov [rbp-1358],rcx          ; compression
    shr eax,2
    and eax,3
    mov [rbp-1366],rax          ; filter
    mov rax,[rbp-48]
    imul rax,[rbp-56]
    mov [rbp-1374],rax          ; npix
    cmp qword [rbp-1358],0
    je .raw
    cmp qword [rbp-1358],1
    jne .fail
    ; Validate the entire temporary wrapper and aligned output span before
    ; writing. Source ALPH bytes are input-file bytes, not RGB dimensions.
    ; Existing dimension and global work limits apply; never read more input.
    mov rax,[rbp-40]
    add rax,25+1+64             ; worst wrapper padding and 64-byte alignment
    mov rcx,[rbp-1374]
    lea rax,[rax+rcx*4]
    add rax,65536               ; initial room for the embedded lossless decoder
    cmp rax,[rbp-324]
    jbe .alpharoom
    mov [rbp-396],rax
    jmp .requestwork
.alpharoom:
    ; VP8L : wrapper RIFF dans alphaScratch
    mov rdi,[rbp-388]
    mov dword [rdi],0x46464952
    mov rax,[rbp-40]
    dec rax                     ; alpha stream len (sans en-tete VP8L)
    lea rcx,[rax+25]
    mov [rdi+4],ecx
    mov dword [rdi+8],0x50424557
    mov dword [rdi+12],0x4c385056
    lea rcx,[rax+5]
    mov [rdi+16],ecx
    ; en-tete VP8L synthetise : 0x2f, W-1 14b, H-1 14b, alpha=1, version 0
    mov rcx,[rbp-48]
    dec rcx
    shl rcx,8
    or rcx,0x2f
    mov rdx,[rbp-56]
    dec rdx
    shl rdx,22
    or rcx,rdx
    mov rdx,1
    shl rdx,36
    or rcx,rdx
    mov [rdi+20],rcx
    lea rdi,[rdi+25]
    mov rsi,[rbp-32]
    inc rsi
    mov rcx,rax
    rep movsb
    mov rax,[rbp-40]
    add rax,4                   ; stream+5 impair ?
    test eax,1
    jz .nopad
    mov byte [rdi],0
    inc rdi
.nopad:
    mov r12,rdi
    sub r12,[rbp-388]           ; wrapper len
    lea rax,[r12-8]             ; RIFF size excludes signature and size field
    mov rdi,[rbp-388]
    mov [rdi+4],eax
    ; info2 a -1240... conflit avec locals alpha : deplacer locals
    ; compression/filter/npix recopies en -1264/-1272/-1280, info2 -1240
    mov rax,[rbp-1358]
    mov [rbp-1382],rax
    mov rax,[rbp-1366]
    mov [rbp-1390],rax
    mov rax,[rbp-1374]
    mov [rbp-1398],rax
    lea rdi,[rbp-1350]
    xor eax,eax
    mov ecx,16
    rep stosq
    mov rax,[rbp-388]
    add rax,r12
    add rax,64
    and rax,-64
    mov r13,rax                 ; alpha BGRA out
    lea rcx,[rbp-1350]
    mov [rcx+16],r13
    mov rax,[rbp-1398]
    shl rax,2
    mov [rcx+48],rax
    lea rax,[r13+rax]
    mov [rcx+24],rax            ; work
    mov rdx,[rbp-316]
    add rdx,[rbp-324]
    sub rdx,rax
    cmp rdx,0
    jle .fail
    mov [rcx+32],rdx
    ; budget partage
    mov rax,[rbp-24]
    mov rax,[rax+72]
    test rax,rax                ; zero means fresh input to WlBudgetInit; this is nested
    jle .alphabudget
    mov [rcx+72],rax
    mov rax,[rbp-24]
    mov rax,[rax+80]
    mov [rcx+80],rax
    mov rcx,[rbp-388]
    mov rdx,r12
    mov r8d,160
    lea r9,[rbp-1350]
    call DecodeWebpNative
    mov rcx,[rbp-24]
    mov rdx,[rbp-1350+72]
    mov [rcx+72],rdx            ; child work is part of the one file budget
    cmp byte [rbp-1350+64],33
    je .alphabudget
    cmp eax,3
    je .nestedwork
    cmp eax,1
    jne .fail
    lea rcx,[rbp-1350]
    mov eax,[rcx]
    cmp rax,[rbp-48]
    jne .fail
    mov eax,[rcx+4]
    cmp rax,[rbp-56]
    jne .fail
    ; extraire canal vert -> alphaScratch (debut, wrapper ecrase)
    xor ecx,ecx
.extract:
    cmp rcx,[rbp-1398]
    jae .extractdone
    movzx eax,byte [r13+rcx*4+1]
    mov rdx,[rbp-388]
    mov [rdx+rcx],al
    inc rcx
    jmp .extract
.extractdone:
    mov rax,[rbp-1390]
    mov [rbp-1366],rax
    mov rax,[rbp-1398]
    mov [rbp-1374],rax
    jmp .unfilter
.raw:
    mov rax,[rbp-40]
    dec rax
    cmp rax,[rbp-1374]
    jb .fail
    mov rsi,[rbp-32]
    inc rsi
    mov rdi,[rbp-388]
    mov rcx,[rbp-1374]
    rep movsb
.unfilter:
    cmp qword [rbp-1366],0
    je .apply
    cmp qword [rbp-1366],1
    je .fh
    cmp qword [rbp-1366],2
    je .fv
    ; gradient
    xor r12d,r12d
.gy:
    cmp r12,[rbp-56]
    jae .apply
    xor r13d,r13d
.gx:
    cmp r13,[rbp-48]
    jae .gnexty
    test r12,r12
    jz .gfirstrow
    test r13,r13
    jz .gfirstcol
    mov rax,r12
    imul rax,[rbp-48]
    add rax,r13
    mov rcx,[rbp-388]
    movzx r8d,byte [rcx+rax-1]          ; left
    mov rdx,[rbp-48]
    neg rdx
    add rax,rdx
    movzx r9d,byte [rcx+rax]            ; above
    movzx r10d,byte [rcx+rax-1]         ; aboveleft
    lea eax,[r8+r9]
    sub eax,r10d
    call Vp8Clamp255
    jmp .gadd
.gfirstrow:
    test r13,r13
    jz .gnextx
    mov rax,r12
    imul rax,[rbp-48]
    add rax,r13
    mov rcx,[rbp-388]
    movzx eax,byte [rcx+rax-1]
    jmp .gadd
.gfirstcol:
    mov rax,r12
    imul rax,[rbp-48]
    add rax,r13
    mov rcx,[rbp-388]
    sub rax,[rbp-48]
    movzx eax,byte [rcx+rax]
.gadd:
    mov rcx,r12
    imul rcx,[rbp-48]
    add rcx,r13
    mov rdx,[rbp-388]
    movzx edx,byte [rdx+rcx]
    add eax,edx
    and eax,255
    mov rdx,[rbp-388]
    mov [rdx+rcx],al
.gnextx:
    inc r13
    jmp .gx
.gnexty:
    inc r12
    jmp .gy
.fh:
    xor r12d,r12d
.fhy:
    cmp r12,[rbp-56]
    jae .apply
    test r12,r12
    jz .fhrow
    mov rax,r12
    imul rax,[rbp-48]
    mov r14,rax
    mov rcx,[rbp-388]
    sub rax,[rbp-48]
    movzx edx,byte [rcx+rax]
    movzx eax,byte [rcx+r14]
    add eax,edx
    and eax,255
    mov [rcx+r14],al
.fhrow:
    mov r13,1
.fhx:
    cmp r13,[rbp-48]
    jae .fhnexty
    mov rax,r12
    imul rax,[rbp-48]
    add rax,r13
    mov rcx,[rbp-388]
    mov r14,rax
    movzx edx,byte [rcx+rax-1]
    movzx eax,byte [rcx+rax]
    add eax,edx
    and eax,255
    mov [rcx+r14],al
    inc r13
    jmp .fhx
.fhnexty:
    inc r12
    jmp .fhy
.fv:
    mov r13,1
.fvtop:
    cmp r13,[rbp-48]
    jae .fvtopdone
    mov rcx,[rbp-388]
    movzx edx,byte [rcx+r13-1]
    movzx eax,byte [rcx+r13]
    add eax,edx
    and eax,255
    mov [rcx+r13],al
    inc r13
    jmp .fvtop
.fvtopdone:
    mov r12,1
.fvy:
    cmp r12,[rbp-56]
    jae .apply
    xor r13d,r13d
.fvx:
    cmp r13,[rbp-48]
    jae .fvnexty
    mov rax,r12
    imul rax,[rbp-48]
    add rax,r13
    mov rcx,[rbp-388]
    mov r14,rax
    sub rax,[rbp-48]
    movzx edx,byte [rcx+rax]
    movzx eax,byte [rcx+r14]
    add eax,edx
    and eax,255
    mov [rcx+r14],al
    inc r13
    jmp .fvx
.fvnexty:
    inc r12
    jmp .fvy
.apply:
    xor ecx,ecx
.applyloop:
    cmp rcx,[rbp-1374]
    jae .done
    mov rax,[rbp-388]
    movzx eax,byte [rax+rcx]
    mov rdx,[rbp-24]
    mov rdx,[rdx+16]
    mov [rdx+rcx*4+3],al
    inc rcx
    jmp .applyloop
.nestedwork:
    ; Translate child workSize to the outer slab, preserving GrowBuffer cap.
    mov rax,[rbp-1350+24]
    sub rax,[rbp-316]
    add rax,[rbp-1350+56]
    cmp rax,[rbp-324]
    jbe .fail                   ; no retry with the same capacity
    mov [rbp-396],rax
.requestwork:
    mov eax,3
    jmp .ret
.alphabudget:
    mov rcx,[rbp-24]
    mov byte [rcx+64],33
    xor eax,eax
    jmp .ret
.fail:
    mov qword [rbp-564],35
    mov rcx,[rbp-24]
    test rcx,rcx
    jz .done
    mov byte [rcx+64],35
.done:
    mov eax,1
.ret:
    pop rsi
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    ret
%endif
