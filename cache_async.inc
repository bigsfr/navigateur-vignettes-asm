; 512 bounded metadata slots, with strict V74 payload byte ceiling; page-sized allocations on demand; idle trim.
; State 0 free, 1 filling, 2 ready, 3 writer-owned. x86 TSO + locked claims.
%define CA_SLOTS 512
%define CA_MAX_BYTES (128*266240)
%define CA_ENTRY 64
%define CA_PTR 8
%define CA_CAP 16
%define CA_STRIDE 448
%define CA_KEEP 8
%define CA_HEADROOM 352

section .bss
alignb 64
cacheAsyncSlots resb CA_STRIDE*CA_SLOTS
cacheAsyncNext resd 1
cacheAsyncDrops resd 1
cacheAsyncQueued resd 1
cacheAsyncCompleted resd 1
cacheAsyncAllocFails resd 1
cacheAsyncBudgetDrops resd 1
alignb 8
cacheAsyncBytes resq 1
section .text

; rcx entry, rdx original per-worker scratch, eax 1 copied or 0 dropped.
; Snapshot's HBITMAP never owned by writer. Pixels are copied before
; returning to decoder, while the entry and scratch are still exclusive.
CacheAsyncPush:
    push rbp
    mov rbp,rsp
    push rsi
    push rdi
    sub rsp,96
    mov [rbp-24],rcx
    mov [rbp-32],rdx
    mov eax,[rcx+328]
    dec eax
    cmp eax,255
    ja .no
    mov eax,[rcx+332]
    dec eax
    cmp eax,255
    ja .no
    mov eax,[rcx+328]
    imul eax,[rcx+332]
    lea eax,[rax*4+CA_HEADROOM+4095]
    and eax,-4096
    mov [rbp-40],rax
    lea r10,[cacheAsyncSlots]
    mov ecx,CA_SLOTS
.scan:
    cmp dword [r10],0       ; no locked traffic for already busy slots
    jne .busy
    xor eax,eax
    mov edx,1
    lock cmpxchg [r10],edx
    je .claimed
.busy:
    add r10,CA_STRIDE
    dec ecx
    jnz .scan
.drop:
    lock inc dword [cacheAsyncDrops]
.no:
    xor eax,eax
    jmp .done
.claimed:
    mov [rbp-48],r10
    mov rax,[rbp-40]
    cmp [r10+CA_CAP],rax
    jae .copy
    ; Free inadequate buffer before allocation: no transient double charge,
    ; if allocation fails a free slot's dropped cache is harmless.
    mov rcx,[r10+CA_PTR]
    test rcx,rcx
    jz .allocate
    xor edx,edx
    mov r8d,0x8000
    call VirtualFree
    test eax,eax
    jz .allocfail
    mov r10,[rbp-48]
    mov rax,[r10+CA_CAP]
    lock sub [cacheAsyncBytes],rax
    mov qword [r10+CA_PTR],0
    mov qword [r10+CA_CAP],0
.allocate:
    ; Reserve before allocation, including concurrent in-flight allocations.
    ; CAS keeps the old 34,078,720-byte ceiling even with 512 slots.
    mov rax,[cacheAsyncBytes]
.reserve:
    mov rdx,rax
    add rdx,[rbp-40]
    cmp rdx,CA_MAX_BYTES
    ja .budgetdrop
    lock cmpxchg [cacheAsyncBytes],rdx
    jne .reserve
    xor ecx,ecx
    mov rdx,[rbp-40]
    mov r8d,0x3000
    mov r9d,4
    call VirtualAlloc
    test rax,rax
    jz .rollbackreserve
    mov r10,[rbp-48]
    mov [r10+CA_PTR],rax
    mov rax,[rbp-40]
    mov [r10+CA_CAP],rax
.copy:
    mov r10,[rbp-48]
    mov r8,[rbp-24]
    mov rsi,r8
    lea rdi,[r10+CA_ENTRY]
    mov ecx,ENTRY_SIZE/8
    rep movsq
    mov qword [r10+CA_ENTRY+E_THUMB],0
    mov rsi,[rbp-32]
    add rsi,32
    mov rdi,[r10+CA_PTR]
    add rdi,32
    mov ecx,[r8+328]
    imul ecx,[r8+332]
    rep movsd
    mov eax,2
    xchg [r10],eax
    lock inc dword [cacheAsyncQueued]
    mov eax,1
    jmp .done
