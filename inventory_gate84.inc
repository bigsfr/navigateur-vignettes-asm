; Inventaire V84 : une extension ambigue ne suffit pas a creer une vignette.
; Aucun decodeur, aucune execution, aucun ecriture de fichier dans ce filtre.
; Win64 ABI, seuls les registres volatils sont utilises outre rbp.
extern GetFileInformationByHandle
%include "kiss_cel92_header.inc"

; rcx=lowercase table string, edx=length. 1=by-signature, 2=SVG/HTML,
; 3=MAP/TEX/RDC: only definite text collisions excluded; unknown retained.
ScanAmbiguousExt84:
    xor eax,eax
    cmp edx,3
    je .three
    cmp edx,2
    jne .ret
    cmp word [rcx],'ps'
    sete al
.ret:
    ret
.three:
    mov edx,[rcx]               ; 3 chars plus the proven NUL
    cmp edx,'cel'
    jne .not_cel
    mov al,4                   ; exact independent KiSS color CEL
    ret
.not_cel:
    cmp edx,'svg'
    jne .not_svg
    mov al,2
    ret
.not_svg:
    cmp edx,'map'
    je .extra
    cmp edx,'tex'
    je .extra
    cmp edx,'rdc'
    jne .not_extra
.extra:
    mov al,3
    ret
.not_extra:
    cmp edx,'rst'
    je .yes
    cmp edx,'pdb'
    je .yes
    cmp edx,'mat'
    je .yes
    cmp edx,'raw'
    jne .ret
.yes:
    mov al,1
    ret

; rcx=filename, rdx=full path, r8=WIN32_FIND_DATAA.
; eax=original route (or N for a verified BMP header), or zero if excluded.
ScanRoute84:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rdx
    mov [rbp-16],r8
    call RouteForName
    mov rcx,[rbp-8]
    mov r8,[rbp-16]
    leave
    jmp ScanPrepared85

; RCX=path, R8=find data, EAX=route, EDX=kind. No shared scratch.
ScanPrepared85:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx
    mov [rbp-16],r8
    test eax,eax
    jz .return
    test edx,edx
    jz .return                  ; common path: no file open/stat/read
    mov [rbp-20],eax
    mov [rbp-52],edx
    mov rcx,[rbp-16]
    mov eax,[rcx]
    test eax,0x450               ; reparse point, directory or device
    jnz .unsafe
    test eax,0x441000            ; recall on open/data access, offline
    jnz .unknown
    mov eax,[rcx+28]
    shl rax,32
    mov edx,[rcx+32]
    or rax,rdx
    mov [rbp-32],rax
    cmp rax,8                   ; generic route needs >=8 bytes with these suffixes
    jae .open
    cmp dword [rbp-52],3
    je .unknown
    cmp dword [rbp-52],2        ; do not change tiny SVG behavior
    jne .excluded
    mov eax,[rbp-20]
    jmp .return
.open:
    mov rcx,[rbp-8]
    mov edx,0x80000000          ; GENERIC_READ
    mov r8d,7                   ; share read/write/delete; no locks on editors
    xor r9d,r9d
    mov qword [rsp+32],3        ; OPEN_EXISTING
    mov qword [rsp+40],0x300000 ; OPEN_REPARSE_POINT | OPEN_NO_RECALL, never follow leaf
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,-1
    je .unknown
    mov [rbp-40],rax
    call .state
    cmp eax,-1
    je .closeunsafe
    test eax,eax
    jz .closeunknown
    mov rax,[rbp-32]
    mov edx,32
    cmp rax,rdx
    cmova rax,rdx
    mov [rbp-44],eax
    mov r8d,eax
    mov rcx,[rbp-40]
    lea rdx,[rbp-96]            ; 32-byte prefix, separate from metadata
    lea r9,[rbp-48]
    mov qword [rsp+32],0
    call ReadFile
    test eax,eax
    jz .closeunknown
    mov eax,[rbp-48]
    cmp eax,[rbp-44]
    jne .closeunknown            ; race/short read: do not classify as not an image
    lea rcx,[rbp-96]
    mov edx,[rbp-48]
    cmp dword [rbp-52],2
    jne .by_magic
    call ScanObviousHtml84
    test eax,eax
    jnz .confirmreject
    mov eax,[rbp-20]             ; XML/UTF-16/comments/unknown: let normal SVG decoder decide
    jmp .acceptclose
