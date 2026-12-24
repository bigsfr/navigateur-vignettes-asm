; ============================================================================
; securite.inc - revue externe securite (base v45, copie isolee)
; Double-clic : ShellExecuteA ne doit JAMAIS ouvrir un fichier dont
; l'extension (dernier point du dernier composant du chemin,
; insensible a la casse, points/espaces finaux ignores comme
; Windows, flux ADS apres ':' ignore) est executable ou script.
; Defense en profondeur : .scr a ete retire de formats.inc (un
; ecran de veille Windows est un executable PE), et cette garde
; bloque aussi toute extension dangereuse qui reapparaitrait
; dans la table des formats ou via un renommage. Le refus est
; journalise par l'appelant (szFmtBlockedOpen), ShellExecute
; n'est pas appele.
;
; Extensions bloquees (104) :
;   .scr .exe .com .bat .cmd .ps1 .psm1 .psd1
;   .psc1 .psc2 .msi .msp .mst .msix .appx .appxbundle
;   .msixbundle .dll .sys .drv .ocx .cpl .vbs .vbe
;   .js .jse .wsf .wsh .wsc .hta .jar .jnlp
;   .lnk .reg .inf .scf .url .pif .gadget .application
;   .xbap .diagcab .diagpack .msc .chm .hlp .ins .isp
;   .lib .mde .shb .vxd .ade .adp .bas .cer
;   .crt .der .fxp .hpj .its .ksh .mad .maf
;   .mam .maq .mar .mas .mau .mav .maw .mda
;   .mdb .mdt .mdw .mdz .ops .pl .pm .prf
;   .prg .pst .py .pyw .rb .scpt .sh .csh
;   .sfx .vb .ws .xnk .settingcontent-ms .search-ms .library-ms .workflow
;   .action .desktop .appimage .run .elf .so .dylib .apk
; Non bloquees volontairement car formats image de la table :
; .mag (PC-98 MAG), .mat, .pcd (Kodak Photo CD), .psd, .svg
; (ouvrir un SVG non fiable dans un navigateur peut executer
; du script : risque assume, documente au README).
; ============================================================================
section .data
blockedExtTable:
    db "scr",0
    db "exe",0
    db "com",0
    db "bat",0
    db "cmd",0
    db "ps1",0
    db "psm1",0
    db "psd1",0
    db "psc1",0
    db "psc2",0
    db "msi",0
    db "msp",0
    db "mst",0
    db "msix",0
    db "appx",0
    db "appxbundle",0
    db "msixbundle",0
    db "dll",0
    db "sys",0
    db "drv",0
    db "ocx",0
    db "cpl",0
    db "vbs",0
    db "vbe",0
    db "js",0
    db "jse",0
    db "wsf",0
    db "wsh",0
    db "wsc",0
    db "hta",0
    db "jar",0
    db "jnlp",0
    db "lnk",0
    db "reg",0
    db "inf",0
    db "scf",0
    db "url",0
    db "pif",0
    db "gadget",0
    db "application",0
    db "xbap",0
    db "diagcab",0
    db "diagpack",0
    db "msc",0
    db "chm",0
    db "hlp",0
    db "ins",0
    db "isp",0
    db "lib",0
    db "mde",0
    db "shb",0
    db "vxd",0
    db "ade",0
    db "adp",0
    db "bas",0
    db "cer",0
    db "crt",0
    db "der",0
    db "fxp",0
    db "hpj",0
    db "its",0
    db "ksh",0
    db "mad",0
    db "maf",0
    db "mam",0
    db "maq",0
    db "mar",0
    db "mas",0
    db "mau",0
    db "mav",0
    db "maw",0
    db "mda",0
    db "mdb",0
    db "mdt",0
    db "mdw",0
    db "mdz",0
    db "ops",0
    db "pl",0
    db "pm",0
    db "prf",0
    db "prg",0
    db "pst",0
    db "py",0
    db "pyw",0
    db "rb",0
    db "scpt",0
    db "sh",0
    db "csh",0
    db "sfx",0
    db "vb",0
    db "ws",0
    db "xnk",0
    db "settingcontent-ms",0
    db "search-ms",0
    db "library-ms",0
    db "workflow",0
    db "action",0
    db "desktop",0
    db "appimage",0
    db "run",0
    db "elf",0
    db "so",0
    db "dylib",0
    db "apk",0
    db 0                        ; fin de table (chaine vide)

section .text
; IsBlockedExtension(rcx=chemin ANSI) -> eax=1 bloque, 0 autorise.
; Fonction pure, aucun appel, registres caller-saved + rbx/r12/r13
; preserves. Borne : arret au premier octet nul du chemin.
IsBlockedExtension:
    push rbx
    push r12
    push r13
    mov rsi,rcx                 ; curseur
.scanend:
    cmp byte [rsi],0
    je .trim
    inc rsi
    jmp .scanend
.trim:                          ; Windows ignore points/espaces finaux
    cmp rsi,rcx
    je .allow
    movzx eax,byte [rsi-1]
    cmp al,'.'
    je .trim1
    cmp al,' '
    jne .lastdot
.trim1:
    dec rsi
    jmp .trim
.lastdot:
    mov r8,rsi                  ; fin effective (exclue)
    xor edx,edx                 ; dernier point apres dernier separateur
    mov rsi,rcx
.scan:
    cmp rsi,r8
    jae .have
    movzx eax,byte [rsi]
    cmp al,92                   ; antislash
    je .sep
    cmp al,'/'
    je .sep
    cmp al,'.'
    jne .next
    mov rdx,rsi
    jmp .next
.sep:
    xor edx,edx
.next:
    inc rsi
    jmp .scan
.have:
    test rdx,rdx
    jz .allow                   ; pas d'extension
    lea r12,[rdx+1]             ; debut extension
    mov r13,r8                  ; fin extension (exclue)
    mov rsi,r12
.ads:                           ; flux ADS nom.ext:flux -> ext seule
    cmp rsi,r13
    jae .len
    cmp byte [rsi],':'
    je .adsend
    inc rsi
    jmp .ads
.adsend:
    mov r13,rsi
.len:
    mov rax,r13
    sub rax,r12
    test rax,rax
    jz .allow
    cmp rax,24
    ja .allow                   ; plus longue bloquee : 17
    lea rdi,[blockedExtTable]
.entry:
    cmp byte [rdi],0
    je .allow                   ; fin de table : autorise
    mov rsi,r12                 ; curseur extension
    mov r10,rdi                 ; curseur entree table
.cmp:
    movzx eax,byte [r10]
    test al,al
    jz .cmpend
    cmp rsi,r13
    jae .nextentry
    movzx ebx,byte [rsi]
    cmp bl,'A'
    jb .lower1
    cmp bl,'Z'
    ja .lower1
    add bl,32                   ; insensible a la casse
.lower1:
    cmp al,bl
    jne .nextentry
    inc rsi
    inc r10
    jmp .cmp
.cmpend:
    cmp rsi,r13
    je .blocked                 ; egalite exacte de longueur
.nextentry:
    cmp byte [rdi],0
    je .adv
    inc rdi
    jmp .nextentry
.adv:
    inc rdi
    jmp .entry
.blocked:
    mov eax,1
    jmp .out
.allow:
    xor eax,eax
.out:
    pop r13
    pop r12
    pop rbx
    ret
