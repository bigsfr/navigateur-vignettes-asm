; V64: bounded, monotone scanline-pair reads for large raw BMP thumbnails.
; All staging bytes are in one private allocation; no memory mapped files,
; no uncommitted pages, no file-size/CRC/decoder guard relaxation.
; Avoid HDD/random-I/O regressions: cap sampled volume <= one third of file,
; max 16 MiB, and abort to sequential whole read after slow initial reads
; or 30ms cumulative I/O (plus at most one synchronous read). No volume probes.
section .bss
alignb 8
bmpPartialBytes resq 1
bmpPartialReads resq 1
bmpPartialAccepted resq 1
bmpPartialFallbacks resq 1
bmpPartialSlow resq 1
section .text

; rcx entry; rax bitmap (0 on failure), edx 1 if decode attempted, else
; fallback allowed. Does not publish any output until all reads succeeded.
BmpPartialDecode:
    push rbp
    mov rbp,rsp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,904
    mov r12,rcx
    mov r13,INVALID_HANDLE_VALUE
    xor r14d,r14d
    mov qword [rbp-224],0       ; bytes actually read
    mov qword [rbp-232],0       ; read calls
    mov qword [rbp-240],0       ; decoder attempted
    mov qword [rbp-248],0       ; result
    mov qword [rbp-256],0       ; slow fallback
    mov qword [rbp-264],0       ; read stop timestamp
    call NowUs
    mov [rbp-64],rax
    lea rcx,[r12+E_PATH]
    mov edx,GENERIC_READ
    mov r8d,FILE_SHARE_READ
    xor r9d,r9d
    mov qword [rsp+32],OPEN_EXISTING
    mov qword [rsp+40],0        ; normal buffered I/O, no unbuffered sector assumptions
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .finish
    mov r13,rax
    mov rcx,r13
    lea rdx,[rbp-96]
    call GetFileSizeEx
    test eax,eax
    jz .finish
    mov r15,[rbp-96]
    cmp r15,[r12+E_SIZE]
    jne .finish
    cmp r15,8388608
    jb .finish
    cmp r15,67108864
    ja .finish
    ; Prefix is large enough for header+legacy signature dispatch check.
    mov rcx,r13
    lea rdx,[rbp-800]
    mov r8d,BMP_ROWS_PREFIX
    mov qword [rbp-216],0
    lea r9,[rbp-216]
    mov qword [rsp+32],0
    call ReadFile
    inc qword [rbp-232]
    mov rdx,[rbp-216]
    add [rbp-224],rdx
    test eax,eax
    jz .finish
    cmp edx,BMP_ROWS_PREFIX
    jne .finish
    lea rcx,[rbp-800]
    mov rdx,r15
    mov r8d,[r12+E_JOB_SIZE]
    call BmpThumbEligible
    test eax,eax
    jz .finish
    mov [rbp-112],r10d         ; absolute H
    mov eax,[rbp-800+18]
    mov [rbp-104],eax          ; W
    mov eax,[rbp-800+22]
    mov [rbp-120],eax          ; signed H, negative => topdown
    movzx eax,word [rbp-800+28]
    shr eax,3
    imul eax,[rbp-104]
    add eax,3
    and eax,-4
    mov [rbp-128],rax          ; source stride
    mov eax,[rbp-800+10]
    mov [rbp-136],rax          ; data offset
    ; Match preceding DecodeNative GRA signature precedence. If the first
    ; marker's NUL/header is outside the prefix, decline rather than guess.
    lea rsi,[rbp-800]
    xor ecx,ecx
.gra_scan:
    cmp ecx,0x170
    jae .dims
    cmp byte [rsi+rcx],0x1a
    je .gra_found
    inc ecx
    jmp .gra_scan
.gra_found:
    inc ecx
.gra_zero:
    cmp ecx,BMP_ROWS_PREFIX
    jae .finish
    cmp byte [rsi+rcx],0
    je .gra_header
    inc ecx
    jmp .gra_zero
.gra_header:
    lea eax,[rcx+11]
    cmp eax,BMP_ROWS_PREFIX
    ja .finish
    cmp dword [rsi+rcx+5],0x5453414a
    jne .dims
    movzx eax,byte [rsi+rcx+4]
    cmp eax,4
    je .finish
    cmp eax,8
    je .finish
    cmp eax,255
    je .finish
.dims:
    mov eax,[r12+E_JOB_SIZE]
    mov edx,[rbp-104]
    cmp edx,[rbp-112]
    jb .height_done
    imul eax,[rbp-112]
    xor edx,edx
    div dword [rbp-104]
    test eax,eax
    jnz .height_done
    inc eax
.height_done:
    mov [rbp-144],rax         ; destination H
    imul rax,[rbp-128]
    shl rax,1                 ; worst case full pairs
    add rax,BMP_ROWS_DATA
    cmp rax,BMP_ROWS_MAX
    ja .finish
    lea rdx,[rax*2+rax]
    cmp rdx,r15               ; must save at least two thirds of full I/O
    ja .finish
    mov [rbp-152],rax
    xor ecx,ecx
    mov rdx,rax
    mov r8d,MEM_COMMIT|MEM_RESERVE
    mov r9d,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .finish
    mov r14,rax
    mov rdi,rax
    lea rsi,[rbp-800]
    mov ecx,BMP_ROWS_PREFIX/8
    rep movsq
    mov eax,[r12+E_JOB_SIZE]
    mov [r14+BMP_ROWS_META+8],eax
    mov qword [rbp-176],BMP_ROWS_DATA ; initialized payload end
    mov rax,[rbp-144]
    mov [rbp-168],rax         ; remaining destination rows
    xor eax,eax
    cmp dword [rbp-120],0
    jl .first_y
    mov eax,[rbp-144]
    dec eax                  ; bottom-up file: visit display rows in reverse
