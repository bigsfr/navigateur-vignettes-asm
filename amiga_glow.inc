; GlowIcons (OS3.5) FORM ICON at the exact end of a parsed DiskObject.
; Normal state's IMAG, own palette, exact RGB, transparent pen per flags.
; Optional selected image is skipped structurally, never rendered.
; Return -1 means no supported extension identified; fall back to classic.
RAGlowIcon:
    mov rsi,[rbp+RA_BUF]
    mov rdi,[rbp+RA_LEN]
    cmp rdi,78
    jb .absent
    cmp rdi,8388608 ; bound metadata/chunk walking independently of raster dimensions
    ja .absent
    add rdi,rsi
    cmp byte [rsi+47],1
    ja .absent
    mov qword [rbp+RA_INFOPOS],0 ; start of validated ToolTypes array
    mov qword [rbp+RA_UNIT],0
    add rsi,78
    mov rcx,[rbp+RA_BUF]
    cmp dword [rcx+66],0
    je .normal
    lea rax,[rsi+56]
    cmp rax,rdi
    ja .absent
    mov rsi,rax
.normal:
    cmp dword [rcx+22],0
    je .selected
    call .skipClassic
    jc .absent
.selected:
    mov rcx,[rbp+RA_BUF]
    cmp dword [rcx+26],0
    je .default
    call .skipClassic
    jc .absent
.default:
    mov rcx,[rbp+RA_BUF]
    cmp dword [rcx+50],0
    je .types
    call .skipText
    jc .absent
.types:
    mov rcx,[rbp+RA_BUF]
    cmp dword [rcx+54],0
    je .window
    lea rax,[rsi+4]
    cmp rax,rdi
    ja .absent
    mov r8d,[rsi]
    bswap r8d
    add rsi,4
    cmp r8d,4
    jb .absent
    test r8b,3
    jnz .absent
    shr r8d,2
    dec r8d
    cmp r8d,65535
    ja .absent
    mov [rbp+RA_INFOPOS],rsi
    mov [rbp+RA_UNIT],r8
.typeloop:
    test r8d,r8d
    jz .window
    call .skipText
    jc .absent
    dec r8d
    jmp .typeloop
.window:
    mov rcx,[rbp+RA_BUF]
    cmp dword [rcx+70],0
    je .drawer2
    call .skipText
    jc .absent
.drawer2:
    mov rcx,[rbp+RA_BUF]
    cmp dword [rcx+66],0
    je .form
    cmp byte [rcx+47],1
    jne .form
    lea rax,[rsi+6]
    cmp rax,rdi
    ja .absent
    mov rsi,rax
.form:
    lea rax,[rsi+12]
    cmp rax,rdi
    ja .noform
    cmp dword [rsi],'FORM'
    jne .noform
    cmp dword [rsi+8],'ICON'
    jne .noform
    mov eax,[rsi+4]
    bswap eax
    cmp eax,4
    jb .bad
    lea rax,[rsi+rax+8]
    cmp rax,rdi
    jne .unsupported ; strict FORM at EOF; alternate trailing layout not certified
    mov rdi,rax
    add rsi,12
    mov qword [rbp+RA_BMHD],0 ; FACE data
    mov qword [rbp+RA_BODY],0 ; IMAG data
    mov qword [rbp+RA_BODYSZ],0
.scan:
    cmp rsi,rdi
    je .ready
    lea rax,[rsi+8]
    cmp rax,rdi
    ja .bad
    mov ecx,[rsi+4]
    bswap ecx
    lea rdx,[rax+rcx]
    cmp rdx,rdi
    ja .bad
    test cl,1
    jz .bounded
    inc rdx
    cmp rdx,rdi
    ja .bad
.bounded:
    cmp dword [rsi],'FACE'
    je .face
    cmp dword [rsi],'IMAG'
    je .imag
    cmp dword [rsi],'ARGB'
    je .argb
    jmp .next
.face:
    cmp qword [rbp+RA_BMHD],0
    jne .bad
    cmp ecx,6
    jb .bad
    mov [rbp+RA_BMHD],rax
    jmp .next
.argb:
    cmp ecx,18
    jb .bad
    cmp qword [rbp+RA_ABIT],0
    jne .next
    mov [rbp+RA_ABIT],rax
    mov [rbp+RA_ABITSZ],rcx
    jmp .next
.imag:
    cmp ecx,10
    jb .bad
    cmp qword [rbp+RA_BODY],0
    jne .next
    mov [rbp+RA_BODY],rax
    mov [rbp+RA_BODYSZ],rcx
