; PFM, FilmLight FL32 and two-dimensional FITS primary image preview.
; Pure memory, Win64 ABI, no external decoder. Output SDR only.
section .text
RM_ENTRY DecodePfm78,37,'p'
    cmp qword [rbp+RM_LEN],3
    jb RMFail
    mov rcx,[rbp+RM_BUF]
    cmp byte [rcx],'P'
    jne RMFail
    mov qword [rbp+RM_P1],3
    cmp byte [rcx+1],'F'
    je .magic
    cmp byte [rcx+1],'f'
    jne RMFail
    mov qword [rbp+RM_P1],1
.magic:
    mov edx,2
    call FloatEol78
    jc RMFail
    call FloatDim78
    jc RMFail
    mov [rbp+RM_W],rax
    cmp rdx,[rbp+RM_LEN]
    jae RMFail
    cmp byte [rcx+rdx],32
    jne RMFail
    inc rdx
    call FloatDim78
    jc RMFail
    mov [rbp+RM_H],rax
    call FloatEol78
    jc RMFail
    mov qword [rbp+RM_P2],0     ; scale sign: positive BE, negative LE
    cmp rdx,[rbp+RM_LEN]
    jae RMFail
    cmp byte [rcx+rdx],'-'
    jne .plus
    mov qword [rbp+RM_P2],1
    inc rdx
    jmp .scale
.plus:
    cmp byte [rcx+rdx],'+'
    jne .scale
    inc rdx
.scale:
    cmp rdx,[rbp+RM_LEN]
    jae RMFail
    cmp byte [rcx+rdx],'1'      ; only unit scale advertised
    jne RMFail
    inc rdx
    cmp rdx,[rbp+RM_LEN]
    jae RMFail
    cmp byte [rcx+rdx],'.'
    jne .scaleend
    inc rdx
    xor r8d,r8d
.zeros:
    cmp rdx,[rbp+RM_LEN]
    jae RMFail
    cmp byte [rcx+rdx],'0'
    jne .zeroend
    inc rdx
    inc r8d
    cmp r8d,16
    ja RMFail
    jmp .zeros
.zeroend:
    test r8d,r8d
    jz RMFail
.scaleend:
    call FloatEol78
    jc RMFail
    mov [rbp+RM_DATAOFF],rdx
    mov qword [rbp+RM_P3],1     ; bottom up
    jmp FloatBody78
RM_ENTRY DecodeFl3278,38,'l'
    cmp qword [rbp+RM_LEN],16
    jb RMFail
    mov rcx,[rbp+RM_BUF]
    cmp dword [rcx],'FL32'
    jne RMFail
    mov eax,[rcx+4]
    mov [rbp+RM_H],rax
    mov eax,[rcx+8]
    mov [rbp+RM_W],rax
    mov eax,[rcx+12]
    cmp eax,1
    je .channels
    cmp eax,3
    je .channels
    cmp eax,4
    jne RMFail
.channels:
    mov [rbp+RM_P1],rax
    mov qword [rbp+RM_DATAOFF],16
    mov qword [rbp+RM_P2],1     ; LE
    mov qword [rbp+RM_P3],0     ; top down
    jmp FloatBody78
; PFM bounded dimension tokens.
FloatDim78:
    xor eax,eax
    xor r8d,r8d
.next:
    cmp rdx,[rbp+RM_LEN]
    jae .end
    movzx r9d,byte [rcx+rdx]
    sub r9d,'0'
    cmp r9d,9
    ja .end
    inc r8d
    cmp r8d,5
    ja .bad
    imul eax,10
    add eax,r9d
    cmp eax,16384
    ja .bad
    inc rdx
    jmp .next
.end:
    test eax,eax
    jz .bad
    clc
    ret
.bad:
    stc
    ret
FloatEol78:
    cmp rdx,[rbp+RM_LEN]
    jae .bad
    cmp byte [rcx+rdx],13
    jne .lf
    inc rdx
    cmp rdx,[rbp+RM_LEN]
    jae .bad
