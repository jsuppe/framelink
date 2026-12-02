# M7: release and handoff (FrameLink 1.0.0)

Started 2026-12-01 by Jon; **done 2026-12-02 with the 1.0.0 release** (tag `v1.0.0` on `edd46154`). Branch: `feature/m7-release` (PR #49, merged), from `master` at `9f63fef9`, the merge of PRs #47 and #48. Those PRs merged the M6 work, which is closed on all three platforms ([acceptance review](../m6/EVIDENCE_REVIEW_20261201.md)).

## Decisions

| Date | Decision (Jon) | What it means |
|---|---|---|
| 2026-11-27 | Decision 17: A2, B1, C1, D1 ([record](../m6/decisions-20261126.md#decision-17-what-10-includes-and-how-it-ships-2026-11-27)) | Windows, Linux and Android are all in 1.0, each advertising only what it has qualified. Every M6 item closes first (done). 1.0 is a source release: a tag, release notes, the capability matrix and the evidence, with no prebuilt binaries. FrameLink ships alone; vkrender stays a separate consumer. |
| 2026-12-01 | Start M7 | M6 PRs #47 and #48 are merged into `master` first, and all M7 work goes on `feature/m7-release`. |
| 2026-12-01 | Version **1.0.0**, `FL_VERSION` stays **6** | The CMake project and library version becomes 1.0.0, and the tag is `v1.0.0` at M7.4. The wire and API stay as frozen at `679fd97376`, so 1.0.0 peers interoperate with `FL_VERSION` 6 peers (vkrender and vkrender-airplay pins). On Linux the shared library's soname becomes `libframelink.so.1` (it was `libframelink.so.0.1.0`). |
| 2026-12-01 | Full install with `find_package` | `cmake --install` ships all libraries, the plugin, every public header, a CMake package and pkg-config files on all three platforms. It is checked by the `install_consumer` test in hosted CI. Not chosen: source-tree use only; an install without package files. |

## Tasks (one at a time, in order)

- [x] **7.1 API and version review.** Done: version 1.0.0, full install, [COMPATIBILITY.md](COMPATIBILITY.md), [REQUIREMENTS_TESTS.md](REQUIREMENTS_TESTS.md), the [capability matrix](../CAPABILITY_MATRIX.md).
  - The version set to 1.0.0.
  - Compatibility and migration notes: from pre-1.0 revisions and from the first freeze `060c54e4` to `679fd97376`.
  - A requirements-to-tests matrix: each advertised capability, the tests and evidence that qualify it, and the platform scope.
  - The release capability scope: the capability matrix that the release notes carry, taken from the [acceptance review](../m6/EVIDENCE_REVIEW_20261201.md) and [PLATFORM_LIMITS.md](../m6/PLATFORM_LIMITS.md).
- [x] **7.2 Integration package.** Done 2026-12-02:
  - **Examples in the primary profile.** Jon chose to extend the example: `framelink_gst_av --profile primary`, with the test `gst_av_example_primary` passing on Windows, Linux and Android ([results](examples/README.md)).
  - **Decoder and relay paths.** Jon chose no new examples: the guide gives the commands of the qualification programs as the reference ([guide](../GUIDE.md#decoder-and-relay-paths-the-reference-commands)). The Windows D3D decoder example stays.
  - **Guides.** The [integration guide](../GUIDE.md) covers choosing a path, invocation per platform, deployment, sizing, diagnostics and troubleshooting.
  - **Sample audit.** `samples/README.md` and `samples/GST_AV_EXAMPLE.md` were corrected against 1.0 behaviour.
  - **Decision 4.** [Record](decision4/README.md).
  - **Decision 7.** [Record](sink-hold/README.md).
  - **Also:** the `m4_source_drift` diagnosis and the eager producer open ([record](source-drift/README.md)).
  - **Suites at the end:** Windows 203/203, Linux 208/208, Android 153/155 (platform skips only).
- [x] **7.3 Clean-install validation** Done 2026-12-02: all three platforms pass from a clean checkout after docs fixes ([record](clean-install/README.md)). (decision 17 C1: a build and run from source). Hosts (Jon, 2026-12-02): Linux in a fresh Ubuntu 26.04 container with the GPU passed through; Android built in a fresh container, tested on the tablet; Windows a fresh clone on the qualification host plus the hosted `windows-2025` CI runner. Record: [clean-install/](clean-install/README.md).
  - On each platform, from a clean checkout of the release candidate on a host with only the documented dependencies: configure, build, run the suite and run the documented A/V example.
  - Every step that is missing from the docs is fixed in the docs.
- [x] **7.4 Final release gate.** Done 2026-12-02, with Jon's approval:
  - Hosted CI passed on the final branch revision `35fec007` and on the merge commit.
  - PR #49 was merged into `master` as `edd46154`.
  - The annotated tag `v1.0.0` is on `edd46154`.
  - The [GitHub release "FrameLink 1.0.0"](https://github.com/jsuppe/framelink/releases/tag/v1.0.0) is published, source only. Its text is the [release notes](RELEASE_NOTES.md), which include the capability scope, the known limits and links to the evidence.

## Decision 3 (found 2026-12-01, fixed 2026-12-02)

During the M7.1 Windows check, the intermittent `read_lease_d3d11_producer_death` failure recurred ([record](windows-check/README.md)). Its decision 3 diagnostic was never carried out, and the M6 acceptance review missed it. Decisions 4 (the `gst_native_producer_win` time limit) and 7 (the measured sink note) were not carried out either ([correction](../m6/EVIDENCE_REVIEW_20261201.md#correction-2026-12-01-decision-3-was-not-carried-out)).

Jon paused M7 for it, and chose to fix it, to cover `FL_GPU_SYNC`, and to add `flFrameConfirmed`. The diagnosis, the fix and its checks are in [decision3/](decision3/README.md). At `31f38fbd`: Windows 0 failures of either death test in 300 suite-order sets; Linux 207/207; Android 153/155 (2 platform skips). Decisions 4 and 7 go into 7.2 (Jon, 2026-12-01).

## Rules carried over

- A failure stands and is recorded; no repeat replaces it.
- Every platform advertises only what it qualified.
- Product changes are kept to what the release needs. Any change to the frozen API, the wire protocol, or Windows behaviour goes to Jon first.
- No local paths or host names in commits (`tools/check_local_identity.py`).
