#!/usr/bin/env python3
"""V84: UTF-16 BOM LE/BE, bounded local class styles, HTML diagnosis.
Runs only on generated data. Requires NASM, ld, numpy, librsvg and cairo.
Optional --entry uses the real DecodeThumb/CacheStore with local syscall/GDI
shims; it does not launch the scanning GUI or access any personal image."""
import argparse, codecs, ctypes as C, gzip, hashlib, os, pathlib as P, random
import resource, struct, subprocess as S, tempfile
import numpy as np
HERE=P.Path(__file__).resolve().parent
SRC=HERE.parents[1]
NS='http://www.w3.org/2000/svg'
def doc(body,attr=''):
    return f'<svg xmlns="{NS}" width="64" height="48" {attr}>{body}</svg>'
def rect(attrs='class="a"'):
    return f'<rect x="8" y="8" width="48" height="32" {attrs}/>'
def sheet(s, attrs='',cdata=False):
    return '<style'+attrs+'>'+('<![CDATA['+s+']]>' if cdata else s)+'</style>'
def pos():
    shapes=rect()
    def emit(n,css,geom=shapes):
        return n,doc(sheet(css)+geom)
    before=sheet('.a{fill:#20a040}')
    vals=[
        emit('named','.a{fill:red}'),
        emit('rgba4','.a{fill:#f008}'),
        emit('rgba8','.a{fill:#00ff0080}'),
        emit('two_alpha','.a{fill:blue;fill-opacity:.5;opacity:.5}'),
        emit('class_list_order','.b{fill:blue}.a{fill:red}',rect('class="a b"')),
        emit('selector_list','.c, .a,.b{fill:green}'),
        emit('class_case','.A{fill:blue}.aBc{fill:red}',rect('class="aBc"')),
        emit('substrings','.aclass{fill:blue}.a{fill:red}',rect('class="foo aclassx a"')),
        emit('magenta','.a{fill:magenta}'),
        emit('precedence','.a{fill:#ff0000}',rect('class="a" fill="green" style="fill:blue"')),
        emit('group','.group{fill:navy}', '<g class="group">'+rect('')+'</g>'),
        ('root_class',doc(sheet('.root{fill:#32842a}')+rect(''),'class="root"')),
        emit('stroke','.a {fill:none;stroke:blue;stroke-width:4;stroke-opacity:.5;}'),
        emit('capjoin','.a{fill:none;stroke:red;stroke-width:6;stroke-linecap:square;stroke-linejoin:bevel}', '<path class="a" d="M8 32 H32 V8"/>'),
        emit('even_odd','.a{fill-rule:evenodd;clip-rule:evenodd;fill:#123456}', '<path class="a" d="M4 4 h56 v40 h-56z M12 12 h40 v24 h-40z"/>'),
        ('defs_style',doc('<defs>'+before+'</defs>'+shapes)),
        ('gradient_class_stops',doc(sheet('.c{stop-color:red;stop-opacity:.5}')+'<defs><linearGradient id="lg"><stop class="c"/><stop offset="1" class="c"/></linearGradient></defs>'+rect('fill="url(#lg)"'))),
        ('foreign_styles_inert',doc('<foreignObject width="0" height="0"><body xmlns="http://www.w3.org/1999/xhtml"><style>.a{fill:green}</style></body></foreignObject>'+shapes)),
        ('after_element',doc(shapes+before)),
        ('two_sheets',doc(before+shapes+sheet('.a{fill:orange}'))),
        ('xml_header', '<?xml version="1.0"?>\n'+doc(sheet('/* Déjà 🌟 */ .a /* → */ { fill : red; }', ' type = "text/css"')+shapes)),
        ('cdata',doc(sheet('.a{fill:lime}'," type='text/css'",True)+shapes)),
        ('comments',doc(sheet('/* 猫 */ .a{ /*x*/ fill : #fc0 /* 🌟 */; }')+shapes)),
        ('id_use',doc('<defs><rect id="r" class="a" width="16" height="16"/>'+before+'</defs><use x="16" y="16" href="#r"/>')),
        ('xml_ns',f'<s:svg xmlns="http://www.w3.org/1999/xhtml" xmlns:s="{NS}" width="64" height="48"><s:rect width="32" height="20" fill="#204060"/></s:svg>'),
        ('plain_3_unicode', doc('<!-- latin é, grec Ω, CJK 猫, astral 🌟 -->'+rect('fill="#487084"'))),
        ('xml_dtd_svg','<!DOCTYPE svg>'+doc(shapes)),
        ('entity_not_used','<!DOCTYPE svg [<!ENTITY key "benign">]>'+doc(before+shapes)),
        ('inert_script',doc('<script>var harmless = 1;</script>'+before+shapes)),
        ('long_unused_class',doc(rect('class="'+'z'*900+'" fill="red"'))),
        ('large78k', None)
    ]
    n=78592; s=doc('<!--'+'x'*500+'-->'+rect('fill="red"'))
    vals[-1]=('large78k',s.replace('x'*500, 'x'*(500+n-len(s.encode()))))
    return vals
