; Experimental tree expansion. File enumeration stays off UI thread;
; UI owns all TreeView calls and path records. The 16-byte header has
; count and insert-error flag, followed by request id. Zero id means idle.
; Bounded: at most four enumeration workers, eight complete posted batches
; and 128 children per batch. Only slot indexes travel in window messages.
%define TREE88_WORKERS 4
%define TREE88_SLOTS 8
%define TREE88_ROWS 128
%define TREE88_ROW_SIZE 520
%define TREE88_HEADER 40
%define TREE88_BATCH_SIZE (TREE88_HEADER+TREE88_ROWS*TREE88_ROW_SIZE)
%define TREE88_JOB_SIZE 280
section .bss align=8
tree88Sequence resq 1             ; UI only, zero is never a request
tree88Workers resd 1
alignb 8
tree88Slots resq TREE88_SLOTS
tree88JobIds resq TREE88_WORKERS
tree88Cancelled resq TREE88_WORKERS
section .data
szTree88Loading db "Chargement...",0
szTree88Retry db "Lecture incomplete : replier puis rouvrir",0
section .text

; Clear children of a live parent; UI only.
TreeClearChildren88:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
.loop:
    mov rcx,[hwndTree]
    mov edx,TVM_GETNEXTITEM
    mov r8d,TVGN_CHILD
    mov r9,[rbp-8]
    call SendMessageA
    test rax,rax
    jz .done
    mov rcx,[hwndTree]
    mov edx,TVM_DELETEITEM
    xor r8d,r8d
    mov r9,rax
    call SendMessageA
    test eax,eax
    jnz .loop
.done:
    leave
    ret

; UI only: cancel an existing request without touching a worker's heap.
; A slot can be reused concurrently: cancellation stores the unique ID, not
; a boolean, so a late cancellation cannot affect a different request.
TreeCancel88:
    mov rax,[rcx-8]
    test rax,rax
    jz .done
    mov qword [rcx-8],0
    lea r10,[tree88JobIds]
    lea r11,[tree88Cancelled]
    xor edx,edx
.loop:
    cmp [r10+rdx*8],rax
    je .cancel
    inc edx
    cmp edx,TREE88_WORKERS
    jb .loop
.done:
    ret
.cancel:
    mov [r11+rdx*8],rax
    ret

; RCX=request ID, returns 1 when UI cancelled the request.
TreeCancelled88:
    lea r10,[tree88Cancelled]
    xor edx,edx
.loop:
    cmp [r10+rdx*8],rcx
    je .yes
    inc edx
    cmp edx,TREE88_WORKERS
    jb .loop
    xor eax,eax
    ret
.yes:
    mov eax,1
    ret

; TreeStart88(parent, path) -> 1 started, 0 cancel this expansion.
TreeStart88:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov qword [rbp-40],-1
    mov rcx,rdx
    call TreeCancel88
    mov rcx,[rbp-16]
    call lstrlenA
    test eax,eax
    jz .fail0
    cmp eax,256
    jae .fail0
    cmp dword [closing],0
    jne .fail0
    mov eax,1
    lock xadd [tree88Workers],eax
    cmp eax,TREE88_WORKERS
    jae .failcount
    call GetProcessHeap
    mov rcx,rax
    mov edx,HEAP_ZERO_MEMORY
    mov r8d,TREE88_JOB_SIZE
    call HeapAlloc
    mov [rbp-24],rax
    test rax,rax
    jz .failcount
    mov rcx,[rbp-8]
    mov [rax],rcx
    inc qword [tree88Sequence]
    jnz .id
    inc qword [tree88Sequence]
.id:
    mov rcx,[tree88Sequence]
    mov [rbp-32],rcx
    mov [rax+8],rcx
    ; Claim a stable slot for this worker before it starts.
    lea r11,[tree88JobIds]
    xor r10d,r10d
.claim:
    xor eax,eax
    mov rdx,[rbp-32]
    lock cmpxchg [r11+r10*8],rdx
    jz .claimed
    inc r10d
    cmp r10d,TREE88_WORKERS
    jb .claim
    jmp .freejob
