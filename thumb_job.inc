; Shared x64 thumbnail job policy. Uses immutable claimed-entry fields.
; rcx entry, edx current generation, r8d current size. No side effects.
ThumbJobMatches:
    xor eax,eax
    cmp [rcx+E_JOB_GEN],edx
    jne .done
    cmp [rcx+E_JOB_SIZE],r8d
    jne .done
    mov eax,1
.done:
    ret

ThumbJobCacheable:
    xor eax,eax
    cmp dword [rcx+376],0x4a584c44 ; JXLD, partial AC not validated
    sete al
    xor eax,1
    ret
