; HEIC: a declared JPEG thumbnail (thmb) of one coded hvc1 primary.
; Pure NASM, no HEVC pixel decoder. Strict two-item still-image subset.
; Reuse V81 box helper (uses -8 file pointer); all other state local.
%define HT_BUF -8
%define HT_LEN -16
%define HT_SIZE -24
%define HT_INFO -32
%define HT_TOP -40
%define HT_META0 -48
%define HT_META1 -56
%define HT_MDAT0 -64
%define HT_MDAT1 -72
%define HT_POS -80
%define HT_END -88
%define HT_PITM -96
%define HT_IINF -104
%define HT_IINFEND -112
%define HT_ILOC -120
%define HT_ILOCEND -128
%define HT_IREF -136
%define HT_IREFEND -144
%define HT_IPRP -152
%define HT_IPRPEND -160
%define HT_HDLR -168
%define HT_PID -176
%define HT_TID -184
%define HT_P0 -192
%define HT_P1 -200
%define HT_T0 -208
%define HT_T1 -216
%define HT_PISPE -224
%define HT_TISPE -232
%define HT_HVCC -240
%define HT_HVCCEND -248
%define HT_PW -256
%define HT_PH -264
%define HT_TW -272
%define HT_TH -280
%define HT_COUNT -288
%define HT_COUNT2 -296
%define HT_BRANDS -304
%define HT_IPCO -312
%define HT_IPCOEND -320
%define HT_IPMA -328
%define HT_IPMAEND -336
%define HT_PROPS -416 ; three entries {type,start,end} each 24 bytes
%define HT_TMP -424
%define HT_TMP2 -432
%define HT_C0 -440
%define HT_C1 -448
%define HT_UE -456
%define HT_SPS0 -464
%define HT_SPS1 -472
%define HT_RBSP -480
%define HT_RBEND -488
%define HT_BITS -496
%define HT_BYTE -504
%define HT_ZEROS -512
%define HT_CHROMA -520
%define HT_BDL -528
%define HT_BDC -536
%define HT_PROFILE -544
%define HT_CROPX -552
%define HT_CROPY -560
%define HT_ARRAYTYPE -568
%define HT_NALMASK -576
%define HT_NALS -584
%define HT_NALCNT -592
%define HT_NALEND -600
%define HT_ALLOWSLICES -608
%define HT_TMP3 -616

; Existing V81 primary-JPEG path first. A refusal with status 4
; allows checking HEVC primary + JPEG thmb; corrupt JPEG is not retried.
DecodeHeifStill82:
    push rbp
    mov rbp,rsp
    sub rsp,80
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    call DecodeHeifJpeg81
    cmp eax,4
    jne .done
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call DecodeHeicJpegThumb82
.done:
    leave
    ret

; Clear local fields without modifying nonvolatile registers.
DecodeHeicJpegThumb82:
    push rbp
    mov rbp,rsp
    sub rsp,656
    mov [rbp+HT_BUF],rcx
    mov [rbp+HT_LEN],rdx
    mov [rbp+HT_SIZE],r8
    mov [rbp+HT_INFO],r9
    mov qword [rbp+HT_END],1
    test r9,r9
    jz .bad0
    mov dword [r9+INF_DETAIL],82
    mov dword [r9+INF_SRCW],0
    mov dword [r9+INF_SRCH],0
    test rcx,rcx
    jz .bad
    cmp rdx,20
    jb .bad
    cmp rdx,2147483647
    ja .unsupported
    lea rax,[rbp+HT_TMP3]
.zero:
    mov qword [rax],0
    add rax,8
    lea r8,[rbp+HT_TOP+8]
    cmp rax,r8
    jb .zero
    mov qword [rbp+HT_END],1
    xor ecx,ecx
    call HeifJpegBox81
    test rax,rax
    jz .bad
    cmp r10d,'ftyp'
    jne .unsupported
    mov [rbp+HT_TOP],rdx
    sub rdx,rax
    cmp rdx,12
    jb .bad
    test edx,3
    jnz .bad
    cmp edx,256
    ja .unsupported
    mov ecx,[r8+rax]
    cmp ecx,'heic'
    je .brandh
    cmp ecx,'heix'
    je .brandh
    cmp ecx,'mif1'
    jne .unsupported
    or dword [rbp+HT_BRANDS],1
    jmp .brandloop
.brandh:
    or dword [rbp+HT_BRANDS],2
.brandloop:
    add rax,8
.bnext:
    cmp rax,[rbp+HT_TOP]
    jae .brandsdone
    mov ecx,[r8+rax]
    cmp ecx,'mif1'
    je .bm
    cmp ecx,'heic'
    je .bh
    cmp ecx,'heix'
    je .bh
    cmp ecx,'jpeg'
    je .bn
    cmp ecx,'miaf'
    jne .unsupported
    jmp .bn
.bm:
    or dword [rbp+HT_BRANDS],1
    jmp .bn
