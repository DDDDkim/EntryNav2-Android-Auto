// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Privacy-preserving structure diagnostics. No coordinates or road text logged.
#ifndef F56_NAV_SCHEMA_HPP
#define F56_NAV_SCHEMA_HPP
#include "pb.hpp"
#include <string>
namespace evo { namespace kombi { namespace f56 { namespace schema {
inline std::string fields(const uint8_t* p,size_t n){
    aa::pb::FieldReader r(p,n);aa::pb::Field f;std::string s;unsigned count=0;
    while(r.next(f)){
        if(count++>=20){s+=",more";break;}
        if(!s.empty())s+=",";
        s+=std::to_string(f.number)+"/"+std::to_string(f.type);
    }
    if(r.malformed())s+=",invalid";
    return s;
}
inline std::string state(const uint8_t* p,size_t n) {
    aa::pb::FieldReader r(p,n);aa::pb::Field f;unsigned steps=0,first=0,later=0,cues=0;bool valid=true;
    std::string fs;
    while(r.next(f))if(f.number==1){
        if(f.type!=aa::pb::kBytes){valid=false;continue;}
        aa::pb::FieldReader sub(f.data,f.size);aa::pb::Field x;
        if(!steps)fs=fields(f.data,f.size);
        while(sub.next(x)) {
            if(x.number==3){if(!steps)++first;else ++later;}
            if(x.number==4&&!steps)++cues;
        }
        if(sub.malformed())valid=false;
        ++steps;
    }
    if(r.malformed())valid=false;
    return "steps="+std::to_string(steps)+" first_lane_fields="+std::to_string(first)+" later_lane_fields="+std::to_string(later)+
        " first_cue_fields="+std::to_string(cues)+" valid="+(valid?"1":"0")+" top="+fields(p,n)+" first="+fs;
}
}}}}
#endif