.lf:
    cmp byte [rcx+rdx],10
    jne .bad
    inc rdx
    clc
    ret
.bad:
    stc
    ret
FloatBody78:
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
    cmp rax,4194304             ; max 4 Mpx (16-byte pixels <=64MiB)
    ja RMFail
    imul rax,[rbp+RM_P1]
    shl rax,2
    add rax,[rbp+RM_DATAOFF]
    cmp rax,[rbp+RM_LEN]
    jne RMFail
    call RMCheck
    cmp eax,1
    jne RMExit
    mov rax,[rbp+RM_W]
    imul rax,[rbp+RM_P1]
    shl rax,2
    mov [rbp+RM_STRIDE],rax
    mov r8,[rbp+RM_BUF]
    add r8,[rbp+RM_DATAOFF]
    mov r9,[rbp+RM_OUTCUR]
    mov r10,[rbp+RM_H]
    cmp qword [rbp+RM_P3],0
    je .row
    mov rax,r10
    dec rax
    imul rax,[rbp+RM_STRIDE]
    add r8,rax
.row:
    mov r11,[rbp+RM_W]
.pixel:
    mov eax,[r8]
    call FloatSample78
    jc RMFail
    cmp qword [rbp+RM_P1],1
    jne .rgb
    imul edx,eax,0x10101
    or edx,0xff000000
    add r8,4
    jmp .write
.rgb:
    shl eax,16
    mov [rbp+RM_TMP],rax
    mov eax,[r8+4]
    call FloatSample78
    jc RMFail
    shl eax,8
    or [rbp+RM_TMP],rax
    mov eax,[r8+8]
    call FloatSample78
    jc RMFail
    or [rbp+RM_TMP],rax
    add r8,12
    cmp qword [rbp+RM_P1],4
    jne .opaque
    mov eax,[r8]
    call FloatSample78
    jc RMFail
    add r8,4
    shl eax,24
    jmp .alpha
.opaque:
    mov eax,0xff000000
.alpha:
    mov edx,[rbp+RM_TMP]
    or edx,eax
.write:
    mov [r9],edx
    add r9,4
    dec r11
    jnz .pixel
    cmp qword [rbp+RM_P3],0
    je .next
    sub r8,[rbp+RM_STRIDE]
    sub r8,[rbp+RM_STRIDE]
.next:
    dec r10
    jnz .row
    jmp RMOk
; IEEE32 -> floor(clamp finite value*255). Refuse NaN/Inf.
FloatSample78:
    cmp qword [rbp+RM_P2],0
    jne .endian
    bswap eax
.endian:
    mov edx,eax
    and edx,0x7f800000
    cmp edx,0x7f800000
    je .bad
    test eax,eax
    js .zero
    cmp eax,0x3f800000
    jae .one
    movd xmm0,eax
    cvtss2sd xmm0,xmm0
    mulsd xmm0,[FloatScale78]
    cvttsd2si eax,xmm0
    clc
    ret
.zero:
    xor eax,eax
    clc
    ret
.one:
    mov eax,255
    clc
    ret
.bad:
    stc
    ret

; FITS SIF single primary image. Header 80-byte ASCII cards, 2880 bytes
; blocks. BITPIX 8 or 16 with unsigned convention BZERO=32768, BSCALE=1.
; Fixed display scale, bottom-up, no scientific/medical interpretation.
RM_ENTRY DecodeFits78,39,'f'
    cmp qword [rbp+RM_LEN],5760
    jb RMFail
    cmp qword [rbp+RM_LEN],67108864
    ja RMFail
    mov rcx,[rbp+RM_BUF]
    mov rax,0x2020454c504d4953  ; "SIMPLE  "
    cmp [rcx],rax
    jne RMFail
    cmp word [rcx+8],0x203d
    jne RMFail
    cmp byte [rcx+29],'T'
    jne RMFail
    mov eax,10
