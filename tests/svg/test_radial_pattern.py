#!/usr/bin/env python3
"""Synthetic regressions for bounded radial gradients and one-rect patterns.
No external resources, no private samples. Compare to librsvg in memory."""
import numpy as np
from test_fx_librsvg import build, run_asm, Rsvg

def doc(defs, shape, w=100,h=80):
    return f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}"><defs>{defs}</defs>{shape}</svg>'
def rg(attrs='',id='g'):
    return f'<radialGradient id="{id}" {attrs}><stop stop-color="#ff0000"/><stop offset="1" stop-color="#0000ff"/></radialGradient>'
def pat(attrs='',child='<rect x="0" y="-.5" width="1" height="2" style="fill:black;stroke:none"/>',id='g'):
    return f'<pattern id="{id}" patternUnits="userSpaceOnUse" width="4" height="1" {attrs}>{child}</pattern>'
fill='<rect width="100" height="80" fill="url(#g)"/>'
cases=[
    ('radial_center',doc(rg(),fill)),
    ('radial_focus',doc(rg('fx="25%" fy="40%" gradientTransform="rotate(30 .5 .5)"'),fill)),
    ('radial_user',doc(rg('gradientUnits="userSpaceOnUse" cx="30" cy="50" r="32" fx="20" fy="55" gradientTransform="matrix(1.2,.3,-.25,.8,12,4)"'),fill)),
    ('radial_reflect',doc(rg('r=".2" spreadMethod="reflect"'),fill)),
    ('radial_repeat',doc(rg('r=".2" spreadMethod="repeat"'),fill)),
    ('radial_href',doc(rg('cx=".4" r=".7"','p')+'<radialGradient id="g" href="#p" cy=".3"/>',fill)),
    ('radial_stroke',doc(rg(),'<circle cx="50" cy="40" r="30" fill="none" stroke="url(#g)" stroke-width="10"/>')),
    ('pattern_axis',doc(pat('patternTransform="scale(8)"'),fill)),
    ('pattern_rot',doc(pat('patternTransform="rotate(40) scale(4,8)"'),fill)),
    ('pattern_href',doc(pat('patternTransform="scale(3)"',id='p')+'<pattern id="g" href="#p" patternTransform="rotate(25) scale(6)"/>',fill)),
    ('pattern_clip',doc(pat('patternTransform="scale(7)"')+'<clipPath id="c"><circle cx="50" cy="40" r="28"/></clipPath>','<rect width="100" height="80" fill="url(#g)" clip-path="url(#c)"/>')),
    ('pattern_stroke',doc(pat('patternTransform="scale(8)"'),'<circle cx="50" cy="40" r="30" fill="none" stroke="url(#g)" stroke-width="10"/>')),
]
def composite(rgba):
    a=rgba[:,:,3:4].astype(float)/255.0
    return rgba[:,:,:3].astype(float)*a+255*(1-a)
def main():
    build();ref=Rsvg();n=0
    for name,s in cases:
        for target in (64,160,256):
            r=run_asm(s,target);assert r['rc']==1 and r['regsOk']==1,(name,r['rc'],r['detail'])
            a=composite(r['rgba']);b=composite(ref.render(s,r['outW'],r['outH']));d=np.abs(a-b)
            mean=d.mean();frac=(d.max(2)>32).mean()
            print(name,target,round(mean,4),round(frac,5))
            # Transformed repeating tiles use point samples rather than
            # librsvg tile filtering. Allow modest AA differences.
            if name.startswith('pattern') and target==64:
                assert mean<5.0 and frac<.07,(name,target,mean,frac)
            elif name.startswith('pattern'):
                assert mean<2.0 and frac<.03,(name,target,mean,frac)
            else:
                assert mean<2.0 and frac<.03,(name,target,mean,frac)
            n+=1
    # Exact integer-aligned axis case vs independent analytic samples:
    # tile width=32 CSS pixels, rect width=8, scale 2 device pixels.
    exact=doc(pat('patternTransform="scale(8)"'),'<rect width="80" height="80" fill="url(#g)"/>',80,80)
    r=run_asm(exact,160);assert r['rc']==1
    expected=np.zeros((160,160,4),np.uint8)
    expected[:,np.arange(160)%64<16,3]=255
    assert np.array_equal(r['rgba'],expected)
    assert np.array_equal(r['rgba'],ref.render(exact,160,160))
    bad=[
        doc(rg('fr=".1"'),fill),
        doc(rg('r="-1"'),fill),
        doc('<pattern id="g" width=".4" height=".1"><rect width="1" height="1" fill="black"/></pattern>',fill),
        doc(pat('x="1"'),fill),
        doc(pat('viewBox="0 0 4 1"'),fill),
        doc(pat(child='<rect width="1" height="1" fill="black" opacity=".5"/>'),fill),
        doc(pat(child='<rect width="1" height="1" fill="black"/><rect width="2" height="1" fill="red"/>'),fill),
        doc(pat(child='<rect width="1" height="1" fill="black" transform="rotate(20)"/>'),fill),
        doc('<pattern id="g" href="#g"/>',fill),
        doc('<pattern id="g" href="external.svg#p"/>',fill),
        doc(pat(child='<rect width="1" height="1" style="fill:black;stroke:red"/>'),fill),
    ]
    for s in bad:
        r=run_asm(s,160);assert r['rc']==4 and r['detail']==5 and r['regsOk']==1,(r['rc'],r['detail'])
    print(f'{n} rendered reference comparisons; {len(bad)} explicit refusals')
if __name__=='__main__':main()
