// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Experimental host-only F56 guidance pipeline for EntryNav2 Android Auto 1.2.0-rc.7 (reconstructed).
// No networking, disk access or vehicle connection. Use on a single worker thread.
#ifndef F56_LIVE_PLAN_HPP
#define F56_LIVE_PLAN_HPP
#include "kombi_phone.hpp"
#include "kombi_most.hpp"
#include "f56_lanes.hpp"
#include "f56_road.hpp"
#include "f56_trip.hpp"
#include <stdint.h>
#include <vector>
#include <string>

namespace evo { namespace kombi { namespace f56 {

const int textOnly=-1;
enum class Motion { Unknown, Park, WheelZero, Brake, Moving, Reverse };
const char* motionLabel(Motion m);
struct View {
    int direction = 0;
    std::string distance, unit, road;
    lanes::Row row;
    unsigned accent=5;
    int palette=-1;
    bool rich=false;
    trip::Trip tripData;
    std::string nextDistance; // preview only: standard 8007 field 1 is singular
    // RC6: rich geometry includes numeric trip values. Road/camera text is native.
    bool sameGeometry(const View& b)const{return direction==b.direction&&row==b.row&&accent==b.accent&&palette==b.palette&&rich==b.rich&&(!rich||tripData.nextDirection==b.tripData.nextDirection);}
    bool samePicture(const View& b)const{return sameGeometry(b)&&(!rich||(tripData.eta==b.tripData.eta&&tripData.remaining==b.tripData.remaining&&nextDistance==b.nextDistance&&distance==b.distance&&unit==b.unit));}
    bool operator==(const View& b)const{return samePicture(b)&&distance==b.distance&&unit==b.unit&&road==b.road;}
    bool operator!=(const View& b) const { return !(*this == b); }
};

// Raw channel-10 message bodies, not parsed application logs. Never pair a new
// turn with the previous turn's distance. A changed turn requires a new position.
class Feed {
public:
    explicit Feed(uint64_t freshMs = 10000) : freshMs_(freshMs) {}
    void message(uint16_t id, const uint8_t* data, size_t len, uint64_t ms);
    void ended();
    void configure(bool withRoad,bool withStep,bool withLanes,unsigned accent){withRoad_=withRoad;withStep_=withStep;withLanes_=withLanes;accent_=accent;}
    void rich(bool enable){rich_=enable;}
    std::string tripInfo()const;
    void observe(uint64_t ms,bool connected,Motion motion){observed_=true;observedAt_=ms;connected_=connected;motion_=motion;}
    const char* reason(uint64_t ms) const;
    std::string diagnostic(uint64_t ms) const;
    std::string laneInfo() const;
    std::string cameraInfo() const;
    road::State stepState()const{return stepState_;}
    road::State currentState()const{return roadState_;}
    road::State destinationState()const{return destinationState_;}
    Motion motion()const{return motion_;}
    bool active()const{return active_;}
    bool current(uint64_t ms, View& view) const;
    bool running(uint64_t ms) const;
    bool briefPairWait(uint64_t ms) const;
private:
    void clearPair();
    NavInbox inbox_;
    std::vector<uint8_t> activeStatus_, lastState_;
    bool active_ = false, havePosition_ = false;
    uint16_t stateId_ = 0;
    uint64_t positionAt_ = 0, lastAt_ = 0;
    uint64_t freshMs_;
    bool withRoad_=true,withStep_=true,withLanes_=true,observed_=false,connected_=false;
    unsigned accent_=5;
    Motion motion_=Motion::Unknown;
    uint64_t observedAt_=0, routeAt_=0;
    lanes::Row row_;
    lanes::State lanesState_=lanes::State::Absent;
    bool rich_=false;
    trip::Trip trip_;
    std::string currentRoad_,stepRoad_,destination_;
    road::State roadState_=road::State::Waiting,stepState_=road::State::Absent,destinationState_=road::State::Absent;
    bool hold(uint64_t ms) const;
    const char* evaluate(uint64_t ms,View& v,int& type,int& metres) const;
};

// Objects are session-local and supplied by a separately verified initialization.
struct Objects {
    uint16_t frame, distance, unit, road, icon;
};
struct Command {
    uint16_t function;
    uint8_t operation;
    std::vector<uint8_t> payload;
    bool needsAck;
};
enum class Kind { Hide, Paint, Show, Text, Release };
struct Batch {
    Kind kind = Kind::Hide;
    uint64_t token = 0;
    std::vector<Command> calls;
};

// An in-memory batch planner for a single 120x72 picture. The real transport
// must serialize requests, correlate ACKs, and implement initialization/cleanup
// (registry, 52/00, packetizer) as in the proven v1.0.11. This is NOT that transport.
class Planner {
public:
    explicit Planner(uint64_t ackMs = 12000) : ackMs_(ackMs) {}
    bool ready(const Objects& ids, const uint8_t* offer, size_t len, unsigned w, unsigned h);
    // False desired means clear and release these session objects.
    bool next(uint64_t ms, const View* desired, Batch& out, bool pause=false);
    // token is assigned by the transport; it is NOT a wire-level MOST transaction ID.
    bool acknowledge(uint64_t token, uint16_t function, uint16_t field, bool success);
    bool released() const { return released_; }
    bool failed() const { return failed_; }
    bool showing() const { return shown_; }
    bool awaiting() const { return waiting_; }
private:
    void start(Kind kind, uint64_t ms, Batch& out);
    void finishBatch();
    void failBatch();
    void picture(const View& view, Batch& out) const;
    void texts(const View& v, const View* old, Batch& out) const;
    Objects ids_ = {0,0,0,0,0};
    bool attached_ = false, released_ = true, failed_ = false, closing_ = false;
    bool shown_ = false, painted_ = false, waiting_ = false, hideTried_ = false;
    uint64_t seq_ = 0, started_ = 0, ackMs_, lastRichPaint_=0;
    Kind pending_ = Kind::Hide;
    View displayed_, staged_, pendingView_;
    struct Key { uint16_t function, field; bool done; };
    std::vector<Key> expected_;
};

// Single-worker integration boundary: enqueue channel 10 bodies from the AA
// callback; call these methods on the worker only. No thread or transport here.
class LivePipeline {
public:
    void onNavMessage(uint16_t id, const uint8_t* data, size_t size, uint64_t ms) {
        feed_.message(id,data,size,ms);
    }
    void onSessionEnded() { feed_.ended(); }
    bool desired(uint64_t ms, View& out) const { return feed_.current(ms,out); }
    bool attach(uint64_t ms,const Objects& ids,const uint8_t* offer,size_t n,unsigned w,unsigned h) {
        View v;
        return feed_.current(ms,v)&&planner_.ready(ids,offer,n,w,h);
    }
    bool tick(uint64_t ms,Batch& out) {
        View v;
        return planner_.next(ms,feed_.current(ms,v)?&v:nullptr,out);
    }
    bool acknowledge(uint64_t token,uint16_t function,uint16_t field,bool success) {
        return planner_.acknowledge(token,function,field,success);
    }
    bool released() const { return planner_.released(); }
    bool failed() const { return planner_.failed(); }
private:
    Feed feed_;
    Planner planner_;
};

}}}
#endif
