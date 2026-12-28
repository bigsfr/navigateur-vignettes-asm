#!/usr/bin/env python3
"""Actual NASM cache format and IO routines against POSIX Win32-ABI file shims.
No GUI, no Win32 runtime performance claim. Run with synthetic raw JXL fixtures."""
import argparse,pathlib as p,subprocess as s,tempfile,sys,re
ROOT=p.Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT/'tests/jxl'));import test_v56 as h
def main():
 ap=argparse.ArgumentParser();ap.add_argument('fixtures',nargs='+',type=p.Path);a=ap.parse_args()
 with tempfile.TemporaryDirectory() as td:
  t=p.Path(td); main=(ROOT/'main.asm').read_text();k=main[main.index('CacheKey:'):main.index('; CachePathKey(')]
  asm=h.HARNESS_ASM.replace('%include "jxl.inc"','%define JXL_DC_PREVIEW_EXPERIMENT 1\n%include "jxl_vardct_native.inc"\n%include "jxl.inc"').replace('section .note.GNU-stack noalloc noexec nowrite progbits','')
  asm+='\nsection .text\n%define ENTRY_SIZE 384\n%define E_THUMB 8\n%define E_PATH 32\n%define E_SIZE 16\n%define E_JOB_SIZE 292\n%define E_JOB_GEN 296\n%define E_ALPHA 300\n%define FILE_ATTRIBUTE_DIRECTORY 0x10\n%define INVALID_HANDLE_VALUE -1\n%define GENERIC_READ 0x80000000\n%define FILE_SHARE_READ 1\n%define OPEN_EXISTING 3\n'
  asm+='extern GetFileAttributesExA,GetFileAttributesA,CreateFileA,FindFirstFileA,FindNextFileA,FindClose,DeleteFileA,wsprintfA,GetFileType,GetFileSizeEx,ReadFile,CloseHandle,WriteFile,MoveFileExA,CachePathKey,ScratchBuf,IsExtIn,BgraToBitmap,cacheDir,szDCCacheLease,szDCCachePattern,szFmtCachePath,szExtJxl,dcCacheReady,dcCacheBytes,dcCacheLease,dcCacheHits,cacheHits,dcCacheInvalid,dcCacheStores,generation,thumbSize\n'
  asm+='global DCCacheStartup,DCCacheLoad,DCCacheStore,DCCachePack,DCCacheValidate,DCCacheReserve,DCCacheCRC,CacheKey\n%include "thumb_job.inc"\nThumbJobCurrent:\n mov edx,[generation]\n mov r8d,[thumbSize]\n jmp ThumbJobMatches\n'+k+'\n%include "jxl_dc_cache_io.inc"\nextern VirtualAlloc,VirtualFree\nglobal CacheAsyncPush,CacheAsyncTake,CacheAsyncRelease\n%include "cache_async.inc"\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
  normal=main[main.index('CacheLoad:'):main.index('; PruneCache')]
  render=int(re.search(r'^%define RENDER_VERSION (\d+)',main,re.M).group(1))
  asm+=f'\nsection .text\n%define CACHE_DISK_MAX 536870912\n%define RENDER_VERSION {render}\nextern cacheReady,cacheIndexReady,cacheIndexComplete,cacheDiskBytes,cacheStoreDisabled,cacheStoreFullLogged,cacheStores,cacheStoreFails,cacheStoreLogDone,szFmtCacheStoreFail,szCacheStoreDisabled,szFmtCacheFull,LogLine,LogFmt4,GetLastError,cacheIndexCount,szCacheStartupIncomplete92,szDCCacheStartupIncomplete92\nglobal CacheStore,CacheLoad,CacheNormalPackCRC\n'+normal
  index=main[main.index('CacheIndexSlot:'):main.index('; ------------------------------------------------------------ cache disque')];prune=main[main.index('PruneCache:'):main.index('%include "jxl_dc_cache_io.inc"',main.index('PruneCache:'))]
  asm+='\nsection .bss\n%define CACHE_INDEX_SIZE 262144\n%define CACHE_INDEX_MASK 262143\ncacheIndexKeys resq CACHE_INDEX_SIZE\ncacheIndexState resb CACHE_INDEX_SIZE\ncacheIndexBytes resd CACHE_INDEX_SIZE\nsection .text\nglobal CacheIndexInsert,CacheIndexRemove,PruneCache,cacheIndexKeys,cacheIndexState,cacheIndexBytes\nextern szFmtCachePattern,szFmtCacheLog,szFmtCacheIndex,LogFmt5\n'+index+prune
  (t/'cache.asm').write_text(asm)
  s.run(['nasm','-f','elf64','-I',str(ROOT)+'/',str(t/'cache.asm'),'-o',str(t/'cache.o')],check=True)
  s.run(['nasm','-f','win64','-I',str(ROOT)+'/',str(t/'cache.asm'),'-o',str(t/'cache.obj')],check=True)
  s.run(['cc','-O2','-Wall',str(ROOT/'tests/jxl/dc_cache/cache_probe.c'),str(t/'cache.o'),'-o',str(t/'cache')],check=True)
  for i,q in enumerate(a.fixtures):
   path=t/f'fixture-{i}.jxl';path.write_bytes(q.read_bytes());c=t/f'cache-{i}';c.mkdir();s.run([str(t/'cache'),str(path),str(c),'160' if '1080' in q.name else '256'],check=True)
if __name__=='__main__':main()
