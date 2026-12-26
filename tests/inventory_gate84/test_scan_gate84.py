#!/usr/bin/env python3
"""Real NASM Win64 ScanDir -> AddFile -> DecodeThumb with local POSIX shims.
No real Windows GUI, physical disk or user's files. Repro: give optional
--baseline /path/to/V83/sources for alternating scan-only medians.
"""
import argparse, io, os, pathlib as P, statistics, struct, subprocess as S, tempfile
from PIL import Image
ROOT = P.Path(__file__).resolve().parents[2]
def run(*a, **kw): return S.run(list(map(str,a)),check=True,**kw)
def build(base, d, tag):
    d.mkdir()
    prefix='global ScanDir,entries,count,seenCount,dirCount,entryCommitted,scanReparseCount,scanDirErrorCount,scanDepthCount\n'
    if tag!='v83': prefix+='global scanProbeSkip84,scanProbeUnknown84,ScanRasterMagic84,ScanObviousHtml84,ScanCertainText84\n'
    src=d/'bench.asm'; src.write_text(prefix+'%include "tests/profile/probe.asm"\n')
    nasm=os.environ.get('NASM','nasm')
    run(nasm,'-f','elf64','-I',str(base)+'/',src,'-o',d/'app.o',cwd=base)
    run('cc','-O2','-Wall','-pthread',*(['-DV83_BASE'] if tag=='v83' else []),'-c',ROOT/'tests/inventory_gate84/gate.c','-o',d/'shim.o')
    und={l.split()[-1] for l in S.check_output(['nm','-u',d/'app.o'],text=True).splitlines() if l.strip()}
    defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',d/'shim.o'],text=True).splitlines() if l.strip()}
    (d/'unused.c').write_text('#include <stdlib.h>\n#include <stdio.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{fputs("unexpected {n}\\n",stderr);abort();}}' for n in sorted(und-defs)))
    run('cc','-O2','-pthread','-no-pie',d/'shim.o',d/'unused.c',d/'app.o','-o',d/'run')
    return d/'run'
def encoded(name):
    b=io.BytesIO()
    Image.new('RGB',(8,8),(128,128,128)).save(b,format=name)
    return b.getvalue()
def eps(tif):
    return struct.pack('<7IH',0xc6d3d0c5,0,0,0,0,30,len(tif),0xffff)+tif
