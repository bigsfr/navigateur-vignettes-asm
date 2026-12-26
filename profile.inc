; Optional diagnostic only (environment NAV_PROFILE=1). No paths logged.
; Per-worker job counters are private; format aggregates reset only after
; worker and paint quiescence. Writer counters are atomic session totals.
%define PROFILE_FORMATS 12
%define PROFILE_BUCKETS 24
%define PROFILE_STRIDE 256
%define PF_COUNT 0
%define PF_FAIL 8
%define PF_TOTAL 16
%define PF_CACHE 24
%define PF_READ 32
%define PF_DECODE 40
%define PF_RESIZE 48
%define PF_GDI 56
%define PF_ENQUEUE 64
%define PF_HIST 80

section .data
profileEnv db "NAV_PROFILE",0
profileEnvOn db "profile enabled (extension classes, microseconds, histogram upper bounds; 0=overflow)",13,10,0
profileKernel db "kernel32.dll",0
profileMemProc db "K32GetProcessMemoryInfo",0
profileNames db "PNG ",0,"JPEG",0,"WEBP",0,"JXL ",0,"SVG ",0,"GIF ",0,"BMP ",0,"TIFF",0,"AVIF",0,"ICO ",0,"JP2 ",0,"OTHR",0
profileModes db "miss",0,"hit ",0
profileFmt db "profile gen=%u format=%s cache=%s n=%u fail=%u mean_us=%u lookup=%u read=%u decode+dispatch=%u resize=%u gdi=%u enqueue=%u",13,10,0
profileQuantFmt db "profile gen=%u format=%s cache=%s p50_upper_us=%u p95_upper_us=%u",13,10,0
profilePaintFmt db "profile gen=%u paints=%u paint_mean_us=%u cells=%u cell_mean_us=%u views=%u first_samples=%u first_mean_us=%u first_max_us=%u full_samples=%u full_mean_us=%u full_max_us=%u",13,10,0
profileMemFmt db "profile gen=%u working_set_KiB=%u peak_WS_KiB=%u private_KiB=%u GDI=%u work_KiB=%u pix_KiB=%u file_KiB=%u entries_KiB=%u resident_KiB=%u",13,10,0
profileScanPhasesFmt db "profile scan gen=%u reuse=%u quiesce_wait_us=%u reset_us=%u inventory_us=%u",13,10,0
profileRequestFmt db "profile request gen=%u mode=%u input_first_us=%u input_full_paint_us=%u cache_payload_KiB=%u cache_alloc_fails=%u",13,10,0
profileWriterFmt db "profile writer session attempts=%u service_mean_us=%u",13,10,0

section .bss
alignb 64
profileEnabled resd 1
alignb 64
profileMemFn resq 1
profileWriterCount resq 1
profileWriterUs resq 1
; Latest request timing survives ScanThread profile reset; only UI thread
; updates request fields. Mode 0 folder/F5, 1 zoom. 0 us means absent.
profileRequestTick resq 1
profileRequestFirst resq 1
profileRequestFull resq 1
profileRequestGen resd 1
profileRequestMode resd 1
; per-generation state
profileResetStart:
profileJobs resq WORKER_STORAGE*4                  ; read, resize, GDI, padding
alignb 64
profileStats resb PROFILE_BUCKETS*PROFILE_STRIDE
profilePaintCells resq 1
profilePaintCellUs resq 1
profileViewTick resq 1
profileViewStart resd 1
profileViewEnd resd 1
profileFirstDone resd 1
profileFullDone resd 1
profileViews resq 1
profileFirstN resq 1
profileFirstUs resq 1
profileFirstMax resq 1
profileFullN resq 1
profileFullUs resq 1
profileFullMax resq 1
profileResetEnd:
section .text

ProfileInit:
    push rbp
    mov rbp,rsp
    sub rsp,64
    lea rcx,[profileEnv]
    lea rdx,[rbp-16]
    mov r8d,4
    call GetEnvironmentVariableA
    cmp eax,1
    jne .done
    cmp byte [rbp-16],'1'
    jne .done
    mov dword [profileEnabled],1
    lea rcx,[profileKernel]
    call GetModuleHandleA
    test rax,rax
    jz .msg
    mov rcx,rax
    lea rdx,[profileMemProc]
    call GetProcAddress
    mov [profileMemFn],rax
