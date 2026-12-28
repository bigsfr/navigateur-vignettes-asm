; Dedicated JXL DC cache record. Never valid as a normal NV18 record.
; Little endian, exact identity/path, checked destination geometry, CRC32C
; of entire header (CRC field zero) plus BGRA. Integrity against accidental
; corruption, not authentication. AC remains deliberately unvalidated.
%define DCCH_SIZE 352
%define DCCH_VERSION 1
%define DCCH_MAGIC 0x4344584A    ; "JXDC"
%define DCCH_TAG 0x4a584c44      ; "JXLD" diagnostic
%define DCCH_MAX (DCCH_SIZE+256*256*4)
; DCCacheGeometry(ecx=srcW, edx=srcH, r8d=target) -> eax=outW, edx=outH, 0 invalid.
DCCacheGeometry:
    cmp ecx,8
    jb .bad
    cmp ecx,8192
    ja .bad
    cmp edx,8
    jb .bad
    cmp edx,8192
    ja .bad
    mov eax,ecx
    or eax,edx
    test eax,7
    jnz .bad
    mov eax,ecx
    imul eax,edx
    cmp eax,16777216
    ja .bad
    cmp r8d,64
    jb .bad
    cmp r8d,256
    ja .bad
    mov r9d,r8d
    shl r9d,3
    mov eax,ecx
    cmp ecx,edx
    cmovb eax,edx
    cmp eax,512
    jbe .bad
    cmp eax,r9d
    jb .bad
    cmp ecx,edx
    jb .portrait
    mov eax,edx
    imul eax,r8d
    xor edx,edx
    div ecx
    mov edx,eax
    test edx,edx
    jnz .wide
    inc edx
.wide:
    mov eax,r8d
    ret
.portrait:
    mov eax,ecx
    imul eax,r8d
    mov r9d,edx
    xor edx,edx
    div r9d
    test eax,eax
    jnz .tall
    inc eax
.tall:
    mov edx,r8d
    ret
.bad:
    xor eax,eax
    xor edx,edx
    ret

; CRC32C Castagnoli, exact existing cache contract (SSE4.2 on Haswell/Alder Lake).
; Three independent 512-byte streams hide CRC32 latency. T is the linear
; transformation of a raw (not complemented) state by 512 zero bytes.
; Concatenation is T(T(s0) XOR s1) XOR s2, s1/s2 initialized to zero.
; No padding or overread: each block requires all 1536 bytes, then exact tail.
DCCacheCRC:
    mov eax,-1
    cmp rdx,1536
    jb .tail32
    lea r10,[CrcShift51292]
.block:
    xor r8d,r8d
    xor r9d,r9d
    lea r11,[rcx+512]
.lanes:
    %assign crc_off92 0
    %rep 4
        crc32 rax,qword [rcx+crc_off92]
        crc32 r8,qword [rcx+512+crc_off92]
        crc32 r9,qword [rcx+1024+crc_off92]
        %assign crc_off92 crc_off92+8
    %endrep
    add rcx,32
    cmp rcx,r11
    jne .lanes
    ; Combine lane 0 with lane 1, then that state with lane 2.
    movzx r11d,al
    xor r8d,[r10+r11*4]
    shr eax,8
    movzx r11d,al
    xor r8d,[r10+r11*4+1024]
    shr eax,8
    movzx r11d,al
    xor r8d,[r10+r11*4+2048]
    shr eax,8
    xor r8d,[r10+rax*4+3072]
    mov eax,r8d
    movzx r11d,al
    xor r9d,[r10+r11*4]
    shr eax,8
    movzx r11d,al
    xor r9d,[r10+r11*4+1024]
    shr eax,8
    movzx r11d,al
    xor r9d,[r10+r11*4+2048]
    shr eax,8
    xor r9d,[r10+rax*4+3072]
    mov eax,r9d
    add rcx,1024
    sub rdx,1536
    cmp rdx,1536
    jae .block
.tail32:
    cmp rdx,32
    jb .qword
    crc32 rax,qword [rcx]
    crc32 rax,qword [rcx+8]
    crc32 rax,qword [rcx+16]
    crc32 rax,qword [rcx+24]
    add rcx,32
    sub rdx,32
    jmp .tail32
.qword:
    cmp rdx,8
    jb .byte
    crc32 rax,qword [rcx]
    add rcx,8
    sub rdx,8
    jmp .qword
.byte:
    test rdx,rdx
    jz .done
    crc32 eax,byte [rcx]
    inc rcx
    dec rdx
    jmp .byte
.done:
    not eax
    ret

section .rdata align=64
align 64
CrcShift51292:
%include "cache_crc92_shift512.inc"
section .text

