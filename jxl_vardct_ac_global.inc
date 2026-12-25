; Experimental VarDCT AC Global syntax; default quant matrices only,
; one pass, no pixel result.
; Win64 rcx=initialized JxlEState at section bit zero, rdx=descriptor:
; +0 number of AC groups, +4 number of block contexts (1..16),
; +8 ptr Lehmer u32[393984], +16 capacity elements, +24 ptr to
; persistent 512-byte JxlEEntropyCode for AC histograms,
; +32 histogram count, +36 orders mask, +40 next bit pos,
; +48 diagnostic stage. E-state scratch persists while AC code used.
; Return JXLE status, discard outputs on error.
section .rdata
align 4
jvacOrderDist: dd 0,0x5f,0,0x13,0,0,13,0
jvacOrderSizes: dd 64,64,256,1024,128,256,512,4096,2048,16384,8192,65536,32768
section .text
JxlVAcGlobal:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,576
    mov rbx,rcx
    mov r12,rdx
    test rbx,rbx
    jz .bad
    test r12,r12
    jz .bad
    cmp qword [rbx+JXLE_ST_BITPOS],0
    jne .bad
    cmp dword [r12],2
    jb .bad
    cmp dword [r12],1024
    ja .bad
    cmp dword [r12+4],1
    jb .bad
    cmp dword [r12+4],16
    ja .bad
    cmp qword [r12+8],0
    je .bad
    cmp qword [r12+16],393984
    jb .bad
    cmp qword [r12+24],0
    je .bad
    mov dword [r12+48],1
    mov rdi,[r12+8]
    mov ecx,393984
    xor eax,eax
    rep stosd
    mov rcx,rbx
    mov edx,1
    call JxlEi_ReadBits
    test eax,eax
    jnz .done
    test edx,edx
    jz .unsupported
    mov ecx,[r12]
    dec ecx
    bsr edx,ecx
    inc edx
    mov rcx,rbx
    call JxlEi_ReadBits
    test eax,eax
    jnz .done
    inc edx
    cmp edx,[r12]
    ja .bad
    mov [r12+32],edx
    lea rdx,[rel jvacOrderDist]
    mov rcx,rbx
    call JxlEi_U32Dist
    test eax,eax
    jnz .done
    mov [r12+36],edx
    test edx,edx
    jz .histograms
    mov dword [r12+48],2
    mov rcx,rbx
    lea rdx,[rsp+64]
    mov r8d,8
%ifdef JXL_AC_PERM_EXPERIMENT
    call JxlVTocHistograms      ; corrected shared permutation grammar
%else
    call JxlE_ReadEntropyHeader
%endif
    test eax,eax
    jnz .done
    mov rcx,rbx
    lea rdx,[rsp+64]
    call JxlE_EntropyInitDecoder
    test eax,eax
    jnz .done
    xor r13d,r13d
    mov rdi,[r12+8]
.order:
    lea rax,[rel jvacOrderSizes]
    mov r14d,[rax+4*r13]
    bt [r12+36],r13d
    jnc .skip
    xor r15d,r15d
.channel_loop:
    mov dword [rsp+32],0
    mov eax,r14d
    bsr r8d,eax
    inc r8d
    cmp r8d,7
    jbe .first_ctx
    mov r8d,7
.first_ctx:
    mov rcx,rbx
    lea rdx,[rsp+64]
    lea r9,[rsp+36]
    call JxlE_DecodeValue
    test eax,eax
    jnz .done
    mov eax,r14d
    shr eax,6
    mov esi,eax
    add eax,[rsp+36]
    jc .bad
    cmp eax,r14d
    ja .bad
    mov [rsp+40],eax
.perm_loop:
    cmp esi,[rsp+40]
    jae .next_channel
    xor r8d,r8d
    mov eax,[rsp+32]
    test eax,eax
    jz .ctx
    bsr r8d,eax
    inc r8d
    cmp r8d,7
    jbe .ctx
    mov r8d,7
.ctx:
    mov rcx,rbx
    lea rdx,[rsp+64]
    lea r9,[rsp+36]
    call JxlE_DecodeValue
    test eax,eax
    jnz .done
    mov eax,r14d
    sub eax,esi
    mov ecx,[rsp+36]
    cmp ecx,eax
    jae .bad
    mov [rdi+rsi*4],ecx
    mov [rsp+32],ecx
    inc esi
    jmp .perm_loop
