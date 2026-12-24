; ============================================================================
; dragdrop.inc - v38 : drag and drop OLE source, 100% assembleur maison.
;
; Jerome : glisser une vignette vers une autre application (Explorateur,
; navigateur, editeur...). Implementation COM ecrite a la main, aucune
; librairie de decodage : ole32.dll uniquement pour OleInitialize +
; DoDragDrop (la boucle modale OLE), shell32 deja present pour
; ShellExecute. Format propose : CF_HDROP (DROPFILES + chemin UTF-16,
; double zero final), effet DROPEFFECT_COPY uniquement (jamais de
; deplacement : le navigateur reste lecture seule). Selection simple
; existante => un seul fichier par drag.
;
; Objets COM statiques (un seul drag a la fois, thread UI) :
;   IDataObject  : GetData/QueryGetData CF_HDROP/TYMED_HGLOBAL,
;                  EnumFormatEtc (1 format), le reste E_NOTIMPL /
;                  OLE_E_ADVISENOTSUPPORTED. GetData DUPLIQUE le
;                  HGLOBAL a chaque appel : la cible possede sa copie,
;                  l'original reste a nous jusqu'a Release final.
;   IDropSource  : QueryContinueDrag (Echap => annulation, bouton
;                  relache => drop), GiveFeedback curseurs par defaut
;                  OLE (curseur copie, seul effet propose).
;   IEnumFORMATETC : alloue sur le tas, Clone independant.
; Refcounts atomiques (lock xadd) : la cible peut garder l'IDataObject
; apres le drop (drop asynchrone), le HGLOBAL ne meurt qu'au dernier
; Release.
; ============================================================================

%define CF_HDROP_ID 15
%define TYMED_HGLOBAL_ID 1
%define DVASPECT_CONTENT_ID 1
%define DROPEFFECT_COPY_ID 1
%define DRAG_THRESHOLD_PX 4
%define S_OK_ID 0
%define S_FALSE_ID 1
%define E_NOTIMPL_ID 0x80004001
%define E_NOINTERFACE_ID 0x80004002
%define E_POINTER_ID 0x80004003
%define E_OUTOFMEMORY_ID 0x8007000E
%define DV_E_FORMATETC_ID 0x80040064
%define DV_E_TYMED_ID 0x80040069
%define OLE_E_ADVISENOTSUPPORTED_ID 0x80040003
%define DRAGDROP_S_DROP_ID 0x00040100
%define DRAGDROP_S_CANCEL_ID 0x00040101
%define DRAGDROP_S_USEDEFAULTCURSORS_ID 0x00040102
%define DATA_S_SAMEFORMATETC_ID 0x00040130
%define GMEM_MOVEABLE_ID 0x0002
%define GMEM_ZEROINIT_ID 0x0040

section .data
align 8
; IID_IUnknown {00000000-0000-0000-C000-000000000046}
iidIUnknown dd 0x00000000
 dw 0x0000,0x0000
 db 0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46
; IID_IDataObject {0000010e-0000-0000-C000-000000000046}
iidIDataObject dd 0x0000010e
 dw 0x0000,0x0000
 db 0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46
; IID_IDropSource {00000121-0000-0000-C000-000000000046}
iidIDropSource dd 0x00000121
 dw 0x0000,0x0000
 db 0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46
; IID_IEnumFORMATETC {00000103-0000-0000-C000-000000000046}
iidIEnumFormatEtc dd 0x00000103
 dw 0x0000,0x0000
 db 0xC0,0x00,0x00,0x00,0x00,0x00,0x00,0x46

align 8
dataObjVtbl dq DataObj_QueryInterface, DataObj_AddRef, DataObj_Release
 dq DataObj_GetData, DataObj_GetDataHere, DataObj_QueryGetData
 dq DataObj_GetCanonicalFormatEtc, DataObj_SetData, DataObj_EnumFormatEtc
 dq DataObj_DAdvise, DataObj_DUnadvise, DataObj_EnumDAdvise
