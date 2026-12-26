; C64 monochrome HBM, C128 VBM v2 and v3, Amica Paint canonical RLE.
; No 6502 code execution. Win64 decode ABI. Data-only exact size checks.
section .text
DecodeCommodore77:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov [rbp-40],rsi
    mov [rbp-48],rdi
    mov [rbp-56],rbx
    mov dword [r9+INF_DETAIL],74+256*80
    cmp rdx,8
    jb .bad
    mov eax,[rcx]
    and eax,0xffffff
    cmp eax,0xcb4d42
    je .vbm
    mov rax,[rbp+48] ; extension provided by DecodeViaDecoder
    test rax,rax
    jz .bad
    cmp byte [rax],0
    je .bad
    cmp byte [rax+1],0
    je .bad
    cmp byte [rax+2],0
    je .bad
    mov eax,[rax] ; extension >=3, null-terminated
    or eax,0x00202020
    cmp eax,0x00693470 ; p4i
    je .p4i82
    cmp eax,0x00343670 ; p64
    je .picasso
    cmp eax,0x00696d61 ; ami
    jne .hbmext
    cmp word [rcx],0x4000
    jne .bad
    ; Amica canonical load header and RLE terminator, .ami route only.
    cmp rdx,30777
    ja .bad
    cmp word [rcx+rdx-2],0x00c2
    jne .bad
    mov qword [r9+INF_WORKNEED],10259
    cmp qword [r9+INF_WORKSIZE],10259
    jb .worksmall
    mov rdi,[r9+INF_WORKPTR]
    test rdi,rdi
    jz .worksmall
    mov word [rdi],0x6000
    add rdi,2
    lea rsi,[rcx+2]
    lea rbx,[rcx+rdx-2]
    xor r10d,r10d
.alit:
    cmp rsi,rbx
    je .aend
    movzx eax,byte [rsi]
    inc rsi
    mov ecx,1
    cmp al,0xc2
    jne .arun
    lea rdx,[rsi+2]
    cmp rdx,rbx
    ja .bad
    movzx ecx,byte [rsi]
    test ecx,ecx
    jz .bad
    mov al,[rsi+1]
    add rsi,2
.arun:
    add r10d,ecx
    cmp r10d,10257
    ja .bad
    rep stosb
    jmp .alit
.aend:
    cmp r10d,10257
    jne .bad
    ; Existing tested palette/render path, rotation table not displayed.
    mov r9,[rbp-32]
    mov rcx,[r9+INF_WORKPTR]
    mov edx,10003
    mov r8,[rbp-24]
    call DecodeRetroKoalaNative
    jmp .ret
.p4i82:
    ; Standard Plus/4 bitmap / Multi Botticelli, data-only load address.
    cmp rdx,10050
    jne .bad
    cmp word [rcx],0x1800
    je .ted_address
    cmp word [rcx],0x7800
    jne .bad
.ted_address:
    mov dword [rbp-116],0
    cmp dword [rcx+1020],'MULT'
    jne .ted_setup
    cmp word [rcx],0x7800
    jne .bad
    mov dword [rbp-116],1
.ted_setup:
    mov dword [rbp-64],320
    mov dword [rbp-68],200
    call .setup
    cmp eax,1
    jne .ret
    mov rsi,[rbp-8]
    mov rdi,[r9+INF_OUTPTR]
    ; The global register colours are nibble-swapped in the file.
    lea rbx,[TedPalette82]
    movzx eax,byte [rsi+1025]
    ror al,4
    and eax,127
    mov eax,[rbx+rax*4]
    mov [rbp-128],eax
    movzx eax,byte [rsi+1024]
    ror al,4
    and eax,127
    mov eax,[rbx+rax*4]
    mov [rbp-132],eax
    xor r11d,r11d             ; screen row
.ted_row:
    mov r10d,r11d
    shr r10d,3
    imul r10d,40
    lea eax,[r10+40]
    mov [rbp-112],eax        ; end cell index of current character row
