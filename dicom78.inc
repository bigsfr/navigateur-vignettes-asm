; Explicit VR little-endian DICOM Part 10 display-only preview.
; No clinical processing, patient data display, external I/O or sequences.
section .text
RM_ENTRY DecodeDicom78,40,'d'
    cmp qword [rbp+RM_LEN],144
    jb RMFail
    cmp qword [rbp+RM_LEN],67108864
    ja RMFail
    mov rcx,[rbp+RM_BUF]
    cmp dword [rcx+128],'DICM'
    jne RMFail
    mov qword [rbp+RM_POS],132
    mov rax,[rbp+RM_LEN]
    mov [rbp+RM_END],rax
    mov qword [rbp+RM_P1],0      ; previous canonical tag
    mov qword [rbp+RM_P2],0      ; mandatory meta seen bits
    call DcmReadElem78
    jc RMFail
    cmp r10d,0x00020000
    jne RMFail
    cmp r11d,'UL'
    jne RMFail
    cmp r9,4
    jne RMFail
    mov eax,[r8]
    test eax,eax
    jz RMFail
    cmp eax,65536
    ja RMFail
    add rax,[rbp+RM_POS]
    cmp rax,[rbp+RM_LEN]
    ja RMFail
    mov [rbp+RM_END],rax
.meta:
    mov rax,[rbp+RM_POS]
    cmp rax,[rbp+RM_END]
    je .metaend
    call DcmReadElem78
    jc RMFail
    mov eax,r10d
    shr eax,16
    cmp eax,2
    jne RMFail
    cmp r10d,0x00020001
    je .version
    cmp r10d,0x00020002
    je .classuid
    cmp r10d,0x00020003
    je .instanceuid
    cmp r10d,0x00020010
    je .transfer
    cmp r10d,0x00020012
    je .impluid
    ; skip only known text metadata (no private or binary payload)
    cmp r11d,'AE'
    je .meta
    cmp r11d,'SH'
    je .meta
    cmp r11d,'UI'
    je .meta
    jmp RMFail
.version:
    cmp r11d,'OB'
    jne RMFail
    cmp r9,2
    jne RMFail
    test byte [r8+1],1
    jz RMFail
    or qword [rbp+RM_P2],1
    jmp .meta
.classuid:
    call DcmUid78
    jc RMFail
    or qword [rbp+RM_P2],2
    jmp .meta
.instanceuid:
    call DcmUid78
    jc RMFail
    or qword [rbp+RM_P2],4
    jmp .meta
.impluid:
    call DcmUid78
    jc RMFail
    or qword [rbp+RM_P2],16
    jmp .meta
.transfer:
    cmp r11d,'UI'
    jne RMFail
    cmp r9,20
    jne RMFail
    lea rax,[DcmExplicitLeUid78]
    mov rdx,[rax]
    cmp [r8],rdx
    jne RMFail
    mov rdx,[rax+8]
    cmp [r8+8],rdx
    jne RMFail
    mov edx,[rax+16]
    cmp [r8+16],edx
    jne RMFail
    or qword [rbp+RM_P2],8
    jmp .meta
.metaend:
    cmp qword [rbp+RM_P2],31
    jne RMFail
    mov rax,[rbp+RM_LEN]
    mov [rbp+RM_END],rax
    mov qword [rbp+RM_P1],0
    mov qword [rbp+RM_P2],0      ; required image fields
    mov qword [rbp+RM_COUNT],0
.dataset:
    cmp qword [rbp+RM_COUNT],4096
    jae RMFail
    inc qword [rbp+RM_COUNT]
    cmp qword [rbp+RM_POS],1048576 ; metadata prefix cap, not pixel payload
    ja RMFail
    call DcmReadElem78
    jc RMFail
    mov eax,r10d
    shr eax,16
    cmp eax,8
    jb RMFail
    cmp eax,0x7fe0
    ja RMFail
    test eax,1                   ; private groups not in supported subset
    jnz RMFail
    cmp r10d,0x7fe00010
    je .pixels
    cmp r10d,0x00280002
    je .samples
    cmp r10d,0x00280004
    je .photo
    cmp r10d,0x00280006
    je .planar
    cmp r10d,0x00280008
    je .frames
    cmp r10d,0x00280010
    je .rows
    cmp r10d,0x00280011
    je .cols
    cmp r10d,0x00280100
    je .alloc
    cmp r10d,0x00280101
    je .stored
    cmp r10d,0x00280102
    je .high
    cmp r10d,0x00280103
    je .repr
    ; no clinical transforms, overlays, VOI/window/rescale, LUT or padding
    cmp r10d,0x00280120
    je RMFail
    cmp r10d,0x00280121
    je RMFail
    mov eax,r10d
    and eax,0xfffffff0
    cmp eax,0x00281050
    je RMFail
    cmp r10d,0x00282000        ; ICC profile
    je RMFail
    cmp r10d,0x20500020        ; Presentation LUT shape
    je RMFail
    mov eax,r10d
    shr eax,16
    and eax,0xff00
    cmp eax,0x6000              ; overlay groups
    je RMFail
    cmp r11d,'OB'
    je RMFail
    cmp r11d,'OW'
    je RMFail
    ; All other bounded, recognized nonsequence VR skipped, never returned.
    jmp .dataset
