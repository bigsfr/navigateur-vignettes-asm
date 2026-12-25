; Bounded TOC permutation reader, ISO/IEC 18181-1 permutation grammar.
; rcx raw codestream, rdx length, r8 bitpos just after permutation flag,
; r9 0x500000-byte workspace containing the header output, fifth arg count
; 1..2048. On success eax=0, rdx next bit position, logical->physical u32
; permutation at work+0xc000. No external allocation, bounded scratch.
section .text
JxlVReadTocPermutation:
    push rbx
    push rbp
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,72
    mov rbp,r9
    mov r12d,[rsp+72+64+40]
    test r12d,r12d
    jz .bad
    cmp r12d,2048
    ja .bad
    mov r13,rcx
    mov r14,rdx
    mov r15,r8
    lea rbx,[rbp+0x9000]
    mov rcx,rbx
    mov rdx,r13
    mov r8,r14
    call JxlE_InitReader
    test eax,eax
    jnz .done
    mov [rbx+JXLE_ST_BITPOS],r15
    mov rcx,rbx
    lea rdx,[rbp+0x20000]
    mov r8d,0x400000
    call JxlE_SetWork
    mov rcx,rbx
    lea rdx,[rbp+0xe000]
    mov r8d,2048
    call JxlE_SetWindow
    mov rcx,rbx
    lea rdx,[rbp+0x9200]
    mov r8d,8
    call JxlVTocHistograms
    test eax,eax
    jnz .done
    mov rcx,rbx
    lea rdx,[rbp+0x9200]
    call JxlE_EntropyInitDecoder
    test eax,eax
    jnz .done
    bsr r8d,r12d
    inc r8d
    cmp r8d,7
    jbe .first_ctx
    mov r8d,7
.first_ctx:
    mov rcx,rbx
    lea rdx,[rbp+0x9200]
    lea r9,[rsp+32]
    call JxlE_DecodeValue
    test eax,eax
    jnz .done
    mov r13d,[rsp+32]
    cmp r13d,r12d
    ja .bad
    lea rdi,[rbp+0xa000]
    mov ecx,r12d
    xor eax,eax
    rep stosd
    xor esi,esi
    xor r14d,r14d
.value:
    cmp esi,r13d
    jae .finish
    xor r8d,r8d
    test r14d,r14d
    jz .ctx
    bsr r8d,r14d
    inc r8d
    cmp r8d,7
    jbe .ctx
    mov r8d,7
.ctx:
    mov rcx,rbx
    lea rdx,[rbp+0x9200]
    lea r9,[rsp+32]
    call JxlE_DecodeValue
    test eax,eax
    jnz .done
    mov eax,r12d
    sub eax,esi
    mov r14d,[rsp+32]
    cmp r14d,eax
    jae .bad
    mov [rbp+0xa000+rsi*4],r14d
    inc esi
    jmp .value
.finish:
    cmp qword [rbx+JXLE_ST_COPY_LEN],0
    jne .bad
    mov rcx,rbx
    lea rdx,[rbp+0x9200]
    xor r8d,r8d
    call JxlE_EntropyFinish
    test eax,eax
    jnz .done
    ; available ranks in scratch, no stack allocation dependent on input.
    xor ecx,ecx
.init:
    mov [rbp+0x11000+rcx*4],ecx
    inc ecx
    cmp ecx,r12d
    jb .init
    xor r13d,r13d
    mov eax,r12d
.select:
    mov ecx,[rbp+0xa000+r13*4]
    cmp ecx,eax
    jae .bad
    lea rdi,[rbp+0x11000+rcx*4]
    mov edx,[rdi]
    mov [rbp+0xc000+r13*4],edx
    lea rsi,[rdi+4]
    dec eax
    neg ecx
    add ecx,eax
    rep movsd
    inc r13d
    cmp r13d,r12d
    jb .select
    mov rdx,[rbx+JXLE_ST_BITPOS]
    xor eax,eax
    jmp .done
.bad:
    mov eax,JXLE_INVALID
.done:
    add rsp,72
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    ret

