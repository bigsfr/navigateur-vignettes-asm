; Dedicated JXL DC cache I/O. Only worker threads call load/store.
; A per-cache exclusive lease prevents competing current instances from writing
; or pruning both namespaces. At most 128 Mio of .jdc/.jdt data, conservative
; reservation prevents concurrent workers exceeding the cap. No normal
; cache slot, header or filename can be mistaken for this partial preview.
%define DC_CACHE_MAX (128*1024*1024)
%define DC_CACHE_ATTR_REPARSE 0x400
%define DC_CACHE_OPEN_REPARSE 0x00200000
section .text
%include "jxl_dc_cache_format.inc"

; Source metadata freshly checked against the scan identity. Same-size file
; with deliberately restored mtime is outside this metadata-cache contract.
DCCacheSourceSame:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx
    add rcx,E_PATH
    xor edx,edx
    lea r8,[rbp-48]             ; WIN32_FILE_ATTRIBUTE_DATA (36 bytes)
    call GetFileAttributesExA
    test eax,eax
    jz .bad
    test dword [rbp-48],FILE_ATTRIBUTE_DIRECTORY|DC_CACHE_ATTR_REPARSE
    jnz .bad
    mov rcx,[rbp-8]
    mov eax,[rbp-48+32]
    mov edx,[rbp-48+28]
    shl rdx,32
    or rax,rdx
    cmp rax,[rcx+E_SIZE]
    jne .bad
    mov rax,[rbp-48+20]
    cmp rax,[rcx+24]
    jne .bad
    mov eax,1
    leave
    ret
.bad:
    xor eax,eax
    leave
    ret

; CachePathKey generates the same exact hash prefix but normal suffix.
; Replace only its last four chars in the private buffer.
; rcx hash, rdx buffer, r8d kind 0=DC final, 1=DC temp, 2=normal temp.
DCCachePath:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rdx
    mov [rbp-16],r8d
    call CachePathKey
    mov rcx,[rbp-8]
    xor eax,eax
.scan:
    cmp byte [rcx+rax],0
    je .end
    inc eax
    jmp .scan
.end:
    mov edx,0x63646a2e         ; ".jdc"
    cmp dword [rbp-16],0
    je .write
    mov edx,0x74646a2e         ; ".jdt"
    cmp dword [rbp-16],2
    jne .write
    mov edx,0x74636e2e         ; ".nct", reserved normal temp
.write:
    mov [rcx+rax-4],edx
    leave
    ret

; Only exact filenames owned by this namespace, no arbitrary wildcard deletion.
; rcx filename -> eax 1 final, 2 temporary, 0 foreign
DCCacheNameKind:
    xor edx,edx
.loop:
    movzx eax,byte [rcx+rdx]
    cmp al,'0'
    jb .bad
    cmp al,'9'
    jbe .next
    or al,32
    cmp al,'a'
    jb .bad
    cmp al,'f'
    ja .bad
.next:
    inc edx
    cmp edx,16
    jb .loop
    cmp byte [rcx+20],0
    jne .bad
    cmp dword [rcx+16],0x63646a2e
    je .final
    cmp dword [rcx+16],0x74646a2e
    jne .bad
    mov eax,2
    ret
.final:
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

; Exclusive lease + bounded startup cleanup. Skip if directory is a reparse
; point or another instance owns the lease. Temp records never read as final.
DCCacheStartup:
    push rbp
    mov rbp,rsp
    sub rsp,2048
    mov dword [dcCacheReady],0
    mov qword [dcCacheBytes],0
    ; Strip the final separator before lstat-equivalent attribute check:
    ; trailing slash must not accidentally dereference a directory junction.
    lea rdx,[cacheDir]
    lea rcx,[rbp-400]
    xor eax,eax
.dircopy:
    mov r8b,[rdx+rax]
    mov [rcx+rax],r8b
    test r8b,r8b
    jz .dirend
    inc eax
    cmp eax,299
    jb .dircopy
    jmp .done