.by_magic:
    mov r8,[rbp-32]
    cmp dword [rbp-52],4
    jne .ordinary_magic92
    call KissCelHeader92
    test eax,eax
    jz .confirmreject
    mov eax,[rbp-20]
    jmp .acceptclose
.ordinary_magic92:
    call ScanRasterMagic84
    test eax,eax
    jnz .acceptclose
    cmp dword [rbp-52],3
    jne .confirmreject
    lea rcx,[rbp-96]
    mov edx,[rbp-48]
    call ScanCertainText84       ; no signature: avoid over-interpreting .map/.tex/.rdc
    test eax,eax
    jz .closeunknown
.confirmreject:
    ; A negative decision hides an entry. Recheck the SAME open handle after
    ; the read: if the observed metadata changed, retain as indeterminate.
    call .state
    cmp eax,-1
    je .closeunsafe
    test eax,eax
    jz .closeunknown
    mov rcx,[rbp-40]
    call CloseHandle
    jmp .excluded
.acceptclose:
    mov [rbp-56],eax
    mov rcx,[rbp-40]
    call CloseHandle
    mov eax,[rbp-56]
    jmp .return
.closeunknown:
    mov rcx,[rbp-40]
    call CloseHandle
.unknown:
    lock inc dword [scanProbeUnknown84]
    mov eax,[rbp-20]             ; access error/offline/race: keep, report separately
    jmp .return
.closeunsafe:
    mov rcx,[rbp-40]
    call CloseHandle
.unsafe:
    lock inc dword [scanReparseCount]
    xor eax,eax
    jmp .return
.excluded:
    lock inc dword [scanProbeSkip84]
    xor eax,eax
.return:
    leave
    ret

; Private routine: shared ScanRoute84 frame; 32-byte shadow + alignment.
; Result 1=stable, 0=unknown/changed/offline, -1=unsafe object.
.state:
    sub rsp,40
    mov rcx,[rbp-40]
    lea rdx,[rbp-152]            ; 52-byte BY_HANDLE_FILE_INFORMATION
    call GetFileInformationByHandle
    add rsp,40
    test eax,eax
    jz .state0
    mov eax,[rbp-152]
    test eax,0x450
    jnz .stateminus
    test eax,0x441000
    jnz .state0
    mov rcx,[rbp-16]
    mov rax,[rbp-152+20]         ; last write time, UTC FILETIME
    cmp rax,[rcx+20]
    jne .state0
    mov eax,[rbp-152+32]         ; file size high/low
    shl rax,32
    mov edx,[rbp-152+36]
    or rax,rdx
    cmp rax,[rbp-32]
    sete al
    movzx eax,al
    ret
.stateminus:
    mov eax,-1
    ret
.state0:
    xor eax,eax
    ret

; rcx=prefix, edx=actual byte count (0..32), r8=full unsigned file length.
; Structural preselection only: existing decoders still perform full validation.
; Keep baseline by-signature image paths, including textual PNM/SVG/Radiance.
; Binary EPS must actually declare a TIFF extent, within the full file.
ScanRasterMagic84:
    cmp edx,8
    jb .no
    mov eax,[rcx]
    cmp ax,0x5a4d               ; MZ, never a bitmap
    je .no
    cmp ax,0x4d42               ; BM: dispatch via existing native BMP path
    je .bmp
    cmp ax,0xd8ff
    je .jpeg
    cmp eax,0x474e5089
    je .png
    cmp eax,'GIF8'
    je .gif
    cmp eax,0x002a4949
    je .tiffle
    cmp eax,0x2a004d4d
    je .tiffbe
    cmp eax,0xc6d3d0c5
    je .eps
    cmp eax,0x00010000
    je .icon
    cmp eax,0x00020000
    je .icon
    cmp eax,'RIFF'
    je .riff
    cmp eax,'FORM'
    je .iff
    cmp eax,'8BPS'
    je .yes
    cmp eax,'gimp'
    je .xcf
    cmp eax,'WIPF'
    je .yes
    cmp eax,'Sfff'
    je .yes
    cmp eax,20000630            ; OpenEXR
    je .yes
    cmp eax,'DDS '
    je .yes
    cmp eax,'icns'
    je .yes
    cmp eax,0x03525650          ; PVR
    je .yes
    cmp eax,0x58544bab          ; KTX / KTX2
    je .yes
    cmp eax,0x5ca1ab13          ; ASTC
    je .yes
    cmp eax,0x474e4d8a          ; MNG
    je .yes
    cmp eax,0x95a66a59          ; Sun raster
    je .yes
    cmp ax,0xda01               ; SGI
    je .yes
    cmp eax,'#PES'
    je .yes
    cmp ax,'#?'                 ; Radiance HDR
    je .yes
    cmp eax,'SAI-'
    je .sai
    cmp eax,'SZDD'
    je .yes
    cmp eax,'Pain'
    je .psp
    cmp eax,0x4fff51ff          ; JPEG 2000 bare codestream
    je .yes
    cmp dword [rcx+4],'jP  '
    je .yes
    cmp eax,0x0c000000
    je .jxlbox
