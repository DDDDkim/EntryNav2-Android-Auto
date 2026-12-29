// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Reconstructed F56 lane decoder; PolyForm-Noncommercial-1.0.0.
#ifndef F56_LANES_HPP
#define F56_LANES_HPP
#include "pb.hpp"
#include "kombi_phone.hpp"
#include "kombi_display.hpp"
#include <string>
#include <vector>
namespace evo { namespace kombi { namespace f56 { namespace lanes {
enum class State { Absent, Ready, Invalid, Unsupported };
using Lane = ClusterLane;
using Row = ClusterLanes;
inline const char* name(State s) {
    return s==State::Ready?"ready":s==State::Invalid?"invalid":s==State::Unsupported?"unsupported":"absent";
}
// Use the documented first-step field, never infer lanes from turn direction.
inline State read(const uint8_t* data,size_t size,Row& out) {
    using namespace aa::pb;
    out.clear();
    if(!data||!size)return State::Invalid;
    FieldReader f(data,size);Field a;const uint8_t* step=0;size_t n=0;
    while(f.next(a))if(a.number==1&&!step){
        if(a.type!=kBytes||!a.size)return State::Invalid;
        step=a.data;n=a.size;
    }
    if(f.malformed()||!step)return State::Invalid;
    FieldReader st(step,n);std::vector<PhoneLane> phone;
    while(st.next(a))if(a.number==3){
        if(a.type!=kBytes||!a.size)return State::Invalid;
        if(phone.size()>=kMaxLanes)return State::Unsupported;
        FieldReader lane(a.data,a.size);Field d;PhoneLane l;
        while(lane.next(d))if(d.number==1){
            if(d.type!=kBytes||!d.size||l.size()>=9)return State::Invalid;
            FieldReader dr(d.data,d.size);Field v;int shape=-1;bool hi=false,seen=false;
            while(dr.next(v)){
                if(v.number==1){if(shape!=-1||v.type!=kVarint||v.value<1||v.value>9)return State::Unsupported;shape=int(v.value);}
                if(v.number==2){if(seen||v.type!=kVarint||v.value>1)return State::Invalid;seen=true;hi=v.value!=0;}
            }
            if(dr.malformed()||shape<1)return State::Invalid;
            l.push_back(LaneShape(shape,hi));
        }
        if(lane.malformed()||l.empty())return State::Invalid;
        phone.push_back(l);
    }
    if(st.malformed())return State::Invalid;
    if(phone.empty())return State::Absent;
    return clusterLanes(phone,out)?State::Ready:State::Unsupported;
}
inline std::string recommended(const Row& row) {
    std::string s;
    for(size_t i=0;i<row.size();++i)if(row[i].kind==ClusterLane::kTake){
        if(!s.empty())s+=",";
        s+=std::to_string(i+1);
    }
    return s.empty()?"-":s;
}
}}}}
#endif
