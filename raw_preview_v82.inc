; RAW camera preview, no sensor decoding. One read-only random-access handle,
; scan identity bound before and after the extraction. RAF byte ranges or
; classic TIFF IFD tree (bounded) with manufacturer/CR2 signature. Only
; explicitly declared complete JPEGs; no marker search or maker notes.
; All file offsets are unsigned 32-bit on disk, widened before arithmetic.
; Max 4GiB-1 file, 16 IFDs, 256 entries/IFD, 48 metadata extents, 16MiB JPEG.
; Return HBITMAP or zero. Actual source dims are JPEG dims, not sensor dims.
%define RP_ENTRY -8
%define RP_HANDLE -16
%define RP_SIZE -24
%define RP_ORDER -32
%define RP_KIND -40
%define RP_BUF -48
%define RP_DEAD -56
%define RP_TMP -64
%define RP_TIME -72
%define RP_IO -80
%define RP_BESTOFF -88
%define RP_BESTLEN -96
%define RP_NQ -104
%define RP_QI -112
%define RP_CUR -120
%define RP_DIRLEN -128
%define RP_NTAG -136
%define RP_TI -144
%define RP_MAKE -152
%define RP_NR -160
%define RP_FLAGS -168
%define RP_COMPR -176
%define RP_PHOTO -184
%define RP_STRIPOFF -192
%define RP_STRIPLEN -200
%define RP_JPEGOFF -208
%define RP_JPEGLEN -216
%define RP_SUBN -224
%define RP_SUBI -232
%define RP_ORIENT -240
%define RP_RAWIFD -248
%define RP_BITMAP -256
%define RP_TAG -264
%define RP_HEADER -272
%define RP_CANDEND -280
%define RP_CANDOFF -288
%define RP_CANDLEN -296
%define RP_SOTAG -304
%define RP_SLTAG -312
%define RP_TOTAG -320
%define RP_TLTAG -328
%define RP_PAIRS_N -336
%define RP_PAIR_I -344
%define RP_PAIR_OFF -352
%define RP_PAIR_LEN -360
%define RP_PAIR_SIZEO -368
%define RP_PAIR_SIZEL -376
%define RP_PAIR_TAG -384
%define RP_PAIR_DST -392
%define RP_QUEUE -1536
%define RP_RANGE -2304
DecodeRawPreview82:
    push rbp
    mov rbp,rsp
    sub rsp,2464
    mov [rbp+RP_ENTRY],rcx
    mov qword [rbp+RP_HANDLE],INVALID_HANDLE_VALUE
    mov qword [rbp+RP_BITMAP],0
    ; kind 1 RAF; 2 CR2; 3 Nikon NEF/NRW; 4 Sony ARW; 5 PEF; 6 ERF; 7 SRW
    lea rdx,[Raw82RafExt]
    call IsExtIn
    mov edx,1
    test eax,eax
    jnz .kind
    mov rcx,[rbp+RP_ENTRY]
    lea rdx,[Raw82Cr2Ext]
    call IsExtIn
    mov edx,2
    test eax,eax
    jnz .kind
    mov rcx,[rbp+RP_ENTRY]
    lea rdx,[Raw82NikonExt]
    call IsExtIn
    mov edx,3
    test eax,eax
    jnz .kind
    mov rcx,[rbp+RP_ENTRY]
    lea rdx,[Raw82SonyExt]
    call IsExtIn
    mov edx,4
    test eax,eax
    jnz .kind
    mov rcx,[rbp+RP_ENTRY]
    lea rdx,[Raw82PentaxExt]
    call IsExtIn
    mov edx,5
    test eax,eax
    jnz .kind
    mov rcx,[rbp+RP_ENTRY]
    lea rdx,[Raw82EpsonExt]
    call IsExtIn
    mov edx,6
    test eax,eax
    jnz .kind
    mov rcx,[rbp+RP_ENTRY]
    lea rdx,[Raw82SamsungExt]
    call IsExtIn
    mov edx,7
    test eax,eax
    jz .bad
