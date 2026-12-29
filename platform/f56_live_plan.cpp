// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "f56_live_plan.hpp"
#include "kombi_display.hpp"
#include "f56_pictures.h"
#include "f56_rich_layout.hpp"
#include "evo_log.hpp"
#include <algorithm>
#include <cstring>
#include <set>
#include <cstdio>

namespace evo { namespace kombi { namespace f56 {

const char* motionLabel(Motion m) {
    switch(m){case Motion::Park:return "park";case Motion::WheelZero:return "wheel-zero";case Motion::Brake:return "parking-brake";case Motion::Moving:return "moving";case Motion::Reverse:return "reverse";default:return "unknown";}
}
namespace {
const char* label(int type) {
    static const char* table[]={"UNKNOWN","DEPART","ROAD CHANGE","KEEP LEFT","KEEP RIGHT","SLIGHT LEFT","SLIGHT RIGHT","LEFT","RIGHT","SHARP LEFT","SHARP RIGHT","U-TURN L","U-TURN R","ON RAMP L","ON RAMP R","ON RAMP L","ON RAMP R","ON RAMP L","ON RAMP R","ON RAMP L","ON RAMP R","EXIT L","EXIT R","EXIT L","EXIT R","FORK LEFT","FORK RIGHT","MERGE LEFT","MERGE RIGHT","MERGE","ROUNDABOUT","ROUNDABOUT","ROUNDABOUT","ROUNDABOUT","ROUNDABOUT","ROUNDABOUT","STRAIGHT","FERRY","FERRY","DEST","DEST AHEAD","DEST LEFT","DEST RIGHT","ROUNDABOUT","ROUNDABOUT","ROUNDABOUT","ROUNDABOUT"};
    return type<0?"MISSING":type<47?table[type]:"OTHER";
}
bool stationary(Motion m){return m==Motion::Park||m==Motion::WheelZero||m==Motion::Brake;}
}
bool Feed::hold(uint64_t ms)const{
    return observed_&&connected_&&stationary(motion_)&&ms>=observedAt_&&ms-observedAt_<1500&&
           havePosition_&&ms>=positionAt_&&ms-positionAt_<300000;
}
bool Feed::running(uint64_t ms)const{
    return active_&&(!observed_||connected_)&&ms>=lastAt_&&(ms-lastAt_<300000||hold(ms));
}
// The state and position arrive in different AA messages. A sub-250ms
// transition is not a route stop; don't initiate a hide/repaint for that gap.
bool Feed::briefPairWait(uint64_t ms) const {
    return active_ && (!observed_||connected_) && motion_!=Motion::Reverse &&
        !havePosition_ && stateId_ && ms>=lastAt_ && ms-lastAt_<250;
}
void Feed::clearPair() {
    inbox_.clear();
    if(active_&&!activeStatus_.empty())inbox_.keep(kNavStatus,activeStatus_.data(),activeStatus_.size());
    lastState_.clear();stateId_=0;havePosition_=false;positionAt_=0;
    trip_=trip::Trip();currentRoad_.clear();stepRoad_.clear();destination_.clear();row_.clear();
    roadState_=road::State::Waiting;stepState_=destinationState_=road::State::Absent;lanesState_=lanes::State::Absent;
}
void Feed::ended(){active_=false;activeStatus_.clear();clearPair();}
void Feed::message(uint16_t id,const uint8_t* p,size_t n,uint64_t ms){
    if(id!=kNavStatus&&id!=kNavState&&id!=kNavTurn&&id!=kNavPosition&&id!=kNavTurnDistance)return;
    if(!p||!n||n>kMaxNavBody){ended();return;}
    if(id==kNavStatus){
        NavInbox temp;temp.keep(id,p,n);
        if(!temp.guiding()){ended();return;}
        const bool wasActive=active_;
        active_=true;lastAt_=ms;activeStatus_.assign(p,p+n);
        if(!wasActive){clearPair();routeAt_=ms;}
        return;
    }
    if(!active_)return;
    if(id==kNavState||id==kNavTurn){
        lastAt_=ms;
        if(stateId_==kNavState&&id==kNavTurn)return;
        if(id==stateId_&&n==lastState_.size()&&std::equal(lastState_.begin(),lastState_.end(),p))return;
        clearPair();stateId_=id;lastState_.assign(p,p+n);
        if(rich_&&id==kNavState)trip::state(p,n,trip_);
        if(withLanes_&&id==kNavState)lanesState_=lanes::read(p,n,row_);
        if(withRoad_&&withStep_&&id==kNavState){stepState_=road::parseStep(p,n,stepRoad_);destinationState_=road::parseDestination(p,n,destination_);}
        inbox_.keep(id,p,n);
        return;
    }
    if((id==kNavPosition&&stateId_==kNavState)||(id==kNavTurnDistance&&stateId_==kNavTurn)){
        if(rich_&&id==kNavPosition)trip::position(p,n,trip_);
        if(withRoad_)roadState_=id==kNavPosition?road::parse(p,n,currentRoad_):road::State::Absent;
        inbox_.keep(id,p,n);havePosition_=true;positionAt_=ms;lastAt_=ms;
    }
}
const char* Feed::evaluate(uint64_t ms,View& v,int& type,int& metres)const{
    v=View();type=-1;metres=-1;
    if(!active_||(observed_&&!connected_))return "inactive";
    Maneuver m;
    if(!inbox_.guiding()||!inbox_.nextManeuver(m))return "unparsed-step";
    type=m.type;
    if(!havePosition_)return "waiting-position";
    if(!m.hasMetres||m.metres<0)return "unparsed-position";
    metres=static_cast<int>(m.metres);
    if(motion_==Motion::Reverse)return "reverse";
    if(ms<positionAt_||(ms-positionAt_>=freshMs_&&!hold(ms)))return "stale-position";
    if(type<1||type>46)return type<0?"missing-type":"unknown-type";
    if(!rich_&&m.metres>999)return "distance-over-999m";
    v.direction=clusterDirection(type);
    // Name changes, merge with no side, depart/ferry/ramps: show text, not a guessed direction.
    if(type==1||type==2||type==29||type==37||type==38||(type>=13&&type<=24))v.direction=textOnly;
    if(v.direction!=textOnly&&hudPicture(v.direction,120,72).empty())return "unsupported-turn";
    v.distance=std::to_string(m.metres);v.unit="m";
    if(rich_){
        v.rich=true;v.tripData=trip_;
        const std::string formatted=trip::formatDistance(m.metres);
        v.unit=m.metres>=1000?"km":"m";
        v.distance=formatted.substr(0,formatted.size()-v.unit.size());
        // The glyph in the second row is used only for a received second step; no fabricated next distance.
        if(!road::valid(v.tripData.nextRoad,28))v.tripData.nextRoad.clear();
    }
    // Type 2 is a change-of-road/name instruction, not a turn direction.
    // Preserve the actual road text, but suppress the internal diagnostic label.
    const std::string action=type!=2&&(v.direction==textOnly||type>=39)?label(type):"";
    const bool current=withRoad_&&roadState_==road::State::Present;
    const bool step=withRoad_&&withStep_&&stepState_==road::State::Present&&(roadState_==road::State::Absent||roadState_==road::State::Empty);
    const bool dest=withRoad_&&withStep_&&destinationState_==road::State::Present&&action.empty();
    if(rich_&&stepState_==road::State::Present)v.road=road::format(stepRoad_,action,true);
    else if(dest&&(!(current||step)||(ms>=routeAt_&&((ms-routeAt_)/8000)%2==1)))v.road=road::format(destination_,"",false,true);
    else if(current)v.road=road::format(currentRoad_,action);
    else if(step)v.road=road::format(stepRoad_,action,true);
    else if(!action.empty())v.road=action;
    else if(type!=2&&type!=7&&type!=8)v.road=label(type);
    if(withLanes_&&lanesState_==lanes::State::Ready&&!rich_){v.row=row_;v.accent=accent_;}
    if(rich_){
        // Prioritize a confirmed camera cue over the rotating trip text. Do
        // not carry the cue across a new navigation state or synthesize one.
        const std::string* alert=nullptr;
        if(stepState_==road::State::Present&&road::alertKind(stepRoad_))alert=&stepRoad_;
        if(roadState_==road::State::Present&&road::alertKind(currentRoad_)&&
           (!alert||road::alertKind(currentRoad_)>road::alertKind(*alert)))alert=&currentRoad_;
        if(alert){
            // If the original text is too long for the native field, display
            // just an explicitly present Korean keyword rather than truncate it.
            if(road::alertKind(*alert)==2){
                v.road=road::format(*alert,"",true);
                if(road::alertKind(v.road)!=2||v.road.size()>42||v.road.find("..")!=std::string::npos)v.road="구간단속";
            }
            else{v.road=road::format(*alert,"",true);if(!road::alertKind(v.road)){
                static const char* terms[]={"신호과속","신호 과속","과속단속","과속 단속","단속카메라","단속 카메라","신호단속","신호 단속"};
                for(const char* t:terms)if(alert->find(t)!=std::string::npos){v.road=t;break;}
            }}
        }
    }
    return ms-positionAt_>=freshMs_?"hold-still":v.direction==textOnly?"valid-text":"valid";
}
bool Feed::current(uint64_t ms,View& v)const{
    int t,d;const char* r=evaluate(ms,v,t,d);
    return !strcmp(r,"valid")||!strcmp(r,"valid-text")||!strcmp(r,"hold-still");
}
const char* Feed::reason(uint64_t ms)const{View v;int t,d;return evaluate(ms,v,t,d);}
std::string Feed::diagnostic(uint64_t ms)const{
    int t,d;View v;const char* r=evaluate(ms,v,t,d);char b[160];
    snprintf(b,sizeof b,"type=%d label=%s metres=%d pair=%s current=%s",t,label(t),d,r,road::name(roadState_));return b;
}
std::string Feed::tripInfo()const{
    char b[200];snprintf(b,sizeof b,"steps=%u destinations=%u position_steps=%u position_destinations=%u next=%s next_distance=unavailable eta=%s remaining=%s",
        trip_.steps,trip_.destinations,trip_.positionSteps,trip_.positionDestinations,trip_.nextDirection>=0?"present":"absent",trip_.eta.empty()?"absent":"present",trip_.remaining.empty()?"absent":"present");
    return b;
}
std::string Feed::laneInfo()const{
    char b[120];snprintf(b,sizeof b,"state=%s count=%u recommended=%s colour=%02u",lanes::name(lanesState_),unsigned(row_.size()),lanes::recommended(row_).c_str(),accent_);return b;
}

std::string Feed::cameraInfo()const{
    const unsigned step=stepState_==road::State::Present?road::alertKind(stepRoad_):0;
    std::string cue; const bool fromCue=!lastState_.empty()&&road::parseStepCue(lastState_.data(),lastState_.size(),cue)==road::State::Present&&cue==stepRoad_&&road::alertKind(cue)>0;
    const unsigned current=roadState_==road::State::Present?road::alertKind(currentRoad_):0;
    const unsigned kind=std::max(step,current);
    if(!kind)return "";
    const std::string& alert=current>step?currentRoad_:stepRoad_;
    const bool averageLabel=alert.find("평균속도")!=std::string::npos||alert.find("평균 속도")!=std::string::npos;
    const bool endLabel=alert.find("구간 종료")!=std::string::npos||alert.find("구간종료")!=std::string::npos||alert.find("구간 남은거리")!=std::string::npos;
    return std::string("kind=")+(kind==2?"section":"camera")+" source="+(current>step?"8007":fromCue?"8006.1.4.1":"8006.1.2.1")+" basis=parsed-text average_label="+(averageLabel?"present":"absent")+" end_label="+(endLabel?"present":"absent")+" average_speed=unavailable section_distance=unavailable";
}

namespace {
const uint16_t kVisibility=0x204, kText=0x210, kClearImage=0x220, kRelease=0x203;
void put16(std::vector<uint8_t>& v, unsigned x) {
    v.push_back(static_cast<uint8_t>(x>>8)); v.push_back(static_cast<uint8_t>(x));
}
Command call(uint16_t function, uint8_t op, uint16_t field, bool ack) {
    Command c={function,op,std::vector<uint8_t>(),ack};
    put16(c.payload,field); return c;
}
void byteCall(Batch& b,uint16_t f,uint8_t op,uint16_t id,uint8_t value,bool ack=false) {
    Command c=call(f,op,id,ack); c.payload.push_back(value); b.calls.push_back(c);
}
void visibility(Batch& b,uint16_t id,bool show) { byteCall(b,kVisibility,6,id,show?1:0,true); }
void text(Batch& b,uint16_t id,const std::string& s) {
    Command c=call(kText,6,id,true); if(road::ascii(s)){
        c.payload.push_back(1);c.payload.insert(c.payload.end(),s.begin(),s.end());c.payload.push_back(0);
    }else{
        c.payload.push_back(0);size_t pos=0;unsigned cp=0;
        while(pos<s.size()&&road::next(s,pos,cp))put16(c.payload,cp);
        put16(c.payload,0);
    }
    b.calls.push_back(c);
}
uint16_t field(const Command& c) { return static_cast<uint16_t>((c.payload[0]<<8)|c.payload[1]); }
bool safeView(const View& v) {
    return (v.direction==textOnly||!hudPicture(v.direction,120,72).empty()) && (v.unit=="m"||(v.rich&&v.unit=="km")) &&
        !v.distance.empty() && v.distance.size()<=(v.rich?6u:3u) &&
        std::all_of(v.distance.begin(),v.distance.end(),[](char x){return (x>='0'&&x<='9')||x=='.';}) &&
        road::valid(v.road,28)&&v.row.size()<=kMaxLanes&&v.accent<=31&&v.palette>=-1&&v.palette<8;
}

}

bool Planner::ready(const Objects& ids,const uint8_t* offer,size_t n,unsigned w,unsigned h) {
    static const uint8_t confirmed[]={1,0,0x5e,0,0xb8,3};
    const std::set<uint16_t> fields={ids.frame,ids.distance,ids.unit,ids.road,ids.icon};
    if(attached_ || waiting_ || !released_ || !offer || n!=sizeof confirmed || std::memcmp(offer,confirmed,n) ||
       w!=120 || h!=72 || fields.size()!=5 || fields.count(0) || fields.count(0xffff)) return false;
    ids_=ids; attached_=true; released_=false; failed_=closing_=shown_=painted_=hideTried_=false;
    displayed_=staged_=pendingView_=View(); expected_.clear(); return true;
}

void Planner::picture(const View& v,Batch& b) const {
    b.calls.push_back(call(kClearImage,8,ids_.icon,false));
    byteCall(b,0x219,8,ids_.icon,2);
    byteCall(b,0x21c,8,ids_.icon,3);
    int lastColour=-1;
    auto poly=[&](const std::vector<HudPoint>& points,unsigned colour){
        if(points.size()<3||points.size()>8||colour>31)return;
        for(const HudPoint& p:points)if(p.x<0||p.x>=120||p.y<0||p.y>=72)return;
        if(!v.rich||lastColour!=static_cast<int>(colour)){byteCall(b,0x218,0,ids_.icon,static_cast<uint8_t>(colour));lastColour=static_cast<int>(colour);}
        Command c=call(0x21d,8,ids_.icon,false);put16(c.payload,0);c.payload.push_back(3);c.payload.push_back(static_cast<uint8_t>(points.size()));
        for(const HudPoint& p:points){put16(c.payload,p.x);put16(c.payload,p.y);}b.calls.push_back(c);
    };
    auto rect=[&](int x,int y,int w,int h,unsigned c){
        std::vector<HudPoint> p={{static_cast<int16_t>(x),static_cast<int16_t>(y)},{static_cast<int16_t>(x+w),static_cast<int16_t>(y)},{static_cast<int16_t>(x+w),static_cast<int16_t>(y+h)},{static_cast<int16_t>(x),static_cast<int16_t>(y+h)}};poly(p,c);
    };
    if(v.rich){
        const rich::Layout layout=rich::layout(v.direction,v.distance+v.unit,v.tripData.eta,v.tripData.remaining,v.tripData.nextDirection,v.nextDistance);
        // No silent removal of destination fields to fit a long distance.
        ELOG("F56HUD","RICH_LAYOUT ui=right_stack polygons=%u eta=%s remaining=%s labels=%s native_distance=%d next=%d",
            unsigned(layout.picture.size()),layout.eta?"draw":"absent",layout.remaining?"draw":"absent",
            layout.eta||layout.remaining?"ko":"none",int(layout.nativeDistance),int(layout.hasNext));
        if(layout.picture.size()<=rich::maxPolygons)for(const HudShape& shape:layout.picture)poly(shape.points,shape.colour);
        return;
    }
    if(v.palette>=0){
        for(int i=0;i<4;++i){rect(8+28*i,15,16,23,static_cast<unsigned>(v.palette*4+i));rect(8+28*i,41,16,2,4);}return;
    }
    if(v.direction!=textOnly)for(HudShape shape:hudPicture(v.direction,120,72)){
        if(!v.row.empty())for(HudPoint& p:shape.points){p.x=69+(p.x-69)*2/3;p.y=(p.y*3+2)/5+27;}
        poly(shape.points,shape.colour);
    }
    // Draw only actual validated lanes. Compact centered row, top of the 120x72 buffer.
    if(!v.row.empty()){
        int cell=std::min(24,112/static_cast<int>(v.row.size()));
        int start=(120-cell*static_cast<int>(v.row.size()))/2;
        for(size_t i=0;i<v.row.size();++i){
            const bool take=v.row[i].kind==ClusterLane::kTake;
            unsigned colour=take?v.accent:4;const int x=start+static_cast<int>(i)*cell;
            for(HudShape shape:hudPicture(v.row[i].arrow,120,72)){
                for(HudPoint& p:shape.points){p.x=x+2+(p.x-28)*(cell-4)/84;p.y=2+p.y*19/72;}
                poly(shape.points,colour);
            }
            if(take)rect(x+2,23,cell-4,2,4);
        }
    }
}

void Planner::texts(const View& v,const View* old,Batch& b) const {
    if(v.rich){
        // Only very complicated layouts use the known native distance objects.
        // Redraw/reset the objects on a mode transition in the same batch.
        const rich::Layout l=rich::layout(v.direction,v.distance+v.unit,v.tripData.eta,v.tripData.remaining,v.tripData.nextDirection,v.nextDistance);
        bool oldNative=false;
        if(old&&old->rich)oldNative=rich::layout(old->direction,old->distance+old->unit,
            old->tripData.eta,old->tripData.remaining,old->tripData.nextDirection,old->nextDistance).nativeDistance;
        if(!old||!old->rich||oldNative!=l.nativeDistance||(l.nativeDistance&&old->distance!=v.distance))
            text(b,ids_.distance,l.nativeDistance?v.distance:"");
        if(!old||!old->rich||oldNative!=l.nativeDistance||(l.nativeDistance&&old->unit!=v.unit))
            text(b,ids_.unit,l.nativeDistance?v.unit:"");
        // Retain a final, acknowledged text request as a pacing barrier.
        text(b,ids_.road,v.road);
        return;
    }
    if(!old||old->distance!=v.distance) text(b,ids_.distance,v.distance);
    if(!old||old->unit!=v.unit) text(b,ids_.unit,v.unit);
    if(!old||old->road!=v.road) text(b,ids_.road,v.road);
}
void Planner::start(Kind kind,uint64_t ms,Batch& b) {
    b.kind=kind; b.token=++seq_; pending_=kind; started_=ms;
    expected_.clear();
    for(size_t i=0;i<b.calls.size();++i)
        if(b.calls[i].needsAck) expected_.push_back(Key{b.calls[i].function,field(b.calls[i]),false});
    waiting_=!expected_.empty();
    if(!waiting_) finishBatch();
}
void Planner::finishBatch() {
    waiting_=false;
    switch(pending_) {
        case Kind::Hide: shown_=false; painted_=false; break;
        case Kind::Paint: staged_=pendingView_; painted_=true; break;
        case Kind::Show: displayed_=staged_; shown_=true; break;
        case Kind::Text: displayed_=pendingView_; break;
        case Kind::Release: released_=true; attached_=false; shown_=painted_=false; break;
    }
}
void Planner::failBatch() {
    waiting_=false; failed_=true; closing_=true;
    if(pending_==Kind::Release) { attached_=false; released_=false; }
    // A failed show may still be visible. Try to hide before release.
    if(pending_==Kind::Show) shown_=true;
    if(pending_==Kind::Hide) hideTried_=true;
}
bool Planner::acknowledge(uint64_t token,uint16_t function,uint16_t id,bool success) {
    if(!waiting_||token!=seq_) return false;
    for(size_t i=0;i<expected_.size();++i) {
        Key& k=expected_[i];
        if(k.done||k.function!=function||k.field!=id) continue;
        if(!success) { failBatch(); return true; }
        k.done=true;
        if(std::all_of(expected_.begin(),expected_.end(),[](const Key& x){return x.done;})) finishBatch();
        return true;
    }
    return false;
}

bool Planner::next(uint64_t ms,const View* want,Batch& b,bool pause) {
    b=Batch();
    if(!attached_) return false;
    if((!want || !safeView(*want))&&!pause) closing_=true;
    if(waiting_) {
        if(ms<started_ || ms-started_>=ackMs_) failBatch();
        else return false;
    }
    if(!attached_) return false;
    if(closing_) {
        // Try one hide, then release only the IDs this initialization gave us.
        if(!hideTried_) {
            hideTried_=true; visibility(b,ids_.frame,false); start(Kind::Hide,ms,b); return true;
        }
        const uint16_t order[]={ids_.icon,ids_.road,ids_.unit,ids_.distance,ids_.frame};
        for(size_t i=0;i<5;++i) b.calls.push_back(call(kRelease,6,order[i],true));
        start(Kind::Release,ms,b); return true;
    }
    if(!want||!safeView(*want)){
        if(shown_){visibility(b,ids_.frame,false);start(Kind::Hide,ms,b);return true;}
        painted_=false;return false;
    }
    if(shown_) {
        if(!displayed_.sameGeometry(*want)){
            visibility(b,ids_.frame,false);start(Kind::Hide,ms,b);return true;
        }
        if(displayed_==*want)return false;
        // Do not clear a stable picture. Only actual visual changes repaint.
        // Coalesce numeric updates while a frame is being transmitted/ACKed.
        if(want->rich&&!displayed_.samePicture(*want)){
            if(ms>=lastRichPaint_&&ms-lastRichPaint_<3000)return false;
            picture(*want,b);lastRichPaint_=ms;
        }
        texts(*want,&displayed_,b);
        if(b.calls.empty())return false;
        pendingView_=*want;start(Kind::Text,ms,b);return true;
    }
    if(!painted_ || !staged_.sameGeometry(*want)) {
        pendingView_=*want; picture(*want,b); texts(*want,nullptr,b); if(want->rich)lastRichPaint_=ms;
        start(Kind::Paint,ms,b); return true;
    }
    // Never reveal a direction superseded during paint. Text changes of the
    // same direction are coalesced and updated after visibility is confirmed.
    const uint16_t show[]={ids_.icon,ids_.road,ids_.unit,ids_.distance,ids_.frame};
    for(size_t i=0;i<5;++i) visibility(b,show[i],true);
    start(Kind::Show,ms,b); return true;
}

}}}
