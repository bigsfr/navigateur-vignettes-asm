; V91 : preuve d'une peinture COMPLETE, et non simple instant sans worker.
; L'appelant doit posseder paintActive pour proteger entries contre le scan.
; Snapshots fixes, aucune ecriture dans entrées, cache ou état des workers.
%define PFINAL91_GEN      0
%define PFINAL91_COUNT    4
%define PFINAL91_START    8
%define PFINAL91_END      12
%define PFINAL91_WINDOW   16
%define PFINAL91_SIZE     20
%define PFINAL91_SCROLL   24
%define PFINAL91_COLS     28
%define PFINAL91_GRIDX    32
%define PFINAL91_DONE     36
%define PFINAL91_FAIL     40
%define PFINAL91_EPOCH    44
%define PFINAL91_ENTRIES  48
%define PFINAL91_READY    56
%define PFINAL91_REFUSED  60
%define PFINAL91_BYTES    64

; rcx = PFINAL91_BYTES output (aligned not required); eax=1 admissible.
; Only volatile registers. Large inventories: window terminal, not all files.
PaintFinalSnapshot:
    mov r10,rcx
    cmp dword [closing],0
    jne .no
    cmp dword [scanLock],0
    jne .no
    cmp dword [scanQuiesce],0
    jne .no
    cmp dword [scanAppendActive],0
    jne .no
    cmp dword [scanInventoryReady],1
    jne .no
    cmp dword [zoomApplyGen],0
    jne .no
    cmp dword [scanReqAnchorValid],0
    jne .no
    cmp dword [activeDecode],0
    jne .no
    mov eax,[generation]
    test eax,eax
    jz .no
    cmp eax,[finalPaintGen]
    je .no
    cmp eax,[scanGen]
    jne .no
    cmp eax,[uiScanDoneGen]
    jne .no
    mov [r10+PFINAL91_GEN],eax
    mov eax,[count]
    test eax,eax
    jz .no
    cmp eax,MAXENT
    ja .no
    cmp eax,[queueCount]
    jne .no
    mov [r10+PFINAL91_COUNT],eax
    mov edx,[visStart]
    mov ecx,[visEnd]
    cmp edx,ecx
    jae .no
    cmp ecx,eax
    ja .no
    mov [r10+PFINAL91_START],edx
    mov [r10+PFINAL91_END],ecx
    mov eax,[windowGen]
    mov [r10+PFINAL91_WINDOW],eax
    mov eax,[thumbSize]
    test eax,eax
    jz .no
    cmp eax,[scanThumbSize]
    jne .no
    mov [r10+PFINAL91_SIZE],eax
    mov eax,[scrollY]
    mov [r10+PFINAL91_SCROLL],eax
    mov eax,[gridCols]
    test eax,eax
    jz .no
    mov [r10+PFINAL91_COLS],eax
    mov eax,[gridStartX]
    mov [r10+PFINAL91_GRIDX],eax
    mov eax,[doneCount]
    mov [r10+PFINAL91_DONE],eax
    mov edx,[failCount]
    mov [r10+PFINAL91_FAIL],edx
    cmp dword [r10+PFINAL91_COUNT],DECODE_ALL_MAX
    ja .window
    add rax,rdx                 ; no 32-bit wrap in the completeness check
    mov edx,[r10+PFINAL91_COUNT]
    cmp rax,rdx
    jb .no
.window:
    mov eax,[queueTicket+4]
    test eax,1                  ; odd publication is never admissible
    jnz .no
    mov [r10+PFINAL91_EPOCH],eax
    mov r11,[entries]
    test r11,r11
    jz .no
    mov [r10+PFINAL91_ENTRIES],r11
    mov dword [r10+PFINAL91_READY],0
    mov dword [r10+PFINAL91_REFUSED],0
    mov r9d,[r10+PFINAL91_START]
.loop:
    cmp r9d,[r10+PFINAL91_END]
    jae .recheck
    imul rax,r9,ENTRY_SIZE
    lea r8,[r11+rax]
    mov eax,[r8+E_STATE]
    cmp eax,1
    je .ready
    cmp eax,2
    jne .no
    inc dword [r10+PFINAL91_REFUSED]
    jmp .terminal
