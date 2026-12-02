# M6 platform and format limits

## Status — 2026-12-01

**M6 is closed on Windows, Linux and Android** (Jon's decisions on the [acceptance review](EVIDENCE_REVIEW_20261201.md), 2026-12-01). The API is frozen at `679fd97376` (`m6-windows-api-freeze-2`). Current status: [STATUS.md](../STATUS.md). These limits ship in FrameLink 1.0.0 (released 2026-12-02) and are listed in its [release notes](../m7/RELEASE_NOTES.md#known-limits).

**2026-11-17 (history):** M6 is **ready for the approved Windows scope** and the Windows API is **frozen at `060c54e4`** (tag `m6-windows-api-freeze`), both recorded by Jon on 2026-11-17. Native BGRA and NV12 1080p60 are supported under a recorded host-scheduling assumption, without a clean 1800 s pass on the final revision. Decoded relay 4K30 stays excluded. M6 for Linux and Android is open and deferred, and M7 is held. Current status and revisions: [STATUS.md](../STATUS.md). The 2026-11-12 Windows scope approval and the closure checklist are in [M6 Windows readiness](M6_WINDOWS_READINESS.md).

Sections below that carry an earlier date describe status at that date.


Status: measured configurations, not universal hardware limits. The current limits are the bulleted entries under *Cross-cutting limits and owners* and later sections; the tables are historical.

## Historical campaigns — not current advertised support

The older table below is historical. The approved readiness matrix above supersedes any broad pass interpretation, particularly native BGRA1080.

All target rows refer to 1920x1080 at60fps and3840x2160 at30fps, two transport slots, one unread frame, one output buffer, zero added playback latency, unsynchronized measurement appsinks. Frozen17/34ms arrival diagnostics are not isolated-hop budgets. Physical scanout and audio-device output are excluded.

| Platform | Format / consumer | Both target profiles | Evidence / remaining work |
|---|---|---|---|
| Windows | BGRA / native | 1800s counts,timing,steady resource gates pass | PRIMARY_RESULTS.md; lifecycle growth still fails |
| Windows | NV12 / native | 1800s selected captures pass | Historical159ms stall unresolved; no clean-repeat waiver |
| Windows | BGRA / CPU | 1800s counts,timing,steady resource gates pass | Bounded output-cache fix; final integrated rerun pending |
| Windows | NV12 / CPU | 1800s counts,timing,steady resource gates pass | Same acceptance exclusions |
| Linux | BGRA / native | 1800s counts,timing,steady resource gates pass | Native allocation wrapping; producer still uploads |
| Linux | NV12 / native | 1800s counts,timing,steady resource gates pass | Same producer-copy distinction |
| Linux | BGRA / CPU | Target throughput fails | 5s captures8/300 and11/150 delivered; M6.8 repair |
| Linux | NV12 / CPU | Target throughput fails | 5s captures23/300 and5/150; zero-fill/readcopy231/1148ms; M6.8 |
| Android | RGBA / native | 1800s counts,timing,steady resource gates pass | Exact-layout AHB wrapping; not native zero-copy producer proof |
| Android | NV12 / native | Unsupported exact native layout | Opaque YUV is not NV12 bytes; explicit rejection retained |
| Android | BGRA / native | Unsupported exact native layout | No false NV12/RGBA aliasing inferred |
| Android | NV12 / CPU | Target throughput fails after normalization repair | 10s599/600 and295/300; late arrivals; M6.8 |
| Android | RGBA/BGRA / CPU | Not target-rate qualified by this campaign | No inferred pass from portable pixel tests |
| All | RGB10 or other format/rate combinations | Not target-rate qualified by this campaign | Functional format tests are not throughput evidence |

See [primary results](PRIMARY_RESULTS.md), [software costs](cost/STAGE_COSTS.md), and [controlled stalls](cost/stall-signatures/README.md). All failures remain retained, including failed unsupported-layout attempts. No maximum sustainable rate is inferred from a failed target or short successful control.

## Negotiated shared-CPU path — separate qualification status

The older Windows CPU rows above refer to the native transport/readback path; they do not qualify the newer negotiated shared-CPU allocator path. Its independent results are:

| Candidate / format | 1080p60 | 4K30 |
| --- | --- | --- |
| BGRA shared CPU | **1800s pass at461584b**,108000video/86400000PCM, zero17ms misses; [evidence](cpu-path/windows-cpu-bgra1080p60-461584b/README.md) | **1800s pass at461584b**,54000video/86400000PCM, zero34ms misses, resource gates met; [evidence](cpu-path/windows-cpu-bgra4k30-461584b/README.md) |
| NV12 shared CPU | **1800s pass at461584b**,108000video/86400000PCM, zero17ms misses, resource slopes within gates; [evidence](cpu-path/windows-cpu-nv12-1080p60-461584b/README.md) | **1800s pass at461584b**,54000video/86400000PCM, zero34ms misses; [evidence](cpu-path/windows-cpu-nv12-4k30-461584b/README.md) |

These are transport arrival/accounting/resource results, not physical playback, native identity, or a waiver of earlier native-path failures. Source production code remains461584b; later evidence commits do not change its binaries.

## Cross-cutting limits and owners

- Windows repeated lifecycle growth exceeds16KB/cycle despite steady-state64KB/min passes. Device-lifetime integration/measurement: Evelyn; product acceptance: Jon. See lifecycle/WINDOWS_DEVICE_LIFETIME.md.
- Original Windows native NV124K30 stall remains unresolved. Source/post-push controls localize its first delay after measured source push, not to a specific GPU/driver/queue component. Evelyn resumes causal attribution with M6.6 joined evidence.
- Linux/Android controlled native GPU-delay injection unavailable (skip77); ordinary completion/death checks are not equivalent. M6.4 retains this gap.
  2026-11-25: a real GPU workload ahead of the read now holds the native fence about 300 ms on both hosts, and the lease stays BUSY until it signals ([record](fault-coverage/egl-gpu-busy/README.md)). The delay is calibrated GPU work, not a host-controlled gate; closing the gap is Jon's decision.
- Legacy Windows renderer evidence uses100ms scheduling and hidden/no-active-display fixture.300 unique presentation submissions and zero-loss traces are not physical presentation or current primary renderer qualification. M6.9d remains open.
- **Windows native 4K30 drops a few counted frames under a 200 ms producer burst (decision 14, Jon 2026-12-01).** With producer credit the producer waits for the consumer to take each frame; at 4K a back-to-back burst makes it wait past `buffer-wait-ms` (5 ms). In the requalification's pass 2, 9 of 10 bursts dropped 3 frames each, counted and marked, with recovery inside its limit (4 frames against 9). Recorded as a limit, not a pass ([record](windows-requal-d14/README.md)).
- **Windows 1080p60 under the host-scheduling assumption (Jon 2026-11-17, kept 2026-12-01).** In decision 14 native BGRA 1080p60 failed its 1800 s run in all three runs, each on one event (a 76 ms receiver stall; one late audio packet while a game ran on the host; the test source waking 17.7 ms late), and in pass 2 both shared-CPU 1080p60 cells had one video miss each in 108,000. No host event explains them; the other cells passed every time. 1080p60 stays supported under the assumption, with these failures standing.
- **Android CPU receiver at 4K30 drops one counted frame under bursts (decision 16, Jon 2026-11-30).** With producer credit and the copy hint, recovery is within its limits, but a 4K copy-out takes longer than the producer's 5 ms `buffer-wait-ms`: a 5 ms producer burst or a 50/200 ms audio stall loses one frame, counted (`ring-full-drops`) and marked to the consumer (13/15 runs; 359/360 frames). Recorded as this cell's limit, not a pass ([record](fault-coverage/remaining-cells/b1-f1c78089/README.md)).
- CPU/GPU/isolated-hop product budgets and public overload default remain unresolved. No retrospective threshold adjustment. M6.6 must measure trace overhead and per-boundary identities; M6.7/9 require exact final integrated revision validation.

Final native a50841a two-hop cells: NV121080, NV124K and BGRA4K duration pass; BGRA1080 duration failed around695s (supported since 2026-11-17 by Jon's decision; see below). Older table passes retain historical scope and do not waive that failure. See LOW_LATENCY_PLAN.md for exact archives and unresolved cause.

**2026-11-17:** on the final revision `060c54e4`, native NV12 1080p60 also failed its 1800 s run (about 1298.7 s) with the same late-wake signature, while shared CPU 4/4 and native 4K30 2/2 passed ([results](windows-final-duration-060c54e4/README.md)). Jon approved native 1080p60 (NV12 and BGRA) as supported under a host-scheduling assumption, with diagnosis deferred; both failures stay recorded.

## Shared-CPU lifecycle completion — November12/13

All8format/target/persistent-role100x5s production lifecycle cells pass original warm resource limits. [Summary and exclusions](cpu-path/windows-cpu-lifecycle-summary/README.md). Native growth failures are not changed; no unlimited-rate reconnect claim.
- **Android native relay RGBA 1080p60 is not qualified (Jon, 2026-12-01).** Its 1800 s cell at `0e8da988` failed zero-loss on one late audio block (17.80 ms against 17 ms): the relay process's PCM path stalled about 12 ms once in 30 minutes, video unaffected; the cause is not established ([evidence](android-native-relay-rate-0e8da98/README.md)). Android relay RGBA and NV12 1080p30 and NV12 1080p60 pass 1800 s. The relay cells stay on their recorded revision.
- **Linux GPU-staged CPU receiver: consumer memory steps (M6.8 8c, Jon 2026-12-01).** The BGRA 1080p60 and 4K30 1800 s cells have no misses and deliver every frame. On `679fd97376` their consumer RSS grows in a few 1–3.5 MB steps (227.16, 65.66 and 64.66 kB/min against the 64 kB/min gate), and the cause is not established ([record](m62e-679fd97376/README.md), [steps](fault-coverage/remaining-cells/rss-growth/README.md)). NV12 is not supported by GPU staging. Recorded as a limit, not a pass.
- **Android CPU receiver: a few late frames over 30 minutes (M6.8 8c, Jon 2026-12-01).** On `679fd97376` the RGBA 1080p60 and 4K30 1800 s cells deliver every frame, with 3 arrivals each over the frame period (max 35.47 and 49.44 ms). The producer was on time, so the lateness is on the receiving side ([record](m62e-679fd97376/README.md)). Recorded as a limit, not a pass.
- **Android shared-CPU BGRA 4K30: one late frame in 30 minutes (Jon 2026-12-01).** On `679fd97376` one video arrival of 35.07 ms against 34 ms in 54,000 frames; every frame and all PCM delivered, resources flat; unattributed ([record](9e-679fd97376/README.md#shared-cpu-1800-s-cells-2026-12-01-2222-utc-about-2-h)). The other Android and Linux shared-CPU cells had none. Recorded as a limit, not a pass.
