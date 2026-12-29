#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Offline glyph table generation for F56 integer-coordinate polygon transport.

Roboto Regular and Noto Sans CJK KR Regular, licensed OFL-1.1; see docs/.
Uses FreeType hinting (matplotlib), fontTools, and libgeos_c (>=3.10).
No vehicle access. Firmware uses only generated integer polygons, not those libraries.
"""
import argparse, ctypes as C, math, tempfile
from pathlib import Path
from functools import lru_cache
from fontTools.ttLib import TTFont
from fontTools import subset
import matplotlib.ft2font as ft
from matplotlib.path import Path as MPath

G=C.CDLL('libgeos_c.so.1')
P=C.c_void_p; I=C.c_int; D=C.c_double; U=C.c_uint; S=C.c_char_p
def fn(name,ret,args):
    f=getattr(G,name);f.restype=ret;f.argtypes=args;return f
fn('initGEOS',None,[P,P])(None,None)
read=fn('GEOSGeomFromWKT',P,[S]); destroy=fn('GEOSGeom_destroy',None,[P])
union=fn('GEOSUnion',P,[P,P]); difference=fn('GEOSDifference',P,[P,P]); buffer=fn('GEOSBuffer',P,[P,D,I])
precision=fn('GEOSGeom_setPrecision',P,[P,D,I]); tri=fn('GEOSConstrainedDelaunayTriangulation',P,[P])
ngeo=fn('GEOSGetNumGeometries',I,[P]); getgeo=fn('GEOSGetGeometryN',P,[P,I])
typ=fn('GEOSGeomTypeId',I,[P]); exterior=fn('GEOSGetExteriorRing',P,[P])
seq=fn('GEOSGeom_getCoordSeq',P,[P]); size=fn('GEOSCoordSeq_getSize',I,[P,C.POINTER(U)])
getx=fn('GEOSCoordSeq_getX',I,[P,U,C.POINTER(D)])
gety=fn('GEOSCoordSeq_getY',I,[P,U,C.POINTER(D)])
geoarea=fn('GEOSArea',I,[P,C.POINTER(D)]); empty=fn('GEOSisEmpty',C.c_byte,[P]); valid=fn('GEOSMakeValid',P,[P])
nholes=fn('GEOSGetNumInteriorRings',I,[P]); simplify=fn('GEOSTopologyPreserveSimplify',P,[P,D])

LATIN='0123456789:.km'
KOREAN='도착시간남은거리'
MIN_SIZE=8
MAX_SIZE=34
def cross(a,b,c):return (b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0])
def hull(points):
    p=sorted(set(points));l=[];u=[]
    for q in p:
        while len(l)>1 and cross(l[-2],l[-1],q)<=0:l.pop()
        l.append(q)
    for q in p[::-1]:
        while len(u)>1 and cross(u[-2],u[-1],q)<=0:u.pop()
        u.append(q)
    return l[:-1]+u[:-1]
def area(p):return abs(sum(a[0]*b[1]-b[0]*a[1] for a,b in zip(p,p[1:]+p[:1])))
def merge(shapes, compact=False):
    # Each hull is convex, 3..8 vertices. Allow small quantization-only
    # gaps in the compact version; never join disjoint strokes.
    allowance=2 if compact else 0
    while True:
        best=None
        for i,p in enumerate(shapes):
            for j in range(i+1,len(shapes)):
                q=shapes[j]
                if not set(p)&set(q):continue
                h=hull(p+q)
                if len(h)>8:continue
                extra=area(h)-area(p)-area(q)
                if extra<0 or extra>2 or extra>allowance:continue
                score=(-extra,len(p)+len(q)-len(h),area(h),-len(h))
                if best is None or score>best[0]:best=score,i,j,h
        if best is None:return shapes
        _,i,j,h=best
        allowance-=area(h)-area(shapes[i])-area(shapes[j])
        shapes[i]=h;shapes.pop(j)
def polygons(g):
    if not g or empty(g):return
    if typ(g)==3:yield g
    elif typ(g) in (6,7):
        for i in range(ngeo(g)):yield from polygons(getgeo(g,i))
def pts(g):
    s=seq(exterior(g));n=U();size(s,C.byref(n));out=[]
    for i in range(n.value-1):
        x=D();y=D();getx(s,i,C.byref(x));gety(s,i,C.byref(y))
        out.append((int(round(x.value)),int(round(y.value))))
    return out
def mid(a,b):return ((a[0]+b[0])/2,(a[1]+b[1])/2)
def flatten(a,b,d,tol=.12):
    # quadratic Bézier subdivision: preserve curvature, not rectangular glyphs.
    if math.dist(b,mid(a,d))<tol:return [d]
    ab=mid(a,b);bd=mid(b,d);m=mid(ab,bd)
    return flatten(a,ab,m,tol)+flatten(m,bd,d,tol)
def cubic(a,b,c,d,tol=.12):
    if max(math.dist(b,((2*a[0]+d[0])/3,(2*a[1]+d[1])/3)),math.dist(c,((a[0]+2*d[0])/3,(a[1]+2*d[1])/3)))<tol:return [d]
    ab=mid(a,b);bc=mid(b,c);cd=mid(c,d);abc=mid(ab,bc);bcd=mid(bc,cd);m=mid(abc,bcd)
    return cubic(a,ab,abc,m,tol)+cubic(m,bcd,cd,d,tol)
def outlines(font,c,em,hint_mode=False):
    font.set_size(em,72)
    g=font.load_char(ord(c),flags=(ft.LoadFlags.FORCE_AUTOHINT|ft.LoadFlags.TARGET_MONO) if c in KOREAN or hint_mode else (ft.LoadFlags.NO_HINTING|ft.LoadFlags.NO_BITMAP))
    v,codes=font.get_path()
    contours=[];path=[]
    for coords,code in MPath(v,codes).iter_segments(curves=True,simplify=False):
        points=[(float(coords[i]),-float(coords[i+1])) for i in range(0,len(coords),2)]
        if code==MPath.MOVETO:
            if len(path)>2:contours.append(path)
            path=[points[0]]
        elif code==MPath.LINETO:path.append(points[0])
        elif code==MPath.CURVE3:path+=flatten(path[-1],*points)
        elif code==MPath.CURVE4:path+=cubic(path[-1],*points)
        elif code==MPath.CLOSEPOLY:
            if len(path)>2:contours.append(path)
            path=[]
    if len(path)>2:contours.append(path)
    return contours,max(1,int(round(g.horiAdvance/64)))
def makegeom(contours):
    def signed(path):
        return sum(a[0]*b[1]-b[0]*a[1] for a,b in zip(path,path[1:]+path[:1]))
    outer_sign=1 if signed(max(contours,key=lambda p:abs(signed(p))))>0 else -1
    outer=None; holes=None
    for path in contours:
        sign=signed(path)*outer_sign
        if not sign:continue
        if path[0]!=path[-1]:path=path+[path[0]]
        p=read(('POLYGON (('+','.join(f'{x:.6f} {y:.6f}' for x,y in path)+'))').encode())
        if not p:continue
        r=valid(p);destroy(p);p=r
        g=outer if sign>0 else holes
        if g:
            r=union(g,p);destroy(g);destroy(p);p=r
        if sign>0:outer=p
        else:holes=p
    if holes and outer:
        r=difference(outer,holes);destroy(outer);destroy(holes);outer=r
    return outer

def generate(font,c,em,compact,hint_mode=False):
    contours,advance=outlines(font,c,em,hint_mode)
    original=makegeom(contours)
    if not original:raise RuntimeError((c,em,'no outline'))
    expected_holes=sum(nholes(p) for p in polygons(original))
    if c in '0689': expected_holes=2 if c=='8' else 1
    if c in KOREAN: expected_holes=int(c in '은남')
    expected_components=sum(1 for _ in polygons(original))
    if c in LATIN:expected_components=2 if c==':' else 1
    # Hinting positions stem endpoints on pixels. Some round points still
    # lie between integer coordinates. Snap once with topology awareness.
    # Try tiny offsets to prevent a thin stem from disappearing.
    expected_x=[v[0] for p in contours for v in p];expected_y=[v[1] for p in contours for v in p]
    expected_bbox=(min(expected_x),max(expected_x),min(expected_y),max(expected_y))
    original_area=D();geoarea(original,C.byref(original_area))
    best=None
    for weight in (0.0,0.10,0.20,-0.10,0.30,-0.20,0.40,-0.30,0.5):
        temp=buffer(original,weight,3) if weight else original
        g=precision(temp,1.,0)
        if temp!=original:destroy(temp)
        if not g:continue
        if empty(g):destroy(g);continue
        if compact:
            q=simplify(g,0.35);destroy(g);g=q
        holes=sum(nholes(p) for p in polygons(g))
        components=sum(1 for _ in polygons(g))
        # Preserve the counters of 0, 6, 8, 9 and the independent dots.
        if holes!=expected_holes or (components!=expected_components and c in LATIN):
            destroy(g);continue
        shapes=[]
        for poly in polygons(g):
            tr=tri(poly)
            if not tr:continue
            for t in polygons(tr):
                h=hull(pts(t))
                if len(h)>=3 and area(h):shapes.append(h)
            destroy(tr)
        destroy(g)
        if not shapes:continue
        shapes=merge(shapes,compact=compact)
        xs=[v[0] for p in shapes for v in p];ys=[v[1] for p in shapes for v in p]
        bounds=(min(xs),max(xs),min(ys),max(ys))
        # Reject a topology-valid fragment if a stroke was lost during snapping.
        # E.g. a "7" containing only the horizontal bar is one component, but
        # its ink bounds miss the full vertical stem.
        if any(abs(a-b)>1.0 for a,b in zip(bounds,expected_bbox)):continue
        ink=sum(area(p) for p in shapes)/2
        if ink<original_area.value*.72 or ink>original_area.value*1.60:continue
        best=shapes
        break
    destroy(original)
    if not best:
        if c in LATIN and not hint_mode:return generate(font,c,em,compact,True)
        raise RuntimeError((c,em,'no topology-preserving complete glyph'))
    return advance,best

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('--roboto',default='/usr/share/fonts/truetype/artifacts/roboto/Roboto_400Regular.ttf')
    ap.add_argument('--noto',default='/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc')
    ap.add_argument('--output',type=Path,default=Path(__file__).resolve().parents[1]/'platform/f56_regular_glyphs.hpp')
    ap.add_argument('--atlas',type=Path)
    args=ap.parse_args()
    latin=ft.FT2Font(args.roboto,hinting_factor=1)
    # Select Korean glyphs from the TTC, not Japanese variant glyphs.
    with tempfile.TemporaryDirectory() as td:
        kr=Path(td)/'subset.otf';f=TTFont(args.noto,fontNumber=1)
        opts=subset.Options();opts.hinting=True
        sub=subset.Subsetter(options=opts);sub.populate(text=KOREAN);sub.subset(f);f.save(kr)
        hangul=ft.FT2Font(str(kr),hinting_factor=1)
        all_entries={};lut=[]
        for chars,font,eds in ((LATIN,latin,range(MIN_SIZE,MAX_SIZE+1)),(KOREAN,hangul,range(9,15))):
            for em in eds:
                for c in chars:
                    for compact in (False,True):
                        try:adv,shapes=generate(font,c,em,compact)
                        except RuntimeError as err:
                            # Too small for this character at this size; never substitute another glyph.
                            print('unusable',err);continue
                        all_entries[c,em,compact]=(adv,shapes)
        if args.atlas:
            from PIL import Image,ImageDraw
            im=Image.new('RGB',(1000,520),'#0d161b');d=ImageDraw.Draw(im);S=6
            for i,(chars,em) in enumerate(((LATIN,12),(LATIN,15),(LATIN,21),(KOREAN,12))):
                x=10;baseline=110+i*125
                for c in chars:
                    key=c,em,True
                    if key not in all_entries:continue
                    adv,shapes=all_entries[key]
                    for p in shapes:d.polygon([(x+a*S,baseline+b*S) for a,b in p],fill='#e6f3df')
                    x+=(adv+2)*S
            im.save(args.atlas)
        # Fixed arrays of signed relative coordinates (HUD coordinate bounds
        # are checked again at layout time). Compiler needs only C++11.
        data=[];records=[]
        for (c,em,compact),(adv,shapes) in sorted(all_entries.items(),key=lambda kv:(ord(kv[0][0]),kv[0][1],kv[0][2])):
            start=len(data);xs=[x for p in shapes for x,y in p];ys=[y for p in shapes for x,y in p]
            for p in shapes:
                data.append(len(p));data.extend(i for q in p for i in q)
            records.append((ord(c),em,int(compact),adv,min(xs),max(xs),min(ys),max(ys),len(shapes),start,len(data)-start))
        assert len(data)<65536
        assert all(-127<=x<=127 for x in data)
        with args.output.open('w') as o:
            o.write('// SPDX-License-Identifier: OFL-1.1\n// Not written by this project: glyph outlines derived from the fonts named below.\n// Generated from Roboto Regular and Noto Sans CJK KR Regular; OFL-1.1.\n// See tools/generate-hud-font.py and docs/. Do not edit manually.\n#ifndef F56_REGULAR_GLYPHS_HPP\n#define F56_REGULAR_GLYPHS_HPP\n#include <stdint.h>\nnamespace evo { namespace kombi { namespace f56 { namespace regularfont {\nstruct Glyph { uint16_t code; uint8_t em,compact,advance; int8_t left,right,top,bottom; uint8_t count; uint16_t offset,length; };\nstatic const int8_t outline[] = {\n')
            for i in range(0,len(data),32):o.write('  '+','.join(map(str,data[i:i+32]))+',\n')
            o.write('};\nstatic const Glyph glyphs[] = {\n')
            for r in records:o.write('  {'+','.join(map(str,r))+'},\n')
            o.write('};\n}}}}\n#endif\n')
        print(len(records),'glyph records,',len(data),'outline bytes')
if __name__=='__main__':main()
