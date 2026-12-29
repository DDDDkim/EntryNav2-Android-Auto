// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "f56_live_peer.hpp"
#include "kombi_test_util.hpp"
#include <cstdio>
using namespace evo;using namespace evo::kombi;using namespace evo::kombi::f56;using namespace kombitest;
struct Fake : VmostPort{
 Peer& peer; unsigned reg=0,dereg=0,create=0,attach=0,release=0,open=0,close=0,flushed=0,draw=0,shadows=0,unshadows=0;
 unsigned queued=0,maxQueued=0,limit=0;
 bool brush=false; unsigned payloadBytes=0;
 bool conflict=false,wrongSize=false; bool badOffer=false,dropRelease=false,failDrawOnce=false;
 explicit Fake(Peer& p):peer(p){}
 void msg(uint16_t a,uint8_t b,uint8_t i,uint16_t f,uint32_t o,const Bytes& d){VmostMsgView m={a,b,i,f,o,static_cast<uint16_t>(d.size()),d.data()};if(peer.wants(m))peer.onMessage(m);}
 int shadow(uint8_t,uint8_t,bool on)override{if(on)++shadows;else ++unshadows;return 0;}
 int f56Register(bool on)override{if(on)++reg;else ++dereg;return 0;}
 int f56Flush()override{++flushed;queued=0;brush=false;payloadBytes=0;return 0;}
 void pump(int)override{}
 int send(VmostMsgOut& m)override{
  Bytes d;if(m.len)d.assign(m.data,m.data+m.len);
  if(m.fblock==2){msg(0x100,2,0,0xa01,0xc,conflict?Bytes{1,1,0x52,0}:Bytes{1,1,0x82,0});}
  if(m.fblock==0xf1){if(m.fkt==0){++open;msg(0x100,0xf1,6,0,0xc,{});}else ++close;}
  if(m.fblock==0x82){
    CHECK(m.addr==0x101);
    if(m.fkt==0){msg(0x101,0x82,0,0,0xc,{0,1});return 0;}
    CHECK(d.size()>=2&&m.channel==2);
    if(m.fkt==0x200){++create;msg(0x101,0x82,0,m.fkt,0xd,{d[0],d[1],0,static_cast<uint8_t>(0x40+d[1])});}
    else{CHECK(d[0]==0&&d[1]>=0x41&&d[1]<=0x45);
    if(m.fkt==0x22b){++attach;msg(0x101,0x82,0,m.fkt,0xd,{d[0],d[1],d[2],d[3]});}
    else if(m.fkt==0xc04)msg(0x101,0x82,0,m.fkt,0xd,{d[0],d[1],0,static_cast<uint8_t>(wrongSize?119:120),0,72});
    else if(m.fkt==0x203){++release;if(!dropRelease)msg(0x101,0x82,0,m.fkt,0xd,{d[0],d[1]});}
    else {if(m.fkt==0x218)brush=true;if(limit&&m.fkt==0x21d){CHECK(brush&&d[2]==0&&d[3]==0);}if(limit){payloadBytes+=d.size()+8;CHECK(payloadBytes<=176);}if(failDrawOnce&&m.fkt==0x21d){failDrawOnce=false;return -1;}++queued;maxQueued=std::max(maxQueued,queued);if(limit&&queued>limit)return -1;++draw;if(m.op==6)msg(0x101,0x82,0,m.fkt,0xd,{d[0],d[1]});}
    }
  }
  return 0;
 }
};
void nav(Peer& p,uint16_t id,const Bytes& x){p.nav(id,x.data(),x.size());}
void route(Peer& p){nav(p,kNavStatus,status(1));nav(p,kNavState,state(Step(8,"TEST")));nav(p,kNavPosition,position(80,"80",kUnitMetres));}
void initialize(Peer& p,Fake& f){route(p);p.tick(0,f);p.tick(2501,f);p.tick(2502,f);p.tick(5003,f);CHECK(f.reg==1);f.msg(0x101,0x52,0,0xcff,2,{1,0,0x5e,0,0xb8,3});p.tick(5004,f);p.tick(5005,f);p.tick(5006,f);p.tick(5007,f);}
int main(){
 {Peer p;Fake f(p);initialize(p,f);CHECK(f.create==5&&f.attach==4);
  p.tick(5008,f);p.tick(5009,f);p.tick(5010,f);CHECK(f.draw>0);
  nav(p,kNavState,state(Step(7,"LEFT")));p.tick(5011,f);CHECK(f.release==0);nav(p,kNavPosition,position(43,"43",kUnitMetres));p.tick(5012,f);p.tick(5013,f);p.tick(5014,f);
  p.ended();p.tick(5015,f);p.tick(5016,f);p.tick(5017,f);p.tick(5018,f);CHECK(f.release==5&&f.dereg==1&&f.close==1&&f.shadows==f.unshadows);puts("PASS complete F56 handshake, pause / turn update, stop and release");}
 {Peer p;Fake f(p);p.observe(true,Motion::Moving);initialize(p,f);
  p.tick(5008,f);p.tick(5009,f);CHECK(f.draw>0);
  nav(p,kNavStatus,status(3));p.tick(5010,f);p.tick(5011,f);CHECK(f.release==0);
  unsigned draws=f.draw;route(p);p.tick(5012,f);p.tick(5013,f);p.tick(5014,f);CHECK(f.draw>draws&&f.reg==1&&f.release==0);
  // Route is cancelled for >30 s, but the phone remains connected.
  nav(p,kNavStatus,status(0));p.tick(5015,f);p.tick(5016,f);CHECK(f.release==0);
  p.tick(36000,f);p.tick(36001,f);p.tick(36002,f);CHECK(f.release==5&&f.dereg==1&&f.close==1);
  // A later valid route uses entirely new registry/objects; wait for quiet period.
  route(p);p.tick(36100,f);CHECK(f.reg==1);p.tick(38000,f);p.tick(40501,f);p.tick(40502,f);p.tick(43003,f);CHECK(f.reg==2);
  f.msg(0x101,0x52,0,0xcff,2,{1,0,0x5e,0,0xb8,3});p.tick(43004,f);p.tick(43005,f);p.tick(43006,f);p.tick(43007,f);p.tick(43008,f);p.tick(43009,f);CHECK(f.create==10&&f.attach==8&&f.draw>draws);
  p.ended();p.tick(43010,f);p.tick(43011,f);p.tick(43012,f);p.tick(43013,f);CHECK(f.release==10&&f.dereg==2&&f.close==2);
  puts("PASS short navigation interruption retains session; confirmed normal release rearms on later fresh route");}
 {Peer p;Fake f(p);initialize(p,f);p.tick(5008,f);p.tick(5009,f);
  f.dropRelease=true;p.ended();p.tick(5010,f);p.tick(5011,f);p.tick(5012,f);p.tick(20000,f);
  CHECK(f.release==5&&f.dereg==1);p.observe(true,Motion::Moving);route(p);p.tick(23000,f);p.tick(26000,f);CHECK(f.reg==1&&f.create==5);
  puts("PASS unconfirmed release is terminal, even with new route");}
 {Peer p;Fake f(p);p.testRichMode();f.limit=8;initialize(p,f);
  unsigned prior=f.flushed;p.tick(5008,f);unsigned first=f.flushed;
  p.tick(5030,f);CHECK(first==prior+1&&f.flushed==first);
  for(uint32_t time=5133;time<11000;time+=125)p.tick(time,f);
  CHECK(f.draw>50&&f.maxQueued<=8&&f.flushed>=prior+10&&f.create==5&&f.release==0);
  puts("PASS rich picture packetizer queue capped at 8 calls with 125 ms spacing; final visibility ACK retained");}
 {Peer p;Fake f(p);p.testRichMode();p.observe(true,Motion::Moving);initialize(p,f);
  f.failDrawOnce=true;p.tick(5008,f);p.tick(5134,f);p.tick(5135,f);p.tick(5136,f);
  CHECK(f.release==5&&f.dereg==1);
  p.tick(6700,f);p.tick(9201,f);p.tick(9202,f);p.tick(11703,f);CHECK(f.reg==2);
  f.msg(0x101,0x52,0,0xcff,2,{1,0,0x5e,0,0xb8,3});
  p.tick(11704,f);p.tick(11705,f);p.tick(11706,f);p.tick(11707,f);
  CHECK(f.create==10);
  f.failDrawOnce=true;p.tick(11708,f);p.tick(11834,f);p.tick(11835,f);p.tick(11836,f);
  CHECK(f.release==10&&f.dereg==2);
  p.tick(15000,f);p.tick(18000,f);CHECK(f.reg==2);
  puts("PASS one bounded retry after confirmed release, repeated transport failure stops");}
 {Peer p;Fake f(p);f.conflict=true;route(p);p.tick(0,f);p.tick(2501,f);p.tick(2502,f);p.tick(2503,f);CHECK(!f.reg&&!f.create&&!f.draw);puts("PASS existing navigation blocks registration");}
 {Peer p;Fake f(p);f.wrongSize=true;initialize(p,f);p.tick(5008,f);p.tick(5009,f);p.tick(5010,f);CHECK(!f.draw||f.draw==1);CHECK(f.release==5&&f.dereg==1);puts("PASS wrong picture size prevents drawing and releases");}
}