.ted_cell:
    movzx edx,byte [rsi+r10+2]
    movzx eax,byte [rsi+r10+1026]
    mov r8d,edx
    and r8d,7
    shl r8d,4
    mov ecx,eax
    shr ecx,4
    or r8d,ecx              ; cell attribute 1
    and edx,0x70
    and eax,15
    or edx,eax              ; cell attribute 0
    lea rbx,[TedPalette82]
    mov r8d,[rbx+r8*4]
    mov edx,[rbx+rdx*4]
    mov [rbp-140],r8d       ; selector 1 (both modes)
    cmp dword [rbp-116],0
    jne .ted_multi_palette
    mov [rbp-144],edx       ; selector 0 (hires)
    jmp .ted_bitmap
.ted_multi_palette:
    mov eax,[rbp-128]
    mov [rbp-144],eax       ; shared background 0
    mov [rbp-136],edx       ; selector 2
    ; selector 3 already in its local slot at -132.
.ted_bitmap:
    mov eax,r11d
    and eax,7
    lea eax,[r10*8+rax+2050]
    movzx ebx,byte [rsi+rax]
    cmp dword [rbp-116],0
    jne .ted_multi_pixels
    mov ecx,8
.ted_hi_pixel:
    xor eax,eax
    shl bl,1
    adc eax,0
    mov eax,[rbp+rax*4-144]
    stosd
    dec ecx
    jnz .ted_hi_pixel
    jmp .ted_cell_next
.ted_multi_pixels:
    mov ecx,4
.ted_pair:
    mov eax,ebx
    shr eax,6
    and eax,3
    shl bl,2
    mov eax,[rbp+rax*4-144]
    stosd
    stosd
    dec ecx
    jnz .ted_pair
.ted_cell_next:
    inc r10d
    cmp r10d,[rbp-112]
    jb .ted_cell
    inc r11d
    cmp r11d,200
    jb .ted_row
    jmp .ok
.picasso:
    cmp rdx,10050
    jne .bad
    cmp word [rcx],0x1800
    jne .bad
    mov qword [r9+INF_WORKNEED],10003
    cmp qword [r9+INF_WORKSIZE],10003
    jb .worksmall
    mov rdi,[r9+INF_WORKPTR]
    test rdi,rdi
    jz .worksmall
    mov word [rdi],0x6000
    add rdi,2
    lea rsi,[rcx+2050]
    mov ecx,8000
    rep movsb
    mov rsi,[rbp-8]
    add rsi,1026
    mov ecx,1000
    rep movsb
    mov rsi,[rbp-8]
    add rsi,2
    mov ecx,1000
    rep movsb
    mov rsi,[rbp-8]
    mov al,[rsi+2049] ; bg offset verified using RECOIL
    stosb
    mov rcx,[r9+INF_WORKPTR]
    mov edx,10003
    mov r8,[rbp-24]
    call DecodeRetroKoalaNative
    jmp .ret
.hbmext:
    cmp eax,0x006d6268 ; hbm
    je .hbm
    cmp eax,0x00726968 ; hir
    je .hbm
    cmp eax,0x00697068 ; hpi
    je .hbm
    cmp eax,0x00736766 ; fgs
    jne .bad
.hbm:
    cmp rdx,8002
    jne .bad
    cmp word [rcx],0x2000
    jne .bad
    mov r10d,320
    mov r11d,200
    mov [rbp-64],r10d
    mov [rbp-68],r11d
    call .setup
    cmp eax,1
    jne .ret
    mov rsi,[rbp-8]
    add rsi,2
    mov rdi,[r9+INF_OUTPTR]
    xor r11d,r11d ; y
.hrow:
    mov eax,r11d
    and eax,7
    mov r10d,r11d
    shr r10d,3
    imul r10d,320
    add r10d,eax
    xor ebx,ebx ; x bytes
.hbyte:
    movzx edx,byte [rsi+r10]
    mov ecx,8
.hbit:
    add dl,dl
    sbb eax,eax
    or eax,0xff000000
    stosd
    dec ecx
    jnz .hbit
    add r10d,8
    inc ebx
    cmp ebx,40
    jb .hbyte
    inc r11d
    cmp r11d,200
    jb .hrow
    jmp .ok
