; Nokia OTA bitmap (OTB, monochrome) and ZSoft DCX first PCX.
; Pure memory, Win64 ABI, no external calls or container side effects.
RM_ENTRY DecodeOtb78,36,'o'
    cmp qword [rbp+RM_LEN],4
    jb RMFail
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx]
    test eax,eax
    jz .short
    cmp eax,0x10                  ; 16-bit icon dimensions only
    jne RMFail                    ; extension/palette/compression not supported
    cmp qword [rbp+RM_LEN],6
    jb RMFail
    movzx eax,word [rcx+1]
    xchg al,ah
    mov [rbp+RM_W],rax
    movzx eax,word [rcx+3]
    xchg al,ah
    mov [rbp+RM_H],rax
    cmp byte [rcx+5],1
    jne RMFail
    mov qword [rbp+RM_DATAOFF],6
    jmp .dims
.short:
    movzx eax,byte [rcx+1]
    mov [rbp+RM_W],rax
    movzx eax,byte [rcx+2]
    mov [rbp+RM_H],rax
    cmp byte [rcx+3],1
    jne RMFail
    mov qword [rbp+RM_DATAOFF],4
.dims:
    mov rax,[rbp+RM_W]
    test rax,rax
    jz RMFail
    cmp rax,16384
    ja RMFail
    add rax,7
    shr rax,3
    mov [rbp+RM_STRIDE],rax
    mov rdx,[rbp+RM_H]
    test rdx,rdx
    jz RMFail
    cmp rdx,16384
    ja RMFail
    imul rax,rdx
    add rax,[rbp+RM_DATAOFF]
    cmp rax,[rbp+RM_LEN]
    jne RMFail
    mov rax,[rbp+RM_H]
    imul rax,[rbp+RM_W]
    cmp rax,16777216
    ja RMFail
    call RMCheck
    cmp eax,1
    jne RMExit
    mov r8,[rbp+RM_BUF]
    add r8,[rbp+RM_DATAOFF]
    mov r9,[rbp+RM_OUTCUR]
    mov r10,[rbp+RM_H]
.row:
    xor r11d,r11d
.pixel:
    mov eax,r11d
    shr eax,3
    movzx edx,byte [r8+rax]
    mov ecx,r11d
    not ecx
    and ecx,7
    shr edx,cl
    and edx,1                  ; 1=black; 0=white
    dec edx
    or edx,0xff000000
    mov [r9+r11*4],edx
    inc r11d
    cmp r11,[rbp+RM_W]
    jb .pixel
    mov rax,[rbp+RM_W]
    lea r9,[r9+rax*4]
    add r8,[rbp+RM_STRIDE]
    dec r10
    jnz .row
    jmp RMOk

; DCX exact LE32 magic and 1024 dword directory. Require at least one
; page, terminator, zero remainder, ordered nonoverlapping extents.
; Only first page decoded with existing bounded PCX decoder.
DecodeDcx78:
    test rcx,rcx
    jz .fail0
    test r9,r9
    jz .fail0
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov dword [r9+INF_DETAIL],9280 ; distinct container refusal
    mov dword [r9+INF_SRCW],0
    mov dword [r9+INF_SRCH],0
    cmp rdx,4228
    jb .fail
    cmp rdx,67108864
    ja .fail
    cmp dword [rcx],0x3ade68b1
    jne .fail
    mov eax,[rcx+4]
    cmp eax,4100
    jb .fail
    mov [rbp-8],rax              ; first page start
    mov [rbp-16],rdx             ; first page end until second offset
    lea r10,[rax+128]
    cmp r10,rdx
    ja .fail
    mov r11,rax
    mov eax,8
.next:
    cmp eax,4100
    jae .fail                    ; no zero terminator
    mov r10d,[rcx+rax]
    test r10d,r10d
    jz .terminator
    lea r11,[r11+128]
    cmp r10,r11
    jb .fail
    lea r11,[r10+128]
    cmp r11,rdx
    ja .fail
    cmp eax,8
    jne .later
    mov [rbp-16],r10
.later:
    mov r11,r10
    add eax,4
    jmp .next
.terminator:
    add eax,4
.zeros:
    cmp eax,4100
    jae .page
    cmp dword [rcx+rax],0
    jne .fail
    add eax,4
    jmp .zeros
.page:
    mov rdx,[rbp-16]
    sub rdx,[rbp-8]
    add rcx,[rbp-8]
    leave
    jmp DecodePcxNative
.fail:
    leave
.fail0:
    xor eax,eax
    ret