.kind:
    mov [rbp+RP_KIND],rdx
    mov rcx,[rbp+RP_ENTRY]
    mov rax,[rcx+E_SIZE]
    cmp rax,16
    jb .bad
    mov edx,0xffffffff
    cmp rax,rdx
    ja .bad
    mov [rbp+RP_SIZE],rax
    lea rcx,[rcx+E_PATH]
    mov edx,GENERIC_READ
    mov r8d,FILE_SHARE_READ
    xor r9d,r9d
    mov qword [rsp+32],OPEN_EXISTING
    mov qword [rsp+40],0x10000000 ; FILE_FLAG_RANDOM_ACCESS
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .bad
    mov [rbp+RP_HANDLE],rax
    call GetTickCount64
    add rax,5000
    mov [rbp+RP_DEAD],rax
    call .identity
    test eax,eax
    jz .bad
    mov rcx,[rbp+RP_ENTRY]
    mov edx,8192
    call FileBufEnsure
    test rax,rax
    jz .bad
    mov [rbp+RP_BUF],rax
    mov qword [rbp+RP_NR],0
    mov qword [rbp+RP_BESTLEN],0
    mov qword [rbp+RP_BESTOFF],0
    mov qword [rbp+RP_RAWIFD],0
    mov qword [rbp+RP_NQ],0
    mov qword [rbp+RP_QI],0
    mov qword [rbp+RP_MAKE],0
    mov r9d,16
    cmp qword [rbp+RP_KIND],1
    jne .notrafhdr
    mov r9d,108
    jmp .hdrread
.notrafhdr:
    cmp qword [rbp+RP_KIND],2
    je .hdrread
    ; Read 16 to reject CR2 aliases, but ordinary TIFF IFD0 may start at 8.
.hdrread:
    mov [rbp+RP_HEADER],r9
    xor edx,edx
    mov r8,rax
    call .read
    test eax,eax
    jz .bad
    xor edx,edx
    mov r9,[rbp+RP_HEADER]
    cmp qword [rbp+RP_KIND],2
    jbe .recordhdr
    mov r9d,8
    mov [rbp+RP_HEADER],r9
.recordhdr:
    call .rangeadd
    test eax,eax
    jz .bad
    mov rax,[rbp+RP_BUF]
    cmp qword [rbp+RP_KIND],1
    jne .tiff
    mov rdx,0x4d4c4946494a5546 ; FUJIFILM
    cmp [rax],rdx
    jne .bad
    mov rdx,0x205741522d444343 ; CCD-RAW space
    cmp [rax+8],rdx
    jne .bad
    mov edx,[rax+84]
    bswap edx
    mov r9d,[rax+88]
    bswap r9d
    ; Known RAF table: JPEG at 84/88, CFA info and sensor extents 92..107.
    mov [rbp+RP_CANDOFF],rdx
    mov [rbp+RP_CANDLEN],r9
    mov edx,[rax+92]
    bswap edx
    mov r9d,[rax+96]
    bswap r9d
    test r9d,r9d
    jnz .rafinfo
    test edx,edx
    jnz .bad
    jmp .rafraw
.rafinfo:
    call .rangeadd
    test eax,eax
    jz .bad
.rafraw:
    mov rax,[rbp+RP_BUF]
    mov edx,[rax+100]
    bswap edx
    mov r9d,[rax+104]
    bswap r9d
    test r9d,r9d
    jz .bad
    call .rangeadd
    test eax,eax
    jz .bad
    mov rdx,[rbp+RP_CANDOFF]
    mov r9,[rbp+RP_CANDLEN]
    call .candidate
    test eax,eax
    jz .bad
    jmp .extract
.tiff:
    mov qword [rbp+RP_ORDER],0
    cmp dword [rax],0x002a4949
    je .order
    cmp dword [rax],0x2a004d4d
    jne .bad
    inc qword [rbp+RP_ORDER]
.order:
    cmp qword [rbp+RP_KIND],2
    jne .noncr2
    cmp qword [rbp+RP_ORDER],0
    jne .bad
    cmp dword [rax+8],0x00025243 ; CR 2.0
    jne .bad
    mov edx,[rax+12]
    cmp edx,16
    jb .bad
    cmp rdx,[rbp+RP_SIZE]
    jae .bad
    mov [rbp+RP_RAWIFD],rdx
    jmp .root
.noncr2:
    cmp dword [rax+8],0x00025243 ; reject renamed CR2
    je .bad
.root:
    lea rcx,[rax+4]
    call .u32
    mov edx,eax
    cmp rdx,[rbp+RP_RAWIFD]
    je .bad
    call .queueadd
    test eax,eax
    jz .bad
    ; CR2's explicit raw directory is checked for metadata/sensor extents,
    ; but is never a preview candidate. Header and next chain may both name it.
    mov rdx,[rbp+RP_RAWIFD]
    test rdx,rdx
    jz .ifdloop
    call .queueadd
    test eax,eax
    jz .bad