.vbm:
    movzx eax,byte [rcx+3]
    cmp eax,2
    je .v2
    cmp eax,3
    jne .bad
    cmp rdx,18
    jb .bad
    cmp word [rcx+14],0
    jne .bad
    movzx eax,word [rcx+16]
    xchg al,ah
    add eax,18
    cmp rax,rdx
    ja .bad
    mov [rbp-72],eax
    movzx eax,byte [rcx+8]
    cmp eax,1
    ja .bad
    mov [rbp-76],eax
    mov dword [rbp-80],0
    jmp .vcommon
.v2:
    mov dword [rbp-72],8
    mov dword [rbp-76],0
    mov dword [rbp-80],-1 ; bits inverted
.vcommon:
    movzx eax,word [rcx+4]
    xchg al,ah
    mov [rbp-64],eax
    movzx eax,word [rcx+6]
    xchg al,ah
    mov [rbp-68],eax
    call .setup
    cmp eax,1
    jne .ret
    mov eax,[rbp-64]
    add eax,7
    shr eax,3
    mov [rbp-84],eax
    mov eax,[rbp-84]
    mov ecx,[rbp-68]
    imul rax,rcx
    mov [rbp-96],rax
    mov rsi,[rbp-8]
    mov ecx,[rbp-72]
    add rsi,rcx
    mov rbx,[rbp-8]
    add rbx,[rbp-16]
    cmp dword [rbp-76],1
    je .rle
    mov rdx,rbx
    sub rdx,rsi
    cmp rdx,rax
    jne .bad
    jmp .render
.rle:
    mov [r9+INF_WORKNEED],rax
    cmp [r9+INF_WORKSIZE],rax
    jb .worksmall
    mov rdi,[r9+INF_WORKPTR]
    test rdi,rdi
    jz .worksmall
    ; Codes are a set of five unique values; reject ambiguous header.
    mov rdx,[rbp-8]
    xor r10d,r10d
.codes:
    movzx eax,byte [rdx+r10+9]
    lea ecx,[r10+1]
.cmpcodes:
    cmp ecx,5
    jae .nextcode
    cmp al,[rdx+rcx+9]
    je .bad
    inc ecx
    jmp .cmpcodes
.nextcode:
    inc r10d
    cmp r10d,5
    jb .codes
    mov r10,[rbp-96]
.rnext:
    cmp rsi,rbx
    je .rend
    movzx eax,byte [rsi]
    inc rsi
    mov ecx,1
    cmp al,[rdx+9]
    je .general
    cmp al,[rdx+10]
    je .zero
    cmp al,[rdx+11]
    je .ones
    cmp al,[rdx+12]
    je .twozero
    cmp al,[rdx+13]
    jne .run
    mov al,255
    mov ecx,2
    jmp .run
.twozero:
    xor eax,eax
    mov ecx,2
    jmp .run
.zero:
    xor eax,eax
    jmp .count
.ones:
    mov al,255
    jmp .count
.general:
    cmp rsi,rbx
    jae .bad
    mov al,[rsi]
    inc rsi
.count:
    cmp rsi,rbx
    jae .bad
    movzx ecx,byte [rsi]
    inc rsi
    test ecx,ecx
    jz .bad
.run:
    cmp rcx,r10
    ja .bad
    sub r10,rcx
    rep stosb
    jmp .rnext
.rend:
    test r10,r10
    jnz .bad
    mov rsi,[r9+INF_WORKPTR]
.render:
    mov rdi,[r9+INF_OUTPTR]
    mov r11d,[rbp-68]
.vrow:
    mov r10d,[rbp-64]
    mov rbx,rsi
.vbyte:
    mov dl,[rbx]
    xor edx,[rbp-80]
    inc rbx
    mov ecx,8
.vbit:
    add dl,dl
    sbb eax,eax
    or eax,0xff000000
    stosd
    dec r10d
    jz .rowdone
    dec ecx
    jnz .vbit
    jmp .vbyte
.rowdone:
    mov eax,[rbp-84]
    add rsi,rax
    dec r11d
    jnz .vrow
.ok:
    mov eax,1
    jmp .ret
