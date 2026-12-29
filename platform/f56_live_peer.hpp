// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Experimental MINI F56-only transport, PolyForm Noncommercial 1.0.0.
#ifndef F56_LIVE_PEER_HPP
#define F56_LIVE_PEER_HPP
#include "f56_live_plan.hpp"
#include "f56_protocol_probe.hpp"
#include "vmost_client.hpp"
#include <pthread.h>
namespace evo { namespace kombi { namespace f56 {
class Peer : public VmostPeer {
public:
    Peer();
    ~Peer();
    static bool optIn();
    void nav(uint16_t id,const uint8_t* p,size_t n);
    void ended();
#ifdef F56_HOST_TEST
    void testRichMode(){mode_=Rich;feed_.rich(true);}
#endif
    void observe(bool connected,Motion motion);
    bool wants(const VmostMsgView& m)const override;
    void onMessage(const VmostMsgView& m)override;
    int dueInMs(uint32_t)const override{return 50;}
    void tick(uint32_t now,VmostPort& port)override;
    void finish(VmostPort& port)override;
    void connectionLost()override;
private:
    enum Phase {Idle,Registry,Identify,RegistryConfirm,Offer,Open,Create,Attach,Draw,CleanWait,Release,Done};
    Phase phase_=Idle;
    pthread_mutex_t mutex_;
    Feed feed_;
    Planner planner_;
    uint32_t at_=0;
    uint16_t ids_[6]={};
    bool created_[6]={},added_[6]={},released_[6]={},releaseIssued_[6]={};
    bool shadows_[3]={},registered_=false,packet_=false,registry_=false,conflict_=false;
    bool identified_=false,offered_=false,offerBad_=false,offerPending_=false,opened_=false,sizeOk_=false,fault_=false,ending_=false; // ending_: one bounded recovery attempt used
    bool anyCreate_=false,cleanFault_=false;
    bool resumeAllowed_=false,cooling_=false,haveUsable_=false;
    uint32_t lastUsable_=0;
    uint8_t offer_[6]={};
    uint64_t token_=0,previewAt_=0;
    enum Mode { Basic,Road,Lanes,Preview,Palette,Rich,RichPreview,Protocol,Off };
    probe::Probe protocol_;
    Mode mode_=Off;
    unsigned accent_=5;
    bool observedConnected_=false,previewAborted_=false;
    Motion motion_=Motion::Unknown;
    std::string lastReason_;
    Kind lastBatch_=Kind::Hide;
    bool batchKnown_=false;
    Batch pendingWire_;
    size_t wireAt_=0,wirePackets_=0;
    uint32_t wireDue_=0,wireStarted_=0;
    void sendRichChunk(VmostPort& p,uint32_t now);
    void clearWire(){pendingWire_=Batch();wireAt_=wirePackets_=0;}
    static Mode readMode(unsigned& colour);
    bool previewMode()const{return mode_==Preview||mode_==Palette||mode_==RichPreview;}
    void clearPreviewFlag();

    static uint64_t clockMs();
    bool desired(View& v);
    bool running();
    bool briefPairWait();
    bool connectedForGrace();
    void resetTransport(uint32_t now);
    bool releaseOwned(VmostPort& p);
    bool send(VmostPort& p,uint16_t addr,uint8_t fb,uint8_t inst,uint16_t f,uint8_t op,uint32_t ch,const std::vector<uint8_t>& data);
    bool hud(VmostPort& p,uint16_t f,uint8_t op,const std::vector<uint8_t>& data);
    bool flush(VmostPort& p);
    bool packet(VmostPort& p,bool open);
    void state(Phase s,uint32_t now){phase_=s;at_=now;}
    void cleanup(VmostPort& p,uint32_t now);
    void beginCleanup(uint32_t now,bool retry=false);
    int object(uint16_t id)const;
    bool all(const bool* v,int first)const;
};
}}}
#endif
