# M7.1 Windows check on the qualification host (2026-12-01)

Driver: [`m7-install-check.ps1`](m7-install-check.ps1), run under the validation mutex. Each run:
1. builds the revision from a fresh clone of a branch bundle with `cmake --preset ci`;
2. checks the exports;
3. runs `install_consumer`;
4. runs the whole suite (`ctest --test-dir build`, serial).

Logs: `check-<rev>.txt` and `suite-<rev>.log`, CTest's `LastTest.log`. Every failure stands.

| Revision | Change | Build, exports | `install_consumer` | Suite |
|---|---|---|---|---|
| `16ab2d08` | 1.0.0 and the full install | exit 0; 89/50/2 match `windows.txt` | **fail**: `framelink_session_transport.h` cannot include `framelink_shared_cpu_channel.h`, which the install dropped | **199/201**: `install_consumer` (above) and **`m5_consumer_drain`** (below); `vulkan_nv12-slots` skipped (Linux only) |
| `f0429ec1` | Windows header list fixed (`95392a78`); consumer run environment fixed | exit 0; exports match | **pass** | **200/201**: **`read_lease_d3d11_producer_death`** (below); `m5_consumer_drain` passed |

Hosted CI (PR #49) at `f0429ec1` passes on Linux and Windows, including `install_consumer`. The run at `95392a78` failed on Windows because the consumer could not start: its `PATH` was split at semicolons. `f0429ec1` fixes that.

Neither failure is in code that M7 changed. On Windows, M7 changes only the version string and the install rules.

## `m5_consumer_drain` at `16ab2d08`

In the `restart` case (700 ms preroll delay), the BGRA consumer received 91 of 100 frames. Nine frames between 220 and 440 ms were missing (`suite-16ab2d08.log`). The test passed in the next run and in decision 14 (200/200). On Linux it is known to fail under `ctest -j`, but this run was serial. Not attributed.

## `read_lease_d3d11_producer_death` at `f0429ec1`

`line 112: v[0]==17&&v[1]==91&&v[2]==203&&v[3]==255` (0.41 s). After the producer process died, the consumer read pixels other than the ones the producer wrote. This is the same intermittent failure recorded at `c485ea4` ([record](../../m6/windows-suite-c485ea4/README.md)): 2 failures in about 133 ctest runs, 0 in 800 direct runs.

The hypothesis is not established: when the producer dies right after its flush, Windows completes the pending ready-fence signal without the upload copy having finished. The consumer would then accept a "ready" frame with incomplete contents.

Jon chose **decision 3 A** on 2026-11-26: a test-only diagnostic build that prints the pixels read and the ready-fence state, run under ctest repeats on this host, with any fix going back to Jon. **That diagnostic was never built, and the M6 acceptance review did not list it as open.** See the [correction](../../m6/EVIDENCE_REVIEW_20261201.md#correction-2026-12-01-decision-3-was-not-carried-out).