.claimed:
    mov [rbp-40],r10
    lea r11,[tree88Cancelled]
    mov qword [r11+r10*8],0
    mov rax,[rbp-24]
    mov [rax+276],r10d
    lea rcx,[rax+16]
    mov rdx,[rbp-16]
    mov r8d,260
    call lstrcpynA
    xor ecx,ecx
    xor edx,edx
    lea r8,[TreeWorker88]
    mov r9,[rbp-24]
    mov qword [rsp+32],0
    mov qword [rsp+40],0
    call CreateThread
    test rax,rax
    jz .freejob
    mov rcx,rax
    call CloseHandle
    ; A worker never touches UI memory. Its posted result is processed
    ; after the expanding notification returns to the message loop.
    mov rax,[rbp-16]
    mov rcx,[rbp-32]
    mov qword [rax-16],0
    mov [rax-8],rcx
    mov rcx,[rbp-8]
    call TreeClearChildren88
    mov rcx,[rbp-8]
    lea rdx,[szTree88Loading]
    call TreeDummyWithText88
    mov eax,1
    leave
    ret
.freejob:
    mov rdx,[rbp-40]
    cmp rdx,-1
    je .freejob_heap
    lea r11,[tree88JobIds]
    xor eax,eax
    xchg [r11+rdx*8],rax
.freejob_heap:
    mov rcx,[rbp-24]
    call TreeFree88
.failcount:
    lock dec dword [tree88Workers]
.fail0:
    xor eax,eax
    leave
    ret

TreeFree88:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    test rcx,rcx
    jz .done
    call GetProcessHeap
    mov rcx,rax
    xor edx,edx
    mov r8,[rbp-8]
    call HeapFree
.done:
    leave
    ret

; Batch allocation from private job. RCX=job, EDX=first.
TreeBatchNew88:
    push rbp
    mov rbp,rsp
    sub rsp,80
    mov [rbp-8],rcx
    mov [rbp-16],edx
    call GetProcessHeap
    mov rcx,rax
    mov edx,HEAP_ZERO_MEMORY
    mov r8d,TREE88_BATCH_SIZE
    call HeapAlloc
    test rax,rax
    jz .done
    mov rcx,[rbp-8]
    mov rdx,[rcx]
    mov [rax],rdx
    mov rdx,[rcx+8]
    mov [rax+8],rdx
    mov edx,[rbp-16]
    mov [rax+16],edx
.done:
    leave
    ret

; Publish a completed batch through an owned slot. Never block the UI.
; On success ownership moves to UI, on failure this function frees it.
TreePublish88:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx
.retry:
    cmp dword [closing],0
    jne .discard
    mov rax,[rbp-8]
    mov rcx,[rax+8]
    call TreeCancelled88
    test eax,eax
    jnz .discard
    xor r10d,r10d
    lea r11,[tree88Slots]
.claim:
    xor eax,eax
    mov rdx,[rbp-8]
    lock cmpxchg [r11+r10*8],rdx
    jz .claimed
    inc r10d
    cmp r10d,TREE88_SLOTS
    jb .claim
    mov ecx,2
    call Sleep
    jmp .retry
.claimed:
    mov [rbp-16],r10
    mov rcx,[hwndMain]
    mov edx,WM_APP_TREE_BATCH88
    mov r8,r10
    xor r9d,r9d
    call PostMessageA
    test eax,eax
    jnz .success
    ; If a wake already consumed the slot, never free another owner.
    lea r11,[tree88Slots]
    mov r10,[rbp-16]
    mov rax,[rbp-8]
    xor edx,edx
    lock cmpxchg [r11+r10*8],rdx
    jne .success
.discard:
    mov rcx,[rbp-8]
    call TreeFree88
    xor eax,eax
    leave
    ret
.success:
    mov eax,1
    leave
    ret