.dirend:
    test eax,eax
    jz .done
    cmp byte [rcx+rax-1],92
    je .dirtrim
    cmp byte [rcx+rax-1],47
    jne .dircheck
.dirtrim:
    mov byte [rcx+rax-1],0
.dircheck:
    call GetFileAttributesA
    cmp eax,-1
    je .done
    test eax,DC_CACHE_ATTR_REPARSE
    jnz .done
    test eax,FILE_ATTRIBUTE_DIRECTORY
    jz .done
    lea rcx,[rbp-400]
    lea rdx,[szDCCacheLease]
    lea r8,[cacheDir]
    call wsprintfA
    lea rcx,[rbp-400]
    call GetFileAttributesA
    cmp eax,-1
    je .leaseopen
    test eax,FILE_ATTRIBUTE_DIRECTORY|DC_CACHE_ATTR_REPARSE
    jnz .done
.leaseopen:
    lea rcx,[rbp-400]
    mov edx,0x40000000
    xor r8d,r8d
    xor r9d,r9d
    mov qword [rsp+32],4       ; OPEN_ALWAYS
    mov qword [rsp+40],DC_CACHE_OPEN_REPARSE|0x80
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .done
    mov [dcCacheLease],rax     ; held until process exit
    ; One known normal temporary name. Remove only regular owned temp
    ; after acquiring the exclusive lease, never while another writer runs.
    xor ecx,ecx
    lea rdx,[rbp-400]
    mov r8d,2
    call DCCachePath
    lea rcx,[rbp-400]
    call GetFileAttributesA
    cmp eax,-1
    je .normalcleaned
    test eax,FILE_ATTRIBUTE_DIRECTORY|DC_CACHE_ATTR_REPARSE
    jnz .normalcleaned
    lea rcx,[rbp-400]
    call DeleteFileA
.normalcleaned:
    lea rcx,[rbp-400]
    lea rdx,[szDCCachePattern]
    lea r8,[cacheDir]
    call wsprintfA
    lea rcx,[rbp-400]
    lea rdx,[rbp-1024]
    call FindFirstFileA
    cmp rax,INVALID_HANDLE_VALUE
    jne .opened92
    call GetLastError
    cmp eax,2
    je .ready
    cmp eax,18
    je .ready
    jmp .abandon92
.opened92:
    mov [rbp-8],rax
.loop:
    test dword [rbp-1024],FILE_ATTRIBUTE_DIRECTORY|DC_CACHE_ATTR_REPARSE
    jnz .next
    lea rcx,[rbp-1024+44]
    call DCCacheNameKind
    test eax,eax
    jz .next
    mov [rbp-12],eax
    mov eax,[rbp-1024+32]
    mov edx,[rbp-1024+28]
    shl rdx,32
    or rax,rdx
    mov [rbp-24],rax
    cmp dword [rbp-12],2
    je .remove
    cmp rax,DCCH_SIZE+4
    jb .remove
    cmp rax,DCCH_MAX
    ja .remove
    add rax,[dcCacheBytes]
    cmp rax,DC_CACHE_MAX
    jbe .account
.remove:
    lea rcx,[rbp-1400]
    lea rdx,[szFmtCachePath]
    lea r8,[cacheDir]
    lea r9,[rbp-1024+44]
    call wsprintfA
    lea rcx,[rbp-1400]
    call DeleteFileA
    test eax,eax
    jnz .next
.account:
    mov rax,[rbp-24]
    add [dcCacheBytes],rax    ; failed deletes still counted
    jnc .next
    mov qword [dcCacheBytes],-1 ; saturated, no writes
.next:
    mov rcx,[rbp-8]
    lea rdx,[rbp-1024]
    call FindNextFileA
    test eax,eax
    jnz .loop
    call GetLastError
    mov [rbp-32],eax
    mov rcx,[rbp-8]
    call FindClose
    cmp dword [rbp-32],18
    jne .abandon92
