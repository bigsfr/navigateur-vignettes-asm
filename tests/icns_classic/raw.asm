bits 64
default rel
global DecodeIcnsClassic
extern BudgetInit,BudgetCharge
%define INF_SRCW 0
%define INF_SRCH 4
%define INF_OUTW 8
%define INF_OUTH 12
%define INF_OUTPTR 16
%define INF_WORKPTR 24
%define INF_WORKSIZE 32
%define INF_SCALE 40
%define INF_FMT 44
%define INF_OUTCAP 48
%define INF_WORKNEED 56
%define INF_DETAIL 64
%include "icns_classic.inc"
section .note.GNU-stack noalloc noexec nowrite progbits
