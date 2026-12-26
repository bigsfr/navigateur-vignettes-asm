; Native BC7 multi-subset modes 0,1,2,3,7, with normative BPTC tables.
; Same Win64 interface as DecodeBc7SingleBlock. All eight real modes included;
; reserved zero mode byte fails. Uses the bounded reader from bc7_single.inc.
section .text
DecodeBc7Block:
    movzx eax,byte [rcx]
    tzcnt eax,eax
    cmp eax,4
    jb DecodeBc7PartitionedBlock
    cmp eax,6
    jbe DecodeBc7SingleBlock
    cmp eax,7
    je DecodeBc7PartitionedBlock
    xor eax,eax
    ret

DecodeBc7PartitionedBlock:
    push rbp
    mov rbp,rsp
    sub rsp,224
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    movzx eax,byte [rcx]
    tzcnt eax,eax
    cmp eax,7
    ja .fail
    lea rdx,[rel Bc7PartModes]
    movzx ecx,byte [rdx+rax*8]
    cmp ecx,2
    jb .fail
    mov [rbp-28],ecx ; subsets
    shl ecx,1
    mov [rbp-32],ecx ; endpoint count
    mov [rbp-20],eax ; mode
    lea ecx,[rax+1]
    mov [rbp-24],ecx ; bit cursor (shared with .bits)
    movzx ecx,byte [rdx+rax*8+2]
    mov [rbp-36],ecx ; color bits
    movzx ecx,byte [rdx+rax*8+3]
    mov [rbp-40],ecx ; alpha bits
    movzx ecx,byte [rdx+rax*8+4]
    mov [rbp-44],ecx ; p-bit type 0=none 1=per-endpoint 2=shared
    movzx ecx,byte [rdx+rax*8+5]
    mov [rbp-48],ecx ; index width
    movzx ecx,byte [rdx+rax*8+1]
    call DecodeBc7SingleBlock.bits ; partition number
    lea rdx,[rel Bc7PartTable2]
    cmp dword [rbp-28],2
    je .partition
    lea rdx,[rel Bc7PartTable3]
.partition:
    mov ecx,[rdx+rax*8]
    mov [rbp-64],ecx ; subset map
    mov ecx,[rdx+rax*8+4]
    mov [rbp-60],ecx ; anchor mask
    mov dword [rbp-76],3
    cmp dword [rbp-40],0
    je .channels
    mov dword [rbp-76],4
.channels:
    mov dword [rbp-68],0
.readchannel:
    mov dword [rbp-72],0
.readend:
    mov ecx,[rbp-36]
    cmp dword [rbp-68],3
    jne .endbits
    mov ecx,[rbp-40]
.endbits:
    call DecodeBc7SingleBlock.bits
    mov edx,[rbp-68]
    imul edx,[rbp-32]
    add edx,[rbp-72]
    mov [rbp+rdx-112],al ; 24 channel-major endpoint bytes (max)
    inc dword [rbp-72]
    mov eax,[rbp-72]
    cmp eax,[rbp-32]
    jb .readend
    inc dword [rbp-68]
    mov eax,[rbp-68]
    cmp eax,[rbp-76]
    jb .readchannel
    cmp dword [rbp-44],0
    je .expand
    mov dword [rbp-72],0
    cmp dword [rbp-44],2
    je .sharedp
.unique:
    mov ecx,1
    call DecodeBc7SingleBlock.bits
    mov edx,[rbp-72]
    mov [rbp+rdx-120],al
    inc dword [rbp-72]
    mov eax,[rbp-72]
    cmp eax,[rbp-32]
    jb .unique
    jmp .expand
.sharedp:
    mov ecx,1
    call DecodeBc7SingleBlock.bits
    mov edx,[rbp-72]
    mov [rbp+rdx-120],al
    mov [rbp+rdx-119],al
    add dword [rbp-72],2
    mov eax,[rbp-72]
    cmp eax,[rbp-32]
    jb .sharedp
.expand:
    mov dword [rbp-68],0
.expchan:
    mov dword [rbp-72],0
.expend:
    mov ecx,[rbp-36]
    cmp dword [rbp-68],3
    jne .expprec
    mov ecx,[rbp-40]
.expprec:
    mov edx,[rbp-68]
    imul edx,[rbp-32]
    add edx,[rbp-72]
    movzx eax,byte [rbp+rdx-112]
    cmp dword [rbp-44],0
    je .expto8
    mov r8d,[rbp-72]
    movzx r8d,byte [rbp+r8-120]
    lea eax,[rax*2+r8]
    inc ecx
.expto8:
    cmp ecx,8
    je .expstore
    mov r8d,eax
    mov r9d,ecx
    neg ecx
    add ecx,8
    shl eax,cl
    lea ecx,[r9*2-8]
    shr r8d,cl
    or eax,r8d
.expstore:
    mov [rbp+rdx-112],al
    inc dword [rbp-72]
    mov eax,[rbp-72]
    cmp eax,[rbp-32]
    jb .expend
    inc dword [rbp-68]
    mov eax,[rbp-68]
    cmp eax,[rbp-76]
    jb .expchan
    mov dword [rbp-128],0 ; texel position
.pixel:
    mov ecx,[rbp-48]
    mov edx,[rbp-128]
    bt dword [rbp-60],edx
    jnc .pixbits
    dec ecx
.pixbits:
    call DecodeBc7SingleBlock.bits
    mov ecx,[rbp-48]
    shl ecx,4
    add eax,ecx
    lea rcx,[rel Bc7WeightTable]
    movzx eax,byte [rcx+rax]
    mov [rbp-136],eax ; interpolation weight
    mov eax,[rbp-64]
    mov ecx,[rbp-128]
    shl ecx,1
    shr eax,cl
    and eax,3
    shl eax,1
    mov [rbp-132],eax ; endpoint pair for subset
    mov dword [rbp-144],0xff000000
    xor edx,edx
.pixelchan:
    mov ecx,edx
    imul ecx,[rbp-32]
    add ecx,[rbp-132]
    movzx eax,byte [rbp+rcx-112]
    movzx r10d,byte [rbp+rcx-111]
    sub r10d,eax
    imul r10d,[rbp-136]
    shl eax,6
    lea eax,[rax+r10+32]
    shr eax,6
    mov [rbp+rdx-144],al
    inc edx
    cmp edx,[rbp-76]
    jb .pixelchan
    mov eax,[rbp-144]
    bswap eax
    ror eax,8
    mov rcx,[rbp-16]
    mov edx,[rbp-128]
    mov [rcx+rdx*4],eax
    inc dword [rbp-128]
    cmp dword [rbp-128],16
    jb .pixel
    cmp dword [rbp-24],128
    jne .fail
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

section .rdata align=8
; NS, PB, CB, AB, p-bit type, IB, padding. Khronos Table.M.
Bc7PartModes:
    db 3,4,4,0,1,3,0,0
    db 2,6,6,0,2,3,0,0
    db 3,6,5,0,0,2,0,0
    db 2,6,7,0,1,2,0,0
    times 24 db 0 ; single-subset modes handled elsewhere
    db 2,6,5,5,1,2,0,0
section .text
%include "bc7_part_tables.inc"
