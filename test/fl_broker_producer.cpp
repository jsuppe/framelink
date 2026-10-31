#include "av_playback.h"
#include <thread>
#include <cstdio>
#include <array>
#include <utility>
#include <cstring>
// Real protocol on delegated Unix streams; native video remains the regular
// local ring. Separate Android UIDs require the distinct video ownership bridge.
int main(int argc,char** argv) {
 if(argc!=2)return 2;
 av::ProducerOptions invalid;std::string error;
 if(av::runBrokerProducer(invalid,error)||error!="incomplete producer provider")return 3;
 for(bool wrongKey:{false,true}) {
  int control[2],audio[2];
  if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,control)||socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,audio))return 4;
  av::Endpoint root{};root.token.fill(0x42);
  auto provider=[&](int side) {
   av::SessionProvider p;
   p.resolve=[&,side](av::Endpoint& ep,unsigned,std::string& e){ep=root;if(wrongKey&&side==1)ep.token[0]^=1;e.clear();return true;};
   p.connect=[&,side](const av::Endpoint&,char role,unsigned timeout,std::string& e){return av::adoptConnectedStreamFd(std::exchange((role=='C'?control:audio)[side],-1),timeout,e);};
   return p;
  };
  auto server=provider(0),client=provider(1);
  av::ProducerOptions tx;tx.plugin=argv[1];tx.frames=20;tx.timeoutMs=3000;tx.sessionProvider=&server;
  av::PlaybackOptions rx;rx.plugin=argv[1];rx.audioSink="fakesink";rx.timeoutMs=3000;rx.recoveryAttempts=0;rx.sessionProvider=&client;
  std::atomic<bool> stop{false};bool produced=false,received=false;std::string pe,ce;
  unsigned sessions=0,clocks=0,ends=0;
  av::PlaybackCallbacks cb;cb.onSession=[&](auto&,auto&,auto&){++sessions;};cb.onClock=[&](auto&){++clocks;};cb.onEnd=[&]{++ends;};
  std::thread producer([&]{produced=av::runBrokerProducer(tx,pe);});
  received=av::runPlayback(rx,cb,stop,ce);producer.join();
  for(int fd:{control[0],control[1],audio[0],audio[1]})if(fd>=0)close(fd);
  printf("wrong_key=%d producer=%d consumer=%d sessions=%u clocks=%u ends=%u producer_error=%s consumer_error=%s\n",wrongKey,produced,received,sessions,clocks,ends,pe.c_str(),ce.c_str());
  if(wrongKey ? (produced||received||sessions) : (!produced||!received||sessions!=1||clocks!=1||ends!=1))return 5;
 }
 return 0;
}