.afterjxl:
    cmp byte [rcx],10           ; PCX. Newline by itself isn't an image.
    jne .notpcx
    cmp r8,128
    jb .notpcx
    cmp byte [rcx+1],5
    ja .notpcx
    cmp byte [rcx+2],1
    ja .notpcx
    movzx eax,byte [rcx+3]
    cmp eax,1
    je .yes
    cmp eax,2
    je .yes
    cmp eax,4
    je .yes
    cmp eax,8
    je .yes
.notpcx:
    mov eax,[rcx]
    and eax,0xffffff
    cmp eax,0xcb4d42            ; C64 generic signature (also starts BM)
    je .yes
    cmp byte [rcx],'P'
    jne .notpnm
    mov al,[rcx+1]
    sub al,'1'
    cmp al,6
    ja .notpnm
    mov al,[rcx+2]
    cmp al,'#'
    je .yes
    cmp al,' '
    je .yes
    cmp al,9
    je .yes
    cmp al,10
    je .yes
    cmp al,13
    je .yes
.notpnm:
    cmp edx,12
    jb .svg
    cmp dword [rcx+4],'ftyp'
    jne .svg
    mov eax,[rcx]
    bswap eax
    mov r9d,8
    cmp eax,1
    jne .ft_size
    cmp edx,24
    jb .no
    mov rax,[rcx+8]
    bswap rax
    mov r9d,16
.ft_size:
    lea r10,[r9+8]
    cmp rax,r10
    jb .no
    test al,3
    jnz .no
    cmp rax,r8
    ja .no
    cmp rax,rdx
    cmovb rdx,rax
    mov eax,[rcx+r9]
    cmp eax,'avif'
    je .yes
    cmp eax,'avis'
    je .yes
    cmp eax,'mif1'
    je .yes
    cmp eax,'jpeg'
    je .yes
    cmp eax,'miaf'
    je .yes
    cmp eax,'msf1'
    je .yes
    cmp eax,'heic'
    je .yes
    cmp eax,'heix'
    je .yes
    ; A non-image major brand can advertise AVIF as compatible.
    ; Existing parser uses AvifIsAvif on this same bounded prefix.
    ; Do not treat arbitrary MP4 ('isom' alone) as an image.
    mov r9,r10
.brands:
    lea eax,[r9+4]
    cmp eax,edx
    ja .no
    mov eax,[rcx+r9]
    cmp eax,'avif'
    je .yes
    cmp eax,'avis'
    je .yes
    add r9d,4
    jmp .brands
.svg:
    ; Mirror the by-content SVG route: first '<', then 'svg', in first 32.
    xor r9d,r9d
.lt:
    cmp r9d,edx
    jae .no
    mov al,[rcx+r9]
    inc r9d
    cmp al,'<'
    jne .lt
.findsvg:
    lea eax,[r9+2]
    cmp eax,edx
    jae .no
    cmp word [rcx+r9],'sv'
    jne .nextsvg
    cmp byte [rcx+r9+2],'g'
    je .yes
.nextsvg:
    inc r9d
    jmp .findsvg
.bmp:
    ; Native C64 signature is allowed as S; a plausible Windows BMP as N.
    cmp byte [rcx+2],0xcb
    jne .bmpheader
    ; Can collide with low size byte CB; actual BMP header takes priority.
    cmp edx,18
    jb .yes
    cmp dword [rcx+6],0
    jne .yes
.bmpheader:
    cmp edx,18
    jb .no
    mov eax,[rcx+10]
    cmp eax,14
    jb .bmpfallback
    cmp rax,r8
    jae .bmpfallback
    mov eax,[rcx+14]
    cmp eax,12
    je .bmpok
    cmp eax,40
    jb .bmpfallback
    cmp eax,124
    ja .bmpfallback