.msg:
    lea rcx,[profileEnvOn]
    call LogLine
.done:
    leave
    ret

; Private per-worker phase array. rcx=entry, edx=0 read/1 resize/2 GDI, r8=us.
ProfileAccumulate:
    test rcx,rcx
    jz .done
    cmp edx,2
    ja .done
    mov eax,[rcx+340]
    and eax,WORKER_MASK
    shl eax,5
    lea rcx,[profileJobs]
    add rcx,rax
    add [rcx+rdx*8],r8
.done:
    ret

; Measure interval, preserve original function result r9 -> rax.
ProfileEnd:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    call NowUs
    sub rax,[rbp-24]
    jnc .delta
    xor eax,eax
.delta:
    mov rcx,[rbp-8]
    mov edx,[rbp-16]
    mov r8,rax
    call ProfileAccumulate
    mov rax,[rbp-32]
    leave
    ret

ProfileJobReset:
    mov eax,[rcx+340]
    and eax,WORKER_MASK
    shl eax,5
    lea rcx,[profileJobs]
    vpxor ymm0,ymm0,ymm0
    vmovdqu [rcx+rax],ymm0
    vzeroupper
    ret

; common extension classes; exact lower-case suffix, path bounded 260.
; Renamed/unknown formats are classified by extension, not signature.
ProfileFormat:
    lea r8,[rcx+E_PATH]
    xor edx,edx
    mov r9d,-1
.scan:
    cmp edx,260
    jae .other
    movzx eax,byte [r8+rdx]
    test eax,eax
    jz .have
    cmp al,'.'
    jne .slash
    lea r9d,[edx+1]
    jmp .next
.slash:
    cmp al,92
    je .clear
    cmp al,'/'
    jne .next
.clear:
    mov r9d,-1
.next:
    inc edx
    jmp .scan
.have:
    cmp r9d,-1
    je .other
    sub edx,r9d
    cmp edx,3
    jb .other
    cmp edx,4
    ja .other
    mov eax,[r8+r9]                ; 3..4 bytes plus NUL; bounded by path end
    or eax,0x20202020
    cmp edx,3
    jne .len4
    and eax,0x00ffffff
    cmp eax,0x676e70               ; png
    je .png
    cmp eax,0x67706a               ; jpg
    je .jpeg
    cmp eax,0x65706a               ; jpe
    je .jpeg
    cmp eax,0x6c786a               ; jxl
    je .jxl
    cmp eax,0x677673               ; svg
    je .svg
    cmp eax,0x666967               ; gif
    je .gif
    cmp eax,0x706d62               ; bmp
    je .bmp
    cmp eax,0x666974               ; tif
    je .tiff
    cmp eax,0x6f6369               ; ico
    je .ico
    cmp eax,0x32706a               ; jp2
    je .jp2
    cmp eax,0x6b326a               ; j2k
    je .jp2
    jmp .other
.len4:
    cmp eax,0x6765706a             ; jpeg
    je .jpeg
    cmp eax,0x70626577             ; webp
    je .webp
    cmp eax,0x66666974             ; tiff
    je .tiff
    cmp eax,0x66697661             ; avif
    je .avif
.other: mov eax,11
    ret
.png: xor eax,eax
    ret
.jpeg: mov eax,1
    ret
.webp: mov eax,2
    ret
.jxl: mov eax,3
    ret
.svg: mov eax,4
    ret
.gif: mov eax,5
    ret
.bmp: mov eax,6
    ret
.tiff: mov eax,7
    ret
.avif: mov eax,8
    ret
.ico: mov eax,9
    ret
.jp2: mov eax,10
    ret

; rcx entry, edx success 0/1, r8 lookup us, r9 native us,
; [rsp+32] enqueue us. Native residual includes decoder, dispatch,
; decoder-internal resize (e.g. PNG streaming), alloc/free and retries.
ProfileCommit:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    call ProfileFormat
    shl eax,1
    mov rcx,[rbp-8]
    cmp dword [rcx+336],'C'
    je .hit
    cmp dword [rcx+336],'D'
    jne .class
