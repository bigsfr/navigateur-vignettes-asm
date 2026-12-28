; Single-part OpenEXR v2 plain / ZIPS / ZIP scanlines -> BGRA8 preview.
; V93: lossless ZIP chunks use strict RFC1950, inverse byte delta and even/odd layout.
; OpenEXR File Layout, internal_zip.c semantics, independent ASM implementation.
; Original implementation from the published OpenEXR File Layout.
; No decoder DLLs.  RCX=file RDX=size R8=thumb R9=info. Win64.
; Locals under frame: -72 mask, -80 channels, -88 data, -96 display,
; -104 size/sample, -112 plane count, -120 width, -128 height,
; -136 table, -144 table end, -152 bytes/plane, -160 chunk bytes,
; -168 row index, -176 output row. -184 attr counter.
align 16
DecodeExrScan76:
 push rbp
 mov rbp,rsp
 push rbx
 push rdi
 push rsi
 push r12
 push r13
 push r14
 push r15
 sub rsp,360
 mov rbx,rcx
 mov r12,r9
 lea r13,[rcx+rdx]
 cmp rdx,12
 jb .fail
 cmp dword [rcx],20000630
 jne .fail
 cmp dword [rcx+4],2              ; exclude long names, tiles, multipart, deep
 jne .fail
 lea rsi,[rcx+8]
 mov rcx,r12
 call BudgetInit
 mov qword [rbp-72],0
 mov dword [rbp-184],0
.attr:
 cmp rsi,r13
 jae .fail
 cmp byte [rsi],0
 je .headerdone
 inc dword [rbp-184]
 cmp dword [rbp-184],256
 ja .fail
 mov rdi,rsi
 call .string
 jc .fail
 mov r14,rsi
 call .string
 jc .fail
 lea rax,[rsi+4]
 cmp rax,r13
 ja .fail
 mov eax,[rsi]
 test eax,eax
 js .fail
 add rsi,4
 mov r15,rsi
 add rsi,rax
 cmp rsi,r13
 ja .fail
 mov r10d,eax
 ; A validated NUL-terminated name and type at rdi/r14.
%macro EXRKEY 4
 lea rdx,[rel Exr76Name%1]
 mov rcx,rdi
 call .eq
 test eax,eax
 jz %%next
 bts dword [rbp-72],%2
 jc .fail
 lea rdx,[rel Exr76Type%1]
 mov rcx,r14
 call .eq
 test eax,eax
 jz .fail
 %if %3 != 0
 cmp r10d,%3
 jne .fail
 %endif
 jmp %4
%%next:
%endmacro
 EXRKEY Channels,0,0,.channels
 EXRKEY Compression,1,1,.compression93
 EXRKEY Data,2,16,.data
 EXRKEY Display,3,16,.display
 EXRKEY Order,4,1,.order
 EXRKEY Aspect,5,4,.aspect
 EXRKEY Center,6,8,.attr
 EXRKEY Width,7,4,.attr
 jmp .attr
.channels:
 ; Accept exactly the standard B,G,R list, or just Y. Each channel is
 ; one character plus NUL followed by pixel type/pLinear/padding/sampling.
 cmp r10d,19
 je .gray
 cmp r10d,55
 jne .fail
 cmp word [r15], 'B'
 jne .fail
 cmp word [r15+18], 'G'
 jne .fail
 cmp word [r15+36], 'R'
 jne .fail
 mov ecx,3
 jmp .chcommon
.gray:
 cmp word [r15], 'Y'
 jne .fail
 mov ecx,1
.chcommon:
 mov [rbp-112],rcx
 mov eax,[r15+2]
 cmp eax,1
 jb .fail
 cmp eax,2
 ja .fail
 lea edx,[rax+rax]
 mov [rbp-104],rdx
.chloop:
 cmp [r15+2],eax
 jne .fail
 cmp dword [r15+6],1
 ja .fail
 cmp dword [r15+10],1
 jne .fail
 cmp dword [r15+14],1
 jne .fail
 add r15,18
 dec ecx
 jnz .chloop
 cmp byte [r15],0
 jne .fail
 jmp .attr
.compression93:
 movzx eax,byte [r15]
 cmp eax,0
 je .compok93
 cmp eax,2
 je .compok93
 cmp eax,3
 jne .fail
.compok93:
 mov [rbp-192],rax
 jmp .attr
.order:
 movzx eax,byte [r15]
 cmp eax,1
 ja .fail
 mov [rbp-264],rax
 jmp .attr