def data(d):
    nested=d/'dir';nested.mkdir()
    img={'png':encoded('PNG'),'jpg':encoded('JPEG'),'tiff':encoded('TIFF'),
        'gif':encoded('GIF'),'bmp':encoded('BMP')}
    img['eps']=eps(img['tiff'])
    valid={'ok-normal.png':img['png'],'ok-embedded.ps':img['eps'],'ok-camera.RAW':img['tiff'],
           'ok-palm-name.pdb':img['gif'],'ok-matrix-name.mat':img['jpg'],
           'ok-manual-title.RsT':img['png'],'ok-bitmap.raw':img['bmp'],
           'ok-netpbm.pdb':b'P6\n8 8\n255\n'+bytes([128])*8*8*3,
           'ok-RGB.svg':b'<svg width="8" height="8" xmlns="http://www.w3.org/2000/svg"><rect width="8" height="8" fill="#808080"/></svg>'}
    # Exact colored half-planes, including an independently encoded real
    # TIFF preview in DOS EPS (not exception-by-extension) and a native PVR texture.
    color=Image.new('RGB',(8,8));color.putdata([(203,43,43) if x<4 else (19,19,167) for y in range(8) for x in range(8)])
    tt=io.BytesIO();color.save(tt,format='TIFF')
    valid.update({'ok-color-drawing.ps':eps(tt.getvalue()),'ok-color-picture.map':tt.getvalue(),'ok-camera-r.rdc':img['jpg']})
    pf=int.from_bytes(b'rgba'+bytes([8]*4),'little')
    valid['ok-color-texture.tex']=struct.pack('<IIQIIIIIIIII',0x03525650,0,pf,0,0,8,8,1,1,1,1,0)+color.convert('RGBA').tobytes()
    # These are retained based on the negative HTML-only test. Real SVG decode
    # (especially UTF-16 support) is not implied by the 'keep-' prefix.
    kept={'keep-UTF16LE.svg':('\ufeff<svg/>').encode('utf-16-le'),'keep-UTF16BE.svg':('\ufeff<svg/>').encode('utf-16-be'),
          'keep-xml.svg':b'<?xml version="1.0"?><svg/>','keep-comment.svg':b'<!-- <!DOCTYPE html> --><svg/>',
          'keep-xhtml-prefix.svg':b'<html:svg xmlns:html="v"/>','keep-htmlword.svg':b'<htmlnotes/>',
          'keep-incomplete.svg':b' '*18+b'<!doctype html',
          'keep-decl.svg':b'<!DOCTYPE svg PUBLIC "http://www.w3.org/SVG"><svg/>',
          'keep-short.svg':b'<svg/>','keep-foreign.svg':b'<svg><foreignObject><html></html></foreignObject></svg>'}
    non={'junk-spreadsheet.MAT':b'MATLAB 5.0 MAT-file, Platform: test'+b'\0'*120,
         'junk-unity.mat':b'%YAML 1.1\n--- !u!21 &123456\nMaterial: {}\n','junk-symbols.PDB':b'Microsoft C/C++ MSF 7.00\r\n\x1aDS'+b'\0'*160,
         'junk-molecule.pdb':b'HEADER    OXYGEN'+b' '*128,'junk-script.ps':b'%!PS-Adobe-3.0\nshowpage\n',
         'junk-audio.raw':b'RIFF'+(60).to_bytes(4,'little')+b'WAVEfmt '+b'\0'*56,
         'junk-aiff.raw':b'FORM'+(64).to_bytes(4,'big')+b'AIFF'+b'\0'*56,
         'junk-exe.raw':b'MZ'+b'\0'*254,'junk-tiny.rst':b'hello',
         'junk-eps-truncated.ps':img['eps'][:34],
         'junk-bad-tiff.raw':b'II\x2a\x00'+(0xfffffff0).to_bytes(4,'little')+b'\0'*100,
         'junk-html-ordinary.svg':b'<!DOCTYPE html>\n<html><body>some web page</body></html>',
         'junk-html-case.svg':b'\xef\xbb\xbf \t<!DocTYPE\thTmL PUBLIC "xyz">','junk-html-root.svg':b'\r\n<HTML lang="fr">',
         'junk-empty.mat':b'','junk-html-size.svg':b'<!DOCTYPE html><html>'+b'X'*(78592-21)}
    non.update({'junk-latex.tex':b'\\documentclass{article}\nchapter one',
                'junk-latex-package.tex':b'\xef\xbb\xbf \t\\usepackage{color}\n',
                'junk-source.map':b'{ "version" : 3, "sources":["a.ts"]}','junk-compact.map':b'{"version":3,"mappings":"AAAA"}',
                'junk-sig-sidecar.rdc':b'file format : IDRISI Raster A.1\nrows:32'})
    kept.update({'keep-unusual.tex':b'VENDOR'+bytes(range(32)), 'keep-unrelated-json.map':b'{"version":3,"x":1}', 'keep-unknown.rdc':b'RICOH'+bytes(range(32))})
    for i in range(24):non[f'junk-document-{i:02}.rst']=(f'Document {i}\n===========\n\nSome tutorial...\n'.encode()*3)
    held={k:img['tiff'] for k in ('hold-denied.raw','hold-short.raw','hold-change.raw','hold-offline.raw')}
    held['hold-during.raw']=b'not an image, changed during bounded read'
    unsafe={'unsafe-swap.raw':img['tiff']}
    direct=set()
    for i,(name,blob) in enumerate({**non,**valid,**kept,**held,**unsafe}.items()):
        parent=d if i%2==0 else nested
        (parent/name).write_bytes(blob)
        if parent==d: direct.add(name)
    (nested/'ignored.scr').write_bytes(b'MZ'+b'0'*80); (nested/'ignored.txt').write_text('ignored')
    (d/'ignored-link.raw').symlink_to(next(d.rglob('ok-camera.RAW')))
    return set(valid)|set(kept)|set(held),set(non),direct
