#!/usr/bin/env python3
"""Execute real cache startup routines against deterministic enumeration faults."""
from pathlib import Path as P
import os,subprocess as S,tempfile
R=P(__file__).resolve().parents[2];s=(R/'main.asm').read_text();dc=(R/'jxl_dc_cache_io.inc').read_text();a=s[s.index('ParseCacheName:'):s.index('; ------------------------------------------------------------ cache disque')];b=s[s.index('PruneCache:'):s.index('%include "jxl_dc_cache_io.inc"',s.index('PruneCache:'))];c=dc[dc.index('DCCacheNameKind:'):dc.index('; Reserve bytes exactly')]
code='''bits 64
default rel
%define FILE_ATTRIBUTE_DIRECTORY 0x10
%define DC_CACHE_ATTR_REPARSE 0x400
%define INVALID_HANDLE_VALUE -1
%define DC_CACHE_OPEN_REPARSE 0x00200000
%define DCCH_SIZE 352
%define DCCH_MAX (352+256*256*4)
%define DC_CACHE_MAX (128*1024*1024)
%define CACHE_INDEX_SIZE 262144
extern GetFileAttributesA,CreateFileA,FindFirstFileA,FindNextFileA,FindClose,GetLastError,CloseHandle,DeleteFileA,wsprintfA,DCCachePath,CacheIndexInsert,CacheIndexRemove,LogLine,LogFmt4,LogFmt5
extern cacheDir,cacheIndexComplete,cacheIndexReady,cacheStoreDisabled,cacheDiskBytes,cacheIndexCount,dcCacheReady,dcCacheLease,dcCacheBytes
extern szFmtCachePattern,szFmtCachePath,szFmtCacheLog,szFmtCacheIndex,szCacheStartupIncomplete92,szDCCacheStartupIncomplete92,szDCCacheLease,szDCCachePattern
section .text
global PruneCache,DCCacheStartup
'''+a+b+c+'\nsection .note.GNU-stack noalloc noexec nowrite progbits\n'
with tempfile.TemporaryDirectory(prefix='startup92-') as name:
 d=P(name);(d/'test.asm').write_text(code);nasm=os.environ.get('NASM','nasm')
 S.run([nasm,'-f','elf64',str(d/'test.asm'),'-o',str(d/'test.o')],check=True)
 S.run([nasm,'-f','win64',str(d/'test.asm'),'-o',str(d/'test.obj')],check=True)
 S.run(['cc','-O2','-Wall','-Wextra','-Werror','-no-pie',str(P(__file__).with_name('faults.c')),str(d/'test.o'),'-o',str(d/'test')],check=True)
 S.run([str(d/'test')],check=True)
