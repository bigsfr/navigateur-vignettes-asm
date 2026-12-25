; Experimental VarDCT DC-group probe (not a pixel decoder).
; Include after existing unmodified jxl_modular.inc.
; Single DC group (group id=0), independent TOC sections, 4:4:4,
; no extra channels. All regions caller validated and disjoint.
; Win64 rcx descriptor (96 bytes): global pointer/length/bit position
; at 0/8/16, group pointer/length at 24/32, width/height in blocks
; at 40/44, out pointer/sample capacity at 48/56, aligned work pointer
; /byte capacity at 64/72. Outputs 80 precision dword, 84 status dword,
; 88 next bit position qword. Return 1: three int32 planes Y,X,B;
; 0: unsupported, bad argument, or input error (discard output).
; JxlVdcAcMetadata accepts same descriptor extended to 128 bytes:
; +96 output buffer of signed int32, +104 capacity in elements;
; +112 number of strategy pairs, +116 number of color tiles,
; +120 bit position after metadata (u64).
; Output planar: color X/ B (tile_count each), strategy and qf-1
; (pair_count each), sharpness (block_count). Raw syntax, not pixels.
section .text
JxlVdcGroup:
    mov r9d,1
    xor r8d,r8d
    xor edx,edx
    jmp JxlVdcGroupCore
JxlVdcAcMetadata:
    mov r9d,1
    xor r8d,r8d
    mov edx,1
    jmp JxlVdcGroupCore
; DC group only, indexed stream id. Existing entry points untouched.
JxlVdcGroupIndexed:
    mov r9d,1
    mov r8d,edx
    xor edx,edx
    jmp JxlVdcGroupCore
; Indexed DC + AC metadata, edx group id, r8d number of DC groups.
JxlVdcAcMetadataIndexed:
    mov r9d,r8d
    mov r8d,edx
    mov edx,1
JxlVdcGroupCore:
    push rbx
    push rbp
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,72
    mov [rsp+32],edx
    mov [rsp+56],r8d
    mov [rsp+60],r9d
    cmp r8d,15
    ja .arg
    xor eax,eax
    mov rbp,rcx
    test rbp,rbp
    jz .done
    mov [rbp+80],rax
    mov [rbp+88],rax
    cmp dword [rsp+32],0
    je .base_args
    cmp r9d,1
    jb .arg
    cmp r9d,16
    ja .arg
    cmp r8d,r9d
    jae .arg
    mov [rbp+112],rax
    mov [rbp+120],rax
    cmp qword [rbp+96],0
    je .arg
.base_args:
    mov r12d,[rbp+40]
    mov r13d,[rbp+44]
    test r12d,r12d
    jz .arg
    test r13d,r13d
    jz .arg
    cmp r12d,256
    ja .arg
    cmp r13d,256
    ja .arg
    mov r14d,r12d
    imul r14d,r13d
    lea rax,[r14*2+r14]
    cmp rax,[rbp+56]
    ja .arg
    cmp qword [rbp+48],0
    je .arg
    mov rbx,[rbp+64]
    test rbx,rbx
    jz .arg
    test bl,15
    jnz .arg
    cmp qword [rbp+72],JM_CTXSIZE
    jb .arg
    mov rax,[rbp]
    test rax,rax
    jz .arg
    cmp qword [rbp+8],0x10000000
    ja .arg
    mov rax,[rbp+8]
    shl rax,3
    cmp [rbp+16],rax
    jae .arg
    cmp qword [rbp+24],0
    je .arg
    cmp qword [rbp+32],0x10000000
    ja .arg
    mov rdi,rbx
    xor eax,eax
    mov ecx,JM_CTXSIZE/8
    rep stosq
    mov [rbx+JM_WORK],rbx
    mov rax,[rbp+72]
    mov [rbx+JM_WORKSIZE],rax
    mov qword [rbx+JM_BUMP],JM_CTXSIZE
    mov rax,[rbp]
    mov [rbx+JM_BUF],rax
    mov rax,[rbp+8]
    mov [rbx+JM_LEN],rax
    shl rax,3
    mov [rbx+JM_BITEND],rax
    mov rax,[rbp+16]
    mov [rbx+JM_BITPOS],rax
    call JxlM_Bool
    test eax,eax
    jz .global_done
    mov dword [rbp+84],10
    call JxlM_ReadTree
    test rax,rax
    jz .fail
    mov [rbx+JM_GTREE],rax
    mov edx,[rax+12]
    xor r8d,r8d
    mov dword [rbp+84],20
    call JxlM_ReadEntropyHeader
    test rax,rax
    jz .fail
    mov [rbx+JM_GRESID],rax
.global_done:
    cmp dword [rbx+JM_DETAIL],0
    jne .fail
    ; No global image channels => no Modular group header there.
    mov dword [rbp+84],40
    mov rax,[rbp+24]
    mov [rbx+JM_BUF],rax
    mov rax,[rbp+32]
    mov [rbx+JM_LEN],rax
    shl rax,3
    mov [rbx+JM_BITEND],rax
    mov qword [rbx+JM_BITPOS],0
    mov ecx,2
    call JxlM_Bits
    mov [rbp+80],eax
    mov dword [rbx+JM_INITCNT],3
    mov eax,[rsp+56]
    inc eax
    mov [rbx+JM_DSSID],eax
    lea rdi,[rbx+JM_INIT]
    mov ecx,3
