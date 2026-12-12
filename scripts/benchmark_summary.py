"""Summarize a benchmark window measured from the start of runtime statistics."""
import argparse
import csv
import math
from pathlib import Path
import re
from statistics import fmean
import sys


def fields(line):
    return dict(re.findall(r'(\w+)=(\S+)', line))


def summarize(path, start, end):
    meta = device = None
    times, gpu, temp, fans = [], [], [], []
    warnings = set()
    previous = None
    limits = set()
    finished = False
    with path.open(errors='replace') as log:
        for line in log:
            if line.startswith('[benchmark] '):
                meta = fields(line)
            elif line.startswith('[device] '):
                device = line
                if ' end ' in line:
                    finished = True
                if 'error=' in line:
                    warnings.add('clock error')
            elif line.startswith('[frames] '):
                sample = fields(line)
                t = float(sample['t'])
                # Only include complete batches within the requested time range.
                left, previous = previous, t
                if left is None or left < start or t > end:
                    continue
                if t - left > 1.6:
                    warnings.add('sampling gap')
                if int(sample['lost']):
                    warnings.add('ring overflow')
                data = [int(v) for v in sample.get('us', '').split(',') if v]
                if len(data) != int(sample['count']):
                    raise ValueError('incomplete interval list')
                if not data or sum(data) < (t - left) * 500000:
                    warnings.add('pause or stalled frames')
                times.extend(data)
                if device:
                    fans.extend(map(int, re.findall(r'_rpm=(\d+)', device)))
                    if meta and meta['clocks'] == 'max' and 'performance,' not in device:
                        warnings.add('clock change')
            elif line.startswith('[performance] '):
                sample = fields(line)
                if start <= float(sample['t']) <= end:
                    temp.append(float(sample['temp_c']))
                    gpu.append(float(sample['gpu_load']))
                    if 'limits=[' in line:
                        limits.add(line.split('limits=[')[1].split(']')[0])
    if not meta or not times or not sum(times):
        raise ValueError('no benchmark intervals in this window')
    if not finished:
        warnings.add('no clock cleanup record')
    if previous < end and math.isfinite(end) and end - previous > 1.6:
        warnings.add('short run')
    if len(limits) > 1:
        warnings.add('cap changed')
    times.sort()
    p99 = times[math.ceil(.99 * len(times)) - 1]
    return dict(log=path.name, title=meta['title'], version=meta['version'], build=meta['build'],
                source=meta['source'], clocks=meta['clocks'], frames=len(times),
                fps=round(1e6 / fmean(times), 2), p99_ms=round(p99 / 1000, 3),
                over_33ms=sum(v > 33333 for v in times),
                mean_gpu_pct=round(fmean(gpu), 1) if gpu else '',
                peak_temp_c=max(temp, default=''), peak_fan_rpm=max(fans, default=''),
                limits=' / '.join(sorted(limits)), warnings=' / '.join(sorted(warnings)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--start', type=float, default=0)
    parser.add_argument('--end', type=float, default=math.inf)
    parser.add_argument('logs', type=Path, nargs='+')
    args = parser.parse_args()
    if not 0 <= args.start < args.end:
        parser.error('expected 0 <= start < end')
    writer = None
    for path in args.logs:
        try:
            row = summarize(path, args.start, args.end)
        except (ValueError, OSError, KeyError) as error:
            print(f'{path}: {error}', file=sys.stderr)
            continue
        if not writer:
            writer = csv.DictWriter(sys.stdout, fieldnames=list(row))
            writer.writeheader()
        writer.writerow(row)
    return 0 if writer else 1


if __name__ == '__main__':
    sys.exit(main())