.simple_space:
    cmp eax,29
    jae .simple_tail
    cmp byte [rcx+rax],32
    jne RMFail
    inc eax
    jmp .simple_space
.simple_tail:
    mov eax,30
.simple_comment:
    cmp eax,80
    jae .simple_ok
    cmp byte [rcx+rax],'/'
    je .simple_ok
    cmp byte [rcx+rax],32
    jne RMFail
    inc eax
    jmp .simple_comment
.simple_ok:
    ; Mandatory ordered cards verified; fixed 20-column numeric fields.
    mov rdx,80
    mov rax,0x2020584950544942  ; "BITPIX  "
    cmp [rcx+rdx],rax
    jne RMFail
    call FitsInteger78
    jc RMFail
    cmp eax,8
    je .bitpix
    cmp eax,16
    jne RMFail
.bitpix:
    mov [rbp+RM_P1],rax
    mov rdx,160
    mov rax,0x202020534958414e  ; "NAXIS   "
    cmp [rcx+rdx],rax
    jne RMFail
    call FitsInteger78
    jc RMFail
    cmp eax,2
    jne RMFail
    mov rdx,240
    mov rax,0x202031534958414e  ; "NAXIS1  "
    cmp [rcx+rdx],rax
    jne RMFail
    call FitsInteger78
    jc RMFail
    mov [rbp+RM_W],rax
    mov rdx,320
    mov rax,0x202032534958414e  ; "NAXIS2  "
    cmp [rcx+rdx],rax
    jne RMFail
    call FitsInteger78
    jc RMFail
    mov [rbp+RM_H],rax
    mov qword [rbp+RM_P2],0    ; BZERO absent=0
    mov qword [rbp+RM_COUNT],0 ; flags for scaling keywords
    mov rdx,400
.card:
    cmp rdx,28800
    jae RMFail
    lea rax,[rdx+80]
    cmp rax,[rbp+RM_LEN]
    ja RMFail
    mov rax,[rcx+rdx]
    mov r8,0x2020202020444e45
    cmp rax,r8 ; "END     "
    je .end
    ; Reject duplicate structural cards and unsupported array semantics.
    cmp dword [rcx+rdx],'NAXI'
    je RMFail
    cmp dword [rcx+rdx],'SIMP'
    je RMFail
    cmp dword [rcx+rdx],'BITP'
    je RMFail
    cmp dword [rcx+rdx],'BLAN'
    je RMFail
    cmp dword [rcx+rdx],'GROU'
    je RMFail
    cmp dword [rcx+rdx],'PCOU'
    je RMFail
    cmp dword [rcx+rdx],'GCOU'
    je RMFail
    cmp dword [rcx+rdx],'XTEN'
    je RMFail
    cmp dword [rcx+rdx],'DATA'  ; DATAMIN/MAX etc not applied here
    je RMFail
    mov r8,0x2020454c41435342
    cmp rax,r8 ; "BSCALE  "
    je .bscale
    mov r8,0x2020204f52455a42
    cmp rax,r8 ; "BZERO   "
    jne .nextcard
    test byte [rbp+RM_COUNT],1
    jnz RMFail
    or byte [rbp+RM_COUNT],1
    call FitsInteger78
    jc RMFail
    mov [rbp+RM_P2],rax
    jmp .nextcard
.bscale:
    test byte [rbp+RM_COUNT],2
    jnz RMFail
    or byte [rbp+RM_COUNT],2
    call FitsInteger78
    jc RMFail
    cmp eax,1
    jne RMFail
.nextcard:
    add rdx,80
    jmp .card
.end:
    ; END card rest blanks and entire padding valid.
    mov [rbp+RM_POS],rdx
    lea rax,[rdx+80+2879]
    xor edx,edx
    mov r8d,2880
    div r8
    imul rax,2880
    cmp rax,[rbp+RM_LEN]
    ja RMFail
    mov [rbp+RM_DATAOFF],rax
    ; Every header character prior to END printable ASCII, strict pad.
    xor edx,edx