.samples:
    call DcmUs78
    jc RMFail
    mov [rbp+RM_P3],rax
    or qword [rbp+RM_P2],1
    jmp .dataset
.photo:
    cmp r11d,'CS'
    jne RMFail
    cmp r9,4
    jne .mono
    cmp dword [r8],'RGB '
    jne RMFail
    mov qword [rbp+RM_P4],2
    jmp .photo_ok
.mono:
    cmp r9,12
    jne RMFail
    mov rax,0x4f5248434f4e4f4d ; "MONOCHRO"
    cmp qword [r8],rax
    jne RMFail
    cmp dword [r8+8],'ME1 '
    jne .mono2
    mov qword [rbp+RM_P4],1
    jmp .photo_ok
.mono2:
    cmp dword [r8+8],'ME2 '
    jne RMFail
    mov qword [rbp+RM_P4],0
.photo_ok:
    or qword [rbp+RM_P2],2
    jmp .dataset
.planar:
    call DcmUs78
    jc RMFail
    cmp eax,1
    ja RMFail
    mov [rbp+RM_P5],rax
    or qword [rbp+RM_P2],256
    jmp .dataset
.frames:
    cmp r11d,'IS'
    jne RMFail
    cmp r9,2
    jne RMFail
    cmp word [r8],0x2031        ; "1 "
    jne RMFail
    jmp .dataset
.rows:
    call DcmUs78
    jc RMFail
    mov [rbp+RM_H],rax
    or qword [rbp+RM_P2],4
    jmp .dataset
.cols:
    call DcmUs78
    jc RMFail
    mov [rbp+RM_W],rax
    or qword [rbp+RM_P2],8
    jmp .dataset
.alloc:
    call DcmUs78
    jc RMFail
    mov [rbp+RM_P6],rax
    or qword [rbp+RM_P2],16
    jmp .dataset
.stored:
    call DcmUs78
    jc RMFail
    mov [rbp+RM_P7],rax
    or qword [rbp+RM_P2],32
    jmp .dataset
.high:
    call DcmUs78
    jc RMFail
    mov [rbp+RM_P8],rax
    or qword [rbp+RM_P2],64
    jmp .dataset
.repr:
    call DcmUs78
    jc RMFail
    test eax,eax
    jnz RMFail                  ; unsigned only, no clinical mapping
    or qword [rbp+RM_P2],128
    jmp .dataset
.pixels:
    cmp r11d,'OB'
    je .pixelvr
    cmp r11d,'OW'
    jne RMFail
.pixelvr:
    mov [rbp+RM_AUXA],r11
    mov [rbp+RM_AUXB],r8
    mov [rbp+RM_AUXC],r9
    mov rax,[rbp+RM_POS]
    cmp rax,[rbp+RM_LEN]        ; one pixel element, no trailing data
    jne RMFail
    mov eax,[rbp+RM_P2]
    and eax,255
    cmp eax,255
    jne RMFail
    mov rax,[rbp+RM_W]
    test rax,rax
    jz RMFail
    cmp rax,16384
    ja RMFail
    mov rdx,[rbp+RM_H]
    test rdx,rdx
    jz RMFail
    cmp rdx,16384
    ja RMFail
    imul rax,rdx
    cmp rax,16777216
    ja RMFail
    mov [rbp+RM_COUNT],rax
    cmp qword [rbp+RM_P4],2
    jne .graycheck
    cmp qword [rbp+RM_P3],3
    jne RMFail
    cmp qword [rbp+RM_P6],8
    jne RMFail
    cmp qword [rbp+RM_P7],8
    jne RMFail
    cmp qword [rbp+RM_P8],7
    jne RMFail
    test qword [rbp+RM_P2],256
    jz RMFail                   ; planar mandatory for RGB
    imul rax,3
    jmp .length
.graycheck:
    cmp qword [rbp+RM_P3],1
    jne RMFail
    test qword [rbp+RM_P2],256
    jnz RMFail                   ; planar not present for mono
    mov rdx,[rbp+RM_P6]
    cmp rdx,8
    je .graybits
    cmp rdx,16
    jne RMFail
    cmp qword [rbp+RM_AUXA],'OW'
    jne RMFail
    shl rax,1
