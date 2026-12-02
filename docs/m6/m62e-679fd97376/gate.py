#!/usr/bin/env python3
"""M6.2b budget (Jon, 2026-12-01), applied to one 1800 s cell.

Gated: zero video and audio arrivals over the frame period (the cell's
--arrival-budget-ms, 17 ms at 60 fps, 34 ms at 30 fps); complete video and PCM
counts; the exact A/V offset (one constant PTS mapping for video and audio,
tools/m6_raw_timing.py); consumer and producer memory slope <= 64 kB/min,
handle slope <= 1.0/min, thread slope <= 0.5/min. Reported, not gated: arrival
p50/p95/p99/max, CPU.
   gate.py OUT_DIR CELL [--expected FRAMES] -> JSON on stdout, exit 0 pass / 1 fail
"""
import json, os, subprocess, sys

def summary(path):
    d = {}
    for line in open(path, encoding="utf-8", errors="replace"):
        if "=" in line:
            k, v = line.rstrip("\n").split("=", 1)
            d[k] = v
    return d

def num(s):
    return float(s.split()[0]) if s else float("nan")

def main():
    out, cell = sys.argv[1], sys.argv[2]
    s = summary(os.path.join(out, cell + ".summary.txt"))
    frames, samples = int(s.get("expected.frames", 0)), int(s.get("expected.samples", 0))
    budget = float(s.get("arrival.budget_ms", "nan"))
    checks = {}
    checks["complete"] = s.get("complete") == "yes"
    checks["video_counts"] = s.get("consumer.frames") == str(frames) and frames > 0
    checks["pcm_counts"] = s.get("consumer.samples") == str(samples) and samples > 0 and s.get("consumer.audio.contiguous") == "yes"
    checks["video_arrival_misses_0"] = s.get("consumer.video.deadline_misses", "").startswith("0/")
    checks["audio_arrival_misses_0"] = s.get("consumer.audio.deadline_misses", "").startswith("0/")
    for side in ("consumer", "producer"):
        checks[side + "_mem_slope_le_64"] = num(s.get(side + ".mem.slope.kb_per_min")) <= 64
        checks[side + "_handle_slope_le_1"] = num(s.get(side + ".handles.slope.per_min")) <= 1.0
        checks[side + "_thread_slope_le_0.5"] = num(s.get(side + ".threads.slope.per_min")) <= 0.5
    base = os.path.join(out, cell)
    tool = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "tools", "m6_raw_timing.py")
    r = subprocess.run([sys.executable, tool, base + "-producer.txt.push.csv", base + "-consumer.txt.video.csv",
                        "--expected", str(frames), "--budget-ms", str(budget),
                        "--audio", base + "-consumer.txt.audio.csv", "--expected-audio-blocks", str(samples // 480),
                        "--producer-audio", base + "-producer.txt.audio-push.csv"],
                       capture_output=True, text=True)
    timing = None
    try:
        timing = json.loads(r.stdout)
    except ValueError:
        pass
    checks["exact_av_offset"] = bool(timing and "av_mapping" in timing)
    verdict = all(checks.values())
    report = {"cell": cell, "pass": verdict, "budget_ms": budget, "checks": checks,
              "timing_error": r.stderr.strip() or None,
              "reported": {"video_arrival_ms": timing and timing.get("arrival_ms"),
                           "audio_arrival_ms": timing and timing.get("audio", {}).get("arrival_ms"),
                           "consumer_cpu_pct": s.get("consumer.cpu.percent"), "producer_cpu_pct": s.get("producer.cpu.percent"),
                           "consumer_mem_slope": s.get("consumer.mem.slope.kb_per_min"), "producer_mem_slope": s.get("producer.mem.slope.kb_per_min")}}
    print(json.dumps(report, indent=1))
    return 0 if verdict else 1

if __name__ == "__main__":
    sys.exit(main())