; TOC permutation histograms: LZ77 and separate config/distribution passes.
; Unlike legacy parser, ANS tables always consume initial state per wire.
JxlVTocHistograms:
    push rbx
    push r12
    push r13
    push r14
    push r15
    sub rsp,32
    mov rbx,rcx
    mov r12,rdx
    mov r13d,r8d
    mov rcx,r12
    mov edx,JXLE_CODE_SIZE
    call JxlEi_MemZero
    mov [r12+JXLE_CD_NUM_CTX],r13d
    mov rcx,rbx
    mov edx,1
    call JxlEi_ReadBits
    test eax,eax
    jnz .done
    mov [r12+JXLE_CD_LZ77],edx
    test edx,edx
    jz .map
    mov rcx,rbx
    lea rdx,[rel JxlEDistMinSymbol]
    call JxlEi_U32Dist
    test eax,eax
    jnz .done
    mov [r12+JXLE_CD_MIN_SYMBOL],edx
    mov rcx,rbx
    lea rdx,[rel JxlEDistMinLength]
    call JxlEi_U32Dist
    test eax,eax
    jnz .done
    mov [r12+JXLE_CD_MIN_LENGTH],edx
    lea r8,[r12+JXLE_CD_LEN_CFG]
    mov rcx,rbx
    mov edx,8
    call JxlEi_ReadHybridConfig
    test eax,eax
    jnz .done
.map:
    mov r8d,r13d
    add r8d,[r12+JXLE_CD_LZ77]
    mov [r12+JXLE_CD_TOTAL_CTX],r8d
    mov rcx,rbx
    mov rdx,r12
    call JxlEi_ContextMap
    test eax,eax
    jnz .done
    mov rcx,rbx
    mov edx,1
    call JxlEi_ReadBits
    test eax,eax
    jnz .done
    mov [r12+JXLE_CD_USE_PREFIX],edx
    test edx,edx
    jnz .prefix
    mov rcx,rbx
    mov edx,2
    call JxlEi_ReadBits
    test eax,eax
    jnz .done
    add edx,5
    jmp .alpha
.prefix:
    mov edx,15
.alpha:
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
    mov r14,rdx
    xor r15d,r15d
.cfg:
    mov rcx,rbx
    mov edx,[r12+JXLE_CD_LOG_ALPHA]
    mov r8,r14
    call JxlEi_ReadHybridConfig
    test eax,eax
    jnz .done
    add r14,64
    inc r15d
    cmp r15d,r13d
    jb .cfg
    mov r14,[r12+JXLE_CD_CLUSTERS]
    xor r15d,r15d
    cmp dword [r12+JXLE_CD_USE_PREFIX],0
    je .dist
.alphabet:
    mov rcx,rbx
    call JxlEi_VarLen16
    test eax,eax
    jnz .done
    inc edx
    cmp edx,32768
    ja .invalid
    mov [r14+JXLE_CL_ALPHABET],edx
    add r14,64
    inc r15d
    cmp r15d,r13d
    jb .alphabet
    mov r14,[r12+JXLE_CD_CLUSTERS]
    xor r15d,r15d
.dist:
    mov rcx,rbx
    mov rdx,r14
    cmp dword [r12+JXLE_CD_USE_PREFIX],0
    jne .prefix_dist
    mov r8d,[r12+JXLE_CD_LOG_ALPHA]
    call JxlVAcAnsDistribution
    jmp .dist_check
.prefix_dist:
    mov r8d,[r14+JXLE_CL_ALPHABET]
    call JxlVTocPrefixDistribution
.dist_check:
    test eax,eax
    jnz .done
    add r14,64
    inc r15d
    cmp r15d,r13d
    jb .dist
    xor eax,eax
    jmp .done
.invalid:
    mov eax,JXLE_INVALID
.done:
    add rsp,32
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    ret

; Same bounded prefix tree construction as JxlEi_PrefixDistribution,
; but the alphabet sizes are collectively read before the trees.
JxlVTocPrefixDistribution:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    mov rbx, rcx
    mov rsi, rdx                ; cluster
    cmp r8d,32768
    ja .invalid
    test r8d,r8d
    jz .invalid
    mov r12d,r8d               ; alphabet pre-read
    ; longueurs temporaires dans work
    mov rdx, r12
    mov r8, 1
    mov rcx, rbx
    call JxlEi_Alloc
    test eax, eax
    jnz .out
    mov r13, rdx                ; lengths
    cmp r12d,1
    jne .kind
    mov byte [r13],1
    jmp .build
.kind:
    mov rcx, rbx
    mov edx, 2
    call JxlEi_ReadBits         ; kind / hskip
    test eax, eax
    jnz .out
    cmp edx, 1
    je .simple
    mov r14d, edx               ; hskip 0,2,3
    jmp .complex