.bh:
    or dword [rbp+HT_BRANDS],2
.bn:
    add rax,4
    jmp .bnext
.brandsdone:
    cmp dword [rbp+HT_BRANDS],3
    jne .unsupported
.top:
    mov rcx,[rbp+HT_TOP]
    mov rdx,[rbp+HT_LEN]
    cmp rcx,rdx
    je .topdone
    inc qword [rbp+HT_COUNT]
    cmp qword [rbp+HT_COUNT],64
    ja .unsupported
    call HeifJpegBox81
    test rax,rax
    jz .bad
    mov [rbp+HT_TOP],rdx
    cmp r10d,'meta'
    je .meta
    cmp r10d,'mdat'
    je .mdat
    cmp r10d,'free'
    je .top
    cmp r10d,'skip'
    je .top
    jmp .unsupported
.meta:
    cmp qword [rbp+HT_META0],0
    jne .bad
    mov rcx,rdx
    sub rcx,rax
    cmp rcx,4
    jb .bad
    cmp dword [r8+rax],0
    jne .unsupported
    add rax,4
    mov [rbp+HT_META0],rax
    mov [rbp+HT_META1],rdx
    jmp .top
.mdat:
    cmp qword [rbp+HT_MDAT0],0
    jne .unsupported
    mov [rbp+HT_MDAT0],rax
    mov [rbp+HT_MDAT1],rdx
    jmp .top
.topdone:
    mov qword [rbp+HT_END],2
    cmp qword [rbp+HT_META0],0
    je .bad
    cmp qword [rbp+HT_MDAT0],0
    je .bad
    mov rax,[rbp+HT_META0]
    mov [rbp+HT_POS],rax
    mov qword [rbp+HT_COUNT],0
.children:
    mov rcx,[rbp+HT_POS]
    mov rdx,[rbp+HT_META1]
    cmp rcx,rdx
    je .parse
    inc qword [rbp+HT_COUNT]
    cmp qword [rbp+HT_COUNT],16
    ja .unsupported
    call HeifJpegBox81
    test rax,rax
    jz .bad
    mov [rbp+HT_POS],rdx
    mov r9,rdx
    sub r9,rax
    cmp r10d,'hdlr'
    je .hdlr
    cmp r10d,'pitm'
    je .pitm
    cmp r10d,'iinf'
    je .iinf
    cmp r10d,'iloc'
    je .iloc
    cmp r10d,'iref'
    je .iref
    cmp r10d,'iprp'
    je .iprp
    jmp .unsupported
.hdlr:
    cmp qword [rbp+HT_HDLR],0
    jne .bad
    cmp r9,25
    jb .bad
    cmp qword [r8+rax],0
    jne .unsupported
    cmp dword [r8+rax+8],'pict'
    jne .unsupported
    mov qword [rbp+HT_HDLR],1
    jmp .children
.pitm:
    cmp qword [rbp+HT_PITM],0
    jne .bad
    cmp r9,6
    jne .unsupported
    cmp dword [r8+rax],0
    jne .unsupported
    movzx ecx,word [r8+rax+4]
    rol cx,8
    test ecx,ecx
    jz .bad
    mov [rbp+HT_PITM],rcx
    jmp .children
.iinf:
    cmp qword [rbp+HT_IINF],0
    jne .bad
    mov [rbp+HT_IINF],rax
    mov [rbp+HT_IINFEND],rdx
    jmp .children
.iloc:
    cmp qword [rbp+HT_ILOC],0
    jne .bad
    mov [rbp+HT_ILOC],rax
    mov [rbp+HT_ILOCEND],rdx
    jmp .children
.iref:
    cmp qword [rbp+HT_IREF],0
    jne .bad
    mov [rbp+HT_IREF],rax
    mov [rbp+HT_IREFEND],rdx
    jmp .children
.iprp:
    cmp qword [rbp+HT_IPRP],0
    jne .bad
    mov [rbp+HT_IPRP],rax
    mov [rbp+HT_IPRPEND],rdx
    jmp .children

.parse:
    mov qword [rbp+HT_END],3
    cmp qword [rbp+HT_HDLR],1
    jne .bad
    cmp qword [rbp+HT_PITM],0
    je .bad
    mov rax,[rbp+HT_IINF]
    cmp rax,0
    je .bad
    mov rdx,[rbp+HT_IINFEND]
    sub rdx,rax
    cmp rdx,6
    jb .bad
    mov r8,[rbp+HT_BUF]
    cmp dword [r8+rax],0
    jne .unsupported
    cmp word [r8+rax+4],0x0200
    jne .unsupported
    add rax,6
    mov [rbp+HT_POS],rax
    mov qword [rbp+HT_COUNT],0
