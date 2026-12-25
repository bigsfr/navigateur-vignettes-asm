"""Prepare source copies only. Never change tracked main.asm or run the standard app."""
import argparse,pathlib as p
ap=argparse.ArgumentParser();ap.add_argument('--before-main',type=p.Path,required=True);ap.add_argument('--work',type=p.Path,required=True);a=ap.parse_args()
root=p.Path(__file__).resolve().parents[2];work=a.work.resolve();assert work.is_dir()
fixture=work/'ui-fixtures';fixture.mkdir(exist_ok=True)
path=str(fixture);assert path.isascii() and '"' not in path and len(path)<200
for kind,source in [('before-ui',a.before_main),('fixed-ui',root/'main.asm')]:
 s=source.read_text(encoding='utf-8-sig')
 old=r'szDefDir db "E:\pnperso",0'
 assert s.count(old)==1 and s.count('    call TreeAddDrives\n    lea rcx,[curDir]')==1
 s=s.replace(old,'szDefDir db "'+path+'",0')
 s=s.replace('    call TreeAddDrives\n    lea rcx,[curDir]','    xor ecx,ecx\n    lea rdx,[szDefDir]\n    call TreePopulate ; isolated test tree only\n    lea rcx,[curDir]')
 assert r'E:\pnperso' not in s
 (work/f'main-{kind}.asm').write_text(s,encoding='utf-8')
