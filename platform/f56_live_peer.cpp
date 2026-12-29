// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Experimental MINI F56-only transport, PolyForm Noncommercial 1.0.0.
#include "f56_live_peer.hpp"
#include "f56_nav_schema.hpp"
#include "evo_log.hpp"
#include "nav_coding.hpp"
#include "service_contract.hpp"
#include <cstdio>
#include <cstring>
#include <ctime>
#include <unistd.h>
#include <sys/stat.h>
namespace evo { namespace kombi { namespace f56 {
namespace {
const uint16_t target=0x0101;
const uint8_t expected[]={1,0,0x5e,0,0xb8,3};
const uint8_t fbs[]={2,0x82,0xF1},insts[]={0,0,6};
const char*const names[]={0,"TopFrame","Distance","Unit","ComingStreet","1.GuidingIcon"};
const uint8_t types[]={0,8,1,1,1,4},roles[]={0,0,5,2,3,4};
const char flag[]="/tmp/f56-hud-enable";
void put(std::vector<uint8_t>& d,uint16_t x){d.push_back(x>>8);d.push_back(x&255);}
std::vector<uint8_t> field(uint16_t x){std::vector<uint8_t> d;put(d,x);return d;}
uint16_t be(const uint8_t* p){return (p[0]<<8)|p[1];}
bool ok(const VmostMsgView& m){return m.op==0xd||m.op==0xc;}
bool no(const VmostMsgView& m){return m.op==9||m.op==0xf;}
bool plain(const char* path){struct stat st;return lstat(path,&st)==0&&S_ISREG(st.st_mode)&&st.st_uid==0;}
bool firmware(){char b[80]={};FILE* f=fopen("/etc/version","r");if(!f)return false;bool yes=fgets(b,sizeof b,f)!=0;fclose(f);b[strcspn(b,"\r\n")]=0;return yes&&!strcmp(b,"202111011321");}
bool exactLine(const char* path,const char* expected){char b[80]={};FILE* f=fopen(path,"r");if(!f)return false;bool yes=fgets(b,sizeof b,f)!=0;fclose(f);b[strcspn(b,"\r\n")]=0;return yes&&!strcmp(b,expected);}
bool identity(){return exactLine(contract::kBrandFile,"MINI")&&exactLine(contract::kSeriesFile,"F56");}
bool coding(){char b[8]={};FILE* f=fopen(contract::kNavigationFile,"r");if(!f)return false;bool yes=fgets(b,sizeof b,f)!=0;fclose(f);int n=-1;return yes&&aa::parseNavigationVariant(b,n)&&!aa::factoryNavigation(n);}
}
Peer::Mode Peer::readMode(unsigned& colour){
    colour=5;
    if(!plain(flag)){
        struct stat st;
        if(lstat(flag,&st)==0)return Off;
        return plain(contract::kDdHudOn)&&exactLine(contract::kDdHudOn,"DD_HUD=1")?Rich:Off;
    }
    char b[120]={};FILE* f=fopen(flag,"r");if(!f)return Off;
    bool read=fgets(b,sizeof b,f)!=0;fclose(f);
    if(!read)return Off;
    b[strcspn(b,"\r\n")]=0;
    const std::string value(b);
    if(value=="MINI F56 stationary test")return Basic;
    if(value=="MINI F56 stationary road")return Road;
    if(value=="MINI F56 stationary palette")return Palette;
    if(value=="MINI F56 stationary rich")return Rich;
    if(value=="MINI F56 stationary rich demo")return RichPreview;
    if(value=="MINI F56 stationary protocol")return Protocol;
    const char* pre[]={"MINI F56 stationary lanes ","MINI F56 stationary demo "};
    for(int i=0;i<2;++i){size_t n=strlen(pre[i]);
        if(value.size()==n+2&&value.compare(0,n,pre[i])==0&&value[n]>='0'&&value[n]<='9'&&value[n+1]>='0'&&value[n+1]<='9'){
            colour=unsigned((value[n]-'0')*10+value[n+1]-'0');return colour<=31?(i==0?Lanes:Preview):Off;
        }
    }
    return Off;
}
Peer::Peer(){
    pthread_mutex_init(&mutex_,0);mode_=readMode(accent_);
#ifdef F56_HOST_TEST
    mode_=Basic;
#endif
    feed_.configure(mode_==Lanes||mode_==Road||mode_==Rich||mode_==Protocol,mode_==Lanes||mode_==Rich||mode_==Protocol,mode_==Lanes||mode_==Rich||mode_==Protocol,accent_);
    feed_.rich(mode_==Rich||mode_==Protocol);
    if(mode_==Rich||mode_==Protocol)protocol_.start();
}
Peer::~Peer(){pthread_mutex_destroy(&mutex_);}
bool Peer::optIn(){unsigned colour=0;return readMode(colour)!=Off&&firmware()&&identity()&&coding()&&access(contract::kKombiOff,F_OK)!=0;}

uint64_t Peer::clockMs(){struct timespec t={0,0};clock_gettime(CLOCK_MONOTONIC,&t);return uint64_t(t.tv_sec)*1000+t.tv_nsec/1000000;}
void Peer::nav(uint16_t id,const uint8_t* d,size_t n){
    pthread_mutex_lock(&mutex_);
    const uint64_t now=clockMs();feed_.message(id,d,n,now);
    unsigned probeColour=0;if((mode_==Rich||mode_==Protocol)&&readMode(probeColour)==mode_){const std::string camera=feed_.cameraInfo();protocol_.observe(id,d,n,now,feed_.tripInfo()+(camera.empty()?"":" camera="+camera));}
    if(id!=kNavStatus&&id!=kNavState&&id!=kNavTurn&&id!=kNavPosition&&id!=kNavTurnDistance){pthread_mutex_unlock(&mutex_);return;}
    if(mode_==Protocol){pthread_mutex_unlock(&mutex_);return;}
    if(mode_==Rich&&(id==kNavState||id==kNavPosition)){
        ELOG("F56HUD","TRIP %s",feed_.tripInfo().c_str());
        const std::string camera=feed_.cameraInfo();
        if(!camera.empty())ELOG("F56HUD","CAMERA %s",camera.c_str());
        else if(const unsigned flags=probe::hints(d,n))ELOG("F56HUD","CAMERA_HINT id=%04x flags=%u parsed=0",id,flags);
    }
    if(previewMode()&&feed_.active())previewAborted_=true;
    if(d&&n&&n<=kMaxNavBody){
        if(id==kNavState){
            ELOG("F56HUD","NAV_SCHEMA id=8006 %s destination=%s",schema::state(d,n).c_str(),road::name(feed_.destinationState()));
            ELOG("F56HUD","LANES source=8006 %s",feed_.laneInfo().c_str());
            ELOG("F56HUD","ROAD source=8006 step=%s",road::name(feed_.stepState()));
        }
        if(id==kNavPosition){
            ELOG("F56HUD","NAV_SCHEMA id=8007 top=%s",schema::fields(d,n).c_str());
            ELOG("F56HUD","ROAD source=8007 current=%s",road::name(feed_.currentState()));
        }
    }
    ELOG("F56HUD","NAV id=%04x bytes=%u %s",id,static_cast<unsigned>(n),feed_.diagnostic(now).c_str());
    pthread_mutex_unlock(&mutex_);
}
void Peer::ended(){pthread_mutex_lock(&mutex_);feed_.ended();if(mode_==Rich||mode_==Protocol)protocol_.end();observedConnected_=false;if(previewMode())previewAborted_=true;pthread_mutex_unlock(&mutex_);}
void Peer::observe(bool connected,Motion motion){
    pthread_mutex_lock(&mutex_);
    observedConnected_=connected;motion_=motion;feed_.observe(clockMs(),connected,motion);
    if(previewMode()&&previewAt_&&(motion!=Motion::Park||!connected))previewAborted_=true;
    pthread_mutex_unlock(&mutex_);
}
bool Peer::desired(View& v){
    pthread_mutex_lock(&mutex_);
    uint64_t now=clockMs();bool yes=false;const char* why="inactive";
    if(mode_==Protocol){why="diagnostic-only";}
    else if(previewMode()){
        if(previewAborted_)why="preview-aborted-live-navigation-or-motion";
        else if(motion_==Motion::Park&&observedConnected_&&!feed_.active()){
            if(!previewAt_)previewAt_=now;
            const uint64_t elapsed=now-previewAt_;
            // Include registry setup time; examples remain available for 30/56 s after readiness.
            const uint64_t span=mode_==Palette?56000:30000;
            if(elapsed<span){
                yes=true;why="preview-valid";v=View();v.unit="m";v.accent=accent_;
                if(mode_==Palette){v.direction=textOnly;v.palette=int(elapsed/7000);char b[64];snprintf(b,sizeof b,"%02d   %02d   %02d   %02d",v.palette*4,v.palette*4+1,v.palette*4+2,v.palette*4+3);v.road=b;v.distance="0";}
                else if(mode_==RichPreview){
                    v.rich=true;v.direction=kRight;v.distance="12";v.unit="m";v.road="예시 교차로";
                    v.tripData.eta="15:07";v.tripData.remaining="4.3km";v.tripData.nextDirection=kUTurnLeft;v.nextDistance="1.1km";
                }else{
                    unsigned stage=static_cast<unsigned>(elapsed/10000);
                    v.direction=stage==0?kRight:kLeft;v.distance=stage==0?"80":stage==1?"43":"14";
                    v.row.push_back(ClusterLane(stage==0?ClusterLane::kOther:ClusterLane::kTake,kLeft));
                    v.row.push_back(ClusterLane(stage==2?ClusterLane::kTake:ClusterLane::kOther,stage==2?kLeft:kStraightOn));
                    v.row.push_back(ClusterLane(stage==0?ClusterLane::kTake:ClusterLane::kOther,kRight));
                    v.road=stage==0?"예시 우회전":stage==1?"예시 도로명":"예시 목적지";
                }
            }else why="preview-ended";
        }
    }else{yes=feed_.current(now,v);why=feed_.reason(now);}
    if(lastReason_!=why){lastReason_=why;ELOG("F56HUD","INPUT %s mode=%s v050 motion=%s",why,previewMode()?"preview":"live",motionLabel(motion_));}
    pthread_mutex_unlock(&mutex_);return yes;
}
bool Peer::running(){
    pthread_mutex_lock(&mutex_);bool yes=previewMode()?!previewAborted_&&previewAt_&&clockMs()-previewAt_<(mode_==Palette?56000u:30000u):feed_.running(clockMs());pthread_mutex_unlock(&mutex_);return yes;
}
bool Peer::briefPairWait(){
    pthread_mutex_lock(&mutex_);
    bool yes=!previewMode()&&feed_.briefPairWait(clockMs());
    pthread_mutex_unlock(&mutex_);return yes;
}
bool Peer::connectedForGrace(){
    pthread_mutex_lock(&mutex_);
    const bool yes=observedConnected_;
    pthread_mutex_unlock(&mutex_);
    return yes;
}
void Peer::resetTransport(uint32_t now){
    // A new registration always follows a successful release and quiet period.
    // Retain Feed (which keeps the freshest real navigation message), not objects.
    memset(ids_,0,sizeof ids_);memset(created_,0,sizeof created_);
    memset(added_,0,sizeof added_);memset(released_,0,sizeof released_);
    memset(releaseIssued_,0,sizeof releaseIssued_);memset(shadows_,0,sizeof shadows_);
    memset(offer_,0,sizeof offer_);
    registered_=packet_=registry_=conflict_=identified_=offered_=offerBad_=offerPending_=opened_=sizeOk_=fault_=false;
    anyCreate_=cleanFault_=resumeAllowed_=batchKnown_=haveUsable_=false;
    clearWire();planner_=Planner();token_=0;lastBatch_=Kind::Hide;
    cooling_=true;state(Idle,now);
}
void Peer::clearPreviewFlag(){
    if(!previewMode())return;
    unsigned c=0;if(readMode(c)==mode_&&c==accent_&&unlink(flag)==0)ELOG("F56HUD","PREVIEW_FLAG_CLEARED");
}

int Peer::object(uint16_t id)const{for(int i=1;i<=5;++i)if(created_[i]&&ids_[i]==id)return i;return 0;}
bool Peer::all(const bool* v,int first)const{for(int i=first;i<=5;++i)if(!v[i])return false;return true;}
bool Peer::wants(const VmostMsgView& m)const{
    if(phase_==Idle||phase_==Done)return false;
    return (m.addr==0x100&&m.fblock==2&&m.inst==0&&m.fkt==0xa01)||
           (m.addr==target&&m.fblock==0x82&&m.inst==0)||
           (m.addr==target&&m.fblock==0x52&&m.inst==0&&m.fkt==0xcff)||
           (m.fblock==0xf1&&m.inst==6&&m.fkt==0);
}
void Peer::onMessage(const VmostMsgView& m){
    const uint8_t* d=m.data;size_t n=m.len;
    if(m.fblock==2&&(phase_==Registry||phase_==RegistryConfirm)&&m.op==0xc){
        if(!d||!n||n%4||n>4096){conflict_=true;return;}
        unsigned nav=0,hud=0;bool wrong=false;
        for(size_t i=0;i<n;i+=4){if(d[i+2]==0x52)++nav;if(d[i+2]==0x82&&d[i+3]==0){++hud;if(be(d+i)!=target)wrong=true;}}
        if(nav||hud>1||wrong)conflict_=true;else registry_=true;
        return;
    }
    if(m.fblock==0x52&&registered_&&m.op==2){
        offerPending_=true;offerBad_=!d||n!=sizeof expected||memcmp(d,expected,sizeof expected)!=0;
        if(!offerBad_)memcpy(offer_,d,sizeof offer_);else fault_=true;
        return;
    }
    if(m.fblock==0xf1&&phase_==Open&&m.op==0xc){opened_=true;return;}
    if(m.fblock!=0x82||(!ok(m)&&!no(m)))return;
    if(phase_==Identify&&m.fkt==0){identified_=ok(m)&&d&&n>=2&&n<=256;if(!identified_)fault_=true;return;}
    if(!d||n<2){if(no(m))fault_=true;return;}
    uint16_t id=be(d);int i=object(id);
    if((phase_==Create||phase_==CleanWait||phase_==Release)&&m.fkt==0x200&&id>=1&&id<=5){
        if(ok(m)&&n>=4&&be(d+2)&&be(d+2)!=0xffff){
            uint16_t x=be(d+2);
            if((created_[id]&&ids_[id]!=x)||(object(x)&&object(x)!=id)){fault_=cleanFault_=true;return;}
            created_[id]=true;ids_[id]=x;
        }else fault_=true;
        return;
    }
    if(phase_==Attach){
        if(m.fkt==0x22b&&n>=4&&id==ids_[1]){int item=object(be(d+2));if(item>=2){if(ok(m))added_[item]=true;else fault_=true;}}
        if(m.fkt==0xc04&&i==5){sizeOk_=ok(m)&&n>=6&&be(d+n-4)==120&&be(d+n-2)==72;if(!sizeOk_)fault_=true;}
        return;
    }
    if(phase_==Draw){
        if((m.fkt==0x204||m.fkt==0x210||m.fkt==0x203)&&i){
            const bool matched=planner_.acknowledge(token_,m.fkt,id,ok(m));
            ELOG("F56HUD","ACK f=%03x object=%d op=%x matched=%d",m.fkt,i,unsigned(m.op),int(matched));
            if(i==4&&m.fkt==0x210&&matched)ELOG("F56HUD","ROAD_TEXT %s",ok(m)?"ACK":"REJECTED");
            if(matched&&no(m))fault_=true;
            if(matched&&!planner_.awaiting())ELOG("F56HUD","BATCH_%s %s showing=%d",planner_.failed()?"REJECTED":"ACKED",lastBatch_==Kind::Show?"PAINT_SHOW":lastBatch_==Kind::Paint?"PAINT":lastBatch_==Kind::Text?"TEXT":lastBatch_==Kind::Hide?"HIDE":"RELEASE",int(planner_.showing()));
        }
        else if(no(m))fault_=true;
        return;
    }
    if(phase_==Release&&m.fkt==0x203&&i){released_[i]=ok(m);if(no(m))cleanFault_=true;}
}
bool Peer::send(VmostPort& p,uint16_t addr,uint8_t fb,uint8_t inst,uint16_t f,uint8_t op,uint32_t ch,const std::vector<uint8_t>& d){
    if(!p.linked()||d.size()>64)return false;
    VmostMsgOut m;memset(&m,0,sizeof m);m.addr=addr;m.fblock=fb;m.inst=inst;m.fkt=f;m.op=op;m.channel=ch;m.len=d.size();m.data=d.empty()?0:d.data();
    return p.send(m)==0;
}
bool Peer::hud(VmostPort& p,uint16_t f,uint8_t op,const std::vector<uint8_t>& d){
    if(!registered_||!packet_||d.size()<2)return false;
    bool allowed=(op==6&&(f==0x200||f==0x22b||f==0x210||f==0x204||f==0x203||f==0xc04))||
        (op==8&&(f==0x220||f==0x219||f==0x21c||f==0x21b||f==0x21d))||(op==0&&f==0x218);
    if(!allowed||(f==0x200?(be(d.data())<1||be(d.data())>5):!object(be(d.data()))))return false;
    return send(p,target,0x82,0,f,op,2,d);
}
bool Peer::flush(VmostPort& p){return p.f56Flush()==0;}
bool Peer::packet(VmostPort& p,bool open){std::vector<uint8_t>d=field(target);d.push_back(0x82);d.push_back(0);put(d,0x300);d.push_back(0);return send(p,0x100,0xf1,5,open?0:1,0xc,0,d);}
void Peer::beginCleanup(uint32_t now,bool retry){
    clearWire();
    if(phase_==CleanWait||phase_==Release||phase_==Done)return;
    resumeAllowed_=retry&&phase_==Draw&&!previewMode()&&!ending_&&!fault_&&!conflict_&&connectedForGrace();
    if(resumeAllowed_)ending_=true;
    ELOG("F56HUD","INIT_OR_DRAW_STOP phase=%d fault=%d conflict=%d retry=%d",int(phase_),int(fault_),int(conflict_),int(resumeAllowed_));
    state(CleanWait,now);
}
bool Peer::releaseOwned(VmostPort& p){
    bool good=true,sent=false;
    for(int i=5;i>=1;--i)if(created_[i]&&!releaseIssued_[i]){
        releaseIssued_[i]=true;sent=true;
        if(!hud(p,0x203,6,field(ids_[i])))good=false;
    }
    return (!sent||flush(p))&&good;
}
void Peer::cleanup(VmostPort& p,uint32_t now){
    bool good=!cleanFault_;
    if(anyCreate_)for(int i=1;i<=5;++i)if(!created_[i]||!released_[i])good=false;
    if(packet_){good=packet(p,false)&&good;packet_=false;}
    if(registered_){good=(p.f56Register(false)==0)&&good;registered_=false;}
    for(int i=2;i>=0;--i)if(shadows_[i]){good=(p.shadow(fbs[i],insts[i],false)==0)&&good;shadows_[i]=false;}
    const bool resume=good&&resumeAllowed_&&!fault_&&!conflict_&&!previewMode();
    if(resume){
        ELOG("F56HUD","CLEANUP ACKNOWLEDGED; waiting for fresh guidance");
        resetTransport(now);
    }else{
        ELOG("F56HUD","CLEANUP %s; test ends, no automatic retry",good?"ACKNOWLEDGED":"UNCONFIRMED");
        clearPreviewFlag();phase_=Done;
    }
}
// A rich frame can exceed a receiver's in-flight queue even when each packet is
// small. Yield to the MOST reader between chunks. Only the last chunk contains
// acknowledged text calls, which remain a barrier before Show.
void Peer::sendRichChunk(VmostPort& p,uint32_t now){
    const size_t cap=8; const uint32_t spacing=125;
    if(pendingWire_.calls.empty()||int32_t(now-wireDue_)<0)return;
    if(uint32_t(now-wireStarted_)>6500){ELOG("F56HUD","RICH_WIRE_TIMEOUT");beginCleanup(now,true);return;}
    size_t count=0,bytes=0;bool ackPart=false;
    // A flush is a new packet boundary. Some firmware loses brush state
    // between Start packets; each polygon packet carries its explicit brush.
    const size_t budget=176;
    if(wireAt_<pendingWire_.calls.size()&&pendingWire_.calls[wireAt_].function==0x21d){
        for(size_t back=wireAt_;back>0;--back){
            const Command& brush=pendingWire_.calls[back-1];
            if(brush.function==0x218){
                if(!hud(p,brush.function,brush.operation,brush.payload)){beginCleanup(now,true);return;}
                count=1;bytes=brush.payload.size()+8;break;
            }
        }
    }
    while(wireAt_<pendingWire_.calls.size()&&count<cap){
        const Command& c=pendingWire_.calls[wireAt_];
        const size_t cost=c.payload.size()+8;
        if(count&&(bytes+cost>budget||(c.needsAck&&!ackPart)))break;
        ackPart=ackPart||c.needsAck;
        if(!hud(p,c.function,c.operation,c.payload)){ELOG("F56HUD","RICH_SEND_FAILED chunk=%u",unsigned(wirePackets_+1));beginCleanup(now,true);return;}
        ++wireAt_;++count;bytes+=cost;
    }
    if(!flush(p)){ELOG("F56HUD","FLUSH_FAILED rich chunk=%u",unsigned(wirePackets_+1));beginCleanup(now,true);return;}
    ++wirePackets_;
    ELOG("F56HUD","RICH_CHUNK index=%u sent=%u of=%u elapsed=%u bytes=%u calls=%u",unsigned(wirePackets_),unsigned(wireAt_),unsigned(pendingWire_.calls.size()),unsigned(now-wireStarted_),unsigned(bytes),unsigned(count));
    if(wireAt_==pendingWire_.calls.size()){
        ELOG("F56HUD","RICH_PACKETS count=%u max_calls=%u elapsed=%u indexed=0 brush_per_packet=1 byte_budget=176",unsigned(wirePackets_),unsigned(cap),unsigned(now-wireStarted_));
        ELOG("F56HUD","FLUSH_OK %s",pendingWire_.kind==Kind::Paint?"PAINT":"TEXT");clearWire();
    }else wireDue_=now+spacing;
}
void Peer::tick(uint32_t now,VmostPort& p){
    if(phase_==Done)return;
    View v;bool want=desired(v);unsigned currentColour=0;bool enabled=readMode(currentColour)==mode_&&currentColour==accent_&&mode_!=Off&&access(contract::kKombiOff,F_OK)!=0&&identity()&&coding();
#ifdef F56_HOST_TEST
    enabled=true;
#endif
    if(!p.linked()){connectionLost();return;}
    if(!enabled&&phase_!=Idle)beginCleanup(now);
    if(want&&enabled){haveUsable_=true;lastUsable_=now;}
    // During short navigation pauses, keep only the validated, owned HUD session.
    // The planner hides, never displays stale guidance. Disconnects skip this grace.
    const bool liveGrace=!previewMode()&&haveUsable_&&connectedForGrace()&&uint32_t(now-lastUsable_)<30000;
    const bool keep=enabled&&(running()||liveGrace);
    if(offerPending_&&registered_){
        offerPending_=false;std::vector<uint8_t>d(1,offerBad_?1:0);
        if(!send(p,target,0x52,0,0xcff,0xc,0,d)||offerBad_)fault_=true;else offered_=true;
    }
    if(fault_&&phase_!=CleanWait&&phase_!=Release)beginCleanup(now);
    uint32_t age=now-at_;
    switch(phase_){
    case Idle:
        if(!enabled||!want)return;
        if(cooling_&&uint32_t(now-at_)<1500)return;
        if(cooling_){ELOG("F56HUD","RESUME fresh-guidance; registry recheck");cooling_=false;}
        ELOG("F56HUD","navigation input received; checking registry");
        for(int i=0;i<3;++i){if(p.shadow(fbs[i],insts[i],true)!=0){beginCleanup(now);return;}shadows_[i]=true;}
        state(Registry,now);if(!send(p,0x100,2,0,0xa01,1,0,{}))beginCleanup(now);
        return;
    case Registry:
        if(conflict_||!enabled){beginCleanup(now);return;}
        if(age<2500)return;
        if(!registry_){beginCleanup(now);return;}
        state(Identify,now);if(!send(p,target,0x82,0,0,1,0,{}))beginCleanup(now);
        return;
    case Identify:
        if(!identified_){if(age>4000)beginCleanup(now);return;}
        if(!want&&!keep){beginCleanup(now);return;}
        registry_=false;conflict_=false;state(RegistryConfirm,now);
        if(!send(p,0x100,2,0,0xa01,1,0,{}))beginCleanup(now);
        return;
    case RegistryConfirm:
        if(conflict_||!enabled){beginCleanup(now);return;}
        if(age<2500)return;
        if(!registry_||(!want&&!keep)||p.f56Register(true)!=0){beginCleanup(now);return;}
        registered_=true;state(Offer,now);return;
    case Offer:
        if(!offered_){if(age>=10000)beginCleanup(now);return;}
        state(Open,now);packet_=true;if(!packet(p,true)){beginCleanup(now);return;}return;
    case Open:
        if(!opened_){if(age>=4000)beginCleanup(now);return;}
        state(Create,now);
        for(int i=1;i<=5;++i){std::vector<uint8_t>d=field(i);d.push_back(types[i]);d.push_back(0);d.push_back(1);d.insert(d.end(),names[i],names[i]+strlen(names[i])+1);anyCreate_=true;if(!hud(p,0x200,6,d)){beginCleanup(now);return;}}
        if(!flush(p))beginCleanup(now);
        return;
    case Create:
        if(!all(created_,1)){if(age>=12000)beginCleanup(now);return;}
        state(Attach,now);
        for(int i=2;i<=5;++i){std::vector<uint8_t>d=field(ids_[1]);put(d,ids_[i]);d.push_back(0);put(d,roles[i]);if(!hud(p,0x22b,6,d)){beginCleanup(now);return;}}
        if(!hud(p,0xc04,6,field(ids_[5]))||!flush(p))beginCleanup(now);
        return;
    case Attach:
        if(!all(added_,2)||!sizeOk_){if(age>=12000)beginCleanup(now);return;}
        if((!want&&!keep)||!planner_.ready(Objects{ids_[1],ids_[2],ids_[3],ids_[4],ids_[5]},offer_,6,120,72)){beginCleanup(now);return;}
        if(previewMode()){pthread_mutex_lock(&mutex_);previewAt_=clockMs();pthread_mutex_unlock(&mutex_);}
        ELOG("F56HUD","READY 5 objects / 120x72 mode=%s",previewMode()?"preview":"live");state(Draw,now);return;
    case Draw:{
        if(!pendingWire_.calls.empty()){
            // Do not finish a drawing after navigation becomes unsafe/disabled.
            // A split state/position pair is expected. Pause the sender briefly,
            // rather than tearing down the registry on every split update.
            if(!want&&enabled&&!planner_.failed()&&briefPairWait())return;
            if(!want||!enabled||planner_.failed()){
                ELOG("F56HUD","RICH_ABORT no-current-guidance-or-fault");
                const bool normalPause=enabled&&!planner_.failed()&&!fault_&&!conflict_&&!previewMode();
                beginCleanup(now,enabled&&planner_.failed());
                // A valid route transition is not a transport failure. Permit a
                // fresh registration after verified release without spending
                // the one-shot transport error retry.
                if(normalPause)resumeAllowed_=true;
                return;
            }
            sendRichChunk(p,now);return;
        }
        if(!want&&enabled&&briefPairWait())return;
        Batch b;
        if(planner_.next(clockMs(),want&&enabled?&v:0,b,keep)){
            token_=b.token;lastBatch_=b.kind;batchKnown_=true;
            const char* name=b.kind==Kind::Show?"PAINT_SHOW":b.kind==Kind::Paint?"PAINT":b.kind==Kind::Text?"TEXT":b.kind==Kind::Hide?"HIDE":"RELEASE";
            ELOG("F56HUD","BATCH %s calls=%u dir=%d distance=%s input=%d",name,unsigned(b.calls.size()),want?v.direction:0,want?v.distance.c_str():"-",int(want));
            if(b.kind==Kind::Paint&&want)ELOG("F56HUD","LANE_DRAW count=%u recommended=%s colour=%02u",unsigned(v.row.size()),lanes::recommended(v.row).c_str(),v.accent);
            if(b.kind==Kind::Release){
                resumeAllowed_=enabled&&!previewMode()&&!fault_&&!conflict_&&(!planner_.failed()||(!ending_&&connectedForGrace()));
                if(planner_.failed()&&resumeAllowed_)ending_=true;
                ELOG("F56HUD","RELEASE_REASON %s resume=%d",resumeAllowed_?"no-current-guidance":"stop-or-fault",int(resumeAllowed_));
                state(Release,now);if(!releaseOwned(p))cleanFault_=true;return;
            }
            if(want&&v.rich&&(b.kind==Kind::Paint||b.kind==Kind::Text)&&b.calls.size()>8){
                pendingWire_=b;wireAt_=wirePackets_=0;wireDue_=wireStarted_=now;
                sendRichChunk(p,now);return;
            }
            for(const Command& c:b.calls)if(!hud(p,c.function,c.operation,c.payload)){beginCleanup(now,true);return;}
            if(!flush(p)){ELOG("F56HUD","FLUSH_FAILED %s",name);beginCleanup(now,true);return;}
            ELOG("F56HUD","FLUSH_OK %s",name);
        }
        if(planner_.failed()){beginCleanup(now,true);return;}
        return;}
    case CleanWait:
        // Before release, allow late create acknowledgements to identify owned objects.
        if(anyCreate_&&!all(created_,1)&&age<12000)return;
        state(Release,now);
        if(created_[1]){std::vector<uint8_t>d=field(ids_[1]);d.push_back(0);if(!hud(p,0x204,6,d))cleanFault_=true;}
        if(!releaseOwned(p))cleanFault_=true;
        return;
    case Release:{if(!releaseOwned(p))cleanFault_=true;bool done=true;for(int i=1;i<=5;++i)if(created_[i]&&!released_[i])done=false;if(done||age>=12000)cleanup(p,now);return;}
    case Done:return;
    }
}
void Peer::finish(VmostPort& p){
    if(phase_==Idle||phase_==Done)return;
    resumeAllowed_=false;
    // Shutdown never starts fresh navigation. Bounded best effort for known owned objects.
    if(phase_!=Release){state(Release,0);
        if(created_[1]){std::vector<uint8_t>d=field(ids_[1]);d.push_back(0);hud(p,0x204,6,d);}
        if(!releaseOwned(p))cleanFault_=true;
    }
    p.pump(1800);cleanup(p,0);
}
void Peer::connectionLost(){if(phase_!=Done&&phase_!=Idle)ELOG("F56HUD","STOP MOST connection lost; cleanup unconfirmed");phase_=Done;}
}}}