.entries:
    mov rcx,[rbp+HT_POS]
    mov rdx,[rbp+HT_IINFEND]
    call HeifJpegBox81
    test rax,rax
    jz .bad
    cmp r10d,'infe'
    jne .unsupported
    mov [rbp+HT_POS],rdx
    mov r9,rdx
    sub r9,rax
    cmp r9,13
    jb .bad
    cmp r9,512
    ja .unsupported
    cmp dword [r8+rax],2
    jne .unsupported
    cmp word [r8+rax+6],0
    jne .unsupported
    cmp byte [r8+rdx-1],0
    jne .bad
    movzx ecx,word [r8+rax+4]
    rol cx,8
    test ecx,ecx
    jz .bad
    cmp dword [r8+rax+8],'hvc1'
    je .primary
    cmp dword [r8+rax+8],'jpeg'
    jne .unsupported
    cmp qword [rbp+HT_TID],0
    jne .bad
    mov [rbp+HT_TID],rcx
    jmp .inext
.primary:
    cmp qword [rbp+HT_PID],0
    jne .bad
    mov [rbp+HT_PID],rcx
.inext:
    inc qword [rbp+HT_COUNT]
    cmp qword [rbp+HT_COUNT],2
    jb .entries
    cmp rdx,[rbp+HT_IINFEND]
    jne .bad
    mov rax,[rbp+HT_PID]
    cmp rax,[rbp+HT_PITM]
    jne .bad
    mov rax,[rbp+HT_TID]
    test rax,rax
    jz .bad
    cmp rax,[rbp+HT_PID]
    je .bad
    ; Single thumbnail relation from coded JPEG item to primary.
    mov rax,[rbp+HT_IREF]
    test rax,rax
    jz .unsupported
    mov rdx,[rbp+HT_IREFEND]
    sub rdx,rax
    cmp rdx,18
    jne .unsupported
    cmp dword [r8+rax],0
    jne .unsupported
    cmp dword [r8+rax+4],0x0e000000
    jne .bad
    cmp dword [r8+rax+8],'thmb'
    jne .unsupported
    movzx ecx,word [r8+rax+12]
    rol cx,8
    cmp rcx,[rbp+HT_TID]
    jne .bad
    cmp word [r8+rax+14],0x0100
    jne .unsupported
    movzx ecx,word [r8+rax+16]
    rol cx,8
    cmp rcx,[rbp+HT_PID]
    jne .bad
    ; Two exact extents, size32, zero base and external data references.
    mov rax,[rbp+HT_ILOC]
    test rax,rax
    jz .bad
    mov rdx,[rbp+HT_ILOCEND]
    sub rdx,rax
    cmp rdx,36
    jne .unsupported
    cmp dword [r8+rax],0
    jne .unsupported
    cmp word [r8+rax+4],0x0044
    jne .unsupported
    cmp word [r8+rax+6],0x0200
    jne .unsupported
    add rax,8
    mov qword [rbp+HT_COUNT],0
.extents:
    movzx ecx,word [r8+rax]
    rol cx,8
    cmp word [r8+rax+2],0
    jne .unsupported
    cmp word [r8+rax+4],0x0100
    jne .unsupported
    mov r9d,[r8+rax+6]
    bswap r9d
    mov edx,[r8+rax+10]
    bswap edx
    cmp edx,4
    jb .bad
    add rdx,r9
    cmp r9,[rbp+HT_MDAT0]
    jb .bad
    cmp rdx,[rbp+HT_MDAT1]
    ja .bad
    cmp rcx,[rbp+HT_PID]
    je .pext
    cmp rcx,[rbp+HT_TID]
    jne .bad
    cmp qword [rbp+HT_T0],0
    jne .bad
    mov [rbp+HT_T0],r9
    mov [rbp+HT_T1],rdx
    jmp .enext
.pext:
    cmp qword [rbp+HT_P0],0
    jne .bad
    mov [rbp+HT_P0],r9
    mov [rbp+HT_P1],rdx
.enext:
    add rax,14
    inc qword [rbp+HT_COUNT]
    cmp qword [rbp+HT_COUNT],2
    jb .extents
    ; Extents must not overlap.
    mov rax,[rbp+HT_P1]
    cmp rax,[rbp+HT_T0]
    jbe .props
    mov rax,[rbp+HT_T1]
    cmp rax,[rbp+HT_P0]
    ja .bad
.props:
    mov qword [rbp+HT_END],4
    mov rax,[rbp+HT_IPRP]
    test rax,rax
    jz .bad
    mov [rbp+HT_POS],rax
.proploop:
    mov rcx,[rbp+HT_POS]
    mov rdx,[rbp+HT_IPRPEND]
    cmp rcx,rdx
    je .propitems
    call HeifJpegBox81
    test rax,rax
    jz .bad
    mov [rbp+HT_POS],rdx
    cmp r10d,'ipco'
    je .ipco
    cmp r10d,'ipma'
    jne .unsupported
    cmp qword [rbp+HT_IPMA],0
    jne .bad
    mov [rbp+HT_IPMA],rax
    mov [rbp+HT_IPMAEND],rdx
    jmp .proploop