.ifdloop:
    mov rax,[rbp+RP_QI]
    cmp rax,[rbp+RP_NQ]
    jae .dirs_done
    mov rdx,[rbp+RP_QUEUE+rax*8]
    mov [rbp+RP_CUR],rdx
    mov r8,[rbp+RP_BUF]
    mov r9d,2
    call .read
    test eax,eax
    jz .bad
    mov rcx,[rbp+RP_BUF]
    call .u16
    test eax,eax
    jz .bad
    cmp eax,256
    ja .bad
    mov [rbp+RP_NTAG],rax
    imul r9,rax,12
    add r9,6
    mov [rbp+RP_DIRLEN],r9
    mov rdx,[rbp+RP_CUR]
    call .rangeadd
    test eax,eax
    jz .bad
    mov rdx,[rbp+RP_CUR]
    mov r8,[rbp+RP_BUF]
    mov r9,[rbp+RP_DIRLEN]
    call .read
    test eax,eax
    jz .bad
    mov rcx,[rbp+RP_BUF]
    call .u16
    cmp rax,[rbp+RP_NTAG]
    jne .bad
    mov qword [rbp+RP_FLAGS],0
    mov qword [rbp+RP_COMPR],0
    mov qword [rbp+RP_PHOTO],0
    mov qword [rbp+RP_STRIPOFF],0
    mov qword [rbp+RP_STRIPLEN],0
    mov qword [rbp+RP_JPEGOFF],0
    mov qword [rbp+RP_JPEGLEN],0
    mov qword [rbp+RP_ORIENT],1
    mov qword [rbp+RP_SOTAG],0
    mov qword [rbp+RP_SLTAG],0
    mov qword [rbp+RP_TOTAG],0
    mov qword [rbp+RP_TLTAG],0
    mov qword [rbp+RP_TI],0
.tagloop:
    mov rax,[rbp+RP_TI]
    cmp rax,[rbp+RP_NTAG]
    jae .ifdfields
    imul rax,12
    add rax,[rbp+RP_BUF]
    add rax,2
    mov [rbp+RP_TAG],rax
    mov rcx,rax
    call .u16
    cmp eax,271
    je .make
    cmp eax,330
    je .subifd
    cmp eax,259
    je .compression
    cmp eax,262
    je .photometric
    cmp eax,273
    je .stripoff
    cmp eax,279
    je .striplen
    cmp eax,324
    je .tileoff
    cmp eax,325
    je .tilelen
    cmp eax,513
    je .jpegoff
    cmp eax,514
    je .jpeglen
    cmp eax,274
    je .orientation
    cmp eax,347
    jne .tagnext
    bts qword [rbp+RP_FLAGS],7 ; separate JPEGTables never used
    jc .bad
    jmp .tagnext
.compression:
    bts qword [rbp+RP_FLAGS],0
    jc .bad
    call .scalar
    jc .bad
    mov [rbp+RP_COMPR],rax
    jmp .tagnext
.photometric:
    bts qword [rbp+RP_FLAGS],1
    jc .bad
    call .scalar
    jc .bad
    mov [rbp+RP_PHOTO],rax
    jmp .tagnext
.stripoff:
    bts qword [rbp+RP_FLAGS],2
    jc .bad
    mov rax,[rbp+RP_TAG]
    mov [rbp+RP_SOTAG],rax
    call .scalar
    jc .tagnext ; multi-strip never used as preview
    mov [rbp+RP_STRIPOFF],rax
    jmp .tagnext
.striplen:
    bts qword [rbp+RP_FLAGS],3
    jc .bad
    mov rax,[rbp+RP_TAG]
    mov [rbp+RP_SLTAG],rax
    call .scalar
    jc .tagnext
    mov [rbp+RP_STRIPLEN],rax
    jmp .tagnext
.tileoff:
    bts qword [rbp+RP_FLAGS],9
    jc .bad
    mov rax,[rbp+RP_TAG]
    mov [rbp+RP_TOTAG],rax
    jmp .tagnext
.tilelen:
    bts qword [rbp+RP_FLAGS],10
    jc .bad
    mov rax,[rbp+RP_TAG]
    mov [rbp+RP_TLTAG],rax
    jmp .tagnext
.jpegoff:
    bts qword [rbp+RP_FLAGS],4
    jc .bad
    call .scalar
    jc .bad
    mov [rbp+RP_JPEGOFF],rax
    jmp .tagnext
