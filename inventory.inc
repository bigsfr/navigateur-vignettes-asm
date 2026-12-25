; Stable inventory arena. Only ScanThread calls this function. Virtual address
; stays valid until process exit; each 4096 entries commits 1.5 MiB (page aligned).
; Capacity is 1,048,576 × 384 bytes = 384 MiB committed high water at most.
; ecx=index -> rax=entry or 0; allocation failure is sticky until next full scan.
InventoryEnsureEntry:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],ecx
    cmp ecx,MAXENT
    jae .fail
    cmp dword [inventoryAllocFailed],0
    jne .fail
    cmp qword [entries],0
    jne .havebase
    xor ecx,ecx
    mov edx,MAXENT*ENTRY_SIZE
    mov r8d,MEM_RESERVE
    mov r9d,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .allocfail
    mov [entries],rax
.havebase:
    mov eax,[rbp-8]
    cmp eax,[entryCommitted]
    jb .address
    ; Caller only appends next index, so no holes can be published.
    mov eax,[entryCommitted]
    imul rax,ENTRY_SIZE
    mov rcx,[entries]
    add rcx,rax
    mov [rbp-16],rcx
    mov edx,INVENTORY_BATCH*ENTRY_SIZE
    mov r8d,MEM_COMMIT
    mov r9d,PAGE_READWRITE
    call VirtualAlloc
    cmp rax,[rbp-16]
    jne .allocfail
    add dword [entryCommitted],INVENTORY_BATCH
.address:
    mov eax,[rbp-8]
    ; Defensive fail if not a sequential append (should never happen).
    cmp eax,[entryCommitted]
    jae .allocfail
    imul rax,ENTRY_SIZE
    add rax,[entries]
    leave
    ret
.allocfail:
    mov dword [inventoryAllocFailed],1
.fail:
    xor eax,eax
    leave
    ret

; Copy a currently selected path while holding the same reader handshake as
; painting. Release before ShellExecute / DoDragDrop, which can pump messages.
; rcx -> caller-owned 260-byte destination, eax 1 success, 0 no selection.
InventoryCopySelectedPath:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    cmp dword [scanQuiesce],0
    jne .fail
    lock inc dword [paintActive]
    cmp dword [scanQuiesce],0
    jne .releaseFail
    mov eax,[selIndex]
    test eax,eax
    js .releaseFail
    cmp eax,[count]
    jae .releaseFail
    imul rax,ENTRY_SIZE
    add rax,[entries]
    lea rdx,[rax+E_PATH]
    mov rcx,[rbp-8]
    mov r8d,260
    call lstrcpynA
    lock dec dword [paintActive]
    mov eax,1
    leave
    ret
.releaseFail:
    lock dec dword [paintActive]
.fail:
    xor eax,eax
    leave
    ret