.ipco:
    cmp qword [rbp+HT_IPCO],0
    jne .bad
    mov [rbp+HT_IPCO],rax
    mov [rbp+HT_IPCOEND],rdx
    jmp .proploop
.propitems:
    mov qword [rbp+HT_END],5
    mov rax,[rbp+HT_IPCO]
    test rax,rax
    jz .bad
    mov [rbp+HT_POS],rax
    mov qword [rbp+HT_COUNT],0
.pitem:
    mov rcx,[rbp+HT_POS]
    mov rdx,[rbp+HT_IPCOEND]
    call HeifJpegBox81
    test rax,rax
    jz .bad
    mov [rbp+HT_POS],rdx
    cmp r10d,'ispe'
    je .ispe
    cmp r10d,'hvcC'
    jne .unsupported
    mov r9,rdx
    sub r9,rax
    cmp r9,23
    jb .bad
    cmp r9,65536
    ja .unsupported
    jmp .pstore
.ispe:
    mov r9,rdx
    sub r9,rax
    cmp r9,12
    jne .bad
    cmp dword [r8+rax],0
    jne .unsupported
.pstore:
    mov rcx,[rbp+HT_COUNT]
    imul rcx,24
    lea r9,[rbp+HT_PROPS]
    mov [r9+rcx],r10
    mov [r9+rcx+8],rax
    mov [r9+rcx+16],rdx
    inc qword [rbp+HT_COUNT]
    cmp qword [rbp+HT_COUNT],3
    jb .pitem
    cmp rdx,[rbp+HT_IPCOEND]
    jne .unsupported
    ; ipma version0, one association table with two entries. Order arbitrary.
    mov rax,[rbp+HT_IPMA]
    test rax,rax
    jz .bad
    mov rdx,[rbp+HT_IPMAEND]
    sub rdx,rax
    cmp rdx,17
    jne .unsupported
    cmp dword [r8+rax],0
    jne .unsupported
    cmp dword [r8+rax+4],0x02000000
    jne .unsupported
    add rax,8
    mov [rbp+HT_POS],rax
    mov qword [rbp+HT_COUNT],0
.assoc:
    mov qword [rbp+HT_END],6
    mov rax,[rbp+HT_POS]
    mov rdx,[rbp+HT_IPMAEND]
    sub rdx,rax
    cmp rdx,4
    jb .bad
    movzx ecx,word [r8+rax]
    rol cx,8
    movzx edx,byte [r8+rax+2]
    mov [rbp+HT_TMP],rcx
    cmp rcx,[rbp+HT_PID]
    je .pa
    cmp rcx,[rbp+HT_TID]
    jne .bad
    cmp edx,1
    jne .unsupported
    jmp .al
.pa:
    cmp edx,2
    jne .unsupported
.al:
    add rax,3
    add rdx,rax
    cmp rdx,[rbp+HT_IPMAEND]
    ja .bad
    mov [rbp+HT_POS],rdx
    mov qword [rbp+HT_COUNT2],0
.aitem:
    cmp rax,[rbp+HT_POS]
    jae .anext
    movzx ecx,byte [r8+rax]
    inc rax
    and ecx,127
    dec ecx
    cmp ecx,2
    ja .bad
    imul ecx,24
    lea r9,[rbp+HT_PROPS]
    cmp dword [r9+rcx],'hvcC'
    je .aconf
    ; ispe goes to respective item, no duplicate/same property.
    cmp qword [rbp+HT_TMP],0
    je .bad
    mov rdx,[rbp+HT_TMP]
    cmp rdx,[rbp+HT_PID]
    je .apispe
    cmp qword [rbp+HT_TISPE],0
    jne .bad
    mov rdx,[r9+rcx+8]
    mov [rbp+HT_TISPE],rdx
    jmp .aitem
.apispe:
    cmp qword [rbp+HT_PISPE],0
    jne .bad
    mov rdx,[r9+rcx+8]
    mov [rbp+HT_PISPE],rdx
    jmp .aitem
.aconf:
    mov rdx,[rbp+HT_TMP]
    cmp rdx,[rbp+HT_PID]
    jne .bad
    cmp qword [rbp+HT_HVCC],0
    jne .bad
    mov rdx,[r9+rcx+8]
    mov [rbp+HT_HVCC],rdx
    mov rdx,[r9+rcx+16]
    mov [rbp+HT_HVCCEND],rdx
    jmp .aitem