dropSrcVtbl dq DropSrc_QueryInterface, DropSrc_AddRef, DropSrc_Release
 dq DropSrc_QueryContinueDrag, DropSrc_GiveFeedback
enumFmtVtbl dq EnumFmt_QueryInterface, EnumFmt_AddRef, EnumFmt_Release
 dq EnumFmt_Next, EnumFmt_Skip, EnumFmt_Reset, EnumFmt_Clone

align 8
; IDataObject statique : vtbl, refcount, hGlobal HDROP, taille octets
dragDataObj dq dataObjVtbl
 dd 0,0
 dq 0
 dq 0
; IDropSource statique : vtbl, refcount
dragDropSrc dq dropSrcVtbl
 dd 0,0

szFmtDrag db "drag : debut fichier=%s effet propose=copie (CF_HDROP)",13,10,0
szFmtDragEnd db "drag : fin hr=0x%08X effet=0x%08X (0=aucun 1=copie, hr 40100=drop 40101=annule/Echap)",13,10,0
szDragOleFail db "drag : OleInitialize a echoue, drag and drop desactive pour la session",13,10,0
szDragBuildFail db "drag : ECHEC construction CF_HDROP, drag annule proprement",13,10,0

section .bss
dragCandidate resd 1            ; bouton enfonce sur une cellule, seuil pas franchi (post-v44 sans capture souris)
dragStartX resd 1
dragStartY resd 1
oleReady resd 1                 ; OleInitialize OK : drag autorise

section .text

; GuidEq(rcx=a, rdx=b) -> eax 1 si 16 octets egaux
GuidEq:
    mov rax,[rcx]
    cmp rax,[rdx]
    jne .no
    mov rax,[rcx+8]
    cmp rax,[rdx+8]
    jne .no
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; DragThresholdExceeded(ecx=dx, edx=dy) -> eax 1 si |dx|>4 ou |dy|>4.
; Fonction pure, testee au harnais. En dessous du seuil, clic simple,
; selection et double-clic restent intacts.
DragThresholdExceeded:
    mov eax,ecx
    test eax,eax
    jns .xpos
    neg eax
.xpos:
    cmp eax,DRAG_THRESHOLD_PX
    ja .yes
    mov eax,edx
    test eax,eax
    jns .ypos
    neg eax
.ypos:
    cmp eax,DRAG_THRESHOLD_PX
    ja .yes
    xor eax,eax
    ret
.yes:
    mov eax,1
    ret

; --- IDataObject -------------------------------------------------------------
DataObj_QueryInterface:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    test r8,r8
    jz .pointer
    mov qword [r8],0
    test rdx,rdx
    jz .pointer
    mov rcx,[rbp-16]
    lea rdx,[iidIUnknown]
    call GuidEq
    test eax,eax
    jnz .ok
    mov rcx,[rbp-16]
    lea rdx,[iidIDataObject]
    call GuidEq
    test eax,eax
    jz .noiface
.ok:
    mov rax,[rbp-8]
    mov rcx,[rbp-24]
    mov [rcx],rax
    mov rcx,[rbp-8]
    call DataObj_AddRef
    xor eax,eax
    leave
    ret
.noiface:
    mov eax,E_NOINTERFACE_ID
    leave
    ret
.pointer:
    mov eax,E_POINTER_ID
    leave
    ret

DataObj_AddRef:
    mov eax,1
    lock xadd [rcx+8],eax
    inc eax
    ret

DataObj_Release:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov eax,-1
    lock xadd [rcx+8],eax
    dec eax
    mov [rbp-16],rax
    test eax,eax
    jnz .done
    ; dernier Release : le HGLOBAL original meurt ici, pas avant
    mov rcx,[rbp-8]
    mov rcx,[rcx+16]
    test rcx,rcx
    jz .done
    call GlobalFree
    mov rax,[rbp-8]
    mov qword [rax+16],0
    mov qword [rax+24],0
