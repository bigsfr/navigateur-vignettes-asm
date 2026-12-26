#!/usr/bin/env python3
"""Compare toutes les constantes NASM avec la référence AOMedia indépendante.
Usage: python3 check_qmatrix_tables_v84.py /chemin/av1/common/quant_common.c
La source libaom (non livrée) n'est utilisée que par cette vérification.
"""
import argparse, hashlib, re
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__);p.add_argument('aom',type=Path);args=p.parse_args()
aom=args.aom.read_text()
aom=re.search(r'static const qm_val_t iwt_matrix_ref\[[^=;]+?=\s*\{(.*?)\n\};',aom,re.S)[1]
tables=Path(__file__).resolve().parents[2].joinpath('avif3.inc').read_text()
matrix={}
for m in re.finditer(r'^A3_QM_(\d+)x(\d+):\n((?:\s*db [^\n]+\n)+)',tables,re.M):
    w,h=map(int,m.group(1,2))
    arr=bytes(map(int,re.findall(r'\b\d+\b',m[3])))
    assert len(arr)==30*w*h,(w,h,len(arr))
    matrix[w,h]=arr
assert len(matrix)==14
count=0; shapes={}
for m in re.finditer(r'/\*\s*Size (\d+)x(\d+)\s*\*/([^/]+)',aom):
    w,h=map(int,m.group(1,2)); seq=shapes.get((w,h),0)
    vals=bytes(map(int,re.findall(r'\b\d+\b',m[3])))
    # libaom's coefficient index for (x,y) is x*h+y; NASM uses y*w+x.
    assert len(vals)==w*h
    row_major=bytes(vals[x*h+y] for y in range(h) for x in range(w))
    assert row_major==matrix[w,h][seq*w*h:(seq+1)*w*h],(w,h,seq)
    shapes[w,h]=seq+1; count+=len(vals)
assert count==100320 and len(shapes)==14 and set(shapes.values())=={30}
print(f'AOMedia: {count} coefficients identiques, 15 niveaux, 2 familles, 14 matrices physiques.')
print('SHA256 reference AOMedia:',hashlib.sha256(args.aom.read_bytes()).hexdigest())
