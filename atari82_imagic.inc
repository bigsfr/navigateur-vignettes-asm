; IMDC standalone 1988-09 PD demo variant, validated on disk PDATS171.MSA.
; Fixed 160 x 200 byte-columns, exact 32000 expanded bytes. No external base.
section .text
At82Imagic:
    cmp r14,70
    jb RetroCore.fail
    cmp r14,65599
    ja RetroCore.fail
    test r14b,1
    jnz RetroCore.fail
    cmp dword [rbx],'IMDC'
    jne RetroCore.fail
    cmp qword [rbx+42],0
    jne RetroCore.fail
    cmp qword [rbx+56],0
    jne RetroCore.fail
    cmp word [rbx+64],0x02c8
    jne RetroCore.fail
    cmp byte [rbx+66],3
    jbe RetroCore.fail
    movzx eax,word [rbx+50]
    xchg al,ah
    add eax,64
    cmp rax,r14
    jne RetroCore.fail
    mov rax,[rbp+RL_CTX]
    sub eax,73
    movzx edx,word [rbx+4]
    xchg dl,dh
    cmp eax,edx
    jne RetroCore.fail
    mov [rbp+RL_RES],rax
    call RSTDims
    mov qword [rbp+RL_WORKNEED],32000
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    lea rsi,[rbx+67]
    lea r8,[rbx+r14]
    mov rdi,[r15+INF_WORKPTR]
    movzx r9d,byte [rbx+66] ; escape
    mov r12d,32000          ; remaining expanded bytes
    xor r13d,r13d           ; destination woven offset
    mov qword [rbp+RL_AUX2],0 ; optional metadata seen
.next:
    test r12d,r12d
    jz .end
    call .byte
    jc RetroCore.fail
    mov r11d,1
    cmp eax,r9d
    jne .write
    call .byte
    jc RetroCore.fail
    cmp eax,r9d
    je .write               ; escaped literal
    cmp eax,2
    je .special
    cmp eax,1
    je .long
    test eax,eax
    jnz .short
    call .byte
    jc RetroCore.fail
.short:
    lea r11d,[eax+1]
    jmp .value
.long:
    mov r11d,257
.long_count:
    call .byte
    jc RetroCore.fail
    cmp eax,1
    jne .long_end
    add r11d,256
    cmp r11d,32000
    ja RetroCore.fail
    jmp .long_count
.long_end:
    test eax,eax             ; observed separator zero
    jnz RetroCore.fail
    call .byte
    jc RetroCore.fail
    add r11d,eax
.value:
    call .byte
    jc RetroCore.fail
    jmp .write
.special:
    call .byte
    jc RetroCore.fail
    ; Real standalone records use one non-rendered 8-byte control record.
    ; No delta-copy, no sidecar or premature end.
    cmp eax,2
    jne RetroCore.fail
    cmp qword [rbp+RL_AUX2],0
    jne RetroCore.fail
    mov qword [rbp+RL_AUX2],1
    mov ecx,8
.meta:
    call .byte
    jc RetroCore.fail
    test eax,eax
    jz RetroCore.fail
    dec ecx
    jnz .meta
    call .byte
    jc RetroCore.fail
    test eax,eax
    jnz RetroCore.fail
    jmp .next
.write:
    cmp r11d,r12d
    ja RetroCore.fail
    sub r12d,r11d
.scatter:
    mov [rdi+r13],al
    add r13d,160
    cmp r13d,32000
    jb .scatter_next
    sub r13d,31999           ; column completes after 200 bytes
.scatter_next:
    dec r11d
    jnz .scatter
    jmp .next
.end:
    ; Exact three-byte EOF and an optional arbitrary word-alignment pad.
    mov rdx,r8
    sub rdx,rsi
    cmp rdx,3
    jb RetroCore.fail
    cmp rdx,4
    ja RetroCore.fail
    cmp byte [rsi],r9b
    jne RetroCore.fail
    cmp word [rsi+1],2
    jne RetroCore.fail
    mov qword [rbp+RL_AUX1],6
    call RAtariPalette
    cmp qword [rbp+RL_RES],2
    jne .render
    xor eax,eax
    mov edx,0xffffffff
    call RSetPal
    mov eax,1
    mov edx,0xff000000
    call RSetPal
.render:
    mov rax,[r15+INF_WORKPTR]
    mov [rbp+RL_SRCPTR],rax
    mov qword [rbp+RL_LAYOUT],0
    call RRenderST
    mov eax,1
    jmp RetroCore.ret
.byte:
    cmp rsi,r8
    jae .eof
    movzx eax,byte [rsi]
    inc rsi
    clc
    ret
.eof:
    stc
    ret