.bmpok:
    mov eax,'N'
    ret
.bmpfallback:
    cmp byte [rcx+2],0xcb
    je .yes
    jmp .no
.jpeg:
    cmp byte [rcx+2],0xff
    jne .no
    jmp .yes
.png:
    cmp dword [rcx+4],0x0a1a0a0d
    jne .no
    cmp edx,24
    jb .no
    cmp dword [rcx+12],'IHDR'
    jne .no
    cmp dword [rcx+16],0
    je .no
    cmp dword [rcx+20],0
    jne .yes
    jmp .no
.gif:
    cmp word [rcx+4],'7a'
    je .yes
    cmp word [rcx+4],'9a'
    je .yes
    jmp .no
.tiffle:
    mov eax,[rcx+4]
    jmp .ifd
.tiffbe:
    mov eax,[rcx+4]
    bswap eax
.ifd:
    cmp eax,8
    jb .no
    add rax,2
    cmp rax,r8
    jbe .yes
    jmp .no
.eps:
    cmp edx,30
    jb .no
    mov eax,[rcx+20]
    cmp eax,30
    jb .no
    mov r9d,[rcx+24]
    cmp r9d,8
    jb .no
    add rax,r9
    cmp rax,r8
    jbe .yes
    jmp .no
.icon:
    movzx eax,word [rcx+4]
    test eax,eax
    jz .no
    shl rax,4
    add rax,6
    cmp rax,r8
    jbe .yes
    jmp .no
.riff:
    cmp edx,12
    jb .no
    cmp dword [rcx+8],'WEBP'
    je .yes
    cmp dword [rcx+8],'ACON'
    je .yes
    jmp .no
.iff:
    cmp edx,12
    jb .no
    mov eax,[rcx+8]
    cmp eax,'DEEP'
    je .yes
    cmp eax,'ILBM'
    je .yes
    cmp eax,'PBM '
    je .yes
    cmp eax,'ACBM'
    je .yes
    cmp eax,'RGB8'
    je .yes
    cmp eax,'RGBN'
    je .yes
    cmp eax,'ANIM'
    je .yes
    jmp .no                     ; audio IFF is not a thumbnail
.xcf:
    cmp dword [rcx+4],' xcf'
    je .yes
    jmp .no
.sai:
    cmp dword [rcx+4],'CANV'
    je .yes
    jmp .no
.psp:
    cmp dword [rcx+4],'t Sh'
    je .yes
    jmp .no
.jxlbox:
    cmp edx,12
    jb .afterjxl
    cmp dword [rcx+4],'JXL '
    jne .afterjxl
    cmp dword [rcx+8],0x0a871a0d
    jne .afterjxl
.yes:
    mov eax,'S'
    ret
.no:
    xor eax,eax
    ret

; Negative-only SVG test. UTF-16, XML prologs/comments and incomplete text
; are passed unchanged. Only a leading standalone HTML root/doctype is
; excluded. No search in an SVG's contents (foreignObject may contain HTML).
ScanObviousHtml84:
    cmp edx,3
    jb .no
    cmp word [rcx],0xbbef
    jne .lead
    cmp byte [rcx+2],0xbf
    jne .lead
    add rcx,3
    sub edx,3
.lead:
    test edx,edx
    jz .no
    mov al,[rcx]
    cmp al,32
    je .step
    cmp al,9
    je .step
    cmp al,10
    je .step
    cmp al,13
    je .step
    jmp .start
.step:
    inc rcx
    dec edx
    jmp .lead
.start:
    cmp edx,6                  ; '<html>' incl terminating delimiter
    jb .no
    cmp byte [rcx],'<'
    jne .no
    inc rcx
    dec edx
    cmp byte [rcx],'!'
    jne .html
    cmp edx,13                 ; !doctype + space + html, delimiter checked below
    jb .no
    mov eax,[rcx]
    or eax,0x20202000
    cmp eax,'!doc'
    jne .no
    mov eax,[rcx+4]
    or eax,0x20202020
    cmp eax,'type'
    jne .no
    add rcx,8
    sub edx,8
    mov al,[rcx]
    cmp al,32
    je .space
    cmp al,9
    je .space
    cmp al,10
    je .space
    cmp al,13
    jne .no
.space:
    inc rcx
    dec edx
    cmp edx,5
    jb .no
    mov al,[rcx]
    cmp al,32
    je .space
    cmp al,9
    je .space
    cmp al,10
    je .space
    cmp al,13
    je .space
