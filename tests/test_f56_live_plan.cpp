// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "f56_live_plan.hpp"
#include "f56_rich_layout.hpp"
#include "f56_protocol_probe.hpp"
#include "kombi_display.hpp"
#include "kombi_test_util.hpp"
#include <cstdio>
#include <cstring>
using namespace evo::kombi;
using namespace evo::kombi::f56;
using namespace kombitest;

static const uint8_t offer[]={1,0,0x5e,0,0xb8,3};
static const Objects ids={0x41,0x42,0x43,0x44,0x45};
static uint16_t fieldId(const Command& c) {
    return static_cast<uint16_t>((c.payload[0]<<8)|c.payload[1]);
}
static void send(Feed& f,uint16_t id,const Bytes& b,uint64_t t) {
    f.message(id,b.empty()?nullptr:b.data(),b.size(),t);
}
static void ack(Planner& p,const Batch& b) {
    for(size_t i=0;i<b.calls.size();++i) {
        const Command& c=b.calls[i];
        if(c.needsAck) CHECK(p.acknowledge(b.token,c.function,fieldId(c),true));
    }
}
static View wanted(Feed& f,uint64_t t,int dir,const char* distance) {
    View v; CHECK(f.current(t,v)&&v.direction==dir&&v.distance==distance&&v.unit=="m");
    return v;
}
static void paintChecks(const Batch& b) {
    unsigned polys=0;
    for(const Command& c:b.calls) if(c.function==0x21d) {
        ++polys; CHECK(c.operation==8 && fieldId(c)==ids.icon);
        CHECK(c.payload[4]==3 && c.payload[5]>=3 && c.payload[5]<=8);
        CHECK(c.payload.size()==6u+4u*c.payload[5]);
        for(unsigned i=0;i<c.payload[5];++i) {
            const size_t pos=6+4*i;
            CHECK((c.payload[pos]*256+c.payload[pos+1])<120);
            CHECK((c.payload[pos+2]*256+c.payload[pos+3])<72);
        }
    }
    CHECK(polys==4);
}
static void inputChecks() {
    Feed f; f.configure(false,false,false,5); View v;
    send(f,kNavPosition,position(80,"80",kUnitMetres),0); CHECK(!f.current(0,v));
    send(f,kNavStatus,status(1),0);
    send(f,kNavState,state(Step(8,"TEST RIGHT")),1);
    CHECK(!f.current(1,v));
    send(f,kNavPosition,position(80,"80",kUnitMetres),2);
    wanted(f,2,kRight,"80");
    // Duplicate state is not a new turn; changed state invalidates distance.
    send(f,kNavState,state(Step(8,"TEST RIGHT")),3); wanted(f,3,kRight,"80");
    send(f,kNavState,state(Step(7,"TEST LEFT")),4); CHECK(!f.current(4,v));
    send(f,kNavPosition,position(43,"43",kUnitMetres),5); wanted(f,5,kLeft,"43");
    send(f,kNavPosition,position(14,"14",kUnitMetres),6); wanted(f,6,kLeft,"14");
    CHECK(!f.current(10006,v)); CHECK(!f.current(5,v));
    send(f,kNavStatus,status(3),10007); CHECK(!f.current(10007,v));
    send(f,kNavStatus,status(1),10008);
    send(f,kNavPosition,position(12,"12",kUnitMetres),10009); CHECK(!f.current(10009,v));
    send(f,kNavState,state(Step(7,"\xed\x95\x9c\xea\xb8\x80")),10010);
    send(f,kNavPosition,position(20,"20",kUnitMetres),10011);
    CHECK(wanted(f,10011,kLeft,"20").road.empty());
    send(f,kNavPosition,position(1000,"1",kUnitKilometres),10012); CHECK(!f.current(10012,v));
    send(f,kNavState,state(Step(99,"OTHER")),10013);
    send(f,kNavPosition,position(20,"20",kUnitMetres),10014); CHECK(!f.current(10014,v));
    f.ended(); CHECK(!f.current(10015,v));
    puts("PASS raw navigation lifecycle, no mixed stale turn/distance, unsupported data suppressed");
}
static void delayedUpdates() {
    Feed f; f.configure(false,false,false,5); Planner p; Batch b,tmp;
    CHECK(!p.ready(ids,offer,sizeof offer,119,72));
    CHECK(!p.ready(Objects{1,2,3,3,5},offer,sizeof offer,120,72));
    CHECK(p.ready(ids,offer,sizeof offer,120,72));
    send(f,kNavStatus,status(1),0);
    send(f,kNavState,state(Step(8,"TEST RIGHT")),1);
    send(f,kNavPosition,position(80,"80",kUnitMetres),2);
    View v=wanted(f,2,kRight,"80");
    CHECK(p.next(2,&v,b)&&b.kind==Kind::Paint); paintChecks(b);
    CHECK(!p.next(2000,&v,tmp));
    CHECK(!p.acknowledge(b.token+1,0x210,ids.distance,true));
    ack(p,b);
    CHECK(p.next(3002,&v,b)&&b.kind==Kind::Show);
    ack(p,b); CHECK(p.showing());
    send(f,kNavState,state(Step(7,"TEST LEFT")),6010);
    send(f,kNavPosition,position(43,"43",kUnitMetres),6011);
    v=wanted(f,6011,kLeft,"43"); CHECK(p.next(6011,&v,b)&&b.kind==Kind::Hide); ack(p,b);
    CHECK(p.next(9011,&v,b)&&b.kind==Kind::Paint); paintChecks(b); ack(p,b);
    // A fresh distance arrives while the direction is being painted.
    send(f,kNavPosition,position(14,"14",kUnitMetres),12011); v=wanted(f,12011,kLeft,"14");
    CHECK(p.next(12011,&v,b)&&b.kind==Kind::Show); ack(p,b);
    CHECK(p.next(15011,&v,b)&&b.kind==Kind::Text);
    CHECK(b.calls.size()==1&&b.calls[0].function==0x210&&fieldId(b.calls[0])==ids.distance);
    CHECK(b.calls[0].payload==Bytes({0,0x42,1,'1','4',0})); ack(p,b);
    CHECK(!p.next(18011,&v,b));
    f.ended(); CHECK(p.next(18012,nullptr,b)&&b.kind==Kind::Hide); ack(p,b);
    CHECK(p.next(21012,nullptr,b)&&b.kind==Kind::Release&&b.calls.size()==5); ack(p,b);
    CHECK(p.released()&&!p.showing()); CHECK(!p.next(24012,nullptr,b));
    puts("PASS 80m right -> 43m left -> 14m left, 3s ACK pacing, distance-only update, release");
}
static void supersededAndTimeout() {
    Planner p; Batch b;
    View l,r;
    l.direction=kLeft;l.distance="43";l.unit="m";
    r.direction=kRight;r.distance="80";r.unit="m";
    CHECK(p.ready(ids,offer,sizeof offer,120,72));
    CHECK(p.next(0,&r,b)&&b.kind==Kind::Paint);
    const uint64_t first=b.token;
    ack(p,b);
    CHECK(p.next(3000,&l,b)&&b.kind==Kind::Paint); // never shows obsolete direction
    CHECK(!p.acknowledge(first,0x210,ids.distance,true));
    ack(p,b); CHECK(p.next(6000,&l,b)&&b.kind==Kind::Show); ack(p,b);
    CHECK(p.next(9000,&r,b)&&b.kind==Kind::Hide);
    CHECK(!p.next(20999,&r,b));
    CHECK(p.next(21000,&r,b)&&b.kind==Kind::Release&&p.failed());
    // Unconfirmed release permanently locks out this planner instance.
    CHECK(!p.next(33000,&r,b)); CHECK(!p.released()&&p.failed());
    CHECK(!p.ready(ids,offer,sizeof offer,120,72));
    puts("PASS superseded direction never revealed, ACK timeout stops updates, unconfirmed release locks out");
}
static void rapidAndCancel() {
    Planner p; Batch b,none;
    View v; v.direction=kLeft; v.distance="43"; v.unit="m";
    CHECK(p.ready(ids,offer,sizeof offer,120,72));
    CHECK(p.next(0,&v,b)&&b.kind==Kind::Paint); ack(p,b);
    CHECK(p.next(3000,&v,b)&&b.kind==Kind::Show); ack(p,b);
    v.distance="35"; CHECK(p.next(6000,&v,b)&&b.kind==Kind::Text);
    v.distance="30"; CHECK(!p.next(7000,&v,none));
    v.distance="20"; CHECK(!p.next(8000,&v,none));
    v.distance="14"; ack(p,b);
    CHECK(p.next(9000,&v,b)&&b.kind==Kind::Text&&b.calls.size()==1);
    CHECK(b.calls[0].payload==Bytes({0,0x42,1,'1','4',0}));
    // End arrives during an outstanding batch: wait only for it, then hide.
    CHECK(!p.next(10000,nullptr,none)); ack(p,b);
    CHECK(p.next(12000,nullptr,b)&&b.kind==Kind::Hide); ack(p,b);
    CHECK(p.next(15000,nullptr,b)&&b.kind==Kind::Release); ack(p,b);
    CHECK(p.released());
    // If cancelled while still hidden/painting, never show the frame.
    CHECK(p.ready(ids,offer,sizeof offer,120,72));
    CHECK(p.next(20000,&v,b)&&b.kind==Kind::Paint);
    CHECK(!p.next(20500,nullptr,none)); ack(p,b);
    CHECK(p.next(23000,nullptr,b)&&b.kind==Kind::Hide); ack(p,b);
    CHECK(p.next(26000,nullptr,b)&&b.kind==Kind::Release);
    // A refused release is NOT a successful cleanup.
    CHECK(p.acknowledge(b.token,b.calls[0].function,fieldId(b.calls[0]),false));
    CHECK(p.failed()&&!p.released()&&!p.ready(ids,offer,sizeof offer,120,72));
    puts("PASS rapid updates coalesce to latest, cancel during paint never shows, release refusal not success");
}
static void pipelineWiring() {
    LivePipeline pipeline; Batch b;
    CHECK(!pipeline.attach(0,ids,offer,sizeof offer,120,72));
    auto receive=[&](uint16_t id,const Bytes& body,uint64_t ms){
        pipeline.onNavMessage(id,body.data(),body.size(),ms);
    };
    receive(kNavStatus,status(1),1);
    receive(kNavState,state(Step(8,"RIGHT")),2);
    receive(kNavPosition,position(80,"80",kUnitMetres),3);
    CHECK(pipeline.attach(3,ids,offer,sizeof offer,120,72));
    CHECK(pipeline.tick(3,b)&&b.kind==Kind::Paint);
    for(const Command& c:b.calls) if(c.needsAck)
        CHECK(pipeline.acknowledge(b.token,c.function,fieldId(c),true));
    CHECK(pipeline.tick(3003,b)&&b.kind==Kind::Show);
    for(const Command& c:b.calls) if(c.needsAck)
        CHECK(pipeline.acknowledge(b.token,c.function,fieldId(c),true));
    pipeline.onSessionEnded();
    CHECK(pipeline.tick(6003,b)&&b.kind==Kind::Hide);
    for(const Command& c:b.calls) if(c.needsAck)
        CHECK(pipeline.acknowledge(b.token,c.function,fieldId(c),true));
    CHECK(pipeline.tick(9003,b)&&b.kind==Kind::Release);
    for(const Command& c:b.calls) if(c.needsAck)
        CHECK(pipeline.acknowledge(b.token,c.function,fieldId(c),true));
    CHECK(pipeline.released());
    puts("PASS channel-10 callback -> live pipeline -> batch planner -> session-end cleanup");
}
static void extensions() {
    Feed f; View v;
    send(f,kNavStatus,status(1),0);
    Step s(8,"\xed\x95\x9c\xea\xb8\x80");
    s.with(lane(2,0)).with(lane(1,0)).with(lane(3,1));
    send(f,kNavState,state(s),1);
    Bytes pos=position(61,"61",kUnitMetres),road;
    aa::pb::appendString(road,1,"CURRENT ROAD");
    aa::pb::appendMessage(pos,3,road);
    send(f,kNavPosition,pos,2);
    CHECK(f.current(2,v));
    CHECK(f.currentState()==road::State::Present && v.road.find("CURRENT ROAD")!=std::string::npos);
    CHECK(f.destinationState()==road::State::Present);
    CHECK(v.row.size()==3 && lanes::recommended(v.row)=="3");
    CHECK(f.current(8001,v) && v.road.find("DEMO WAY")!=std::string::npos);
    f.observe(10003,true,Motion::Park);
    CHECK(f.current(10003,v));
    f.observe(10004,true,Motion::Moving);
    CHECK(!f.current(10004,v));
    send(f,kNavState,state(Step(7,"NEXT")),10005);
    CHECK(!f.current(10005,v));
    send(f,kNavPosition,position(45,"45",kUnitMetres),10006);
    CHECK(f.current(10006,v) && v.row.empty());
    CHECK(f.currentState()==road::State::Absent);
    puts("PASS current-road and destination cycling, stationary hold, new-turn invalidation, missing lanes not inferred");
}
static void richTrip(){
    Feed f;f.rich(true);View v;
    send(f,kNavStatus,status(1),0);
    send(f,kNavState,state(Step(8,"NOW"),std::vector<Step>{Step(11,"NEXT")}),1);
    send(f,kNavPosition,position(1100,"1.1",kUnitKilometresTenths),2);
    CHECK(f.current(2,v)&&v.rich&&v.distance=="1.1"&&v.unit=="km");
    CHECK(v.tripData.nextDirection==kUTurnLeft&&v.nextDistance.empty());
    CHECK(v.tripData.eta=="00:17"&&v.tripData.remaining=="5.0km");
    CHECK(trip::eta("오후 3:07")=="15:07");CHECK(trip::eta("25:01").empty());
    const std::vector<HudShape> shapes=rich::shapes(kRight,"12m","15:07","4.3km",kUTurnLeft,"1.1km");
    CHECK(shapes.size()>0&&shapes.size()<=120);
    for(const HudShape& sh:shapes)for(const HudPoint& pt:sh.points)CHECK(pt.x>=0&&pt.x<120&&pt.y>=0&&pt.y<72);
    // Do not use stale next-turn data after a changed step; position data missing -> fields disappear.
    send(f,kNavState,state(Step(7,"ONLY")),3);CHECK(!f.current(3,v));
    Bytes p,d,step;aa::pb::appendUint(d,1,12);aa::pb::appendMessage(step,1,d);aa::pb::appendMessage(p,1,step);
    send(f,kNavPosition,p,4);CHECK(f.current(4,v)&&v.tripData.nextDirection<0&&v.tripData.eta.empty()&&v.tripData.remaining.empty());
    const std::string c="구간단속";CHECK(probe::hints(reinterpret_cast<const uint8_t*>(c.data()),c.size())==3);
    unsigned quota=80;std::string shape=probe::tree(p.data(),p.size(),0,quota);CHECK(shape.find("1/2")!=std::string::npos&&shape.find("12")==std::string::npos);
    // Preview and actual rich layout bounds; refresh won't hide the frame for distance-only changes.
    Planner planner;Batch batch;v.rich=true;v.direction=kRight;v.unit="m";v.distance="12";v.tripData.eta="15:07";v.tripData.remaining="4.3km";v.road="NOW";
    CHECK(planner.ready(ids,offer,sizeof offer,120,72));CHECK(planner.next(0,&v,batch)&&batch.kind==Kind::Paint);
    unsigned index=0;for(const Command& c:batch.calls)if(c.function==0x21d){CHECK(c.payload.size()>=6);CHECK(c.payload[2]==0&&c.payload[3]==0);++index;}
    CHECK(index>40);ack(planner,batch);
    v.distance="11";CHECK(planner.next(3000,&v,batch)&&batch.kind==Kind::Show);ack(planner,batch);
    CHECK(planner.next(6000,&v,batch)&&batch.kind==Kind::Text);ack(planner,batch);CHECK(planner.showing());
    puts("PASS rich 120x72 layout, ETA parsing, km formatting, actual next-step direction, no invented next-distance or stale metadata, camera keyword detection and in-place refresh");
}
static void koreanLabels(){
    // Expected common scenario: both Korean labels, all values, bounded shapes.
    auto layout=rich::layout(kRight,"95m","15:07","4.3km",-1,"");
    bool complete=false;
    const auto full=rich::buildShapes(kRight,"95m","15:07","4.3km",-1,"",true,&complete,layout.compact);
    CHECK(complete&&layout.eta&&layout.remaining&&!layout.nativeDistance&&full.size()<=120&&layout.picture.size()==full.size());
    Feed f;f.configure(true,true,true,5);f.rich(true);View v;
    auto st=status(1);f.message(kNavStatus,st.data(),st.size(),1);
    auto road=state(Step(2,"TEST ROAD"));f.message(kNavState,road.data(),road.size(),2);
    auto pos=position(80,"80",kUnitMetres);f.message(kNavPosition,pos.data(),pos.size(),3);
    CHECK(f.current(4,v)&&v.direction==textOnly&&v.road=="TEST ROAD");
    road.clear();aa::pb::appendMessage(road,1,Step(2,"").encode());f.message(kNavState,road.data(),road.size(),5);f.message(kNavPosition,pos.data(),pos.size(),6);
    CHECK(f.current(7,v)&&v.road.empty());
    puts("PASS Korean vector labels in common case; ROAD CHANGE only in diagnostic, not HUD");
}
static void richTripPersistence(){
    Planner p;Batch b;View v;v.rich=true;v.direction=kRight;v.distance="99999";v.unit="km";
    v.tripData.eta="08:58";v.tripData.remaining="99999km";v.road="ROAD";
    auto l=rich::layout(v.direction,v.distance+v.unit,v.tripData.eta,v.tripData.remaining,-1,"");
    CHECK(l.eta&&l.remaining&&l.picture.size()<=rich::maxPolygons);
    CHECK(p.ready(ids,offer,sizeof offer,120,72));CHECK(p.next(0,&v,b)&&b.kind==Kind::Paint);
    bool dist=false,unit=false;
    for(const Command& c:b.calls)if(c.function==0x210&&fieldId(c)==ids.distance)
        dist=l.nativeDistance?(c.payload.size()>4&&c.payload[3]=='9'):(c.payload.size()==4&&c.payload[3]==0);
    else if(c.function==0x210&&fieldId(c)==ids.unit)unit=l.nativeDistance?(c.payload.size()>4&&c.payload[3]=='k'):(c.payload.size()==4&&c.payload[3]==0);
    CHECK(dist&&unit);ack(p,b);CHECK(p.next(3000,&v,b)&&b.kind==Kind::Show);ack(p,b);
    v.distance="95";v.unit="m";v.tripData.remaining="4.3km";
    CHECK(p.next(6000,&v,b)&&b.kind==Kind::Text);
    dist=unit=false;for(const Command& c:b.calls)if(c.function==0x210&&fieldId(c)==ids.distance)
        dist=c.payload.size()==4&&c.payload[3]==0;
    else if(c.function==0x210&&fieldId(c)==ids.unit)unit=c.payload.size()==4&&c.payload[3]==0;
    CHECK(!l.nativeDistance||(dist&&unit));ack(p,b);
    v.road="ROAD B";CHECK(p.next(9000,&v,b)&&b.kind==Kind::Text&&b.calls.size()==1&&b.calls[0].function==0x210);
    ack(p,b);CHECK(p.showing());
    puts("PASS long-distance native fallback retains trip fields, restores picture distance, road-only change avoids repaint");
}
static void cameraAndAlternatingRoad(){
    Feed f;f.rich(true);View v;
    f.observe(0,true,Motion::Moving);
    send(f,kNavStatus,status(1),0);send(f,kNavState,state(Step(25,"FORK").cue("구간단속")),1);
    CHECK(!f.current(1,v));send(f,kNavPosition,position(1900,"1.9",kUnitKilometresTenths),2);
    CHECK(f.current(2,v)&&v.road=="구간단속"&&f.cameraInfo().find("kind=section source=8006.1.4.1")!=std::string::npos);
    CHECK(f.current(8002,v)&&v.road=="구간단속");
    send(f,kNavState,state(Step(2,"ROAD")),8003);
    CHECK(f.cameraInfo().empty()&&!f.current(8003,v));
    send(f,kNavPosition,position(1800,"1.8",kUnitKilometresTenths),8004);
    CHECK(f.current(8004,v)&&v.direction==textOnly&&v.road!="구간단속");
    send(f,kNavState,state(Step(25,"FORK")),8005);
    send(f,kNavPosition,position(1700,"1.7",kUnitKilometresTenths),8006);
    CHECK(f.current(8006,v)&&v.direction==kForkLeft&&v.distance=="1.7");
    CHECK(f.cameraInfo().empty());f.ended();CHECK(!f.current(8007,v)&&f.cameraInfo().empty());
    CHECK(road::alertKind("구간 단속")==2&&road::alertKind("신호과속")==1&&road::alertKind("동학사")==0);
    puts("PASS explicit section-camera text is prioritized, never retained after replacement/cancel; road-change/fork alternating route remains truthful");
}