; Worker thread; never dereferences a TreeView item or UI path pointer.
TreeWorker88:
    push rbp
    mov rbp,rsp
    sub rsp,1664
    mov [rbp-8],rcx             ; job
    mov eax,[rcx+276]
    mov [rbp-1120],rax
    mov qword [rbp-24],-1       ; find handle
    mov qword [rbp-40],1        ; first
    mov qword [rbp-48],0        ; local batch
    mov qword [rbp-56],0        ; failure status
    mov qword [rbp-88],0        ; accepted names
    mov [rbp-72],rsi
    mov [rbp-80],rdi
    lea rcx,[rcx+16]
    mov [rbp-16],rcx            ; copied path
    mov rax,[rbp-8]
    mov rcx,[rax+8]
    call TreeCancelled88
    test eax,eax
    jnz .close
    mov rcx,[rbp-16]
    call lstrlenA
    mov [rbp-32],rax
    test eax,eax
    jz .error
    cmp eax,256
    jae .error
    lea rcx,[rbp-360]
    mov rdx,[rbp-16]
    mov r8d,260
    call lstrcpynA
    lea rcx,[rbp-360]
    mov rax,[rbp-32]
    cmp byte [rcx+rax-1],92
    je .star
    mov byte [rcx+rax],92
    inc rax
.star:
    mov byte [rcx+rax],'*'
    mov byte [rcx+rax+1],0
    lea rcx,[rbp-360]
    lea rdx,[rbp-1024]
    call FindFirstFileA
    cmp rax,-1
    jne .first_ok
    call GetLastError
    cmp eax,2                  ; ERROR_FILE_NOT_FOUND: empty directory
    je .final
    cmp eax,18
    je .final
    jmp .error
.first_ok:
    mov [rbp-24],rax
.loop:
    cmp dword [closing],0
    jne .close
    mov rax,[rbp-8]
    mov rcx,[rax+8]
    call TreeCancelled88
    test eax,eax
    jnz .close
    test dword [rbp-1024],FILE_ATTRIBUTE_DIRECTORY
    jz .next
    lea rcx,[rbp-1024+44]
    mov [rbp-64],rcx
    lea rdx,[szDot]
    call lstrcmpiA
    test eax,eax
    jz .next
    mov rcx,[rbp-64]
    lea rdx,[szDotDot]
    call lstrcmpiA
    test eax,eax
    jz .next
    mov rcx,[rbp-64]
    call lstrlenA
    add rax,[rbp-32]
    inc rax
    cmp rax,259
    ja .next
    cmp qword [rbp-48],0
    jne .entry
    mov rcx,[rbp-8]
    mov edx,[rbp-40]
    call TreeBatchNew88
    test rax,rax
    jz .error
    mov [rbp-48],rax
.entry:
    mov rax,[rbp-48]
    mov ecx,[rax+28]
    imul rcx,TREE88_ROW_SIZE
    lea rdi,[rax+rcx+TREE88_HEADER]
    mov [rbp-96],rdi
    mov rcx,rdi
    mov rdx,[rbp-64]
    mov r8d,260
    call lstrcpynA
    mov rcx,[rbp-96]
    add rcx,260
    mov rdx,[rbp-16]
    mov r8d,260
    call lstrcpynA
    mov rcx,[rbp-96]
    add rcx,260
    mov rax,[rbp-32]
    cmp byte [rcx+rax-1],92
    je .cat
    mov byte [rcx+rax],92
    inc rax
.cat:
    lea rdi,[rcx+rax]
    mov rsi,[rbp-64]
    xor ecx,ecx
.copy:
    movzx eax,byte [rsi+rcx]
    mov [rdi+rcx],al
    inc rcx
    test al,al
    jnz .copy
    inc qword [rbp-88]
    mov rax,[rbp-48]
    inc dword [rax+28]
    cmp dword [rax+28],TREE88_ROWS
    jb .next
    mov rcx,rax
    mov qword [rbp-48],0
    call TreePublish88
    test eax,eax
    jz .close
    mov qword [rbp-40],0
.next:
    mov rcx,[rbp-24]
    lea rdx,[rbp-1024]
    call FindNextFileA
    test eax,eax
    jnz .loop
    call GetLastError
    cmp eax,18                 ; ERROR_NO_MORE_FILES
    je .final
    jmp .error
.error:
    mov qword [rbp-56],1
.final:
    cmp dword [closing],0
    jne .close
    mov rax,[rbp-8]
    mov rcx,[rax+8]
    call TreeCancelled88
    test eax,eax
    jnz .close
    cmp qword [rbp-48],0
    jne .finalbatch
    mov rcx,[rbp-8]
    mov edx,[rbp-40]
    call TreeBatchNew88
    test rax,rax
    jz .close
    mov [rbp-48],rax