.ready:
    cmp qword [r8+E_THUMB],0
    je .no
    cmp dword [r8+328],0
    jle .no
    cmp dword [r8+332],0
    jle .no
    inc dword [r10+PFINAL91_READY]
.terminal:
    mov eax,[r10+PFINAL91_GEN]
    cmp [r8+E_JOB_GEN],eax
    jne .no
    mov eax,[r10+PFINAL91_SIZE]
    cmp [r8+E_JOB_SIZE],eax
    jne .no
    inc r9d
    jmp .loop
.recheck:
    ; A scanner may request quiescence while we read, but cannot free
    ; entries while paintActive is held. Never publish that snapshot.
    cmp dword [closing],0
    jne .no
    cmp dword [scanLock],0
    jne .no
    cmp dword [scanQuiesce],0
    jne .no
    cmp dword [scanAppendActive],0
    jne .no
    cmp dword [scanInventoryReady],1
    jne .no
    cmp dword [zoomApplyGen],0
    jne .no
    cmp dword [scanReqAnchorValid],0
    jne .no
    cmp dword [activeDecode],0
    jne .no
    mov eax,[r10+PFINAL91_GEN]
    cmp eax,[generation]
    jne .no
    cmp eax,[scanGen]
    jne .no
    cmp eax,[uiScanDoneGen]
    jne .no
    cmp eax,[finalPaintGen]
    je .no
    mov eax,[r10+PFINAL91_COUNT]
    cmp eax,[count]
    jne .no
    cmp eax,[queueCount]
    jne .no
    mov eax,[r10+PFINAL91_START]
    cmp eax,[visStart]
    jne .no
    mov eax,[r10+PFINAL91_END]
    cmp eax,[visEnd]
    jne .no
    mov eax,[r10+PFINAL91_WINDOW]
    cmp eax,[windowGen]
    jne .no
    mov eax,[r10+PFINAL91_SIZE]
    cmp eax,[thumbSize]
    jne .no
    cmp eax,[scanThumbSize]
    jne .no
    mov eax,[r10+PFINAL91_SCROLL]
    cmp eax,[scrollY]
    jne .no
    mov eax,[r10+PFINAL91_COLS]
    cmp eax,[gridCols]
    jne .no
    mov eax,[r10+PFINAL91_GRIDX]
    cmp eax,[gridStartX]
    jne .no
    mov eax,[r10+PFINAL91_DONE]
    cmp eax,[doneCount]
    jne .no
    mov eax,[r10+PFINAL91_FAIL]
    cmp eax,[failCount]
    jne .no
    mov eax,[r10+PFINAL91_EPOCH]
    cmp eax,[queueTicket+4]
    jne .no
    mov rax,[r10+PFINAL91_ENTRIES]
    cmp rax,[entries]
    jne .no
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; rcx=before, rdx=after; eax=1 only if all fields coincide.
PaintFinalMatch:
    mov r8d,PFINAL91_BYTES/8
.loop:
    mov rax,[rcx]
    cmp rax,[rdx]
    jne .no
    add rcx,8
    add rdx,8
    dec r8d
    jnz .loop
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; Timer fallback. Guard entries exactly as PaintGrid does. No invalidation
; unless a missing final paint is presently possible; cheap normal case.
PaintFinalMayRetry:
    mov eax,[generation]
    cmp eax,[finalPaintGen]
    je .no
    cmp dword [scanQuiesce],0
    jne .no
    lock inc dword [paintActive]
    cmp dword [scanQuiesce],0
    jne .lockedno
    push rbp
    mov rbp,rsp
    sub rsp,112
    lea rcx,[rbp-PFINAL91_BYTES]
    call PaintFinalSnapshot
    lock dec dword [paintActive]
    leave
    ret
.lockedno:
    lock dec dword [paintActive]
.no:
    xor eax,eax
    ret