.next_channel:
    lea rdi,[rdi+r14*4]
    inc r15d
    cmp r15d,3
    jb .channel_loop
    jmp .ord_next
.skip:
    lea rax,[r14*2+r14]
    lea rdi,[rdi+rax*4]
.ord_next:
    inc r13d
    cmp r13d,13
    jb .order
    mov rcx,rbx
    lea rdx,[rsp+64]
    xor r8d,r8d
    call JxlE_EntropyFinish
    test eax,eax
    jnz .done
.histograms:
    mov rax,[rbx+JXLE_ST_BITPOS]
    mov [r12+40],rax
    mov dword [r12+48],3
    mov r8d,[r12+32]
    imul r8d,[r12+4]
    imul r8d,495
    mov rcx,rbx
    mov rdx,[r12+24]
    call JxlVAcReadHistograms
    test eax,eax
    jnz .done
    mov rcx,rbx
    call JxlEi_Align
    test eax,eax
    jnz .done
    mov rax,[rbx+JXLE_ST_BITPOS]
    mov [r12+40],rax
    mov rdx,[rbx+JXLE_ST_LEN]
    shl rdx,3
    cmp rax,rdx
    jne .bad
    mov dword [r12+48],4
    xor eax,eax
    jmp .done
.unsupported:
    mov eax,JXLE_UNSUPPORTED
    jmp .done
.bad:
    mov eax,JXLE_INVALID
.done:
    add rsp,576
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret

; For AC Global, ANS entropy with all hybrid-integer configs before
; all probability distributions as in the wire format. No LZ77 on
; the AC payload for this subset; nested context maps use existing
; entropy reader. Prefix distributions are refused in this subset.
JxlVAcReadHistograms:
    push rbx
    push r12
    push r13
    push r14
    push r15
    sub rsp,32
    mov rbx,rcx
    mov r12,rdx
    mov r13d,r8d
    cmp r13d,1
    jb .bad
    cmp r13d,15840
    ja .bad
    mov rcx,r12
    mov edx,JXLE_CODE_SIZE
    call JxlEi_MemZero
    mov [r12+JXLE_CD_NUM_CTX],r13d
    mov [r12+JXLE_CD_TOTAL_CTX],r13d
    mov rcx,rbx
    mov edx,1
    call JxlEi_ReadBits
    test eax,eax
    jnz .done
    test edx,edx
    jnz .unsupported
    mov rcx,rbx
    mov rdx,r12
    mov r8d,r13d
    mov dword [rbx+104],1
    call JxlEi_ContextMap
    test eax,eax
    jnz .done
    mov rcx,rbx
    mov edx,1
    call JxlEi_ReadBits
    test eax,eax
    jnz .done
    test edx,edx
    jnz .unsupported
    mov rcx,rbx
    mov edx,2
    call JxlEi_ReadBits
    test eax,eax
    jnz .done
    add edx,5
    mov [r12+JXLE_CD_LOG_ALPHA],edx
    mov r13d,[r12+JXLE_CD_NUM_CLUST]
    mov edx,r13d
    shl edx,6
    mov r8d,8
    mov rcx,rbx
    call JxlEi_Alloc
    test eax,eax
    jnz .done
    mov [r12+JXLE_CD_CLUSTERS],rdx
    mov [rbx+108],r13d
    mov r14,rdx
    xor r15d,r15d
.cfg:
    mov rcx,rbx
    mov edx,[r12+JXLE_CD_LOG_ALPHA]
    mov r8,r14
    mov dword [rbx+104],2
    call JxlEi_ReadHybridConfig
    test eax,eax
    jnz .done
    add r14,64
    inc r15d
    cmp r15d,r13d
    jb .cfg
    mov r14,[r12+JXLE_CD_CLUSTERS]
    xor r15d,r15d
.dist:
    mov rcx,rbx
    mov rdx,r14
    mov r8d,[r12+JXLE_CD_LOG_ALPHA]
    mov dword [rbx+104],3
    call JxlVAcAnsDistribution
    test eax,eax
    jnz .done
    add r14,64
    inc r15d
    cmp r15d,r13d
    jb .dist
    xor eax,eax
    jmp .done
.bad:
    mov eax,JXLE_INVALID
    jmp .done
.unsupported:
    mov eax,JXLE_UNSUPPORTED
.done:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