.jpeglen:
    bts qword [rbp+RP_FLAGS],5
    jc .bad
    call .scalar
    jc .bad
    mov [rbp+RP_JPEGLEN],rax
    jmp .tagnext
.orientation:
    bts qword [rbp+RP_FLAGS],6
    jc .bad
    call .scalar
    jc .bad
    cmp eax,1
    jne .bad ; no rotation claim
    mov [rbp+RP_ORIENT],rax
    jmp .tagnext
.make:
    cmp qword [rbp+RP_QI],0
    jne .tagnext
    cmp qword [rbp+RP_MAKE],0
    jne .bad
    mov rcx,[rbp+RP_TAG]
    add rcx,2
    call .u16
    cmp eax,2
    jne .bad
    mov rcx,[rbp+RP_TAG]
    add rcx,4
    call .u32
    cmp eax,2
    jb .bad
    cmp eax,128
    ja .bad
    mov [rbp+RP_SUBN],rax
    cmp eax,4
    jbe .inline_make
    mov rcx,[rbp+RP_TAG]
    add rcx,8
    call .u32
    mov edx,eax
    mov r9,[rbp+RP_SUBN]
    mov [rbp+RP_CANDOFF],rdx
    call .rangeadd
    test eax,eax
    jz .bad
    mov rdx,[rbp+RP_CANDOFF]
    mov r9,[rbp+RP_SUBN]
    mov r8,[rbp+RP_BUF]
    add r8,4096
    call .read
    test eax,eax
    jz .bad
    mov r8,[rbp+RP_BUF]
    add r8,4096
    jmp .makecheck
.inline_make:
    mov r8,[rbp+RP_TAG]
    add r8,8
.makecheck:
    mov r9,[rbp+RP_SUBN]
    cmp byte [r8+r9-1],0
    jne .bad
    mov rax,[rbp+RP_KIND]
    lea rcx,[Raw82MakeTable]
    mov rcx,[rcx+rax*8]
    xor edx,edx
.makeloop:
    mov al,[rcx+rdx]
    test al,al
    jz .makeend
    cmp rdx,r9
    jae .bad
    mov r10b,[r8+rdx]
    and r10b,0xdf
    cmp al,r10b
    jne .bad
    inc rdx
    jmp .makeloop
.makeend:
    cmp rdx,r9
    jae .bad
    cmp byte [r8+rdx],0
    je .makeok
    cmp byte [r8+rdx],' '
    jne .bad
.makeok:
    mov qword [rbp+RP_MAKE],1
    jmp .tagnext
.subifd:
    mov rax,[rbp+RP_CUR]
    cmp rax,[rbp+RP_RAWIFD]
    je .tagnext
    bts qword [rbp+RP_FLAGS],8
    jc .bad
    mov rcx,[rbp+RP_TAG]
    add rcx,2
    call .u16
    cmp eax,4
    je .subtype
    cmp eax,13
    jne .bad
.subtype:
    mov rcx,[rbp+RP_TAG]
    add rcx,4
    call .u32
    test eax,eax
    jz .bad
    cmp eax,16
    ja .bad
    mov [rbp+RP_SUBN],rax
    mov rcx,[rbp+RP_TAG]
    add rcx,8
    call .u32
    mov edx,eax
    cmp qword [rbp+RP_SUBN],1
    jne .subarray
    call .queueadd
    test eax,eax
    jz .bad
    jmp .tagnext
.subarray:
    mov [rbp+RP_CANDOFF],rdx
    mov r9,[rbp+RP_SUBN]
    shl r9,2
    call .rangeadd
    test eax,eax
    jz .bad
    mov rdx,[rbp+RP_CANDOFF]
    mov r9,[rbp+RP_SUBN]
    shl r9,2
    mov r8,[rbp+RP_BUF]
    add r8,4096
    call .read
    test eax,eax
    jz .bad
    mov qword [rbp+RP_SUBI],0
.subloop:
    mov rax,[rbp+RP_SUBI]
    mov rcx,[rbp+RP_BUF]
    lea rcx,[rcx+rax*4+4096]
    call .u32
    mov edx,eax
    call .queueadd
    test eax,eax
    jz .bad
    inc qword [rbp+RP_SUBI]
    mov rax,[rbp+RP_SUBI]
    cmp rax,[rbp+RP_SUBN]
    jb .subloop
.tagnext:
    inc qword [rbp+RP_TI]
    jmp .tagloop
.ifdfields:
    ; root must be authentic camera TIFF; don't accept arbitrary .tif renamed.
    cmp qword [rbp+RP_QI],0
    jne .after_make
    cmp qword [rbp+RP_MAKE],1
    jne .bad
