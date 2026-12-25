; Zoom helpers: used by serialized scan restart and GUI anchor application.
; Capture top row's first file index and pixel offset in that old row.
; rcx scrollY, edx old columns, r8d old row height, r9d inventory count
; -> eax anchor index, edx offset (0/0 if no valid inventory).
ThumbZoomAnchor:
    test r9d,r9d
    jz .bad
    test edx,edx
    jz .bad
    test r8d,r8d
    jz .bad
    mov r10d,edx
    mov eax,ecx
    xor edx,edx
    div r8d
    imul eax,r10d
    cmp eax,r9d
    jb .done
    lea eax,[r9-1]
    xor edx,edx
.done:
    ret
.bad:
    xor eax,eax
    xor edx,edx
    ret

; rcx index, edx new columns, r8d old offset, r9d old row height,
; [rsp+40] new row height. -> eax desired scrollY (UI clamps to max).
ThumbZoomScroll:
    test edx,edx
    jz .bad
    test r9d,r9d
    jz .bad
    mov r10d,[rsp+40]
    test r10d,r10d
    jz .bad
    mov r11d,edx
    mov eax,ecx
    xor edx,edx
    div r11d
    imul eax,r10d
    mov r11d,eax
    mov eax,r8d
    imul eax,r10d
    xor edx,edx
    div r9d
    add eax,r11d
    ret
.bad:
    xor eax,eax
    ret

; After scan quiescence and GDI DeleteObject, clear mutable thumbnail data
; without touching inventory identity/route/path/metadata/name offset.
; rcx entry; neither allocates nor frees GDI resources.
ThumbZoomResetEntry:
    mov dword [rcx+E_STATE],0
    mov qword [rcx+E_THUMB],0
    mov dword [rcx+E_JOB_SIZE],0
    mov dword [rcx+E_JOB_GEN],0
    vpxor ymm0,ymm0,ymm0
    vmovdqu [rcx+352],ymm0
    vzeroupper
    mov qword [rcx+320],0
    mov qword [rcx+328],0
    mov qword [rcx+336],0
    mov dword [rcx+348],0
    ret

; Only reuse a completed inventory for a zoom request, exact same absolute
; path. Case changes conservatively rescan (NTFS case-sensitive dirs exist).
; ecx kind(1=zoom), edx inventoryReady, r8 previous, r9 requested.
ThumbZoomCanReuse:
    xor eax,eax
    cmp ecx,1
    jne .done
    cmp edx,1
    jne .done
    xor ecx,ecx
.loop:
    cmp ecx,260
    jae .done
    mov dl,[r8+rcx]
    cmp dl,[r9+rcx]
    jne .done
    test dl,dl
    jz .yes
    inc ecx
    jmp .loop
.yes:
    mov eax,1
.done:
    ret