.finalbatch:
    mov rax,[rbp-48]
    mov dword [rax+20],1
    mov ecx,[rbp-56]
    mov [rax+24],ecx
    mov rcx,[rbp-88]
    mov [rax+32],rcx
    mov rcx,rax
    mov qword [rbp-48],0
    call TreePublish88
.close:
    cmp qword [rbp-24],-1
    je .nohandle
    mov rcx,[rbp-24]
    call FindClose
.nohandle:
    mov rcx,[rbp-48]
    call TreeFree88
    mov rcx,[rbp-8]
    call TreeFree88
    mov rdx,[rbp-1120]
    lea r11,[tree88JobIds]
    xor eax,eax
    xchg [r11+rdx*8],rax
    lock dec dword [tree88Workers]
    mov rsi,[rbp-72]
    mov rdi,[rbp-80]
    xor eax,eax
    leave
    ret

; UI message consumer: input is an index, not an arbitrary message pointer.
TreeConsume88:
    push rbp
    mov rbp,rsp
    sub rsp,224
    cmp rcx,TREE88_SLOTS
    jae .done
    lea rdx,[tree88Slots]
    xor eax,eax
    lock xchg [rdx+rcx*8],rax
    test rax,rax
    jz .done
    mov [rbp-8],rax
    cmp dword [closing],0
    jne .free
    mov rcx,[rax]
    mov [rbp-16],rcx
    lea r10,[rbp-144]           ; TVITEMA
    vpxor ymm0,ymm0,ymm0
    vmovdqu [r10],ymm0
    vmovdqu [r10+32],ymm0
    vzeroupper
    mov dword [r10],TVIF_PARAM
    mov [r10+8],rcx
    mov rcx,[hwndTree]
    mov edx,0x110c              ; TVM_GETITEMA
    xor r8d,r8d
    mov r9,r10
    call SendMessageA
    test eax,eax
    jz .free
    mov rax,[rbp-144+48]
    test rax,rax
    jz .free
    mov [rbp-24],rax
    mov rcx,[rbp-8]
    mov rdx,[rcx+8]
    cmp rdx,[rax-8]             ; deleted/reused/collapsed/superseded item
    jne .free
    cmp dword [rcx+16],0
    je .records
    mov rcx,[rbp-16]
    call TreeClearChildren88
.records:
    ; Suspend only this insertion batch, not the asynchronous wait.
    mov rcx,[hwndTree]
    mov edx,0x000B             ; WM_SETREDRAW
    xor r8d,r8d
    xor r9d,r9d
    call SendMessageA
    mov dword [rbp-32],0
.loop:
    mov rax,[rbp-8]
    mov ecx,[rbp-32]
    cmp ecx,[rax+28]
    jae .complete
    cmp ecx,TREE88_ROWS
    jae .complete
    imul rcx,TREE88_ROW_SIZE
    lea rdx,[rax+rcx+TREE88_HEADER]
    lea r8,[rdx+260]
    mov rcx,[rbp-16]
    call TreeInsert
    test rax,rax
    jz .insert_error
    mov rcx,[rbp-24]
    inc dword [rcx-16]
    mov rcx,rax
    call TreeDummy
    jmp .next
.insert_error:
    mov rcx,[rbp-24]
    mov dword [rcx-12],1
.next:
    inc dword [rbp-32]
    jmp .loop
.complete:
    mov rcx,[hwndTree]
    mov edx,0x000B
    mov r8d,1
    xor r9d,r9d
    call SendMessageA
    mov rcx,[hwndTree]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
    mov rax,[rbp-8]
    cmp dword [rax+20],0
    je .free
    mov rcx,[rbp-24]
    mov qword [rcx-8],0
    cmp dword [rcx-12],0
    jne .incomplete
    cmp dword [rax+24],0
    je .log
.incomplete:
    mov rcx,[rbp-16]
    lea rdx,[szTree88Retry]
    call TreeDummyWithText88
.log:
    lea rcx,[szFmtExpand]
    mov rdx,[rbp-24]
    mov r8d,[rdx-16]
    call LogFmt2
.free:
    mov rcx,[rbp-8]
    call TreeFree88
.done:
    xor eax,eax
    leave
    ret