.after_make:
    mov rax,[rbp+RP_CUR]
    cmp rax,[rbp+RP_RAWIFD]
    je .sensorfields
    mov rax,[rbp+RP_PHOTO]
    cmp eax,32803
    je .sensorfields
    cmp eax,34892
    je .sensorfields
    ; Never decode CFA/linear RAW, JPEGTables, unknown private color layouts.
    test qword [rbp+RP_FLAGS],128
    jnz .nextptr
    mov rax,[rbp+RP_PHOTO]
    test eax,eax
    jz .jpegpair
    cmp eax,2
    je .jpegpair
    cmp eax,6
    jne .nextptr
.jpegpair:
    mov rax,[rbp+RP_FLAGS]
    and eax,48
    test eax,eax
    jz .stripcheck
    cmp eax,48
    jne .bad
    mov rax,[rbp+RP_COMPR]
    test eax,eax
    jz .jpegdecl
    cmp eax,6
    je .jpegdecl
    cmp eax,7
    jne .nextptr
.jpegdecl:
    mov rdx,[rbp+RP_JPEGOFF]
    mov r9,[rbp+RP_JPEGLEN]
    call .candidate
    test eax,eax
    jz .bad
    jmp .nextptr
.stripcheck:
    ; Strip only explicitly compression 6/7 and RGB/YCbCr, single extent.
    mov rax,[rbp+RP_COMPR]
    cmp eax,6
    je .stripcolor
    cmp eax,7
    jne .nextptr
.stripcolor:
    mov rax,[rbp+RP_PHOTO]
    cmp eax,2
    je .stripdecl
    cmp eax,6
    jne .nextptr
.stripdecl:
    mov rdx,[rbp+RP_STRIPOFF]
    mov r9,[rbp+RP_STRIPLEN]
    test rdx,rdx
    jz .nextptr
    test r9,r9
    jz .nextptr
    call .candidate
    test eax,eax
    jz .bad
    jmp .nextptr
.sensorfields:
    ; Reserve explicitly declared RAW strip/tile data ranges without reading
    ; sensor payload. Hard limits 16 each / 48 recorded intervals globally.
    mov rdx,[rbp+RP_SOTAG]
    mov r9,[rbp+RP_SLTAG]
    call .sensorpairs
    test eax,eax
    jz .bad
    mov rdx,[rbp+RP_TOTAG]
    mov r9,[rbp+RP_TLTAG]
    call .sensorpairs
    test eax,eax
    jz .bad
    mov rax,[rbp+RP_CUR]
    cmp rax,[rbp+RP_RAWIFD]
    je .ifdnext
.nextptr:
    mov rax,[rbp+RP_NTAG]
    imul rax,12
    mov rcx,[rbp+RP_BUF]
    lea rcx,[rcx+rax+2]
    call .u32
    test eax,eax
    jz .ifdnext
    mov edx,eax
    call .queueadd
    test eax,eax
    jz .bad
.ifdnext:
    inc qword [rbp+RP_QI]
    jmp .ifdloop
.dirs_done:
    ; All traversed metadata extents must be disjoint from selected JPEG.
    mov rdx,[rbp+RP_BESTOFF]
    mov r9,[rbp+RP_BESTLEN]
    test r9,r9
    jz .bad
    call .rangecheck
    test eax,eax
    jz .bad
.extract:
    mov rdx,[rbp+RP_BESTOFF]
    mov r9,[rbp+RP_BESTLEN]
    call .rangecheck
    test eax,eax
    jz .bad
    ; No candidate may overlap explicit CR2 sensor directory start.
    mov rax,[rbp+RP_RAWIFD]
    test rax,rax
    jz .grow
    cmp rax,[rbp+RP_BESTOFF]
    jb .grow
    mov rdx,[rbp+RP_BESTOFF]
    add rdx,[rbp+RP_BESTLEN]
    cmp rax,rdx
    jb .bad