.hit:
    inc eax
.class:
    shl eax,8
    lea rcx,[profileStats]
    add rcx,rax
    mov [rbp-40],rcx
    cmp dword [rbp-16],0
    jne .notfail
    lock inc qword [rcx+PF_FAIL]
.notfail:
    mov rax,[rbp-24]
    lock add [rcx+PF_CACHE],rax
    add rax,[rbp-32]
    add rax,[rbp+48]
    lock add [rcx+PF_TOTAL],rax
    mov [rbp-48],rax
    mov rax,[rbp+48]
    lock add [rcx+PF_ENQUEUE],rax
    mov rax,[rbp-8]
    mov eax,[rax+340]
    and eax,WORKER_MASK
    shl eax,5
    lea rdx,[profileJobs]
    add rdx,rax
    mov rax,[rdx]
    lock add [rcx+PF_READ],rax
    mov r8,rax
    mov rax,[rdx+8]
    lock add [rcx+PF_RESIZE],rax
    add r8,rax
    mov rax,[rdx+16]
    lock add [rcx+PF_GDI],rax
    add r8,rax
    mov rax,[rbp-32]
    sub rax,r8
    jnc .residual
    xor eax,eax
.residual:
    lock add [rcx+PF_DECODE],rax
    mov rax,[rbp-48]
    ; buckets 0 <64 us, 1 <128 ... 14 <1,048,576, 15 >=1,048,576
    or rax,1
    bsr rdx,rax
    sub edx,5
    jns .histpos
    xor edx,edx
.histpos:
    cmp edx,15
    jbe .histok
    mov edx,15
.histok:
    lock inc qword [rcx+PF_HIST+rdx*8]
    lock inc qword [rcx+PF_COUNT] ; commit sample last
    leave
    ret

; Quantile bucket upper bound (exclusive), zero indicates overflow.
; rcx=stats row, edx=percentile 50/95; quiescent caller.
ProfileQuantile:
    mov rax,[rcx+PF_COUNT]
    imul rax,rdx
    add rax,99
    xor edx,edx
    mov r8d,100
    div r8
    mov r8,rax
    xor r9d,r9d
.loop:
    cmp r9d,15
    jae .overflow
    sub r8,[rcx+PF_HIST+r9*8]
    jbe .found
    inc r9d
    jmp .loop
.found:
    mov ecx,r9d
    mov eax,64
    shl eax,cl
    ret
.overflow:
    xor eax,eax
    ret

; UI only, freeze measurement at new visible viewport (not inventory append).
ProfileWindowStart:
    cmp dword [profileEnabled],0
    je .done
    mov eax,[visEnd]
    cmp eax,[visStart]
    jbe .done
    cmp qword [profileViewTick],0
    je .new
    mov eax,[visStart]
    cmp eax,[profileViewStart]
    jne .new
    mov eax,[visEnd]
    cmp eax,[profileViewEnd]
    je .done
.new:
    push rbp
    mov rbp,rsp
    sub rsp,32
    mov eax,[visStart]
    mov [profileViewStart],eax
    mov eax,[visEnd]
    mov [profileViewEnd],eax
    mov dword [profileFirstDone],0
    mov dword [profileFullDone],0
    call NowUs
    mov [profileViewTick],rax
    inc qword [profileViews]
    leave
.done:
    ret

; UI only after actual blit, rcx elapsed paint microseconds from NowUs.
ProfileRequestBegin:
    mov [profileRequestTick],rcx
    mov [profileRequestGen],edx
    mov [profileRequestMode],r8d
    mov qword [profileRequestFirst],0
    mov qword [profileRequestFull],0
    ret

; ProfilePaint callers have confirmed final screen transfer success.
ProfileRequestPaint:
    cmp qword [profileRequestTick],0
    je .done
    mov eax,[generation]
    cmp eax,[profileRequestGen]
    jne .done
    cmp eax,[scanGen]
    jne .done
    cmp dword [paintVisReady],0
    je .done
    cmp qword [profileRequestFull],0
    jne .done
    push rbp
    mov rbp,rsp
    sub rsp,32
    call NowUs
    sub rax,[profileRequestTick]
    jbe .ret
    cmp qword [profileRequestFirst],0
    jne .full
    mov [profileRequestFirst],rax