.simple:
    mov rcx, rbx
    mov edx, 2
    call JxlEi_ReadBits
    test eax, eax
    jnz .out
    lea r14d, [rdx+1]           ; num_symbols 1..4
    ; largeur = bit_length(alphabet-1)
    lea ecx, [r12-1]
    call JxlEi_BitLen
    mov r15d, eax
    sub rsp, 32                 ; symboles lus
    xor edi, edi
.simple_read:
    cmp edi, r14d
    jae .simple_lengths
    mov rcx, rbx
    mov edx, r15d
    push rdi
    call JxlEi_ReadBits
    pop rdi
    test eax, eax
    jnz .simple_err
    cmp edx, r12d
    jae .simple_invalid
    ; distinct ?
    xor ecx, ecx
.distinct:
    cmp ecx, edi
    jae .distinct_ok
    cmp [rsp+rcx*4], edx
    je .simple_invalid
    inc ecx
    jmp .distinct
.distinct_ok:
    mov [rsp+rdi*4], edx
    inc edi
    jmp .simple_read
.simple_lengths:
    cmp r14d, 1
    je .sl1
    cmp r14d, 2
    je .sl2
    cmp r14d, 3
    je .sl3
    ; 4 symboles : bit supplementaire
    mov rcx, rbx
    mov edx, 1
    call JxlEi_ReadBits
    test eax, eax
    jnz .simple_err
    test edx, edx
    jnz .sl4b
    mov ecx, 4
.sl4a:
    dec ecx
    mov eax, [rsp+rcx*4]
    mov byte [r13+rax], 2
    test ecx, ecx
    jnz .sl4a
    jmp .simple_done
.sl4b:
    mov eax, [rsp]
    mov byte [r13+rax], 1
    mov eax, [rsp+4]
    mov byte [r13+rax], 2
    mov eax, [rsp+8]
    mov byte [r13+rax], 3
    mov eax, [rsp+12]
    mov byte [r13+rax], 3
    jmp .simple_done
.sl1:
    mov eax, [rsp]
    mov byte [r13+rax], 0
    ; marquer utilise via single dans HuffBuild : longueur 0 partout
    ; serait invalide ; on pose longueur 1 puis HuffBuild accepte
    ; le cas single, mais le decodage ne lit aucun bit (single).
    mov byte [r13+rax], 1
    jmp .simple_done
.sl2:
    mov eax, [rsp]
    mov byte [r13+rax], 1
    mov eax, [rsp+4]
    mov byte [r13+rax], 1
    jmp .simple_done
.sl3:
    mov eax, [rsp]
    mov byte [r13+rax], 1
    mov eax, [rsp+4]
    mov byte [r13+rax], 2
    mov eax, [rsp+8]
    mov byte [r13+rax], 2
.simple_done:
    add rsp, 32
    jmp .build
.simple_invalid:
    add rsp, 32
    jmp .invalid
.simple_err:
    add rsp, 32
    jmp .out
.complex:
    ; longueurs du code des longueurs (18 symboles), sur pile
    sub rsp, 256                ; cl_lengths u8[18] @0, cl_counts u16[16] @32,
                                ; cl_symbols u16[18] @64
    mov rcx, rsp
    mov edx, 256
    call JxlEi_MemZero
    mov r15d, 32                ; espace
    xor edi, edi                ; codes non-zero
    mov r8d, r14d               ; index dans l'ordre (hskip)
.cl_read:
    cmp r8d, 18
    jae .cl_done
    test r15d, r15d
    jz .cl_done
    mov rcx, rbx
    mov edx, 4
    push r8
    push rdi
    call JxlEi_PeekBits
    pop rdi
    pop r8
    test eax, eax
    jnz .complex_err
    lea rax, [rel JxlEClCodeLens]
    movzx r9d, byte [rax+rdx]   ; bits a consommer
    lea rax, [rel JxlEClCodeVals]
    movzx r10d, byte [rax+rdx]  ; valeur longueur
    mov rcx, rbx
    mov edx, r9d
    push r8
    push rdi
    push r10
    call JxlEi_ReadBits
    pop r10
    pop rdi
    pop r8
    test eax, eax
    jnz .complex_err
    lea rax, [rel JxlEHuffOrder]
    movzx eax, byte [rax+r8]
    mov [rsp+rax], r10b
    test r10d, r10d
    jz .cl_next
    inc edi
    mov ecx, r10d
    mov eax, 32
    shr eax, cl
    sub r15d, eax
    js .complex_invalid
.cl_next:
    inc r8d
    jmp .cl_read