.anext:
    inc qword [rbp+HT_COUNT]
    cmp qword [rbp+HT_COUNT],2
    jb .assoc
    mov rax,[rbp+HT_POS]
    cmp rax,[rbp+HT_IPMAEND]
    jne .bad
    mov rax,[rbp+HT_PISPE]
    test rax,rax
    jz .bad
    mov rcx,[rbp+HT_TISPE]
    test rcx,rcx
    jz .bad
    cmp rax,rcx
    je .unsupported
    cmp qword [rbp+HT_HVCC],0
    je .bad
    mov edx,[r8+rax+4]
    bswap edx
    mov [rbp+HT_PW],rdx
    mov edx,[r8+rax+8]
    bswap edx
    mov [rbp+HT_PH],rdx
    mov edx,[r8+rcx+4]
    bswap edx
    mov [rbp+HT_TW],rdx
    mov edx,[r8+rcx+8]
    bswap edx
    mov [rbp+HT_TH],rdx
    ; Size, aspect and orientation: no rotations/crops accepted.
    mov rax,[rbp+HT_PW]
    test rax,rax
    jz .bad
    cmp rax,65535
    ja .unsupported
    mov rcx,[rbp+HT_PH]
    test rcx,rcx
    jz .bad
    cmp rcx,65535
    ja .unsupported
    mov rdx,[rbp+HT_TW]
    test rdx,rdx
    jz .bad
    cmp rdx,rax
    ja .unsupported
    mov r9,[rbp+HT_TH]
    test r9,r9
    jz .bad
    cmp r9,rcx
    ja .unsupported
    imul rax,r9
    imul rcx,rdx
    cmp rax,rcx
    jne .unsupported
    mov qword [rbp+HT_END],7
    call HeicValidateHvcc82
    test eax,eax
    jz .unsupported
    mov qword [rbp+HT_END],8
    call HeicValidateSps82
    test eax,eax
    jz .unsupported
    mov qword [rbp+HT_END],9
    call HeicValidateSample82
    test eax,eax
    jz .unsupported
    ; Only declared JPEG thumbnail is decoded, never HEVC primary.
    ; Reject JPEG-internal EXIF/ICC and complex metadata as well as
    ; container orientation properties. Baseline single scan only.
    mov qword [rbp+HT_END],10
    call HeicValidateJpegFrame82
    test eax,eax
    jz .unsupported
    mov rcx,[rbp+HT_T0]
    mov rdx,[rbp+HT_T1]
    sub rdx,rcx
    add rcx,[rbp+HT_BUF]
    cmp word [rcx],0xd8ff
    jne .bad
    cmp word [rcx+rdx-2],0xd9ff
    jne .bad
    mov r9,[rbp+HT_INFO]
    cmp qword [r9+INF_WORKSIZE],JPG_PLANES
    jb .fixedshort
    cmp qword [r9+INF_WORKPTR],0
    je .bad
    mov r8,[rbp+HT_SIZE]
    call DecodeJpegNative
    test eax,eax
    jz .exit
    cmp eax,4
    jae .exit
    mov rcx,[rbp+HT_INFO]
    mov edx,[rcx+INF_SRCW]
    cmp edx,[rbp+HT_TW]
    jne .bad
    mov edx,[rcx+INF_SRCH]
    cmp edx,[rbp+HT_TH]
    jne .bad
    ; Return primary dimensions for file info, actual raster size unchanged.
    mov edx,[rbp+HT_PW]
    mov [rcx+INF_SRCW],edx
    mov edx,[rbp+HT_PH]
    mov [rcx+INF_SRCH],edx
    cmp eax,1
    jne .exit
    mov dword [rcx+INF_DETAIL],82
    jmp .exit
.fixedshort:
    mov eax,[rbp+HT_PW]
    mov [r9+INF_SRCW],eax
    mov eax,[rbp+HT_PH]
    mov [r9+INF_SRCH],eax
    mov qword [r9+INF_WORKNEED],JPG_PLANES
    mov byte [r9+INF_DETAIL],17
    mov eax,3
    jmp .exit
.unsupported:
    mov rcx,[rbp+HT_INFO]
    mov eax,[rbp+HT_END]
    shl eax,8
    or eax,82
    mov [rcx+INF_DETAIL],eax
    mov eax,4
    jmp .exit
.bad:
    mov rcx,[rbp+HT_INFO]
    mov eax,[rbp+HT_END]
    shl eax,8
    or eax,82
    mov [rcx+INF_DETAIL],eax
.bad0:
    xor eax,eax
.exit:
    leave
    ret