.aspect:
 cmp dword [r15],0x3f800000       ; only square pixels
 jne .fail
 jmp .attr
.data:
 mov [rbp-88],r15
 jmp .attr
.display:
 mov [rbp-96],r15
 jmp .attr
.headerdone:
 cmp dword [rbp-72],255
 jne .fail
 mov rdi,[rbp-88]
 mov rdx,[rbp-96]
 movdqu xmm0,[rdi]
 movdqu xmm1,[rdx]
 pcmpeqb xmm0,xmm1
 pmovmskb eax,xmm0
 cmp eax,65535
 jne .fail
%macro EXRDIM 3
 movsxd rax,dword [rdi+%1]
 movsxd rcx,dword [rdi+%2]
 sub rax,rcx
 inc rax
 cmp rax,1
 jb .fail
 cmp rax,32768
 ja .fail
 mov [rbp-%3],rax
%endmacro
 EXRDIM 8,0,120
 EXRDIM 12,4,128
 imul rax,[rbp-120]
 cmp rax,33554432
 ja .fail
 mov rdx,rax
 shl rax,2
 mov ecx,[rbp-120]
 mov [r12+INF_SRCW],ecx
 mov [r12+INF_OUTW],ecx
 mov ecx,[rbp-128]
 mov [r12+INF_SRCH],ecx
 mov [r12+INF_OUTH],ecx
 mov dword [r12+INF_FMT],'E'
 lea r14,[rsi+1]
 mov [rbp-136],r14
 mov eax,[rbp-128]
 mov edx,1
 cmp qword [rbp-192],3
 jne .blockcount93
 mov edx,16
 add eax,15
 shr eax,4
.blockcount93:
 mov [rbp-200],rdx
 mov [rbp-208],rax
 lea rsi,[r14+rax*8]
 cmp rsi,r13
 ja .fail
 mov [rbp-144],rsi
 mov rdx,[rbp-120]
 imul rdx,[rbp-104]
 mov [rbp-152],rdx
 imul rdx,[rbp-112]
 mov [rbp-160],rdx
 mov qword [r12+INF_WORKNEED],0
 cmp qword [rbp-192],0
 jne .validate93
 ; Preserve exact existing plain scanline path.
 lea rcx,[rdx+8]
 imul rcx,[rbp-128]
 mov rdx,r13
 sub rdx,rsi
 cmp rcx,rdx
 ja .fail
 jmp .outcheck93
.validate93:
 ; Validate every chunk boundary / coordinate before asking for output.
 ; Offset table is increasing in y; physical order follows lineOrder.
 mov rcx,r12
 mov rdx,[rbp-208]
 shl rdx,5
 call BudgetCharge
 test eax,eax
 jz .fail
 mov rax,[rbp-144]
 cmp qword [rbp-264],0
 je .boundary93
 mov rax,r13
.boundary93:
 mov [rbp-272],rax
 mov qword [rbp-216],0
.preflight93:
 mov rax,[rbp-216]
 call .chunkbounds93
 jc .fail
 mov rcx,[rbp-240]             ; payload start; chunk start - 8
 mov rdx,[rbp-248]
 add rdx,rcx                   ; end of chunk; already bounded
 sub rcx,8
 cmp qword [rbp-264],0
 jne .descending93
 cmp rcx,[rbp-272]
 jb .fail
 mov [rbp-272],rdx
 jmp .preflightnext93
.descending93:
 cmp rdx,[rbp-272]
 ja .fail
 mov [rbp-272],rcx
.preflightnext93:
 inc qword [rbp-216]
 mov rax,[rbp-216]
 cmp rax,[rbp-208]
 jb .preflight93
 ; One reusable work area: inflated (byte delta / shuffle), restored
 ; interleaved chunk, then 8192 bytes strict DEFLATE tables.
 mov rax,[rbp-200]
 cmp rax,[rbp-128]
 cmova rax,[rbp-128]
 imul rax,[rbp-160]
 add rax,15
 and rax,-16
 mov [rbp-256],rax             ; each buffer rounded up
 lea rax,[rax*2+8192]
 cmp rax,67108864
 ja .fail
 mov [r12+INF_WORKNEED],rax