.done:
    mov eax,[rbp-16]
    leave
    ret

; CheckFormatEtc(rcx=pFormatetc) -> eax S_OK / DV_E_*
CheckFormatEtc:
    test rcx,rcx
    jz .pointer
    cmp word [rcx],CF_HDROP_ID      ; cfFormat
    jne .format
    test dword [rcx+16],DVASPECT_CONTENT_ID ; dwAspect
    jz .format
    test dword [rcx+24],TYMED_HGLOBAL_ID    ; tymed
    jz .tymed
    xor eax,eax
    ret
.format:
    mov eax,DV_E_FORMATETC_ID
    ret
.tymed:
    mov eax,DV_E_TYMED_ID
    ret
.pointer:
    mov eax,E_POINTER_ID
    ret

DataObj_GetData:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx             ; this
    mov [rbp-16],rdx            ; pFormatetc
    mov [rbp-24],r8             ; pMedium
    test r8,r8
    jz .pointer
    mov dword [r8],0            ; tymed = TYMED_NULL tant que pas rempli
    mov qword [r8+8],0
    mov qword [r8+16],0
    mov rcx,[rbp-16]
    call CheckFormatEtc
    test eax,eax
    jnz .out
    mov rax,[rbp-8]
    cmp qword [rax+16],0
    je .format
    ; copie fraiche du HGLOBAL : la cible en devient proprietaire
    mov ecx,GMEM_MOVEABLE_ID|GMEM_ZEROINIT_ID
    mov rax,[rbp-8]
    mov rdx,[rax+24]
    call GlobalAlloc
    test rax,rax
    jz .oom
    mov [rbp-32],rax            ; nouveau hGlobal
    mov rcx,rax
    call GlobalLock
    test rax,rax
    jz .freefail
    mov [rbp-40],rax            ; dst
    mov rax,[rbp-8]
    mov rcx,[rax+16]
    call GlobalLock
    test rax,rax
    jz .unlockfail
    mov rsi,rax
    mov rdi,[rbp-40]
    mov rax,[rbp-8]
    mov rcx,[rax+24]
    rep movsb
    mov rax,[rbp-8]
    mov rcx,[rax+16]
    call GlobalUnlock
    mov rcx,[rbp-32]
    call GlobalUnlock
    mov rax,[rbp-24]
    mov dword [rax],TYMED_HGLOBAL_ID
    mov rcx,[rbp-32]
    mov [rax+8],rcx
    mov qword [rax+16],0        ; pUnkForRelease : NULL, GlobalFree par la cible
    xor eax,eax
    leave
    ret
.unlockfail:
    mov rcx,[rbp-32]
    call GlobalUnlock
.freefail:
    mov rcx,[rbp-32]
    call GlobalFree
.oom:
    mov eax,E_OUTOFMEMORY_ID
    leave
    ret
.format:
    mov eax,DV_E_FORMATETC_ID
    leave
    ret
.pointer:
    mov eax,E_POINTER_ID
    leave
    ret
.out:
    leave
    ret

DataObj_GetDataHere:
    mov eax,E_NOTIMPL_ID
    ret

DataObj_QueryGetData:
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov rcx,rdx
    call CheckFormatEtc
    leave
    ret

DataObj_GetCanonicalFormatEtc:
    ; meme format : copie et DATA_S_SAMEFORMATETC
    test rdx,rdx
    jz .pointer
    test r8,r8
    jz .pointer
    mov rax,[rdx]
    mov [r8],rax
    mov rax,[rdx+8]
    mov [r8+8],rax
    mov rax,[rdx+16]
    mov [r8+16],rax
    mov rax,[rdx+24]
    mov [r8+24],rax
    mov qword [r8+8],0          ; ptd = NULL
    mov eax,DATA_S_SAMEFORMATETC_ID
    ret
.pointer:
    mov eax,E_POINTER_ID
    ret