; Validate HEVCDecoderConfigurationRecord and all length-delimited
; parameter-set arrays. No unsupported length size/layer.
HeicValidateHvcc82:
    mov r8,[rbp+HT_BUF]
    mov rax,[rbp+HT_HVCC]
    cmp byte [r8+rax],1
    jne .bad
    movzx ecx,byte [r8+rax+1]
    and ecx,31
    mov [rbp+HT_PROFILE],rcx
    movzx ecx,byte [r8+rax+13]
    and ecx,0xf0
    cmp ecx,0xf0
    jne .bad
    movzx ecx,byte [r8+rax+15]
    and ecx,0xfc
    cmp ecx,0xfc
    jne .bad
    movzx ecx,byte [r8+rax+16]
    mov edx,ecx
    and edx,0xfc
    cmp edx,0xfc
    jne .bad
    and ecx,3
    mov [rbp+HT_CHROMA],rcx
    movzx ecx,byte [r8+rax+17]
    mov edx,ecx
    and edx,0xf8
    cmp edx,0xf8
    jne .bad
    and ecx,7
    cmp ecx,4
    ja .bad
    mov [rbp+HT_BDL],rcx
    movzx ecx,byte [r8+rax+18]
    mov edx,ecx
    and edx,0xf8
    cmp edx,0xf8
    jne .bad
    and ecx,7
    cmp ecx,4
    ja .bad
    mov [rbp+HT_BDC],rcx
    movzx ecx,byte [r8+rax+21]
    and ecx,3
    cmp ecx,3
    jne .bad
    movzx ecx,byte [r8+rax+22]
    test ecx,ecx
    jz .bad
    cmp ecx,8
    ja .bad
    mov [rbp+HT_COUNT],rcx
    add rax,23
    mov qword [rbp+HT_NALMASK],0
.array:
    lea rdx,[rax+3]
    cmp rdx,[rbp+HT_HVCCEND]
    ja .bad
    movzx ecx,byte [r8+rax]
    test ecx,0x40
    jnz .bad
    and ecx,63
    cmp ecx,32
    jb .bad
    cmp ecx,34
    jbe .atype
    cmp ecx,39
    je .atype
    cmp ecx,40
    jne .bad
.atype:
    mov [rbp+HT_ARRAYTYPE],rcx
    bts qword [rbp+HT_NALMASK],rcx
    jc .bad
    movzx edx,word [r8+rax+1]
    rol dx,8
    test edx,edx
    jz .bad
    cmp edx,64
    ja .bad
    cmp ecx,34
    ja .anum
    cmp edx,1
    jne .bad
.anum:
    mov [rbp+HT_NALS],rdx
    add rax,3
.nal:
    lea rdx,[rax+2]
    cmp rdx,[rbp+HT_HVCCEND]
    ja .bad
    movzx ecx,word [r8+rax]
    rol cx,8
    cmp ecx,3
    jb .bad
    add rax,2
    lea rdx,[rax+rcx]
    cmp rdx,[rbp+HT_HVCCEND]
    ja .bad
    movzx ecx,byte [r8+rax]
    test ecx,0x81
    jnz .bad
    shr ecx,1
    cmp rcx,[rbp+HT_ARRAYTYPE]
    jne .bad
    movzx ecx,byte [r8+rax+1]
    test ecx,0xf8
    jnz .bad
    and ecx,7
    jz .bad
    cmp qword [rbp+HT_ARRAYTYPE],33
    jne .nnext
    lea rcx,[rax+2]
    mov [rbp+HT_SPS0],rcx
    mov [rbp+HT_SPS1],rdx
.nnext:
    mov rax,rdx
    dec qword [rbp+HT_NALS]
    jnz .nal
    dec qword [rbp+HT_COUNT]
    jnz .array
    cmp rax,[rbp+HT_HVCCEND]
    jne .bad
    mov rax,[rbp+HT_NALMASK]
    shr rax,32
    and eax,7
    cmp eax,7
    jne .bad
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

; RBSP reader, byte-range bounded. Skip the emulation-prevention octet
; only in valid 00 00 03 xx where xx<=3. Bit getter -1 on invalid/EOF.
HeicBit82:
    cmp qword [rbp+HT_BITS],0
    jne .bit
    mov r8,[rbp+HT_BUF]
    mov rax,[rbp+HT_RBSP]
    cmp rax,[rbp+HT_RBEND]
    jae .bad
    movzx ecx,byte [r8+rax]
    inc rax
    cmp qword [rbp+HT_ZEROS],2
    jb .byte
    cmp ecx,3
    jne .noep
    cmp rax,[rbp+HT_RBEND]
    jae .bad
    movzx ecx,byte [r8+rax]
    cmp ecx,3
    ja .bad
    inc rax
    mov qword [rbp+HT_ZEROS],0
    jmp .byte
.noep:
    cmp ecx,2
    jbe .bad
.byte:
    mov [rbp+HT_RBSP],rax
    test ecx,ecx
    jnz .nz
    inc qword [rbp+HT_ZEROS]
    jmp .store
.nz:
    mov qword [rbp+HT_ZEROS],0
.store:
    mov [rbp+HT_BYTE],rcx
    mov qword [rbp+HT_BITS],8
.bit:
    dec qword [rbp+HT_BITS]
    mov ecx,[rbp+HT_BITS]
    mov eax,[rbp+HT_BYTE]
    shr eax,cl
    and eax,1
    ret
.bad:
    mov eax,-1
    ret

; Read ecx bits, up to 32. Helper state distinct from caller loops.
HeicBits82:
    mov [rbp+HT_C0],rcx
    mov qword [rbp+HT_C1],0
