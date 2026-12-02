# FrameLink + renderer remaining roadmap

## Status — 2026-12-02

**M1–M7 are done. FrameLink 1.0.0 was released on 2026-12-02** (tag `v1.0.0`; [release notes](m7/RELEASE_NOTES.md)). M6 closed on Windows, Linux and Android on 2026-12-01, by Jon's decisions on the [acceptance review](m6/EVIDENCE_REVIEW_20261201.md). M7 delivered the release ([plan and record](m7/PLAN.md)). No milestone is planned after 1.0. Current status and revisions: [STATUS.md](STATUS.md).

**2026-11-17 (history):** M6 is **ready for the approved Windows scope** and the Windows API is **frozen at `060c54e4`** (tag `m6-windows-api-freeze`), both recorded by Jon on 2026-11-17. Native BGRA and NV12 1080p60 are supported under a recorded host-scheduling assumption, without a clean 1800 s pass on the final revision. Decoded relay 4K30 stays excluded. M6 for Linux and Android is open and deferred, and M7 is held. Current status and revisions: [STATUS.md](STATUS.md). The 2026-11-12 Windows scope approval and the closure checklist are in [M6 Windows readiness](m6/M6_WINDOWS_READINESS.md).

Sections below that carry an earlier date describe status at that date.


Updated 2026-11-04. Scope: local cross-platform video/audio sessions and renderer
integration. Historical cloud calling, unrelated receiver features and HDR are
not part of this release. M1–M5 are merged within their documented qualification
scope. M5a is complete within documented paths (PR #7, `3e1d51f`).
M5b is complete within documented scope (PR #8, `9f86c35`). M6 is closed on all three platforms (Windows PR #10; Linux/Android PRs #47 and #48, merged 2026-12-01). M7 is done: 1.0.0 released 2026-12-02 (PR #49) ([status](STATUS.md)). Planned work is not implemented merely by being listed.

For individually checkable tasks and current merge gates, see
[the executable roadmap checklist](ROADMAP_TASKS.md).

November 4: [Low-latency/native-memory resolution plan](m6/LOW_LATENCY_PLAN.md)
adds mandatory subtasks and a versioned decision register to M6. The primary
profile has no intentional per-hop delay; buffered results remain controls.

## M1 — Land the validated audio foundation

Status: COMPLETE. PR #2 merged 2026-10-30 as `c67cde8` after hosted
Linux and Windows CI passed (run `41048544244`). Runtime source `180e0a2`: Linux 30/30, Windows 31/31; Android
arm64/x86_64 builds and Pi/tablet native normal/fault checks passed. Hosted CI
checks builds, six CPU tests and A/V test registration; GPU runtime evidence
is from the documented real-device runs, not hosted runners.

Deliverables: reviewed timestamp-preservation support, bounded A/V test fixture,
regression coverage, CI, merged master and accurate platform evidence.
Tasks:
- Integrate Windows evidence 2bf7ad8 and review fixes 0692e41 onto audio branch.
- Run final Windows timestamp/watchdog regressions and affected Linux/Android checks.
- Add automated coverage to CI, open PR, review and merge after checks pass.
- Reconcile stale plan/qualification entries against actual results.
Gate: passing checks for final revision; no pending review defects; merge verified.

## M2 — Define an interoperable A/V session contract

Status: COMPLETE. PR #3 merged 2026-10-30 as `1b02523` after Linux and
Windows hosted CI passed (run `41050444424`).
Final Linux suite 33/33 and Windows 34/34 passed. Android arm64/x86_64 builds
and Pi/tablet contract/C11 checks passed. Two independent desktop contract peers
validate agreement and rejection; production offer exchange, authenticated
rendezvous and media applications remain M3/M5, not claimed implemented here.

Deliverables: versioned session specification, descriptor/control API, negotiation
state machine and contract tests; image-only flFrame API preserved.
Tasks:
- Define session/track IDs, protocol version, config generation and endpoint lifetime.
- Define audio/video capability offer, intersection, selection and rejection.
- Start PCM with S16/F32, mono/stereo and explicit rate/channel layout; prefer48kHz.
- Define clock domain, epoch mapping, first-sample PTS, duration and discontinuities.
- Define bounded buffering, timeout, backpressure and late-frame policies per track.
- Specify local endpoint permissions/authentication and cleanup behavior.
- Test incompatible formats/versions, stale generation, malformed descriptors and time bounds.
Gate: separately launched peers agree on formats and timeline; incompatible peers fail clearly.

## M3 — Independent producer and consumer applications

Status: COMPLETE. PR #4 merged 2026-10-30 as `148cc05` after hosted
Linux and Windows CI passed (run `41053902861`). Final Linux
38/38 and Windows39/39 passed, including ten-case startup/recovery/fault matrices.
Optional --play exercised on Linux virtual X display + silent sink for BGRA/NV12;
physical playback synchronization and Android application deployment remain M4/M5.

Deliverables: standalone A/V producer/consumer modes, session discovery/connection,
headless verifier and real playback option; existing video-only modes preserved.
Tasks:
- Add session/audio/video CLI options to producer and consumer samples.
- Implement independent start order, endpoint exchange and shared epoch mapping.
- Transport video through FrameLink and PCM through the selected existing audio path.
- Support synthetic video/tone, timestamps and discontinuity controls.
- Add consumer RGB/NV12 display plus audio playback and silent verification modes.
- Exercise producer/consumer restart, reconnect, format changes and one-track failure.
- Build a two-process integration harness that checks pixels, PCM and timeline.
Gate: separate OS processes exchange synchronized A/V in either start order and recover safely.

## M4 — Playback synchronization and renderer integration

Status: COMPLETE, qualified scope. FrameLink PR5 ed81cbb and renderer PR12
4c2ff15 merged after all final CI passed. Linux47/47, renderer20/20, Windows49/49.
Physical qualification and external decoded pipeline handoff remain M5.
Deliverables: audio-aware renderer session input, explicit sync/latency policy,
clock-drift handling and measurable A/V diagnostics.
Tasks:
- Choose audio playback clock as default playback master; retain video-only low-latency mode.
- Implement bounded video hold/drop behavior and explicit audio underrun/discontinuity handling.
- Use bounded source queue/backpressure or joint-session re-anchor for source pacing
  faults; qualify GStreamer device-clock slaving separately, without claiming
  seamless adaptive independent-source resampling.
- Define active audio selection/mute when multiple video sessions are visible; default one selected track.
- Expose queue depth, drops, arrival drift and reconnect generation; expose
  unmeasured device underruns, oscillator drift and physical A/V skew as unavailable.
- Test sustained drift, stalls, resume, late frames and device changes.
- Measure actual speaker/display alignment on available hardware separately from timestamp agreement.
Gate: fault injection demonstrates recovery and bounded queues; publish measured
transport-offset/scheduling results. Physical speaker/display alignment remains
a separate M5 gate under the clarified producer-to-consumer timing requirement.

## M5 — Platform deployment and transport qualification

Status: COMPLETE, qualified scope (2026-11-01). FrameLink PR #6 merged as
`ab7176e` after final Linux/Windows CI41308094200 passed. Renderer PR #13 merged
as `9f74b9d` after final Windows/Linux/Android/sender CI41309180883 passed;
the Windows test-runtime-path correction is included and its earlier canceled
run is retained as non-passing evidence. Both merges verified. Windows
external decoded handoff, sustained native1080p60 gate and signed Android cross-UID
A/V are validated in their documented scope. See [capability/evidence matrix](m5/CAPABILITY_MATRIX.md)
for supported modes and explicit exclusions; FrameLink source/evidence are on master.
Deliverables: tested Linux/Windows apps, Android APK/service integration, capability
matrix and transport decision record.
Tasks:
- Qualify Linux and Windows actual audio sinks/display paths, not only appsinks.
- Implement Android lifecycle, permissions and supported cross-app/service session ownership.
- Test Android audio focus, background/foreground, surface recreation and route changes.
- Test device absence, unsupported formats, suspend/resume and resource cleanup.
- Measure existing audio transport latency/copy cost and deployment constraints.
- Only if evidence shows an unmet requirement: implement separate bounded PCM transport,
  preserving session contract; otherwise retain GStreamer transport.
- Track Pi/Cuttlefish GPU format/fence limitations and Linux physical display validation separately.
Gate: each advertised feature has implementation plus platform evidence or explicit unsupported status.

## M5a — Memory-capability negotiation and GPU-native pipeline integration

Status: FINAL INTEGRATION, execution authorized 2026-11-01. Tasks1–14 locally
validated within the documented platform/performance limits. Final task15 review,
CI and merge remain pending in PR7; see ROADMAP_TASKS.md.
Separate milestone after M5 and
before M6; existing milestone numbers remain stable. Does not expand M4.

Deliverables: versioned memory/usage negotiation contract, platform capability
adapters, GStreamer allocation integration, Windows external-pipeline example,
and evidence identifying actual copies/conversions and unsupported paths.
The [multi-process boundary contract](M5A_PIPELINE_BOUNDARIES.md) records Jon's
2026-10-31 requirement: share buffers at pipeline boundaries without an added
playback reservoir at every hop. Pool capacity is not queued-frame latency.

Tasks:
- Define required versus preferred usage: GPU sampling/render targets, decoder
  output, CPU read/write; do not equate API usage with physical memory residency.
- Advertise supported resource types, format/plane layout, strides/modifiers,
  device identity, import/export and synchronization capabilities. Map Windows
  D3D resources, Linux DMA-BUF and Android AHardwareBuffer only where supported.
- Negotiate a compatible allocation strategy, ownership and buffer-pool lifetime;
  specify producer-owned versus consumer-provided allocations and bounded queues.
- Support compatible pass-through boundaries without copying pixel payloads:
  preserve allocation identity through import/forwarding and propagate completion
  to the original owner only after all downstream readers finish. Reject strict
  paths that cannot safely import or forward the resource. An intermediate stage
  that transforms pixels may produce a new shared output; do not count that as
  proof that the boundary itself performs no extra copy.
- Separate transport from playback scheduling. Do not fill a pool before delivery,
  add a fixed per-hop delay, or rebase each track's timestamps at every boundary.
  Preserve the common media timeline; use explicit clock-domain mappings where
  needed. The chosen final output owns presentation scheduling and A/V buffering.
- Negotiate bounded in-flight/backpressure and drop policies separately from
  allocation capacity; expose actual queue occupancy and buffer ownership. Test
  two/three-image transport where supported without promising universal full rate
  or changing the scheduled A/V demo's independent retention requirements.
- Define explicit fallback policies: allow copy/conversion or require zero-copy;
  reject incompatible requirements clearly. Preserve legacy defaults and negotiate
  protocol compatibility with older peers rather than silently changing behavior.
- Connect remote consumer requirements to GStreamer caps memory features,
  ALLOCATION queries and buffer pools; renegotiate safely after format/device or
  session-generation changes. Preserve A/V timestamps and existing session sync.
- Implement the Windows hardware-decoder -> GPU GstBuffer -> FrameLink sink ->
  independent consumer renderer example; document tested decoder/adapter/format.
- Implement CPU-readable consumer paths with explicit staging/readback where
  required. Multiple consumers with conflicting requirements must have a defined
  allocation/copy strategy or explicit rejection, not an implicit global preference.
- Expose selected memory type, usage, device, mapping behavior, fallback reason,
  and observed copy/conversion counters; distinguish transport sharing from
  end-to-end zero-copy, and unknown residency from measured residency.
- Add contract/unit tests for preference selection, hard requirement rejection,
  version compatibility, malformed offers and conflicting consumer requirements.
- Add platform integration tests for GPU-native and CPU-readable modes, forced
  fallback/strict-zero-copy rejection, unsupported formats/device mismatch,
  renegotiation, fencing, stale generations, cleanup and unchanged A/V timing.
- Add one-boundary and multi-boundary pass-through tests using identical sources:
  account every frame, measure residence/arrival latency at each boundary, verify
  unchanged relative A/V PTS and no configured per-hop playback delay, and report
  payload copies/readbacks/uploads separately from descriptor/fence exchange.
  Include slow downstream readers, backpressure, death and safe pool reuse.
- Report audio transport separately. Existing GDP/GIO PCM transport copies and
  is not zero-copy; preserve its timeline without an added per-hop playback
  reservoir. Evaluate its measured copy cost and any shared-PCM requirement
  explicitly rather than inferring audio zero-copy from the video path.
- Benchmark supported paths and publish the platform support matrix and developer
  integration guide. Unsupported driver paths remain explicitly capability-gated.

Gate: selected allocation satisfies all required usage constraints; permitted
fallbacks are visible; strict zero-copy never silently copies. Pixel/timestamp
correctness, safe ownership/fencing and bounded resource use pass on advertised
platform paths. Zero-copy claims require path evidence, not merely GPU buffer type.
Multi-hop strict pass-through must introduce no payload copy or intentional
per-hop playback reservoir; measured transfer/wait latency and backpressure remain
visible. This is not a claim of zero elapsed time, zero synchronization, or zero
total pipeline buffering.

## M5b — GStreamer audio elements and coordinated A/V sessions

Status: COMPLETE within documented scope; PR #8 merged as `9f86c35`
(2026-11-03). Added by Jon 2026-11-01. Follows M5a; precedes
M6 so reliability/performance qualification includes the public audio elements.

Goal: developers use `framelinkaudiosink` / `framelinkaudiosrc` alongside the
existing video-only `framelinksink` / `framelinksrc`, joined by a documented shared
session mechanism. Keep separate media elements, one coordinated A/V timeline.

Deliverables: reusable session coordinator; PCM sink/source wrappers around the
existing GDP/GIO transport; Windows-first two-process examples and Linux/Android
support; timestamp/segment, lifecycle, security and compatibility tests; element
reference and measured copy/latency behavior. Do not independently rebase A/V PTS.
Audio serialization remains explicit; shared-memory audio is not part of this
milestone. Producer and consumer A/V convenience bins are required deliverables,
added by Jon 2026-11-01. Implement them after validating the underlying elements;
expose separate audio/video ghost pads and one coordinated session, not a new
multiplexed format. The consumer bin leaves downstream rendering/playback to the
application. Individual elements remain available; qualify both integration forms
for timing, memory negotiation, lifecycle, bounded queues and error propagation.

Tasks and completion gates: [M5b executable checklist](ROADMAP_TASKS.md#m5b--gstreamer-audio-elements-and-coordinated-av-sessions).
Gate: public-element integration works without sample-application internals,
exact PCM and relative A/V timeline survive transport/recovery within declared
bounds, supported platform tests pass, final CI/review/merge is verified.
Physical output qualification remains separate.

## M6 — Reliability, performance and observability
**Status (2026-12-01):** closed on all three platforms ([acceptance review](m6/EVIDENCE_REVIEW_20261201.md)); Windows requalified at `679fd97376` (decision 14). Per-task, per-platform state is in [ROADMAP_TASKS.md](ROADMAP_TASKS.md#m6--reliability-performance-and-observability).

Deliverables: reproducible stress/benchmark suite, opt-in tracing, measured overhead
and release acceptance report.
Tasks:
- Run 30-minute A/V soaks and >=100 restart/reconnect cycles per supported target.
- Exercise slow consumers, audio underruns, video drops, generation changes and endpoint death.
- Record latency distributions, queue sizes, CPU/GPU/memory/handle counts and clock drift.
- Compare logging disabled/enabled and detect trace record loss.
- Add deterministic fault regression tests and CI where hardware-independent.
- Set performance acceptance thresholds from measured baselines before release qualification.
Gate: no unexplained corruption/hangs/unbounded growth; documented performance envelope and limitations.

## M7 — Release and handoff
**Status (2026-12-02):** **done.** FrameLink 1.0.0 was released: PR #49 merged as `edd46154`, tag `v1.0.0`, GitHub release, source only. The tasks below were carried out as recorded in [m7/PLAN.md](m7/PLAN.md); the gate was met by the clean-install runs ([M7.3](m7/clean-install/README.md)). Form (decision 17): all three platforms; a source release with tag, notes, capability matrix and evidence, with no prebuilt binaries; FrameLink alone, with vkrender a separate consumer.

Deliverables: versioned source release (no prebuilt binaries, decision 17), API documentation, runnable examples
and completed requirements/validation matrix.
Tasks:
- Final review, compatibility/migration notes and clean-install checks.
- Publish producer/consumer invocation guides and troubleshooting metrics.
- Verify packaged dependencies, platform artifacts and CI on final revisions.
- Merge approved work, tag release and publish evidence/known limits.
Gate: a clean machine can reproduce the documented A/V workflow; all release-scope tasks closed
or explicitly capability-gated, with unqualified hardware behavior never labeled passed.

## Execution dependencies
M1 -> M2 -> M3 -> M4 -> M5 -> M5a -> M5b -> M6 -> M7. M6 is complete on all three platforms (2026-12-01); M7 is complete (1.0.0, 2026-12-02).
Jon's 2026-10-31 override requires **one task at a time**: no concurrent
implementation/review/validation workstreams. Finish and validate the current
task, then immediately take the next ready task in the current milestone. Proposed soak lengths are release
checks, not claims of already completed testing. No fixed completion dates assigned.