; AC-only frequency reader with complete repeated-count coding.
JxlVAcAnsDistribution:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp, 1280               ; freq u16[256] @0, logcounts u8[256] @512
    mov rbx, rcx
    mov rsi, rdx                ; cluster
    mov edi, r8d                ; log_alpha
    mov rcx, rsp
    mov edx, 1280
    call JxlEi_MemZero
    mov eax, 1
    mov ecx, edi
    shl eax, cl
    mov [rsi+JXLE_CL_ALPHABET], eax
    mov dword [rsi+JXLE_CL_DEGEN_SYM], -1
    mov dword [rsi+JXLE_CL_SINGLE], -1
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; simple_code
    test eax, eax
    jnz .out
    test edx, edx
    jnz .simple
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; is_flat
    test eax, eax
    jnz .out
    test edx, edx
    jnz .flat
    jmp .general
.simple:
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits         ; num_symbols-1
    test eax, eax
    jnz .out
    lea r12d, [rdx+1]
    mov rcx, rbx
    call JxlEi_VarLen8
    test eax, eax
    jnz .out
    cmp edx, [rsi+JXLE_CL_ALPHABET]
    jae .invalid
    mov r13d, edx               ; sym0
    cmp r12d, 1
    je .simple1
    mov rcx, rbx
    call JxlEi_VarLen8
    test eax, eax
    jnz .out
    cmp edx, [rsi+JXLE_CL_ALPHABET]
    jae .invalid
    cmp edx, r13d
    je .invalid
    mov r14d, edx               ; sym1
    mov rcx, rbx
    mov edx, 12
    call JxlEi_ReadBits         ; freq0
    test eax, eax
    jnz .out
    test edx, edx
    jz .invalid
    cmp edx, 4096
    jae .invalid
    mov [rsp+r13*2], dx
    mov eax, 4096
    sub eax, edx
    mov [rsp+r14*2], ax
    jmp .build
.simple1:
    mov word [rsp+r13*2], 4096
    jmp .build
.flat:
    mov rcx, rbx
    call JxlEi_VarLen8
    test eax, eax
    jnz .out
    inc edx
    cmp edx, [rsi+JXLE_CL_ALPHABET]
    ja .invalid
    mov r12d, edx               ; alphabet reel
    mov eax, 4096
    xor edx, edx
    div r12d                    ; eax base, edx reste
    xor ecx, ecx
.flat_loop:
    cmp ecx, r12d
    jae .build
    mov r8d, eax
    cmp ecx, edx
    jae .flat_store
    inc r8d
.flat_store:
    mov [rsp+rcx*2], r8w
    inc ecx
    jmp .flat_loop
.general:
    ; shift : unaire tronque
    xor r12d, r12d              ; log (nombre de 1)
.shift_loop:
    cmp r12d, 3
    jae .shift_read
    mov rcx, rbx
    mov edx, 1
    push r12
    call JxlEi_ReadBits
    pop r12
    test eax, eax
    jnz .out
    test edx, edx
    jz .shift_read
    inc r12d
    jmp .shift_loop
.shift_read:
    test r12d, r12d
    jz .shift0
    mov rcx, rbx
    mov edx, r12d
    push r12
    call JxlEi_ReadBits
    pop r12
    test eax, eax
    jnz .out
    mov ecx, r12d
    mov eax, 1
    shl eax, cl
    or eax, edx
    dec eax
    mov r13d, eax               ; shift
    jmp .shift_done
.shift0:
    xor r13d, r13d
.shift_done:
    cmp r13d, 13
    ja .invalid
    mov rcx, rbx
    call JxlEi_VarLen8
    test eax, eax
    jnz .out
    lea r12d, [rdx+3]           ; alphabet
    cmp r12d, [rsi+JXLE_CL_ALPHABET]
    ja .invalid
    ; log-counts avec RLE (13 = repete precedent, Bits(2)+3)
    xor edi, edi                ; i (log_alpha retrouve via cluster)
    xor r14d, r14d              ; precedent log-count
.lc_loop:
    cmp edi, r12d
    jae .lc_done
    mov rcx, rbx
    push rdi
    push r14
    call JxlEi_LogCount
    pop r14
    pop rdi
    test eax, eax
    jnz .lc_err
    cmp edx, 13
    je .lc_rle
    mov [rsp+512+rdi], dl
    mov r14d, edx
    inc edi
    jmp .lc_loop
