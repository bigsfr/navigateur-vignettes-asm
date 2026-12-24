#!/usr/bin/env python3
"""v40 nearest-neighbor pixelise : reference + controles statiques.

Regle documentee : pixel si max(w,h)<=128 OU extension
ani/ico/cur/gra/pi/iaf. Upscale facteur entier maximal tenant
dans thumbSize, cible=source*k. Downscale nearest centre.
Peinture StretchBlt COLORONCOLOR si drapeau entree+380, sinon
HALFTONE. Cache rendu version RENDER_VERSION (ancien cache flou
rejete) ; assertions version/cache/log dynamiques, lues dans
main.asm (APP_VERSION / RENDER_VERSION), jamais figees ici.
Grandes photos : bilineaire MakeThumb inchange.
"""
import pathlib, re, sys
ROOT = pathlib.Path(__file__).resolve().parent.parent
src = (ROOT/"main.asm").read_text()

def is_pixel(w,h,ext=""):
    return max(w,h)<=128 or ext.lower() in {"ani","ico","cur","gra","pi","iaf"}

def target(w,h,thumb=160):
    if is_pixel(w,h):
        k=min(thumb//w, thumb//h)
        if k>1: return w*k,h*k
    # ratio fit (downscale ou photo)
    if w>=h: return thumb, max(1,thumb*h//w)
    return max(1,thumb*w//h), thumb

def nearest(px,w,h,tw,th):
    out=[]
    for y in range(th):
        sy=min(h-1, ((2*y+1)*h)//(2*th))
        for x in range(tw):
            sx=min(w-1, ((2*x+1)*w)//(2*tw))
            out.append(px[sy*w+sx])
    return out

fails=[]
def check(name,cond):
    print(("OK  " if cond else "FAIL"),name)
    if not cond: fails.append(name)

# ANI Jerome 32x32 -> 160x160 k=5, blocs 5x5 exacts, aucune couleur nouvelle
px=[(x*8,y*8,(x^y)*8) for y in range(32) for x in range(32)]
tw,th=target(32,32); out=nearest(px,32,32,tw,th)
check("ANI 32x32 cible 160x160", (tw,th)==(160,160))
check("ANI blocs 5x5 exacts", all(out[y*160+x]==px[(y//5)*32+(x//5)] for y in range(160) for x in range(160)))
check("ANI aucune couleur nouvelle", set(out)==set(px))
# ICO 256 (ext) downscale nearest 160, aucune couleur nouvelle
px2=[(x,y,x^y) for y in range(256) for x in range(256)]
check("ICO 256 pixel par extension", is_pixel(256,256,"ico"))
tw,th=target(256,256); out2=nearest(px2,256,256,tw,th)
check("ICO 256->160 nearest sans melange", (tw,th)==(160,160) and set(out2)<=set(px2))
# Wide one-pixel-high sprites must use center-aligned samples across the
# full source width, preserving every channel without interpolation.
strip=[(x,x^0xA5,255-x,x) for x in range(256)]
tw,th=target(256,1)
sampled=nearest(strip,256,1,tw,th)
expected=[strip[((2*x+1)*256)//(2*tw)] for x in range(tw)]
check("sprite 256x1 cible 160x1", (tw,th)==(160,1))
check("sprite 256x1 centres exacts et canaux preserves", sampled==expected)
# GRA 480x296 pixel art downscale
check("GRA 480x296 pixel par extension", is_pixel(480,296,"gra"))
check("PI pixel par extension", is_pixel(480,296,"pi"))
# seuil
check("seuil 128 inclus", is_pixel(128,32,"png"))
check("129 photo non pixel", not is_pixel(129,129,"jpg"))
check("grande photo 1920x1080 non pixel", not is_pixel(1920,1080,"jpg"))
check("petite 74x96 IAF pixel", is_pixel(74,96,"iaf"))
# statiques assembleur
for name,pat in [
    ("seuil PIXEL_MAX 128", "%define PIXEL_MAX 128"),
    ("COLORONCOLOR=3", "%define COLORONCOLOR 3"),
    ("chemin nearest", ".nearest:"),
    ("facteur entier", "upscale pixel : facteur entier"),
    ("drapeau entree+380 pose", "mov [rcx+380],eax"),
    ("peinture COLORONCOLOR", "mov edx,COLORONCOLOR"),
    ("peinture HALFTONE photos", "mov edx,HALFTONE"),
    ("cache drapeau pixel", "mov [rax+20],ecx"),
]:
    check("asm "+name, pat in src)
# version / cache / log : dynamiques, source unique main.asm.
# APP_VERSION pilote titre et nom de log ; RENDER_VERSION (gelee,
# independante de la version applicative) est ecrite dans le cache
# et doit tomber dans la fenetre de versions acceptees a la lecture.
m=re.search(r'%define APP_VERSION "(v\d+)"',src)
check("asm APP_VERSION defini", m is not None)
app_version=m.group(1) if m else None
check("asm titre depuis APP_VERSION",
      'szTitle db "Navigateur de vignettes ",APP_VERSION,' in src)
check("asm log depuis APP_VERSION",
      'szLogName db "navigateur-",APP_VERSION,".log",0' in src)
check("asm log versionne courant",
      app_version is not None and f"navigateur-{app_version}.log" in src)
m=re.search(r"%define RENDER_VERSION (\d+)",src)
check("asm RENDER_VERSION defini", m is not None)
render_version=int(m.group(1)) if m else None
check("asm cache ecrit RENDER_VERSION",
      "mov dword [rax+16],RENDER_VERSION" in src)
accepted=[int(v) for v in re.findall(r"cmp dword \[rax\+16\],(\d+)",src)]
check("asm cache fenetre acceptee presente", len(accepted)>=2)
check("asm cache RENDER_VERSION acceptee",
      render_version is not None and len(accepted)>=2
      and min(accepted)<=render_version<=max(accepted))
check("bilineaire conserve", ".table:" in src and "BILINEAIRE" in src)
print("ECHECS:",fails if fails else "aucun")
sys.exit(1 if fails else 0)
