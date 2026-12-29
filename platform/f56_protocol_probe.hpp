// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Privacy-preserving opt-in diagnostics for channel 10. No raw bytes, locations, names or unknown values are recorded.
// PolyForm-Noncommercial-1.0.0.
#ifndef F56_PROTOCOL_PROBE_HPP
#define F56_PROTOCOL_PROBE_HPP
#include "pb.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string>
#include <vector>
namespace evo { namespace kombi { namespace f56 { namespace probe {
const char*const path="/tmp/f56-hud-protocol.log";
const size_t limit=96*1024;
inline void append(const std::string& line){
    int fd=open(path,O_WRONLY|O_APPEND|O_CREAT|O_NOFOLLOW|O_NONBLOCK,0600);
    if(fd<0)return;
    struct stat st;
    if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&st.st_nlink==1&&!(st.st_mode&0077)&&st.st_size>=0&&static_cast<uint64_t>(st.st_size)+line.size()+1<=limit){
        const std::string record=line+"\n";
        const ssize_t ignored=write(fd,record.data(),record.size());(void)ignored;
    }
    close(fd);
}
inline std::string tree(const uint8_t* p,size_t n,unsigned depth,unsigned& quota){
    if(!p||!n||depth>3||!quota)return "?";
    aa::pb::FieldReader r(p,n);aa::pb::Field f;std::string out;
    while(quota&&r.next(f)){
        --quota;
        if(!out.empty())out+=",";
        out+=std::to_string(f.number)+"/"+std::to_string(f.type);
        if(f.type==aa::pb::kBytes){
            if(depth<3&&f.size<=2048&&f.size>0){
                unsigned before=quota;std::string child=tree(f.data,f.size,depth+1,quota);
                if(!child.empty()&&child.find('?')==std::string::npos)out+="{"+child+"}";
                else {quota=before;out+="(bytes)";}
            }else out+="(bytes)";
        }
        if(out.size()>600){out.resize(600);out+="...";break;}
    }
    if(r.malformed())return "?";
    return out;
}
inline unsigned hints(const uint8_t* p,size_t n){
    if(!p||!n||n>32768)return 0;
    std::string s(reinterpret_cast<const char*>(p),n);
    for(char& c:s)if(c>='A'&&c<='Z')c=static_cast<char>(c+32);
    unsigned h=0;
    if(s.find("과속")!=std::string::npos||s.find("단속")!=std::string::npos||s.find("speed camera")!=std::string::npos||s.find("speed trap")!=std::string::npos)h|=1;
    if(s.find("구간단속")!=std::string::npos||s.find("구간 단속")!=std::string::npos||s.find("average speed")!=std::string::npos||s.find("section control")!=std::string::npos)h|=2;
    if(s.find("평균속도")!=std::string::npos||s.find("평균 속도")!=std::string::npos||s.find("average speed")!=std::string::npos)h|=4;
    if(s.find("구간 종료")!=std::string::npos||s.find("구간종료")!=std::string::npos||s.find("구간 남은거리")!=std::string::npos)h|=8;
    return h;
}
class Probe {
    struct Record{uint16_t id;std::string signature;uint64_t at;unsigned count;};
    std::vector<Record> records_;
    unsigned lines_=0;
public:
    void start(){records_.clear();lines_=0;append("F56PROBE v049 BEGIN privacy=shape_only");}
    void end(){append("F56PROBE END");}
    void observe(uint16_t id,const uint8_t* p,size_t n,uint64_t ms,const std::string& tripInfo){
        if(n>32768||lines_>=400)return;
        unsigned quota=80;const unsigned h=hints(p,n);std::string signature=tree(p,n,0,quota);
        signature+=" hint="+std::to_string(h)+" "+tripInfo;
        for(Record& rec:records_)if(rec.id==id&&rec.signature==signature){
            ++rec.count;if(ms-rec.at<15000)return;rec.at=ms;
            char b[96];snprintf(b,sizeof b,"F56PROBE t=%llu id=%04x count=%u ",(unsigned long long)(ms/1000),id,rec.count);
            append(std::string(b)+signature);++lines_;return;
        }
        if(records_.size()>=80)return;
        Record rec={id,signature,ms,1};records_.push_back(rec);
        char b[96];snprintf(b,sizeof b,"F56PROBE t=%llu id=%04x NEW bytes=%u ",(unsigned long long)(ms/1000),id,unsigned(n));
        append(std::string(b)+signature);++lines_;
    }
};
}}}}
#endif
