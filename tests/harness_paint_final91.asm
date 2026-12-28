bits 64
default rel
%define ENTRY_SIZE 384
%define E_STATE 0
%define E_THUMB 8
%define E_JOB_SIZE 292
%define E_JOB_GEN 296
%define DECODE_ALL_MAX 1024
%define MAXENT 1048576
section .bss
%macro V 1
global %1
%1 resd 1
%endmacro
V closing
V scanLock
V scanQuiesce
V scanAppendActive
V scanInventoryReady
V zoomApplyGen
V scanReqAnchorValid
V activeDecode
V generation
V finalPaintGen
V scanGen
V uiScanDoneGen
V count
V queueCount
V visStart
V visEnd
V windowGen
V thumbSize
V scanThumbSize
V scrollY
V gridCols
V gridStartX
V doneCount
V failCount
V paintActive
alignb 8
global queueTicket,entries
queueTicket resq 1
entries resq 1
section .text
global PaintFinalSnapshot,PaintFinalMatch,PaintFinalMayRetry
%include "paint_final91.inc"
%ifidn __OUTPUT_FORMAT__,elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
