// flSetProducerCredit (decision 16, A3): the producer bounded by the consumer's
// unread queue. Bounds, the wait and its timeout, a held frame not counted as
// unread, a burst into a larger pool delivered without a replacement, enabling
// after attach, disabling, a reallocation, and the feature negotiation rule.
#include "framelink.h"
#include "fl_metadata.hpp"
#include "fl_credit.hpp"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
static int64_t nextPts=0;
static flResult submitOne(flChannel* producer,uint32_t timeoutMs){
 flBuffer b{};const flResult r=flAcquireBuffer(producer,&b,timeoutMs);if(r!=FL_OK)return r;
 return flSubmit(producer,&b,++nextPts);
}
// Wait until the consumer's receive thread has queued what was sent.
static void settle(){std::this_thread::sleep_for(std::chrono::milliseconds(100));}
static flFrame take(flChannel* consumer){flFrame f{};CHECK(flAcquireFrame(consumer,&f,1000)==FL_OK);return f;}
static void takeRelease(flChannel* consumer,int64_t pts){flFrame f=take(consumer);
 if(f.ptsNs!=pts)fprintf(stderr,"got pts %lld, want %lld\n",(long long)f.ptsNs,(long long)pts);
 CHECK(f.ptsNs==pts);CHECK(flRelease(consumer,&f)==FL_OK);}
static flChannel* attach(const std::string& name){flChannel* p=nullptr;
 for(int i=0;i<100&&!p;++i){flOpenProducer(name.c_str(),&p);if(!p)std::this_thread::sleep_for(std::chrono::milliseconds(10));}
 CHECK(p);return p;}
