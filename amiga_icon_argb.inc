; OS4 ARGB chunk in FORM ICON. Reuse project's strict raw DEFLATE
; with exact consumed length (not PSP's legacy zlib fallback).
; Independently validate RFC1950 header and Adler-32. No external lib.
RAGlowArgb:
    mov rsi,[rbp+RA_ABIT]
    cmp dword [rsi],0x01000000 ; ztype 1, big endian
    jne .unsupported
    cmp word [rsi+8],0
    jne .unsupported
    mov eax,[rsi+4]
    bswap eax
    inc rax
    cmp rax,8
    jb .bad
    cmp rax,524288 ; bound pathological compressed streams for <=256x256
    ja .unsupported
    mov rdx,[rbp+RA_TOTALPX]
    shl rdx,3
    add rdx,1024 ; compressed length also bounded relative to decoded bytes
    cmp rax,rdx
    ja .unsupported
    mov [rbp+RA_VIDEOSZ],rax
    add rax,10
    cmp rax,[rbp+RA_ABITSZ]
    jne .bad
    movzx eax,byte [rsi+10]
    mov edx,eax
    and eax,15
    cmp eax,8
    jne .bad
    cmp edx,0x78
    ja .bad
    test byte [rsi+11],0x20    ; preset dictionaries unsupported
    jnz .unsupported
    movzx eax,word [rsi+10]
    rol ax,8
    xor edx,edx
    mov ecx,31
    div ecx
    test edx,edx
    jnz .bad
    mov qword [rbp+RA_WORK],4096 ; existing strict inflate Huffman scratch
    call RACheck
    cmp eax,1
    jne .ret
    ; Fixed-size icons: debit compressed size conservatively before decode.
    mov rdx,[rbp+RA_VIDEOSZ]
    shl rdx,8
    add rdx,[rbp+RA_TOTALPX]
    call RACharge
    test eax,eax
    jz .bad
    mov rcx,[rbp+RA_ABIT]
    add rcx,12 ; 10-byte ARGB chunk header + zlib header
    mov rdx,[rbp+RA_VIDEOSZ]
    sub rdx,6 ; 2-byte zlib header, 4-byte Adler32
    mov r9,[rbp+RA_TOTALPX]
    shl r9,2
    mov rax,[rbp+RA_INFO]
    mov r8,[rax+INF_OUTPTR]
    sub rsp,40
    mov [rsp+32],rax
    call PspInflateStrictRaw
    add rsp,40
    test eax,eax
    jz .bad
    mov rsi,[rbp+RA_INFO]
    mov rsi,[rsi+INF_OUTPTR]
    mov rcx,[rbp+RA_TOTALPX]
    shl rcx,2
    mov eax,1 ; Adler A
    xor edx,edx ; Adler B
.adler:
    movzx r8d,byte [rsi]
    inc rsi
    add eax,r8d
    cmp eax,65521
    jb .adlerB
    sub eax,65521
.adlerB:
    add edx,eax
    cmp edx,65521
    jb .adlerNext
    sub edx,65521
.adlerNext:
    dec rcx
    jnz .adler
    shl edx,16
    or eax,edx
    mov rsi,[rbp+RA_ABIT]
    add rsi,[rbp+RA_ABITSZ]
    mov edx,[rsi-4]
    bswap edx
    cmp edx,eax
    jne .bad
    mov rdi,[rbp+RA_INFO]
    mov rdi,[rdi+INF_OUTPTR]
    mov rcx,[rbp+RA_TOTALPX]
.swizzle:
    mov eax,[rdi] ; bytes A,R,G,B -> B,G,R,A
    bswap eax
    stosd
    dec rcx
    jnz .swizzle
    mov eax,1
.ret:
    ret
.bad:
    xor eax,eax
    ret
.unsupported:
    mov eax,4
    ret
