#!/usr/bin/env python3
"""Real queue and producer routines, simulated UI/Win32 APIs. No GUI claim."""
import pathlib as P, tempfile, subprocess as S, struct, zlib
ROOT=P.Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as td:
 t=P.Path(td); src=(ROOT/'main.asm').read_text();code=src[src.index('%include "inventory.inc"'):src.index('; ------------------------------------------------------------ vignettes',src.index('ScanDir:'))]+src[src.index('WindowBounds:'):src.index('%include "resident_wake.inc"',src.index('WindowBounds:'))]+'\nWorkerWakeAll: ret\n'
 defs='\n'.join(x for x in src.splitlines() if x.startswith('%define ') and x.split()[1] in {'MAXENT','ENTRY_SIZE','INVENTORY_BATCH','INVENTORY_DEPTH','FILE_ATTRIBUTE_REPARSE_POINT','FILE_ATTRIBUTE_DIRECTORY','INVALID_HANDLE_VALUE','MEM_RESERVE','MEM_COMMIT','PAGE_READWRITE','E_STATE','E_ROUTE','E_SIZE','E_PATH','WM_APP_SCAN_DONE','DECODE_ALL_MAX','WINDOW_MAX'})
 asm='BITS 64\ndefault rel\n'+defs+'\nsection .text\nglobal AddFile,ScanDir,InventoryEnsureEntry,InventoryCopySelectedPath,WindowBounds,ClaimQueueIndex,PublishQueueBounds\nextern paintActive,scanQuiesce,selIndex,entries,entryCommitted,inventoryAllocFailed,count,generation,scanGen,droppedCount,scanMtime,hwndMain,longPathCount,scanUnicodeCount,scanReparseCount,scanDirErrorCount,scanDepthCount,seenCount,dirCount,firstName,szDot,szDotDot,szFmtScanErr,queueCount,queueTicket,visStart,visEnd,windowGen\nextern VirtualAlloc,lstrcpynA,lstrlenA,lstrcmpiA,FindFirstFileA,FindNextFileA,FindClose,GetLastError,GetFileAttributesA,ScanRoute84,PostMessageA,LogFmt2\n%include "tests/inventory/stage_common85.inc"\n'+code+'\nglobal DecodePngNative\n%include "decoders.inc"\n%include "jpeg-perf-v42.inc"\n%include "jpeg-perf-v43.inc"\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
 (t/'queue.asm').write_text(asm);S.run(['nasm','-f','elf64','-I',str(ROOT)+'/',str(t/'queue.asm'),'-o',str(t/'queue.o')],check=True)
 S.run(['cc','-O2','-Wall','-pthread',str(ROOT/'tests/inventory/progressive_probe.c'),str(t/'queue.o'),'-o',str(t/'probe')],check=True);
 def chunk(tag, data):return struct.pack('>I',len(data))+tag+data+struct.pack('>I',zlib.crc32(tag+data))
 png=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',8,8,8,2,0,0,0))+chunk(b'IDAT',zlib.compress((b'\0'+b'\xff\0\0'*8)*8))+chunk(b'IEND',b'')
 (t/'red.png').write_bytes(png);S.run([str(t/'probe'),str(t/'red.png')],check=True)
 # Actual main call sites must publish before finishing inventory, tag notices,
 # preserve snapshot while workers consume, and reject stale notices.
 assert 'call SpawnInventoryWorkers\n    mov dword [scanQuiesce],0\n    lea rcx,[rbp-400]' in src
 assert 'cmp dword [scanAppendActive],0\n    jne .wait' in src
 assert 'mov [queueCount],eax ; count and visible bounds covered by odd ticket' in src
 assert 'cmp rax,[rbp-24]\n    jne .scanignored' in src
 assert 'cmp eax,1\n    je .notify' in src
