; Experimental AC coefficient scan reader. One pass, one histogram set,
; 4:4:4; no LZ77. Caller supplies validated raster-ordered transforms
; for THIS AC group, and block entropy context per Y,X,B channel.
; Win64 rcx JxlEState at bit 0 of AC group, rdx JxlEEntropyCode parsed
; from AC Global, r8 descriptor:
; +0 array of 32-byte records (x,y,w,h,ctxY,ctxX,ctxB,reserved dwords),
; +8 number of records, +12 contexts (1..16), +16 output i32
; coefficients concatenated as [block][Y,X,B][scan index],
; +24 capacity in elements, +32 produced elements, +40 diagnostic
; block index, +44 channel index, +48 nonzero count, +52 scan position,
; +56 final bit pos, +64 caller zero scratch of 3*32*32 dwords.
; Return JXLE status, discard output on error.
section .rdata
align 4
jvacFreq: dw 0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14
          dw 15,15,16,16,17,17,18,18,19,19,20,20,21,21,22,22
          dw 23,23,23,23,24,24,24,24,25,25,25,25,26,26,26,26
          dw 27,27,27,27,28,28,28,28,29,29,29,29,30,30,30,30
jvacNzero: dw 0,0,31,62,62,93,93,93,93,123,123,123,123
           times 8 dw 152
           times 12 dw 180
           times 31 dw 206
section .text
JxlVAcGroup:
    push rbx
    push rbp
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,104
    mov rbx,rcx
    mov rbp,rdx
    mov r12,r8
    test rbx,rbx
    jz .bad
    test rbp,rbp
    jz .bad
    test r12,r12
    jz .bad
    cmp dword [rbp+JXLE_CD_LZ77],0
    jne .bad
    cmp dword [r12+8],1
    jb .bad
    cmp dword [r12+8],1024
    ja .bad
    cmp dword [r12+12],1
    jb .bad
    cmp dword [r12+12],16
    ja .bad
    mov eax,[r12+12]
    imul eax,495
    cmp [rbp+JXLE_CD_NUM_CTX],eax
    jne .bad
    cmp qword [r12],0
    je .bad
    cmp qword [r12+16],0
    je .bad
    cmp qword [r12+64],0
    je .bad
    mov qword [r12+32],0
    mov qword [r12+56],0
    mov rdi,[r12+64]
    xor eax,eax
    mov ecx,3072
    rep stosd
    mov rcx,rbx
    mov rdx,rbp
    call JxlE_EntropyInitDecoder
    test eax,eax
    jnz .done
    mov r13,[r12]
    xor r14d,r14d
    mov rdi,[r12+16]
.block:
    mov [r12+40],r14d
    mov eax,[r13]
    cmp eax,31
    ja .bad
    mov edx,[r13+4]
    cmp edx,31
    ja .bad
    mov ecx,[r13+8]
    test ecx,ecx
    jz .bad
    lea r8d,[eax+ecx]
    cmp r8d,32
    ja .bad
    mov r8d,[r13+12]
    test r8d,r8d
    jz .bad
    lea r9d,[edx+r8d]
    cmp r9d,32
    ja .bad
    imul ecx,r8d
    mov [rsp+32],ecx
    lea eax,[rcx-1]
    test eax,ecx
    jnz .bad
    bsf eax,ecx
    mov [rsp+36],eax
    shl ecx,6
    mov [rsp+40],ecx
    mov eax,ecx
    lea rax,[rax*2+rax]
    add rax,[r12+32]
    cmp rax,[r12+24]
    ja .bad
    xor r15d,r15d
.channel:
    mov [r12+44],r15d
    mov eax,[r13+16+r15*4]
    cmp eax,[r12+12]
    jae .bad
    mov [rsp+44],eax
    mov rsi,[r12+64]
    mov eax,r15d
    shl eax,12
    add rsi,rax
    mov eax,[r13+4]
    shl eax,5
    add eax,[r13]
    lea rsi,[rsi+rax*4]
    ; predicted nonzeros from left/top within this group.
    mov eax,32
    cmp dword [r13],0
    jne .left
    cmp dword [r13+4],0
    je .predict
    mov eax,[rsi-128]
    jmp .predict
