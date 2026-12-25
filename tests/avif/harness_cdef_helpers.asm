; Harnais Linux helpers CDEF v50 : expose A3Constrain /
; A3CdefDirection / A3CdefProcess de avif3.inc a un pilote C de test
; genere par test_avif_cdef.py. Les fonctions internes prennent l'etat
; dans r12 (convention avif3) : les wrappers ci-dessous l'installent.
; Test uniquement, rien dans le produit.
bits 64
default rel
global CdefConstrainWrap
global CdefDirectionWrap
global CdefProcessWrap
%include "../../avif.inc"
%include "../../avif2.inc"
%include "../../av1_tables.inc"
%include "../../avif3.inc"
section .text
; int CdefConstrainWrap(int diff, int threshold, int damping)
CdefConstrainWrap:
    mov eax,edi
    mov ecx,esi
    jmp A3Constrain             ; edx = damping deja en place
; int CdefDirectionWrap(void *state, int r, int c, int *var_out)
CdefDirectionWrap:
    push r12
    push rbx
    mov r12,rdi
    mov rbx,rcx
    mov edi,esi
    mov esi,edx
    call A3CdefDirection
    mov [rbx],edx
    pop rbx
    pop r12
    ret
; void CdefProcessWrap(void *state)
CdefProcessWrap:
    push r12
    mov r12,rdi
    call A3CdefProcess
    pop r12
    ret
section .note.GNU-stack noalloc noexec nowrite progbits
