# M7.3: clean-install validation (2026-12-02)

Decision 17 C1 requires that FrameLink builds and runs from a clean checkout, on a host with only the documented dependencies. Each step follows [INSTALL.md](../../INSTALL.md) and the [integration guide](../../GUIDE.md) as written. Anything missing from them was fixed in the docs and the run repeated. Failed runs are kept.

**Hosts (Jon, 2026-12-02):**
- **Linux:** a fresh `ubuntu:26.04` container on the Linux qualification host, with the RTX 3090 passed through.
- **Android:** built in a fresh `ubuntu:26.04` container, then tested on the qualification tablet.
- **Windows:** a fresh clone on the Windows qualification host, plus hosted CI's `windows-2025` runner, which installs GStreamer and builds from nothing on every push.

| Platform | Run | Result |
|---|---|---|
| Linux | 1, `a2e1931c` ([log](linux-a2e1931c/run.log)) | Build, full suite **208/208**, install, `gst-inspect` and the guide's example (NV12 1080p60: 600/600 frames, 480000/480000 samples) pass. Two problems in the docs. The documented `apt` line lacked the compiler, CMake, git and python3, which had to be added. It also lacked `gstreamer1.0-plugins-ugly`, so `gst_relay_decoder_linux` skipped for want of `x264enc` |
| Linux | 2, `9d3ffe2f` ([log](linux-9d3ffe2f/run.log)) | With the corrected `apt` line: `ctest --preset ci` **42/42**, full suite **208/208** (only `read_lease_egl_delayed_completion` skips, as on the dev host), install, `gst-inspect` and the example pass (delivery at most 11.3 ms) |
| Windows | 1, `7539ecdd` ([log](windows-7539ecdd/run.log)) | **Failed.** Build, install, `gst-inspect` and the example pass: their instructions set `PATH`. But `ctest --preset ci` gave 26/42 and the full suite 92/203. The tests exit `0xC00004BC` because GStreamer's `bin` is not on `PATH`. The installers do not add it, and `INSTALL.md` did not say to |
| Windows | 2, `3be0f373` ([log](windows-3be0f373-script-error/run.log)) | **Failed on a driver error.** The driver set `PATH` inside one `cmd` line, where `%PATH%` expands before `vcvars64.bat` runs, so it lost `ninja`. Not a docs finding |
| Windows | 3, `dccfd981` ([log](windows-dccfd981/run.log)) | With the `PATH` step `INSTALL.md` now documents: `ctest --preset ci` **42/42**, full suite **203/203** (`vulkan_nv12-slots` is Linux only), install, `gst-inspect` and the guide's example (600/600 frames, 480000/480000 samples, delivery at most 5.7 ms) pass. Built against GStreamer 1.26.11, the version the installer variable points at |
| Windows, hosted CI | `97c1d679`, run 46970993180 | Installs GStreamer 1.26.11 and builds from nothing; GPU-free suite and `install_consumer` pass. Hosted CI failed earlier in M7 (the `install_consumer` environment, fixed at `f0429ec1`) and has passed on every commit since |
| Android | `97c1d679` ([build](android-97c1d679/build.log), [device suite](android-97c1d679/device-suite.log), [example](android-97c1d679/guide-example.txt)) | Build and install pass in a fresh container. **Device suite 153/155** (2 platform skips). The guide's Android example passes (RGBA, 300/300 frames, 480000/480000 samples). Docs gap: `INSTALL.md` named the NDK (r28) and "GStreamer for Android" but not where to get them or which GStreamer version. Both were fetched from their official sources (NDK r28c, GStreamer 1.24.13). Building also needed git, python3, curl, unzip and xz-utils |

**Docs fixed:**
- **[INSTALL.md](../../INSTALL.md), Ubuntu packages:** the complete `apt` line, with what `python3` and `plugins-ugly` are for and how to pass the GPU into a container.
- **INSTALL.md, Windows:** where to get the MSIs, and putting `%GSTREAMER_1_0_ROOT_MSVC_X86_64%bin` on `PATH` before running anything, with the symptom when it is missing.
- **INSTALL.md, Android:** the NDK and GStreamer versions and download sources, and what the host needs to run device tests.
- **Hard-coded GStreamer paths:** the guide, `samples/GST_AV_EXAMPLE.md` and `samples/D3D_DECODER.md` used `C:\Program Files\gstreamer\1.0\msvc_x86_64\bin`. They now use the installer variable. On the Windows qualification host that hard-coded path is a different GStreamer (1.28.0) from the one the variable points at (1.26.11).

**Host notes.** The Windows qualification host has two GStreamer installs: 1.28.0 at the top level and 1.26.11 nested inside it, which the installer variable names. Qualification runs before M7.3 built against 1.28.0; this run used 1.26.11. Both pass the full suite.
