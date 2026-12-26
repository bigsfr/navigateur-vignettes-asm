#!/usr/bin/env python3
"""AVIF QM V84: test du vrai DecodeAvifNative, plans natifs et oracles.
Dépendances de TEST uniquement : NASM, ld x86-64, Python/Pillow, FFmpeg
avec libaom (encodage) et libdav1d (décodage). Aucun fichier privé.
Commande : NASM=... python3 tests/avif/test_avif_qmatrix_v84.py
Options : --baseline-wrap chemin-vers-harnais-V83 ; --artifacts dossier.
"""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import random
import statistics
import subprocess
import tempfile
import time

import test_avif3 as common
from test_avif_deblock import header_surgery
import test_avif_v51_chroma_depth as native
import test_avif_v51_tiles_alpha as tiles
import test_avif_v55_gbr as gbr
from ref_avif import parse_avif

NOLR = gbr.NOLR
LR = gbr.LR
TXS = [(4,4),(8,8),(16,16),(32,32),(64,64),(4,8),(8,4),(8,16),(16,8),
       (16,32),(32,16),(32,64),(64,32),(4,16),(16,4),(8,32),(32,8),
       (16,64),(64,16)]


def bits(data):
    return ''.join(f'{v:08b}' for v in data)


def asbytes(b):
    return int(b, 2).to_bytes(len(b)//8, 'big')


def different_planes(src, out, levels):
    """Conserver les tuiles, signaler 3 indices indépendants; adapter les
    longueurs OBU/iloc/mdat si le nouvel en-tête ajoute un octet.
    """
    raw = Path(src).read_bytes()
    r = parse_avif(raw)[0]
    assert r['using_qmatrix'] and not r['separate_uv'] and not r['mono']
    seq = r['item_off']
    f = seq + r['_frame_item_rel']
    n = r['header_bytes_frame']
    hdr = bits(raw[f:f+n])
    dq = r['diff_uv_bitpos'] - f * 8
    qm = r['qm_y_bitpos'] - f * 8
    # Préserver delta U/V d'origine, ajouter diff_uv_delta=0 et 4 bits V.
    data = bytearray(header_surgery(raw, dq, qm+8,
        [(0,1),(int(hdr[dq:qm],2),qm-dq)]+[(i,4) for i in levels]))
    assert data[seq] == 10 and data[seq + 1] < 128
    n = data[seq + 1]
    seqbits = bits(data[seq + 2:seq + 2 + n])
    sep = seqbits.rindex('1') - 2
    assert seqbits[sep] == '0'
    data[seq + 2:seq + 2 + n] = asbytes(seqbits[:sep] + '1' + seqbits[sep + 1:])
    rr = parse_avif(bytes(data))[0]
    assert rr['separate_uv'] and tuple(rr[k] for k in ('qm_y','qm_u','qm_v')) == levels
    Path(out).write_bytes(data)
    return str(out)


def enc(tmp, label, level, pix='yuv420p', w=129, h=127, pat='quad', opts=NOLR,
        extra=(), crf=33, cpu=4):
    return gbr.encx(str(tmp), label, pat, w,h,crf,pix, opts +
                    (':enable-qm=0' if level is None else
                     f':enable-qm=1:qm-min={level}:qm-max={level}'), extra=extra,cpu=cpu)


def run(tmp, args):
    tmp.mkdir(parents=True, exist_ok=True)
    t = str(tmp)
    exe = native.build_harness51(t)
    wrap = common.build_wrapper_harness(t)
    levels = set(); depths=set(); layouts=set(); txs=set(); txtypes=set()
    total = checks = 0
    def verify(path, expected, alpha=False, old_reject=False, perplane=None):
        nonlocal total, checks
        r = parse_avif(Path(path).read_bytes())[0]
        if expected is not None:
            assert r['using_qmatrix'] and r['qm_y'] == expected, (path, r.get('qm_y'))
            levels.add(r['qm_y'])
        else:
            assert not r['using_qmatrix']
        if perplane:
            assert tuple(r[k] for k in ('qm_y','qm_u','qm_v')) == perplane
        ref = native.ffmpeg_native(str(path), native.pix_of(r)) if not alpha else None
        if alpha:
            # libavformat peut composer les pistes par défaut, isoler le primaire.
            result = subprocess.run(['ffmpeg','-v','error','-c:v','libdav1d','-i',str(path),
                         '-map','0:v:0','-frames:v','1','-pix_fmt',native.pix_of(r),
                         '-f','rawvideo','-'],capture_output=True,check=True)
            assert r['depth']==8
            ref = list(result.stdout)
        got = native.run51(exe, str(path), t)
        assert got['code'] == 0 and got['samples'] == ref, (path,'échantillons non identiques')
        depths.add(r['depth']); layouts.add(r['chroma'])
        for e in got['trace']:
            if e[0] == 3 and e[6] > 0:
                txs.add(e[4]); txtypes.add(e[5])
        out = common.run_wrap(wrap,str(path),t)
        assert out['code']==1 and out['src']==(r['frame_w'],r['frame_h']), (path,out['code'],out['detail'],out['diag'])
        expected_bgra = bytearray(native.ref_bgra16(ref,r))
        if alpha:
            assert r['alpha_item_id']
            rr=subprocess.run(['ffmpeg','-v','error','-i',str(path),'-map','0:v:1','-frames:v','1','-pix_fmt','gray','-f','rawvideo','-'],capture_output=True,check=True)
            assert len(rr.stdout)==len(expected_bgra)//4 and len(set(rr.stdout))>1
            expected_bgra[3::4]=rr.stdout
        assert out['bgra']==expected_bgra, (path,'BGRA')
        if args.baseline_wrap and old_reject:
            old=common.run_wrap(args.baseline_wrap,str(path),t)
            assert (old['code'],old['detail'],old['diag'])==(4,584,(0,4096)), (path,old['code'],old['detail'],old['diag'])
        total+=len(ref); checks+=1
        print(f"OK {Path(path).name}: {r['frame_w']}x{r['frame_h']} {native.pix_of(r)} QM={tuple(r.get(k) for k in ('qm_y','qm_u','qm_v'))}, native+BGRA exact",flush=True)
        return r
    for level in range(16):
        p=enc(tmp,'level%02d'%level,level,w=97+(level%3)*16,h=109+(level%2)*2)
        verify(p,level,old_reject=True)
    for (ch,depth),pix in native.PIX.items():
        p=enc(tmp,ch+'_'+str(depth),8,pix,131,117,'bands',opts=LR)
        verify(p,8)
    for pix in ('gbrp','gbrp10le','gbrp12le'):
        verify(enc(tmp,'identity_'+pix,4,pix,97,126,'quad',opts=LR),4)
    for label,opts,extra,crf in [
            ('four-tiles',LR,('-tile-columns','1','-tile-rows','1'),31),
            ('sb128',LR.replace('sb-size=64','sb-size=128'),(),31),
            ('current-q',LR+':deltaq-mode=2:delta-lf-mode=1',(),31)]:
        path=enc(tmp,label,7,'yuv420p',255,255,opts=opts,extra=extra,crf=crf,cpu=2)
        r=verify(path,7)
        if label=='four-tiles':assert r['tile_cols']==2 and r['tile_rows']==2
        if label=='sb128':assert r['use128']==1
        if label=='current-q':assert r['delta_q_present']==1
    candidate=enc(tmp,'separate_base',5,'gbrp',97,126,'quad',opts=LR,crf=30)
    for i,lev in enumerate([(1,4,12),(15,0,14),(0,15,15),(10,9,3)]):
        p=different_planes(candidate,tmp/f'separate_{i}.avif',lev)
        verify(p,lev[0],perplane=lev)
    # Alpha secondaire encodé avec QM, vérifié via color et alpha indépendants.
    src=tiles.make_png(str(tmp/'alpha-source.png'),128,97,'photo',True)
    p=tmp/'alpha-quant.avif'
    subprocess.run(['ffmpeg','-y','-v','error','-i',src,'-filter_complex',
                    '[0:v]split[a][b];[b]alphaextract[al]','-map','[a]','-map','[al]',
                    '-frames:v','1','-c:v','libaom-av1','-still-picture','1','-cpu-used','4',
                    '-pix_fmt:0','gbrp','-pix_fmt:1','gray','-crf','30',
                    '-enable-palette','0','-enable-intrabc','0',
                    '-aom-params:v:0',NOLR+':enable-qm=1:qm-min=3:qm-max=3',
                    '-aom-params:v:1',NOLR+':enable-qm=1:qm-min=7:qm-max=7',str(p)],check=True)
    verify(p,3,alpha=True)
    # Mêmes dimensions que le journal, différent fichier et différent contenu.
    portrait=common.gen(t,'portrait-875x1485',875,1485,32,common.FULL_OPTS+':enable-qm=1:qm-min=8:qm-max=8')
    verify(portrait,8,old_reject=True)
    plain=common.gen(t,'sans-matrice-875x1485',875,1485,32,common.FULL_OPTS+':enable-qm=0')
    verify(plain,None)
    # Tronquer des conteneurs valides doit être rejeté, sans pixel inventé.
    trunc=0; bounded=Counter()
    for leaf in [portrait,p,tmp/'level00.avif',tmp/'separate_0.avif']:
        raw=Path(leaf).read_bytes()
        for limit in sorted(set([0,1,7,8,15,16,30,len(raw)//2,len(raw)-1]+[len(raw)*i//23 for i in range(1,23)])):
            f=tmp/'trunc.bin'; f.write_bytes(raw[:limit])
            wr=common.run_wrap(wrap,str(f),t)
            assert wr['code'] in (0,4) and not wr['bgra'], (leaf,limit,wr['code'])
            trunc+=1
    # Le refus segmentation doit rester actif, indépendamment de la QM.
    # En-tête synthétique seulement; la tuile n'a pas été réencodée.
    raw=Path(tmp/'level00.avif').read_bytes(); r=parse_avif(raw)[0]
    bit=r['qm_y_bitpos']-(r['item_off']+r['_frame_item_rel'])*8+8
    seg=header_surgery(raw,bit,bit+1,[(1,1),(0,64)])
    r=parse_avif(seg)[0];assert r['using_qmatrix'] and r['seg_enabled']
    f=tmp/'seg-header.bin';f.write_bytes(seg)
    rejected=common.run_wrap(wrap,str(f),t)
    assert (rejected['code'],rejected['detail'],rejected['diag'])==(4,584,(0,64))
    print('GUARD segmentation+QM refusé, masque 64; pas de pixels')
    # Trois contrôles explicites : budget et buffers sortie/travail trop petits.
    for changes,want in [({'budget':4100},0),({'workcap':1},3),({'pixcap':1},2)]:
        rr=common.run_wrap(wrap,portrait,t,**changes)
        assert rr['code']==want and not rr['bgra'],(changes,rr['code'])
        bounded[want]+=1
    # Mutations du conteneur de test : certaines gardent un flux légal. Seule
    # l'absence de crash est requise dans cette passe, pas un refus universel.
    rng=random.Random(8401); src=Path(tmp/'level00.avif').read_bytes(); mut=Counter()
    for i in range(100):
        b=bytearray(src); off=rng.randrange(len(b)); b[off]^=1<<rng.randrange(8)
        f=tmp/'bitflip.bin'; f.write_bytes(b)
        rr=common.run_wrap(wrap,str(f),t)
        assert rr['code'] in (0,1,2,3,4)
        mut[rr['code']]+=1
    print('RESULT tests',checks,'native_samples',total,'levels',sorted(levels),'depths',sorted(depths),'chroma',sorted(layouts))
    print('RESULT transform_sizes_seen',sorted(txs),[TXS[i] for i in sorted(txs)],'transform_types_seen',sorted(txtypes))
    print('RESULT trunc_rejected',trunc,'bounded',dict(bounded),'bitflip_results',dict(mut))
    print('RESULT synthetic portrait bytes',Path(portrait).stat().st_size)
    if args.baseline_wrap:
        # Deux exécutables, même sortie. On alterne dans chaque paire.
        for label,path,oldexe in [('noQM',plain,args.baseline_wrap)]:
            times=[[],[]]; digest=None
            for i in range(9):
                for v in ([0,1] if i%2==0 else [1,0]):
                    start=time.perf_counter_ns()
                    r=common.run_wrap([oldexe,wrap][v],path,t)
                    ms=(time.perf_counter_ns()-start)/1e6
                    assert r['code']==1
                    h=hashlib.sha256(r['bgra']).hexdigest()
                    if digest is None:digest=h
                    assert h==digest
                    if i:times[v].append(round(ms,3))
            print('BENCH',label,'old_ms',times[0],'new_ms',times[1],'median',*[round(statistics.median(x),2) for x in times],flush=True)


if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--artifacts',type=Path)
    ap.add_argument('--baseline-wrap')
    args=ap.parse_args()
    if args.baseline_wrap: args.baseline_wrap=str(Path(args.baseline_wrap).resolve())
    if args.artifacts: run(args.artifacts.resolve(),args)
    else:
        with tempfile.TemporaryDirectory() as td: run(Path(td),args)
