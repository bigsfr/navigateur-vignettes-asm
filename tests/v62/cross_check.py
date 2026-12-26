import pathlib as P, subprocess as S,tempfile,statistics,re
R=P.Path(__file__).resolve().parents[2];new=(R/'webp.inc').read_text()
with tempfile.TemporaryDirectory() as td:
 p=P.Path(td);s='bits 64\ndefault rel\nsection .text\nglobal WlInverseCrossColor\n'+new[new.index('WlInverseCrossColor:'):new.index('; WlInverseTransforms ->')]+'\nsection .note.GNU-stack noalloc noexec nowrite progbits\n';(p/'x.asm').write_text(s);S.run(['nasm','-f','elf64',str(p/'x.asm'),'-o',str(p/'x.o')],check=True);S.run(['cc','-O2','-fno-tree-vectorize',str(R/'tests/v62/cross_probe.c'),str(p/'x.o'),'-o',str(p/'probe')],check=True);log=S.check_output([str(p/'probe')],text=True);print(log);d={}
 for k,t in re.findall(r'cross (\S+) ([\d.]+) ms',log):d.setdefault(k,[]).append(float(t))
 print('medians C reference / NASM SIMD',*[statistics.median(d[k]) for k in ('reference-C','new')])