DataObj_SetData:
    mov eax,E_NOTIMPL_ID
    ret

DataObj_EnumFormatEtc:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rdx             ; dwDirection
    mov [rbp-16],r8             ; ppenum
    test r8,r8
    jz .pointer
    mov qword [r8],0
    cmp edx,1                   ; DATADIR_GET uniquement
    jne .notimpl
    call GetProcessHeap
    mov rcx,rax
    mov edx,HEAP_ZERO_MEMORY
    mov r8,32
    call HeapAlloc
    test rax,rax
    jz .oom
    lea rcx,[enumFmtVtbl]
    mov [rax],rcx
    mov dword [rax+8],1         ; refcount
    mov dword [rax+12],0        ; index
    mov rcx,[rbp-16]
    mov [rcx],rax
    xor eax,eax
    leave
    ret
.notimpl:
    mov eax,E_NOTIMPL_ID
    leave
    ret
.oom:
    mov eax,E_OUTOFMEMORY_ID
    leave
    ret
.pointer:
    mov eax,E_POINTER_ID
    ret

DataObj_DAdvise:
    mov eax,OLE_E_ADVISENOTSUPPORTED_ID
    ret

DataObj_DUnadvise:
    mov eax,E_NOTIMPL_ID
    ret

DataObj_EnumDAdvise:
    mov eax,OLE_E_ADVISENOTSUPPORTED_ID
    ret

; --- IEnumFORMATETC (tas, 32 octets : vtbl, ref, index) ----------------------
EnumFmt_QueryInterface:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    test r8,r8
    jz .pointer
    mov qword [r8],0
    test rdx,rdx
    jz .pointer
    mov rcx,[rbp-16]
    lea rdx,[iidIUnknown]
    call GuidEq
    test eax,eax
    jnz .ok
    mov rcx,[rbp-16]
    lea rdx,[iidIEnumFormatEtc]
    call GuidEq
    test eax,eax
    jz .noiface
.ok:
    mov rax,[rbp-8]
    mov rcx,[rbp-24]
    mov [rcx],rax
    mov rcx,[rbp-8]
    call EnumFmt_AddRef
    xor eax,eax
    leave
    ret
.noiface:
    mov eax,E_NOINTERFACE_ID
    leave
    ret
.pointer:
    mov eax,E_POINTER_ID
    ret

EnumFmt_AddRef:
    mov eax,1
    lock xadd [rcx+8],eax
    inc eax
    ret

EnumFmt_Release:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov eax,-1
    lock xadd [rcx+8],eax
    dec eax
    mov [rbp-16],rax
    test eax,eax
    jnz .done
    call GetProcessHeap
    mov rcx,rax
    xor edx,edx
    mov r8,[rbp-8]
    call HeapFree
.done:
    mov eax,[rbp-16]
    leave
    ret

; EnumFmt_Next(this, celt, rgelt, pceltFetched) : 1 seul format CF_HDROP
EnumFmt_Next:
    test r8,r8
    jz .pointer
    cmp dword [rcx+12],0
    jne .empty
    test edx,edx
    jz .empty
    mov word [r8],CF_HDROP_ID   ; cfFormat
    mov word [r8+2],0
    mov dword [r8+4],0
    mov qword [r8+8],0          ; ptd
    mov dword [r8+16],DVASPECT_CONTENT_ID
    mov dword [r8+20],-1        ; lindex
    mov dword [r8+24],TYMED_HGLOBAL_ID
    mov dword [r8+28],0
    mov dword [rcx+12],1
    test r9,r9
    jz .fetchedone
    mov dword [r9],1
.fetchedone:
    cmp edx,1
    je .ok
    mov eax,S_FALSE_ID          ; demande >1, un seul fourni
    ret
.ok:
    xor eax,eax
    ret
.empty:
    test r9,r9
    jz .empty2
    mov dword [r9],0
