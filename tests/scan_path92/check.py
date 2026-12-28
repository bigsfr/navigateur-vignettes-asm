#!/usr/bin/env python3
"""Actual full ScanDir metadata-only shim, V91/V92 exact order and A/B.
Also uses the existing real-file POSIX inventory gate for CEL and regressions.
"""
from pathlib import Path as P
import os,subprocess as S,tempfile,statistics,re,struct,sys,importlib.util
R=P(__file__).resolve().parents[2];H=P(__file__).resolve().parent
B=P(sys.argv[1]).resolve() if len(sys.argv)>1 else R
nasm=os.environ.get('NASM','nasm')
def symbols(obj,*flags):return {l.split()[-1] for l in S.check_output(['nm',*flags,str(obj)],text=True).splitlines() if l.strip()}
def link(obj,c,out,d):
 cc=d/(out.name+'.o');S.run(['cc','-O2','-pthread','-c',str(c),'-o',str(cc)],check=True)
 st=d/(out.name+'.c');st.write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fprintf(stderr,"unexpected Win32 call {n}\\n");abort();}}' for n in sorted(symbols(obj,'-u')-symbols(cc,'--defined-only'))));S.run(['cc','-O2','-pthread','-no-pie',str(cc),str(st),str(obj),'-o',str(out)],check=True)
def build(base,d):
 d.mkdir();a=d/'app.asm';a.write_text('global ScanDir,entries,count,seenCount,dirCount,entryCommitted,scanReparseCount,scanDirErrorCount,scanDepthCount,longPathCount,scanUnicodeCount,scanProbeSkip84,scanProbeUnknown84,ScanRasterMagic84,ScanObviousHtml84,ScanCertainText84\n%include "tests/profile/probe.asm"\n');o=d/'app.o';S.run([nasm,'-f','elf64','-I',str(base)+'/',str(a),'-o',str(o)],cwd=base,check=True);link(o,H/'probe.c',d/'paths',d);return o
with tempfile.TemporaryDirectory(prefix='scan92-') as name:
 d=P(name);a=d/'base';b=d/'candidate';build(B,a);obj=build(R,b);rows={0:[],1:[]};first=[];hash0=None
 for k in range(5):
  for i,t in enumerate((a,b) if k%2==0 else (b,a)):
   idx=int(t==b);q=S.check_output([str(t/'paths')]+(['candidate'] if idx else []),text=True);pp=[l.split() for l in q.splitlines() if l.startswith('PATH ')];rr=[l.split() for l in q.splitlines() if l.startswith('BENCH ')];assert len(pp)==2 and len(rr)==8
   if hash0 is None:hash0=([x[1:8] for x in pp],[(x[2],x[3],x[4]) for x in rr])
   assert hash0==([x[1:8] for x in pp],[(x[2],x[3],x[4]) for x in rr]);rows[idx].extend(float(x[1]) for x in rr[1:]);print('V92' if idx else 'V91','round',k,'median CPU ms',round(statistics.median(float(x[1]) for x in rr[1:]),3),'lstrlen/lstrcpyn',rr[-1][-2:],flush=True)
 print('40k metadata rows, exact ordered entries and counters; CPU medians',*[round(statistics.median(rows[i]),3) for i in (0,1)])
 # Actual ScanDir, real POSIX FindFirst/Next, strict CEL gate plus previous corpus.
 link(obj,R/'tests/inventory_gate84/gate.c',b/'gate',b)
 spec=importlib.util.spec_from_file_location('gate84',R/'tests/inventory_gate84/test_scan_gate84.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m);root=d/'fixture';root.mkdir();expected,rejected,top=m.data(root)
 for mode,want in [('flat',expected&top),('rec',expected)]:
  p,names=m.execute(b/'gate',root,mode);assert names==want;print('prior inventory',mode,'accepted',len(names),'PASS')
 cel=d/'cel';cel.mkdir();good=struct.pack('<4sBBH4H16x',b'KiSS',0x21,32,0,8,8,5,7)+bytes((128,128,128,255))*64;cases={'ok-kiss.cel':good,'ok-kiss-gimp.CEL':good[:4]+b'\x20'+good[5:],'bad-other.cel':b'NOTCEL'+bytes(64),'bad-truncated.cel':good[:-1],'bad-indexed.cel':good[:5]+bytes([8])+good[6:],'bad-reserved.cel':good[:16]+b'X'+good[17:]}
 for k,v in cases.items():(cel/k).write_bytes(v)
 p,names=m.execute(b/'gate',cel,'rec');assert names=={'ok-kiss.cel','ok-kiss-gimp.CEL'} and p[-1]['missing']==4;print('CEL truecolor inventory and actual decode: 2 accepted, 4 rejected, exact RGB, bounded prefix')