.cl_done:
    test r15d, r15d
    jnz .complex_invalid
    cmp edi, 1
    jb .complex_invalid
    ; counts + symboles tries du code des longueurs
    xor ecx, ecx
.cl_count:
    cmp ecx, 18
    jae .cl_sort_init
    movzx eax, byte [rsp+rcx]
    test eax, eax
    jz .cl_count_next
    inc word [rsp+32+rax*2]
.cl_count_next:
    inc ecx
    jmp .cl_count
.cl_sort_init:
    xor r8d, r8d                ; position
    mov r9d, 1                  ; longueur
.cl_sort_len:
    cmp r9d, 5
    ja .cl_sorted
    xor ecx, ecx
.cl_sort_sym:
    cmp ecx, 18
    jae .cl_sort_next
    movzx eax, byte [rsp+rcx]
    cmp eax, r9d
    jne .cl_sort_sym_next
    mov [rsp+64+r8*2], cx
    inc r8d
.cl_sort_sym_next:
    inc ecx
    jmp .cl_sort_sym
.cl_sort_next:
    inc r9d
    jmp .cl_sort_len
.cl_sorted:
    ; decoder les longueurs de l'alphabet principal
    xor edi, edi                ; i
    mov r14d, 8                 ; prev_code_len
    mov r15d, 32768             ; espace
    xor r8d, r8d                ; repeat_count
    xor r9d, r9d                ; repeat_code_len
.len_loop:
    cmp edi, r12d
    jae .len_done
    test r15d, r15d
    jz .len_done                ; reste a zero
    mov [rsp+128], r8d
    mov [rsp+132], r9d
    lea rdx, [rsp+32]
    lea r8, [rsp+64]
    mov r9d, 5
    mov rcx, rbx
    push rdi
    push r14
    push r15
    call JxlEi_HuffDecodeSym
    pop r15
    pop r14
    pop rdi
    mov r8d, [rsp+128]
    mov r9d, [rsp+132]
    test eax, eax
    jnz .complex_err
    cmp edx, 16
    jb .direct_len
    ; repetition 16 (prev) ou 17 (zero), extra = edx-14 bits
    lea ecx, [rdx-14]
    push rcx
    push rdx
    mov edx, ecx
    mov rcx, rbx
    push rdi
    push r14
    push r15
    push r8
    push r9
    call JxlEi_ReadBits
    pop r9
    pop r8
    pop r15
    pop r14
    pop rdi
    pop rcx                     ; code 16/17 dans rcx
    pop r10                     ; extra_bits dans r10
    test eax, eax
    jnz .complex_err
    lea edx, [rdx+3]            ; repeat_delta de base
    ; longueur repetee
    xor eax, eax
    cmp ecx, 16
    jne .rep_len_ok
    mov eax, r14d
.rep_len_ok:
    cmp eax, r9d
    je .rep_same
    xor r8d, r8d                ; nouveau type de repetition
    mov r9d, eax
.rep_same:
    test r8d, r8d
    jz .rep_count_ok
    mov ecx, r10d
    lea eax, [r8-2]
    shl eax, cl
    add edx, eax
.rep_count_ok:
    mov eax,r8d
    mov r8d,edx
    sub edx,eax
    jc .complex_invalid
    ; bornes : edi + edx <= alphabet
    lea eax, [rdi+rdx]
    cmp eax, r12d
    ja .complex_invalid
    test r9d, r9d
    jz .rep_fill
    mov ecx, 15
    sub ecx, r9d
    mov eax, edx
    shl eax, cl
    sub r15d, eax
    js .complex_invalid
.rep_fill:
    test edx, edx
    jz .len_loop
    mov [r13+rdi], r9b
    inc edi
    dec edx
    jmp .rep_fill
.direct_len:
    xor r8d, r8d
    xor r9d, r9d
    mov [r13+rdi], dl
    inc edi
    test edx, edx
    jz .len_loop
    mov r14d, edx
    mov ecx, edx
    mov eax, 32768
    shr eax, cl
    sub r15d, eax
    js .complex_invalid
    jmp .len_loop
.len_done:
    test r15d, r15d
    jnz .complex_invalid
    add rsp, 256
    jmp .build
.complex_invalid:
    add rsp, 256
    jmp .invalid
.complex_err:
    add rsp, 256
    jmp .out
.build:
    mov rdx, r13
    mov r8d, r12d
    mov r9, rsi
    mov rcx, rbx
    call JxlEi_HuffBuild
    jmp .out
.invalid:
    mov eax, JXLE_INVALID
.out:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
