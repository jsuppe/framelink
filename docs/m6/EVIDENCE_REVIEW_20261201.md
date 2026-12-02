# M6 acceptance review (M6.7c): all platforms, 2026-12-01 (CLOSED by Jon's decisions)

Revision under review: `679fd97376` (`m6-windows-api-freeze-2`). The product code on PR #48 (`src gst include test samples CMakeLists.txt`) is unchanged since; later commits are docs and evidence only. Scope: decision 17 B1, under which every M6 item closes on every platform before 1.0. This review lists each item per platform with its evidence, the revision it was measured on and its status. It does not rerun anything, and every recorded failure stands.

Hosts: Windows, the qualification host in [M6_WINDOWS_READINESS.md](M6_WINDOWS_READINESS.md) (RTX 5090); Linux, RTX 3090; Android, a Mali-G52 tablet.

Status words: **pass**; **limit** (failure recorded as a platform limit by Jon); **supported** (failure stands, supported by Jon's decision); **kept** (measured on an earlier revision, kept by a scope decision). Rows marked **open** when written are resolved under [Decisions](#decisions-jon-2026-12-01).

## Rows

| Item | Windows | Linux | Android |
|---|---|---|---|
| M6.2 sustained 1800 s, native | 3/4 at `679fd973` ([d14 pass 2](windows-requal-d14/README.md)); BGRA 1080p60 fail, **supported** (host-scheduling assumption) | **pass** 4/4 at `679fd973` ([M6.2e](m62e-679fd97376/README.md)) | **pass** 2/2 at `679fd973` ([M6.2e](m62e-679fd97376/README.md)) |
| M6.2 sustained 1800 s, shared CPU | 2/4 at `679fd973`; one video miss each at 1080p60, **supported** | **pass** 4/4 at `679fd973` ([9e shared-CPU](9e-679fd97376/README.md#shared-cpu-1800-s-cells-2026-12-01-2222-utc-about-2-h)) | 3/4 at `679fd973`; **BGRA 4K30 fail, open**: 1 video arrival of 35.07 ms against 34 ms in 54,000 (same section) |
| M6.2 sustained 1800 s, copy-out receiver (M6.8) | n/a: the negotiated shared-CPU path is the CPU consumer | GPU-staged BGRA 1080p60 and 4K30 **fail on memory** (227.16 / 65.66 and 64.66 kB/min; the open 1–3.5 MB steps), 0 misses; NV12 not supported by staging. **Open** (M6.8) | CPU receiver RGBA 1080p60 and 4K30 **fail**, 3 late frames each (receiving side). **Open** (M6.8) |
| M6.3 lifecycle, 100+ cycles | native owner profile 6/6 + BGRA 1080p60 + held leases at `f4185511`; shared CPU 8 cells by functional equivalence. **Kept** ([readiness](M6_WINDOWS_READINESS.md)); d14 did not rerun lifecycle (see question 3) | **pass** at `679fd973`: native 8/8, shared CPU 8/8, held leases ([9e](9e-679fd97376/README.md)) | **pass** at `679fd973`: native 4/4, shared CPU 8/8, held leases |
| M6.4 faults, declared set ×5 per cell | **pass** at `679fd973`: native 1080p60 2 × 75/75, shared CPU 4 × 70/70; native 4K30 70/75 and 71/75, **limit** (200 ms burst drops) | **pass** at `679fd973`: native 4 × 75/75, GPU-staged 2 × 70/70 | native 2 × 75/75 **pass**; CPU 1080p60 70/70; CPU 4K30 60/70, **limit** (decision 16) |
| M6.4 growth across faults, 100 cycles | **pass** 6/6 at `679fd973` (native owner profile, shared CPU) | **pass** 9/9 at `679fd973` | **pass** 6/6 at `679fd973` |
| M6.4 GPU hang and device loss (decision 13) | **pass** 10/10 at `679fd973` (d14) | `FL_DEVICE_LOST` on context reset; whole-device reset refused by the driver. **Kept** at the decision 13 revision ([record](device-loss-d13/README.md)) | resets invisible to fences, documented (Jon, C). **Kept** |
| M6.4 overload default (D2) | deferred (Jon) | deferred | deferred |
| M6.5 costs and limits (5a, 5b, 5d) | done, **kept** ([STAGE_COSTS](cost/STAGE_COSTS.md), [PLATFORM_LIMITS](PLATFORM_LIMITS.md)) | done, **kept** | done, **kept** |
| M6.5c Windows timing attribution | done (decision 12) | n/a | n/a |
| M6.6a identity through GPU completion and present | **pass** 6/6 at `679fd973` (vkrender `f2a8965`) | **pass** 10/10 at `679fd973` | **pass** set 2 5/5 at `679fd973`; set 1 0/5 under the lock screen stands; 720p60 is the in-APK producer's limit |
| M6.6b trace overhead and loss | done, **kept** ([TRACE_OVERHEAD](observability/TRACE_OVERHEAD.md)) | done, **kept** | done, **kept** |
| M6.7a/7b CI negatives, gate scripts | done | done | done |
| M6.7c integrated suite on the revision | 200/200 (d14) | 206/206 (9e) | 153/155, 2 known skips (9e) |
| M6.9 9a–9c native producer in sessions | qualified (D3D11 two-hop relay) | done, focused checks | done, focused checks |
| M6.9 9d relay qualification and rate | native relay qualified; decoded relay 1080p60 short functional only, 4K30 **not qualified** | 40/40; rate NV12 2/2 pass, BGRA failures attributed to the test receiver (decision 11). **Kept** at `b5c942a`/`0e8da988` | 40/40; rate 3/4; RGBA 1080p60 **limit** (Jon, 2026-12-01). **Kept** at `0e8da988` |
| M6.9 9e affected gates on the final revision | d14 (S1) | **pass** ([9e](9e-679fd97376/README.md)) | **pass**, with the limits above |

"Kept" items rest on 9e's scope decision (Jon, 2026-12-01): only what changed since each gate's evidence was rerun.

## Hosted CI and merge state

- PR #48 (`feature/m6-faults-gpu-busy`) is open, mergeable and green. Its base is PR #47 (`feature/m6-linux-gpu-readback-rate`), which is open and mergeable into `master`. The merge order is Jon's call.
- vkrender PR #25, the renderer used for 6a, is a draft and unmerged. Under decision 17 D1, vkrender stays a separate consumer.

## Questions for Jon

1. **M6.8 8c, which blocks M6 under B1.**
   - Linux GPU-staged: decision 6 C asks for 3 runs per cell under zero misses and 64 kB/min, and for whether the consumer RSS steps are growth. One run per cell at `679fd973` has zero misses but fails memory (227 and about 65 kB/min) on the same 1–3.5 MB steps, whose cause is still open.
   - Android CPU receiver: 3 late frames per 1800 s cell, on the receiving side.
   - The options are: investigate further (the steps; Android receiver scheduling), record them as limits, or narrow the advertised CPU-consumer cells.
2. **Android shared-CPU BGRA 4K30: one late video frame in 54,000** (35.07 ms against 34 ms; all frames and PCM delivered, slopes flat). This is new and unattributed, and the raw files were not pulled from the device. The other three Android cells and all four Linux cells had zero misses.
3. **Windows lifecycle on `f4185511`.** Decision 14 S1 reran "everything once", but its driver ran growth across faults, not the 100/200-cycle lifecycle cells. Either confirm that the 2026-11-17 lifecycle evidence is kept, or rerun it at `679fd973`.

## Decisions: Jon, 2026-12-01

1. **M6.8 8c:** the Linux GPU-staged memory steps and the Android CPU receiver's late frames are recorded as limits ([PLATFORM_LIMITS.md](PLATFORM_LIMITS.md)). The failures stand.
2. **Android shared-CPU BGRA 4K30:** recorded as a limit. The failure stands.
3. **Windows lifecycle:** the `f4185511` evidence is kept.

With these decisions ([record](decisions-20261126.md#m67c-the-acceptance-reviews-open-items-2026-12-01)) every M6 item is closed on every platform as pass, limit, supported or kept. D2 stays deferred. M7 stays held until Jon starts it.

## Correction (2026-12-01): decision 3 was not carried out

This review missed an open item. In decision 3 (2026-11-26, [record](decisions-20261126.md)) Jon chose **A** for the intermittent Windows `read_lease_d3d11_producer_death` failure: a test-only diagnostic build that prints the pixels read and the ready-fence state, run under ctest repeats on the qualification host, with any fix going back to Jon. That diagnostic was never built.

The failure recurred during M7.1 on `f0429ec1` ([record](../m7/windows-check/README.md)), whose Windows runtime code is identical to `679fd97376`. The failing check shows that after the producer process died, the consumer read pixels other than the ones written. If the hypothesis holds, this would mean a frame with incomplete contents delivered as ready. That is a correctness question, not a timing one.

Two smaller decisions from the same record were not carried out either. Every other decision there has its work in the history.
- **Decision 4 (A):** raise `gst_native_producer_win`'s CTest limit from 20 s to 60 s and print a progress line per sub-case. The limit is still 20 s, and the test took 18.7–19.5 s at `c485ea4`.
- **Decision 7 (B):** a measured note in the reference saying which common sinks (`appsink`, `glimagesink`, `waylandsink`, `fakesink`, `autovideosink`) hold the last frame. There is no such note.

The review's statement that every M6 item is closed therefore does not hold for decisions 3, 4 and 7. When to carry them out is Jon's decision.
