from pathlib import Path as P
import os,subprocess as S,tempfile
R=P(__file__).resolve().parents[2];H=P(__file__).resolve().parent
with tempfile.TemporaryDirectory(prefix='exr93-simd-') as name:
 d=P(name);o=d/'simd.o';exe=d/'test';S.run([os.environ.get('NASM','nasm'),'-f','elf64','-I',str(R)+'/',str(H/'simd.asm'),'-o',str(o)],check=True);S.run(['cc','-O3','-Wall','-Wextra','-Werror','-no-pie',str(H/'simd.c'),str(o),'-o',str(exe)],check=True);S.run([str(exe)],check=True)
