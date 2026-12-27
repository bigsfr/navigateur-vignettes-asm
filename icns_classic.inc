; Classic Macintosh ICNS RGB representations is32/il32/ih32/it32.
; Only fallback if no PNG representation was selected by DecodeModernTexture.
; RGB raw triples or three channel RLE streams, optional exact 8-bit mask.
; 128x128 it32 requires its documented four zero bytes.
; All chunk lengths validated, duplicate known tags refused, bounded pixels.
section .text
DecodeIcnsClassic:
    push rbp
    mov rbp,rsp
    sub rsp,320
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    cmp rdx,8
    jb .bad
    cmp dword [rcx],'icns'
    jne .bad
    mov eax,[rcx+4]
    bswap eax
    cmp rax,rdx
    jne .bad
    mov rcx,r9
    call BudgetInit
    vpxor ymm0,ymm0,ymm0
    vmovdqu [rbp-96],ymm0        ; four color pointers
    vmovdqu [rbp-128],ymm0       ; four color lengths
    vmovdqu [rbp-160],ymm0       ; four mask pointers
    vzeroupper
    mov rax,[rbp-8]
    add rax,8
    mov [rbp-168],rax
    mov rax,[rbp-16]
    sub rax,8
    mov [rbp-176],rax
    mov dword [rbp-184],4096
.chunk:
    mov rcx,[rbp-168]
    mov rdx,[rbp-176]
    test rdx,rdx
    jz .pick
    dec dword [rbp-184]
    js .bad
    cmp rdx,8
    jb .bad
    mov r9d,[rcx+4]
    bswap r9d
    cmp r9,8
    jb .bad
    cmp r9,rdx
    ja .bad
    mov r8d,[rcx]
    xor r10d,r10d
    xor r11d,r11d
    cmp r8d,'is32'
    je .known
    inc r10d
    cmp r8d,'il32'
    je .known
    inc r10d
    cmp r8d,'ih32'
    je .known
    inc r10d
    cmp r8d,'it32'
    je .known
    mov r11d,1
    xor r10d,r10d
    cmp r8d,'s8mk'
    je .known
    inc r10d
    cmp r8d,'l8mk'
    je .known
    inc r10d
    cmp r8d,'h8mk'
    je .known
    inc r10d
    cmp r8d,'t8mk'
    jne .next
.known:
    lea rax,[rcx+8]
    lea r8,[r9-8]
    test r11d,r11d
    jnz .mask
    cmp qword [rbp-96+r10*8],0
    jne .bad
    test r8,r8
    jz .bad
    mov [rbp-96+r10*8],rax
    mov [rbp-128+r10*8],r8
    jmp .next
.mask:
    cmp qword [rbp-160+r10*8],0
    jne .bad
    lea rdx,[rel IcnsClassicSizes]
    mov edx,[rdx+r10*4]
    imul edx,edx
    cmp r8,rdx
    jne .bad
    mov [rbp-160+r10*8],rax
.next:
    add [rbp-168],r9
    sub [rbp-176],r9
    jmp .chunk
.pick:
    ; Smallest representation >= desired size, otherwise largest below it.
    xor r10d,r10d
    mov dword [rbp-188],-1
    lea r11,[rel IcnsClassicSizes]
.pickloop:
    cmp qword [rbp-96+r10*8],0
    je .picknext
    mov [rbp-188],r10d
    mov eax,[r11+r10*4]
    cmp eax,[rbp-24]
    jae .picked
.picknext:
    inc r10d
    cmp r10d,4
    jb .pickloop
    mov r10d,[rbp-188]
    cmp r10d,-1
    je .bad
.picked:
    mov rax,[rbp-96+r10*8]
    mov rdx,[rbp-128+r10*8]
    cmp r10d,3
    jne .source
    cmp rdx,5
    jb .bad
    cmp dword [rax],0
    jne .bad
    add rax,4
    sub rdx,4
