; PC-98 EBD plane-major raw RGB444 palette and Mapletown NL3 indexed RLE.
; Uses ordinary RM_ENTRY and existing capacity/work/budget contract.
RM_ENTRY DecodePc98Ebd78,17,'E'
    cmp qword [rbp+RM_LEN],368
    jb RMFail
    mov rax,[rbp+RM_LEN]
    sub rax,48
    xor edx,edx
    mov ecx,320
    div rcx
    test edx,edx
    jnz RMFail
    cmp rax,1024
    ja RMFail
    mov [rbp+RM_H],rax
    mov qword [rbp+RM_W],640
    imul rax,80
    mov [rbp+RM_STRIDE],rax
    call RMCheck
    cmp eax,1
    jne RMExit
    mov r8,[rbp+RM_BUF]
    lea r9,[rbp-RM_PALBASE]
    mov ecx,16
.pal:
    movzx edx,byte [r8+2]
    ; derive RGB in BGRA word directly from R,G,B stream.
    movzx eax,byte [r8]
    shl eax,16
    movzx r11d,byte [r8+1]
    shl r11d,8
    or eax,r11d
    or eax,edx
    mov edx,eax
    shr edx,4
    xor edx,eax
    test edx,0x0f0f0f
    jz .store
    test eax,0xf0f0f0
    jnz RMFail
    imul eax,17
.store:
    or eax,0xff000000
    mov [r9],eax
    add r8,3
    add r9,4
    dec ecx
    jnz .pal
    mov r8,[rbp+RM_BUF]
    add r8,48
    mov r9,[rbp+RM_STRIDE]
    lea r10,[rbp-RM_PALBASE]
    mov r11,[rbp+RM_OUTCUR]
    mov rdx,r9
.plane:
    ; pack the four plane bytes in a dword, p0 low.
    movzx eax,byte [r8+r9*2]
    shl eax,8
    mov al,[r8+r9]
    shl eax,8
    mov al,[r8]
    mov rcx,r9
    lea rcx,[rcx+rcx*2]
    movzx ecx,byte [r8+rcx]
    shl ecx,24
    or eax,ecx
    ; PEXT gathers the four MSBs into a nibble. BMI2 available target.
    mov dword [rbp+RM_TMP2],0x80808080
    mov ecx,8
.pixels:
    mov [rbp+RM_TMP],rax
    pext eax,eax,dword [rbp+RM_TMP2]
    mov eax,[r10+rax*4]
    mov [r11],eax
    add r11,4
    mov eax,[rbp+RM_TMP]
    shl eax,1
    dec ecx
    jnz .pixels
    inc r8
    dec rdx
    jnz .plane
    jmp RMOk

; Fetch a Mapletown printable value. CR/LF allowed, UTF-8 encoded
; halfwidth codepoints allowed. Return -1 on invalid/bounds.
Pc98Nl3Value78:
    mov r8,[rbp+RM_BUF]
    mov r9,[rbp+RM_POS]
.next:
    cmp r9,[rbp+RM_LEN]
    jae .bad
    movzx eax,byte [r8+r9]
    inc r9
    cmp eax,10
    je .next
    cmp eax,13
    je .next
    cmp eax,0xef
    jne .decode
    lea rcx,[r9+2]
    cmp rcx,[rbp+RM_LEN]
    ja .bad
    movzx eax,byte [r8+r9]
    movzx edx,byte [r8+r9+1]
    add r9,2
    cmp eax,0xbd
    jne .be
    cmp edx,0xa0
    jb .bad
    cmp edx,0xbf
    ja .bad
    mov eax,edx
    jmp .decode
.be:
    cmp eax,0xbe
    jne .bad
    cmp edx,0x80
    jb .bad
    cmp edx,0x9f
    ja .bad
    lea eax,[edx+64]
.decode:
    mov [rbp+RM_POS],r9
    cmp eax,0x20
    jb .bad
    cmp eax,0x7e
    ja .high
    sub eax,0x20
    ret
.high:
    cmp eax,0xa0
    jb .bad
    cmp eax,0xdf
    ja .tail
    sub eax,65
    ret
.tail:
    cmp eax,0xfd
    je .special
    cmp eax,0xfe
    jne .bad
.special:
    sub eax,94
    ret
.bad:
    mov eax,-1
    ret

