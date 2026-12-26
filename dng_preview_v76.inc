; Return a bounded TIFF IFD offset only for an explicitly reduced DNG image.
; Does not search for JPEG markers or decode the sensor data.
DngPreviewIfd76:
 push rbp
 mov rbp,rsp
 push rbx
 push rsi
 push rdi
 push r12
 push r13
 push r14
 push r15
 sub rsp,104
 mov r12,rcx
 mov r13,rdx
 cmp rdx,8
 jb .fail
 xor ebx,ebx
 cmp dword [rcx],0x002a4949
 je .order
 cmp dword [rcx],0x2a004d4d
 jne .fail
 inc ebx
.order:
 add rcx,4
 mov edx,ebx
 call TiffRd32
 mov [rbp-72],rax
 call .dir
 jc .fail
 xor r14d,r14d
.root:
 mov rcx,rdi
 mov edx,ebx
 call TiffRd16
 cmp eax,50706
 je .version
 cmp eax,262
 je .photo
 cmp eax,274
 je .orientation
 jmp .rnext
.version:
 bts r14d,0
 jc .fail
 lea rcx,[rdi+2]
 call TiffRd16
 cmp eax,1
 jne .fail
 lea rcx,[rdi+4]
 call TiffRd32
 cmp eax,4
 jne .fail
 cmp byte [rdi+8],1
 jne .fail
 jmp .rnext
.photo:
 bts r14d,1
 jc .fail
 call .scalar
 jc .fail
 cmp eax,32803
 je .rnext
 cmp eax,34892
 jne .fail
 jmp .rnext
.orientation:
 call .scalar
 jc .fail
 cmp eax,1
 jne .fail
.rnext:
 add rdi,12
 dec r8d
 jnz .root
 cmp r14d,3
 jne .fail
 mov rcx,rdi
 mov edx,ebx
 call TiffRd32
 cmp rax,[rbp-72]
 je .fail
 mov [rbp-72],rax
 call .dir
 jc .fail
 xor r14d,r14d
.prev:
 mov rcx,rdi
 mov edx,ebx
 call TiffRd16
 cmp eax,254
 je .reduced
 cmp eax,259
 je .jpeg
 cmp eax,262
 je .colour
 cmp eax,273
 je .offset
 cmp eax,279
 je .size
 cmp eax,347
 je .fail                            ; complete independent JPEG only
 jmp .pnext
.reduced:
 bts r14d,0
 jc .fail
 call .scalar
 jc .fail
 cmp eax,1
 je .pnext
 cmp eax,65537
 jne .fail
 jmp .pnext
.jpeg:
 bts r14d,1
 jc .fail
 call .scalar
 jc .fail
 cmp eax,7
 jne .fail
 jmp .pnext
.colour:
 bts r14d,2
 jc .fail
 call .scalar
 jc .fail
 cmp eax,2
 je .pnext
 cmp eax,6
 jne .fail
 jmp .pnext
.offset:
 bts r14d,3
 jc .fail
 call .scalar
 jc .fail
 mov [rbp-80],rax
 jmp .pnext
.size:
 bts r14d,4
 jc .fail
 call .scalar
 jc .fail
 mov [rbp-88],rax
.pnext:
 add rdi,12
 dec r8d
 jnz .prev
 cmp r14d,31
 jne .fail
 mov rcx,[rbp-80]
 mov rdx,[rbp-88]
 cmp rdx,4
 jb .fail
 lea rax,[rcx+rdx]
 cmp rax,r13
 ja .fail
 cmp word [r12+rcx],0xd8ff
 jne .fail
 cmp word [r12+rax-2],0xd9ff
 jne .fail
 mov rax,[rbp-72]
 jmp .out
.fail:
 xor eax,eax
.out:
 add rsp,104
 pop r15
 pop r14
 pop r13
 pop r12
 pop rdi
 pop rsi
 pop rbx
 pop rbp
 ret
; Input offset eax; output count r8, first entry rdi. Includes next-IFD word.
.dir:
 cmp rax,8
 jb .bad
 lea rcx,[rax+2]
 cmp rcx,r13
 ja .bad
 lea rdi,[r12+rax+2]
 lea rcx,[rdi-2]
 mov edx,ebx
 call TiffRd16
 test eax,eax
 jz .bad
 cmp eax,512
 ja .bad
 mov r8d,eax
 imul rax,12
 lea rcx,[rdi+rax+4]
 sub rcx,r12
 cmp rcx,r13
 ja .bad
 clc
 ret
.scalar:
 lea rcx,[rdi+4]
 mov edx,ebx
 call TiffRd32
 cmp eax,1
 jne .bad
 lea rcx,[rdi+2]
 call TiffRd16
 lea rcx,[rdi+8]
 cmp eax,3
 je .short
 cmp eax,4
 jne .bad
 call TiffRd32
 clc
 ret
.short:
 call TiffRd16
 clc
 ret
.bad:
 stc
 ret
