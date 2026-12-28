"""Execute the actual NASM routines using deterministic Win64-ABI doubles.
Linux x86-64 with AVX2, NASM and GCC. No real directory enumeration/deletion.
Run: python3 tests/ui_cache/check.py
"""
from pathlib import Path
import os
import re
import subprocess
import tempfile

here = Path(__file__).resolve().parent
src = (here.parents[1] / "main.asm").read_text(encoding="utf-8")
blocks = []
for name in ("PruneCache", "ParseCacheName", "TreeInsert", "TreeDummy", "WndProc"):
    m = re.search(r"^" + name + r":.*?(?=^\w+:|^section |\Z)", src, re.M | re.S)
    assert m, name
    blocks.append(m[0])
body = re.sub(r";[^\n]*", "", "\n".join(blocks))
defs = "\n".join(re.findall(r"^%define [^\n]+", src, re.M))
calls = set(re.findall(r"^\s*call\s+(\w+)", body, re.M))
mocks = set("""HeapAlloc HeapFree GetProcessHeap lstrlenA lstrcpyA SendMessageA
FindFirstFileA FindNextFileA FindClose GetLastError wsprintfA DeleteFileA CacheIndexInsert
CacheIndexRemove LogFmt5 GetClientRect InvalidateRect DefWindowProcA""".split())
regs = set("rbp rax rsp rcx rdx rdi rsi rbx".split()) | {"r"+str(i) for i in range(8,16)}
variables = set(re.findall(r"\[(\w+)", body)) - regs
code = ["bits 64", "default rel", defs, "section .text", body]
code += ["extern "+n for n in sorted(mocks)]
code += [n+": xor eax,eax\n ret" for n in sorted(calls-mocks-set(re.findall(r"^(\w+):",body,re.M)))]
code += ["global "+n for n in ("TreeInsert","TreeDummy","PruneCache","WndProc","probe_rdi")]
# SysV wrapper : change RDI before calling the Windows callback. Return the actual value.
code += ["""probe_rdi:
 sub rsp,40
 mov edx,edi
 mov edi,0x76543210
 xor ecx,ecx
 xor r8d,r8d
 xor r9d,r9d
 call WndProc
 mov rax,rdi
 add rsp,40
 ret
section .bss"""]
code += ["alignb 8\nglobal "+n+"\n"+n+": resb 320" for n in sorted(variables)]
code += ["section .note.GNU-stack noalloc noexec nowrite progbits"]
with tempfile.TemporaryDirectory() as tmp:
    wd=Path(tmp)
    (wd/"routines.asm").write_text("\n".join(code))
    for cmd in ([os.environ.get("NASM","nasm"),"-f","elf64","routines.asm","-o","routines.o"],
                ["cc","-Wall","-Wextra","-Werror","-no-pie",str(here/"mocks.c"),"routines.o","-o","check"],
                ["./check"]):
        subprocess.run(cmd,cwd=wd,check=True)
