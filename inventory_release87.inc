; Full rescan only, under scanLock and quiescence. Inventory identity and all
; decode data will be overwritten by AddFile *before* republishing any index.
; A zoom reuses inventory and must instead reset every entry, including failures.
; A worker sets residentBits before publishing E_STATE=1; UI eviction clears
; the bit before publishing E_STATE=0. Neither owner can be active here.
InventoryRelease87:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    sub rsp,32
    mov r12d,[count]
    test r12d,r12d
    jz .done
    mov r13,[entries]
    lea rsi,[residentBits]
    xor ebx,ebx
.word:
    mov edi,ebx
    shr edi,6
    mov rdi,[rsi+rdi*8]
.bits:
    test rdi,rdi
    jz .next
    bsf rax,rdi
    lea rdx,[rdi-1]
    and rdi,rdx
    add eax,ebx
    cmp eax,r12d
    jae .done                     ; last partial word, do not inspect outside count
    imul rax,ENTRY_SIZE
    mov rcx,[r13+rax+E_THUMB]
    mov qword [r13+rax+E_THUMB],0
    test rcx,rcx
    jz .bits
    call DeleteObject
    jmp .bits
.next:
    add ebx,64
    cmp ebx,r12d
    jb .word
.done:
    add rsp,32
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
