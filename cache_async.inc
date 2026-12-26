; 128 bounded owned buffers (33.05 MiB address space; touched pages only). Producer never waits for disk or lends GDI handles.
; State 0 free, 1 filling, 2 ready, 3 writer-owned. x86 TSO + locked claims.
%define CA_SLOTS 128
%define CA_ENTRY 64
%define CA_SCRATCH 448
%define CA_STRIDE 270784

section .bss
alignb 64
cacheAsyncSlots resb CA_STRIDE*CA_SLOTS
cacheAsyncNext resd 1
cacheAsyncDrops resd 1
cacheAsyncQueued resd 1
cacheAsyncCompleted resd 1
section .text

; rcx entry, rdx original per-worker scratch, eax 1 copied or 0 dropped.
; Snapshot's HBITMAP never owned by writer. Pixels are copied before
; returning to decoder, while the entry and scratch are still exclusive.
CacheAsyncPush:
    push rbp
    mov rbp,rsp
    push rsi
    push rdi
    mov eax,[rcx+328]
    dec eax
    cmp eax,255
    ja .no
    mov eax,[rcx+332]
    dec eax
    cmp eax,255
    ja .no
    mov r8,rcx
    mov r9,rdx
    lea r10,[cacheAsyncSlots]
    mov ecx,CA_SLOTS
.scan:
    cmp dword [r10],0       ; no locked traffic for already busy slots
    jne .busy
    xor eax,eax
    mov edx,1
    lock cmpxchg [r10],edx
    je .copy
.busy:
    add r10,CA_STRIDE
    dec ecx
    jnz .scan
    lock inc dword [cacheAsyncDrops]
.no:
    xor eax,eax
    jmp .done
.copy:
    mov rsi,r8
    lea rdi,[r10+CA_ENTRY]
    mov ecx,ENTRY_SIZE/8
    rep movsq
    mov qword [r10+CA_ENTRY+E_THUMB],0
    lea rsi,[r9+32]
    lea rdi,[r10+CA_SCRATCH+32]
    mov ecx,[r8+328]
    imul ecx,[r8+332]
    rep movsd
    mov eax,2
    xchg [r10],eax
    lock inc dword [cacheAsyncQueued]
    mov eax,1
.done:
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