.ready:
    mov dword [dcCacheReady],1
    jmp .done
.abandon92:
    ; An incomplete inventory cannot establish the shared write quota.
    ; Leave normal cache direct reads available; release the exclusive lease.
    mov rcx,[dcCacheLease]
    call CloseHandle
    mov qword [dcCacheLease],0
    lea rcx,[szDCCacheStartupIncomplete92]
    call LogLine
.done:
    leave
    ret

; Reserve bytes exactly before creating a temporary record. A replacement
; may leave the old charge until next startup (conservative, never overshoot).
DCCacheReserve:
    mov rax,[dcCacheBytes]
.retry:
    mov rdx,rax
    add rdx,rcx
    jc .no
    cmp rdx,DC_CACHE_MAX
    ja .no
    lock cmpxchg [dcCacheBytes],rdx
    jne .retry
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; DCCacheLoad(entry) -> HBITMAP or zero. Source dims and JXLD restored.
DCCacheLoad:
    push rbp
    mov rbp,rsp
    sub rsp,640
    mov [rbp-8],rcx
    cmp dword [dcCacheReady],0
    je .miss
    call ThumbJobCurrent
    test eax,eax
    jz .miss
    mov rcx,[rbp-8]
    lea rdx,[szExtJxl]
    call IsExtIn
    test eax,eax
    jz .miss
    mov rcx,[rbp-8]
    call DCCacheSourceSame
    test eax,eax
    jz .miss
    mov rcx,[rbp-8]
    call CacheKey
    mov rcx,rax
    lea rdx,[rbp-400]
    xor r8d,r8d
    call DCCachePath
    lea rcx,[rbp-400]
    call GetFileAttributesA
    cmp eax,-1
    je .miss
    test eax,FILE_ATTRIBUTE_DIRECTORY|DC_CACHE_ATTR_REPARSE
    jnz .miss
    lea rcx,[rbp-400]
    mov edx,GENERIC_READ
    mov r8d,1
    xor r9d,r9d
    mov qword [rsp+32],OPEN_EXISTING
    mov qword [rsp+40],DC_CACHE_OPEN_REPARSE|0x08000000
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .miss
    mov [rbp-16],rax
    mov rcx,rax
    lea rdx,[rbp-24]
    call GetFileSizeEx
    test eax,eax
    jz .closemiss
    cmp qword [rbp-24],DCCH_SIZE+4
    jb .closeinvalid
    cmp qword [rbp-24],DCCH_MAX
    ja .closeinvalid
    mov rcx,[rbp-8]
    call ScratchBuf
    mov [rbp-32],rax
    mov rcx,[rbp-16]
    mov rdx,rax
    mov r8,[rbp-24]
    mov qword [rbp-40],0
    lea r9,[rbp-40]
    mov qword [rsp+32],0
    call ReadFile
    test eax,eax
    jz .closemiss
    mov rax,[rbp-24]
    cmp rax,[rbp-40]
    jne .closeinvalid
    mov rcx,[rbp-16]
    call CloseHandle
    mov rcx,[rbp-8]
    mov rdx,[rbp-32]
    mov r8,[rbp-24]
    call DCCacheValidate
    test eax,eax
    jz .invalid
    mov rcx,[rbp-8]
    call DCCacheSourceSame
    test eax,eax
    jz .miss
    mov rcx,[rbp-8]
    call ThumbJobCurrent
    test eax,eax
    jz .miss
    mov rcx,[rbp-32]
    mov edx,[rcx+24]
    mov r8d,[rcx+28]
    add rcx,DCCH_SIZE
    xor r9d,r9d                ; DC subset is opaque
    call BgraToBitmap
    test rax,rax
    jz .miss
    mov [rbp-48],rax
    mov rcx,[rbp-8]
    mov rdx,[rbp-32]
    mov rax,[rdx+16]
    mov [rcx+320],rax
    mov rax,[rdx+24]
    mov [rcx+328],rax
    mov dword [rcx+376],DCCH_TAG
    mov dword [rcx+380],0
    lock inc dword [dcCacheHits]
    lock inc dword [cacheHits]
    mov rax,[rbp-48]
    leave
    ret
