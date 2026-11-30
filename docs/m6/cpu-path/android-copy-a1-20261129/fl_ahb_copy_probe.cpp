// Decision 16 (A1) diagnostic, Android only: what a 1080p RGBA frame copy
// costs into an AHardwareBuffer, against plain memory bandwidth. Not a test;
// prints one line per case: median and p95 ms over N copies, and GB/s.
//   fl_ahb_copy_probe [width height] [iterations]
// Cases: heap->heap memcpy; heap->AHB with the allocation's CPU read hint
// RARELY (FrameLink's fallback) and OFTEN (FrameLink's choice when
// supported), lock/unlock per copy as the producer does; the same copy split
// over 2 and 4 threads; and each case pinned to a big (A75) or little (A55)
// core. Row-wise copies match the bench's producer when stride != row bytes.
#include <android/hardware_buffer.h>
#include <android/performance_hint.h>
#include <linux/sched.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <sched.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cerrno>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

static double nowMs(){return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();}
static void pin(int cpu){if(cpu<0)return;cpu_set_t s;CPU_ZERO(&s);CPU_SET(cpu,&s);sched_setaffinity(0,sizeof s,&s);}
static void copyRows(uint8_t* dst,size_t dstStride,const uint8_t* src,size_t rowBytes,unsigned rows,unsigned threads,int firstCpu){
 if(threads<=1){for(unsigned y=0;y<rows;++y)memcpy(dst+y*dstStride,src+y*rowBytes,rowBytes);return;}
 std::vector<std::thread> t;
 for(unsigned i=0;i<threads;++i)t.emplace_back([=]{pin(firstCpu<0?-1:firstCpu+int(i));const unsigned a=rows*i/threads,b=rows*(i+1)/threads;
  for(unsigned y=a;y<b;++y)memcpy(dst+y*dstStride,src+y*rowBytes,rowBytes);});
 for(auto& x:t)x.join();
}
struct Stat{double p50,p95;};
static Stat stat(std::vector<double> v){std::sort(v.begin(),v.end());return {v[v.size()/2],v[size_t(v.size()*0.95)]};}
static void report(const char* name,const Stat& s,size_t bytes){printf("%-44s p50 %6.2f ms  p95 %6.2f ms  %5.2f GB/s\n",name,s.p50,s.p95,bytes/(s.p50*1e6));}
// Paced: one copy every 16.7 ms (a 60 fps producer), into an AHB with the
// cached read hint, as the qualification producer does; DVFS and scheduling
// then act as they do in a paced pipeline. cpu < 0: unpinned.
// mode 1: an APerformanceHint session (target 16.7 ms, actual copy time
// reported each frame); mode 2: sched_setattr uclamp_min (no root).
struct SchedAttr{uint32_t size,policy;uint64_t flags;int32_t nice;uint32_t prio;uint64_t runtime,deadline,period;uint32_t umin,umax;};
static int g_mode=0;
static void paced(unsigned w,unsigned h,int n,int cpu,const char* name){
 pin(cpu<0?-1:cpu);if(cpu<0){cpu_set_t s;CPU_ZERO(&s);for(int i=0;i<8;++i)CPU_SET(i,&s);sched_setaffinity(0,sizeof s,&s);}
 const size_t row=size_t(w)*4,bytes=row*h;std::vector<uint8_t> src(bytes);for(size_t i=0;i<bytes;++i)src[i]=uint8_t(i*7);
 AHardwareBuffer_Desc d{};d.width=w;d.height=h;d.layers=1;d.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
 d.usage=AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN|AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN|AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;
 AHardwareBuffer* b=nullptr;if(AHardwareBuffer_allocate(&d,&b)!=0){puts("allocate failed");return;}
 AHardwareBuffer_Desc got{};AHardwareBuffer_describe(b,&got);const size_t stride=size_t(got.stride)*4;
 APerformanceHintSession* hint=nullptr;
 if(g_mode==1){auto* m=APerformanceHint_getManager();int32_t tid=gettid();const int64_t target=getenv("TARGET_US")?atoll(getenv("TARGET_US"))*1000:16666666;hint=m?APerformanceHint_createSession(m,&tid,1,target):nullptr;printf("hint session %s, target %.1f ms\n",hint?"created":"unavailable",target/1e6);}
 if(g_mode==2){SchedAttr a{};a.size=sizeof a;a.policy=0;a.flags=0x20|0x40;a.umin=uint32_t(atoi(getenv("UMIN")?getenv("UMIN"):"512"));a.umax=1024;
  const long r=syscall(SYS_sched_setattr,0,&a,0);printf("uclamp_min %u: %s\n",a.umin,r==0?"set":strerror(errno));}
 std::vector<double> t;double next=nowMs();
 for(int i=0;i<n;++i){next+=1000.0/60;void* p=nullptr;
  // A fresh source each frame, as a producer writes new content: cold in cache.
  for(size_t k=0;k<bytes;k+=4096)src[k]=uint8_t(i);
  const double a=nowMs();AHardwareBuffer_lock(b,AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN|AHARDWAREBUFFER_USAGE_CPU_READ_RARELY,-1,nullptr,&p);
  copyRows(static_cast<uint8_t*>(p),stride,src.data(),row,h,1,-1);AHardwareBuffer_unlock(b,nullptr);t.push_back(nowMs()-a);
  if(hint)APerformanceHint_reportActualWorkDuration(hint,int64_t(t.back()*1e6));
  const double wait=next-nowMs();if(wait>0)std::this_thread::sleep_for(std::chrono::duration<double,std::milli>(wait));}
 report(name,stat(t),bytes);AHardwareBuffer_release(b);if(hint)APerformanceHint_closeSession(hint);
}
int main(int argc,char** argv){
 if(argc>1&&!strcmp(argv[1],"paced")){const int n=argc>2?atoi(argv[2]):300;
  paced(1920,1080,n,-1,"paced 60 fps unpinned lock+copy+unlock");
  paced(1920,1080,n,6,"paced 60 fps big lock+copy+unlock");
  paced(1920,1080,n,0,"paced 60 fps little lock+copy+unlock");
  g_mode=1;paced(1920,1080,n,-1,"paced unpinned + performance hint");
  g_mode=2;paced(1920,1080,n,-1,"paced unpinned + uclamp_min");return 0;}
 const unsigned w=argc>2?unsigned(atoi(argv[1])):1920,h=argc>2?unsigned(atoi(argv[2])):1080;
 const int n=argc>3?atoi(argv[3]):argc==2?atoi(argv[1]):120;
 const size_t row=size_t(w)*4,bytes=row*h;
 std::vector<uint8_t> src(bytes),heap(bytes);for(size_t i=0;i<bytes;++i)src[i]=uint8_t(i*31);
 printf("frame %ux%u RGBA, %zu bytes, %d copies per case\n",w,h,bytes,n);
 struct Core{const char* name;int cpu;};const Core cores[]={{"big",6},{"little",0}};
 for(const auto& core:cores){
  pin(core.cpu);
  for(unsigned threads:{1u,2u,4u}){
   const int first=threads==1?-1:(core.cpu==6?(threads==2?6:4):0); // 4 threads: cpus 4-7 or 0-3
   std::vector<double> t;
   for(int i=0;i<n;++i){const double a=nowMs();copyRows(heap.data(),row,src.data(),row,h,threads,first);t.push_back(nowMs()-a);}
   report((std::string("heap->heap ")+core.name+" x"+std::to_string(threads)).c_str(),stat(t),bytes);
  }
  for(uint64_t read:{uint64_t(AHARDWAREBUFFER_USAGE_CPU_READ_RARELY),uint64_t(AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN)}){
   AHardwareBuffer_Desc d{};d.width=w;d.height=h;d.layers=1;d.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
   d.usage=AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN|read|AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE;
   AHardwareBuffer* b=nullptr;if(AHardwareBuffer_allocate(&d,&b)!=0){printf("allocate failed (read %s)\n",read==AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN?"OFTEN":"RARELY");continue;}
   AHardwareBuffer_Desc got{};AHardwareBuffer_describe(b,&got);const size_t stride=size_t(got.stride)*4;
   const char* hint=read==AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN?"OFTEN":"RARELY";
   for(unsigned threads:{1u,2u,4u}){
    const int first=threads==1?-1:(core.cpu==6?(threads==2?6:4):0);
    std::vector<double> copy,lock,unlock;
    for(int i=0;i<n;++i){void* p=nullptr;const double a=nowMs();
     if(AHardwareBuffer_lock(b,AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN|AHARDWAREBUFFER_USAGE_CPU_READ_RARELY,-1,nullptr,&p)!=0){printf("lock failed\n");break;}
     const double l=nowMs();copyRows(static_cast<uint8_t*>(p),stride,src.data(),row,h,threads,first);const double c=nowMs();
     AHardwareBuffer_unlock(b,nullptr);const double u=nowMs();lock.push_back(l-a);copy.push_back(c-l);unlock.push_back(u-c);}
    if(copy.empty())continue;
    char name[96];snprintf(name,sizeof name,"heap->AHB read=%s %s x%u copy",hint,core.name,threads);report(name,stat(copy),bytes);
    const Stat L=stat(lock),U=stat(unlock);printf("%-44s lock p50 %.3f ms, unlock p50 %.3f ms (stride %u px)\n","",L.p50,U.p50,got.stride);
   }
   AHardwareBuffer_release(b);
  }
 }
}