.lc_rle:
    test edi, edi
    jz .lc_invalid              ; repetition sans precedent
    mov rcx,rbx
    call JxlEi_VarLen8
    test eax,eax
    jnz .out
    lea ecx,[rdx+4]
    lea eax,[rdi+rcx]
    cmp eax,r12d
    ja .invalid
    ; mark repeated *counts*, not repeated logcounts.
.rle_fill:
    test ecx,ecx
    jz .lc_loop
    mov byte [rsp+512+rdi],0
    mov byte [rsp+1024+rdi],1
    inc edi
    dec ecx
    jmp .rle_fill
.lc_done:
    ; omit_pos = premier maximum
    xor ecx, ecx
    xor r14d, r14d              ; omit
    xor r15d, r15d              ; max
.omit_loop:
    cmp ecx, r12d
    jae .omit_done
    cmp byte [rsp+1024+rcx],0
    jne .omit_next
    movzx eax, byte [rsp+512+rcx]
    cmp eax, r15d
    jbe .omit_next
    mov r15d, eax
    mov r14d, ecx
.omit_next:
    inc ecx
    jmp .omit_loop
.omit_done:
    test r15d,r15d
    jz .invalid
    lea eax,[r14+1]
    cmp eax,r12d
    jae .omit_ok
    cmp byte [rsp+1024+rax],0
    jne .invalid
.omit_ok:
    ; frequences
    xor r15d, r15d              ; somme
    xor edi, edi                ; i
.freq_loop:
    cmp edi, r12d
    jae .freq_done
    cmp edi,r14d
    je .freq_next
    cmp byte [rsp+1024+rdi],0
    je .nonrle
    movzx eax,word [rsp+rdi*2-2]
    mov [rsp+rdi*2],ax
    add r15d,eax
    jmp .freq_next
.nonrle:
    movzx eax, byte [rsp+512+rdi] ; code = log_count
    test eax, eax
    jz .freq_next
    ; bitcount = pop_precision(code-1, shift)
    lea ecx, [rax-1]            ; lm1
    mov edx, 12
    sub edx, ecx
    shr edx, 1
    mov r8d, r13d
    sub r8d, edx                ; shift - ((12-lm1)>>1)
    cmp ecx, r8d
    cmovg ecx, r8d              ; min(lm1, ...)
    test ecx, ecx
    jns .bc_ok
    xor ecx, ecx
.bc_ok:                         ; ecx = bitcount
    push rdi
    push rax
    push rcx
    mov edx, ecx
    mov rcx, rbx
    call JxlEi_ReadBits         ; bits de precision
    pop rcx
    pop r8                      ; r8 = code
    pop rdi
    test eax, eax
    jnz .out
    ; freq = (1<<(code-1)) + (bits << (code-1-bitcount))
    lea eax, [r8-1]
    sub eax, ecx
    mov ecx, eax
    shl edx, cl
    lea ecx, [r8-1]
    mov eax, 1
    shl eax, cl
    add eax, edx
    mov [rsp+rdi*2], ax
    add r15d, eax
.freq_next:
    inc edi
    jmp .freq_loop
.freq_done:
    cmp r15d, 4096
    jae .invalid
    mov eax, 4096
    sub eax, r15d
    mov [rsp+r14*2], ax
    jmp .build
.lc_err:
    jmp .out
.lc_invalid:
    jmp .invalid
.build:
    ; symbole degenere ?
    xor ecx, ecx
    xor edx, edx                ; compte non-zero
    xor r8d, r8d                ; dernier symbole non-zero
.degen_loop:
    cmp ecx, [rsi+JXLE_CL_ALPHABET]
    jae .degen_done
    cmp word [rsp+rcx*2], 0
    je .degen_next
    inc edx
    mov r8d, ecx
.degen_next:
    inc ecx
    jmp .degen_loop
.degen_done:
    cmp edx, 1
    jne .alloc
    mov [rsi+JXLE_CL_DEGEN_SYM], r8d
.alloc:
    mov eax, [rsi+JXLE_CL_ALPHABET]
    shl eax, 4                  ; size * 16
    mov rdx, rax
    mov r8, 16
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov [rsi+JXLE_CL_TABLE], rdx
    mov rcx, rsp                ; freq
    mov edx, [rsi+JXLE_CL_ALPHABET]
    mov eax, edx
    bsr r8d, eax                ; log_alpha
    mov r9, [rsi+JXLE_CL_TABLE]
    call JxlE_BuildAlias
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    add rsp, 1280
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
