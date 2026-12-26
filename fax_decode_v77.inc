; CCITT MH / MR / MMR -> MSB-first packed bilevel pixels, white code=0.
; Original NASM. MS x64: src,srcLen,dst,rows; stack: width, flags (above),
; scratch 2*(width+4)*4 bytes, info pointer. TIFF checks all capacities.
align 16
FaxStrip77:
 push rbp
 mov rbp,rsp
 push rbx
 push rsi
 push rdi
 push r12
 push r13
 push r14
 push r15
 sub rsp,152
 mov r12,rcx                       ; next byte; r13 one past end
 lea r13,[rcx+rdx]
 mov [rbp-72],r8                   ; packed output cursor
 mov [rbp-80],r9d                  ; remaining lines
 mov ebx,[rbp+48]                  ; width
 mov r14d,[rbp+56]                 ; flags
 mov rax,[rbp+64]
 mov [rbp-88],rax                  ; reference change array
 lea rax,[rax+rbx*4+16]
 mov [rbp-96],rax                  ; current change array
 mov rdi,[rbp-88]
 mov eax,ebx
 mov ecx,4
 rep stosd                         ; imaginary initial all-white reference
 mov dword [rbp-128],0              ; rows already decoded
 xor r10d,r10d                     ; available bits in r15b
.line:
 mov [rbp-136],r10d
 mov rcx,[rbp+72]
 lea edx,[rbx+127]
 call BudgetCharge
 test eax,eax
 jz .fail
 mov r10d,[rbp-136]
 mov dword [rbp-100],0              ; x/a0
 mov dword [rbp-104],0              ; current color: zero=white
 mov dword [rbp-108],0              ; change count
 mov dword [rbp-112],0              ; first reference change candidate
 mov dword [rbp-116],0              ; coding operations per row
 mov eax,r14d
 and eax,255
 cmp eax,4
 je .two
 cmp eax,3
 jne .one
 ; Every T.4 row starts with EOL (11 zeros + one); fill up to 7 zeros.
 xor r8d,r8d
.eol:
 call .bit
 test eax,eax
 js .fail
 jnz .eol1
 inc r8d
 cmp r8d,18
 jbe .eol
 jmp .fail
.eol1:
 cmp r8d,11
 jb .fail
 test r14d,1024
 jz .tag
 test r10d,r10d                    ; fill requested: final 1 at byte end
 jnz .fail
.tag:
 test r14d,512
 jz .one
 call .bit
 test eax,eax
 js .fail
 jnz .one
 cmp dword [rbp-128],0             ; first row in each strip must be 1D
 je .fail
 jmp .two
.one:
 call .getrun
 jc .fail
 add eax,[rbp-100]
 call .boundary
 jc .fail
 cmp [rbp-100],ebx
 jb .one
 jmp .render
.two:
 inc dword [rbp-116]
 lea eax,[rbx*2+16]
 cmp [rbp-116],eax
 ja .fail
 lea r9,[rel Fax77Mode]
 call .huff
 jc .fail
 cmp eax,7
 je .horizontal
 mov [rbp-120],eax
 ; Reference transitions at x=0 matter only for the first coding step.
 mov rsi,[rbp-88]
 mov ecx,[rbp-112]
 mov edx,[rbp-100]
 cmp dword [rbp-116],1
 je .parity
.skip:
 cmp [rsi+rcx*4],edx
 ja .parity
 inc ecx
 jmp .skip
.parity:
 mov [rbp-112],ecx
 mov eax,ecx
 xor eax,[rbp-104]
 and eax,1
 add ecx,eax
 mov eax,[rsi+rcx*4]
 mov edx,[rbp-120]
 cmp edx,8
 je .pass
 lea eax,[rax+rdx-3]               ; b1 plus signed vertical displacement
 call .boundary
 jc .fail
 jmp .after2
.pass:
 mov eax,[rsi+rcx*4+4]
 cmp eax,[rbp-100]
 jbe .fail
 cmp eax,ebx
 ja .fail
 mov [rbp-100],eax
 jmp .after2
