// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Experimental F56 trip details. PolyForm-Noncommercial-1.0.0.
// AA-proxy NavigationCurrentPosition field 1 is singular; never invent a second distance.
#ifndef F56_TRIP_HPP
#define F56_TRIP_HPP
#include "pb.hpp"
#include "kombi_display.hpp"
#include "kombi_most.hpp"
#include "f56_road.hpp"
#include <cstdio>
namespace evo { namespace kombi { namespace f56 { namespace trip {
struct Trip {
    unsigned steps=0,destinations=0,positionSteps=0,positionDestinations=0;
    int nextDirection=-1;
    std::string nextRoad;
    std::string eta,remaining;
    bool operator==(const Trip& b)const{return nextDirection==b.nextDirection&&nextRoad==b.nextRoad&&eta==b.eta&&remaining==b.remaining;}
};
inline bool sub(const uint8_t* p,size_t n,unsigned key,const uint8_t*& d,size_t& size){
    aa::pb::FieldReader r(p,n);aa::pb::Field f;d=0;size=0;
    while(r.next(f))if(f.number==key){if(d||f.type!=aa::pb::kBytes||!f.size)return false;d=f.data;size=f.size;}
    return d&&!r.malformed();
}
inline bool num(const uint8_t* p,size_t n,unsigned key,uint64_t& out) {
    aa::pb::FieldReader r(p,n);aa::pb::Field f;bool seen=false;
    while(r.next(f))if(f.number==key){if(seen||f.type!=aa::pb::kVarint)return false;seen=true;out=f.value;}
    return seen&&!r.malformed();
}
inline std::string formatDistance(int64_t m) {
    if(m<0||m>kFarthestMetres)return "";
    if(m<1000)return std::to_string(m)+"m";
    char b[20];if(m<100000){const int64_t tenths=m/100;snprintf(b,sizeof b,"%lld.%lldkm",(long long)(tenths/10),(long long)(tenths%10));}
    else snprintf(b,sizeof b,"%lldkm",(long long)(m/1000));
    return b;
}
inline std::string eta(const std::string& raw) {
    std::string s=raw;int part=-1;
    if(s.compare(0,7,"오전 ")==0){part=0;s=s.substr(7);}
    else if(s.compare(0,7,"오후 ")==0){part=1;s=s.substr(7);}
    else if(s.size()>3&&(s.substr(s.size()-3)==" AM"||s.substr(s.size()-3)==" PM")){part=s[s.size()-2]=='P';s.resize(s.size()-3);}
    size_t col=s.find(':');
    if((col!=1&&col!=2)||s.size()!=col+3)return "";
    unsigned h=0,m=0;
    for(size_t i=0;i<s.size();++i){if(i==col)continue;if(s[i]<'0'||s[i]>'9')return "";if(i<col)h=h*10+(s[i]-'0');else m=m*10+(s[i]-'0');}
    if(m>=60||h>=24||(part>=0&&(h==0||h>12)))return "";
    if(part>=0)h=h%12+(part?12:0);
    char b[8];snprintf(b,sizeof b,"%02u:%02u",h,m);return b;
}
inline void state(const uint8_t* p,size_t n,Trip& t){
    t=Trip();aa::pb::FieldReader r(p,n);aa::pb::Field f;bool valid=true;
    while(r.next(f)){
        if(f.number==2){if(f.type!=aa::pb::kBytes)valid=false;else ++t.destinations;}
        if(f.number!=1)continue;
        if(f.type!=aa::pb::kBytes||!f.size){valid=false;continue;}
        if(++t.steps!=2)continue;
        const uint8_t* d;size_t z;uint64_t type;
        if(sub(f.data,f.size,1,d,z)&&num(d,z,1,type)&&type>=3&&type<=46){
            int dir=clusterDirection(static_cast<int>(type));
            // Without a reliable glyph, omit the next turn rather than suggest a different direction.
            if(!hudPicture(dir,120,72).empty())t.nextDirection=dir;
        }
        road::parseField(f.data,f.size,2,t.nextRoad);
    }
    if(!valid||r.malformed())t=Trip();
}
inline void position(const uint8_t* p,size_t n,Trip& t){
    t.eta.clear();t.remaining.clear();t.positionSteps=t.positionDestinations=0;
    aa::pb::FieldReader r(p,n);aa::pb::Field f;std::string time,left;bool valid=true;
    while(r.next(f)){
        if(f.number==1){++t.positionSteps;if(f.type!=aa::pb::kBytes)valid=false;}
        if(f.number!=2)continue;
        ++t.positionDestinations;
        if(f.type!=aa::pb::kBytes||!f.size){valid=false;continue;}
        if(t.positionDestinations!=1)continue;  // multiple destinations: do not select a waypoint as the final destination
        const uint8_t* d;size_t z;uint64_t metres;
        if(sub(f.data,f.size,1,d,z)&&num(d,z,1,metres)&&metres<=static_cast<uint64_t>(kFarthestMetres))left=formatDistance(static_cast<int64_t>(metres));
        if(sub(f.data,f.size,2,d,z)&&z<=24)time=eta(std::string(reinterpret_cast<const char*>(d),z));
    }
    if(!r.malformed()&&valid&&t.positionSteps==1&&t.positionDestinations==1&&t.destinations<=1){t.eta=time;t.remaining=left;}
}
}}}}
#endif
