bits 64
default rel
global ProbePaint,ProbeRetry
%ifdef V91_PROBE
%endif
global entries,count,generation,scanGen,thumbSize,scanThumbSize,uiScanDoneGen,finalPaintGen,scanLock,scanQuiesce,scanAppendActive,scanInventoryReady,scanReqAnchorValid,zoomApplyGen,closing,activeDecode,doneCount,failCount,queueCount,queueTicket,windowGen,visStart,visEnd,gridCols,gridStartX,scrollY,paintActive,paintRetry,paintVisReady,paintVisTotal,paintFullCount,paintPartialCount,paintCount,backDC,backBmp,backOld,backW,backH,thumbDC,hwndGrid,hwndNames,selIndex,hLog,qpcFreq,paintForce,paintedW,paintedH,paintedCols,selBrush,scrollPubHwnd
%include "main.asm"
section .text
; Preserve nonvolatile registers when calling the real UI routine from C.
ProbePaint:
    push rbp
    mov rbp,rsp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,232
    vmovdqu [rsp+32],xmm6
    vmovdqu [rsp+48],xmm7
    vmovdqu [rsp+64],xmm8
    vmovdqu [rsp+80],xmm9
    vmovdqu [rsp+96],xmm10
    vmovdqu [rsp+112],xmm11
    vmovdqu [rsp+128],xmm12
    vmovdqu [rsp+144],xmm13
    vmovdqu [rsp+160],xmm14
    vmovdqu [rsp+176],xmm15
    call PaintGrid
    vmovdqu xmm6,[rsp+32]
    vmovdqu xmm7,[rsp+48]
    vmovdqu xmm8,[rsp+64]
    vmovdqu xmm9,[rsp+80]
    vmovdqu xmm10,[rsp+96]
    vmovdqu xmm11,[rsp+112]
    vmovdqu xmm12,[rsp+128]
    vmovdqu xmm13,[rsp+144]
    vmovdqu xmm14,[rsp+160]
    vmovdqu xmm15,[rsp+176]
    vzeroupper
    add rsp,232
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret
ProbeRetry:
    jmp PaintFinalMayRetry
section .note.GNU-stack noalloc noexec nowrite progbits
