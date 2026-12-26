; Specialized layout entered only from TiffDecodeAt76 after bounded IFD
; scalar parsing. Uses its rbp frame; leave/ret returns to original caller.
; Strict unsigned 8/16 grayscale, RGB, optional unassociated alpha.
; Tiles (contig/separate) or planar-2 strips, compression 1/5/8/32946/32773,
; horizontal predictor 1/2. Legacy path not changed.
section .text
%macro T78VAL 2
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-%1]
    mov r9,%2
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    cmp rax,-1
    je TiffLayout78.fail
%endmacro
%macro T78COUNT 2
    mov rcx,[rbp-%1]
    test rcx,rcx
    jz TiffLayout78.fail
    add rcx,4
    mov rdx,[rbp-32]
    call TiffRd32
    cmp rax,%2
    jne TiffLayout78.fail
%endmacro
%macro T78TYPE 2
    mov rcx,[rbp-%1]
    test rcx,rcx
    jz TiffLayout78.fail
    add rcx,2
    mov rdx,[rbp-32]
    call TiffRd16
    cmp eax,3
    je %%ok
    %if %2 = 4
    cmp eax,4
    je %%ok
    %endif
    jmp TiffLayout78.fail
%%ok:
%endmacro
TiffLayout78:
    cmp qword [rbp-56],0
    jle .fail
    cmp qword [rbp-56],65535
    ja .fail
    cmp qword [rbp-64],0
    jle .fail
    cmp qword [rbp-64],65535
    ja .fail
    mov rax,[rbp-56]
    imul rax,[rbp-64]
    cmp rax,67108864
    ja .fail
    cmp qword [rbp-160],1
    jne .fail
    cmp qword [rbp-104],1
    je .layout
    cmp qword [rbp-104],2
    jne .fail
.layout:
    ; Strict sorted unique TIFF entries, applied only to new layout.
    mov qword [rbp-408],0
    mov qword [rbp-800],-1
.sort:
    mov rax,[rbp-408]
    cmp rax,[rbp-48]
    jae .compression
    imul rax,12
    add rax,[rbp-40]
    add rax,2
    add rax,[rbp-8]
    mov rcx,rax
    mov rdx,[rbp-32]
    call TiffRd16
    cmp qword [rbp-800],-1
    je .sorted
    cmp rax,[rbp-800]
    jbe .fail
.sorted:
    mov [rbp-800],rax
    inc qword [rbp-408]
    jmp .sort
.compression:
    mov rax,[rbp-80]
    cmp rax,1
    je .pred
    cmp rax,5
    je .pred
    cmp rax,8
    je .pred
    cmp rax,32946
    je .pred
    cmp rax,32773
    jne .fail
.pred:
    cmp qword [rbp-496],1
    je .bps
    cmp qword [rbp-496],2
    jne .fail
.bps:
    mov rax,[rbp-72]
    cmp rax,8
    je .bpsok
    cmp rax,16
    jne .fail
.bpsok:
    shr rax,3
    mov [rbp-752],rax
    cmp qword [rbp-96],1
    jb .fail
    cmp qword [rbp-96],4
    ja .fail
    ; BitsPerSample is SHORT count spp, all equal.
    T78TYPE 352,3
    T78COUNT 352,[rbp-96]
    mov qword [rbp-408],0
.bitsloop:
    mov rax,[rbp-408]
    cmp rax,[rbp-96]
    jae .sampleformat
    T78VAL 352,[rbp-408]
    cmp rax,[rbp-72]
    jne .fail
    inc qword [rbp-408]
    jmp .bitsloop
.sampleformat:
    cmp qword [rbp-656],0
    je .fill
    T78TYPE 656,3
    T78COUNT 656,[rbp-96]
    mov qword [rbp-408],0
.sfmtloop:
    mov rax,[rbp-408]
    cmp rax,[rbp-96]
    jae .fill
    T78VAL 656,[rbp-408]
    cmp eax,1                   ; unsigned integer only
    jne .fail
    inc qword [rbp-408]
    jmp .sfmtloop
.fill:
    cmp qword [rbp-584],0
    je .photo
    T78TYPE 584,3
    T78COUNT 584,1
    T78VAL 584,0
    cmp eax,1
    jne .fail
.photo:
    mov qword [rbp-768],0       ; no alpha
    mov rax,[rbp-88]
    cmp rax,2
    je .rgb
    cmp rax,1
    ja .fail
    cmp qword [rbp-96],1
    je .opaque
    cmp qword [rbp-96],2
    jne .fail
    jmp .extra
