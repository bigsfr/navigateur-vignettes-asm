; Harnais Linux helpers edge v49 : expose les helpers de avif3.inc
; (convention SysV : edi/esi/edx/ecx, retour eax ; rdi/rsi/rdx pour
; les buffers) a un pilote C de test genere par test_avif_edge.py.
; Test uniquement, rien dans le produit.
bits 64
default rel
global A3EdgeStrength
global A3EdgeUpsampleSel
global A3EdgeFilter
global A3EdgeUpsampleTest
%include "../../avif.inc"
%include "../../avif2.inc"
%include "../../av1_tables.inc"
%include "../../avif3.inc"
section .note.GNU-stack noalloc noexec nowrite progbits

section .bss
edge_state: resb 1152           ; etat factice (ST_CLIPMAX=644)
section .text
; A3EdgeUpsampleTest(rdi=buf uint16, esi=numPx) : clip 8 bits
A3EdgeUpsampleTest:
    push r12
    lea r12,[edge_state]
    mov dword [r12+644],255     ; ST_CLIPMAX
    call A3EdgeUpsample
    pop r12
    ret