def enc(s,i):
    if i==0: return s.encode()
    if i==1:return codecs.BOM_UTF16_LE+s.encode('utf-16-le')
    return codecs.BOM_UTF16_BE+s.encode('utf-16-be')
def neg():
    docs=[]
    for n,css in {
        'complex':'g .a{fill:red}', 'ids':'#a{fill:red}', 'attribute':'[a]{fill:red}',
        'pseudo':'.a:hover{fill:red}', 'import':'@import "https://example.invalid/a.css";',
        'url':'.a{fill:url(https://example.invalid/x)}', 'scriptword':'.a{fill:javascript(1)}',
        'noncss':'.a{fill:wrongcolor}', 'important':'.a{fill:#f00!important}',
        'unknown':'.a{mix-blend-mode:darken}', 'unclosed':'.a{fill:red', 'unfinishedcomment':'/*',
        'badnumber':'.a{opacity:..5}', 'strokeunit':'.a{stroke-width:2px}',
        'oversel':'.'+'a'*64+'{fill:red}', 'manydecl':'.a{'+'fill:red;'*129+'}',
        'manysel':','.join('.a'+str(i) for i in range(9))+'{fill:red}',
        'closingmissing':'.a{fill:blue;color:', 'badsep':'.a{fill:blue stroke:red}',
        'font':'.a{font-family:SomeFont}', 'mixed-property':'.a{FiLl:magenta}', 'badcap':'.a{stroke-linecap:triangle}',
        'badjoin':'.a{stroke-linejoin:fish}', 'badfillrule':'.a{fill-rule:fish}',
        'uri-in-cdata':'@font-face{src:url(data:text/plain,foo)}'
    }.items():docs.append((n,doc(sheet(css)+rect()),4,9,0))
    docs += [
        ('media',doc(sheet('.a{fill:red}',' media="print"')+rect()),4,9,0),
        ('stylesheet-limit', doc(sheet('.a{fill:blue}')*17+rect()),4,9,0),
        ('class-limit', doc(sheet('.a{fill:red}')+rect('class="'+'x'*513+'"')),4,9,0),
        ('escaped-class',doc(sheet('.a{fill:red}')+rect('class="&#97;"')),4,9,0),
        ('unsupported-in-defs',doc('<defs>'+sheet('g rect{fill:red}')+'</defs>'+rect()),4,9,0),
        ('external-image', doc('<image href="https://example.invalid/x.png" width="10" height="10"/>'),4,7,0),
        ('external-use', doc('<use href="file:///not-fetched.svg#r"/>'),4,8,0),
        ('undeclared-paint',doc(rect('fill="url(#nowhere)"')),4,5,0),
        ('unsupported-filter',doc('<defs><filter id="x"><feTurbulence/></filter></defs>'+rect('filter="url(#x)"')),4,6,0),
        ('foreign-html', '<html><body>'+doc(rect())+'</body></html>',0,2,5),
        ('doctype-before-svg', '<!DoCtYpE HtMl>\n'+doc(rect()),0,2,5),
        ('doctype-sys', '<!DOCTYPE HTML PUBLIC "-//W3C//DTD HTML 4.0//EN">'+doc(rect()),0,2,5),
        ('html78k', None,0,2,5),
        ('xhtml-svg', '<svg xmlns="http://www.w3.org/1999/xhtml" width="10" height="10"><rect/></svg>',0,2,5),
        ('xhtml-prefix', '<h:svg xmlns:h="http://www.w3.org/1999/xhtml"><h:rect/></h:svg>',0,2,5),
        ('wrong-xml-ns', '<svg xmlns="urn:not-svg"><rect/></svg>',0,2,2),
        ('no-tag','no XML tag',0,2,1),
        ('other-xml','<Page><svg/></Page>',0,2,2),
        ('toowide','<svg width="1000001" height="20"/>',0,2,3),
    ]
    html='<!DOCTYPE html><html><body><!--'+('x'*320)+'-->'+doc(rect())+'</body></html>'
    return [(n,html.replace('x'*320,'x'*(320+78592-len(html.encode()))) if s is None else s,r,d,g) for n,s,r,d,g in docs]