.horizontal:
 call .getrun
 jc .fail
 add eax,[rbp-100]
 call .boundary
 jc .fail
 call .getrun
 jc .fail
 add eax,[rbp-100]
 call .boundary
 jc .fail
.after2:
 cmp [rbp-100],ebx
 jb .two
.render:
 ; Append duplicate sentinel widths to permit parity and b2 lookahead.
 mov rsi,[rbp-96]
 mov ecx,[rbp-108]
 lea rdi,[rsi+rcx*4]
 mov eax,ebx
 mov ecx,4
 rep stosd
 mov rdi,[rbp-72]
 lea ecx,[rbx+7]
 shr ecx,3
 add [rbp-72],rcx
 mov r8,rdi
 xor eax,eax
 rep stosb
 xor ecx,ecx
.paintpairs:
 cmp ecx,[rbp-108]
 jae .paintdone
 mov eax,[rsi+rcx*4]               ; black begins
 mov edx,[rsi+rcx*4+4]             ; next change or width sentinel
 add ecx,2
.paintbit:
 cmp eax,edx
 jae .paintpairs
 mov edi,eax
 shr edi,3
 mov r9d,eax
 and r9d,7
 lea r11,[rel Fax77Mask]
 mov r9b,[r11+r9]
 or [r8+rdi],r9b
 inc eax
 jmp .paintbit
.paintdone:
 mov rax,[rbp-88]
 xchg rax,[rbp-96]
 mov [rbp-88],rax
 inc dword [rbp-128]
 mov eax,r14d
 and eax,255
 cmp eax,2
 jne .continu
 xor r10d,r10d                      ; TIFF MH rows are byte-aligned
.continu:
 dec dword [rbp-80]
 jnz .line
 ; TIFF strip byte count bounds all reads; trailing RTC / EOFB is optional.
 mov eax,1
 jmp .out
.fail:
 xor eax,eax
.out:
 add rsp,152
 pop r15
 pop r14
 pop r13
 pop r12
 pop rdi
 pop rsi
 pop rbx
 pop rbp
 ret
; end position in eax. Distinct changing points only except an initial black
; pixel uses a white run of zero, or terminal dummy run at row width.
.boundary:
 cmp eax,ebx
 ja .bad
 cmp eax,[rbp-100]
 jb .bad
 cmp eax,ebx
 je .flip
 lea rdi,[rax+1]
 mov ecx,[rbp-108]
 mov rsi,[rbp-96]
 test ecx,ecx
 jz .append
 cmp eax,[rsi+rcx*4-4]
 jbe .bad
.append:
 cmp ecx,ebx
 jae .bad
 mov [rsi+rcx*4],eax
 inc dword [rbp-108]
.flip:
 mov [rbp-100],eax
 xor dword [rbp-104],1
 clc
 ret
.getrun:
 xor r8d,r8d
.gr:
 lea r9,[rel Fax77White]
 cmp dword [rbp-104],0
 je .colour
 lea r9,[rel Fax77Black]
.colour:
 call .huff
 jc .bad
 add r8d,eax
 mov edx,ebx
 sub edx,[rbp-100]
 cmp r8d,edx
 ja .bad
 cmp eax,64
 jae .gr
 mov eax,r8d
 clc
 ret
.huff:
 xor ecx,ecx
.hloop:
 call .bit
 test eax,eax
 js .bad
 lea ecx,[rax+rcx*2]
 movsx ecx,word [r9+rcx*2]
 test ecx,ecx
 jns .hloop
 cmp ecx,-32768
 je .bad
 mov eax,ecx
 not eax
 clc
 ret
.bad:
 stc
 ret
.bit:
 test r10d,r10d
 jnz .take
 cmp r12,r13
 jae .nobit
 movzx r15d,byte [r12]
 inc r12
 test r14d,256
 jz .ready
 lea rdx,[rel Fax77Reverse]
 movzx r15d,byte [rdx+r15]
.ready:
 mov r10d,8
.take:
 mov eax,r15d
 shr eax,7
 shl r15b,1
 dec r10d
 ret
.nobit:
 mov eax,-1
 ret
Fax77Mask: db 128,64,32,16,8,4,2,1
%include "fax_codes_v77.inc"