.rgb:
    cmp qword [rbp-96],3
    je .opaque
    cmp qword [rbp-96],4
    jne .fail
.extra:
    T78TYPE 648,3
    T78COUNT 648,1
    T78VAL 648,0
    cmp eax,2                   ; straight alpha only
    jne .fail
    mov qword [rbp-768],1
    jmp .geometry
.opaque:
    cmp qword [rbp-648],0
    jne .fail
.geometry:
    cmp qword [rbp-704],0
    jne .tiles
    ; Separate strips, existing rowsPerStrip (clip to H).
    cmp qword [rbp-104],2
    jne .fail
    cmp qword [rbp-120],0
    je .fail
    cmp qword [rbp-128],0
    je .fail
    mov rax,[rbp-56]
    mov [rbp-664],rax
    mov rax,[rbp-112]
    test rax,rax
    jz .fail
    cmp rax,[rbp-64]
    cmova rax,[rbp-64]
    mov [rbp-672],rax
    jmp .count
.tiles:
    cmp qword [rbp-120],0       ; no mixed strip/tile directories
    jne .fail
    cmp qword [rbp-128],0
    jne .fail
    T78TYPE 616,4
    T78COUNT 616,1
    T78TYPE 624,4
    T78COUNT 624,1
    T78VAL 616,0
    test eax,eax
    jz .fail
    test eax,15
    jnz .fail
    cmp eax,4096
    ja .fail
    mov [rbp-664],rax
    T78VAL 624,0
    test eax,eax
    jz .fail
    test eax,15
    jnz .fail
    cmp eax,4096
    ja .fail
    mov [rbp-672],rax
    mov rax,[rbp-632]
    mov [rbp-120],rax
    mov rax,[rbp-640]
    mov [rbp-128],rax
.count:
    mov rax,[rbp-56]
    add rax,[rbp-664]
    dec rax
    xor edx,edx
    div qword [rbp-664]
    mov [rbp-680],rax           ; nx
    mov rax,[rbp-64]
    add rax,[rbp-672]
    dec rax
    xor edx,edx
    div qword [rbp-672]
    imul rax,[rbp-680]
    mov [rbp-688],rax           ; spatial segments
    mov rdx,[rbp-96]
    cmp qword [rbp-104],2
    jne .contig
    imul rax,rdx
    mov edx,1
.contig:
    mov [rbp-696],rdx           ; samples per input pixel
    test rax,rax
    jz .fail
    cmp rax,65536
    ja .fail
    mov [rbp-136],rax           ; total segments
    T78TYPE 120,4
    T78COUNT 120,[rbp-136]
    T78TYPE 128,4
    T78COUNT 128,[rbp-136]
    mov rax,[rbp-664]
    imul rax,[rbp-696]
    imul rax,[rbp-752]
    mov [rbp-184],rax           ; input row bytes
    imul rax,[rbp-672]
    cmp rax,67108864
    ja .fail
    mov [rbp-544],rax           ; max segment raw bytes
    ; Charge bounded padded segments before touching pixels.
    imul rax,[rbp-136]
    shr rax,2
    add rax,8192
    mov rdx,[rbp-56]
    imul rdx,[rbp-64]
    shr rdx,2
    add rdx,rax
    mov rcx,[rbp-24]
    mov eax,[rbp-56]
    mov [rcx+INF_SRCW],eax
    mov [rcx+INF_OUTW],eax
    mov eax,[rbp-64]
    mov [rcx+INF_SRCH],eax
    mov [rcx+INF_OUTH],eax
    mov dword [rcx+INF_SCALE],1
    mov dword [rcx+INF_FMT],'T'
    mov eax,[rbp-88]
    shl eax,8
    or eax,37+0x780000
    cmp qword [rbp-768],0
    je .detail
    or eax,0x10000
.detail:
    mov [rcx+INF_DETAIL],eax
    mov qword [rcx+INF_WORKNEED],0
    mov rax,[rbp-56]
    imul rax,[rbp-64]
    shl rax,2
    cmp qword [rcx+INF_OUTPTR],0
    je .fail
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    call BudgetCharge
    test eax,eax
    jz .fail
    ; Work buffer only when compressed or predictor requires mutable copy.
    xor eax,eax
    cmp qword [rbp-80],1
    jne .needwork
    cmp qword [rbp-496],2
    jne .worksize
.needwork:
    mov rax,[rbp-544]
    mov [rbp-536],rax
    cmp qword [rbp-80],8
    je .deftables
    cmp qword [rbp-80],32946
    je .deftables
    cmp qword [rbp-80],5
    jne .worksize
    add rax,28672
    jmp .worksize