RM_ENTRY DecodePc98Nl378,18,'N'
    cmp qword [rbp+RM_LEN],128
    jb RMFail
    cmp qword [rbp+RM_LEN],1048576
    ja RMFail
    mov qword [rbp+RM_W],160
    mov qword [rbp+RM_H],100
    mov qword [rbp+RM_POS],0
    call RMCheck
    cmp eax,1
    jne RMExit
    mov qword [rbp+RM_I],0
.pal:
    call Pc98Nl3Value78
    cmp eax,127
    ja RMFail
    mov [rbp+RM_TMP],eax
    call Pc98Nl3Value78
    cmp eax,5
    ja RMFail
    shl eax,7
    add eax,[rbp+RM_TMP]
    cmp eax,729
    jae RMFail
    xor edx,edx
    mov ecx,81
    div ecx
    imul eax,255
    shr eax,3
    shl eax,16
    mov [rbp+RM_TMP],eax
    mov eax,edx
    xor edx,edx
    mov ecx,9
    div ecx
    imul eax,255
    shr eax,3
    shl eax,8
    imul edx,255
    shr edx,3
    or eax,edx
    or eax,[rbp+RM_TMP]
    or eax,0xff000000
    lea rcx,[rbp-RM_PALBASE]
    mov rdx,[rbp+RM_I]
    mov [rcx+rdx*4],eax
    inc qword [rbp+RM_I]
    cmp qword [rbp+RM_I],64
    jb .pal
    mov qword [rbp+RM_Y],0
    mov qword [rbp+RM_X],0
    mov qword [rbp+RM_COUNT],16000
.read:
    call Pc98Nl3Value78
    cmp eax,127
    ja RMFail
    mov edx,eax
    and edx,63
    lea rcx,[rbp-RM_PALBASE]
    mov edx,[rcx+rdx*4]
    mov [rbp+RM_TMP],edx
    mov ecx,1
    cmp eax,64
    jb .run
    call Pc98Nl3Value78
    cmp eax,160
    ja RMFail
    lea ecx,[eax+2]
.run:
    cmp rcx,[rbp+RM_COUNT]
    ja RMFail
    sub [rbp+RM_COUNT],rcx
    mov r8,[rbp+RM_OUTCUR]
    mov edx,[rbp+RM_TMP]
    mov r9,[rbp+RM_X]
    mov r10,[rbp+RM_Y]
.put:
    imul rax,r10,160
    add rax,r9
    mov [r8+rax*4],edx
    inc r10
    cmp r10,100
    jb .next
    xor r10d,r10d
    inc r9
.next:
    dec ecx
    jnz .put
    mov [rbp+RM_X],r9
    mov [rbp+RM_Y],r10
    cmp qword [rbp+RM_COUNT],0
    jne .read
    ; Text line endings only after exact raster completion.
    mov r8,[rbp+RM_BUF]
    mov r9,[rbp+RM_POS]
.tail:
    cmp r9,[rbp+RM_LEN]
    je RMOk
    mov al,[r8+r9]
    inc r9
    cmp al,10
    je .tail
    cmp al,13
    je .tail
    jmp RMFail

; KTY/KT4 Kitty: 160x100 tiles, RGB binary colour planes. A terminal
; FF followed by tiles fills unused cells. Rect/point updates bounded.
; Mode 0 is 200-line doubled; 1 repeats two-line tile; 2 full tile.
; Intermixed 200/400-line modes refused.
Pc98KtyByte78:
    mov rcx,[rbp+RM_POS]
    cmp rcx,[rbp+RM_LEN]
    jae .bad
    mov rax,[rbp+RM_BUF]
    movzx eax,byte [rax+rcx]
    inc qword [rbp+RM_POS]
    ret
.bad:
    mov eax,-1
    ret

; tile index eax [0,16000), out pointers computed with quotient.
Pc98KtyDest78:
    xor edx,edx
    mov ecx,160
    div ecx
    imul eax,10240
    lea rax,[rax+rdx*8]
    lea rax,[rax+rdx*8]
    add rax,[rbp+RM_OUTCUR]
    ret

; Draw tile at index EAX using stream pointer RM_P1 and mode RM_MODE.
; Register-only leaf aside from frame scratch. Source extent checked.
Pc98KtyDraw78:
    call Pc98KtyDest78
    mov r10,rax
    mov qword [rbp+RM_J],0
.row:
    mov eax,[rbp+RM_J]
    mov r8,[rbp+RM_P1]
    cmp qword [rbp+RM_MODE],0
    jne .not0
    shr eax,1                   ; 0,0,1,1
    jmp .have