.closeinvalid:
    mov rcx,[rbp-16]
    call CloseHandle
.invalid:
    ; The exact known cache filename (never a source image). Quota charge
    ; may remain until startup, which is deliberately conservative.
    lea rcx,[rbp-400]
    call DeleteFileA
    lock inc dword [dcCacheInvalid]
    jmp .miss
.closemiss:
    mov rcx,[rbp-16]
    call CloseHandle
.miss:
    xor eax,eax
    leave
    ret

; DCCacheStore(entry) called only after genuine JXLD successful decode.
; Write temp, validate job/source again, atomically rename. Never overwrite
; a normal cache file. Interrupted writes cannot be accepted by the reader.
DCCacheStore:
    push rbp
    mov rbp,rsp
    sub rsp,896
    mov [rbp-8],rcx
    mov [rbp-16],rdx           ; independent writer-owned scratch
    mov [rbp-64],r8             ; actual allocation capacity
    cmp dword [dcCacheReady],0
    je .done
    call ThumbJobCurrent
    test eax,eax
    jz .done
    mov rcx,[rbp-8]
    lea rdx,[szExtJxl]
    call IsExtIn
    test eax,eax
    jz .done
    mov rcx,[rbp-8]
    call DCCacheSourceSame
    test eax,eax
    jz .done
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-64]
    call DCCachePack
    test eax,eax
    jz .done
    mov [rbp-24],rax
    mov rcx,rax
    call DCCacheReserve
    test eax,eax
    jz .done
    mov rcx,[rbp-8]
    call CacheKey
    mov [rbp-32],rax
    mov rcx,rax
    lea rdx,[rbp-400]
    xor r8d,r8d
    call DCCachePath
    mov rcx,[rbp-32]
    lea rdx,[rbp-720]
    mov r8d,1
    call DCCachePath
    mov rcx,[rbp-8]
    call ThumbJobCurrent
    test eax,eax
    jz .release
    lea rcx,[rbp-720]
    mov edx,0x40000000
    xor r8d,r8d
    xor r9d,r9d
    mov qword [rsp+32],1       ; CREATE_NEW: never overwrite existing temp
    mov qword [rsp+40],DC_CACHE_OPEN_REPARSE|0x80
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .release
    mov [rbp-40],rax
    mov rcx,rax
    mov rdx,[rbp-16]
    mov r8,[rbp-24]
    mov qword [rbp-48],0
    lea r9,[rbp-48]
    mov qword [rsp+32],0
    call WriteFile
    mov [rbp-56],eax
    mov rcx,[rbp-40]
    call CloseHandle
    cmp dword [rbp-56],0
    je .remove
    mov rax,[rbp-24]
    cmp rax,[rbp-48]
    jne .remove
    mov rcx,[rbp-8]
    call DCCacheSourceSame
    test eax,eax
    jz .remove
    mov rcx,[rbp-8]
    call ThumbJobCurrent
    test eax,eax
    jz .remove
    lea rcx,[rbp-720]
    lea rdx,[rbp-400]
    mov r8d,1                  ; MOVEFILE_REPLACE_EXISTING
    call MoveFileExA
    test eax,eax
    jz .remove
    lock inc dword [dcCacheStores]
    jmp .done
.remove:
    lea rcx,[rbp-720]
    call DeleteFileA
    test eax,eax
    jz .done                  ; retained charge when deletion fails
.release:
    mov rax,[rbp-24]
    lock sub [dcCacheBytes],rax
.done:
    leave
    ret
