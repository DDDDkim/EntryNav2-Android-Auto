// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Reconstructed from v0.3.6 source output and v0.3.7 edits in project history.
// Not an independently verified copy of the lost v0.3.8 working tree.
#ifndef F56_CURRENT_ROAD_HPP
#define F56_CURRENT_ROAD_HPP
#include "pb.hpp"
#include <string>

namespace evo { namespace kombi { namespace f56 { namespace road {
enum class State { Waiting, Absent, Empty, Invalid, Present, Off };
inline const char* name(State s) {
    switch(s) {
    case State::Absent: return "absent";
    case State::Empty: return "empty";
    case State::Invalid: return "invalid";
    case State::Present: return "present";
    case State::Off: return "off";
    default: return "waiting";
    }
}
inline bool next(const std::string& s,size_t& pos,unsigned& cp) {
    if(pos>=s.size())return false;
    unsigned char b=s[pos++];
    if(b<0x80){cp=b;return b>=32&&b<=126;}
    if(b<0xc2||b>=0xf0)return false;
    unsigned more=b<0xe0?1:2;
    cp=b&(more==1?31:15);
    if(more>s.size()-pos)return false;
    for(unsigned j=0;j<more;++j){
        unsigned char tail=s[pos++];
        if((tail&0xc0)!=0x80)return false;
        cp=(cp<<6)|(tail&63);
    }
    if(more==2&&cp<0x800)return false;
    return (cp>=0xac00&&cp<=0xd7a3)||(cp>=0x3131&&cp<=0x318e)||
           (cp>=0x3400&&cp<=0x9fff)||(cp>=0x3041&&cp<=0x30ff)||
           (cp>=0xc0&&cp<=0x24f)||cp==0xb7||cp==0x2013||
           cp==0x2019||cp==0x3001||cp==0xff08||cp==0xff09;
}
inline bool valid(const std::string& s,size_t maxUnits) {
    if(s.size()>maxUnits*3)return false;
    size_t pos=0,count=0;
    while(pos<s.size()){
        unsigned cp;
        if(++count>maxUnits||!next(s,pos,cp))return false;
    }
    return true;
}
inline bool ascii(const std::string& s) {
    for(size_t i=0;i<s.size();++i)if(static_cast<unsigned char>(s[i])>126)return false;
    return true;
}
inline State parseField(const uint8_t* data,size_t size,unsigned number,std::string& out){
    using namespace aa::pb;
    out.clear();
    if(!data||!size)return State::Invalid;
    FieldReader pos(data,size); Field f;
    const uint8_t* obj=0;size_t n=0;
    while(pos.next(f)){
        if(f.number!=number)continue;
        if(obj||f.type!=kBytes||f.size>2048)return State::Invalid;
        obj=f.data;n=f.size;
    }
    if(pos.malformed())return State::Invalid;
    if(!obj)return State::Absent;
    if(!n)return State::Empty;
    FieldReader fields(obj,n);
    std::string primary;bool seen=false;
    while(fields.next(f)){
        if(f.number!=1)continue;
        if(f.type!=kBytes||f.size>384)return State::Invalid;
        if(seen)return State::Invalid;
        primary.assign(reinterpret_cast<const char*>(f.data),f.size);
        seen=true;
    }
    if(fields.malformed()||!seen||!valid(primary,128))return State::Invalid;
    const size_t first=primary.find_first_not_of(' ');
    if(first==std::string::npos)return State::Empty;
    out=primary.substr(first,primary.find_last_not_of(' ')-first+1);
    return State::Present;
}
inline State parse(const uint8_t* data,size_t size,std::string& out){
    return parseField(data,size,3,out);
}
inline unsigned alertKind(const std::string& s);
inline State parseStepField(const uint8_t* data,size_t size,unsigned field,std::string& out){
    using namespace aa::pb;
    out.clear();
    if(!data||!size)return State::Invalid;
    FieldReader r(data,size); Field f; const uint8_t* step=0;size_t n=0;
    unsigned count=0;
    while(r.next(f))if(f.number==1){
        if(f.type!=kBytes||!f.size)return State::Invalid;
        if(count++==0){step=f.data;n=f.size;}
    }
    if(r.malformed()||!step)return State::Invalid;
    return parseField(step,n,field,out);
}
inline State parseStepCue(const uint8_t* data,size_t size,std::string& out){
    return parseStepField(data,size,4,out);
}
inline State parseStep(const uint8_t* data,size_t size,std::string& out){
    std::string cue;
    const State result=parseStepField(data,size,2,out);
    if(parseStepCue(data,size,cue)==State::Present&&alertKind(cue)>alertKind(out)){
        out=cue;return State::Present;
    }
    return result;
}
// Do not choose an arbitrary waypoint from a multi-destination list.
inline State parseDestination(const uint8_t* data,size_t size,std::string& out) {
    return parseField(data,size,2,out);
}
// Only classify explicit text from a validated AA road/cue field. A raw wire
// keyword is a diagnostic hint, never sufficient to create a displayed alert.
inline unsigned alertKind(const std::string& s){
    if(!valid(s,128))return 0;
    if(s.find("구간단속")!=std::string::npos||s.find("구간 단속")!=std::string::npos||
       s.find("구간과속")!=std::string::npos||s.find("구간 과속")!=std::string::npos)return 2;
    if(s.find("신호과속")!=std::string::npos||s.find("신호 과속")!=std::string::npos||
       s.find("과속단속")!=std::string::npos||s.find("과속 단속")!=std::string::npos||
       s.find("단속카메라")!=std::string::npos||s.find("단속 카메라")!=std::string::npos||
       s.find("신호단속")!=std::string::npos||s.find("신호 단속")!=std::string::npos)return 1;
    return 0;
}
inline std::string format(const std::string& s,const std::string& action,bool step=false,bool destination=false) {
    if(s.empty()||!valid(s,128))return action;
    const bool latin=ascii(s);
    std::string prefix=action.empty()?"":action+" / ";
    unsigned budget=28;
    if(prefix.size()>14)return action;
    budget-=static_cast<unsigned>(prefix.size());
    if(destination){prefix+=latin?"DEST ":"목적지 ";budget-=latin?5:7;}
    else if(!step){prefix+=latin?"NOW ":"현재 ";budget-=latin?4:5;}
    size_t i=0,shortEnd=0;unsigned cells=0;
    while(i<s.size()){
        unsigned cp;
        if(!next(s,i,cp))return action;
        cells+=cp>=0x3000?2:1;
        if(cells>budget)return prefix+s.substr(0,shortEnd)+"..";
        if(cells+2<=budget)shortEnd=i;
    }
    return prefix+s;
}
}}}}
#endif