.not0:
    cmp qword [rbp+RM_MODE],2
    jne .one
    test eax,2
    jz .one
    add r8,3
.one:
    and eax,1                  ; 0,1,0,1
.have:
    ; high nibble for row zero, low for row one
    xor eax,1
    shl eax,2
    mov [rbp+RM_TMP2],eax
    movzx eax,byte [r8+1]
    shl eax,16
    movzx edx,byte [r8+2]
    shl edx,8
    or eax,edx
    movzx edx,byte [r8]
    or eax,edx
    mov r9d,eax
    mov ecx,[rbp+RM_TMP2]
    shr r9d,cl
    mov r11d,3
.dot:
    mov ecx,r11d
    mov edx,r9d
    shr edx,cl
    and edx,0x010101
    imul edx,255
    or edx,0xff000000
    mov eax,3
    sub eax,r11d
    mov [r10+rax*4],edx
    dec r11d
    jns .dot
    add r10,2560
    inc qword [rbp+RM_J]
    cmp qword [rbp+RM_J],4
    jb .row
    ret

RM_ENTRY DecodePc88Kitty78,19,'K'
    cmp qword [rbp+RM_LEN],1
    jb RMFail
    cmp qword [rbp+RM_LEN],4194304
    ja RMFail
    mov qword [rbp+RM_W],640
    mov qword [rbp+RM_H],400
    mov qword [rbp+RM_POS],0
    mov qword [rbp+RM_P8],-1    ; first mode family unknown
    mov qword [rbp+RM_MODE],0
    call RMCheck
    cmp eax,1
    jne RMExit
    mov rax,[rbp+RM_OUTCUR]
    mov ecx,256000
    xor edx,edx
.zero:
    mov [rax],edx
    add rax,4
    dec ecx
    jnz .zero
.section:
    call Pc98KtyByte78
    test eax,eax
    js RMFail
    cmp eax,255
    je .finish
    cmp eax,2
    ja RMFail
    mov [rbp+RM_MODE],rax
    xor edx,edx
    test eax,eax
    setnz dl
    cmp qword [rbp+RM_P8],-1
    jne .same
    mov [rbp+RM_P8],rdx
.same:
    cmp rdx,[rbp+RM_P8]
    jne RMFail
    ; shared tile descriptor at current read cursor.
    call .reserve
    test eax,eax
    jz RMFail
.rect:
    call Pc98KtyByte78
    test eax,eax
    js RMFail
    cmp eax,255
    je .points
    mov [rbp+RM_P2],eax
    and eax,63
    shl eax,8
    mov [rbp+RM_TMP],eax
    call Pc98KtyByte78
    test eax,eax
    js RMFail
    or eax,[rbp+RM_TMP]
    cmp eax,16000
    jae RMFail
    xor edx,edx
    mov ecx,160
    div ecx
    mov [rbp+RM_LEFT],rdx
    mov [rbp+RM_TOP],rax
    mov [rbp+RM_P3],rdx      ; inclusive right
    mov [rbp+RM_P4],rax      ; inclusive bottom
    test dword [rbp+RM_P2],128
    jnz .bottom
    call Pc98KtyByte78
    cmp eax,159
    ja RMFail
    cmp eax,[rbp+RM_LEFT]
    jb RMFail
    mov [rbp+RM_P3],rax
    test dword [rbp+RM_P2],64
    jnz .paint
.bottom:
    call Pc98KtyByte78
    cmp eax,99
    ja RMFail
    cmp eax,[rbp+RM_TOP]
    jb RMFail
    mov [rbp+RM_P4],rax
.paint:
    mov rdx,[rbp+RM_P3]
    sub rdx,[rbp+RM_LEFT]
    inc rdx
    mov rax,[rbp+RM_P4]
    sub rax,[rbp+RM_TOP]
    inc rax
    imul rdx,rax
    shl rdx,5
    call RMCharge
    test eax,eax
    jz RMFail
    mov rax,[rbp+RM_TOP]
    mov [rbp+RM_Y],rax
.ry:
    mov rax,[rbp+RM_LEFT]
    mov [rbp+RM_X],rax
.rx:
    imul eax,dword [rbp+RM_Y],160
    add eax,[rbp+RM_X]
    call Pc98KtyDraw78
    inc qword [rbp+RM_X]
    mov rax,[rbp+RM_X]
    cmp rax,[rbp+RM_P3]
    jbe .rx
    inc qword [rbp+RM_Y]
    mov rax,[rbp+RM_Y]
    cmp rax,[rbp+RM_P4]
    jbe .ry
    jmp .rect