.empty2:
    mov eax,S_FALSE_ID
    ret
.pointer:
    mov eax,E_POINTER_ID
    ret

EnumFmt_Skip:
    cmp dword [rcx+12],0
    jne .false
    test edx,edx
    jz .ok
    mov dword [rcx+12],1
    cmp edx,1
    je .ok
.false:
    mov eax,S_FALSE_ID
    ret
.ok:
    xor eax,eax
    ret

EnumFmt_Reset:
    mov dword [rcx+12],0
    xor eax,eax
    ret

EnumFmt_Clone:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    test rdx,rdx
    jz .pointer
    mov qword [rdx],0
    call GetProcessHeap
    mov rcx,rax
    mov edx,HEAP_ZERO_MEMORY
    mov r8,32
    call HeapAlloc
    test rax,rax
    jz .oom
    lea rcx,[enumFmtVtbl]
    mov [rax],rcx
    mov dword [rax+8],1
    mov rcx,[rbp-8]
    mov ecx,[rcx+12]
    mov [rax+12],ecx
    mov rcx,[rbp-16]
    mov [rcx],rax
    xor eax,eax
    leave
    ret
.oom:
    mov eax,E_OUTOFMEMORY_ID
    leave
    ret
.pointer:
    mov eax,E_POINTER_ID
    ret

; --- IDropSource ---------------------------------------------------------------
DropSrc_QueryInterface:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    test r8,r8
    jz .pointer
    mov qword [r8],0
    test rdx,rdx
    jz .pointer
    mov rcx,[rbp-16]
    lea rdx,[iidIUnknown]
    call GuidEq
    test eax,eax
    jnz .ok
    mov rcx,[rbp-16]
    lea rdx,[iidIDropSource]
    call GuidEq
    test eax,eax
    jz .noiface
.ok:
    mov rax,[rbp-8]
    mov rcx,[rbp-24]
    mov [rcx],rax
    mov rcx,[rbp-8]
    call DropSrc_AddRef
    xor eax,eax
    leave
    ret
.noiface:
    mov eax,E_NOINTERFACE_ID
    leave
    ret
.pointer:
    mov eax,E_POINTER_ID
    ret

DropSrc_AddRef:
    mov eax,1
    lock xadd [rcx+8],eax
    inc eax
    ret

DropSrc_Release:
    mov eax,-1
    lock xadd [rcx+8],eax
    dec eax
    ret

; QueryContinueDrag(this, fEscapePressed, grfKeyState)
DropSrc_QueryContinueDrag:
    test edx,edx
    jnz .cancel                 ; Echap : annulation
    test r8d,1                  ; MK_LBUTTON encore enfonce ?
    jz .drop                    ; relache : drop
    xor eax,eax                 ; S_OK : continuer
    ret
.drop:
    mov eax,DRAGDROP_S_DROP_ID
    ret
.cancel:
    mov eax,DRAGDROP_S_CANCEL_ID
    ret

; GiveFeedback(this, dwEffect) : curseurs OLE par defaut (copie)
DropSrc_GiveFeedback:
    mov eax,DRAGDROP_S_USEDEFAULTCURSORS_ID
    ret

