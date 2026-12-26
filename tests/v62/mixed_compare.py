"""Compare exact V61/V62 profile test binaries on identical synthetic files.
Arguments: baseline test executable, candidate test executable, fixture dir, JXL path.
Real decode/cache code, API shims as tests/profile/probe.c; no Windows GDI claim.
"""
import pathlib as P,os,sys,subprocess as S,tempfile,re,statistics
old,new,fixtures,jxl=map(lambda x:P.Path(x).resolve(),sys.argv[1:]); paths=sorted(p for p in fixtures.iterdir() if p.suffix in ('.png','.jpg','.webp','.bmp','.gif','.svg'))+[jxl];assert len(paths)==19
stats={};digests=[]
for rep in range(3):
 for name,exe in ((('old',old),('new',new)) if rep%2==0 else (('new',new),('old',old))):
  with tempfile.TemporaryDirectory() as td:
   q=S.run([str(exe),td,*map(str,paths)],env=dict(os.environ,NAV_PROFILE='1'),text=True,capture_output=True,timeout=60,check=True);s=q.stdout;digests.append(re.search(r'digest ([a-f0-9]+)',s).group(1));print(name,rep,'digest',digests[-1]);
   for fmt,hit,n,fail,avg,look,read,decode,resize,gdi,enqueue in re.findall(r'format=(\w+)\s+cache=(\w+)\s+n=(\d+) fail=(\d+) mean_us=(\d+) lookup=(\d+) read=(\d+) decode\+dispatch=(\d+) resize=(\d+) gdi=(\d+) enqueue=(\d+)',s):
    assert fail=='0';stats.setdefault((name,fmt,hit),[]).append((int(avg),int(decode),int(read),int(resize),int(look)))
   for ph,t in re.findall(r'pass (\d) wall_ms [\d.]+ cpu_ms ([\d.]+)',s):stats.setdefault((name,'TOTAL',ph),[]).append((float(t),))
assert len(set(digests))==1
for fmt,hit in sorted({(f,h) for k,f,h in stats}):
 print(fmt,hit,'median mean/decode/read/resize/lookup (total CPU ms)',*[tuple(round(statistics.median(v),3) for v in zip(*stats[k,fmt,hit])) for k in ('old','new')])