.deftables:
    add rax,8192
.worksize:
    cmp rax,67108864
    ja .fail
    mov rcx,[rbp-24]
    mov [rcx+INF_WORKNEED],rax
    test rax,rax
    jz .workok
    cmp rax,[rcx+INF_WORKSIZE]
    ja .worksmall
    cmp qword [rcx+INF_WORKPTR],0
    je .fail
.workok:
    mov qword [rbp-192],0
.segment:
    mov rax,[rbp-192]
    cmp rax,[rbp-136]
    jae .done
    xor edx,edx
    div qword [rbp-688]
    mov [rbp-728],rax           ; plane index
    mov rax,rdx
    xor edx,edx
    div qword [rbp-680]
    imul rax,[rbp-672]
    mov [rbp-712],rax           ; y0
    imul rdx,[rbp-664]
    mov [rbp-720],rdx           ; x0
    mov rax,[rbp-56]
    sub rax,rdx
    cmp rax,[rbp-664]
    cmova rax,[rbp-664]
    mov [rbp-736],rax           ; clip width
    mov rax,[rbp-64]
    sub rax,[rbp-712]
    cmp rax,[rbp-672]
    cmova rax,[rbp-672]
    mov [rbp-744],rax           ; clip height
    cmp qword [rbp-704],0
    je .rawrows
    mov rax,[rbp-672]           ; tiles contain full padded rows
.rawrows:
    mov [rbp-776],rax
    imul rax,[rbp-184]
    mov [rbp-424],rax
    T78VAL 120,[rbp-192]
    cmp rax,8
    jb .fail
    mov [rbp-304],rax
    T78VAL 128,[rbp-192]
    test rax,rax
    jz .fail
    mov [rbp-312],rax
    add rax,[rbp-304]
    cmp rax,[rbp-16]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-304]
    mov rdx,[rbp-312]
    mov r9,[rbp-424]
    cmp qword [rbp-80],1
    jne .compressed
    cmp rdx,r9
    jne .fail
    cmp qword [rbp-496],2
    je .rawmutable
    mov [rbp-208],rcx
    jmp .rows
.rawmutable:
    mov rax,[rbp-24]
    mov r8,[rax+INF_WORKPTR]
    mov [rbp-208],r8
    xor r10d,r10d
.copy:
    cmp r10,r9
    jae .predictor
    mov al,[rcx+r10]
    mov [r8+r10],al
    inc r10
    jmp .copy
.compressed:
    mov rax,[rbp-24]
    mov r8,[rax+INF_WORKPTR]
    mov [rbp-208],r8
    cmp qword [rbp-80],32773
    je .pack
    cmp qword [rbp-80],5
    je .lzw
    ; complete zlib stream with Adler-32 (same existing strict helpers).
    cmp rdx,6
    jb .fail
    sub rdx,4
    mov eax,[rcx+rdx]
    bswap eax
    mov [rbp-576],eax
    mov rax,r8
    add rax,[rbp-536]
    mov [rsp+32],rax
    mov rax,[rbp-24]
    mov [rsp+40],rax
    call PcxPsdInflateStrict
    test eax,eax
    jz .fail
    mov rcx,[rbp-208]
    mov rdx,[rbp-424]
    mov eax,1
    xor r8d,r8d
.adlerblock:
    mov r9d,5552
    cmp rdx,r9
    cmovb r9,rdx
    sub rdx,r9
.adlerbyte:
    movzx r10d,byte [rcx]
    inc rcx
    add eax,r10d
    add r8d,eax
    dec r9d
    jnz .adlerbyte
    mov r11,rdx
    mov r10d,65521
    xor edx,edx
    div r10d
    mov r9d,edx
    mov eax,r8d
    xor edx,edx
    div r10d
    mov r8d,edx
    mov eax,r9d
    mov rdx,r11
    test rdx,rdx
    jnz .adlerblock
    shl r8d,16
    or eax,r8d
    cmp eax,[rbp-576]
    jne .fail
    jmp .predictor
.lzw:
    mov rax,r8
    add rax,[rbp-536]
    mov [rsp+32],rax
    mov rax,[rbp-24]
    mov [rsp+40],rax
    call LzwTiffDecode
    test eax,eax
    jz .fail
    jmp .predictor
.pack:
    call PackBitsDecode
    test eax,eax
    jz .fail
.predictor:
    cmp qword [rbp-496],2
    jne .rows
    mov qword [rbp-432],0
