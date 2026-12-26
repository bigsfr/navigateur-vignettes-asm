; Win64 ecx=logical processors, rdx=buffer, r8d=GetEnvironmentVariableA length.
; Only read bytes proven available. Missing, invalid or truncated => 4.
SelectWorkers:
    mov eax,4
    cmp r8d,1
    jne .two
    movzx r9d,byte [rdx]
    sub r9d,48
    cmp r9d,4
    je .set
    cmp r9d,6
    je .set
    cmp r9d,8
    je .set
    jmp .cap
.two:
    cmp r8d,2
    jne .cap
    cmp word [rdx],0x3031
    je .ten
    cmp word [rdx],0x3231
    jne .cap
    mov eax,12
    jmp .cap
.ten:
    mov eax,10
    jmp .cap
.set:
    mov eax,r9d
.cap:
    test ecx,ecx
    jnz .positive
    mov ecx,1
.positive:
    cmp eax,ecx
    cmova eax,ecx
    ret
