#!/usr/bin/env python3
"""Summarise sd-diag.ps1 output: per case, where the time went.

For each case directory (producer.log, consumer.log with FL_DIAG_SOURCE_DRIFT
lines) prints the worst producer wake lag and push time, the worst audio
transit (consumer arrival minus the producer's push of the same frame, both on
the system monotonic clock) and the worst lateness against the due time.
Usage: analyse.py OUTPUT_DIR [--all]
"""
import json, pathlib, sys

def events(path):
    out = []
    if not path.exists():
        return out
    for line in path.read_text(errors='replace').splitlines():
        if line.startswith('{'):
            try:
                out.append(json.loads(line))
            except ValueError:
                pass
    return out

def case(d):
    p, c = events(d / 'producer.log'), events(d / 'consumer.log')
    frames = {e['n']: e for e in p if e.get('event') == 'diag-producer-frame'}
    blocks = [e for e in c if e.get('event') == 'diag-audio-block']
    metrics = [e for e in c if e.get('event') == 'playback-metrics']
    lag = max((e['woke_rel_ns'] - e['due_rel_ns'] for e in frames.values()), default=0)
    push = max((e['push_ns'] for e in frames.values()), default=0)
    transit, late = [], []
    for b in blocks:
        n = round((b['media_ns'] - 37_000_000) / 20_000_000)
        if n in frames:
            transit.append((b['arrival_abs_ns'] - frames[n]['after_push_abs_ns'], n))
        if b['delivery_base_ns']:
            late.append((b['late_by_ns'], b['block']))
    failed = any('FAIL' in l for l in (d / 'consumer.log').read_text(errors='replace').splitlines()) if (d / 'consumer.log').exists() else None
    return dict(case=d.name, failed=failed, producer_max_wake_lag_ms=lag / 1e6, producer_max_push_ms=push / 1e6,
                max_transit_ms=(max(transit)[0] / 1e6, max(transit)[1]) if transit else None,
                max_late_ms=(max(late)[0] / 1e6, max(late)[1]) if late else None,
                late_audio_blocks=metrics[-1]['late_audio_blocks'] if metrics else None)

def main():
    root = pathlib.Path(sys.argv[1]); show_all = '--all' in sys.argv
    rows = [case(d) for d in sorted(root.glob('**/*-100')) + sorted(root.glob('**/*-2000')) if d.is_dir()]
    for r in rows:
        if show_all or r['failed'] or (r['max_late_ms'] and r['max_late_ms'][0] > 0):
            print(json.dumps(r))
    def worst(key):
        vals = [r[key] if not isinstance(r[key], tuple) else r[key][0] for r in rows if r[key] is not None and not r['case'].startswith('-100000-100')]
        return max(vals) if vals else None
    print(json.dumps(dict(cases=len(rows), worst_wake_lag_ms=worst('producer_max_wake_lag_ms'), worst_push_ms=worst('producer_max_push_ms'),
                          worst_transit_ms=worst('max_transit_ms'), worst_late_ms=worst('max_late_ms'), note='worst values exclude the -100000/100 case, which is meant to fail')))

if __name__ == '__main__':
    main()
