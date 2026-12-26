"""Reproducible linked production-path regression; Linux Win64 ABI, no private files."""
import csv, io, json, os, statistics, subprocess, sys, tempfile
from pathlib import Path
from oracle import compare
old,new,folder=map(lambda s:Path(s).resolve(),sys.argv[1:4]);files=sorted(folder.iterdir())
assert all(p.suffix in ('.jpg','.webp') for p in files)
runs=int(sys.argv[4]) if len(sys.argv)>4 else 5
def suite(exe,mode,reps,size,paths,root,dump=None):
    root.mkdir();env=os.environ.copy()
    if dump:dump.mkdir();env['PHOTO84_DUMP']=str(dump)
    r=subprocess.run([exe,root,mode,str(reps),str(size),*paths],env=env,capture_output=True,text=True,check=True)
    parsed=list(csv.DictReader(io.StringIO(r.stdout)))
    return [{k:(v if k in ('name','digest') else int(v))for k,v in x.items()} for x in parsed]
with tempfile.TemporaryDirectory(prefix='photo84_') as t:
    temp=Path(t);times={};all_oracles={};counts={}
    for i in range(runs):
        for label,exe in ([('old',old),('new',new)] if i%2==0 else [('new',new),('old',old)]):
            rs=suite(exe,'ok',1,160,files,temp/f'{label}{i}',(temp/'dump160') if i==0 and label=='new' else None)
            for x in rs:
                times.setdefault((label,x['name'],x['pass']),[]).append(x['ns']/1e6)
                if label=='new':
                    assert x['ok']==int('3072' not in x['name']),x
                    assert x['acquired']==x['released'] and x['invalid_release']==x['live_bitmaps']==0
                    if not x['ok']:assert (x['reason'],x['detail'])==(3,33)
                    if x['pass']:assert x['route']==ord('C')
            if i==0:
                counts[label]=sum(r['ok'] for r in rs if not r['pass'])
                if label=='old':old_sigs={r['name']:r['digest'] for r in rs if r['ok']}
                else:
                    for key,v in old_sigs.items():assert all(r['digest']==v for r in rs if r['name']==key)
            for x in rs:
                if x['ok'] and x['pass']==0:
                    assert any(z['name']==x['name'] and z['pass']==1 and z['digest']==x['digest'] for z in rs)
    for size in (64,160,256):
        if size!=160:suite(new,'ok',1,size,files,temp/f'other{size}',temp/f'dump{size}')
        e=compare(temp/f'dump{size}',folder);all_oracles[size]=e
        assert e and all(v['mae']<0.04 and v['max']<=6 for v in e.values()),(size,e)
    for mode,detail,returned in [('getdc',3,0),('bitmap',4,0),('upload',5,0),('short',5,159)]:
        row,=suite(new,mode,1,160,[folder/'baseline.jpg'],temp/mode)
        assert [row[k] for k in ('ok','reason','detail','diag0','diag1','invalid_release','live_bitmaps')]==[0,5,detail,160,returned,0,0]
        assert row['acquired']==row['released']
    a=suite(old,'pressure',16,160,[folder/'baseline.jpg'],temp/'oldpressure')
    b=suite(new,'pressure',16,160,[folder/'baseline.jpg'],temp/'newpressure')
    assert sum(x['ok'] for x in a)==4 and all((x['reason'],x['detail'],x['diag0'],x['diag1'])==(5,3221424149,x['bytes'],217) for x in a[4:])
    assert all(x['ok'] and x['released']==x['acquired'] and x['invalid_release']==0 for x in b)
    result={'trials':runs,'independentInputs':len(files),'accepted':counts,'gdiPressureBeforeAfter':[4,16],'oracle':all_oracles,'medianMs':{'/'.join(map(str,k)):round(statistics.median(v),4) for k,v in times.items()}}
    print(json.dumps(result,indent=2))