def execute(app,d,mode):
    q=S.run([str(app),str(d),mode],text=True,stdout=S.PIPE,stderr=S.PIPE)
    if q.returncode: raise RuntimeError(f'{mode}: {q.returncode}\n{q.stdout}\n{q.stderr}')
    parsed=[];names=set()
    for l in q.stdout.splitlines():
        if l.startswith('STAT '):
            s=dict(i.split('=') for i in l.split()[1:]);parsed.append({k:float(v) if k=='ms' else int(v) for k,v in s.items()})
        elif l.startswith('ENTRY '):names.add(l.split()[1])
    return parsed,names
def makebench(root,kind):
    root.mkdir();count=12000
    blob=(b'\x89PNG\r\n\x1a\n\x00\x00\x00\x0dIHDR'+b'\x00\x00\x00\x08'*2+b'\x08\x02\x00\x00\x00')+b'\0'*99
    for i in range(count):
        d=root/f'd{i//250:02}'
        if i%250==0:d.mkdir()
        if kind=='common':ext='png' if i%2 else 'jpg';b=blob
        elif kind=='mixed':
            ext,b=(('rst',b'Heading\n======\nbody '*8) if i%10==0 else ('svg',b'<svg width="8" height="8"/>') if i%25==1 else ('png',blob))
        elif kind=='svg':ext,b='svg',b'<svg width="8" height="8"/>'
        (d/f'{i:05}.{ext}').write_bytes(b)
    return count
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--baseline',type=P.Path);parser.add_argument('--bench',action='store_true');parser.add_argument('--work',type=P.Path)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as td:
        d=P.Path(td) if args.work is None else args.work.resolve();d.mkdir(exist_ok=True,parents=True)
        a=build(ROOT,d/'v84','v84')
        root=d/'fixture';root.mkdir();expected,rejected,top=data(root)
        for mode,allowed in [('flat',expected&top),('rec',expected)]:
            p,names=execute(a,root,mode);assert names==allowed,(mode,names^allowed)
            print(mode,p[-1],'accepted',len(names),'correct, exact decoded RGB for ok-*',flush=True)
            if mode=='rec':
                assert p[-1]['missing']==len(rejected) and p[-1]['unknown']==8 and p[-1]['reparse']==2,p[-1]
                assert p[-1]['open']==p[-1]['close']+1 and p[-1]['bytes']<=p[-1]['read']*32
        if not args.bench:return
        baseline=build(args.baseline.resolve(),d/'v83','v83') if args.baseline else None
        for kind in ('common','mixed','svg'):
            b=d/f'bench-{kind}';total=makebench(b,kind)
            series=[('v84',a)] if not baseline else [('v83',baseline),('v84',a),('v84',a),('v83',baseline)]
            times={};stats={}
            for name,prog in series:
                p,_=execute(prog,b,'bench');assert len(p)==7
                times.setdefault(name,[]).extend(x['ms'] for x in p[1:])
                stats[name]=p[-1]
            print(kind,total,'files; first of each group discarded; medians:',{k:round(statistics.median(v),3) for k,v in times.items()},'ms; final counts',stats,flush=True)
            st=stats['v84']
            assert st['open']==({'common':0,'mixed':(total+9)//10+len([i for i in range(total) if i%25==1 and i%10!=0]),'svg':total}[kind])
            if kind=='mixed':assert st['missing']==total//10
if __name__=='__main__':main()