.next:
    mov rsi,rdx
    jmp .scan
.ready:
    mov rsi,[rbp+RA_BMHD]
    test rsi,rsi
    jz .bad
    movzx eax,byte [rsi]
    inc eax
    mov [rbp+RA_W],rax
    movzx edx,byte [rsi+1]
    inc edx
    mov [rbp+RA_H],rdx
    imul rax,rdx
    mov [rbp+RA_TOTALPX],rax
    cmp qword [rbp+RA_ABIT],0
    jne RAGlowArgb
    mov rsi,[rbp+RA_BODY]
    test rsi,rsi
    jz .unsupported
    movzx eax,byte [rsi+1]
    inc eax
    mov [rbp+RA_PALCNT],rax
    movzx edx,byte [rsi+2]
    test edx,2
    jz .unsupported
    test edx,0xfc
    jnz .unsupported
    and edx,1
    mov [rbp+RA_MASKING],rdx
    movzx eax,byte [rsi]
    mov [rbp+RA_TRANS],rax
    cmp qword [rbp+RA_MASKING],0
    je .flagsok
    cmp rax,[rbp+RA_PALCNT]
    jae .bad
.flagsok:
    movzx eax,byte [rsi+3]
    cmp eax,1
    ja .unsupported
    mov [rbp+RA_COMP],rax
    movzx eax,byte [rsi+4]
    cmp eax,1
    ja .unsupported
    mov [rbp+RA_LAYOUT],rax
    movzx ecx,byte [rsi+5]
    test ecx,ecx
    jz .bad
    cmp ecx,8
    ja .bad
    mov [rbp+RA_PLANES],rcx
    mov eax,1
    shl eax,cl
    cmp rax,[rbp+RA_PALCNT]
    jb .bad
    movzx eax,word [rsi+6]
    rol ax,8
    inc eax
    mov [rbp+RA_VIDEOSZ],rax
    movzx edx,word [rsi+8]
    rol dx,8
    inc edx
    mov [rbp+RA_PALSZ],rdx
    lea rax,[rax+rdx+10]
    cmp rax,[rbp+RA_BODYSZ]
    jne .bad
    mov rax,[rbp+RA_TOTALPX]
    cmp qword [rbp+RA_COMP],0
    jne .imgsizeok
    cmp rax,[rbp+RA_VIDEOSZ]
    jne .bad
.imgsizeok:
    mov rax,[rbp+RA_PALCNT]
    lea rax,[rax+rax*2]
    cmp qword [rbp+RA_LAYOUT],0
    jne .palsizeok
    cmp rax,[rbp+RA_PALSZ]
    jne .bad
.palsizeok:
    add rax,[rbp+RA_TOTALPX]
    mov [rbp+RA_WORK],rax
    call RACheck
    cmp eax,1
    jne .ret
    ; enough budget for at most 2 streams of <= 65536 input bytes each
    mov rdx,[rbp+RA_BODYSZ]
    shl rdx,3
    add rdx,[rbp+RA_TOTALPX]
    call RACharge
    test eax,eax
    jz .bad
    mov rcx,[rbp+RA_INFO]
    mov rdi,[rcx+INF_WORKPTR]
    mov [rbp+RA_INDICES],rdi
    mov rsi,[rbp+RA_BODY]
    add rsi,10
    mov r8,[rbp+RA_TOTALPX]
    mov r9,[rbp+RA_VIDEOSZ]
    cmp qword [rbp+RA_COMP],0
    je .copyImg
    mov rax,[rbp+RA_PLANES]
    mov [rbp+RA_DATABITS],rax
    call RAGlowExpand
    test eax,eax
    jz .bad
    jmp .pal
.copyImg:
    mov rcx,r8
    rep movsb
.pal:
    mov rdi,[rbp+RA_INDICES]
    add rdi,[rbp+RA_TOTALPX]
    mov [rbp+RA_PALETTE],rdi
    mov rsi,[rbp+RA_BODY]
    add rsi,10
    add rsi,[rbp+RA_VIDEOSZ]
    mov rax,[rbp+RA_PALCNT]
    lea r8,[rax+rax*2]
    mov r9,[rbp+RA_PALSZ]
    cmp qword [rbp+RA_LAYOUT],0
    je .copyPal
    mov qword [rbp+RA_DATABITS],8
    call RAGlowExpand
    test eax,eax
    jz .bad
    jmp .pixels
