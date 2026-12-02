// Decision 7 (Jon, 2026-11-26, B): which common GStreamer video sinks hold the
// last frame they received? A frame held downstream keeps its FrameLink slot.
//
// appsrc pushes fresh (unpooled) BGRA buffers at 60 fps into the sink under
// test (sync=true). A probe on the sink's sink pad records each buffer's
// arrival; a weak reference records when it is freed. Reported per sink and
// enable-last-sample setting:
//  - hold: arrival to free, median and max, over every frame but the last;
//  - freed after the next frame arrived: how many of the frames that had a
//    successor were released only once the successor reached the sink;
//  - last frame after 500 ms idle: still held or not (no EOS sent);
//  - last frame freed by: EOS, or only at the NULL state change.
// An appsink gets a callback that pulls and drops each sample at once.
// Diagnostic tool, not a CTest test. Usage:
//   fl_sink_hold [sink-description] [--frames N] [--last-sample on|off]
#include <gst/gst.h>
#include <gst/app/gstappsrc.h>
#include <gst/app/gstappsink.h>
#include <gst/base/gstbasesink.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#ifdef __ANDROID__
#include <media/NdkImageReader.h>
#include <gst/video/videooverlay.h>
extern "C" {
GST_PLUGIN_STATIC_DECLARE(app);GST_PLUGIN_STATIC_DECLARE(coreelements);
#ifdef FL_SINK_HOLD_GL
GST_PLUGIN_STATIC_DECLARE(opengl);GST_PLUGIN_STATIC_DECLARE(autodetect);
#endif
}
#endif

namespace {
struct Frame { gint64 arrive=-1, freed=-1; };
std::mutex mu;
std::vector<Frame> frames;
std::atomic<int> last{-1};

gint64 now() { return g_get_monotonic_time(); }
void freedNotify(gpointer data, GstMiniObject*) {
  const auto i=GPOINTER_TO_INT(data);
  std::lock_guard<std::mutex> l(mu); frames[i].freed=now();
}
GstPadProbeReturn arrived(GstPad*, GstPadProbeInfo* info, gpointer) {
  auto* b=GST_PAD_PROBE_INFO_BUFFER(info);
  const auto i=int(GST_BUFFER_OFFSET(b));
  std::lock_guard<std::mutex> l(mu);
  if(i>=0 && i<int(frames.size()) && frames[i].arrive<0) frames[i].arrive=now();
  return GST_PAD_PROBE_OK;
}
GstFlowReturn pullAndDrop(GstAppSink* sink, gpointer) {
  if(auto* s=gst_app_sink_pull_sample(sink)) gst_sample_unref(s);
  return GST_FLOW_OK;
}
GstElement* findBaseSink(GstElement* e) {
  if(GST_IS_BASE_SINK(e)) return GST_ELEMENT(gst_object_ref(e));
  if(!GST_IS_BIN(e)) return nullptr;
  GstElement* found=nullptr;
  auto* it=gst_bin_iterate_recurse(GST_BIN(e)); GValue v=G_VALUE_INIT;
  while(!found && gst_iterator_next(it,&v)==GST_ITERATOR_OK) {
    auto* c=GST_ELEMENT(g_value_get_object(&v));
    if(GST_IS_BASE_SINK(c)) found=GST_ELEMENT(gst_object_ref(c));
    g_value_reset(&v);
  }
  g_value_unset(&v); gst_iterator_free(it); return found;
}
double ms(gint64 us) { return us/1000.0; }
}