class RS:
    def __init__(self):
        ptr=C.c_void_p; i=C.c_int
        self.r=C.CDLL('librsvg-2.so.2'); self.c=C.CDLL('libcairo.so.2'); self.g=C.CDLL('libgobject-2.0.so.0')
        def sig(lib,name,restype,*args):
            f=getattr(lib,name);f.restype=restype;f.argtypes=args
        sig(self.r,'rsvg_handle_new_from_data',ptr,ptr,C.c_size_t,ptr)
        sig(self.r,'rsvg_handle_render_document',i,ptr,ptr,ptr,ptr)
        sig(self.c,'cairo_image_surface_create',ptr,i,i,i);sig(self.c,'cairo_create',ptr,ptr)
        sig(self.c,'cairo_surface_flush',None,ptr);sig(self.c,'cairo_image_surface_get_stride',i,ptr)
        sig(self.c,'cairo_image_surface_get_data',ptr,ptr);sig(self.c,'cairo_destroy',None,ptr)
        sig(self.c,'cairo_surface_destroy',None,ptr);sig(self.g,'g_object_unref',None,ptr)
    def render(self,data,w,h):
        handle=self.r.rsvg_handle_new_from_data(data,len(data),None);assert handle,'librsvg rejected valid fixture'
        sf=self.c.cairo_image_surface_create(0,w,h);cr=self.c.cairo_create(sf);vp=(C.c_double*4)(0,0,w,h)
        try:
            assert self.r.rsvg_handle_render_document(handle,cr,C.byref(vp),None)
            self.c.cairo_surface_flush(sf);stride=self.c.cairo_image_surface_get_stride(sf)
            return np.frombuffer(C.string_at(self.c.cairo_image_surface_get_data(sf),h*stride),np.uint8).reshape(h,stride)[:,:4*w].copy().reshape(h,w,4)
        finally:
            self.c.cairo_destroy(cr);self.c.cairo_surface_destroy(sf);self.g.g_object_unref(handle)
def call(args,**kw):
    return S.run(list(map(str,args)),check=True,**kw)
def asm(d,data,thumb=64,work=0,mode=None,outcap=0):
    i=d/'s.svg';o=d/'out';i.write_bytes(data)
    if mode is None:
        call([d/'harness',i,o,thumb,outcap,work],timeout=8)
        f=o.read_bytes()
    else:
        f=call([d/'harness_guard',i,thumb,mode,outcap or thumb*thumb*4,work or 64<<20],timeout=6,capture_output=True).stdout
    h=struct.unpack('<16q',f[:128]);assert h[10]==1,h
    return h,f[128:]
def premul(data,h,w):
    a=np.frombuffer(data,np.uint8).reshape(h,w,4).astype(np.int32)
    a[:,:,:3]=(a[:,:,:3]*a[:,:,3:]+127)//255
    return a
def entry(d,positive,negative):
    # Compile normal user entry with POSIX file/GDI shims; this harness also
    # asserts reason/detail/diag0, no cache store, and no GDI leak on a refusal.
    o=d/'profile.o'; c=d/'shims.o'; e=d/'entry'
    call(['nasm','-f','elf64','-I',str(SRC)+'/',SRC/'tests/profile/probe.asm','-o',o],cwd=SRC)
    call(['cc','-O2','-Wall','-Werror','-pthread','-c',HERE/'v84_entry_probe.c','-o',c])
    defs={l.split()[-1] for l in S.check_output(['nm','--defined-only',c],text=True).splitlines() if l.strip()}
    und={l.split()[-1] for l in S.check_output(['nm','-u',o],text=True).splitlines() if l.strip()}
    st=d/'stubs.c'
    st.write_text('#include <stdlib.h>\n#include <stdint.h>\n'+'\n'.join(f'__attribute__((ms_abi)) uintptr_t {n}(void){{abort();}}' for n in sorted(und-defs)))
    call(['cc','-O2','-pthread','-no-pie',c,st,o,'-o',e])
    out=d/'cache';out.mkdir()
    args=[e,out]
    for j,(data,suffix) in enumerate(positive):
        p=d/f'pos{j}.{suffix}';p.write_bytes(data);args.extend(['0:0:0',p])
    for j,(data,reason,detail,diag) in enumerate(negative):
        p=d/f'neg{j}.svg';p.write_bytes(data);args.extend([f'{reason}:{detail}:{diag}',p])
    call(args,env=dict(os.environ,NAV_PROFILE='0'),timeout=120)