.first_y:
    mov [rbp-160],rax
.rows:
    mov rcx,r12
    call ThumbJobCurrent
    test eax,eax
    jz .finish
    mov ecx,[rbp-160]
    mov edx,[rbp-112]
    mov r8d,[rbp-144]
    call PngThumbAxis
    cmp dword [rbp-120],0
    jl .physical
    mov ecx,[rbp-112]
    dec ecx
    sub ecx,eax
    mov eax,ecx
    mov ecx,[rbp-112]
    dec ecx
    sub ecx,edx
    mov edx,ecx
.physical:
    mov [rbp-184],rax         ; physical row0
    mov [rbp-192],rdx         ; physical row1
    mov ecx,eax
    cmp eax,edx
    cmova eax,edx             ; min physical row
    cmovb ecx,edx             ; max physical row (flags from CMP)
    sub ecx,eax
    inc ecx
    mov edx,eax
    imul rdx,[rbp-128]
    add rdx,[rbp-136]
    mov [rbp-200],rdx         ; seek offset (ascending)
    imul rcx,[rbp-128]
    mov [rbp-208],rcx         ; pair bytes
    add rdx,rcx
    cmp rdx,r15
    ja .finish
    mov rax,[rbp-176]
    add rax,rcx
    cmp rax,[rbp-152]
    ja .finish
    mov rcx,r13
    mov rdx,[rbp-200]
    xor r8d,r8d
    xor r9d,r9d               ; FILE_BEGIN
    call SetFilePointerEx
    test eax,eax
    jz .finish
    mov rcx,r13
    mov rdx,[rbp-176]
    add rdx,r14
    mov r8d,[rbp-208]
    mov qword [rbp-216],0
    lea r9,[rbp-216]
    mov qword [rsp+32],0
    call ReadFile
    inc qword [rbp-232]
    mov rdx,[rbp-216]
    add [rbp-224],rdx
    test eax,eax
    jz .finish
    cmp rdx,[rbp-208]
    jne .finish
    ; Save pointers in display order, both within initialized pair.
    mov rax,[rbp-176]
    add rax,r14
    mov rdx,rax
    mov rcx,[rbp-184]
    cmp rcx,[rbp-192]
    je .table
    jb .second_later
    add rax,[rbp-128]
    jmp .table
.second_later:
    add rdx,[rbp-128]
.table:
    mov rcx,[rbp-160]
    shl rcx,4
    mov [r14+BMP_ROWS_TABLE+rcx],rax
    mov [r14+BMP_ROWS_TABLE+rcx+8],rdx
    mov rax,[rbp-208]
    add [rbp-176],rax
    ; Check budget frequently. Slow random I/O (e.g. HDD, USB, network)
    ; returns to a sequential read; no more than one extra blocking read
    ; after the elapsed-time threshold. No OS cache flushing or drive scan.
    call NowUs
    sub rax,[rbp-64]
    cmp rax,30000
    ja .slow
    mov rcx,[rbp-232]
    cmp rcx,5                  ; prefix + four scanline pairs
    jne .next_y
    cmp rax,12000
    ja .slow
.next_y:
    dec qword [rbp-168]
    jz .render
    cmp dword [rbp-120],0
    jl .inc_y
    dec qword [rbp-160]
    jmp .rows
.inc_y:
    inc qword [rbp-160]
    jmp .rows
.slow:
    mov qword [rbp-256],1
    jmp .finish
.render:
    mov rcx,r12
    call ThumbJobCurrent
    test eax,eax
    jz .finish
    mov rax,[rbp-176]
    mov [r14+BMP_ROWS_META],rax
    ; All data read from a stable read-shared file handle. Close prior to
    ; rendering, just as ReadWhole does. Cache publication revalidates job.
    mov rcx,r13
    call CloseHandle
    mov r13,INVALID_HANDLE_VALUE
    call NowUs
    mov [rbp-264],rax
    mov qword [rbp-240],1
    mov rcx,r14
    mov rdx,r15
    mov r8,r12
    mov r9d,'B'
    lea rax,[DecodeBmpThumbRowsNative]
    mov [rsp+32],rax
    call DecodeViaDecoder
    mov [rbp-248],rax
.finish:
    cmp r13,INVALID_HANDLE_VALUE
    je .released_file
    mov rcx,r13
    call CloseHandle
.released_file:
    test r14,r14
    jz .account
    mov rcx,r14
    xor edx,edx
    mov r8d,MEM_RELEASE
    call VirtualFree
.account:
    mov rax,[rbp-224]
    lock add [bmpPartialBytes],rax
    mov rax,[rbp-232]
    lock add [bmpPartialReads],rax
    cmp qword [rbp-256],0
    je .not_slow
    lock inc qword [bmpPartialSlow]
.not_slow:
    cmp qword [rbp-248],0
    je .not_success
    lock inc qword [bmpPartialAccepted]
    jmp .profile
.not_success:
    cmp qword [rbp-240],0
    jne .profile
    lock inc qword [bmpPartialFallbacks]
.profile:
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .return
    mov rax,[rbp-264]
    test rax,rax
    jnz .read_time
    call NowUs
.read_time:
    sub rax,[rbp-64]
    jnc .read_time_ok
    xor eax,eax
.read_time_ok:
    mov rcx,r12
    xor edx,edx
    mov r8,rax
    call ProfileAccumulate
%endif
.return:
    mov rax,[rbp-248]
    mov edx,[rbp-240]
    add rsp,904
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret
