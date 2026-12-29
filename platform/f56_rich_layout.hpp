// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Experimental 120x72 HUD sub-picture. Independent of the stock speed/warning frame.
// Compact vector type for actual validated numeric data only; no new MOST object roles.
#ifndef F56_RICH_LAYOUT_HPP
#define F56_RICH_LAYOUT_HPP
#include "kombi_most.hpp"
#include "f56_regular_glyphs.hpp"
#include <algorithm>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <vector>
namespace evo { namespace kombi { namespace f56 { namespace rich {
inline void rect(std::vector<HudShape>& s,int x,int y,int w,int h,unsigned colour=4){
    if(w<1||h<1||x<0||y<0||x+w>119||y+h>71)return;
    HudShape shape;
    shape.colour=colour;
    shape.points.push_back(HudPoint{static_cast<int16_t>(x),static_cast<int16_t>(y)});
    shape.points.push_back(HudPoint{static_cast<int16_t>(x+w),static_cast<int16_t>(y)});
    shape.points.push_back(HudPoint{static_cast<int16_t>(x+w),static_cast<int16_t>(y+h)});
    shape.points.push_back(HudPoint{static_cast<int16_t>(x),static_cast<int16_t>(y+h)});
    s.push_back(shape);
}
inline void arrow(std::vector<HudShape>& out,int direction,int x,int y,int w,int h,unsigned overrideColour=32){
    // Fit the actual arrow bounds, not the unused margins of the old template.
    auto glyphs=hudPicture(direction,120,72);
    int minX=120,minY=72,maxX=0,maxY=0;
    for(const HudShape& sh:glyphs)for(const HudPoint& p:sh.points){
        minX=std::min(minX,int(p.x));minY=std::min(minY,int(p.y));
        maxX=std::max(maxX,int(p.x));maxY=std::max(maxY,int(p.y));
    }
    if(minX>=maxX||minY>=maxY)return;
    const int spanX=maxX-minX,spanY=maxY-minY;
    // Preserve proportions and center independently inside the enlarged area.
    int dw=w,dh=h;
    if(w*spanY>h*spanX)dw=std::max(1,h*spanX/spanY);else dh=std::max(1,w*spanY/spanX);
    const int ox=x+(w-dw)/2,oy=y+(h-dh)/2;
    for(HudShape& shape:glyphs){
        for(HudPoint& p:shape.points){
            p.x=static_cast<int16_t>(ox+(int(p.x)-minX)*dw/spanX);
            p.y=static_cast<int16_t>(oy+(int(p.y)-minY)*dh/spanY);
        }
        if(overrideColour<=31)shape.colour=overrideColour;
        if(convex(shape.points))out.push_back(shape);
    }
}
// Regular font outlines generated offline from licensed font faces. The
// selected em size applies to the entire run: no anisotropic scaling and no
// hand-built digit shapes. Integer rounding is done once, before packing.
inline const regularfont::Glyph* findGlyph(uint16_t code,int em){
    const regularfont::Glyph* begin=regularfont::glyphs;
    const regularfont::Glyph* end=begin+sizeof(regularfont::glyphs)/sizeof(*begin);
    unsigned key=(unsigned(code)<<7)|(unsigned(em)<<1)|1u;
    auto it=std::lower_bound(begin,end,key,[](const regularfont::Glyph& a,unsigned b){
        return ((unsigned(a.code)<<7)|(unsigned(a.em)<<1)|a.compact)<b;
    });
    return it!=end&&it->code==code&&it->em==em&&it->compact==1?it:nullptr;
}
inline bool textRun(std::vector<HudShape>& out,const std::vector<uint16_t>& chars,int x,int y,int w,int h,int maxEm,int minEm,bool left=false,int budget=120,int compact=0){
    if(chars.empty())return true;
    if(w<1||h<1)return false;
    std::vector<HudShape> best;
    int firstEm=-1;
    for(int em=maxEm;em>=minEm;--em){
        if(firstEm>=0&&firstEm-em>compact*2)break;
        std::vector<const regularfont::Glyph*> gs;
        int l=32767,r=-32767,t=32767,b=-32767,advance=0,calls=0;
        for(uint16_t ch:chars){
            const auto* g=findGlyph(ch,em);
            if(!g)break;
            gs.push_back(g);
            l=std::min(l,advance+g->left);r=std::max(r,advance+g->right);
            t=std::min(t,int(g->top));b=std::max(b,int(g->bottom));
            advance+=g->advance;calls+=g->count;
        }
        if(gs.size()!=chars.size()||r-l>w||b-t>h||calls>budget)continue;
        int ox=x+(left?0:(w-(r-l))/2)-l,oy=y+(h-(b-t))/2-t;
        std::vector<HudShape> staged;
        bool ok=true;
        for(const auto* g:gs){
            const int8_t* p=regularfont::outline+g->offset;
            const int8_t* end=p+g->length;
            for(unsigned i=0;i<g->count&&ok;++i){
                if(p>=end){ok=false;break;}
                int n=*p++;
                if(n<3||n>8||end-p<2*n){ok=false;break;}
                HudShape sh;sh.colour=4;
                for(int j=0;j<n;++j){
                    int px=ox+*p++,py=oy+*p++;
                    if(px<x||px>x+w||py<y||py>y+h||px<0||px>=120||py<0||py>=72){ok=false;break;}
                    sh.points.push_back(HudPoint{int16_t(px),int16_t(py)});
                }
                if(!ok||!convex(sh.points)){ok=false;break;}
                staged.push_back(sh);
            }
            if(!ok||p!=end){ok=false;break;}
            ox+=g->advance;
        }
        if(ok&&int(staged.size())==calls){
            if(firstEm<0)firstEm=em;
            if(best.empty()||staged.size()<best.size())best.swap(staged);
            if(!compact)break;
        }
    }
    if(best.empty())return false;
    out.insert(out.end(),best.begin(),best.end());return true;
}
inline bool koreanLabel(std::vector<HudShape>& s,bool eta,int x,int y,int width,int height=10,int compact=0){
    const uint16_t time[]={0xB3C4,0xCC29,0xC2DC,0xAC04};
    const uint16_t remain[]={0xB0A8,0xC740,0xAC70,0xB9AC};
    const uint16_t* start=eta?time:remain;
    return textRun(s,std::vector<uint16_t>(start,start+4),x,y,width,height,14,9,false,120,compact);
}
inline bool fitNumber(std::vector<HudShape>& s,const std::string& v,int x,int y,int width,int height,int maxEm,bool leftAlign=false,int budget=120,int compact=0){
    std::vector<uint16_t> c;for(unsigned char ch:v)c.push_back(ch);
    return textRun(s,c,x,y,width,height,maxEm,8,leftAlign,budget,compact);
}
// Right-column UI from the supplied HUD reference: current direction &
// distance on the left, stacked trip details on the right, next step below
// only when it was actually sent. White polygons use the verified F56 object.
inline std::vector<HudShape> buildShapes(int direction,const std::string& distance,const std::string& eta,
                                    const std::string& remaining,int next,const std::string& nextDistance, bool labels, bool* complete=nullptr,int compact=0){
    std::vector<HudShape> s;
    bool ok=true;
    const bool trip=!eta.empty()||!remaining.empty(), hasNext=next>=0;
    // HUD is a 120x72 picture. Keep the vertical rhythm independent of
    // digit changes, and reserve a real blank gutter between the two blocks.
    const int mainTop=hasNext?3:7, mainBottom=hasNext?53:65;
    const int leftEnd=59, rightStart=68, rightWidth=46;
    if(direction>=0){
        if(trip){
            // 9 px gutter + 5 px outside margins. Longer numbers stack
            // below the arrow instead of being squeezed horizontally.
            const int arrowX=5, arrowW=22, distanceX=31;
            const bool sideBySide=distance.size()<=3;
            if(sideBySide){
                arrow(s,direction,arrowX,mainTop+8,arrowW,mainBottom-mainTop-16,4);
                ok=fitNumber(s,distance,distanceX,mainTop+5,leftEnd-distanceX,mainBottom-mainTop-10,24-compact*2,false,120,compact)&&ok;
            }else{
                const int numberTop=mainBottom-17;
                arrow(s,direction,8,mainTop+1,46,numberTop-mainTop-6,4);
                ok=fitNumber(s,distance,5,numberTop,leftEnd-5,15,21-compact,false,120,compact)&&ok;
            }
        }else{
            // No trip details: spread the current instruction naturally.
            arrow(s,direction,7,mainTop+4,43,mainBottom-mainTop-8,4);
            ok=fitNumber(s,distance,57,mainTop+2,59,mainBottom-mainTop-4,30-compact*2,false,120,compact)&&ok;
        }
    }else ok=fitNumber(s,distance,5,mainTop,trip?leftEnd-5:110,mainBottom-mainTop,34-compact*2,false,120,compact)&&ok;
    if(trip){
        const bool both=!eta.empty()&&!remaining.empty();
        // 10 pixel title + 3 pixel gap + 9 pixel value; at least 6 pixels
        // between trip groups when next-step information is present.
        const int groupHeight=22;
        const int singleTop=mainTop+(mainBottom-mainTop-groupHeight)/2;
        const int etaY=both?mainTop:singleTop;
        const int remainingY=both?mainBottom-groupHeight:singleTop;
        if(!eta.empty()){
            if(labels)ok=koreanLabel(s,true,rightStart,etaY,rightWidth,10,compact)&&ok;
            ok=fitNumber(s,eta,rightStart,etaY+(labels?13:0),rightWidth,labels?9:22,13,false,120,compact)&&ok;
        }
        if(!remaining.empty()){
            if(labels)ok=koreanLabel(s,false,rightStart,remainingY,rightWidth,10,compact)&&ok;
            ok=fitNumber(s,remaining,rightStart,remainingY+(labels?13:0),rightWidth,labels?9:22,13,false,120,compact)&&ok;
        }
    }
    if(hasNext){
        // Three empty rows before the separator, two below it.
        rect(s,6,57,108,1);
        arrow(s,next,8,61,13,9,4);
        if(!nextDistance.empty())ok=fitNumber(s,nextDistance,29,61,85,9,13,true,120,compact)&&ok;
    }
    if(complete)*complete=ok;
    return s;
}
const size_t maxPolygons=120;
struct Layout {
    std::vector<HudShape> picture;
    bool nativeDistance=false,hasNext=false,eta=false,remaining=false;
    int compact=0;
};
inline Layout layout(int direction,const std::string& distance,const std::string& eta,
                     const std::string& remaining,int next,const std::string& nextDistance){
    // Always reserve the fields for received trip data and both Korean labels.
    // If an unusually long numeric string plus the arrow exceeds the cap,
    // use the existing native distance/unit text objects instead of dropping trip data.
    Layout r;r.eta=!eta.empty();r.remaining=!remaining.empty();r.hasNext=next>=0;
    bool complete=false;
    for(int compact=0;compact<=2;++compact){
        r.picture=buildShapes(direction,distance,eta,remaining,next,nextDistance,true,&complete,compact);
        if(complete&&r.picture.size()<=maxPolygons){r.compact=compact;return r;}
    }
    r.hasNext=false;
    for(int compact=0;compact<=2;++compact){
        r.picture=buildShapes(direction,distance,eta,remaining,-1,"",true,&complete,compact);
        if(complete&&r.picture.size()<=maxPolygons){r.compact=compact;return r;}
    }
    r.nativeDistance=true;
    for(int compact=0;compact<=2;++compact){
        r.picture=buildShapes(direction,"",eta,remaining,-1,"",true,&complete,compact);
        r.compact=compact;
        if(complete&&r.picture.size()<=maxPolygons)return r;
    }
    // Invalid/unrenderable optional values never turn into a misleading
    // partial digit. Retain the native current-distance fallback.
    r.eta=false;r.remaining=false;
    r.picture=buildShapes(direction,"","","",-1,"",true);
    return r;
}
inline std::vector<HudShape> shapes(int direction,const std::string& distance,const std::string& eta,
                                    const std::string& remaining,int next,const std::string& nextDistance){
    return layout(direction,distance,eta,remaining,next,nextDistance).picture;
}
}}}}
#endif