.grow:
    mov rcx,[rbp+RP_ENTRY]
    mov rdx,[rbp+RP_BESTLEN]
    call FileBufEnsure
    test rax,rax
    jz .bad
    mov [rbp+RP_BUF],rax
    mov r8,rax
    mov rdx,[rbp+RP_BESTOFF]
    mov r9,[rbp+RP_BESTLEN]
    call .read
    test eax,eax
    jz .bad
    call .identity
    test eax,eax
    jz .bad
    call .current
    test eax,eax
    jz .bad
    mov rax,[rbp+RP_BUF]
    mov rdx,[rbp+RP_BESTLEN]
    cmp word [rax],0xd8ff
    jne .bad
    cmp word [rax+rdx-2],0xd9ff
    jne .bad
    mov rcx,rax
    mov r8,[rbp+RP_ENTRY]
    mov r9d,'J'
    lea rax,[DecodeJpegNative]
    mov [rsp+32],rax
    call DecodeViaDecoder
    mov [rbp+RP_BITMAP],rax
    jmp .close
.bad:
    mov rcx,[rbp+RP_ENTRY]
    cmp dword [rcx+348],0
    jne .close
    mov dword [rcx+348],7
.close:
    mov rcx,[rbp+RP_HANDLE]
    cmp rcx,INVALID_HANDLE_VALUE
    je .exit
    call CloseHandle
.exit:
    mov rax,[rbp+RP_BITMAP]
    leave
    ret
; TIFF value readers, caller already proved bounds.
.u16:
    movzx eax,word [rcx]
    cmp qword [rbp+RP_ORDER],0
    je .u16ret
    rol ax,8
.u16ret:
    ret
.u32:
    mov eax,[rcx]
    cmp qword [rbp+RP_ORDER],0
    je .u32ret
    bswap eax
.u32ret:
    ret
.scalar:
    mov rcx,[rbp+RP_TAG]
    add rcx,4
    call .u32
    cmp eax,1
    jne .scalarbad
    mov rcx,[rbp+RP_TAG]
    add rcx,2
    call .u16
    cmp eax,3
    je .scalarshort
    cmp eax,4
    jne .scalarbad
    mov rcx,[rbp+RP_TAG]
    add rcx,8
    call .u32
    clc
    ret
.scalarshort:
    mov rcx,[rbp+RP_TAG]
    add rcx,8
    call .u16
    clc
    ret
.scalarbad:
    stc
    ret
; Queue nonzero unique offsets (cycle/alias refusal).
.queueadd:
    cmp rdx,[rbp+RP_HEADER]
    jb .queuebad
    test edx,1
    jnz .queuebad
    cmp rdx,[rbp+RP_SIZE]
    jae .queuebad
    mov rax,[rbp+RP_NQ]
    cmp rax,16
    jae .queuebad
    xor ecx,ecx
.qloop:
    cmp rcx,rax
    jae .qappend
    cmp rdx,[rbp+RP_QUEUE+rcx*8]
    jne .qnext
    cmp rdx,[rbp+RP_RAWIFD]
    je .rangeok  ; CR2 header and chain refer to same raw directory
    jmp .queuebad
.qnext:
    inc ecx
    jmp .qloop
.qappend:
    mov [rbp+RP_QUEUE+rax*8],rdx
    inc qword [rbp+RP_NQ]
    mov eax,1
    ret
.queuebad:
    xor eax,eax
    ret
; rdx=offset, r9=length: file range plus no overlap with recorded metadata.
.rangecheck:
    test r9,r9
    jz .rangebad
    cmp rdx,[rbp+RP_SIZE]
    ja .rangebad
    mov rax,[rbp+RP_SIZE]
    sub rax,rdx
    cmp r9,rax
    ja .rangebad
    lea r10,[rdx+r9]
    xor ecx,ecx
.rloop:
    cmp rcx,[rbp+RP_NR]
    jae .rangeok
    mov rax,rcx
    shl rax,4
    cmp rdx,[rbp+RP_RANGE+rax+8]
    jae .rnext
    cmp r10,[rbp+RP_RANGE+rax]
    jbe .rnext
    jmp .rangebad
.rnext:
    inc ecx
    jmp .rloop
.rangeok:
    mov eax,1
    ret
.rangebad:
    xor eax,eax
    ret
.rangeadd:
    call .rangecheck
    test eax,eax
    jz .rangebad
    mov rax,[rbp+RP_NR]
    cmp rax,48
    jae .rangebad
    shl rax,4
    mov [rbp+RP_RANGE+rax],rdx
    lea r10,[rdx+r9]
    mov [rbp+RP_RANGE+rax+8],r10
    inc qword [rbp+RP_NR]
    mov eax,1
    ret
