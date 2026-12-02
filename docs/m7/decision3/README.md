# Decision 3 (A): the Windows `read_lease_d3d11_producer_death` failure, diagnosed (2026-12-02)

Jon chose A on 2026-11-26 ([decision](../../m6/decisions-20261126.md)). It was not carried out until M7 ([correction](../../m6/EVIDENCE_REVIEW_20261201.md#correction-2026-12-01-decision-3-was-not-carried-out)). On 2026-12-01 Jon chose to pause M7 for it.

**Diagnostic build.** Revision `fe34ddd9` plus [`ready-fence-diag.patch`](ready-fence-diag.patch), built with `FL_DIAG_READY_FENCE` on the Windows qualification host. On a pixel mismatch the test prints:
- the number of wrong pixels and their values;
- the frame's ready value;
- whether the producer had exited when the frame was acquired;
- the ready fence's completed value when FrameLink accepted the frame.

The patch is in the diagnostic build only; FrameLink's source is unchanged. Drivers: [`d3-diag.ps1`](d3-diag.ps1) and [`d3-suite.ps1`](d3-suite.ps1).

| Run | Result |
|---|---|
| The test alone under `ctest --repeat until-fail:1000`, 3 series | **3000/3000 pass** ([`diag-run.txt`](diag-run.txt)) |
| Tests 1–22 in suite order (as in both suite failures), repeated until the test fails | **Failed in set 278** ([`suite-order-run.txt`](suite-order-run.txt), [`set-278.log`](set-278.log)) |

**What failed in set 278:**

```
decision 3: 2048 of 2048 pixels wrong, first at (0,0); frame ready value 1; producer exited at acquire: no; producer exit code now: 99
decision 3: value 0x00000000 (bytes 0..3) x 2048
decision 3: ready fence completed value at acquire 0xffffffffffffffff (UINT64_MAX = a device holding it is gone)
```

## Finding

**FrameLink delivered a frame that the producer never wrote, as a valid frame.** The producer writes its pixels into a CPU-mapped slot, submits (unmap queues the upload, then signals the ready fence and flushes), and kills its own process straight away.

In the failing run, the producer's device went away before its GPU work ran:
- the shared ready fence read `UINT64_MAX`;
- the process had not finished exiting at acquire; it later exited with code 99, as the test intends;
- the upload never reached the slot, which is all zeros.

`flAcquireFrame` accepts a frame when the fence's completed value is at or above the frame's ready value, so `UINT64_MAX` counts as ready. Decision 13 already established that a shared fence reads `UINT64_MAX` on Windows when the peer process dies ([record](../../m6/device-loss-d13/README.md)). It kept that path as "ready" so as not to report the peer's death as device loss.

**Scope:**
- Windows consumers that do not use `FL_GPU_SYNC`, where FrameLink checks the ready fence on the CPU at acquire.
- Frames that were submitted but whose GPU work had not run when the producer died.
- `FL_GPU_SYNC` consumers wait on the fence on their own GPU queue; whether `UINT64_MAX` releases that wait with the same contents was not tested.
- Linux and Android have their own producer-death tests (`read_lease_egl_producer_death` and the fault campaigns), which have not shown this.

**Earlier record:**
- Two failures in suite runs, at `c485ea4` and `f0429ec1`. At `c485ea4` the pixels were not captured.
- One failure in about 133 ctest repeats.
- 0 failures in 800 direct runs.
- Now 0 failures in 3000 isolated repeats, and 1 failure in 278 suite-order sets.

What makes it more likely after the earlier tests is not established. A plausible factor is GPU scheduling load from the preceding D3D11 tests, which delays the producer's upload past its own death.

The failure stands. A fix changes Windows product behaviour, which goes to Jon.

## Fix check: `9c8c856e` (Jon chose to fix, and to check the `FL_GPU_SYNC` path too, 2026-12-02)

**Fix.** With our own device alive, a ready fence reading `UINT64_MAX` means the producer's device is gone. `flAcquireFrame` now refuses that producer's pending frames with `FL_DISCONNECTED`, in every sync mode, instead of treating `UINT64_MAX` as ready. Device loss is still only our own removed device (decision 13).

**Tests.**
- `read_lease_d3d11_producer_death` accepts the right pixels or a refused frame, never wrong pixels.
- New `read_lease_d3d11_producer_death_gpu_sync`: the same death with an `FL_GPU_SYNC` consumer, which waits on the ready fence on its own queue.

Driver: [`d3-fix.ps1`](d3-fix.ps1); output: [`fix-9c8c856e/`](fix-9c8c856e/).

| Check | Result |
|---|---|
| Build, exports | exit 0; 89/50/2 match `windows.txt` |
| 300 sets of tests 1–24 in suite order, all run | **`read_lease_d3d11_producer_death`: 0 failures in 300** (before the fix: failed in set 278). **`read_lease_d3d11_producer_death_gpu_sync`: 2 failures in 300** (sets 108, 214). **`device_owner_win`: 1 failure** (set 182, below) |
| Outcomes, counted per set | A frame was refused in 290 sets (the message is the same in both death tests). The `FL_GPU_SYNC` frame was complete in 53 sets. Because 53 + 2 + its refusals = 300, the `FL_GPU_SYNC` test refused 245 times; the CPU-side test refused in at least 45 sets. Passing sets' logs were not kept, so the exact split is not known |
| Death tests decision 13 relies on, ×3 | `read_lease_d3d11_producer_death`, `…_gpu_sync`, `gst_relay_downstream_death_win`, `gst_av_bench_fault_producer_kill`: **12/12** |
| Native 1080p60 fault cells, declared set ×5 | BGRA **75/75**, NV12 **75/75** |
| Full suite | **202/202** (`vulkan_nv12-slots` skipped: Linux only) |

**`FL_GPU_SYNC` (sets 108 and 214):**

```
decision 3 (FL_GPU_SYNC): 2048 of 2048 pixels wrong (first 0x00000000); frame ready value 1; ready fence after the wait 0xffffffffffffffff; producer exited at acquire: no
```

The producer was alive at acquire, so the frame was handed out as `FL_GPU_SYNC` does: before it is ready, for the consumer to wait on. The producer then died before its upload ran. Its device going away set the shared fence to `UINT64_MAX`, which released the consumer's own GPU wait on a frame that was never written. FrameLink does not take part in that wait, so the acquire-time fix cannot cover it. This goes back to Jon.

**Cost of the fix.** Most of the refused frames would have been correct: before the fix, the test passed 3000 of 3000 times in isolation, with these frames delivered. When the fence reads `UINT64_MAX`, a finished frame cannot be told from an unfinished one, so both are refused. Jon accepted this cost.

**`device_owner_win` (set 182), unrelated to this change:** at `line 30`, re-creating a channel with the name of one just closed, while a pool snapshot of it is still held, returned something other than the expected `FL_BUSY`. It failed once in 300 sets and passed in the full suite. No earlier failure of this test is on record. It stands and is not attributed.

## Fix check: `31f38fbd` (`flFrameConfirmed`, 2026-12-02)

Jon chose "contract + helper" for `FL_GPU_SYNC`. `flFrameConfirmed(channel, frame)` tells a consumer whether the frame it holds was really written. An `FL_GPU_SYNC` consumer calls it once its own reads of the frame have completed and discards the frame unless it returns `FL_OK`. On Windows it returns `FL_DISCONNECTED` when the ready fence reads `UINT64_MAX`. Vulkan has the wrapper `flVkFrameConfirmed`. `read_lease_d3d11_producer_death_gpu_sync` now calls it and never accepts wrong pixels. `device_owner_win` prints the actual result if it fails again (Jon chose to diagnose it like decision 3).

Linux and Android implement it from the frame's sync fd. They were checked in their suites: Linux **207/207** (1 skip: `read_lease_egl_delayed_completion`); Android **153/155** (2 platform skips).

Driver: [`d3-fix.ps1`](d3-fix.ps1); output: [`fix-31f38fbd/run.log`](fix-31f38fbd/run.log).

| Check | Result |
|---|---|
| Build, exports | exit 0; 90/50/2 match `windows.txt` (adds `flFrameConfirmed`) |
| 300 sets of tests 1–24 in suite order, all run | **0 failures of any test.** `read_lease_d3d11_producer_death` 0, `read_lease_d3d11_producer_death_gpu_sync` 0, `device_owner_win` 0 (so it gave no diagnostic) |
| Outcomes, counted per set | `flFrameConfirmed` refused the `FL_GPU_SYNC` frame in **36** sets; that frame was complete in 1 set. A frame was refused at acquire in 298 sets (the message is the same in both death tests) |
| Death tests, ×3 | **12/12** |
| Native 1080p60 fault cells, declared set ×5 | BGRA **75/75**, NV12 **75/75** |
| Full suite | **201/202: `m4_source_drift` failed** ([log](fix-31f38fbd/suite-m4_source_drift.log)); `vulkan_nv12-slots` skipped (Linux only) |

**`m4_source_drift` failure.** The consumer reported `audio playout budget exhausted` with 3 late audio blocks and 391 ms arrival drift. The producer then failed to send to the closed consumer. The test does not touch the read-lease or fence paths that changed here. It failed once before in a full Windows suite (M6, [android-native-relay](../../m6/android-native-relay/README.md)) and passed in the 9c8c856e full suite. It stands and is not attributed. It was not repeated.

**Before and after `flFrameConfirmed`.** At `9c8c856e`, the `FL_GPU_SYNC` consumer received 2 unwritten frames in 300 sets. At `31f38fbd`, 0 in 300, with 36 caught by `flFrameConfirmed`. The `FL_GPU_SYNC` frame was complete in 1 set, against 53 before: when the fence reads `UINT64_MAX`, a finished frame cannot be told from an unfinished one, so `flFrameConfirmed` refuses both. This is the same cost Jon accepted for the acquire-time fix.
