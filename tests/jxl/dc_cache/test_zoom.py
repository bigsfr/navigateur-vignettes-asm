#!/usr/bin/env python3
"""Actual NASM zoom math, reuse gate and entry reset. No Windows GUI claim."""
import pathlib as p,subprocess as s,tempfile
ROOT=p.Path(__file__).resolve().parents[3]
with tempfile.TemporaryDirectory() as td:
 t=p.Path(td);main=(ROOT/'main.asm').read_text()
 assert 'call ThumbZoomCanReuse' in main and 'call ThumbZoomResetEntry' in main
 assert 'cmp dword [rbp-64],1\n    je .orddone' in main and 'call SpawnInventoryWorkers' in main
 assert 'call ThumbZoomAnchor' in main and 'call ThumbZoomScroll' in main
 assert 'mov dword [scanRefreshPending],1' in main and 'cmp dword [scanRefreshPending],0' in main
 assert 'cmp rax,[rbp-24]\n    jne .scanignored' in main and 'call ApplyScroll' in main
 asm='BITS 64\ndefault rel\n%define E_STATE 0\n%define E_THUMB 8\n%define E_JOB_SIZE 292\n%define E_JOB_GEN 296\nsection .text\nglobal ThumbZoomAnchor,ThumbZoomScroll,ThumbZoomResetEntry,ThumbZoomCanReuse\n%include "thumb_zoom.inc"\n%include "thumb_job.inc"\nglobal ThumbJobMatches\nglobal AnchorPair\nAnchorPair:\n sub rsp,40\n call ThumbZoomAnchor\n add rsp,40\n shl rdx,32\n or rax,rdx\n ret\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
 (t/'zoom.asm').write_text(asm)
 s.run(['nasm','-f','elf64','-I',str(ROOT)+'/',str(t/'zoom.asm'),'-o',str(t/'zoom.o')],check=True)
 s.run(['nasm','-f','win64','-I',str(ROOT)+'/',str(t/'zoom.asm'),'-o',str(t/'zoom.obj')],check=True)
 s.run(['cc','-O2',str(ROOT/'tests/jxl/dc_cache/zoom_probe.c'),str(t/'zoom.o'),'-o',str(t/'zoom')],check=True)
 s.run([str(t/'zoom')],check=True)