.candidate:
    cmp r9,4
    jb .rangebad
    cmp r9,16777216
    ja .rangebad
    cmp rdx,[rbp+RP_HEADER]
    jb .rangebad
    call .rangecheck
    test eax,eax
    jz .rangebad
    ; Deterministic greatest byte extent; never probe arbitrary signatures.
    cmp qword [rbp+RP_BESTLEN],0
    je .bestreplace
    mov rax,[rbp+RP_BESTOFF]
    add rax,[rbp+RP_BESTLEN]
    cmp rdx,rax
    jae .candidate_disjoint
    lea rax,[rdx+r9]
    cmp rax,[rbp+RP_BESTOFF]
    ja .rangebad
.candidate_disjoint:
    cmp r9,[rbp+RP_BESTLEN]
    jbe .rangeadd
    mov [rbp+RP_CANDOFF],rdx
    mov [rbp+RP_CANDLEN],r9
    mov rdx,[rbp+RP_BESTOFF]
    mov r9,[rbp+RP_BESTLEN]
    call .rangeadd
    test eax,eax
    jz .rangebad
    mov rdx,[rbp+RP_CANDOFF]
    mov r9,[rbp+RP_CANDLEN]
.bestreplace:
    mov [rbp+RP_BESTOFF],rdx
    mov [rbp+RP_BESTLEN],r9
    jmp .rangeok
; rdx=offset tag pointer, r9=length tag pointer. Both or neither.
.sensorpairs:
    sub rsp,40
    test rdx,rdx
    jnz .spoff
    test r9,r9
    jz .spok
    jmp .spbad
.spoff:
    test r9,r9
    jz .spbad
    mov [rbp+RP_PAIR_OFF],rdx
    mov [rbp+RP_PAIR_LEN],r9
    mov qword [rbp+RP_PAIRS_N],0
    mov rdx,[rbp+RP_PAIR_OFF]
    mov r8,[rbp+RP_BUF]
    add r8,4096
    call .sensorarray
    test eax,eax
    jz .spbad
    mov [rbp+RP_PAIR_SIZEO],rax
    mov rdx,[rbp+RP_PAIR_LEN]
    mov r8,[rbp+RP_BUF]
    add r8,4352
    call .sensorarray
    test eax,eax
    jz .spbad
    mov [rbp+RP_PAIR_SIZEL],rax
    mov qword [rbp+RP_PAIR_I],0
.sploop:
    mov rax,[rbp+RP_PAIR_I]
    imul rax,[rbp+RP_PAIR_SIZEO]
    mov rcx,[rbp+RP_PAIR_OFF]
    add rcx,rax
    cmp qword [rbp+RP_PAIR_SIZEO],2
    jne .spu32o
    call .u16
    jmp .spoffval
.spu32o:
    call .u32
.spoffval:
    mov [rbp+RP_CANDOFF],rax
    mov rax,[rbp+RP_PAIR_I]
    imul rax,[rbp+RP_PAIR_SIZEL]
    mov rcx,[rbp+RP_PAIR_LEN]
    add rcx,rax
    cmp qword [rbp+RP_PAIR_SIZEL],2
    jne .spu32l
    call .u16
    jmp .splenval
.spu32l:
    call .u32
.splenval:
    mov r9,rax
    mov rdx,[rbp+RP_CANDOFF]
    call .rangeadd
    test eax,eax
    jz .spbad
    inc qword [rbp+RP_PAIR_I]
    mov rax,[rbp+RP_PAIR_I]
    cmp rax,[rbp+RP_PAIRS_N]
    jb .sploop
    jmp .spok
.spok:
    mov eax,1
    add rsp,40
    ret
.spbad:
    xor eax,eax
    add rsp,40
    ret
; rdx=tag pointer, r8=scratch (separate for two arrays); return element size
; and update corresponding pair pointer to inline or scratch buffer.
.sensorarray:
    sub rsp,40
    mov [rbp+RP_PAIR_TAG],rdx
    mov [rbp+RP_PAIR_DST],r8
    lea rcx,[rdx+4]
    call .u32
    test eax,eax
    jz .sabad
    cmp eax,16
    ja .sabad
    cmp qword [rbp+RP_PAIRS_N],0
    je .safirst
    cmp rax,[rbp+RP_PAIRS_N]
    jne .sabad
    jmp .sacount
.safirst:
    mov [rbp+RP_PAIRS_N],rax
.sacount:
    mov rcx,[rbp+RP_PAIR_TAG]
    add rcx,2
    call .u16
    cmp eax,3
    je .sashort
    cmp eax,4
    jne .sabad
    mov eax,4
    jmp .sasize
.sashort:
    mov eax,2