.points:
    call Pc98KtyByte78
    cmp eax,255
    je .section
    cmp eax,159
    ja RMFail
    mov [rbp+RM_X],rax
    call Pc98KtyByte78
    cmp eax,99
    ja RMFail
    mov [rbp+RM_Y],rax
    mov edx,32
    call RMCharge
    test eax,eax
    jz RMFail
    imul eax,dword [rbp+RM_Y],160
    add eax,[rbp+RM_X]
    call Pc98KtyDraw78
    jmp .points
.finish:
    cmp qword [rbp+RM_P8],1
    jne .fill
    mov qword [rbp+RM_MODE],2
.fill:
    mov qword [rbp+RM_I],0
    mov edx,512000
    call RMCharge
    test eax,eax
    jz RMFail
.floop:
    mov eax,[rbp+RM_I]
    call Pc98KtyDest78
    cmp dword [rax],0
    jne .fnext
    call .reserve
    test eax,eax
    jz RMFail
    mov eax,[rbp+RM_I]
    call Pc98KtyDraw78
.fnext:
    inc qword [rbp+RM_I]
    cmp qword [rbp+RM_I],16000
    jb .floop
    mov rax,[rbp+RM_POS]
    cmp rax,[rbp+RM_LEN]
    jne RMFail
    jmp RMOk
.reserve:
    mov rcx,[rbp+RM_POS]
    mov eax,3
    cmp qword [rbp+RM_MODE],2
    jne .size
    add eax,3
.size:
    add rax,rcx
    cmp rax,[rbp+RM_LEN]
    ja .no
    mov [rbp+RM_POS],rax
    add rcx,[rbp+RM_BUF]
    mov [rbp+RM_P1],rcx
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; ArtMaster88/ARTV .ARV SS_SIF 0.0, B/R/G (and intensity plane).
; Fixed 640-pixel scanlines; 200 rows expanded vertically, or 400 rows.
; Strict complete RLE; optional metadata blocks skipped by bounded length.
Pc98ArvSkip78:
    mov rcx,[rbp+RM_POS]
    lea rax,[rcx+2]
    cmp rax,[rbp+RM_LEN]
    ja .bad
    mov r8,[rbp+RM_BUF]
    movzx eax,word [r8+rcx]
    cmp eax,2
    jb .bad
    add rax,rcx
    cmp rax,[rbp+RM_LEN]
    ja .bad
    mov [rbp+RM_POS],rax
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

RM_ENTRY DecodePc98Arv78,20,'R'
    cmp qword [rbp+RM_LEN],42
    jb RMFail
    cmp qword [rbp+RM_LEN],1048576
    ja RMFail
    mov rax,[rbp+RM_BUF]
    mov rcx,'SS_SIF  '
    cmp [rax],rcx
    jne RMFail
    cmp dword [rax+8],'  0.'
    jne RMFail
    cmp byte [rax+12],'0'
    jne RMFail
    cmp word [rax+19],'BR'
    jne RMFail
    cmp byte [rax+21],'G'
    jne RMFail
    cmp word [rax+24],640
    jne RMFail
    mov qword [rbp+RM_POS],40
    cmp byte [rax+16],'I'
    jne .height
    call Pc98ArvSkip78
    test eax,eax
    jz RMFail
.height:
    mov rax,[rbp+RM_BUF]
    movzx eax,word [rax+26]
    mov qword [rbp+RM_W],640
    mov qword [rbp+RM_H],400
    mov [rbp+RM_MODE],rax
    cmp eax,200
    je .palette8
    cmp eax,400
    jne RMFail
    mov rcx,[rbp+RM_BUF]
    cmp byte [rcx+17],'R'
    jne RMFail
    mov rdx,[rbp+RM_POS]
    lea rax,[rdx+2]
    cmp rax,[rbp+RM_LEN]
    ja RMFail
    movzx eax,word [rcx+rdx]
    mov qword [rbp+RM_COUNT],3
    cmp eax,50
    je .entries
    cmp eax,98
    jne RMFail
    mov qword [rbp+RM_COUNT],4
.entries:
    add rax,rdx
    cmp rax,[rbp+RM_LEN]
    jae RMFail
    mov [rbp+RM_POS],rax
    lea r8,[rcx+rdx+2]
    lea r9,[rbp-RM_PALBASE]
    mov ecx,[rbp+RM_COUNT]
    mov eax,1
    shl eax,cl
    mov r10d,eax