int main(int argc, char** argv) {
  gst_init(&argc,&argv);
#ifdef __ANDROID__
  GST_PLUGIN_STATIC_REGISTER(app);GST_PLUGIN_STATIC_REGISTER(coreelements);
#ifdef FL_SINK_HOLD_GL
  GST_PLUGIN_STATIC_REGISTER(opengl);GST_PLUGIN_STATIC_REGISTER(autodetect);
#endif
#endif
  std::string sinkDesc="appsink"; int n=120; int lastSample=-1;
  for(int i=1;i<argc;i++) {
    if(!strcmp(argv[i],"--frames") && i+1<argc) n=atoi(argv[++i]);
    else if(!strcmp(argv[i],"--last-sample") && i+1<argc) lastSample=!strcmp(argv[++i],"on");
    else sinkDesc=argv[i];
  }
  frames.assign(n,{});
  const int w=320,h=180;
  std::string desc="appsrc name=src is-live=true format=time do-timestamp=false "
    "caps=video/x-raw,format=BGRA,width=320,height=180,framerate=60/1 ! "+sinkDesc+" name=dut";
  GError* err=nullptr; auto* pipe=gst_parse_launch(desc.c_str(),&err);
  if(!pipe||err){printf("RESULT sink=%s status=unavailable reason=\"%s\"\n",sinkDesc.c_str(),err?err->message:"parse");return 2;}
  auto* dut=gst_bin_get_by_name(GST_BIN(pipe),"dut");
  auto* src=gst_bin_get_by_name(GST_BIN(pipe),"src");
#ifdef __ANDROID__
  AImageReader* reader=nullptr; ANativeWindow* window=nullptr;
  if(GST_IS_VIDEO_OVERLAY(dut) || GST_IS_BIN(dut)) {
    if(AImageReader_new(w,h,AIMAGE_FORMAT_RGBA_8888,4,&reader)==AMEDIA_OK) AImageReader_getWindow(reader,&window);
  }
  if(window) {
    auto* bus=gst_element_get_bus(pipe);
    gst_bus_set_sync_handler(bus,[](GstBus*,GstMessage* m,gpointer win)->GstBusSyncReply{
      if(gst_is_video_overlay_prepare_window_handle_message(m)) {
        gst_video_overlay_set_window_handle(GST_VIDEO_OVERLAY(GST_MESSAGE_SRC(m)),(guintptr)win);
        gst_message_unref(m); return GST_BUS_DROP;
      }
      return GST_BUS_PASS;},window,nullptr);
    gst_object_unref(bus);
  }
#endif
  if(GST_IS_APP_SINK(dut)) {
    GstAppSinkCallbacks cb{}; cb.new_sample=pullAndDrop;
    gst_app_sink_set_callbacks(GST_APP_SINK(dut),&cb,nullptr,nullptr);
  }
  auto* clock=gst_system_clock_obtain();
  gst_pipeline_use_clock(GST_PIPELINE(pipe),clock);
  if(gst_element_set_state(pipe,GST_STATE_READY)==GST_STATE_CHANGE_FAILURE){printf("RESULT sink=%s status=unavailable reason=\"cannot reach READY\"\n",sinkDesc.c_str());return 2;}
  auto* sink=findBaseSink(dut);
  if(!sink){printf("RESULT sink=%s status=unavailable reason=\"no base sink inside\"\n",sinkDesc.c_str());return 2;}
  if(lastSample>=0) g_object_set(sink,"enable-last-sample",lastSample?TRUE:FALSE,nullptr);
  gboolean ls=FALSE; g_object_get(sink,"enable-last-sample",&ls,nullptr);
  const std::string actual=GST_OBJECT_NAME(gst_element_get_factory(sink));
  // Probe where the application's buffers enter the element it linked (for a
  // bin such as glimagesink, its ghost pad), not the inner base sink: a bin may
  // copy frames before its sink sees them.
  auto* pad=gst_element_get_static_pad(dut,"sink");
  gst_pad_add_probe(pad,GST_PAD_PROBE_TYPE_BUFFER,arrived,nullptr,nullptr); gst_object_unref(pad);
  gst_element_set_state(pipe,GST_STATE_PLAYING);
  const gint64 period=1000000/60;
  const gint64 start=now();
  for(int i=0;i<n;i++) {
    const gint64 due=start+i*period; while(now()<due) g_usleep(std::max<gint64>(100,due-now()));
    auto* b=gst_buffer_new_allocate(nullptr,size_t(w)*h*4,nullptr);
    GstMapInfo m; gst_buffer_map(b,&m,GST_MAP_WRITE); memset(m.data,(i*7)&0xff,m.size); gst_buffer_unmap(b,&m);
    GST_BUFFER_OFFSET(b)=i;
    GstClock* pc=gst_element_get_clock(pipe);
    const auto running=pc?gst_clock_get_time(pc)-gst_element_get_base_time(pipe):0; if(pc)gst_object_unref(pc);
    GST_BUFFER_PTS(b)=running; GST_BUFFER_DURATION(b)=GST_SECOND/60;
    gst_mini_object_weak_ref(GST_MINI_OBJECT(b),freedNotify,GINT_TO_POINTER(i));
    if(gst_app_src_push_buffer(GST_APP_SRC(src),b)!=GST_FLOW_OK){printf("RESULT sink=%s status=failed reason=\"push %d\"\n",sinkDesc.c_str(),i);return 3;}
  }
  g_usleep(500000);
  bool lastHeldIdle; { std::lock_guard<std::mutex> l(mu); lastHeldIdle=frames[n-1].freed<0; }
  gst_app_src_end_of_stream(GST_APP_SRC(src));
  auto* bus=gst_element_get_bus(pipe);
  auto* msg=gst_bus_timed_pop_filtered(bus,3*GST_SECOND,GstMessageType(GST_MESSAGE_EOS|GST_MESSAGE_ERROR));
  const bool eos=msg && GST_MESSAGE_TYPE(msg)==GST_MESSAGE_EOS;
  std::string error; if(msg && !eos){GError* e=nullptr;gst_message_parse_error(msg,&e,nullptr);error=e?e->message:"";if(e)g_error_free(e);}
  if(msg) gst_message_unref(msg); gst_object_unref(bus);
  g_usleep(100000);
  bool lastHeldAfterEos; { std::lock_guard<std::mutex> l(mu); lastHeldAfterEos=frames[n-1].freed<0; }
  gst_element_set_state(pipe,GST_STATE_NULL);
  bool lastHeldAfterNull; { std::lock_guard<std::mutex> l(mu); lastHeldAfterNull=frames[n-1].freed<0; }
  std::vector<double> holds; int withNext=0, afterNext=0, neverArrived=0;
  { std::lock_guard<std::mutex> l(mu);
    for(int i=0;i<n;i++) {
      if(frames[i].arrive<0){neverArrived++;continue;}
      if(frames[i].freed>=0 && i+1<n) holds.push_back(ms(frames[i].freed-frames[i].arrive));
      if(i+1<n && frames[i+1].arrive>=0 && frames[i].freed>=0){withNext++; if(frames[i].freed>=frames[i+1].arrive) afterNext++;}
    } }
  std::sort(holds.begin(),holds.end());
  const double med=holds.empty()?-1:holds[holds.size()/2], mx=holds.empty()?-1:holds.back();
  printf("RESULT sink=%s actual=%s enable_last_sample=%s frames=%d arrived=%d hold_median_ms=%.2f hold_max_ms=%.2f "
         "freed_after_next_arrived=%d/%d last_held_after_500ms_idle=%s last_held_after_eos=%s last_held_after_null=%s eos=%s%s%s\n",
         sinkDesc.c_str(),actual.c_str(),ls?"on":"off",n,n-neverArrived,med,mx,afterNext,withNext,
         lastHeldIdle?"yes":"no",lastHeldAfterEos?"yes":"no",lastHeldAfterNull?"yes":"no",eos?"yes":"no",
         error.empty()?"":" error=\"",error.empty()?"":(error+"\"").c_str());
  gst_object_unref(sink); gst_object_unref(src); gst_object_unref(dut); gst_object_unref(pipe); gst_object_unref(clock);
#ifdef __ANDROID__
  if(reader) AImageReader_delete(reader);
#endif
  return 0;
}
