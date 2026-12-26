"""Generate large benign WebP near decoder-budget and WebP dimension edges."""
from PIL import Image
from pathlib import Path
import numpy as np
def generate(folder):
 p=Path(folder);p.mkdir(exist_ok=True,parents=True)
 for w,h in [(2336,2336),(2337,2336),(2352,2352),(2353,2352),(16383,1),(1,16383),(16383,17),(17,16383),(4096,4096)]:
    im=Image.new('RGB',(w,h),(12,23,34))
    im.save(p/f'{w}x{h}-opaque.webp',quality=75,method=0)
    if w==4096 or w==2353:continue
    im=im.convert('RGBA')
    # Genuine compressed nonconstant ALPH; covers padded/unpadded dimensions.
    alpha=Image.fromarray(np.array([[0,37],[128,255]],np.uint8)).resize(im.size,Image.Resampling.NEAREST);im.putalpha(alpha)
    im.save(p/f'{w}x{h}-alpha.webp',quality=75,method=0)
if __name__=='__main__':
 import sys;generate(sys.argv[1])