.pal:
    movzx eax,word [r8]
    cmp eax,15
    ja RMFail
    shl eax,16
    movzx edx,word [r8+2]
    cmp edx,15
    ja RMFail
    shl edx,8
    or eax,edx
    movzx edx,word [r8+4]
    cmp edx,15
    ja RMFail
    or eax,edx
    imul eax,17
    or eax,0xff000000
    mov [r9],eax
    add r8,6
    add r9,4
    dec r10d
    jnz .pal
    jmp .setup
.palette8:
    mov qword [rbp+RM_COUNT],3
    lea r9,[rbp-RM_PALBASE]
    xor ecx,ecx
.ramp:
    ; bit0 blue, bit1 red, bit2 green.
    mov eax,ecx
    and eax,1
    neg eax
    and eax,255
    mov edx,ecx
    and edx,2
    neg edx
    and edx,0x00ff0000
    or eax,edx
    mov edx,ecx
    and edx,4
    neg edx
    and edx,0x0000ff00
    or eax,edx
    or eax,0xff000000
    mov [r9+rcx*4],eax
    inc ecx
    cmp ecx,8
    jb .ramp
.setup:
    mov rax,[rbp+RM_BUF]
    cmp byte [rax+18],'B'
    jne .work
    call Pc98ArvSkip78
    test eax,eax
    jz RMFail
.work:
    mov rax,[rbp+RM_MODE]
    imul rax,80
    mov [rbp+RM_STRIDE],rax
    imul rax,[rbp+RM_COUNT]
    mov [rbp+RM_WORKNEED],rax
    call RMCheck
    cmp eax,1
    jne RMExit
    mov rax,[rbp+RM_INFO]
    mov r10,[rax+INF_WORKPTR]
    mov [rbp+RM_P1],r10
    mov r11,[rbp+RM_WORKNEED]
    lea r11,[r10+r11]
    mov r8,[rbp+RM_BUF]
    mov r9,[rbp+RM_POS]
    mov dword [rbp+RM_TMP],-1 ; previous literal sentinel
.rle:
    cmp r10,r11
    je .rend
    cmp r9,[rbp+RM_LEN]
    jae RMFail
    movzx eax,byte [r8+r9]
    inc r9
    cmp eax,[rbp+RM_TMP]
    je .repeat
    mov [rbp+RM_TMP],eax
    mov [r10],al
    inc r10
    jmp .rle
.repeat:
    cmp r9,[rbp+RM_LEN]
    jae RMFail
    movzx ecx,byte [r8+r9]
    inc r9
    dec ecx
    and ecx,255
    lea rdx,[r10+rcx]
    cmp rdx,r11
    ja RMFail
    mov dword [rbp+RM_TMP],-1
    test ecx,ecx
    jz .rle
.rep:
    mov [r10],al
    inc r10
    dec ecx
    jnz .rep
    jmp .rle
.rend:
    cmp r9,[rbp+RM_LEN]
    jne RMFail
    mov r8,[rbp+RM_P1]
    mov r9,[rbp+RM_STRIDE]
    lea r10,[rbp-RM_PALBASE]
    mov r11,[rbp+RM_OUTCUR]
    mov qword [rbp+RM_Y],0
    mov dword [rbp+RM_TMP2],0x80808080
.y:
    mov edx,80
.x:
    movzx eax,byte [r8+r9*2]
    shl eax,8
    mov al,[r8+r9]
    shl eax,8
    mov al,[r8]
    cmp qword [rbp+RM_COUNT],4
    jne .bits
    lea rcx,[r9+r9*2]
    movzx ecx,byte [r8+rcx]
    shl ecx,24
    or eax,ecx
.bits:
    mov ecx,8
.px:
    mov [rbp+RM_TMP],eax
    pext eax,eax,dword [rbp+RM_TMP2]
    mov eax,[r10+rax*4]
    mov [r11],eax
    cmp qword [rbp+RM_MODE],200
    jne .single
    mov [r11+2560],eax
.single:
    add r11,4
    mov eax,[rbp+RM_TMP]
    shl eax,1
    dec ecx
    jnz .px
    inc r8
    dec edx
    jnz .x
    cmp qword [rbp+RM_MODE],200
    jne .ynext
    add r11,2560
.ynext:
    inc qword [rbp+RM_Y]
    mov rax,[rbp+RM_Y]
    cmp rax,[rbp+RM_MODE]
    jb .y
    jmp RMOk
