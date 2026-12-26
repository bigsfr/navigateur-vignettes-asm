; V85 bounded prefix preflight for *runs* of ambiguous names.
; Only ScanThread owns the batch under scanLock. No persistent classification cache.
; Private slots are 32-byte aligned; an entry is never published by a pool callback.
%define S85_CAP 64
%define S85_SLOT 608
%define S85_PATH 320
%define S85_ROUTE 580
%define S85_KIND 584
%define S85_RESULT 588
%ifidn __OUTPUT_FORMAT__,win64
extern CreateThreadpoolWork, SubmitThreadpoolWork, WaitForThreadpoolWorkCallbacks, CloseThreadpoolWork
%endif
section .bss
alignb 32
s85Slots resb S85_SLOT*S85_CAP
s85Count resd 1
s85Next resd 1
s85Work resq 1
section .text

; RCX=full path, RDX=WIN32_FIND_DATAA, EAX=route. ScanThread only.
ScanPublish85:
    test eax,eax
    jz .ret
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-20],eax
    cmp dword [count],0
    jne .add
    lea rcx,[firstName]
    add rdx,44
    mov r8d,260
    call lstrcpynA
.add:
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov rax,[rdx+20]
    mov [scanMtime],rax
    mov r9d,[rdx+28]
    shl r9,32
    mov eax,[rdx+32]
    or r9,rax
    add rdx,44
    mov r8d,[rbp-20]
    call AddFile
    leave
.ret:
    ret

; Obtain one work index at a time; original flags, same-handle checks and error
; policy in ScanPrepared85 are unchanged. Threadpool callback ABI: volatile regs only.
ScanPoolWorker85:
    push rbp
    mov rbp,rsp
    sub rsp,48
.again:
    mov eax,[generation]
    cmp eax,[scanGen]
    jne .done
    mov eax,1
    lock xadd [s85Next],eax
    cmp eax,[s85Count]
    jae .done
    imul rax,S85_SLOT
    lea r8,[s85Slots]
    add r8,rax
    mov [rbp-8],r8
    mov eax,[r8+S85_ROUTE]
    mov edx,[r8+S85_KIND]
    lea rcx,[r8+S85_PATH]
    call ScanPrepared85
    mov rcx,[rbp-8]
    mov [rcx+S85_RESULT],eax
    jmp .again
.done:
    leave
    ret

ScanFlush85:
    cmp dword [s85Count],0
    je .noop
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov dword [s85Next],0
%ifidn __OUTPUT_FORMAT__,win64
    cmp dword [s85Count],8
    jb .serial
    cmp qword [s85Work],0
    jne .submit
    lea rcx,[ScanPoolWorker85]
    xor edx,edx
    xor r8d,r8d
    call CreateThreadpoolWork
    mov [s85Work],rax
    test rax,rax
    jz .serial                 ; supported serial fallback on resource failure
.submit:
    mov rcx,[s85Work]
    call SubmitThreadpoolWork
    mov rcx,[s85Work]
    call SubmitThreadpoolWork
    mov rcx,[s85Work]
    call SubmitThreadpoolWork
    call ScanPoolWorker85      ; total <= 4 readers, never unbounded
    mov rcx,[s85Work]
    xor edx,edx
    call WaitForThreadpoolWorkCallbacks
    jmp .publish
%endif
.serial:
    call ScanPoolWorker85
.publish:
    mov dword [rbp-4],0
.loop:
    mov eax,[generation]
    cmp eax,[scanGen]
    jne .end
    mov eax,[rbp-4]
    cmp eax,[s85Count]
    jae .end
    imul rax,S85_SLOT
    lea rdx,[s85Slots]
    add rdx,rax
    lea rcx,[rdx+S85_PATH]
    mov eax,[rdx+S85_RESULT]
    call ScanPublish85
    inc dword [rbp-4]
    jmp .loop
.end:
    mov dword [s85Count],0
    leave
.noop:
    ret

; No common file enters the queue or incurs a probe read.
; The first eight directory entries retain immediate feedback.
; RCX=long name, RDX=full path buffer (260 bytes), R8=find data (320 bytes).
ScanStage85:
    push rbp
    mov rbp,rsp
    sub rsp,80
    mov [rbp-8],rdx
    mov [rbp-16],r8
    call RouteForName
    test eax,eax
    jz .ret
    mov [rbp-20],eax
    mov [rbp-24],edx
    test edx,edx
    jz .immediate
    cmp dword [seenCount],8
    jbe .immediate
    mov eax,[s85Count]
    imul rax,S85_SLOT
    lea r10,[s85Slots]
    add r10,rax
    mov rcx,[rbp-16]
    mov rdx,[rbp-8]
%assign n 0
%rep 10
    vmovdqu ymm0,[rcx+n]
    vmovdqu [r10+n],ymm0
%assign n n+32
%endrep
%assign n 0
%rep 8
    vmovdqu ymm0,[rdx+n]
    vmovdqu [r10+S85_PATH+n],ymm0
%assign n n+32
%endrep
    vzeroupper
    mov eax,[rdx+256]
    mov [r10+S85_PATH+256],eax
    mov eax,[rbp-20]
    mov [r10+S85_ROUTE],eax
    mov eax,[rbp-24]
    mov [r10+S85_KIND],eax
    inc dword [s85Count]
    cmp dword [s85Count],S85_CAP
    jb .ret
    call ScanFlush85
    jmp .ret
.immediate:
    cmp dword [s85Count],0
    je .do
    call ScanFlush85
.do:
    mov eax,[rbp-20]
    mov edx,[rbp-24]
    test edx,edx
    jz .publish
    mov rcx,[rbp-8]
    mov r8,[rbp-16]
    call ScanPrepared85
.publish:
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    call ScanPublish85
.ret:
    leave
    ret