.graybits:
    mov rcx,[rbp+RM_P7]
    test rcx,rcx
    jz RMFail
    cmp rcx,rdx
    ja RMFail
    mov rdx,rcx
    dec rdx
    cmp rdx,[rbp+RM_P8]
    jne RMFail
    mov edx,1
    shl edx,cl
    dec edx
    mov [rbp+RM_AUXD],rdx       ; unsigned mask / max
.length:
    mov rdx,rax
    and edx,1
    add rdx,rax
    cmp rdx,[rbp+RM_AUXC]
    jne RMFail
    test al,1
    jz .checked
    mov rcx,[rbp+RM_AUXB]
    cmp byte [rcx+rax],0
    jne RMFail
.checked:
    call RMCheck
    cmp eax,1
    jne RMExit
    mov r8,[rbp+RM_AUXB]
    mov r9,[rbp+RM_OUTCUR]
    mov r10,[rbp+RM_COUNT]
    xor r11d,r11d
    cmp qword [rbp+RM_P4],2
    je .rgb
.gray:
    movzx eax,byte [r8+r11]
    cmp qword [rbp+RM_P6],8
    je .scale
    movzx eax,word [r8+r11*2]
.scale:
    and eax,[rbp+RM_AUXD]
    imul eax,255
    xor edx,edx
    div dword [rbp+RM_AUXD]
    cmp qword [rbp+RM_P4],1
    jne .grayput
    xor eax,255
.grayput:
    imul eax,0x10101
    or eax,0xff000000
    mov [r9+r11*4],eax
    inc r11
    cmp r11,r10
    jb .gray
    jmp RMOk
.rgb:
    cmp qword [rbp+RM_P5],1
    je .separate
.contig:
    movzx eax,byte [r8+2]
    movzx edx,byte [r8+1]
    shl edx,8
    or eax,edx
    movzx edx,byte [r8]
    shl edx,16
    or eax,edx
    or eax,0xff000000
    mov [r9+r11*4],eax
    add r8,3
    inc r11
    cmp r11,r10
    jb .contig
    jmp RMOk
.separate:
    mov rax,r11
    add rax,r10
    movzx edx,byte [r8+rax]
    shl edx,8
    add rax,r10
    movzx eax,byte [r8+rax]
    or eax,edx
    movzx edx,byte [r8+r11]
    shl edx,16
    or eax,edx
    or eax,0xff000000
    mov [r9+r11*4],eax
    inc r11
    cmp r11,r10
    jb .separate
    jmp RMOk

; Parse one explicit VR LE element within RM_END, maintain strictly
; increasing tag order. Returns r10=canonical tag, r11=VR, r8=value
; pointer, r9=even length. No sequences, undefined length or encapsulation.
DcmReadElem78:
    mov rdx,[rbp+RM_POS]
    lea rax,[rdx+8]
    cmp rax,[rbp+RM_END]
    ja .bad
    mov rcx,[rbp+RM_BUF]
    movzx r10d,word [rcx+rdx]
    shl r10d,16
    movzx eax,word [rcx+rdx+2]
    or r10d,eax
    cmp r10,[rbp+RM_P1]
    jbe .bad
    mov [rbp+RM_P1],r10
    movzx r11d,word [rcx+rdx+4]
    cmp r11d,'OB'
    je .long
    cmp r11d,'OW'
    je .long
    cmp r11d,'UC'
    je .long
    cmp r11d,'UR'
    je .long
    cmp r11d,'UT'
    je .long
    lea r8,[DcmShortVr78]
.vr:
    movzx eax,word [r8]
    test eax,eax
    jz .bad
    cmp eax,r11d
    je .short
    add r8,2
    jmp .vr
.short:
    movzx r9d,word [rcx+rdx+6]
    add rdx,8
    jmp .size
.long:
    lea rax,[rdx+12]
    cmp rax,[rbp+RM_END]
    ja .bad
    cmp word [rcx+rdx+6],0
    jne .bad
    mov r9d,[rcx+rdx+8]
    add rdx,12
.size:
    test r9b,1
    jnz .bad
    lea rax,[rdx+r9]
    cmp rax,[rbp+RM_END]
    ja .bad
    mov [rbp+RM_POS],rax
    lea r8,[rcx+rdx]
    clc
    ret
.bad:
    stc
    ret
DcmUs78:
    cmp r11d,'US'
    jne .bad
    cmp r9,2
    jne .bad
    movzx eax,word [r8]
    clc
    ret
.bad:
    stc
    ret
DcmUid78:
    cmp r11d,'UI'
    jne .bad
    cmp r9,2
    jb .bad
    cmp r9,64
    ja .bad
    clc
    ret
.bad:
    stc
    ret
section .data
DcmExplicitLeUid78 db "1.2.840.10008.1.2.1",0
DcmShortVr78 dw 'AE','AS','AT','CS','DA','DS','DT','FD','FL','IS','LO','LT','PN','SH','SL','SS','ST','TM','UI','UL','US',0
section .text