.outcheck93:
 mov rax,[rbp-120]
 imul rax,[rbp-128]
 shl rax,2
 cmp rax,[r12+INF_OUTCAP]
 ja .grow
 cmp qword [r12+INF_OUTPTR],0
 je .grow
 cmp qword [rbp-192],0
 je .start93
 mov rax,[r12+INF_WORKNEED]
 cmp rax,[r12+INF_WORKSIZE]
 ja .workgrow93
 mov rax,[r12+INF_WORKPTR]
 test rax,rax
 jz .fail
 mov [rbp-288],rax
 add rax,[rbp-256]
 mov [rbp-296],rax
 add rax,[rbp-256]
 mov [rbp-280],rax
.start93:
 mov qword [rbp-168],0
 mov rcx,[r12+INF_OUTPTR]
 mov [rbp-176],rcx
 cmp qword [rbp-192],0
 je .row
 mov qword [rbp-216],0
 jmp .chunk93
.row:
 mov rcx,r12
 mov rdx,[rbp-120]
 add rdx,64
 call BudgetCharge
 test eax,eax
 jz .fail
 mov rax,[rbp-168]
 mov rdx,[rbp-136]
 mov rdx,[rdx+rax*8]
 mov rcx,r13
 sub rcx,rbx
 cmp rdx,rcx
 ja .fail
 lea rsi,[rbx+rdx]
 cmp rsi,[rbp-144]
 jb .fail
 mov rdx,[rbp-160]
 lea r14,[rsi+rdx+8]
 cmp r14,r13
 ja .fail
 cmp [rsi+4],edx
 jne .fail
 mov rcx,[rbp-88]
 add eax,[rcx+4]
 cmp eax,[rsi]
 jne .fail
 add rsi,8
.renderrow93:
 mov rdi,[rbp-176]
 mov r14,[rbp-120]
 mov eax,0xff000000
 mov rcx,r14
 rep stosd
 xor r11d,r11d
.channel:
 mov rdi,[rbp-176]
 add rdi,r11
 mov r14,[rbp-120]
 lea r15,[rel Exr76Transfer]
.pixel:
 cmp qword [rbp-104],2
 jne .float
 movzx eax,word [rsi]
 add rsi,2
 test eax,0x8000
 jnz .black
 cmp eax,0x7c00
 ja .black
 cmp eax,0x3c00
 jae .white
 cmp eax,0x0400
 jb .black                        ; subnormal half below 0.21 sRGB code
 shl eax,13
 add eax,0x38000000
 jmp .val
.float:
 mov eax,[rsi]
 add rsi,4
 test eax,eax
 js .black
 cmp eax,0x7f800000
 ja .black
 cmp eax,0x3f800000
 jae .white
.val:
 movd xmm0,eax
 mulss xmm0,[rel Exr76Scale]
 cvttss2si eax,xmm0
 movzx eax,byte [r15+rax]
 jmp .store
.black:
 xor eax,eax
 jmp .store
.white:
 mov eax,255
.store:
 mov [rdi],al
 cmp qword [rbp-112],1
 jne .notgray
 mov [rdi+1],al
 mov [rdi+2],al
.notgray:
 add rdi,4
 dec r14
 jnz .pixel
 inc r11
 cmp r11,[rbp-112]
 jb .channel
 mov rax,[rbp-120]
 shl rax,2
 add [rbp-176],rax
 inc qword [rbp-168]
 mov rax,[rbp-168]
 cmp qword [rbp-192],0
 jne .blockrowdone93
 cmp rax,[rbp-128]
 jb .row
 mov eax,1
 jmp .end
.blockrowdone93:
 dec qword [rbp-224]
 jnz .compressedrow93
 inc qword [rbp-216]
 cmp rax,[rbp-128]
 jb .chunk93
 mov eax,1
 jmp .end
