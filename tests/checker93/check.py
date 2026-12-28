#!/usr/bin/env python3
"""Production V92/V93 checker (Win64 ABI), synthetic pixels and independent oracle."""
from pathlib import Path as P
import os,subprocess as S,sys,tempfile,re
R=P(__file__).resolve().parents[2];B=P(sys.argv[1]).resolve();H=P(__file__).resolve().parent
old=(B/'thumb_checker.inc').read_text().replace('ThumbCheckerBgra:', 'CheckerOld:').replace('checker','old_checker')
new=(R/'thumb_checker.inc').read_text().replace('ThumbCheckerBgra:', 'CheckerNew:')
with tempfile.TemporaryDirectory(prefix='checker93-') as name:
 d=P(name);a=d/'check.asm';a.write_text('BITS 64\ndefault rel\n%define WORKER_STORAGE 1\nglobal CheckerOld,CheckerNew\n'+old+'\n'+new+'\nsection .note.GNU-stack noalloc noexec nowrite progbits\n');o=d/'check.o';S.run([os.environ.get('NASM','nasm'),'-f','elf64',str(a),'-o',str(o)],check=True);exe=d/'test';S.run(['cc','-O3','-Wall','-Wextra','-Werror',str(H/'bench.c'),str(o),'-o',str(exe)],check=True);S.run([str(exe)],check=True)
