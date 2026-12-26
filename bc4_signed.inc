; Signed BC4 channel -> 8 display values. SNorm -1..1 mapped to 0..255,
; nearest integer (ties upward). Clamp the redundant -128 code to -127
; before comparison; Khronos calls the pair (-127,-128) implementation-defined.
; rcx=8-byte block; rdx=8-byte palette. Only first two input bytes read.
; Simplify output conversion by using endpoint numerator (signed+127).
section .text
DecodeBc4SignedPalette:
    movsx r8d,byte [rcx]
    movsx r9d,byte [rcx+1]
    mov eax,-127
    cmp r8d,eax
    cmovl r8d,eax
    cmp r9d,eax
    cmovl r9d,eax
    add r8d,127
    add r9d,127
    mov r11,rdx
    xor eax,eax
    cmp r8d,127
    setae al
    add eax,r8d
    mov [r11],al
    xor eax,eax
    cmp r9d,127
    setae al
    add eax,r9d
    mov [r11+1],al
    cmp r8d,r9d
    ja .eight
    mov byte [r11+6],0
    mov byte [r11+7],255
    mov ecx,5
    jmp .loopinit
.eight:
    mov ecx,7
.loopinit:
    push rcx ; interpolation denominator
    mov r10d,1
.next:
    cmp r10d,[rsp]
    jae .done
    mov eax,[rsp]
    sub eax,r10d
    imul eax,r8d
    mov edx,r10d
    imul edx,r9d
    add eax,edx
    imul eax,255
    mov ecx,[rsp]
    imul ecx,254
    mov edx,ecx
    shr edx,1
    add eax,edx
    xor edx,edx
    div ecx
    mov [r11+r10+1],al
    inc r10d
    jmp .next
.done:
    pop rcx
    ret