.rollbackreserve:
    mov rax,[rbp-40]
    lock sub [cacheAsyncBytes],rax
.allocfail:
    lock inc dword [cacheAsyncAllocFails]
    jmp .freeclaim
.budgetdrop:
    lock inc dword [cacheAsyncBudgetDrops]
.freeclaim:
    mov r10,[rbp-48]
    xor eax,eax
    xchg [r10],eax
    jmp .drop
.done:
    add rsp,96
    pop rdi
    pop rsi
    pop rbp
    ret

; Single consumer, round-robin: an occupied slot cannot starve.
; rax slot or 0. No reads until atomic acquire returns 2.
CacheAsyncTake:
    mov r8d,[cacheAsyncNext]
    mov ecx,CA_SLOTS
.scan:
    mov r10d,r8d
    imul r10,CA_STRIDE
    lea rdx,[cacheAsyncSlots]
    add r10,rdx
    cmp dword [r10],2       ; claim only ready slots
    jne .next
    mov eax,2
    mov edx,3
    lock cmpxchg [r10],edx
    je .got
.next:
    inc r8d
    and r8d,CA_SLOTS-1
    dec ecx
    jnz .scan
    xor eax,eax
    ret
.got:
    inc r8d
    and r8d,CA_SLOTS-1
    mov [cacheAsyncNext],r8d
    mov rax,r10
    ret
CacheAsyncRelease:
    xor eax,eax
    xchg [rcx],eax
    ret

 ; Idle writer claims only free higher slots with CAS. No ready or
; writer-owned buffer can be released under concurrent producers.
CacheAsyncTrim:
    push rbp
    mov rbp,rsp
    push rsi
    push rdi
    sub rsp,32
    lea rsi,[cacheAsyncSlots+CA_KEEP*CA_STRIDE]
    mov edi,CA_SLOTS-CA_KEEP
.loop:
    cmp qword [rsi+CA_PTR],0
    je .next
    xor eax,eax
    mov edx,1
    lock cmpxchg [rsi],edx
    jne .next
    mov rcx,[rsi+CA_PTR]
    test rcx,rcx
    jz .release
    xor edx,edx
    mov r8d,0x8000
    call VirtualFree
    test eax,eax
    jz .release
    mov rax,[rsi+CA_CAP]
    lock sub [cacheAsyncBytes],rax
    mov qword [rsi+CA_PTR],0
    mov qword [rsi+CA_CAP],0
.release:
    xor eax,eax
    xchg [rsi],eax
.next:
    add rsi,CA_STRIDE
    dec edi
    jnz .loop
    add rsp,32
    pop rdi
    pop rsi
    pop rbp
    ret

; Normal .v18 reserved header bytes now hold an optional CRC32C marker.
; Old records with both reserved DWORDs zero are still readable. New
; records protect exact header+pixels, with CRC field treated as zero.
%define CA_CRC_MARKER 0x31435243 ; CRC1
CacheNormalPackCRC:
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov [rbp-8],rcx
    mov dword [rcx+24],0
    mov dword [rcx+28],CA_CRC_MARKER
    call DCCacheCRC
    mov rcx,[rbp-8]
    mov [rcx+24],eax
    leave
    ret
CacheNormalValidateCRC:
    cmp rdx,32
    jb .bad
    cmp rdx,262176
    ja .bad
    cmp qword [rcx+24],0     ; legacy exact-size records
    je .good
    cmp dword [rcx+28],CA_CRC_MARKER
    jne .bad
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov [rbp-8],rcx
    mov eax,[rcx+24]
    mov [rbp-16],eax
    mov dword [rcx+24],0
    call DCCacheCRC
    mov rcx,[rbp-8]
    mov edx,[rbp-16]
    mov [rcx+24],edx        ; restore scratch (not the disk)
    cmp eax,edx
    sete al
    movzx eax,al
    leave
    ret
.good:
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret
