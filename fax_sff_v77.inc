; CAPI 2.0 Annex B, version 1. Only a declared first-page height;
; first page raster only. Ignore bounded vendor metadata; reject corrupt lines.
align 16
DecodeSff77:
 push rbp
 mov rbp,rsp
 push rbx
 push rsi
 push rdi
 push r12
 push r13
 push r14
 push r15
 sub rsp,184
 mov r12,r9                         ; info
 mov rbx,rcx
 mov r13,rdx                        ; file size
 cmp rdx,40
 jb .fail
 cmp dword [rcx],0x66666653
 jne .fail
 cmp word [rcx+4],1
 jne .fail
 mov rcx,r12
 call BudgetInit
 movzx eax,word [rbx+10]
 cmp eax,20
 jb .fail
 lea rcx,[rax+18]
 cmp rcx,r13
 ja .fail
 lea rsi,[rbx+rax]
 cmp byte [rsi],254
 jne .fail
 movzx edx,byte [rsi+1]
 cmp edx,16
 jb .fail
 lea rax,[rax+rdx+2]
 cmp rax,r13
 ja .fail
 cmp byte [rsi+2],1                  ; 98 or 196 lines per inch
 ja .fail
 cmp byte [rsi+3],0                  ; horizontal resolution code 0
 jne .fail
 cmp word [rsi+4],0                  ; MH and reserved==0
 jne .fail
 movzx r14d,word [rsi+6]
 movzx r15d,word [rsi+8]
 test r14d,r14d
 jz .fail
 test r15d,r15d
 jz .fail
 cmp r14d,8192
 ja .fail
 cmp r15d,32768
 ja .fail
 mov edx,[rsi+14]                    ; link to following page, or 0/1
 mov [rbp-124],edx
 mov edx,[rbx+16]                    ; optional file end (0 = unknown)
 test edx,edx
 jz .nosize
 cmp rdx,r13
 jne .fail
.nosize:
 lea rsi,[rbx+rax]
 mov [rbp-72],rsi                    ; first record
 lea r13,[rbx+r13]
 mov rax,r14
 imul rax,r15
 cmp rax,33554432
 ja .fail
 shl rax,2
 mov [r12+INF_SRCW],r14d
 mov [r12+INF_OUTW],r14d
 mov [r12+INF_SRCH],r15d
 mov [r12+INF_OUTH],r15d
 mov dword [r12+INF_FMT],'f'
 cmp rax,[r12+INF_OUTCAP]
 ja .growout
 cmp qword [r12+INF_OUTPTR],0
 je .growout
 lea eax,[r14+7]
 shr eax,3
 mov [rbp-80],rax                    ; one packed line
 lea rdx,[rax+r14*8+32]
 cmp rdx,[r12+INF_WORKSIZE]
 ja .growwork
 cmp qword [r12+INF_WORKPTR],0
 je .growwork
 mov rdi,[r12+INF_OUTPTR]
 mov dword [rbp-88],0                ; output lines
 mov dword [rbp-92],0                ; record budget
.record:
 cmp rsi,r13
 jae .fail
 inc dword [rbp-92]
 cmp dword [rbp-92],262144
 ja .fail
 movzx eax,byte [rsi]
 inc rsi
 cmp eax,254
 je .pageend
 cmp eax,255
 je .usermeta
 cmp eax,216
 ja .white
 test eax,eax
 jnz .line
 lea rax,[rsi+2]
 cmp rax,r13
 ja .fail
 movzx eax,word [rsi]
 add rsi,2
 cmp eax,217
 jb .fail
 cmp eax,32767
 ja .fail
.line:
 cmp [rbp-88],r15d
 jae .fail
 mov edx,eax
 lea rax,[rsi+rdx]
 cmp rax,r13
 ja .fail
 mov rcx,rsi
 mov rsi,rax
 mov r8,[r12+INF_WORKPTR]
 mov r9d,1
 mov [rsp+32],r14
 mov qword [rsp+40],258              ; MH (2), SFF bits LSB first
 mov rax,r8
 add rax,[rbp-80]
 mov [rsp+48],rax
 mov [rsp+56],r12
 call FaxStrip77
 test eax,eax
 jz .fail
 mov r8,[r12+INF_WORKPTR]
 xor r9d,r9d
.paint:
 mov edx,r9d
 shr edx,3
 movzx eax,byte [r8+rdx]
 mov ecx,r9d
 not ecx
 and ecx,7
 shr eax,cl
 and eax,1
 sub eax,1
 or eax,0xff000000
 stosd
 inc r9d
 cmp r9d,r14d
 jb .paint
 inc dword [rbp-88]
 jmp .record
.white:
 sub eax,216
 add [rbp-88],eax
 cmp [rbp-88],r15d
 ja .fail
 imul eax,r14d
 mov [rbp-104],eax
 mov edx,eax
 mov rcx,r12
 call BudgetCharge
 test eax,eax
 jz .fail
 mov ecx,[rbp-104]
 mov eax,-1
 rep stosd
 jmp .record
.usermeta:
 cmp rsi,r13
 jae .fail
 movzx eax,byte [rsi]
 inc rsi
 test eax,eax
 jz .fail                            ; illegal line record FF 00
 add rsi,rax
 cmp rsi,r13
 ja .fail
 jmp .record
.pageend:
 cmp [rbp-88],r15d
 jne .fail
 cmp rsi,r13
 jae .fail
 movzx ecx,byte [rsi]
 test ecx,ecx
 jnz .nextpage
 cmp dword [rbp-124],1
 ja .fail
 cmp word [rbx+8],1
 ja .fail
 inc rsi
 cmp rsi,r13
 jne .fail
 jmp .ok
.nextpage:
 cmp word [rbx+8],1
 je .fail
 cmp ecx,16
 jb .fail
 lea rax,[rsi+rcx+1]
 cmp rax,r13
 ja .fail
 mov edx,[rbp-124]
 test edx,edx
 jz .ok
 lea rax,[rsi-1]
 sub rax,rbx
 cmp rdx,rax
 jne .fail
.ok:
 mov eax,1
 jmp .out
.growout:
 mov byte [r12+INF_DETAIL],16
 mov eax,2
 jmp .out
.growwork:
 mov [r12+INF_WORKNEED],rdx
 mov byte [r12+INF_DETAIL],17
 mov eax,3
 jmp .out
.fail:
 xor eax,eax
.out:
 add rsp,184
 pop r15
 pop r14
 pop r13
 pop r12
 pop rdi
 pop rsi
 pop rbx
 pop rbp
 ret
