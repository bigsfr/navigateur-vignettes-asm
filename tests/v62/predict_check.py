import pathlib as P, subprocess as S,tempfile,statistics,re,os
R=P.Path(__file__).resolve().parents[2]
def run(x,**kw):return S.run(x,check=True,capture_output=True,**kw).stdout
old=run(['git','-C',str(R),'show','ea57f9effd98014376bf24401b2a64c27de4330b:webp.inc']).decode();new=(R/'webp.inc').read_text()
with tempfile.TemporaryDirectory() as td:
 p=P.Path(td);asm='bits 64\ndefault rel\nsection .text\nglobal TestPredict,TestPredictOld\n'
 for name,src in [('TestPredictOld',old),('TestPredict',new)]:
  part=src[src.index('WlAvg2:'):src.index('; rcx=ARGB/BGRA memory, rdx=pixel count.')];part=part.replace('WlAvg2',name+'Avg2').replace('WlPredict',name+'Inner');asm+=part+f'\n{name}:\n mov eax,ecx\n mov ecx,r8d\n mov r8d,r9d\n mov r9d,[rsp+40]\n jmp {name}Inner\n'
 (p/'p.asm').write_text(asm+'\nsection .note.GNU-stack noalloc noexec nowrite progbits\n');run(['nasm','-f','elf64',str(p/'p.asm'),'-o',str(p/'p.o')]);run(['cc','-O2',str(R/'tests/v62/predict_probe.c'),str(p/'p.o'),'-o',str(p/'probe')]);log=run([str(p/'probe')]).decode();print(log);d={}
 for m,k,t in re.findall(r'mode (\d+) (old|new) ([\d.]+) ms',log):d.setdefault((m,k),[]).append(float(t))
 for m in '11','12','13':print(m,'median',statistics.median(d[m,'old']),statistics.median(d[m,'new']))