.full:
    mov ecx,[visEnd]
    sub ecx,[visStart]
    cmp ecx,[paintVisTotal]
    jne .ret
    cmp ecx,[paintVisReady]
    jne .ret
    mov [profileRequestFull],rax
.ret:
    leave
.done:
    ret

ProfilePaint:
    cmp dword [profileEnabled],0
    je .done
    sub rsp,40
    call ProfileRequestPaint
    add rsp,40
    cmp qword [profileViewTick],0
    je .done
    cmp dword [paintVisReady],0
    je .done
    push rbp
    mov rbp,rsp
    sub rsp,32
    call NowUs
    sub rax,[profileViewTick]
    cmp dword [profileFirstDone],0
    jne .full
    mov dword [profileFirstDone],1
    inc qword [profileFirstN]
    add [profileFirstUs],rax
    cmp rax,[profileFirstMax]
    jbe .full
    mov [profileFirstMax],rax
.full:
    cmp dword [profileFullDone],0
    jne .end
    mov ecx,[profileViewEnd]
    sub ecx,[profileViewStart]
    cmp ecx,[paintVisTotal]
    jne .end
    cmp ecx,[paintVisReady]
    jne .end
    mov dword [profileFullDone],1
    inc qword [profileFullN]
    add [profileFullUs],rax
    cmp rax,[profileFullMax]
    jbe .end
    mov [profileFullMax],rax
.end:
    leave
.done:
    ret

; Safe only after paint/worker quiescence. Reset not touching writer totals.
ProfileReset:
    lea rdx,[profileResetStart]
    lea rcx,[profileResetEnd]
    sub rcx,rdx
    shr rcx,3
    xor eax,eax
.loop:
    mov [rdx],rax
    add rdx,8
    dec rcx
    jnz .loop
    ret

; Snapshot after all decode workers and paint quiesce. No exact per-file
; data logged. Process memory snapshot may include cache-writer work.
ProfileLog:
    cmp dword [profileEnabled],0
    je .quick
    cmp dword [scanGen],0
    je .quick
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov qword [rbp-8],0
.loop:
    mov rax,[rbp-8]
    cmp eax,PROFILE_BUCKETS
    jae .summary
    shl eax,8
    lea rcx,[profileStats]
    add rcx,rax
    mov [rbp-16],rcx
    cmp qword [rcx+PF_COUNT],0
    je .next
    mov rax,[rbp-8]
    shr rax,1
    imul rax,5
    lea rdx,[profileNames]
    add rdx,rax
    mov [rbp-24],rdx
    mov rax,[rbp-8]
    and eax,1
    imul eax,5
    lea rdx,[profileModes]
    add rdx,rax
    mov [rbp-32],rdx
    mov rax,[rcx+PF_COUNT]
    mov [rsp+32],rax
    mov rax,[rcx+PF_FAIL]
    mov [rsp+40],rax
    ; contiguous phase sums PF_TOTAL..PF_ENQUEUE; means.
    mov r9d,PF_TOTAL
    mov r8d,48
.means:
    mov rax,[rcx+r9]
    xor edx,edx
    div qword [rcx+PF_COUNT]
    mov [rsp+r8],rax
    add r9d,8
    add r8d,8
    cmp r9d,PF_ENQUEUE
    jbe .means
    lea rcx,[profileFmt]
    mov edx,[scanGen]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call LogFmt12
    mov rcx,[rbp-16]
    mov edx,50
    call ProfileQuantile
    mov [rsp+32],rax
    mov rcx,[rbp-16]
    mov edx,95
    call ProfileQuantile
    mov [rsp+40],rax
    lea rcx,[profileQuantFmt]
    mov edx,[scanGen]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call LogFmt5
.next:
    inc qword [rbp-8]
    jmp .loop
.summary:
    mov rax,[profilePaintCells]
    mov [rsp+32],rax
    xor eax,eax
    cmp qword [profilePaintCells],0
    je .cellavg
    mov rax,[profilePaintCellUs]
    xor edx,edx
    div qword [profilePaintCells]