static void layoutMargins(){
    // Keep the example fully populated after widening the blank gutters.
    const auto sample=rich::layout(kRight,"12m","15:07","4.3km",kUTurnLeft,"1.1km");
    CHECK(sample.hasNext&&!sample.nativeDistance&&sample.picture.size()<=rich::maxPolygons);
    unsigned left=0,etaLabel=0,etaValue=0,remainingLabel=0,remainingValue=0,nextArrow=0,nextDistance=0,rule=0;
    for(const auto& shape:sample.picture){
        int x1=120,x2=0,y1=72,y2=0;
        for(const auto& p:shape.points){x1=std::min(x1,int(p.x));x2=std::max(x2,int(p.x));y1=std::min(y1,int(p.y));y2=std::max(y2,int(p.y));}
        CHECK(x1>=5&&x2<=114&&y1>=3&&y2<=70);
        if(y1>=61){if(x2<=21)++nextArrow;else {CHECK(x1>=29);++nextDistance;}}
        else if(y1==57){CHECK(y2==58);++rule;}
        else if(x2<=59){CHECK(y2<=53);++left;}
        else{
            CHECK(x1>=68);
            if(y2<=13)++etaLabel;
            else if(y1>=16&&y2<=25)++etaValue;
            else if(y1>=31&&y2<=41)++remainingLabel;
            else {CHECK(y1>=44&&y2<=53);++remainingValue;}
        }
    }
    CHECK(left&&etaLabel&&etaValue&&remainingLabel&&remainingValue&&nextArrow&&nextDistance&&rule==1);
    // Actual font runs must never drop a glyph, and every glyph uses the
    // same selected em size without x/y stretching.
    for(int h:{9,10,15,20})for(char c:std::string("0123456789:.km")){
        std::vector<HudShape> v;
        CHECK(rich::fitNumber(v,std::string(1,c),0,0,30,h,26)&&!v.empty());
        for(const auto& sh:v){CHECK(convex(sh.points)&&sh.points.size()<=8);for(auto p:sh.points){CHECK(p.x>=0&&p.x<=30&&p.y>=0&&p.y<=h);}}
    }
    for(const auto& e:regularfont::glyphs){
        if(!e.compact)continue;
        const auto* g=rich::findGlyph(e.code,e.em);CHECK(g==&e);
        CHECK(g->advance>0&&g->count>0&&g->offset+g->length<=sizeof(regularfont::outline));
    }
    puts("PASS exact expanded gutters, full trip rows and next step, bounded regular font outlines");

}
static void richLayoutMatrix(){
    const char* distances[]={"1m","12m","999m","1.2km","99.9km","100km","9999km","100000km"};
    const char* etas[]={"","00:00","18:58","23:59"};
    const char* remains[]={"","1m","888m","1.8km","88.8km","999km","9999km","100000km"};
    unsigned cases=0,maxShapes=0;
    for(int dir=-1;dir<=18;++dir){
        if(dir>=0&&hudPicture(dir,120,72).empty())continue;
        for(auto d:distances)for(auto e:etas)for(auto r:remains)for(int next=-1;next<=8;++next){
            if(next>=0&&hudPicture(next,120,72).empty())continue;
            auto layout=rich::layout(dir,d,e,r,next,next>=0?"1.1km":"");
            auto& ss=layout.picture;
            CHECK(!ss.empty()&&ss.size()<=120);
            CHECK(layout.eta==(*e!=0)&&layout.remaining==(*r!=0));
            // Exact equality in count with a known full layout: no label/value drops.
            bool complete=false;
            auto full=rich::buildShapes(dir,layout.nativeDistance?"":d,e,r,layout.hasNext?next:-1,layout.hasNext?"1.1km":"",true,&complete,layout.compact);
            CHECK(complete&&ss.size()==full.size());
            for(const auto& sh:ss){
                CHECK(sh.points.size()>=3&&sh.points.size()<=8&&convex(sh.points));
                for(const auto& p:sh.points)CHECK(p.x>=0&&p.x<120&&p.y>=0&&p.y<72);
            }
            ++cases;maxShapes=std::max(maxShapes,static_cast<unsigned>(ss.size()));
        }
    }
    printf("PASS enlarged rich layout %u combinations, max %u polygons\n",cases,maxShapes);
}
static void testContinuity(){
    Feed f;f.rich(true);View v;send(f,kNavStatus,status(1),0);
    send(f,kNavState,state(Step(8,"FIRST")),1);send(f,kNavPosition,position(80,"80",kUnitMetres),2);
    send(f,kNavState,state(Step(7,"NEW")),200);
    CHECK(!f.current(201,v)&&f.briefPairWait(201));
    CHECK(!f.briefPairWait(450)&&!f.current(450,v));
    send(f,kNavPosition,position(43,"43",kUnitMetres),500);
    CHECK(f.current(501,v)&&v.direction==kLeft);
    f.observe(130000,true,Motion::WheelZero);
    CHECK(f.current(130001,v)&&f.running(130001));
    f.observe(130002,true,Motion::Moving);
    CHECK(!f.current(130003,v)&&f.running(130003));
    f.observe(130004,true,Motion::Reverse);
    CHECK(!f.current(130005,v));
    f.ended();CHECK(!f.current(130006,v)&&!f.running(130006));
    Planner p;Batch b;v=View();v.rich=true;v.direction=kRight;v.unit="m";v.distance="80";
    v.tripData.eta="15:07";v.tripData.remaining="4.3km";
    CHECK(p.ready(ids,offer,sizeof offer,120,72));CHECK(p.next(0,&v,b)&&b.kind==Kind::Paint);ack(p,b);
    CHECK(p.next(3000,&v,b)&&b.kind==Kind::Show);ack(p,b);
    CHECK(!p.next(10000,&v,b)&&p.showing());
    v.tripData.nextRoad="not rendered";CHECK(!p.next(11000,&v,b));
    CHECK(!p.next(20000,&v,b)&&p.showing());
    puts("PASS bounded split-message grace, 5-minute parked hold, moving/reverse/cancel safety, no unchanged-frame redraw");
}
int main() {
    testContinuity(); inputChecks(); delayedUpdates(); supersededAndTimeout(); rapidAndCancel(); pipelineWiring(); extensions(); richTrip(); koreanLabels(); richTripPersistence(); cameraAndAlternatingRoad(); layoutMargins();richLayoutMatrix();
    puts("All F56 live-plan host tests passed; no vehicle or network I/O.");
}