.predrow:
    mov rax,[rbp-432]
    cmp rax,[rbp-776]
    jae .rows
    imul rax,[rbp-184]
    add rax,[rbp-208]
    mov r8,rax
    mov r11,[rbp-696]
    imul r11,[rbp-752]         ; previous sample distance bytes
    mov r10,r11
    cmp qword [rbp-752],1
    jne .pred16
.pred8:
    cmp r10,[rbp-184]
    jae .prednext
    mov rax,r10
    sub rax,r11
    mov dl,[r8+rax]
    add [r8+r10],dl
    inc r10
    jmp .pred8
.pred16:
    cmp r10,[rbp-184]
    jae .prednext
    mov rax,r10
    sub rax,r11
    movzx edx,word [r8+rax]
    movzx eax,word [r8+r10]
    cmp qword [rbp-32],0
    je .pred16le
    xchg dl,dh
    xchg al,ah
    add ax,dx
    xchg al,ah
    jmp .pred16store
.pred16le:
    add ax,dx
.pred16store:
    mov [r8+r10],ax
    add r10,2
    jmp .pred16
.prednext:
    inc qword [rbp-432]
    jmp .predrow
.rows:
    mov qword [rbp-432],0
.row:
    mov rax,[rbp-432]
    cmp rax,[rbp-744]
    jae .nextsegment
    imul rax,[rbp-184]
    add rax,[rbp-208]
    mov r8,rax
    mov r11,[rbp-752]
    cmp r11,1
    je .highbyte
    cmp qword [rbp-32],0
    jne .highbyte
    inc r8                     ; 16-bit LE high byte
.highbyte:
    mov rax,[rbp-712]
    add rax,[rbp-432]
    imul rax,[rbp-56]
    add rax,[rbp-720]
    mov rcx,[rbp-24]
    mov r9,[rcx+INF_OUTPTR]
    lea r9,[r9+rax*4]
    mov r10,[rbp-736]
.pixel:
    movzx eax,byte [r8]
    cmp qword [rbp-104],2
    je .separate
    cmp qword [rbp-88],2
    je .rgbpixel
    cmp qword [rbp-88],0
    jne .gray
    xor eax,255
.gray:
    imul eax,0x10101
    cmp qword [rbp-768],0
    je .opaquealpha
    movzx edx,byte [r8+r11]
    shl edx,24
    or eax,edx
    jmp .contigstore
.rgbpixel:
    shl eax,16
    movzx edx,byte [r8+r11]
    shl edx,8
    or eax,edx
    movzx edx,byte [r8+r11*2]
    or eax,edx
    cmp qword [rbp-768],0
    je .opaquealpha
    lea rcx,[r11+r11*2]
    movzx edx,byte [r8+rcx]
    shl edx,24
    or eax,edx
    jmp .contigstore
.opaquealpha:
    or eax,0xff000000
.contigstore:
    mov [r9],eax
    mov rax,[rbp-696]
    imul rax,r11
    add r8,rax
    jmp .advance
.separate:
    cmp qword [rbp-88],2
    jne .grayplane
    mov rcx,[rbp-728]
    cmp ecx,0
    je .red
    cmp ecx,1
    je .green
    cmp ecx,2
    je .blue
    mov [r9+3],al
    jmp .sepadvance
.red:
    shl eax,16
    or eax,0xff000000
    mov [r9],eax
    jmp .sepadvance
.green:
    mov [r9+1],al
    jmp .sepadvance
.blue:
    mov [r9],al
    jmp .sepadvance
.grayplane:
    cmp qword [rbp-728],0
    jne .alpha_plane
    cmp qword [rbp-88],0
    jne .grayplaneok
    xor eax,255
.grayplaneok:
    imul eax,0x10101
    or eax,0xff000000
    mov [r9],eax
    jmp .sepadvance
.alpha_plane:
    mov [r9+3],al
.sepadvance:
    add r8,r11
.advance:
    add r9,4
    dec r10
    jnz .pixel
    inc qword [rbp-432]
    jmp .row
.nextsegment:
    inc qword [rbp-192]
    jmp .segment
.done:
    mov eax,1
    leave
    ret
.outsmall:
    mov rax,[rbp-24]
    mov byte [rax+INF_DETAIL],16
    mov eax,2
    leave
    ret
.worksmall:
    mov rax,[rbp-24]
    mov byte [rax+INF_DETAIL],17
    mov eax,3
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret
%undef T78VAL
%undef T78COUNT
%undef T78TYPE