.cellavg:
    mov [rsp+40],rax
    mov rax,[profileViews]
    mov [rsp+48],rax
    mov rax,[profileFirstN]
    mov [rsp+56],rax
    xor eax,eax
    cmp qword [profileFirstN],0
    je .firstavg
    mov rax,[profileFirstUs]
    xor edx,edx
    div qword [profileFirstN]
.firstavg:
    mov [rsp+64],rax
    mov rax,[profileFirstMax]
    mov [rsp+72],rax
    mov rax,[profileFullN]
    mov [rsp+80],rax
    xor eax,eax
    cmp qword [profileFullN],0
    je .fullavg
    mov rax,[profileFullUs]
    xor edx,edx
    div qword [profileFullN]
.fullavg:
    mov [rsp+88],rax
    mov rax,[profileFullMax]
    mov [rsp+96],rax
    xor eax,eax
    cmp qword [paintCount],0
    je .paintavg
    mov rax,[paintUs]
    xor edx,edx
    div qword [paintCount]
.paintavg:
    lea rcx,[profilePaintFmt]
    mov edx,[scanGen]
    mov r8,[paintCount]
    mov r9,rax
    call LogFmt12
    mov eax,[scanGen]
    cmp eax,[profileRequestGen]
    jne .request_log_done
    lea rcx,[profileRequestFmt]
    mov edx,eax
    mov r8d,[profileRequestMode]
    mov r9,[profileRequestFirst]
    mov rax,[profileRequestFull]
    mov [rsp+32],rax
    mov rax,[cacheAsyncBytes]
    shr rax,10
    mov [rsp+40],rax
    mov eax,[cacheAsyncAllocFails]
    mov [rsp+48],rax
    call LogFmt6
.request_log_done:
    ; PROCESS_MEMORY_COUNTERS_EX, optional dynamically loaded Win7+ export.
    lea rax,[rbp-128]
    vpxor ymm0,ymm0,ymm0
    vmovdqu [rax],ymm0
    vmovdqu [rax+32],ymm0
    vmovdqu [rax+64],xmm0
    mov dword [rax],80
    vzeroupper
    call GetCurrentProcess
    mov [rbp-136],rax
    cmp qword [profileMemFn],0
    je .memdone
    mov rcx,rax
    lea rdx,[rbp-128]
    mov r8d,80
    call qword [profileMemFn]
.memdone:
    mov rcx,[rbp-136]
    xor edx,edx
    call GetGuiResources
    mov [rsp+40],rax
    mov rax,[rbp-128+16] ; current WS
    shr rax,10
    mov r8,rax
    mov rax,[rbp-128+8]  ; peak WS
    shr rax,10
    mov r9,rax
    mov rax,[rbp-128+72] ; private
    shr rax,10
    mov [rsp+32],rax
    xor eax,eax
    lea rdx,[threadWorkCap]
    %assign wi 0
    %rep WORKER_LIMIT
    add rax,[rdx+8*wi]
    %assign wi wi+1
    %endrep
    shr rax,10
    mov [rsp+48],rax
    xor eax,eax
    lea rdx,[threadPixCap]
    %assign wi 0
    %rep WORKER_LIMIT
    add rax,[rdx+8*wi]
    %assign wi wi+1
    %endrep
    shr rax,10
    mov [rsp+56],rax
    xor eax,eax
    lea rdx,[threadFileBufCap]
    %assign wi 0
    %rep WORKER_LIMIT
    add rax,[rdx+8*wi]
    %assign wi wi+1
    %endrep
    shr rax,10
    mov [rsp+64],rax
    mov eax,[entryCommitted]
    imul rax,ENTRY_SIZE
    shr rax,10
    mov [rsp+72],rax
    mov rax,[cacheBytes]
    shr rax,10
    mov [rsp+80],rax
    lea rcx,[profileMemFmt]
    mov edx,[scanGen]
    call LogFmt6
    lea rcx,[profileWriterFmt]
    mov r8,[profileWriterCount]
    xor eax,eax
    test r8,r8
    jz .writeravg
    mov rax,[profileWriterUs]
    xor edx,edx
    div r8
.writeravg:
    mov rdx,r8
    mov r8,rax
    call LogFmt2
    leave
.quick:
    ret
