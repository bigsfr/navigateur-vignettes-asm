bits 64
default rel
global TreeStart88,TreeCancel88,TreeConsume88,tree88Workers,tree88Slots,tree88Sequence
extern hwndTree,hwndMain,closing,szDot,szDotDot,szFmtExpand
extern SendMessageA,lstrlenA,GetProcessHeap,HeapAlloc,lstrcpynA
extern CreateThread,CloseHandle,HeapFree,PostMessageA,Sleep
extern FindFirstFileA,FindNextFileA,FindClose,GetLastError,lstrcmpiA
extern TreeDummyWithText88,TreeDummy,TreeInsert,LogFmt2,InvalidateRect
%define WM_APP_TREE_BATCH88 0x8004
%define TVM_GETNEXTITEM 0x110A
%define TVM_DELETEITEM 0x1101
%define TVGN_CHILD 4
%define TVIF_PARAM 4
%define HEAP_ZERO_MEMORY 8
%define FILE_ATTRIBUTE_DIRECTORY 0x10
%include "tree_async88.inc"
section .note.GNU-stack noalloc noexec nowrite progbits
