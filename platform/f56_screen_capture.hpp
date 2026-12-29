// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Reconstructed from the v0.3.7 creation and v0.3.8 edit in project history.
// Not an independently verified copy of the lost v0.3.8 working tree.
// One explicitly requested, bounded diagnostic H.264 snapshot. No decoder,
// video rewrite, periodic recording or navigation input. Caller may ask for
// a keyframe through the existing rate-limited AA path while parked.
#ifndef F56_SCREEN_CAPTURE_HPP
#define F56_SCREEN_CAPTURE_HPP
#include <atomic>
#include <cstddef>
#include <vector>
#include <string>
#include <stdint.h>
#include <pthread.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include "evo_log.hpp"

namespace evo { namespace f56diag {
class Capture {
    static const size_t maxAU=2*1024*1024, maxConfig=4096;
    std::string dir_, token_, saved_;
    pthread_mutex_t mu_;
    std::atomic<bool> armed_;
    std::atomic<unsigned> frames_,idrs_,over_;
    bool asked_=false;
    std::string waiting_;
    std::vector<uint8_t> config_, image_;
    uint32_t checked_=0, started_=0, savedAt_=0;
    bool pending_=false;
    std::string path(const std::string& n)const{return dir_+"/"+n;}
    bool privateDir()const{
        struct stat st;
        return lstat(dir_.c_str(),&st)==0&&S_ISDIR(st.st_mode)&&st.st_uid==geteuid()&&(st.st_mode&0777)==0700;
    }
    static bool nal(const uint8_t* p,size_t n,unsigned type){
        if(!p||n<4)return false;
        for(size_t i=0;i+3<n;++i)if(p[i]==0&&p[i+1]==0&&p[i+2]==1&&(p[i+3]&31)==type)return true;
        return false;
    }
    static bool validToken(const std::string& t){
        if(t.size()!=32)return false;
        for(char c:t)if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;
        return true;
    }
    std::string request()const {
        const int f=open(path("request").c_str(),O_RDONLY|O_NONBLOCK|O_NOFOLLOW);
        if(f<0)return "";
        struct stat st; char b[33];
        const bool ok=fstat(f,&st)==0&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&
            (st.st_mode&0777)==0600&&st.st_size==32;
        ssize_t n=ok?read(f,b,sizeof b):-1;
        close(f);
        if(n!=32)return "";
        std::string t(b,32);
        if(!validToken(t))return "";
        time_t now=time(0);
        if(now<st.st_mtime||now-st.st_mtime>45){unlink(path("request").c_str());return "";}
        return t;
    }
    void reset() {
        armed_.store(false);
        pthread_mutex_lock(&mu_);
        image_.clear();pending_=false;
        pthread_mutex_unlock(&mu_);
        token_.clear();asked_=false;
    }
    bool put(const std::string& p,const std::vector<uint8_t>& b){
        std::string stage=p+".partial";
        int f=open(stage.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
        if(f<0)return false;
        size_t done=0;
        while(done<b.size()){
            ssize_t n=write(f,b.data()+done,b.size()-done);
            if(n<=0)break;
            done+=n;
        }
        bool ok=close(f)==0&&done==b.size();
        if(ok){if(link(stage.c_str(),p.c_str())!=0)ok=false;}
        unlink(stage.c_str());
        return ok;
    }
public:
    explicit Capture(const std::string& dir="/tmp/f56hud-screen"):dir_(dir),armed_(false),frames_(0),idrs_(0),over_(0){pthread_mutex_init(&mu_,0);}
    ~Capture(){pthread_mutex_destroy(&mu_);}
    void codec(const uint8_t* p,size_t n){
        pthread_mutex_lock(&mu_);
        if(n<=maxConfig&&nal(p,n,7)&&nal(p,n,8))config_.assign(p,p+n);
        ELOG("F56CAPTURE","CONFIG bytes=%u valid=%u",unsigned(n),unsigned(!config_.empty()));
        pthread_mutex_unlock(&mu_);
    }
    void frame(const uint8_t* p,size_t n){
        if(!armed_.load()||!p)return;
        ++frames_;
        if(n>maxAU){++over_;return;}
        if(!nal(p,n,5))return;
        ++idrs_;
        if(pthread_mutex_trylock(&mu_)!=0)return;
        if(armed_.load()&&!pending_&&(!config_.empty()||(nal(p,n,7)&&nal(p,n,8)))){
            image_.clear();
            if(!(nal(p,n,7)&&nal(p,n,8)))image_.assign(config_.begin(),config_.end());
            image_.insert(image_.end(),p,p+n);
            pending_=true;armed_.store(false);
        }
        pthread_mutex_unlock(&mu_);
    }
    void ended(){
        armed_.store(false);pthread_mutex_lock(&mu_);
        config_.clear();image_.clear();pending_=false;
        pthread_mutex_unlock(&mu_);
    }
    bool tick(uint32_t now,bool allowed,bool parked=false){
        if(now-checked_<250)return false;
        checked_=now;
        if(!privateDir()){reset();saved_.clear();return false;}
        if(!saved_.empty()&&now-savedAt_>=60000){unlink(path(saved_).c_str());saved_.clear();}
        if(!token_.empty()){
            if(!allowed||now-started_>=35000||request()!=token_){
                if(request()==token_)unlink(path("request").c_str());
                ELOG("F56CAPTURE","STOP allowed=%u frames=%u idr=%u oversized=%u",unsigned(allowed),frames_.load(),idrs_.load(),over_.load());
                reset();return false;
            }
            std::vector<uint8_t> ready;
            pthread_mutex_lock(&mu_);
            if(pending_){ready.swap(image_);pending_=false;}
            pthread_mutex_unlock(&mu_);
            if(!ready.empty()){
                saved_=token_+".h264";savedAt_=now;
                bool ok=put(path(saved_),ready);
                ELOG("F56CAPTURE","%s bytes=%u",ok?"SAVED":"WRITE_FAILED",unsigned(ready.size()));
                unlink(path("request").c_str());
                reset();return false;
            }
            if(parked&&!asked_&&now-started_>=1000){asked_=true;ELOG("F56CAPTURE","REQUEST_KEYFRAME");return true;}
            return false;
        }
        std::string t=request();
        if(t.empty())return false;
        if(!allowed){if(waiting_!=t){waiting_=t;ELOG("F56CAPTURE","WAIT_SCREEN_OR_PARK");}return false;}
        waiting_.clear();
        if(!saved_.empty()){unlink(path(saved_).c_str());saved_.clear();}
        pthread_mutex_lock(&mu_);
        image_.clear();image_.reserve(maxAU+maxConfig);pending_=false;
        token_=t;started_=now;asked_=false;frames_=0;idrs_=0;over_=0;armed_.store(true);
        ELOG("F56CAPTURE","ARMED config=%u parked=%u",unsigned(config_.size()),unsigned(parked));
        pthread_mutex_unlock(&mu_);
        return false;
    }
};
}}
#endif