; --- Construction CF_HDROP -----------------------------------------------------
; BuildHDrop(rcx=chemin ANSI) -> rax hGlobal (0 si echec), taille dans
; dragDataObj+24. DROPFILES(20) + chemin UTF-16 + zero + zero final.
BuildHDrop:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx
    ; longueur UTF-16 (zero final inclus) via CP_ACP
    xor ecx,ecx                 ; CP_ACP
    xor edx,edx
    mov r8,[rbp-8]
    mov r9,-1
    mov qword [rsp+32],0
    mov qword [rsp+40],0
    call MultiByteToWideChar
    test eax,eax
    jle .fail
    mov [rbp-16],rax            ; caracteres, zero final inclus
    lea rdx,[rax*2+22]          ; 20 DROPFILES + chemin + zero supplementaire
    mov [rbp-24],rdx
    mov ecx,GMEM_MOVEABLE_ID|GMEM_ZEROINIT_ID
    call GlobalAlloc
    test rax,rax
    jz .fail
    mov [rbp-32],rax
    mov rcx,rax
    call GlobalLock
    test rax,rax
    jz .freefail
    mov [rbp-40],rax
    mov dword [rax],20          ; pFiles : offset de la liste
    mov qword [rax+4],0         ; pt
    mov dword [rax+12],0        ; fNC
    mov dword [rax+16],1        ; fWide = UTF-16
    xor ecx,ecx
    xor edx,edx
    mov r8,[rbp-8]
    mov r9,-1
    mov rax,[rbp-40]
    add rax,20
    mov [rsp+32],rax
    mov rax,[rbp-16]
    mov [rsp+40],rax
    call MultiByteToWideChar
    cmp rax,[rbp-16]
    jne .unlockfail
    ; zero final supplementaire deja a 0 (GMEM_ZEROINIT)
    mov rcx,[rbp-32]
    call GlobalUnlock
    mov rax,[rbp-24]
    lea rcx,[dragDataObj]
    mov [rcx+24],rax
    mov rax,[rbp-32]
    leave
    ret
.unlockfail:
    mov rcx,[rbp-32]
    call GlobalUnlock
.freefail:
    mov rcx,[rbp-32]
    call GlobalFree
.fail:
    xor eax,eax
    leave
    ret

; --- Lancement du drag (thread UI uniquement) ----------------------------------
; StartDrag : fichier de selIndex, effet copie uniquement, boucle modale
; DoDragDrop. Appele apres franchissement du seuil intra-fenetre ;
; l'application ne pose aucune capture souris (post-v44), OLE gere la
; sienne pendant sa boucle modale.
StartDrag:
    push rbp
    mov rbp,rsp
    sub rsp,96
    cmp dword [oleReady],0
    je .done
    cmp dword [scanQuiesce],0
    jne .done
    mov eax,[selIndex]
    cmp eax,0
    jl .done
    cmp eax,[count]
    jae .done
    imul rax,ENTRY_SIZE
    lea rcx,[entries]
    add rcx,rax
    lea rax,[rcx+E_PATH]
    mov [rbp-8],rax             ; chemin du fichier selectionne
    ; copie du chemin : entries peut etre reutilise si un scan demarre
    ; pendant la boucle modale DoDragDrop (messages pompes par OLE)
    ; copie dans dragPath statique
    lea rcx,[dragPath]
    mov rdx,[rbp-8]
    call lstrcpyA
    lea rcx,[dragPath]
    call BuildHDrop
    test rax,rax
    jnz .built
    lea rcx,[szDragBuildFail]
    call LogLine
    jmp .done
.built:
    lea rcx,[dragDataObj]
    mov [rcx+16],rax
    mov dword [rcx+8],1         ; notre reference
    lea rcx,[dragDropSrc]
    mov dword [rcx+8],1
    lea rcx,[szFmtDrag]
    lea rdx,[dragPath]
    call LogFmt2
    mov dword [rbp-16],0        ; dwEffect recu
    lea rcx,[dragDataObj]
    lea rdx,[dragDropSrc]
    mov r8d,DROPEFFECT_COPY_ID  ; copie uniquement, jamais deplacement
    lea r9,[rbp-16]
    call DoDragDrop
    mov [rbp-24],rax            ; hr
    lea rcx,[szFmtDragEnd]
    mov edx,[rbp-24]
    mov r8d,[rbp-16]
    call LogFmt2
    lea rcx,[dragDataObj]
    call DataObj_Release        ; libere le HGLOBAL si la cible a fini
    lea rcx,[dragDropSrc]
    call DropSrc_Release
.done:
    leave
    ret

section .bss
dragPath resb 360               ; copie du chemin pendant DoDragDrop
section .text