.html:
    cmp edx,5
    jb .no
    mov eax,[rcx]
    or eax,0x20202020
    cmp eax,'html'
    jne .no
    mov al,[rcx+4]
    cmp al,'>'
    je .yes
    cmp al,'/'
    je .yes
    cmp al,32
    je .yes
    cmp al,9
    je .yes
    cmp al,10
    je .yes
    cmp al,13
    je .yes
.no:
    xor eax,eax
    ret
.yes:
    mov eax,1
    ret

; For these three additional suffixes, only clear textual evidence is hidden.
; The tokens and bounded grammar below are not an attempt to decode a sidecar.
; rcx=prefix, edx=available (0..32) -> eax bool. Read only bytes in range.
ScanCertainText84:
    cmp edx,3
    jb .no
    cmp word [rcx],0xbbef
    jne .leading
    cmp byte [rcx+2],0xbf
    jne .leading
    add rcx,3
    sub edx,3
.leading:
    test edx,edx
    jz .no
    mov al,[rcx]
    cmp al,32
    je .advance
    cmp al,9
    je .advance
    cmp al,10
    je .advance
    cmp al,13
    jne .first
.advance:
    inc rcx
    dec edx
    jmp .leading
.first:
    cmp al,92                   ; TeX documentclass/usepackage commands
    je .tex
    cmp al,'{'
    je .map
    lea r9,[rel ScanRdcPrefix84]
    mov r10d,11
    call .match
    test eax,eax
    jz .no
    ; A real RDC sidecar starts with 'file format' ':' 'IDRISI ...'.
    call .ws
    cmp edx,1
    jb .no
    cmp byte [rcx],':'
    jne .no
    inc rcx
    dec edx
    call .ws
    lea r9,[rel ScanIdrisi84]
    mov r10d,6
    jmp .match
.tex:
    lea r9,[rel ScanTexDoc84]
    mov r10d,15                 ; includes backslash and mandatory opening brace
    push rcx
    push rdx
    call .match
    pop rdx
    pop rcx
    test eax,eax
    jnz .yes
    lea r9,[rel ScanTexUse84]
    mov r10d,12
    jmp .match
.map:
    inc rcx
    dec edx
    call .ws
    lea r9,[rel ScanVersion84]
    mov r10d,9
    call .match
    test eax,eax
    jz .no
    call .ws
    cmp edx,1
    jb .no
    cmp byte [rcx],':'
    jne .no
    inc rcx
    dec edx
    call .ws
    cmp edx,2
    jb .no
    cmp byte [rcx],'3'
    jne .no
    inc rcx
    dec edx
    call .ws
    cmp edx,1
    jb .no
    cmp byte [rcx],','
    jne .no
    inc rcx
    dec edx
    call .ws
    ; Require a source-map key (not merely arbitrary JSON with a version).
    push rcx
    push rdx
    lea r9,[rel ScanSources84]
    mov r10d,9
    call .match
    pop rdx
    pop rcx
    test eax,eax
    jnz .yes
    lea r9,[rel ScanMappings84]
    mov r10d,10
    jmp .match
.ws:
    test edx,edx
    jz .wsdone
    mov al,[rcx]
    cmp al,32
    je .nextwhite
    cmp al,9
    je .nextwhite
    cmp al,10
    je .nextwhite
    cmp al,13
    jne .wsdone
.nextwhite:
    inc rcx
    dec edx
    jmp .ws
.wsdone:
    ret
.match:
    cmp edx,r10d
    jb .no
    xor eax,eax
.mloop:
    mov r11b,[rcx+rax]
    cmp r11b,'A'
    jb .cmp
    cmp r11b,'Z'
    ja .cmp
    or r11b,32
.cmp:
    cmp r11b,[r9+rax]
    jne .no
    inc eax
    cmp eax,r10d
    jb .mloop
    add rcx,rax
    sub edx,eax
.yes:
    mov eax,1
    ret
.no:
    xor eax,eax
    ret
section .data
ScanTexDoc84 db 92,'documentclass{'
ScanTexUse84 db 92,'usepackage{'
ScanRdcPrefix84 db 'file format'
ScanIdrisi84 db 'idrisi'
ScanVersion84 db '"version"'
ScanSources84 db '"sources"'
ScanMappings84 db '"mappings"'
section .text