.chunk93:
 mov rax,[rbp-216]
 call .chunkbounds93
 jc .fail
 mov rsi,[rbp-240]
 mov rdx,[rbp-248]
 cmp rdx,[rbp-232]
 je .compressedrow93            ; raw fallback when compression is not smaller
 cmp rdx,6
 jb .fail
 ; Strict RFC1950 stream: exact size, no trailing data, checksum.
 movzx eax,byte [rsi]
 shr eax,4
 cmp eax,7
 ja .fail
 sub rdx,4
 mov eax,[rsi+rdx]
 bswap eax
 mov [rbp-304],eax
 mov rcx,rsi
 mov r8,[rbp-288]
 mov r9,[rbp-232]
 mov rax,[rbp-280]
 mov [rsp+32],rax
 mov [rsp+40],r12
 call PcxPsdInflateStrict
 test eax,eax
 jz .fail
 ; Three vectorized bounded passes: 32 / 16 / 32-byte groups.
 ; Conservatively charge one unit for each raw byte (inflation charged
 ; independently). The existing deadline and upper budgets stay unchanged.
 mov rcx,r12
 mov rdx,[rbp-232]
 call BudgetCharge
 test eax,eax
 jz .fail
 ; Verify Adler32 before modifying any stream bytes.
 mov rcx,[rbp-288]
 mov rdx,[rbp-232]
 call Exr93Adler
 cmp eax,[rbp-304]
 jne .fail
 mov rcx,[rbp-288]
 mov rdx,[rbp-232]
 call Exr93Unpredict
 mov rcx,[rbp-288]
 mov rdx,[rbp-232]
 mov r8,[rbp-296]
 call Exr93Unshuffle
 mov rsi,[rbp-296]
.compressedrow93:
 mov rcx,r12
 mov rdx,[rbp-120]
 add rdx,64
 call BudgetCharge
 test eax,eax
 jz .fail
 jmp .renderrow93
.workgrow93:
 mov byte [r12+INF_DETAIL],17
 mov eax,3
 jmp .end
.grow:
 mov byte [r12+INF_DETAIL],16
 mov eax,2
 jmp .end
.fail:
 xor eax,eax
.end:
 add rsp,360
 pop r15
 pop r14
 pop r13
 pop r12
 pop rsi
 pop rdi
 pop rbx
 pop rbp
 ret
; Current block index in rax. Validate exact top y, compressed length
; (<= raw: equal means raw fallback), offset and non-overflowing end.
; All dimensions established by header; scratch is not touched here.
.chunkbounds93:
 cmp rax,[rbp-208]
 jae .badchunk93
 mov rdx,[rbp-136]
 mov rdx,[rdx+rax*8]
 mov rcx,r13
 sub rcx,rbx
 sub rcx,8
 jc .badchunk93
 cmp rdx,rcx
 ja .badchunk93
 lea rsi,[rbx+rdx]
 cmp rsi,[rbp-144]
 jb .badchunk93
 imul rax,[rbp-200]          ; index of first row
 mov rdx,[rbp-128]
 sub rdx,rax
 jbe .badchunk93
 cmp rdx,[rbp-200]
 cmova rdx,[rbp-200]
 mov [rbp-224],rdx
 imul rdx,[rbp-160]
 mov [rbp-232],rdx
 mov rcx,[rbp-88]
 add eax,[rcx+4]
 cmp eax,[rsi]
 jne .badchunk93
 mov ecx,[rsi+4]
 test ecx,ecx
 jz .badchunk93
 cmp rcx,rdx
 ja .badchunk93
 je .sizeok93                  ; exactly raw fallback, even if smaller than zlib header
 cmp rcx,6
 jb .badchunk93
.sizeok93:
 lea rsi,[rsi+8]
 mov rdx,r13
 sub rdx,rsi
 cmp rcx,rdx
 ja .badchunk93
 mov [rbp-240],rsi
 mov [rbp-248],rcx
 clc
 ret
.badchunk93:
 stc
 ret
.string:
 mov ecx,32
.scan:
 cmp rsi,r13
 jae .invalid
 mov al,[rsi]
 inc rsi
 test al,al
 jz .terminated
 dec ecx
 jnz .scan
.invalid:
 stc
 ret
.terminated:
 cmp ecx,32
 je .invalid
 clc
 ret
.eq:
 mov al,[rcx]
 cmp al,[rdx]
 jne .different
 inc rcx
 inc rdx
 test al,al
 jnz .eq
 mov eax,1
 ret
.different:
 xor eax,eax
 ret
%macro EXRATT 3
Exr76Name%1: db %2,0
Exr76Type%1: db %3,0
%endmacro
 EXRATT Channels,'channels','chlist'
 EXRATT Compression,'compression','compression'
 EXRATT Data,'dataWindow','box2i'
 EXRATT Display,'displayWindow','box2i'
 EXRATT Order,'lineOrder','lineOrder'
 EXRATT Aspect,'pixelAspectRatio','float'
 EXRATT Center,'screenWindowCenter','v2f'
 EXRATT Width,'screenWindowWidth','float'
align 4
Exr76Scale: dd 4095.0
Exr76Transfer:
%include "exr_srgb_v76.inc"

%include "exr_zip93_simd.inc"