.copyPal:
    mov rcx,r8
    rep movsb
.pixels:
    mov rcx,[rbp+RA_INFO]
    mov rdi,[rcx+INF_OUTPTR]
    mov rsi,[rbp+RA_INDICES]
    mov r11,[rbp+RA_PALETTE]
    mov r10,[rbp+RA_TOTALPX]
.pixel:
    movzx ecx,byte [rsi]
    inc rsi
    cmp rcx,[rbp+RA_PALCNT]
    jae .bad
    cmp qword [rbp+RA_MASKING],0
    je .opaque
    cmp rcx,[rbp+RA_TRANS]
    je .transparent
.opaque:
    lea rcx,[rcx+rcx*2]
    movzx eax,byte [r11+rcx]
    shl eax,8
    mov al,[r11+rcx+1]
    shl eax,8
    mov al,[r11+rcx+2]
    or eax,0xff000000
    jmp .put
.transparent:
    xor eax,eax
.put:
    stosd
    dec r10
    jnz .pixel
    mov eax,1
.ret:
    ret
.noform:
    cmp qword [rbp+RA_INFOPOS],0
    je .absent
    call RANewIcon
    ret
.absent:
    mov eax,-1
    ret
.unsupported:
    mov eax,4
    ret
.bad:
    xor eax,eax
    ret

; Skip serialized classic planar image by arithmetic, without dereference.
.skipClassic:
    lea rax,[rsi+20]
    cmp rax,rdi
    ja .skipbad
    cmp dword [rsi+16],0
    jne .skipbad
    movzx eax,word [rsi+4]
    rol ax,8
    test ax,ax
    jle .skipbad
    add eax,15
    shr eax,4
    shl eax,1
    movzx edx,word [rsi+6]
    rol dx,8
    test dx,dx
    jle .skipbad
    imul rax,rdx
    movzx edx,word [rsi+8]
    rol dx,8
    cmp edx,1
    jb .skipbad
    cmp edx,8
    ja .skipbad
    imul rax,rdx
    lea rax,[rsi+rax+20]
    cmp rax,rdi
    ja .skipbad
    mov rsi,rax
    clc
    ret
.skipText:
    lea rax,[rsi+4]
    cmp rax,rdi
    ja .skipbad
    mov eax,[rsi]
    bswap eax
    test eax,eax
    jz .skipbad
    lea rax,[rsi+rax+4]
    cmp rax,rdi
    ja .skipbad
    cmp byte [rax-1],0
    jne .skipbad
    mov rsi,rax
    clc
    ret
.skipbad:
    stc
    ret

; MSB-first PackBits, run units 1..8 bits. rsi=input, rdi=output,
; r8=expected bytes, r9=stored bytes; depth at RA_DATABITS.
RAGlowExpand:
    mov [rbp+RA_COUNT],r8
    lea r11,[r9*8]
    xor r10d,r10d
.next:
    cmp qword [rbp+RA_COUNT],0
    je .done
    mov ecx,8
    call .read
    jc .bad
    cmp eax,128
    je .next
    ja .repeat
    inc eax
    cmp rax,[rbp+RA_COUNT]
    ja .bad
    sub [rbp+RA_COUNT],rax
    mov [rbp+RA_TMP],rax
.lit:
    mov ecx,[rbp+RA_DATABITS]
    call .read
    jc .bad
    stosb
    dec qword [rbp+RA_TMP]
    jnz .lit
    jmp .next
.repeat:
    neg eax
    add eax,257
    cmp rax,[rbp+RA_COUNT]
    ja .bad
    sub [rbp+RA_COUNT],rax
    mov [rbp+RA_TMP],rax
    mov ecx,[rbp+RA_DATABITS]
    call .read
    jc .bad
    mov rcx,[rbp+RA_TMP]
    rep stosb
    jmp .next
.done:
    ; final partially-used byte only; extra whole bytes are malformed
    sub r11,r10
    cmp r11,8
    jae .bad
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret
.read:
    xor eax,eax
.readbit:
    cmp r10,r11
    jae .eof
    mov rdx,r10
    shr rdx,3
    movzx r8d,byte [rsi+rdx]
    mov edx,r10d
    not edx
    and edx,7
    bt r8d,edx
    adc eax,eax
    inc r10
    dec ecx
    jnz .readbit
    clc
    ret
.eof:
    stc
    ret

%include "amiga_newicon.inc"

%include "amiga_icon_argb.inc"
