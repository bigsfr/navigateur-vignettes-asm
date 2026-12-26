"""Both engines must accept exact unit count, reject one less; include alpha."""
from pathlib import Path
from early_verify import probe
import sys,json
old,new,normal,edges=map(lambda x:Path(x).resolve(),sys.argv[1:])
r={}
for p in [normal/'small.webp',normal/'rawalpha-filter0.webp',normal/'extended2048.webp',edges/'2336x2336-opaque.webp',edges/'2337x2336-opaque.webp',edges/'1x16383-alpha.webp',edges/'16383x17-alpha.webp']:
    initial=1_500_000_000;ref=probe(old,p,initial);assert ref[0]==1
    n=initial-ref[4];out=[]
    for b in (n-1,n,n+1):
        a=probe(old,p,b);c=probe(new,p,b)
        assert a==c,(p,b,a,c)
        if b<n:assert a[0]==0 and a[1]==33
        else:assert a[0]==1 and a[4]==b-n and a[5]==ref[5],(p,b,a,ref)
        out.append({'budget':b,'accepted':bool(c[0]),'reasonDetail':c[1]})
    r[p.name]=out
print(json.dumps(r,indent=2))