.source:
    mov [rbp-208],rax           ; input cursor
    add rax,rdx
    mov [rbp-216],rax           ; input end
    mov rax,[rbp-160+r10*8]
    mov [rbp-248],rax           ; selected mask or NULL
    mov eax,[r11+r10*4]
    mov [rbp-192],rax
    mov rcx,rax
    imul rcx,rax
    mov [rbp-200],rcx           ; pixels, max 128*128
    mov r9,[rbp-32]
    mov [r9+INF_SRCW],eax
    mov [r9+INF_SRCH],eax
    mov [r9+INF_OUTW],eax
    mov [r9+INF_OUTH],eax
    mov dword [r9+INF_SCALE],1
    mov dword [r9+INF_FMT],'t'
    shl rcx,2
    cmp rcx,[r9+INF_OUTCAP]
    ja .outsmall
    mov rax,[r9+INF_OUTPTR]
    test rax,rax
    jz .outsmall
    mov [rbp-224],rax
    mov rdx,[rbp-200]
    shl rdx,4
    add rdx,[rbp-16]           ; bounded container processing + pixels
    mov rcx,r9
    call BudgetCharge
    test eax,eax
    jz .bad
    mov rax,[rbp-200]
    lea rax,[rax*2+rax]
    mov r10,[rbp-208]
    mov r11,[rbp-216]
    sub r11,r10
    cmp r11,rax
    jne .rle
    mov rcx,[rbp-200]
    mov r9,[rbp-224]
.raw:
    mov al,[r10]
    mov [r9+2],al
    mov al,[r10+1]
    mov [r9+1],al
    mov al,[r10+2]
    mov [r9],al
    add r9,4
    add r10,3
    dec rcx
    jnz .raw
    jmp .alpha
.rle:
    mov dword [rbp-232],2        ; destination R,G,B channel offset
.band:
    mov r11,[rbp-200]           ; pixels remaining in this channel
    mov r9,[rbp-224]
    mov eax,[rbp-232]
    add r9,rax
.command:
    test r11,r11
    jz .banddone
    cmp r10,[rbp-216]
    jae .bad
    movzx ecx,byte [r10]
    inc r10
    test ecx,128
    jnz .repeat
    inc ecx                    ; literal length 1..128
    cmp rcx,r11
    ja .bad
    mov rax,[rbp-216]
    sub rax,r10
    cmp rcx,rax
    ja .bad
    sub r11,rcx
.literal:
    mov al,[r10]
    mov [r9],al
    inc r10
    add r9,4
    dec ecx
    jnz .literal
    jmp .command
.repeat:
    sub ecx,125                ; repeat length 3..130
    cmp rcx,r11
    ja .bad
    cmp r10,[rbp-216]
    jae .bad
    mov al,[r10]
    inc r10
    sub r11,rcx
.rep:
    mov [r9],al
    add r9,4
    dec ecx
    jnz .rep
    jmp .command
.banddone:
    dec dword [rbp-232]
    jns .band
    cmp r10,[rbp-216]          ; exact payload, no ambiguous trailing stream
    jne .bad
.alpha:
    mov rcx,[rbp-200]
    mov r9,[rbp-224]
    mov r10,[rbp-248]
    test r10,r10
    jz .opaque
.maskcopy:
    mov al,[r10]
    mov [r9+3],al
    inc r10
    add r9,4
    dec rcx
    jnz .maskcopy
    jmp .ok
.opaque:
    mov byte [r9+3],255
    add r9,4
    dec rcx
    jnz .opaque
.ok:
    mov eax,1
    leave
    ret
.outsmall:
    mov r9,[rbp-32]
    mov dword [r9+INF_DETAIL],16
    mov eax,2
    leave
    ret
.bad:
    xor eax,eax
    leave
    ret
section .rdata align=4
IcnsClassicSizes: dd 16,32,48,128
section .text
