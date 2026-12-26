; A dense bitset (1 bit per stable inventory index) costs 128 KiB.
; Only a worker publishing state3 -> state1 sets its bit. Only UI
; evicting state1 -> state0 clears it, BEFORE making state0 claimable.
; The scan clears all bits only once both owners have quiesced.
; Concurrent publication during enumeration may be visited next timer,
; just as with the old ascending index sweep.
; ResidentNext(ecx=start) -> eax first possible resident or MAXENT.
ResidentNext:
    cmp ecx,MAXENT
    jae .empty
    mov edx,ecx
    shr edx,6
    and ecx,63
    lea r8,[residentBits]
    mov rax,[r8+rdx*8]
    shr rax,cl
    shl rax,cl
.loop:
    test rax,rax
    jnz .found
    inc edx
    cmp edx,MAXENT/64
    jae .empty
    mov rax,[r8+rdx*8]
    jmp .loop
.found:
    bsf rax,rax
    shl edx,6
    add eax,edx
    ret
.empty:
    mov eax,MAXENT
    ret

ResidentReset:
    lea rdx,[residentBits]
    xor eax,eax
    mov ecx,MAXENT/64
.loop:
    mov [rdx],rax
    add rdx,8
    dec ecx
    jnz .loop
    ret

; Auto-reset events retain a signal even if the worker has not yet
; entered WaitForSingleObject. A single shared auto-reset event would
; wake only one worker. Persistent per-slot handles avoid reset races
; and cannot be closed while an old generation is still waiting.
; The process owns the four handles for its lifetime.
WorkerWakeInit:
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov dword [rbp-4],0
.loop:
    xor ecx,ecx
    xor edx,edx                 ; auto-reset
    xor r8d,r8d                 ; initially nonsignalled
    xor r9d,r9d
    call CreateEventA
    mov edx,[rbp-4]
    lea rcx,[workerWakeEvents]
    mov [rcx+rdx*8],rax
    inc dword [rbp-4]
    cmp dword [rbp-4],WORKER_LIMIT
    jb .loop
    leave
    ret

WorkerWakeAll:
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov dword [rbp-4],0
.loop:
    lea rax,[workerWakeEvents]
    mov edx,[rbp-4]
    mov rcx,[rax+rdx*8]
    test rcx,rcx
    jz .next
    call SetEvent
.next:
    inc dword [rbp-4]
    cmp dword [rbp-4],WORKER_LIMIT
    jb .loop
    leave
    ret

; ecx worker id. Timeout retains bounded recovery if event creation or
; SetEvent fails, and allows end-of-enumeration performance bookkeeping.
WorkerWait:
    push rbp
    mov rbp,rsp
    sub rsp,32
    lea rax,[workerWakeEvents]
    mov rcx,[rax+rcx*8]
    test rcx,rcx
    jz .fallback
    mov edx,250
    call WaitForSingleObject
    cmp eax,-1                  ; WAIT_FAILED, avoid spinning
    jne .done
.fallback:
    mov ecx,5
    call Sleep
.done:
    leave
    ret