.setup:
    mov eax,[rbp-64]
    mov edx,[rbp-68]
    test eax,eax
    jz .setbad
    test edx,edx
    jz .setbad
    cmp eax,16384
    ja .setbad
    cmp edx,16384
    ja .setbad
    mov [r9+INF_SRCW],eax
    mov [r9+INF_OUTW],eax
    mov [r9+INF_SRCH],edx
    mov [r9+INF_OUTH],edx
    mov dword [r9+INF_SCALE],1
    mov dword [r9+INF_FMT],'C'
    imul rax,rdx
    cmp rax,67108864
    ja .setbad
    shl rax,2
    cmp [r9+INF_OUTCAP],rax
    jb .setcap
    cmp qword [r9+INF_OUTPTR],0
    je .setcap
    mov [rbp-104],rax
    mov rcx,r9
    sub rsp,40
    call BudgetInit
    mov rcx,[rbp-32]
    mov rdx,[rbp-104]
    add rdx,[rbp-16]
    call BudgetCharge
    add rsp,40
    mov r9,[rbp-32]
    ret
.setcap:
    mov byte [r9+INF_DETAIL],16
    mov eax,2
    ret
.setbad:
    xor eax,eax
    ret
.worksmall:
    mov byte [r9+INF_DETAIL],17
    mov eax,3
    jmp .ret
.bad:
    xor eax,eax
.ret:
    mov rsi,[rbp-40]
    mov rdi,[rbp-48]
    mov rbx,[rbp-56]
    leave
    ret

section .rodata
align 4
; PAL preview palette calculated from documented TED voltages / hue phases.
TedPalette82:
    dd 0xff000000,0xff242424,0xff4f1213,0xff003736,0xff470a53,0xff003f00,0xff1b1b70,0xff2e2e00
    dd 0xff461d00,0xff3c2500,0xff193900,0xff500d2e,0xff003c1e,0xff0a2662,0xff350e6c,0xff0d3d00
    dd 0xff000000,0xff323232,0xff5d2021,0xff084444,0xff551761,0xff0c4d0c,0xff28287e,0xff3c3c00
    dd 0xff542a01,0xff493300,0xff274600,0xff5d1a3c,0xff074a2b,0xff183370,0xff431b7a,0xff1a4b00
    dd 0xff000000,0xff404040,0xff6a2d2e,0xff155251,0xff63256e,0xff1a5b1a,0xff36368b,0xff4a4900
    dd 0xff62380f,0xff574100,0xff345400,0xff6b2849,0xff145739,0xff26417e,0xff512987,0xff285900
    dd 0xff000000,0xff525252,0xff7c4040,0xff276463,0xff753781,0xff2c6d2c,0xff48489e,0xff5c5c06
    dd 0xff744a21,0xff695310,0xff476607,0xff7d3a5b,0xff27694b,0xff385390,0xff633b99,0xff3a6b11
    dd 0xff000000,0xff767676,0xffa16465,0xff4c8988,0xff995ca5,0xff509151,0xff6d6dc2,0xff80802b
    dd 0xff986f46,0xff8d7735,0xff6b8b2b,0xffa25e80,0xff4b8e70,0xff5c78b4,0xff8760be,0xff5f8f35
    dd 0xff000000,0xff929292,0xffbc7f80,0xff67a4a3,0xffb577c0,0xff6cac6c,0xff8888dd,0xff9c9b46
    dd 0xffb48a61,0xffa99350,0xff86a647,0xffbd7a9b,0xff66a98b,0xff7793d0,0xffa37bd9,0xff7aaa51
    dd 0xff000000,0xffbfbfbf,0xffeaadae,0xff95d2d1,0xffe2a4ee,0xff99da9a,0xffb5b6ff,0xffc9c974
    dd 0xffe1b78e,0xffd6c07d,0xffb4d474,0xffeba7c9,0xff94d7b8,0xffa5c1fd,0xffd0a9ff,0xffa8d87e
    dd 0xff000000,0xffffffff,0xffffedee,0xffd5ffff,0xffffe4ff,0xffd9ffd9,0xfff5f5ff,0xffffffb3
    dd 0xfffff7ce,0xffffffbd,0xfff4ffb4,0xffffe7ff,0xffd4fff8,0xffe5ffff,0xffffe8ff,0xffe7ffbe
section .text
