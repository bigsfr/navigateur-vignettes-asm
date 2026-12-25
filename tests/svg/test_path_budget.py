#!/usr/bin/env python3
"""Regression SVG: finer per-command/group/curve budget; synthetic fixtures only."""
import test_svg as t

def svg(path):
    return '<svg viewBox="0 0 2048 1433"><path d="' + path + '"/></svg>'

def main():
    t.build()
    # Many tiny closed contours, eight explicit straight cubic segments each.
    # Their coordinates are unique; no reference to a user-supplied image.
    paths = []
    for i in range(5400):
        x, y = (i % 90) * 22, (i // 90) * 22
        pts = [(x+2,y), (x+4,y), (x+4,y+2), (x+4,y+4),
               (x+2,y+4), (x,y+4), (x,y+2), (x,y)]
        parts = [f'M{x} {y}']
        for u,v in pts:
            parts.append(f'C{u} {v} {u} {v} {u} {v}')
        paths.append(' '.join(parts) + ' Z')
    r = t.run(svg(' '.join(paths)), 160)
    assert r.get('rc') == 1 and r['regsOk'] == 1, {k:v for k,v in r.items() if k not in ('pixels','rgba')}
    # Explicit vs implicit argument groups: same pixels.
    a=t.run(svg('M0 0 C100 0 200 50 300 100 C200 300 100 200 0 0 Z'),160)
    b=t.run(svg('M0 0 C100 0 200 50 300 100 200 300 100 200 0 0 Z'),160)
    assert a['rc']==b['rc']==1 and a['pixels']==b['pixels']
    # Close-only commands generate little geometry: must still be charged.
    r=t.run(svg('M0 0 ' + 'Z '*310000),160)
    assert r.get('rc')==0 and r['detail']==33, (r.get('rc'),r.get('detail'))
    # Implicit numerical groups also exhaust the bounded work or geometry.
    r=t.run(svg('M0 0 L' + '1 1 '*200000),160)
    assert r.get('rc')==0 and r['detail'] in (3,33), (r.get('rc'),r.get('detail'))
    # Bad/truncated group cannot return successful pixels.
    r=t.run(svg('M0 0 C1 1 2'),160)
    assert r.get('rc')==0, r.get('rc')
    print('OK: complex path, exact implicit/explicit, opcode/group caps, truncated arguments')
if __name__=='__main__':
    main()
