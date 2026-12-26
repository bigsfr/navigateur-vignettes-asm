#!/usr/bin/env python3
"""Exercise actual NASM AddFile/ScanDir/arena under Win64 ABI POSIX shims."""
import pathlib as P, tempfile, subprocess as S, os
ROOT=P.Path(__file__).resolve().parents[2]
def run(c):S.run(c,check=True)
with tempfile.TemporaryDirectory() as td:
 t=P.Path(td); src=(ROOT/'main.asm').read_text();code=src[src.index('%include "inventory.inc"'):src.index('; ------------------------------------------------------------ vignettes',src.index('ScanDir:'))]
 defs='\n'.join(x for x in src.splitlines() if x.startswith('%define ') and x.split()[1] in {'MAXENT','ENTRY_SIZE','INVENTORY_BATCH','INVENTORY_DEPTH','FILE_ATTRIBUTE_REPARSE_POINT','FILE_ATTRIBUTE_DIRECTORY','INVALID_HANDLE_VALUE','MEM_RESERVE','MEM_COMMIT','PAGE_READWRITE','E_STATE','E_ROUTE','E_SIZE','E_PATH','WM_APP_SCAN_DONE'})
 asm='BITS 64\ndefault rel\n'+defs+'\nsection .text\nglobal AddFile,ScanDir,InventoryEnsureEntry,InventoryCopySelectedPath\nextern paintActive,scanQuiesce,selIndex,entries,entryCommitted,inventoryAllocFailed,count,generation,scanGen,droppedCount,scanMtime,hwndMain,longPathCount,scanUnicodeCount,scanReparseCount,scanDirErrorCount,scanDepthCount,seenCount,dirCount,firstName,szDot,szDotDot,szFmtScanErr\nextern VirtualAlloc,lstrcpynA,lstrlenA,lstrcmpiA,FindFirstFileA,FindNextFileA,FindClose,GetLastError,GetFileAttributesA,ScanRoute84,PostMessageA,LogFmt2\n%include "tests/inventory/stage_common85.inc"\n'+code+'\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
 (t/'inventory.asm').write_text(asm);run(['nasm','-f','elf64','-I',str(ROOT)+'/',str(t/'inventory.asm'),'-o',str(t/'inventory.o')]);run(['nasm','-f','win64','-I',str(ROOT)+'/',str(t/'inventory.asm'),'-o',str(t/'inventory.obj')]);run(['cc','-O2','-Wall',str(ROOT/'tests/inventory/inventory_probe.c'),str(t/'inventory.o'),'-o',str(t/'probe')])
 # 19,008 real zero-byte synthetic files in 96 directories, plus flat images.
 root=t/'tree';root.mkdir();(root/'root.bmp').touch();(root/'skip.txt').touch()
 for i in range(96):
  d=root/f'{i:03}';d.mkdir()
  for j in range(198):(d/f'{j:03}.bmp').touch()
 (root/'loop').symlink_to(root,target_is_directory=True);(root/'file-link.bmp').symlink_to(root/'root.bmp');(root/'denied').mkdir();(root/'denied'/'hidden.bmp').touch();(root/'bad?name.bmp').touch()
 d=root/('a'*230);d.mkdir();(d/('b'*40+'.bmp')).touch()
 run([str(t/'probe'),str(root)])