int main(){
 // Negotiation: a consumer that requires credit refuses a producer without it.
 CHECK(fl::localFeatures(0)&fl::ProducerCreditFeature);
 CHECK(fl::compatibleFeatures(fl::localFeatures(0,true),fl::localFeatures(0)));
 CHECK(!fl::compatibleFeatures(fl::localFeatures(0,true),fl::FrameMetadataFeature));
 CHECK(fl::compatibleFeatures(fl::localFeatures(0),fl::FrameMetadataFeature));
 {fl::ProducerCredit c;c.on=true;c.depth=2;CHECK(c.permits(0)&&c.permits(1)&&!c.permits(2));
  c.apply({1,2,0});CHECK(c.permits(2)&&!c.permits(3));c.apply({1,0,0});CHECK(!c.on&&c.permits(9));}

 const std::string name="credit-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
 flChannel *consumer=nullptr;
 CHECK(flCreateChannelEx(name.c_str(),64,64,FL_FORMAT_BGRA8,4,FL_MAP_CPU,&consumer)==FL_OK);
 CHECK(flSetProducerCredit(nullptr,1)==FL_INVALID);
 CHECK(flSetProducerCredit(consumer,2)==FL_INVALID);
 CHECK(flSetProducerCredit(consumer,1)==FL_OK);
 CHECK(flSetProducerCredit(consumer,1)==FL_OK); // idempotent
 CHECK(flSetReceiveQueue(consumer,2)==FL_OK);
 flChannel* producer=attach(name);
 CHECK(flSetProducerCredit(producer,1)==FL_INVALID);
 settle();

 // Reservations are not unread frames: a relay that pins every slot of its
 // pool can still reserve them all.
 {flBuffer pinned[4]{};for(auto&b:pinned)CHECK(flAcquireBuffer(producer,&b,0)==FL_OK);
  for(auto&b:pinned)CHECK(flCancelBuffer(producer,&b)==FL_OK);}
 // Depth 2: two frames may be unread, the third waits and times out.
 CHECK(submitOne(producer,200)==FL_OK);CHECK(submitOne(producer,200)==FL_OK);
 auto t0=std::chrono::steady_clock::now();
 CHECK(submitOne(producer,100)==FL_TIMEOUT);
 CHECK(std::chrono::steady_clock::now()-t0>=std::chrono::milliseconds(95));
 settle();
 // Taking one frees one credit, and order is preserved with no gap.
 {flFrame f=take(consumer);CHECK(f.ptsNs==1&&f.sequence==1);
  // The held frame is taken, not unread: the producer gets one more.
  CHECK(submitOne(producer,500)==FL_OK);CHECK(submitOne(producer,100)==FL_TIMEOUT);
  CHECK(flRelease(consumer,&f)==FL_OK);}
 settle();
 {flFrame f=take(consumer);CHECK(f.ptsNs==2&&f.sequence==2);CHECK(flRelease(consumer,&f)==FL_OK);}
 {flFrame f=take(consumer);CHECK(f.ptsNs==3&&f.sequence==3);CHECK(flRelease(consumer,&f)==FL_OK);}

 // Burst: the producer pushes as fast as it can into a pool of 4 with an
 // unread queue of 2; a slower reader still gets every frame, in order.
 {const int n=120;std::atomic<int> sent{0};std::atomic<bool> fail{false};
  std::thread burst([&]{for(int i=0;i<n;++i){if(submitOne(producer,2000)!=FL_OK){fail=true;return;}++sent;}});
  uint64_t lastSeq=3;int64_t lastPts=3;
  for(int i=0;i<n;++i){flFrame f{};CHECK(flAcquireFrame(consumer,&f,3000)==FL_OK);
   if(f.sequence!=lastSeq+1||f.ptsNs!=lastPts+1)fprintf(stderr,"gap: seq %llu after %llu\n",(unsigned long long)f.sequence,(unsigned long long)lastSeq);
   CHECK(f.sequence==lastSeq+1&&f.ptsNs==lastPts+1);lastSeq=f.sequence;lastPts=f.ptsNs;
   if(i%3==0)std::this_thread::sleep_for(std::chrono::milliseconds(3));
   CHECK(flRelease(consumer,&f)==FL_OK);}
  burst.join();CHECK(!fail&&sent==n);}

 // Disabled: latest-wins again, the producer never waits on the queue.
 CHECK(flSetProducerCredit(consumer,0)==FL_OK);settle();
 for(int i=0;i<3;++i)CHECK(submitOne(producer,500)==FL_OK);
 settle();
 {flFrame f=take(consumer);CHECK(f.ptsNs==nextPts-1);CHECK(flRelease(consumer,&f)==FL_OK);} // oldest replaced
 {flFrame f=take(consumer);CHECK(f.ptsNs==nextPts);CHECK(flRelease(consumer,&f)==FL_OK);}

 // Enabled after attach: the bound applies at once.
 CHECK(flSetProducerCredit(consumer,1)==FL_OK);settle();
 CHECK(submitOne(producer,200)==FL_OK);CHECK(submitOne(producer,200)==FL_OK);CHECK(submitOne(producer,100)==FL_TIMEOUT);
 settle();takeRelease(consumer,nextPts-1);takeRelease(consumer,nextPts);

 // Reallocation: both sides restart the timeline; the bound still holds.
 CHECK(flRequestGeometry(producer,96,96,FL_FORMAT_BGRA8)==FL_OK);
 flChannelInfo info{};CHECK(flQuery(producer,&info)==FL_OK&&info.width==96);
 settle();
 CHECK(submitOne(producer,500)==FL_OK);CHECK(submitOne(producer,500)==FL_OK);CHECK(submitOne(producer,100)==FL_TIMEOUT);
 settle();takeRelease(consumer,nextPts-1);CHECK(submitOne(producer,500)==FL_OK);
 settle();takeRelease(consumer,nextPts-1);takeRelease(consumer,nextPts);

 // Shrinking the queue discards unread frames and they count as taken.
 CHECK(flSetReceiveQueue(consumer,2)==FL_OK);
 CHECK(submitOne(producer,500)==FL_OK);CHECK(submitOne(producer,500)==FL_OK);settle();
 CHECK(flSetReceiveQueue(consumer,1)==FL_OK);settle();
 // The older frame was discarded (taken); the newer is unread and fills depth 1.
 CHECK(submitOne(producer,100)==FL_TIMEOUT);
 takeRelease(consumer,nextPts);settle();
 CHECK(submitOne(producer,500)==FL_OK);settle();takeRelease(consumer,nextPts);

 flClose(producer);flClose(consumer);
 puts("producer credit: bounds, pinned reservations, wait and timeout, held frame, burst without replacement, disable, enable after attach, reallocation, shrink, negotiation");
}
