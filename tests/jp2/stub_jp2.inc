; stub_jp2.inc - FAUX decodeur, uniquement pour prouver le harnais
; (test_jp2.py --stub) tant que le vrai jp2.inc n'existe pas.
; Ne jamais inclure dans main.asm. Comportement : src/out 4x3,
; rc=3 si workSize<123456 (workNeeded pose), rc=2 si outCap<48,
; sinon rc=1, BGRA motif B=x*40 G=y*80 R=200 A=255, detail 70, fmt '2'.
DecodeJp2Native:
    lea rax,[r9]
    mov dword [rax+INF_SRCW],4
    mov dword [rax+INF_SRCH],3
    mov dword [rax+INF_OUTW],4
    mov dword [rax+INF_OUTH],3
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],'2'
    mov dword [rax+INF_DETAIL],70
    cmp qword [rax+INF_WORKSIZE],123456
    jae .workok
    mov qword [rax+INF_WORKNEED],123456
    mov eax,3
    ret
.workok:
    cmp qword [rax+INF_OUTCAP],48
    jae .outok
    mov eax,2
    ret
.outok:
    mov rcx,[rax+INF_OUTPTR]
    xor edx,edx                 ; index pixel 0..11
.fill:
    mov eax,edx
    and eax,3                   ; x
    imul eax,eax,40
    mov [rcx+rdx*4],al          ; B
    mov eax,edx
    shr eax,2                   ; y
    imul eax,eax,80
    mov [rcx+rdx*4+1],al        ; G
    mov byte [rcx+rdx*4+2],200  ; R
    mov byte [rcx+rdx*4+3],255  ; A
    inc edx
    cmp edx,12
    jb .fill
    mov eax,1
    ret