def main():
    ap=argparse.ArgumentParser();ap.add_argument('--entry',action='store_true');args=ap.parse_args()
    with tempfile.TemporaryDirectory() as td:
        d=P.Path(td)
        for name in ['harness','harness_guard']:
            call(['nasm','-f','elf64',name+'.asm','-o',d/(name+'.o')],cwd=HERE)
            call(['ld',d/(name+'.o'),'-o',d/name])
        rs=RS();ok=0;worst=0;joins=0;positive=[];negative=[];guard=0;invalid=0
        for n,s in pos():
            baseline=None
            for i in range(3):
                data=enc(s,i)
                h,pixels=asm(d,data)
                assert (h[0],h[1],h[2],h[8])==(1,64,48,0),(n,i,h)
                if baseline is None:baseline=pixels
                assert baseline==pixels,(n,i,'encoding changes pixels')
                # Verify the exact UTF-16 bytes with independently decoded XML/raster.
                ref=rs.render(data,64,48).astype(np.int32)
                a=premul(pixels,48,64);delta=np.abs(a-ref)
                if n=='capjoin':
                    # Historical stroke tessellator differs from librsvg at a bevel.
                    # Comparing the same path via attributes proves CSS did not cause it.
                    refattr=doc('<path fill="none" stroke="red" stroke-width="6" stroke-linecap="square" stroke-linejoin="bevel" d="M8 32 H32 V8"/>')
                    ar,apix=asm(d,enc(refattr,i))
                    assert ar[0]==1 and apix==pixels
                    assert delta.mean()<.3 and (delta.max(2)>32).sum()<=6
                    joins+=1
                else:
                    assert delta.max()<=1,(n,i,delta.max(),delta.mean())
                    worst=max(worst,int(delta.max()))
                ok+=1
                positive.append((data,'svg'))
                for mode in (0,1):
                    hg,_=asm(d,data,work=h[7],outcap=64*48*4,mode=mode)
                    assert hg[0]==1,(n,i,mode,hg);guard+=1
        for n,s,rc,det,diag in neg():
            for i in range(3):
                data=enc(s,i);h,_=asm(d,data)
                assert (h[0],h[8],h[11])==(rc,det,diag),(n,i,h)
                negative.append((data,7 if rc==4 else 3,det,diag))
                for mode in (0,1):
                    hg,_=asm(d,data,mode=mode);assert (hg[0],hg[8],hg[11])==(rc,det,diag),(n,i,mode,hg);guard+=1
                invalid+=1
        for endian,bom in [('little',codecs.BOM_UTF16_LE),('big',codecs.BOM_UTF16_BE)]:
            for u in [0,1,7,8,11,12,14,31,0xd800,0xdbfe,0xdc00,0xdfff,0xfffe,0xffff]:
                prefix=doc('<!-- X -->'+rect()).split('X')[0].encode('utf-16-'+('le' if endian=='little' else 'be'))
                data=bom+prefix+u.to_bytes(2,endian)
                for mode in (0,1):
                    h,_=asm(d,data,mode=mode);assert (h[0],h[8],h[11])==(0,1,4),(endian,u,h);guard+=1
                invalid+=1
            for data in [bom,bom+b'X',bom+b'\0\0',bom+b'12345']:
                h,_=asm(d,data);assert (h[0],h[8],h[11])==(0,1,4),h;invalid+=1
        for i,label in [(1,'UTF-16LE'),(2,'UTF-16BE')]:
            for valid in ('UTF-16',label,label.lower()):
                xml='<?xml version="1.0" encoding="'+valid+'"?>'+doc(rect())
                data=enc(xml,i)
                h,p=asm(d,data);assert h[0]==1,h
                ref=rs.render(data,64,48).astype(np.int32)
                assert np.array_equal(premul(p,48,64),ref)
                positive.append((data,'svg'));ok+=1
            for other in ('UTF-8','UTF-32','ISO-8859-1','UTF-16BE' if i==1 else 'UTF-16LE'):
                data=enc('<?xml version="1.0" encoding="'+other+'"?>'+doc(rect()),i)
                for mode in (0,1):
                    h,_=asm(d,data,mode=mode);assert (h[0],h[8],h[11])==(0,1,4),h;guard+=1
                negative.append((data,3,1,4));invalid+=1
        # A non-BMP character changes bytes but cannot inject or eat next units.
        # Probe growing exact output and scratch in stages; never overrun partial buffers.
        data=enc(doc(sheet('.a{fill:red}')+rect()),2)
        h,_=asm(d,data);full=h[7]
        for mode in (0,1):
            hg,_=asm(d,data,mode=mode,work=1)
            assert hg[0]==3 and 0<hg[7]<full,hg
            for cap,rc in [(hg[7],3),(full-1,3),(full,1)]:
                ha,_=asm(d,data,mode=mode,work=cap);assert ha[0]==rc,(cap,ha);guard+=1
            ha,_=asm(d,data,mode=mode,work=full,outcap=7)
            assert ha[0]==2,ha;guard+=1
        print(f'{ok} raster comparisons vs independent librsvg/cairo; {ok-joins} max premultiplied channel difference {worst}/255; {joins} bevel comparisons: <=6/3072 differing pixels over 32, exact vs explicit attributes; {invalid} explicit refusals; {guard} guarded executions',flush=True)
        if args.entry:
            # Add SVGZ→UTF-16→UTF-8 nesting (CRC and GZIP path on normal entry).
            positive.extend([(gzip.compress(enc(pos()[0][1],i),mtime=0),'svgz') for i in (0,1,2)])
            entry(d,positive,negative)
if __name__=='__main__':main()
