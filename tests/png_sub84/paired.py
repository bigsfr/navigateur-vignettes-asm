"""One process, alternating call order baseline/candidate, guard-aligned.
Usage: python paired.py PAIR_EXECUTABLE INPUT_DIRECTORY [n=15]
"""
import pathlib,subprocess,sys,statistics,random,json
exe=pathlib.Path(sys.argv[1]).resolve();d=pathlib.Path(sys.argv[2]);ng=int(sys.argv[3]) if len(sys.argv)>3 else 15
paths=sorted(d.glob('*.png'));random.Random(32934).shuffle(paths)
for p in paths:
 s=subprocess.check_output([exe,p,'160','-',str(ng)],timeout=120).decode().split()
 assert len(s)==5+ng*2,(p,s)
 ts=list(map(float,s[5:]));a,b=ts[:ng],ts[ng:]
 ratio=[x/y for x,y in zip(a,b)];med=statistics.median
 print(json.dumps(dict(scene=p.stem,work=int(s[4]),baseline_ms=round(med(a),3),optimized_ms=round(med(b),3),
       median_pair_speed=round(med(ratio),3),q25_q75=[round(sorted(ratio)[i],3) for i in [ng//4,3*ng//4]],raw=[a,b])),flush=True)