.loop:
    cmp qword [rbp+HT_C0],0
    je .done
    sub rsp,40
    call HeicBit82
    add rsp,40
    test eax,eax
    js .bad
    shl qword [rbp+HT_C1],1
    or [rbp+HT_C1],rax
    dec qword [rbp+HT_C0]
    jmp .loop
.done:
    mov eax,[rbp+HT_C1]
    ret
.bad:
    mov eax,-1
    ret
; Bounded unsigned Exp Golomb. Refuse values >=2^31.
HeicUe82:
    mov qword [rbp+HT_UE],0
.leading:
    sub rsp,40
    call HeicBit82
    add rsp,40
    test eax,eax
    js .bad
    jnz .suffix
    inc qword [rbp+HT_UE]
    cmp qword [rbp+HT_UE],30
    ja .bad
    jmp .leading
.suffix:
    mov ecx,[rbp+HT_UE]
    sub rsp,40
    call HeicBits82
    add rsp,40
    test eax,eax
    js .bad
    mov ecx,[rbp+HT_UE]
    mov edx,1
    shl edx,cl
    dec edx
    add eax,edx
    ret
.bad:
    mov eax,-1
    ret

; HEVC SPS header through bit_depth_*_minus8, ITU-T H.265 7.3.2.2:
; one temporal layer, dimensions and conformance window, chroma and
; bit depth must agree with hvcC and primary ispe. Not full SPS parse.
HeicValidateSps82:
    mov rax,[rbp+HT_SPS0]
    mov [rbp+HT_RBSP],rax
    mov rax,[rbp+HT_SPS1]
    mov [rbp+HT_RBEND],rax
    mov qword [rbp+HT_BITS],0
    mov qword [rbp+HT_ZEROS],0
    sub rsp,40
    mov ecx,8
    call HeicBits82
    test eax,eax
    js .bad
    test eax,14
    jnz .bad
    ; Profile-tier-level general profile byte, then 88 bits.
    mov ecx,8
    call HeicBits82
    test eax,eax
    js .bad
    and eax,31
    cmp eax,[rbp+HT_PROFILE]
    jne .bad
    ; Read remaining fields bytewise to distinguish all-ones values/EOF.
    mov qword [rbp+HT_TMP2],11
.skipptl:
    mov ecx,8
    call HeicBits82
    test eax,eax
    js .bad
    dec qword [rbp+HT_TMP2]
    jnz .skipptl
    call HeicUe82
    cmp eax,15
    ja .bad
    call HeicUe82
    cmp eax,[rbp+HT_CHROMA]
    jne .bad
    cmp eax,3
    jne .width
    call HeicBit82
    test eax,eax
    jnz .bad
.width:
    call HeicUe82
    test eax,eax
    jle .bad
    cmp eax,65535
    ja .bad
    mov [rbp+HT_TMP],rax
    call HeicUe82
    test eax,eax
    jle .bad
    cmp eax,65535
    ja .bad
    mov [rbp+HT_TMP2],rax
    call HeicBit82
    test eax,eax
    js .bad
    jz .cropped
    call HeicUe82
    cmp eax,32767
    ja .bad
    mov [rbp+HT_CROPX],rax
    call HeicUe82
    cmp eax,32767
    ja .bad
    add [rbp+HT_CROPX],rax
    call HeicUe82
    cmp eax,32767
    ja .bad
    mov [rbp+HT_CROPY],rax
    call HeicUe82
    cmp eax,32767
    ja .bad
    add [rbp+HT_CROPY],rax
    cmp qword [rbp+HT_CHROMA],1
    jne .crop422
    shl qword [rbp+HT_CROPY],1
.crop422:
    cmp qword [rbp+HT_CHROMA],0
    je .crop
    cmp qword [rbp+HT_CHROMA],3
    je .crop
    shl qword [rbp+HT_CROPX],1
.crop:
    mov rax,[rbp+HT_CROPX]
    cmp rax,[rbp+HT_TMP]
    jae .bad
    sub [rbp+HT_TMP],rax
    mov rax,[rbp+HT_CROPY]
    cmp rax,[rbp+HT_TMP2]
    jae .bad
    sub [rbp+HT_TMP2],rax
.cropped:
    mov rax,[rbp+HT_TMP]
    cmp rax,[rbp+HT_PW]
    jne .bad
    mov rax,[rbp+HT_TMP2]
    cmp rax,[rbp+HT_PH]
    jne .bad
    call HeicUe82
    cmp eax,[rbp+HT_BDL]
    jne .bad
    call HeicUe82
    cmp eax,[rbp+HT_BDC]
    jne .bad
    mov eax,1
    add rsp,40
    ret
.bad:
    xor eax,eax
    add rsp,40
    ret

; The primary is an intra/random-access coded HEVC item. Check every
; declared NAL extent and header (layer zero), requiring IRAP VCL.
HeicValidateSample82:
    mov r8,[rbp+HT_BUF]
    mov rax,[rbp+HT_P0]
    mov qword [rbp+HT_NALCNT],0
    mov qword [rbp+HT_ALLOWSLICES],0
    mov qword [rbp+HT_C0],0
