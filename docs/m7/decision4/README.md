# Decision 4: `gst_native_producer_win` time limit and progress (2026-12-02)

Jon chose A on 2026-11-26 ([decision](../../m6/decisions-20261126.md)): raise the test's CTest limit from 20 s to 60 s and print a progress line per sub-case. It was not carried out in M6 ([correction](../../m6/EVIDENCE_REVIEW_20261201.md#correction-2026-12-01-decision-3-was-not-carried-out)); the test took 18.7–19.5 s at `c485ea4`, close to the old limit. Jon put it into M7.2.

**Change** (`43ef54f9`): `CMakeLists.txt` sets `TIMEOUT 60`. `test/fl_gst_native_producer_win.cpp` runs each of its 22 sub-cases through a helper that prints, flushed, `progress N <name>: <ms> (total <ms>)` when the sub-case completes. If the test ever reaches the limit, the last line shows how far it got. The sub-cases and their order are unchanged.

**Check on the Windows qualification host** (`9060fb43`, driver [`d4-check.ps1`](d4-check.ps1), [log](run-9060fb43.log)):

| Check | Result |
|---|---|
| Clean build, exports | exit 0; 90/50/2 match `windows.txt` |
| `gst_native_producer_win` ×5 | **5/5 pass**, 18.17–18.55 s against the new 60 s limit; all 22 progress lines printed in each run |
| Full suite | **202/202** (`vulkan_nv12-slots` skipped: Linux only) |

Where the time goes (run 1, [full listing](progress-run1.txt)): the four A/V groups take 3.1 s, 3.2 s, 4.5 s and 1.5 s ×3. Every other sub-case takes under 0.5 s.