.sasize:
    mov [rbp+RP_CANDLEN],rax
    imul rax,[rbp+RP_PAIRS_N]
    cmp rax,4
    jbe .sainline
    mov r9,rax
    mov [rbp+RP_CANDEND],rax
    mov rcx,[rbp+RP_PAIR_TAG]
    add rcx,8
    call .u32
    mov edx,eax
    mov [rbp+RP_CANDOFF],rdx
    call .rangeadd
    test eax,eax
    jz .sabad
    mov rdx,[rbp+RP_CANDOFF]
    mov r9,[rbp+RP_CANDEND]
    mov r8,[rbp+RP_PAIR_DST]
    call .read
    test eax,eax
    jz .sabad
    mov rax,[rbp+RP_PAIR_DST]
    jmp .saptr
.sainline:
    mov rax,[rbp+RP_PAIR_TAG]
    add rax,8
.saptr:
    mov rdx,[rbp+RP_PAIR_TAG]
    cmp rdx,[rbp+RP_PAIR_OFF]
    jne .salen
    mov [rbp+RP_PAIR_OFF],rax
    jmp .saend
.salen:
    mov [rbp+RP_PAIR_LEN],rax
.saend:
    mov rax,[rbp+RP_CANDLEN]
    add rsp,40
    ret
.sabad:
    xor eax,eax
    add rsp,40
    ret
.current:
    sub rsp,40
    mov rcx,[rbp+RP_ENTRY]
    call ThumbJobCurrent
    test eax,eax
    jz .currentdone
    call GetTickCount64
    cmp rax,[rbp+RP_DEAD]
    setb al
    movzx eax,al
.currentdone:
    add rsp,40
    ret
.identity:
    sub rsp,40
    mov rcx,[rbp+RP_HANDLE]
    lea rdx,[rbp+RP_TMP]
    call GetFileSizeEx
    test eax,eax
    jz .iddone
    mov rax,[rbp+RP_TMP]
    cmp rax,[rbp+RP_SIZE]
    jne .idbad
    mov rcx,[rbp+RP_HANDLE]
    xor edx,edx
    xor r8d,r8d
    lea r9,[rbp+RP_TIME]
    call GetFileTime
    test eax,eax
    jz .iddone
    mov rcx,[rbp+RP_ENTRY]
    mov rax,[rbp+RP_TIME]
    cmp rax,[rcx+24]
    sete al
    movzx eax,al
    jmp .iddone
.idbad:
    xor eax,eax
.iddone:
    add rsp,40
    ret
.read:
    sub rsp,72
    mov [rsp+40],rdx
    mov [rsp+48],r8
    mov [rsp+56],r9
    test r9,r9
    jz .readbad
    cmp rdx,[rbp+RP_SIZE]
    ja .readbad
    mov rax,[rbp+RP_SIZE]
    sub rax,rdx
    cmp r9,rax
    ja .readbad
    call .current
    test eax,eax
    jz .readbad
    mov rcx,[rbp+RP_HANDLE]
    mov rdx,[rsp+40]
    xor r8d,r8d
    xor r9d,r9d
    call SetFilePointerEx
    test eax,eax
    jz .readbad
    mov rcx,[rbp+RP_HANDLE]
    mov rdx,[rsp+48]
    mov r8,[rsp+56]
    lea r9,[rbp+RP_IO]
    mov qword [rbp+RP_IO],0
    mov qword [rsp+32],0
    call ReadFile
    test eax,eax
    jz .readbad
    mov eax,[rbp+RP_IO]
    cmp rax,[rsp+56]
    jne .readbad
    mov eax,1
    jmp .readend
.readbad:
    xor eax,eax
.readend:
    add rsp,72
    ret
Raw82RafExt db 'raf',0,0
Raw82Cr2Ext db 'cr2',0,0
Raw82NikonExt db 'nef',0,'nrw',0,0
Raw82SonyExt db 'arw',0,0
Raw82PentaxExt db 'pef',0,0
Raw82EpsonExt db 'erf',0,0
Raw82SamsungExt db 'srw',0,0
Raw82CanonMake db 'CANON',0
Raw82NikonMake db 'NIKON',0
Raw82SonyMake db 'SONY',0
Raw82PentaxMake db 'PENTAX',0
Raw82EpsonMake db 'EPSON',0
Raw82SamsungMake db 'SAMSUNG',0
align 8
Raw82MakeTable dq 0,0,Raw82CanonMake,Raw82NikonMake,Raw82SonyMake,Raw82PentaxMake,Raw82EpsonMake,Raw82SamsungMake