.ascii:
    cmp rdx,[rbp+RM_POS]
    jae .pad
    movzx eax,byte [rcx+rdx]
    sub eax,32
    cmp eax,94
    ja RMFail
    inc rdx
    jmp .ascii
.pad:
    add rdx,8
.padbyte:
    cmp rdx,[rbp+RM_DATAOFF]
    jae .dims
    cmp byte [rcx+rdx],32
    jne RMFail
    inc rdx
    jmp .padbyte
.dims:
    cmp qword [rbp+RM_P1],8
    jne .unsigned16
    cmp qword [rbp+RM_P2],0
    jne RMFail
    mov qword [rbp+RM_P3],1
    jmp .count
.unsigned16:
    cmp qword [rbp+RM_P2],32768
    jne RMFail
    mov qword [rbp+RM_P3],2
.count:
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
    imul rax,[rbp+RM_P3]
    add rax,[rbp+RM_DATAOFF]
    mov [rbp+RM_END],rax
    add rax,2879
    xor edx,edx
    mov r8d,2880
    div r8
    imul rax,2880
    cmp rax,[rbp+RM_LEN]       ; one primary only
    jne RMFail
    mov rdx,[rbp+RM_END]
.datapad:
    cmp rdx,rax
    jae .checked
    cmp byte [rcx+rdx],0
    jne RMFail
    inc rdx
    jmp .datapad
.checked:
    call RMCheck
    cmp eax,1
    jne RMExit
    mov rax,[rbp+RM_W]
    imul rax,[rbp+RM_P3]
    mov [rbp+RM_STRIDE],rax
    mov r8,[rbp+RM_END]
    add r8,[rbp+RM_BUF]
    sub r8,rax
    mov r9,[rbp+RM_OUTCUR]
    mov r10,[rbp+RM_H]
.row:
    mov r11,[rbp+RM_W]
.pixel:
    movzx eax,byte [r8]
    cmp qword [rbp+RM_P3],1
    je .gray
    movzx eax,word [r8]
    xchg al,ah
    xor eax,0x8000              ; signed + BZERO 32768
    mov edx,eax
    shr eax,8
    cmp dl,al
    sbb eax,0                   ; floor(v/257)
.gray:
    imul edx,eax,0x10101
    or edx,0xff000000
    mov [r9],edx
    add r9,4
    add r8,[rbp+RM_P3]
    dec r11
    jnz .pixel
    sub r8,[rbp+RM_STRIDE]
    sub r8,[rbp+RM_STRIDE]
    dec r10
    jnz .row
    jmp RMOk
; FITS standard fixed value field columns 11..30, unsigned integer.
; Optional blank then slash-comment after value field; preserve rdx.
FitsInteger78:
    cmp word [rcx+rdx+8],0x203d
    jne .bad
    lea r8,[rdx+10]
    lea r9,[rdx+30]
.skip:
    cmp r8,r9
    jae .bad
    cmp byte [rcx+r8],32
    jne .digits
    inc r8
    jmp .skip
.digits:
    xor eax,eax
    xor r10d,r10d
.next:
    cmp r8,r9
    jae .tail
    movzx r11d,byte [rcx+r8]
    sub r11d,'0'
    cmp r11d,9
    ja .bad
    inc r10d
    cmp r10d,5
    ja .bad
    imul eax,10
    add eax,r11d
    inc r8
    jmp .next
.tail:
    test r10d,r10d
    jz .bad
    ; Remaining columns must be spaces or slash comment.
    lea r9,[rdx+80]
.after:
    cmp r8,r9
    jae .ok
    cmp byte [rcx+r8],'/'
    je .ok
    cmp byte [rcx+r8],32
    jne .bad
    inc r8
    jmp .after
.ok:
    clc
    ret
.bad:
    stc
    ret
section .data
align 8
FloatScale78 dq 255.0
section .text