; DCCachePack(rcx=entry, rdx=scratch [pixels at +32], r8=capacity)
; -> eax record bytes, zero invalid; moves BGRA in place.
DCCachePack:
    push rbp
    mov rbp,rsp
    push rsi
    push rdi
    sub rsp,80
    mov [rbp-24],rcx
    mov [rbp-32],rdx
    mov [rbp-40],r8
    cmp dword [rcx+376],DCCH_TAG
    jne .bad
    mov r8d,[rcx+E_JOB_SIZE]
    mov edx,[rcx+324]
    mov ecx,[rcx+320]
    call DCCacheGeometry
    test eax,eax
    jz .bad
    mov rcx,[rbp-24]
    cmp eax,[rcx+328]
    jne .bad
    cmp edx,[rcx+332]
    jne .bad
    imul eax,edx
    shl eax,2
    mov [rbp-48],rax
    add eax,DCCH_SIZE
    cmp rax,[rbp-40]
    ja .bad
    mov [rbp-56],rax
    ; Move the overlapping pixels backwards. Always clear DF before calls.
    mov rsi,[rbp-32]
    mov rdi,rsi
    mov rcx,[rbp-48]
    lea rsi,[rsi+rcx+31]
    lea rdi,[rdi+rcx+DCCH_SIZE-1]
    std
    rep movsb
    cld
    mov rdi,[rbp-32]
    xor eax,eax
    mov ecx,DCCH_SIZE/8
    rep stosq
    mov rdx,[rbp-32]
    mov rcx,[rbp-24]
    mov dword [rdx],DCCH_MAGIC
    mov dword [rdx+4],DCCH_VERSION
    mov dword [rdx+8],DCCH_SIZE
    mov dword [rdx+12],DCCH_TAG
    mov rax,[rcx+320]
    mov [rdx+16],rax
    mov rax,[rcx+328]
    mov [rdx+24],rax
    mov eax,[rcx+E_JOB_SIZE]
    mov [rdx+32],eax
    mov eax,[rbp-48]
    mov [rdx+36],eax
    mov rax,[rcx+E_SIZE]
    mov [rdx+40],rax
    mov rax,[rcx+24]
    mov [rdx+48],rax
    lea rsi,[rcx+E_PATH]
    lea rdi,[rdx+64]
    mov ecx,260
    rep movsb
    mov rcx,[rbp-32]
    mov rdx,[rbp-56]
    call DCCacheCRC
    mov rcx,[rbp-32]
    mov [rcx+56],eax
    mov eax,[rbp-56]
    jmp .done
.bad:
    xor eax,eax
.done:
    add rsp,80
    pop rdi
    pop rsi
    pop rbp
    ret

; DCCacheValidate(rcx=entry,rdx=record,r8=exact bytes) -> eax=1 valid, 0 miss.
; Does not trust dimensions/path/key alone; CRC covers all metadata and pixels.
DCCacheValidate:
    push rbp
    mov rbp,rsp
    push rsi
    push rdi
    sub rsp,80
    mov [rbp-24],rcx
    mov [rbp-32],rdx
    mov [rbp-40],r8
    cmp r8,DCCH_SIZE+4
    jb .bad
    cmp r8,DCCH_MAX
    ja .bad
    cmp dword [rdx],DCCH_MAGIC
    jne .bad
    cmp dword [rdx+4],DCCH_VERSION
    jne .bad
    cmp dword [rdx+8],DCCH_SIZE
    jne .bad
    cmp dword [rdx+12],DCCH_TAG
    jne .bad
    cmp dword [rdx+60],0
    jne .bad
    cmp qword [rdx+324],0
    jne .bad
    cmp qword [rdx+332],0
    jne .bad
    cmp qword [rdx+340],0
    jne .bad
    cmp dword [rdx+348],0
    jne .bad
    mov eax,[rdx+32]
    cmp eax,[rcx+E_JOB_SIZE]
    jne .bad
    mov rax,[rdx+40]
    cmp rax,[rcx+E_SIZE]
    jne .bad
    mov rax,[rdx+48]
    cmp rax,[rcx+24]
    jne .bad
    lea rsi,[rcx+E_PATH]
    lea rdi,[rdx+64]
    mov ecx,260
    repe cmpsb
    jne .bad
    mov rcx,[rbp-32]
    mov r8d,[rcx+32]
    mov edx,[rcx+20]
    mov ecx,[rcx+16]
    call DCCacheGeometry
    test eax,eax
    jz .bad
    mov rcx,[rbp-32]
    cmp eax,[rcx+24]
    jne .bad
    cmp edx,[rcx+28]
    jne .bad
    imul eax,edx
    shl eax,2
    cmp eax,[rcx+36]
    jne .bad
    add eax,DCCH_SIZE
    cmp rax,[rbp-40]
    jne .bad
    mov eax,[rcx+56]
    mov [rbp-48],eax
    mov dword [rcx+56],0
    mov rdx,[rbp-40]
    call DCCacheCRC
    mov rcx,[rbp-32]
    mov edx,[rbp-48]
    mov [rcx+56],edx
    cmp eax,edx
    jne .bad
    mov eax,1
    jmp .done
.bad:
    xor eax,eax
.done:
    add rsp,80
    pop rdi
    pop rsi
    pop rbp
    ret
