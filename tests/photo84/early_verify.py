"""Check exact budget transitions, original result, digest and work-only cutoff."""
import json,subprocess,sys
from pathlib import Path
from statistics import median
import tempfile, csv, io
def probe(exe,p,b):
 out=subprocess.check_output([exe,p,str(b)],text=True);return tuple(map(int,out.split()))
def run(old,new,oldgui,newgui,normal,edges):
 old,new,oldgui,newgui,normal,edges=map(lambda p:Path(p).resolve(),(old,new,oldgui,newgui,normal,edges))
 results={};bench={};edge_count=0;limit=300_000_000
 for p in list(sorted(edges.glob('*.webp')))+list(sorted(normal.glob('*.webp'))):
    # For files the normal budget permits, exact spend = initial minus remainder.
    # Run a generously bounded reference only for threshold mathematics, never in production.
    big=1_500_000_000;ref=probe(old,p,big)
    if ref[0]!=1: raise AssertionError((p,'unexpected reference status',ref))
    spent=big-ref[4]
    blevels=[limit]
    # At exact budget the full frame may succeed unless its alpha needs a nonzero caller budget.
    # For memory/time, sample true boundaries of small, raw, compressed and near-threshold images.
    if any(v in p.name for v in ('small.webp','rawalpha-filter0','319x','2352x2352-opaque','1x16383','2336x2336-alpha','extended2048','lossless.webp','16383x17')):
        blevels.extend([spent-1,spent,spent+1])
    for b in sorted(set(blevels)):
        a=probe(old,p,b);c=probe(new,p,b)
        assert a[:4]==c[:4] and (a[0]!=1 or a[4:]==c[4:]),(p,b,a,c)
        if b==limit:results[p.name]={'accepted':c[0]==1,'detail':c[1],'minMeasuredUnits':spent}
        else:edge_count+=1
 for p in [normal/'cap3072.webp',edges/'2352x2352-opaque.webp',edges/'4096x4096-opaque.webp',normal/'replica2048.webp',normal/'baseline.jpg']:
    med={}
    for k,exe in [('before',oldgui),('after',newgui)]:
        durations=[]
        for _ in range(7):
            with tempfile.TemporaryDirectory() as d:
                row=next(csv.DictReader(io.StringIO(subprocess.check_output([exe,d,'ok','1','160',p],text=True))))
                durations.append(int(row['ns'])/1e6)
        med[k]={'medianMs':round(median(durations),4),'status':int(row['ok']),'detail':int(row['detail'])}
    assert [med['before'][k] for k in ('status','detail')]==[med['after'][k] for k in ('status','detail')],p
    bench[p.name]=med
 print(json.dumps({'edgeBudgetComparisons':edge_count,'defaultBudgetComparisons':results,'timings':bench},indent=2))
if __name__=='__main__':run(*sys.argv[1:])
