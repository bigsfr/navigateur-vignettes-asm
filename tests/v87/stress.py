"""Actual worker publication/eviction code; project pthread & OS adapters.
Then run candidate full release only after publishers join, as in production."""
from pathlib import Path
import tempfile,subprocess,sys
R=Path(sys.argv[1]).resolve();sc=(R/'tests/resident_wake/check.py').read_text()
assert 'cmp dword [workersActive],0\n    je .quiet' in (R/'main.asm').read_text()
sc=sc[:sc.index('with tempfile.TemporaryDirectory()')]
env={'__file__':str(R/'tests/resident_wake/check.py')}
sys.argv=[sys.argv[0],str(R/'main.asm')]
exec(compile(sc,'extract production entry points','exec'),env)
a=env['a']+'\nsection .text\nglobal InventoryRelease87\n%include "inventory_release87.inc"\n'
c=(R/'tests/resident_wake/test.c').read_text()
i=c.index('int main(void){')
test=c[c.index(' /* concurrent publishers cannot reuse'):c.index(' ResidentReset();assert(ResidentNext(0)==N);')]
c=c[:i]+'''void WIN InventoryRelease87(void);
int main(void){
  entries=calloc(32768,SIZE);live=calloc(32768,sizeof *live);assert(entries&&live);
  for(unsigned rep=0;rep<12;rep++){
  memset(entries,0,32768*SIZE);
'''+test+'''
  InventoryRelease87();
  for(unsigned j=0;j<count;j++){assert(!live[j]);assert(!*thumb(j));}
  assert(!repeatDelete);
 }
 puts("PASS 12 independent generations x 4 publishers x 20,000 claim attempts, concurrent UI eviction, then quiescent release: no double delete, no surviving handle");
 return 0;
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d);(p/'r.asm').write_text(a);(p/'r.c').write_text(c)
 subprocess.run(['nasm','-I'+str(R)+'/', '-f','elf64',str(p/'r.asm'),'-o',str(p/'r.o')],check=True)
 subprocess.run(['cc','-O2','-pthread','-no-pie',str(p/'r.c'),str(p/'r.o'),'-o',str(p/'r')],check=True)
 subprocess.run([str(p/'r')],check=True)
