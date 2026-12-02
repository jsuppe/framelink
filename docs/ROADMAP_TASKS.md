# FrameLink + vkrender — executable roadmap checklist

## Status — 2026-12-02

**M7 is done: FrameLink 1.0.0 was released on 2026-12-02** (tag `v1.0.0`; [release notes](m7/RELEASE_NOTES.md), [M7 record](m7/PLAN.md)).

**M6 is closed on all three platforms** (Jon's decisions on the [acceptance review](m6/EVIDENCE_REVIEW_20261201.md), 2026-12-01). Each M6 item ends on each platform as a pass, a recorded limit ([PLATFORM_LIMITS.md](m6/PLATFORM_LIMITS.md)), supported by Jon's decision, or kept from an earlier revision by a scope decision. D2 (the overload default) stays deferred. The final product code is `679fd97376`, tagged `m6-windows-api-freeze-2`. The Linux/Android work is on PRs #47 and #48 (open, green; merging is Jon's call). **M7 is held until Jon starts it.** Current status: [STATUS.md](STATUS.md).

**Update 2026-11-28 (history).** M6 for Linux and Android is in progress on PR #48 (`feature/m6-faults-gpu-busy`). Decision 15 (faults on the remaining cells) has run on all supported cells; the GPU-staged receiver's startup frame loss is fixed (reader thread, `30c64032`; pooled, `654936f8`). The consumer RSS growth was the test harness (`e9feda4f`'s per-buffer weak references), now behind a bench flag. Decision 16 (Jon, 2026-11-29): bound the producer by the consumer's unread queue (A3, done at `3066a00b`: Android pool 4 / queue 2 drains bursts at about 4.3x real time) and shorten the Android copy (A1: performance hint on the copy threads, `f1c78089`; primary profile now drains at about 3x), then rerun the Android CPU fault cases and set its budget (B1: done; recoveries within limits, one counted frame at 4K30 recorded as a limit). Decision 16 is done. The NV12 chroma check found the combined NV12 Vulkan import at fault, not the per-plane one; Linux now imports NV12 per plane by default (Jon, `e5f609d9`). Decision 14 (Windows requalification) done 2026-12-01: API frozen again at `679fd97376` (`m6-windows-api-freeze-2`). Open, in order: budget acceptance (M6.2b/2e), 9e on the final revision and the acceptance review (M6.7c). The 2026-11-17 status follows.

**2026-11-17 (history):** M6 is **ready for the approved Windows scope** and the Windows API is **frozen at `060c54e4`** (tag `m6-windows-api-freeze`), both recorded by Jon on 2026-11-17. Native BGRA and NV12 1080p60 are supported under a recorded host-scheduling assumption, without a clean 1800 s pass on the final revision. Decoded relay 4K30 stays excluded. M6 for Linux and Android is open and next (Jon's decision, 2026-11-18), and M7 is held until then. Current status, revisions and the order of work: [STATUS.md](STATUS.md). The 2026-11-12 Windows scope approval and the closure checklist are in [M6 Windows readiness](m6/M6_WINDOWS_READINESS.md).

Sections below that carry an earlier date describe status at that date.


Updated 2026-11-04. This is the checkable execution view of
[the milestone roadmap](REMAINING_ROADMAP.md); the detailed acceptance contracts
remain authoritative. Checked means implemented, reviewed and validated within
the stated scope—not universal hardware support or physical-output qualification.

Remaining work: none planned after 1.0 (see [STATUS.md](STATUS.md)). One task at a time; no concurrent
implementation/review/validation streams. Automated status reporting remains cancelled.

## Completed milestones

- [x] **M1: Audio foundation.** PCM transport/timestamps, bounded fixtures and
  regression gates; FrameLink PR #2, `c67cde8`.
- [x] **M2: A/V session contract.** Versioned session/track negotiation, common
  timeline, endpoint/security and incompatibility contracts; PR #3, `1b02523`.
- [x] **M3: Independent producer and consumer apps.** Startup, verification,
  playback options and restart/failure matrix; PR #4, `148cc05`.
- [x] **M4: Synchronized playback and renderer integration.** Shared timeline,
  bounded scheduling, recovery/selection/mute and diagnostics; FrameLink PR #5
  `ed81cbb`, renderer PR #12 `4c2ff15`. Physical speaker/display synchronization
  and seamless independent-source drift correction are not implied.

## M5 — Platform deployment and transport qualification

**State: COMPLETE, within the documented capability scope.** FrameLink PR #6
merged as `ab7176e`; renderer PR #13 merged as `9f74b9d` on 2026-11-01 after all
final checks passed. No outstanding M5 implementation or merge gate; no input
needed from Jon. Explicit unsupported/unqualified paths remain listed below.

- [x] **M5.1 Desktop external pipeline handoff:** separate decoded producer and
  consumer, video/PCM/PTS checks and explicit failure/deployment checks.
- [x] **M5.2 Windows performance repair and qualification:** preparation/GO,
  GPU ownership/presentation semaphore, power/startup and finite-session handling.
  Traced BGRA/NV12 1080p60 cases each account for 4,200/4,200 identities over 70s;
  steady API-accepted presentation 59.993 fps. Untraced cases are aggregate proof.
- [x] **M5.3 Android authenticated broker and adoption:** signed leases,
  connected-FD ownership and GStreamer/SessionProvider binding.
- [x] **M5.4 Android separate-UID A/V lifecycle:** signed producer/consumer,
  BGRA/NV12 pixel/PTS and PCM verification, death/restart, focus/reopen and rejection.
- [x] **M5.5 Android real-audio defect:** reproduce and guard OpenSLES negative
  sample spans; retain ordinary small-drift resampling. Device matrix 20/20;
  BGRA 300/300 and NV12 450/450 with complete PCM; saved 60/60 sink-write audit.
- [x] **M5.6 Final integration evidence and capability decisions:** Linux 61/61;
  Windows 58/59 initial run plus corrected harness rerun, all 59 unique cases
  covered; external negatives 4/4 per desktop OS; dual-ABI Android builds.
  Retain GDP/GIO PCM transport and document its copies and deployment limits.
- [x] **M5.7 FrameLink final review/CI/merge:** final Linux/Windows CI passed
  after deterministic audio-fixture repair; PR #6 merged.
- [x] **M5.8 Renderer final review/CI/merge and milestone closure:** matching
  FrameLink pin and portable clock/scheduler/pacer/NV12 tests. Windows runtime-path
  CI gap repaired in `ecda871`, portable checks 13/13 on Caspar and Linux. Final
  [hosted run41309180883](https://github.com/jsuppe/vkrender/actions/runs/41309180883)
  passed Windows/Linux/Android/sender; PR #13 merge `9f74b9d` verified. Ledgers and
  roadmap reconciled. Canceled earlier run remains preserved, not labeled passed.

Deliverables/evidence: [capability matrix](m5/CAPABILITY_MATRIX.md),
[final integration results](m5/final-integration-20261101/README.md),
[FrameLink PR #6](https://github.com/jsuppe/framelink/pull/6),
[renderer PR #13](https://github.com/jsuppe/vkrender/pull/13).

## M5a — Native-memory negotiation and zero-copy pipeline boundaries

**State: COMPLETE within documented paths; PR #7 merged as `3e1d51f`.** Deliverables: versioned allocation/usage
contract, native-memory GStreamer sink **and source**, platform adapters,
Windows decoder-to-independent-renderer example, and measured multi-hop evidence.

- [x] **M5a.1 Usage/capability contract:** required vs preferred CPU read/write,
  GPU sampling/rendering and decoder output; version compatibility and rejection.
  [Contract](MEMORY_CONTRACT.md) and [validation](m5a/contract-20261101/README.md):
  Linux/Windows/Android device4/4 each, dual-ABI builds and sanitizers. Local
  policy helpers only; runtime extension exchange/adapter qualification remains.
- [x] **M5a.2 Platform adapters:** resource type, device/adapter identity,
  format/planes/stride/modifiers, import/export/forwarding and fence capabilities
  for supported Windows D3D, Linux DMA-BUF and Android AHardwareBuffer paths.
  [Actual-resource checks](m5a/adapters-20261101/README.md): Linux/Windows/Android
  6/6 each. Unknown native layout/device facts remain explicit; external-pool
  adoption/relay are not advertised until implemented. Driver probes remain gated.
- [x] **M5a.3 Pool allocation and ownership:** producer-owned vs consumer-provided
  allocations; preserve allocation identity and prevent premature reuse until
  every downstream CPU/GPU reader completes, including after crashes/reconnects.
  Subtask3a reservation safety locally validated: [evidence](m5a/ownership-20261101/README.md).
  Local external-pool adoption validated: [API and limits](EXTERNAL_POOLS.md).
  [Bounded reader leases](READ_LEASES.md), native completion handoff, Windows
  transactional import cleanup and separate-process RGBA8 GPU reads now pass.
  [GPU/lifecycle evidence](m5a/read-lease-gpu-20261101/README.md): normal and abrupt
  producer-death cases 2/2 on Linux/Windows/Android; delayed-reader/reconnect
  controls pass. External decoder negotiation, distributed relay and broader
  format/device qualification remain tasks7–13, not implied by this core API gate.
- [x] **M5a.4 Transport/presentation separation:** preserve shared A/V PTS and
  clock mappings; no pool-fill gate, independent per-track rebasing or fixed
  playback reservoir at each hop. Final output owns presentation scheduling.
  [Timing contract](TRANSPORT_TIMING.md): two-hop future-PTS/offset tests and
  scheduling negative3/3 on Linux/Windows/Android; fixed-rate scope, no throughput
  or arbitrary-duration claim. Existing defaults retained.
- [x] **M5a.5 Small pools and overload policy:** independently bound allocation
  capacity, in-flight work and queue age; test two/three-image paths where safe;
  make block/drop/reject policy and every loss visible.
  [Pool policy](POOL_POLICY.md): two/three-image saturation, bounded wait/drop/error,
  delayed readers, opt-in receiver age and counters. Linux7/7, Windows7/7 and
  Android policy suite/dualABI pass; no end-to-end latency or full-rate claim.
- [x] **M5a.6 Strict vs fallback:** explicit copy/conversion permission; strict
  zero-copy rejects incompatible declared paths. Conflicting consumers cannot
  override each other. [Boundary policy](m5a/boundary-policy-20261101/README.md):
  Linux/Windows/Android7/7 each, dualABI builds. Runtime enforcement is task7.
- [x] **M5a.7 Native-memory GStreamer sink and source — locally validated, not merged:**
  explicit Linux DMA-BUF, Windows D3D11 and Android RGB AHB source/sink adapters;
  bounded ALLOCATION pools with writer/reader completion contracts; authenticated
  SessionProvider policies and actual platform binding adapters. Remote requirements
  are applied to ALLOCATION; properties and pool generation are frozen. Changed pools
  reject before startup/delivery/submission and require a fresh session, while legacy
  resize remains unchanged. Variable PTS/DTS/duration/discontinuity/generation and
  legacy behavior are tested. See [final policy evidence](m5a/gst-authenticated-allocation-20261101/README.md)
  and [native adapter contracts](GST_NATIVE_MEMORY.md).
  This qualifies explicit adapters, not arbitrary stock decoders/readers. Windows
  decoder, signed full native Android pipeline, multi-hop and throughput remain
  downstream qualifications; no physical-output claim.
- [x] **M5a.8 Windows GPU-decoder example — locally validated, not merged:**
  RTX5090/GStreamer1.28 H.264 NV12 → GPU BGRA conversion into FrameLink-owned
  storage → native sink → separate swapchain consumer. Explicit CPU-readable
  download/CPU-convert/upload alternative also passed60/60 frames, GPU completions,
  accepted presents, color-bar checks and duration checks with pool2 and zero gaps.
  [Runner/guide](../samples/D3D_DECODER.md), [evidence](m5a/windows-decoder-20261101/README.md).
  Stock decoder arrays are non-shareable (NT export0/30): raw NV12 pass-through
  remains unsupported on this decoder. Color conversion is explicit, not claimed
  as raw decoder zero-copy. No sustained-rate or physical-scanout claim.
- [x] **M5a.9 Pass-through relay and transform output — locally validated, not merged:**
  bounded read-only relay retains upstream ownership until downstream completion;
  native identity matching, reversed slots, exact timing, wrong-identity rejection,
  slow-reader and disconnect pinning pass on Linux/Windows/Android. Linux three-
  process NV12 test16/16 passed; Windows/Android fixtures are local ownership tests.
  [Guide](../samples/NATIVE_RELAY.md), [evidence/remaining qualification](m5a/native-relay-20261101/README.md).
  GPU transformed output is task8's explicit color conversion. GPU relay performance,
  Windows/Android three-process and production broker/recovery qualification remain
  M5a.12–13 gates; no automatic-safe-recovery claim on peer death.
- [x] **M5a.10 Instrumentation — locally validated, not merged:** typed opt-in
  policy/resource/device decisions, observed logical copies/uploads/readbacks and
  retained-reader occupancy alongside existing waits/identity events. Linux11/11,
  Windows8/8, Android8/8 and dual-ABI builds; native/legacy accounting positive and
  missing/lost/empty negative controls. [Contract](MEMORY_TRACING.md),
  [evidence](m5a/memory-instrumentation-20261101/README.md).
  Enabled overhead and driver-internal work are not hidden; throughput stays task13.
- [x] **M5a.11 Contract/negative tests — locally validated, not merged:**
  hard/preferred requirements, malformed offers, asymmetric extension/old-peer
  rejection, conflicting consumers, strict-copy enforcement and frozen generations.
  New15-case hostile-wire fixture includes proof reflection and forged approval;
  Linux7/7, Windows6/6, Android6/6 and dualABI. [Evidence](m5a/contract-negatives-20261101/README.md).
- [x] **M5a.12 Platform integration tests (qualified paths):** GPU-native and CPU-readable modes,
  incompatible devices/layouts, renegotiation, fences, stale generations and cleanup.
  Three-process GPU relay16/16 each Windows/Linux/Android; signed native Android
  A/V18/18 lifecycle/security cases, exact RGBA/PTS/PCM and GPU-completion retention.
  [Device evidence](m5a/signed-native-integration-20261101/README.md); unsupported
  decoder/layout and physical-output limits retained. Performance remains task13.
- [x] **M5a.13 One-hop vs multi-hop qualification (qualified paths):** identical sources; account
  each identity, PTS and A/V offset; measure per-boundary residence/arrival jitter,
  payload copies, delayed readers/backpressure and safe reuse. Set numeric budgets
  before qualification; no claim of zero elapsed time or universal two-buffer FPS.
  [Results and exclusions](m5a/multihop-performance-20261101/README.md): supported
  nominal cases3720/3720 at~60fps, complete simultaneous PCM, exact media offset,
  zero accepted trace loss, explicit faults/copies/resource costs. Cold startup,
  unmeasured formats and physical output remain unqualified.
- [x] **M5a.14 Audio copy-cost decision:** report existing GDP/GIO separately;
  evaluate shared PCM only against a demonstrated requirement. Video sharing
  does not establish audio zero-copy or eliminate final playback buffering.
  [Policy and measured-cost limits](AUDIO_MEMORY_POLICY.md): retain GDP/GIO,
  advertise CPU/serialized PCM separately, reject strict zero-copy audio, and
  require production profiling/budget evidence before a shared-PCM redesign.
- [x] **M5a.15 Publish/review/merge:** supported-path benchmarks, capability
  matrix, integration guide and passing gates for the actual final revisions.
  Final source `e38de30`: Linux97/97, Windows95/95, hosted Linux/Windows CI passed;
  latest signed Android6/6. [Final evidence](m5a/final-integration-20261101/README.md).

Acceptance: [shared-buffer boundary contract](M5A_PIPELINE_BOUNDARIES.md).
Strict pass-through must not silently copy pixels or add intentional per-hop
playback delay; unsupported hardware paths must reject clearly.

## M5b — GStreamer audio elements and coordinated A/V sessions

**State: COMPLETE within documented scope; PR #8 merged as `9f86c35` (2026-11-03).** Added at Jon's request 2026-11-01. Execute
only after M5a closes, before M6 qualifies the complete public integration path.
Video elements remain video-only; separate audio elements share one session.

Deliverables: `framelinkaudiosink`, `framelinkaudiosrc`, reusable session
coordination, integration examples, timing/security/lifecycle tests and platform
qualification. Initially wrap the existing PCM/GDP/GIO transport; do not introduce
shared-memory audio or advertise A/V zero-copy. Producer and consumer A/V
convenience bins are required deliverables (approved 2026-11-01), implemented
after the individual elements and session/timing behavior are validated. They
expose separate audio/video pads, not a new multiplexed format; individual
elements remain independently available.

- [x] **M5b.1 Public element/session contract:** define pad caps, supported PCM
  formats/rates/layouts, properties, session/track identifiers, discovery/auth,
  standalone audio mode and opt-in coordinated A/V mode. Unsupported caps fail
  clearly; retain existing video-only application behavior.
  [Public contract](GSTREAMER_AV_CONTRACT.md): explicit v2 optional-track semantics,
  typed shared context, bounded lifecycle and separate-pad bin names. Design only;
  factories/runtime qualification remain subsequent tasks.
- [x] **M5b.2 Reusable session coordinator:** share authenticated negotiation,
  track readiness, common epoch/clock mapping and config generation across audio
  and video elements. Define GstContext/API propagation and bounded missing-peer
  behavior without requiring sample-application internals.
  [Control validation](m5b/coordinator-control/README.md): Linux9/9, Windows8/8,
  Android5/5 and dualABI/JNI builds. Public media elements remain next.
- [x] **M5b.3 Audio sink:** wrap existing bounded PCM transport, negotiate caps,
  carry timestamps/durations/discontinuities, handle flow errors and backpressure;
  report explicit serialization/copy costs rather than imply shared PCM.
  [Sink validation](m5b/audio-sink-local/README.md): Linux5/5, Windows5/5, Android4/4 and dualABI/JNI builds. Later timing/lifecycle gates remain explicit.
- [x] **M5b.4 Audio source:** receive PCM with exact sample order and timing,
  reconstruct buffers/caps, expose appropriate live/latency behavior and integrate
  with standard playback sinks using the shared pipeline clock.
  [Source validation](m5b/audio-source/README.md): Linux6/6, Windows6/6, Android5/5, dualABI/JNI; clock-synchronized sink controls passed on all three.
- [x] **M5b.5 Common A/V timing:** map TIME segments into one common timeline,
  preserve intentional offsets, handle missing/invalid PTS, GAP, DISCONT, EOS,
  flush and new segment epochs. Never independently zero audio and video origins;
  define supported seek/rate-change behavior and reject unsupported modes.
  [Timing acceptance](m5b/timing-controls/README.md): common offsets, GAP/barriers,
  flush invalidation, empty EOS, unsupported rates and fresh generation mappings.
  Actual reconnect/pause lifecycle remains task6.
- [x] **M5b.6 Lifecycle/security:** both startup orders, coordinated pause/resume,
  track loss, cancellation, peer death/reconnect, stale generations, negotiation
  rejection, bounded cleanup and platform endpoint permissions/authentication.
  [Closure matrix](m5b/lifecycle-security/README.md) with [fatal propagation](m5b/fatal-propagation/README.md)
  and [reconnect](m5b/reconnect/README.md): Linux105/105 serial, Windows10/10,
  timeline20/20 on Linux/Windows/Android. Automatic in-element reconnect is not provided.
- [x] **M5b.7 Integration examples:** audio-only and two-process A/V GStreamer
  examples, with Windows integration first, then Linux/Android adapters. Show
  independent video rendering plus standard audio output, shared session setup
  and CPU/native-video compatibility without hand-wired GDP internals.
  [Guide](../samples/GST_AV_EXAMPLE.md), [evidence](m5b/examples/README.md): public
  one-call A/V setup, clock, ready and drain helpers; two-process example 30/30 on
  Linux/Windows/Android, Windows display mode, Linux107/107 serial. Five defects
  fixed with negative controls. CPU rings only; native memory stays M5a-qualified.
- [x] **M5b.8 Automated validation:** GstTestClock/segment tests, exact PCM and
  producer-to-consumer A/V offset checks, skew/jitter accounting, negative controls,
  restart/failure scenarios and regression tests for existing video-only elements.
  [Evidence](m5b/validation/README.md): `gst_av_validation` (test-clock deadlines,
  exact per-sample/per-pixel content, 0ns offset/drift, reported jitter, 7 fault
  controls plus a leak control, 10 restart rounds) and `tools/m5b_validation_matrix.py`
  (`m5b_av` and `gst_video_regression` suites). x20 on Linux, Windows and Android,
  Linux 108/108 serial. Fixed an intermittent rendezvous stall: loopback session
  connections no longer use the system proxy resolver (libproxy).
- [x] **M5b.9 Producer A/V bin:** compose the validated video/audio sinks with
  the shared session coordinator; expose separate audio/video sink ghost pads and
  one documented session configuration. Propagate caps, segments, EOS, flush,
  state changes and errors without adding independent timestamp rebasing or a
  hidden per-track latency reservoir. Final public element name is set in M5b.1.
  [Evidence](m5b/producer-bin/README.md): `framelinkavsink`, self-contained with
  `session=` (decision Jon 2026-11-02) or thin over an installed context. Media
  is held until ready; the timeline matches apply_pipeline_clock; EOS waits for
  the consumer drain. `gst_av_bin` x20 on Linux/Windows/Android, latency
  150–153ms on both tracks, bin/thin pause parity, Linux 109/109 serial.
- [x] **M5b.10 Consumer A/V bin:** compose the validated video/audio sources;
  expose separate audio/video source ghost pads for independent downstream
  rendering/playback. Coordinate readiness, session clocks and reconnect; do not
  hardwire a display or audio device. Preserve native video memory negotiation.
  [Evidence](m5b/consumer-bin/README.md): `framelinkavsrc`, live source with
  `session=` (consumer discovery off the state-change path, ready after its
  sources start, drain after EOS on every track) or thin over an installed
  context; consumer pipeline-clock semantics; reconnect via NULL. Native memory
  negotiated per platform (DMABuf, D3D11Memory, FrameLinkAHardwareBuffer).
  Both bins select the system clock unless the application fixed one.
  `gst_av_src_bin` and `gst_av_bin` x20 on Linux, Windows and Android; Linux
  110/110 serial.
- [x] **M5b.11 Bin parity and examples:** demonstrate standalone-element and
  bin-based two-process pipelines. Test equivalent PCM/video timing and negotiated
  memory paths, missing-track policy, startup/pause/flush/EOS, peer death/reconnect,
  error propagation, queue bounds and cleanup. Document properties/pad names and
  supported audio-only/video-only behavior without silently waiting forever.
  [Evidence](m5b/bin-parity/README.md): `gst_av_parity` runs 16 scenarios in all
  four element/bin combinations with identical outcomes; the example runs
  `--bin` on either side with element/bin lag agreement. Fixed: consumer-bin
  drain after failure, refused seeks breaking the session (sinks refuse seeks),
  replaced video frames now fail at once (decision Jon 2026-11-02). Documented:
  real-time delivery and CPU readback limits (example default 320x180; M6.8).
  Matrix x10 Linux, Windows and Android.
- [x] **M5b.12 Platform qualification:** Windows, Linux and Android builds/runtime
  on supported targets; verify native video plus audio, audio-only, latency
  queries, queue bounds, resource cleanup and tracing/copy accounting for both
  individual elements and convenience bins. Separate
  software timing evidence from physical speaker/display alignment.
  [Evidence](m5b/platform-qualification/README.md): `gst_av_qualification`
  runs A/V CPU, A/V native-consumer, video-only and audio-only sessions in all
  four element/bin combinations, each a traced child process: exact per-platform
  copy accounting with lossless recorders, latency queries, ring/audio-queue
  bounds, EOS statistics, element/bin churn and recorder/accounting/leak
  controls. Matrix x10 Linux, Windows and Android; Android x86_64 build-only.
  Native producer allocations in sessions are not qualified (M6.9).
- [x] **M5b.13 Publish/review/merge:** element reference, copy/timing contract,
  developer migration guide, examples, final-revision CI and reviewed evidence.
  Feed these elements into M6's sustained/performance qualification matrix.
  [Reference](GST_AV_REFERENCE.md), [migration guide](GST_AV_MIGRATION.md),
  hosted CI runs the GPU-free M5b tests and `gst-inspect-1.0` of all six
  elements; [final evidence](m5b/final-integration/README.md): source `4fafe51`
  Linux 112/112, Windows 110/110, matrix on all three platforms. PR #8 merged
  as `9f86c35`. M6 should add `gst_av_qualification`/`gst_av_parity` to its
  sustained matrix.

Acceptance: a developer can split an A/V GStreamer pipeline across processes
using either the individual public video/audio elements with shared-session
coordination or the producer/consumer convenience bins;
original relative A/V timing and PCM content survive the transport, recovery is
bounded, and audio copies/unsupported paths are explicit. Physical lip-sync and
new shared-PCM transport are not silently included.

## M6 — Reliability, performance and observability

**November 4 requirement update:** the primary profile has no intentional
per-hop delay; 150 ms buffered runs do not qualify it. See the
[low-latency resolution plan and decision register](m6/LOW_LATENCY_PLAN.md)
for mandatory M6.2–M6.9 subtasks, pending design decisions and final gates.
M6.1 primary-profile budget acceptance is reopened; historical evidence remains.
M6.7 prepares closure infrastructure; actual closure follows M6.8/M6.9.

**State (2026-12-01): closed on all three platforms** ([acceptance review](m6/EVIDENCE_REVIEW_20261201.md)).
A box is checked when every target is done, with its limits recorded; each box
carries its per-platform state. Windows readiness is the
[approved Windows scope](m6/M6_WINDOWS_READINESS.md), not universal Windows support.

- [x] **M6.1 Define qualification matrix and numeric budgets:** supported
  hardware/workload, FPS, latency/jitter, A/V offset, resources and tracing overhead.
  [Matrix](m6/QUALIFICATION_MATRIX.md): three targets; requirement cells at the
  project targets 1080p60 and 4K30 (BGRA/NV12, Android RGBA; native and CPU
  consumer; source-only references) plus functional cells (RGBA/NV12,
  160x90–1280x720 at 30 fps, bins/elements, traced). Native consumer carries
  1080p60 and 4K30 on all three platforms; CPU consumer at target sizes only on
  Windows (Linux: M6.8; Android: saturates); Android native output RGBA-only.
  Producer per-frame copy is the remaining cost (M6.9).
  `fl_gst_av_bench` + `tools/m6_bench_matrix.py`/`m6_bench_report.py` measure
  arrival/render lateness, A/V offset, deadline misses, CPU, memory,
  handles/threads and GPU (per-process engines on Windows, device counters on
  Linux, uid GPU time on Android). Baseline 3x60 s per cell on all platforms;
  [budgets.json](m6/budgets.json) derived by a fixed rule, every baseline passes.
  Linux CPU 640x360/1280x720 unsupported (M6.8); Linux CPU path bimodal (cause
  open); Android NV12 slow (M6.5).
- [x] **M6.2 Sustained A/V:** 30-minute soaks on each supported target.
  *Windows:* done on the final revision: shared CPU 4/4 and native 4K30 2/2 pass.
  Native 1080p60 is supported by Jon's decision without a clean pass
  ([results](m6/windows-final-duration-060c54e4/README.md)). *Linux/Android:* done on the frozen
  `679fd97376` under the M6.2b budget (Jon: frame-period gates): native cells 6/6
  pass ([M6.2e](m6/m62e-679fd97376/README.md)); GPU-staged and Android CPU cells
  0/4, recorded as M6.8 limits (Jon). Shared CPU: Linux 4/4; Android 3/4, BGRA 4K30's one
  late frame recorded as a limit (Jon) ([9e](m6/9e-679fd97376/README.md)). *Windows:* requalified
  at `679fd97376` in decision 14 ([record](m6/windows-requal-d14/README.md)).
- [x] **M6.3 Lifecycle endurance:** at least 100 restart/reconnect cycles per target.
  *Windows:* done: shared CPU 8/8; native through the retained device owner (option B),
  6/6 advertised cases plus BGRA 1080p60 and held leases, under the cycles 100–199
  rule. The legacy fresh-device reconnect fails and is unqualified.
  *Linux/Android:* done on `679fd97376` (9e, 2026-12-01): Linux native 8/8, shared CPU 8/8; Android native 4/4, shared CPU 8/8; held leases on both.
- [x] **M6.4 Fault qualification:** slow readers, underruns/drops, endpoint death,
  generation changes and cleanup; fix failures and rerun affected cases.
  *All platforms:* existing-policy coverage, 8 regressions on each
  ([fault coverage](m6/fault-coverage/README.md)). *Windows:* owner fault tests and
  relay/bin cancellation and death evidence. D2 (overload default) is deferred, so
  new overload policy is out of scope; the owner device-removal path is untested.
  *Linux/Android:* delayed GPU completion with a real GPU workload passes on both
  (2026-11-25, [evidence](m6/fault-coverage/egl-gpu-busy/README.md)); the reusable-gate
  injection remains unavailable (77). Jon chose subset D (GPU hang and device-loss cases required), done in decision 13.
  At rate (2026-11-25, [evidence](m6/fault-coverage/at-rate/README.md)): endpoint death and consumer
  stalls on the Linux native, Linux shared-CPU and Android native 1080p60 cells, 70/70 against declared
  outcomes; default overload loss is counted only at the producer (D2). Producer bursts and audio underrun at rate (2026-11-25,
  [evidence](m6/fault-coverage/producer-at-rate/README.md)): 85/90; every burst and underrun delivered or
  explicitly refused/signalled, but the Android 200 ms burst missed its declared recovery limit 5/5 (first
  attributed to the test source; corrected below). Queued bursts at FrameLink's input (2026-11-25,
  [evidence](m6/fault-coverage/burst-transport/README.md)): 57/60; FrameLink's delay share never over budget;
  Android intake about 8 ms per 1080p RGBA frame (about 2x real time), drain-rate check failed 3/5.
  Malformed metadata at rate (2026-11-26, [evidence](m6/fault-coverage/malformed-at-rate/README.md)):
  60/60; producer refuses with a specific error, bad buffer never delivered, consumer sees a peer failure.
  Reruns after decisions 8–10 (2026-11-27, [evidence](m6/fault-coverage/rerun-decisions-8-10/README.md)):
  122/130 at `66fa0dbf` (8 generic "Internal data stream error." survivors, kept); 130/130 at `263c32e4`,
  every survivor with its declared stable error, including the producer's reason. Windows requalified in decision 14.
  Growth across repeated faults (2026-11-26, [evidence](m6/fault-coverage/cycle-faults/README.md)): 9/9 runs
  of 100 cycles, odd cycles faulted; all cycles pass and slopes within the frozen M6.3 limits.
  GPU device loss (decision 13, 2026-11-27, [evidence](m6/device-loss-d13/README.md)): `FL_DEVICE_LOST`, injection tests on
  all three platforms; real resets done on all three (Windows and Linux detected; Android resets invisible to fences: documented, Jon C;
  `flReportDeviceLost` deferred until a consumer needs it).
  Remaining cells (decision 15, 2026-11-28, [evidence](m6/fault-coverage/remaining-cells/README.md)): Linux native 300/300,
  GPU-staged 113/140, Android native 148/150, Android CPU 126/140, Windows smoke 15/15; growth 5/6. Failures kept;
  native-sink message fix and copy-out burst200 outcome go to Jon; full Windows campaign inside decision 14.
  Both approved (Jon, 2026-11-28) and rerun at `6c45029e`: Linux native 300/300, GPU-staged 138/140, Android native 147/150,
  Android CPU 125/140, Windows smoke 15/15; growth 4/6 (GPU-staged feed-thread frame loss in clean cycles).
  Startup loss traced to the receiver's first context bind; option A (Jon) at `30c64032`, a reader thread per GPU-staged
  receiver ([evidence](m6/fault-coverage/remaining-cells/feed-startup/README.md)): GPU-staged 140/140, 1800 s cells with no misses,
  clean cycles all complete; growth memory gate 1/3 (per-thread malloc arenas at warm-up). Steady consumer RSS growth
  (~330 kB/min at 1080p60) predates A.
  Reader threads pooled across sessions (Jon, 1a) at `654936f8`: growth 3/3 PASS (1.67, 2.63, 3.77 KB/cycle),
  no clean-cycle drops; GPU-staged cells 140/140 ([evidence](m6/fault-coverage/remaining-cells/pool-654936f8/)).
  RSS growth (Jon, 2a): bisected to `e9feda4f`, the bench's per-buffer weak references (test only), now behind
  `--buffer-life`; 1800 s cells back to the 2026-11-25 record ([evidence](m6/fault-coverage/remaining-cells/rss-growth/README.md)).
- [x] **M6.5 Performance/resource evidence:** distributions, queue depth,
  CPU/GPU/memory/handles, clock behavior and bounded growth.
  Stage costs, Android NV12 cost isolation and platform limits are published
  (M6.5a/b/d). 5c on Windows: the native 1080p60 late wake-up is host CPU starvation
  (a Defender burst) and the other 1080p60 stalls are display power changes, neither in
  FrameLink (2026-11-27, [evidence](m6/windows-1080p60-wake-d12/README.md)); the
  requalification's host conditions are decision 14. Stage split in the rate runner on all platforms.
- [x] **M6.6 Tracing qualification:** disabled vs enabled cost, record-loss
  detection and reproducible frame/audio accounting.
  Overhead and loss detection are done on all platforms (6b; default 4096
  events/thread). 6a: identity through GPU completion and present submission, with PCM
  and A/V offset, on all three platforms (2026-11-27, [evidence](m6/renderer-identity-6a/README.md);
  vkrender PR #25, not merged). Android limited to 720p60 by its in-APK test producer;
  the black BGRA frames in vkrender on Linux were an NVIDIA non-dedicated import bug, fixed by
  dedicated imports (decision 12). Rerun at `679fd97376`: Windows 6/6, Linux 10/10, Android 5/5 (9e).
- [x] **M6.7 Automate and close:** deterministic CI faults, reproducible benchmark
  commands and reviewed acceptance report with remaining unsupported modes.
  CI negatives and gate scripts are done (7a/7b). *Windows:* the final-revision
  acceptance is the [evidence review](m6/EVIDENCE_REVIEW_20261117.md).
  *Linux/Android:* acceptance review closed 2026-12-01 by Jon's decisions ([review](m6/EVIDENCE_REVIEW_20261201.md)): M6.8 8c and the Android shared-CPU BGRA 4K30 miss recorded as limits; Windows lifecycle evidence at `f4185511` kept.
- [x] **M6.8 CPU-consumer ring memory (found in M5b.11):** Linux GBM linear
  rings live in discrete-GPU video memory, so the CPU consumer path reads
  ~34MB/s (640x360 RGBA: 27ms median, 78ms p90 on an RTX 3090) and cannot
  sustain 30fps there. Allocate CPU-consumed rings in cached system memory (or
  use streaming reads), qualify throughput per platform and publish budgets.
  *Windows:* the negotiated shared-CPU path is qualified at the target sizes.
  *Linux/Android:* diagnosed (8a). 8b in progress: GPU-producer repairs on
  2026-11-18 ([evidence](m6/cpu-path/cpu-consumer-20261118/README.md),
  [output reuse](m6/cpu-path/cpu-output-reuse-20261118/README.md)); stage costs
  are within the frame budgets. 8c on Android: 1080p60 CPU receiver completes 1800 s,
  4K30 failed ([evidence](m6/cpu-path/android-cpu-receiver-20261118/README.md)), then completed
  with prepared output buffers ([evidence](m6/cpu-path/android-output-prepare-20261118/README.md)).
  8c on Linux: GPU-staged receiver BGRA 4K30 and 1080p60 complete 1800 s
  ([evidence](m6/cpu-path/linux-gpu-readback-rate/README.md)); NV12 not supported by staging. Since `30c64032`
  the receiver reads on a pooled reader thread that opens its context at start (decision 15): 1800 s cells rerun
  with 0 misses and no stall. Rerun with pooled readers and the bench fix: 0 misses, consumer RSS as on 2026-11-25
  ([evidence](m6/fault-coverage/remaining-cells/rss-growth/README.md)); the cause of its few 1–3.5 MB steps is open.
  *Closed with limits (Jon, 2026-12-01):* Linux GPU-staged memory steps and Android CPU receiver late frames
  on `679fd97376` ([limits](m6/PLATFORM_LIMITS.md)).
- [x] **M6.9 Native producer in coordinated sessions (found in M5b.12):** the
  coordinated producer elements copy system-memory input into the ring; wire
  `framelinksink native-memory=true` (M5a policy binding, readiness fences)
  into sessions so native producer allocations travel without a copy, and
  qualify on each platform.
  *Windows (D3D11):* native two-hop relay qualified for the advertised cells.
  The decoded relay is limited (1080p60 short functional only; 4K30 excluded).
  *Linux (DMA-BUF):* 9a–9c done with focused checks (2026-11-18): the explicit local
  native session profile and both A/V bins accept DMA-BUF candidates, and the producer
  bin forwards the sink's native buffer and ready-fence actions
  ([evidence](m6/linux-native-av-session/README.md)). 9d relay parity done
  (2026-11-20): FAR4/FAR5 entry points, consumer-pool snapshot, the shared relay
  tests, and a hardware-decoder relay (NVDEC into the reservation's DMA-BUF), with
  functional two-hop PCM qualification, 40 of 40 runs
  ([plan](m6/linux-native-relay/README.md),
  [evidence](m6/linux-native-relay-qualification-61375e7/README.md)). Rate cells
  at `b5c942a` ([evidence](m6/linux-native-relay-rate-b5c942a/README.md)): NV12
  1080p60 and NV12 4K30 pass 1800 s with resource slopes far inside the gates;
  BGRA 1080p60 and BGRA 4K30 each fail zero-loss on one isolated stall (19–37 ms);
  cause established on 2026-11-27 as the test receiver's slow payload check, fixed in the harness at `0e8da988`
  ([decision 11](m6/linux-native-relay-d11/README.md)). Stale long-lived Vulkan imports of linear rings reproduced; the header now documents the limit (Jon, B1). 9e done on `679fd97376` (2026-12-01, [record](m6/9e-679fd97376/README.md)).
  *Android (AHardwareBuffer):* 9a–9c done with focused checks (2026-11-18): the same
  profile with exact RGBA/RGB10A2_LE AHardwareBuffers
  ([evidence](m6/android-native-av-session/README.md)). 9d done 2026-11-19 to 11-22 ([plan](m6/android-native-relay/README.md), [qualification 40/40](m6/android-native-relay-qualification-57c0100/README.md), [rate cells at `0e8da988`](m6/android-native-relay-rate-0e8da98/README.md): 3/4, RGBA 1080p60 fails on one late audio block, open for Jon). 9e done on `679fd97376` (2026-12-01, [record](m6/9e-679fd97376/README.md)).

## M7 — Release and developer handoff

**1.0 scope (decision 17, Jon, 2026-11-27):** all three platforms; every M6 item
closes on every platform first (decisions 13–16 and the Windows requalification
included); a source release (tag, notes, capability matrix, evidence; no prebuilt
binaries), so M7.3 is a clean build and run from source; FrameLink alone, with
vkrender a separate consumer.

**State (2026-12-02): done.** FrameLink 1.0.0 was released (PR #49 merged as `edd46154`,
tag `v1.0.0`, GitHub release, source only). The full record, with Jon's decisions, is
[m7/PLAN.md](m7/PLAN.md).

- [x] **M7.1 API/version review:** version 1.0.0 (`FL_VERSION` 6), full install with a
  CMake package and pkg-config files, [compatibility and migration notes](m7/COMPATIBILITY.md),
  [requirements-to-tests matrix](m7/REQUIREMENTS_TESTS.md) and the
  [capability matrix](CAPABILITY_MATRIX.md). Decision 3 was fixed during M7, adding
  `flFrameConfirmed` ([record](m7/decision3/README.md)).
- [x] **M7.2 Integration package:** `framelink_gst_av --profile primary` with its test on all
  three platforms, the [integration guide](GUIDE.md), decisions 4 and 7, and an audit of the
  sample guides.
- [x] **M7.3 Clean-install validation:** a clean checkout on all three platforms, following
  INSTALL.md; five docs gaps were fixed ([record](m7/clean-install/README.md)).
- [x] **M7.4 Final release gate:** CI on the final revisions, PR #49 merged, tag `v1.0.0`,
  [GitHub release](https://github.com/jsuppe/framelink/releases/tag/v1.0.0) with the notes,
  the evidence and the known limits.

## Explicit limits — not silently checked off

- Current ordinary GStreamer video boundaries copy; native GPU sink/source and
  general external-allocation forwarding belong to M5a.
- Android production evidence is the documented CPU/Surface path at 160×90/30fps.
  It is not Android GPU-native GStreamer/renderer or Pi/Cuttlefish runtime parity.
- Android coordinated audio-master remains a diagnostic with a known stall;
  ProducerMapped is the qualified default. Do not advertise the diagnostic as
  supported unless separately repaired and qualified.
- API-accepted presentation is not physical scanout. Acoustic/physical lip sync,
  cold physical display wake, actual route unplug and seamless suspend remain
  unqualified/unsupported as listed in the capability matrix. The release gate
  must retain those limits or obtain new evidence before enabling those claims.