.loop:
    cmp rax,[rbp+HT_P1]
    je .done
    inc qword [rbp+HT_NALCNT]
    cmp qword [rbp+HT_NALCNT],4096
    ja .bad
    lea rcx,[rax+4]
    cmp rcx,[rbp+HT_P1]
    ja .bad
    mov edx,[r8+rax]
    bswap edx
    cmp edx,3
    jb .bad
    lea rax,[rcx+rdx]
    cmp rax,[rbp+HT_P1]
    ja .bad
    mov [rbp+HT_TMP3],rcx
    movzx edx,byte [r8+rcx]
    test edx,0x81
    jnz .bad
    test byte [r8+rcx+1],0xf8
    jnz .bad
    movzx ecx,byte [r8+rcx+1]
    cmp ecx,1
    jne .bad
    shr edx,1
    cmp edx,16
    jb .bad
    cmp edx,21
    jbe .vcl
    cmp edx,35
    je .loop
    cmp edx,38
    je .loop
    cmp edx,39
    je .loop
    cmp edx,40
    je .loop
    jmp .bad
.vcl:
    ; HEIF still image must have one first slice, then only its
    ; additional slices. The first RBSP bit is before any EP byte.
    mov rcx,[rbp+HT_TMP3]
    test byte [r8+rcx+2],128
    jz .later
    inc qword [rbp+HT_C0]
    cmp qword [rbp+HT_C0],1
    jne .bad
    jmp .vnext
.later:
    cmp qword [rbp+HT_C0],1
    jne .bad
.vnext:
    inc qword [rbp+HT_ALLOWSLICES]
    jmp .loop
.done:
    xor eax,eax
    cmp qword [rbp+HT_C0],1
    sete al
    ret
.bad:
    xor eax,eax
    ret

; Strict baseline JPEG thumbnail framing (not an entropy decoder).
; APP1/Exif/XMP, APP2/ICC, other metadata except JFIF APP0 and
; Adobe APP14 are not interpreted and refused. One SOF0/SOS only.
; Scan markers within the declared JPEG extent; exact terminal EOI.
HeicValidateJpegFrame82:
    mov r8,[rbp+HT_BUF]
    mov rax,[rbp+HT_T0]
    mov r9,[rbp+HT_T1]
    sub r9,rax
    cmp r9,4
    jb .bad
    cmp r9,16777216
    ja .bad
    mov r9,[rbp+HT_T1]
    cmp word [r8+rax],0xd8ff
    jne .bad
    add rax,2
    xor r11d,r11d
.mark:
    cmp rax,r9
    jae .bad
    cmp byte [r8+rax],255
    jne .bad
.fill:
    inc rax
    cmp rax,r9
    jae .bad
    movzx ecx,byte [r8+rax]
    cmp ecx,255
    je .fill
    inc rax
    lea rdx,[rax+2]
    cmp rdx,r9
    ja .bad
    movzx edx,word [r8+rax]
    rol dx,8
    cmp edx,2
    jb .bad
    add rdx,rax
    cmp rdx,r9
    ja .bad
    cmp ecx,0xc0
    jne .nsof
    test r11d,r11d
    jnz .bad
    mov r11d,1
    jmp .next
.nsof:
    cmp ecx,0xda
    je .sos
    cmp ecx,0xdb
    je .next
    cmp ecx,0xc4
    je .next
    cmp ecx,0xdd
    je .next
    cmp ecx,0xe0
    je .jfif
    cmp ecx,0xee
    jne .bad
    mov rcx,rdx
    sub rcx,rax
    cmp rcx,14
    jb .bad
    cmp dword [r8+rax+2],'Adob'
    jne .bad
    cmp byte [r8+rax+6],'e'
    jne .bad
    jmp .next
.jfif:
    mov rcx,rdx
    sub rcx,rax
    cmp rcx,16
    jb .bad
    cmp dword [r8+rax+2],'JFIF'
    jne .bad
    cmp byte [r8+rax+6],0
    jne .bad
.next:
    mov rax,rdx
    jmp .mark
.sos:
    cmp r11d,1
    jne .bad
    mov rax,rdx
.ent:
    cmp rax,r9
    jae .bad
    cmp byte [r8+rax],255
    jne .enext
.efill:
    inc rax
    cmp rax,r9
    jae .bad
    movzx ecx,byte [r8+rax]
    cmp ecx,255
    je .efill
    test ecx,ecx
    jz .enext
    cmp ecx,0xd0
    jb .bad
    cmp ecx,0xd7
    jbe .enext
    cmp ecx,0xd9
    jne .bad
    inc rax
    cmp rax,r9
    jne .bad
    mov eax,1
    ret
.enext:
    inc rax
    jmp .ent
.bad:
    xor eax,eax
    ret
