; Liar-soft WCG standalone two independent word-palette planes.
; Format facts GARbro ImageWCG.cs (MIT), original NASM.
; 2 expected sections, exact sizes, bounded MSB bit streams, zero padding.
DecodeVnWcgNative:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rbx
    mov [rbp-16],rsi
    mov [rbp-24],rdi
    mov [rbp-32],r12
    mov [rbp-40],r13
    mov [rbp-48],r14
    mov [rbp-56],r15
    mov r12,r9
    mov rsi,rcx
    mov [rbp-64],rdx
    mov [rbp-72],rsi
    mov dword [r12+INF_DETAIL],80+(18<<8)
    cmp rdx,16
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    mov eax,[rsi]
    cmp eax,0x02714757
    je .head
    cmp eax,0xf2714757
    jne .unsupported
.head:
    cmp word [rsi+4],0x20
    jne .unsupported
    mov r14d,[rsi+8]
    mov r15d,[rsi+12]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    mov rsi,[rbp-72]
    mov r13,rsi
    add r13,[rbp-64]
    add rsi,16
    mov dword [rbp-80],2        ; destination word offset: R/alpha, then B/G
.section:
    lea rax,[rsi+12]
    cmp rax,r13
    ja .bad
    mov rax,[rbp-88]
    add rax,rax
    cmp eax,[rsi]
    jne .bad
    movzx ebx,word [rsi+8]
    test ebx,ebx
    jz .bad
    mov eax,[rsi+4]
    test eax,eax
    jz .bad
    lea rdx,[rsi+12]
    mov [rbp-96],rdx           ; palette words
    lea rsi,[rdx+rbx*2]
    lea r14,[rsi+rax]           ; exclusive section end
    cmp r14,r13
    ja .bad
    mov [rbp-104],rbx
    mov dword [rbp-108],3
    mov dword [rbp-112],6
    cmp ebx,0x1002
    jb .bitsetup
    mov dword [rbp-108],4
    mov dword [rbp-112],14
.bitsetup:
    mov rbx,[rbp-88]
    mov rdi,[r12+INF_OUTPTR]
    mov eax,[rbp-80]
    add rdi,rax
    xor r15d,r15d              ; number of unread bits in current byte
    xor r10d,r10d              ; bit reservoir
.symbol:
    test rbx,rbx
    jz .sectionend
    mov dword [rbp-116],1
    mov ecx,[rbp-108]
    call .bits
    test edx,edx
    jz .bad
    test eax,eax
    jnz .indexlen
    mov ecx,4
    call .bits
    test edx,edx
    jz .bad
    add eax,2
    mov [rbp-116],eax
    mov ecx,[rbp-108]
    call .bits
    test edx,edx
    jz .bad
    test eax,eax
    jz .bad
.indexlen:
    dec eax
    jnz .lengthcode
    mov ecx,1
    call .bits
    test edx,edx
    jz .bad
    jmp .put
.lengthcode:
    mov [rbp-120],eax
    cmp eax,[rbp-112]
    jb .payload
.extend:
    mov ecx,1
    call .bits
    test edx,edx
    jz .bad
    test eax,eax
    jz .payload
    inc dword [rbp-120]
    cmp dword [rbp-120],15
    ja .bad
    jmp .extend
.payload:
    mov ecx,[rbp-120]
    call .bits
    test edx,edx
    jz .bad
    mov ecx,[rbp-120]
    bts eax,ecx
.put:
    cmp eax,[rbp-104]
    jae .bad
    mov rdx,[rbp-96]
    movzx eax,word [rdx+rax*2]
    cmp dword [rbp-80],2
    jne .copy
    xor eax,0xff00             ; alpha stored inverted
.copy:
    mov ecx,[rbp-116]
    cmp rcx,rbx
    ja .bad
    sub rbx,rcx
.write:
    mov [rdi],ax
    add rdi,4
    dec ecx
    jnz .write
    jmp .symbol
.sectionend:
    cmp rsi,r14
    jne .bad
    test r10b,r10b             ; unread tail bits must be zero
    jnz .bad
    cmp dword [rbp-80],0
    je .all
    mov dword [rbp-80],0
    jmp .section
.all:
    cmp rsi,r13
    jne .bad
    jmp DecodeVnNative.ok
; get ecx bits MSB first, bounded by section end; eax result, edx success.
.bits:
    xor eax,eax
.bitloop:
    test r15d,r15d
    jnz .available
    cmp rsi,r14
    jae .eof
    movzx r10d,byte [rsi]
    inc rsi
    mov r15d,8
.available:
    shl r10b,1
    adc eax,eax
    dec r15d
    dec ecx
    jnz .bitloop
    mov edx,1
    ret
.eof:
    xor edx,edx
    ret
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
.unsupported:
    jmp DecodeVnNative.unsupported