.left:
    mov eax,[rsi-4]
    cmp dword [r13+4],0
    je .predict
    add eax,[rsi-128]
    inc eax
    shr eax,1
.predict:
    cmp eax,64
    jbe .bounded
    mov eax,64
.bounded:
    cmp eax,8
    jb .nz_ctx
    shr eax,1
    add eax,4
.nz_ctx:
    imul eax,[r12+12]
    add eax,[rsp+44]
    mov r8d,eax
    mov rcx,rbx
    mov rdx,rbp
    lea r9,[rsp+48]
    call JxlE_DecodeValue
    test eax,eax
    jnz .done
    mov eax,[rsp+48]
    mov [r12+48],eax
    mov ecx,[rsp+40]
    sub ecx,[rsp+32]
    cmp eax,ecx
    ja .bad
    mov ecx,[rsp+36]
    add eax,[rsp+32]
    dec eax
    shr eax,cl
    ; fill predicted nonzero counts in the footprint.
    xor r8d,r8d
.fill_y:
    xor r9d,r9d
.fill_x:
    mov [rsi+r9*4],eax
    inc r9d
    cmp r9d,[r13+8]
    jb .fill_x
    add rsi,128
    inc r8d
    cmp r8d,[r13+12]
    jb .fill_y
    mov ecx,[rsp+40]
    shr ecx,4
    xor eax,eax
    cmp [rsp+48],ecx
    seta al
    xor eax,1
    mov [rsp+52],eax
    mov esi,[rsp+32]
    mov ecx,[rsp+40]
    xor eax,eax
    push rdi
    rep stosd
    pop rdi
.coeff:
    mov [r12+52],esi
    cmp dword [rsp+48],0
    je .channel_done
    cmp esi,[rsp+40]
    jae .bad
    mov ecx,[rsp+36]
    mov eax,[rsp+48]
    add eax,[rsp+32]
    dec eax
    shr eax,cl
    cmp eax,63
    ja .bad
    lea rdx,[rel jvacNzero]
    movzx r8d,word [rdx+rax*2]
    mov eax,esi
    shr eax,cl
    cmp eax,63
    ja .bad
    lea rdx,[rel jvacFreq]
    movzx eax,word [rdx+rax*2]
    add r8d,eax
    shl r8d,1
    add r8d,[rsp+52]
    cmp r8d,458
    jae .bad
    mov eax,[rsp+44]
    imul eax,458
    add r8d,eax
    mov eax,[r12+12]
    imul eax,37
    add r8d,eax
    mov rcx,rbx
    mov rdx,rbp
    lea r9,[rsp+56]
    call JxlE_DecodeValue
    test eax,eax
    jnz .done
    mov eax,[rsp+56]
    xor ecx,ecx
    test eax,eax
    setnz cl
    mov [rsp+52],ecx
    sub [rsp+48],ecx
    mov ecx,eax
    and ecx,1
    neg ecx
    shr eax,1
    xor eax,ecx
    mov [rdi+rsi*4],eax
    inc esi
    jmp .coeff
.channel_done:
    mov eax,[rsp+40]
    add [r12+32],rax
    lea rdi,[rdi+rax*4]
    inc r15d
    cmp r15d,3
    jb .channel
    add r13,32
    inc r14d
    cmp r14d,[r12+8]
    jb .block
    mov rcx,rbx
    mov rdx,rbp
    xor r8d,r8d
    call JxlE_EntropyFinish
    test eax,eax
    jnz .done
    mov rcx,rbx
    call JxlEi_Align
    test eax,eax
    jnz .done
    mov rax,[rbx+JXLE_ST_BITPOS]
    mov [r12+56],rax
    mov rdx,[rbx+JXLE_ST_LEN]
    shl rdx,3
    cmp rax,rdx
    jne .bad
    xor eax,eax
    jmp .done
.bad:
    mov eax,JXLE_INVALID
.done:
    add rsp,104
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    ret