.channels:
    mov [rdi+8],r12d
    mov [rdi+12],r13d
    add rdi,64
    loop .channels
    call JxlM_DecodeStream
    test eax,eax
    jnz .fail
    lea rax,[rbx+JM_CUR]
    mov [rbx+JM_UNDOBASE],rax
    mov eax,[rbx+JM_CURCNT]
    mov [rbx+JM_UNDOCNT],eax
    lea rax,[rbx+JM_TRANSS]
    mov [rbx+JM_UNDOTRANS],rax
    mov eax,[rbx+JM_TRANSSCNT]
    mov [rbx+JM_UNDOTRCNT],eax
    lea rax,[rbx+JM_WPCUR]
    mov [rbx+JM_WPUNDO],rax
    call JxlM_UndoTransforms
    test eax,eax
    jnz .fail
    cmp dword [rbx+JM_DETAIL],0
    jne .fail
    cmp dword [rbx+JM_UNDOCNT],3
    jne .fail
    lea r15,[rbx+JM_CUR]
    mov r10d,3
.check:
    cmp [r15+8],r12d
    jne .fail
    cmp [r15+12],r13d
    jne .fail
    cmp qword [r15],0
    je .fail
    add r15,64
    dec r10d
    jnz .check
    lea r15,[rbx+JM_CUR]
    mov rdi,[rbp+48]
    mov r10d,3
.copy:
    mov rsi,[r15]
    mov ecx,r14d
    rep movsd
    add r15,64
    dec r10d
    jnz .copy
    mov rax,[rbx+JM_BITPOS]
    mov [rbp+88],rax
    cmp dword [rsp+32],0
    je .success
    mov dword [rbp+84],70
    ; Number of transform blocks is ceil(log2(N)) bits plus one.
    mov eax,r14d
    dec eax
    xor ecx,ecx
    test eax,eax
    jz .count
    bsr ecx,eax
    inc ecx
    call JxlM_Bits
    jmp .have_count
.count:
    xor eax,eax
.have_count:
    inc eax
    cmp eax,r14d
    ja .fail
    mov [rsp+36],eax
    lea rax,[r12+7]
    shr rax,3
    mov [rsp+40],eax
    lea rcx,[r13+7]
    shr rcx,3
    mov [rsp+44],ecx
    imul eax,ecx
    mov [rsp+48],eax
    add eax,[rsp+36]
    lea eax,[r14+rax*2]
    mov [rsp+52],eax
    cmp rax,[rbp+104]
    ja .fail
    ; ACMetadata stream id = 1+2*num_dc_groups+group_id.
    mov dword [rbx+JM_INITCNT],4
    mov eax,[rsp+60]
    lea eax,[rax*2+1]
    add eax,[rsp+56]
    mov [rbx+JM_DSSID],eax
    lea rdi,[rbx+JM_INIT]
    xor eax,eax
    mov ecx,32
    rep stosq
    lea rdi,[rbx+JM_INIT]
    mov eax,[rsp+40]
    mov ecx,[rsp+44]
    mov [rdi+8],eax
    mov [rdi+12],ecx
    mov dword [rdi+16],3
    mov dword [rdi+20],3
    mov [rdi+64+8],eax
    mov [rdi+64+12],ecx
    mov dword [rdi+64+16],3
    mov dword [rdi+64+20],3
    mov eax,[rsp+36]
    mov [rdi+128+8],eax
    mov dword [rdi+128+12],2
    mov [rdi+192+8],r12d
    mov [rdi+192+12],r13d
    call JxlM_DecodeStream
    test eax,eax
    jnz .fail
    lea rax,[rbx+JM_CUR]
    mov [rbx+JM_UNDOBASE],rax
    mov eax,[rbx+JM_CURCNT]
    mov [rbx+JM_UNDOCNT],eax
    lea rax,[rbx+JM_TRANSS]
    mov [rbx+JM_UNDOTRANS],rax
    mov eax,[rbx+JM_TRANSSCNT]
    mov [rbx+JM_UNDOTRCNT],eax
    lea rax,[rbx+JM_WPCUR]
    mov [rbx+JM_WPUNDO],rax
    call JxlM_UndoTransforms
    test eax,eax
    jnz .fail
    cmp dword [rbx+JM_DETAIL],0
    jne .fail
    cmp dword [rbx+JM_UNDOCNT],4
    jne .fail
    lea r15,[rbx+JM_CUR]
    lea r11,[rbx+JM_INIT]
    mov r10d,4
.meta_check:
    mov eax,[r11+8]
    cmp [r15+8],eax
    jne .fail
    mov eax,[r11+12]
    cmp [r15+12],eax
    jne .fail
    cmp qword [r15],0
    je .fail
    add r15,64
    add r11,64
    dec r10d
    jnz .meta_check
    lea r15,[rbx+JM_CUR]
    mov rdi,[rbp+96]
    mov r10d,4
.meta_copy:
    mov rsi,[r15]
    mov ecx,[r15+8]
    imul ecx,[r15+12]
    rep movsd
    add r15,64
    dec r10d
    jnz .meta_copy
    mov eax,[rsp+36]
    mov [rbp+112],eax
    mov eax,[rsp+48]
    mov [rbp+116],eax
    mov rax,[rbx+JM_BITPOS]
    mov [rbp+120],rax
.success:
    mov dword [rbp+84],0
    mov eax,1
    jmp .done
.fail:
    mov eax,[rbx+JM_DETAIL]
    add [rbp+84],eax
.arg:
    xor eax,eax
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
