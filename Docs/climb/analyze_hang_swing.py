"""Join moving-wall swing telemetry by input ID and animation frame. Python 3.7+, standard library only."""

import argparse
import csv
import math
import re
from collections import defaultdict
from pathlib import Path


def parse(value):
    if ',' in value:
        return tuple(map(float, value.split(',')))
    try:
        return float(value) if '.' in value else int(value)
    except ValueError:
        return value


def samples(path):
    """Keep each mover sample with its evaluated bones. Match rig output by evaluation frame."""
    inputs, rig = {}, defaultdict(dict)
    pattern = re.compile(r'\[Hang(Ride|Pose|Sim|Rig)\] id=(\d+) (.*)')
    with path.open(encoding='utf-8', errors='replace') as log:
        for line in log:
            match = pattern.search(line)
            if not match:
                continue
            stage, sample, fields = match.groups()
            sample = int(sample)
            row = (inputs.setdefault(sample, {'id': sample}) if stage in ('Ride', 'Pose')
                   else rig[sample])
            row.update((k, parse(v)) for k, v in re.findall(r'(\w+)=(\S+)', fields))

    # The AnimBP can consume an earlier mover sample. Match output poses by evaluation frame.
    def identity(row, frame):
        return row['actor'], row['source'], frame

    frames = {identity(r, r['frame']): r for r in inputs.values() if 'frame' in r}
    for sample, result in rig.items():
        drive = inputs.get(sample)
        if not drive or 'frame' not in drive or 'evalFrame' not in result:
            continue
        output = frames.get(identity(drive, result['evalFrame']))
        if output:
            output.update(result, inputId=sample, lagFrames=output['frame'] - drive['frame'])
    return [r for r in frames.values() if 'hip' in r]


def sub(a, b):
    return tuple(x - y for x, y in zip(a, b))


def norm(v):
    return math.sqrt(sum(x * x for x in v))


def local(row, point):
    """Invert the base's rigid transform. Keep distances in cm even on a scaled mesh."""
    x, y, z, w = row['baseQ']
    a, b, c = sub(point, row['base'])
    u, v, t = 2 * (y*c - z*b), 2 * (z*a - x*c), 2 * (x*b - y*a)
    return (a - w*u + y*t - z*v, b - w*v + z*u - x*t, c - w*t + x*v - y*u)


def measure(rows):
    """Separate one-frame travel from deviation about a locally straight path."""
    for row in rows:
        if 'poseHipCS' in row and 'rigHipCS' in row:
            # Compare in scaled mesh axes. An intervening carry moves the mesh in world space.
            row['poseErrorCm'] = norm(sub(row['poseHipCS'], row['rigHipCS']))
        elif 'rigHip' in row:
            row['poseErrorCm'] = norm(sub(row['hip'], row['rigHip']))
        if 'simHip' in row:
            # Offline estimate only. This never changes the integrator or the recorded pose.
            row['predictedHip'] = tuple(p + v * row['remainder']
                                        for p, v in zip(row['simHip'], row['simHipV']))
        for name in ('capsule', 'chest', 'hip', 'simHip', 'predictedHip', 'beforeReach', 'rigHip'):
            if name in row:
                row[name + 'Local'] = local(row, row[name])

    for a, b in zip(rows, rows[1:]):
        if 'momentum' in a and 'momentum' in b:
            b['impulseKgMS'] = norm(sub(b['momentum'], a['momentum'])) / 100
        for name in ('hip', 'simHip', 'beforeReach'):
            k = name + 'Local'
            if k in a and k in b:
                b[name + 'StepCm'] = norm(sub(b[k], a[k]))

    for a, b, c in zip(rows, rows[1:], rows[2:]):
        # Interpolate at the center sample's actual time, even if the two frame durations differ.
        fraction = b['dt'] / (b['dt'] + c['dt'])
        for name in ('capsule', 'hip', 'simHip', 'predictedHip', 'beforeReach'):
            k = name + 'Local'
            if k in a and k in b and k in c:
                expected = tuple(x + (y - x) * fraction for x, y in zip(a[k], c[k]))
                b[name + 'DeviationCm'] = norm(sub(b[k], expected))


def report(rows):
    active = [r for r in rows if 'rigHip' in r and 'hipStepCm' in r]
    if not active:
        return
    for field in ('chestSwingSpeed', 'hipSwingSpeed'):
        speeds = sorted(r[field] for r in rows if field in r and r.get('steps', 0) > 0)
        if speeds:
            print('  {} (cm/s)  p95 {:.1f}  peak {:.1f}'.format(
                field, speeds[math.ceil(.95 * len(speeds)) - 1], speeds[-1]))
    peak = max(active, key=lambda r: r['hipStepCm'])
    print('Key {}  frame {}  peak pelvis step {:.2f} cm  fallback frames {}  max pose mismatch {:.4f} cm'.format(
        peak['key'], peak['frame'], peak['hipStepCm'], sum(r.get('solve') == 'fallback' for r in rows),
        max(r['poseErrorCm'] for r in active)))
    for a, b in zip(rows, rows[1:]):
        if 'beforeReachStepCm' in b and a.get('solve') != b.get('solve'):
            print('  Frame {}  {} -> {} ({})  before reach {:.2f} cm  final {:.2f} cm'.format(
                b['frame'], a['solve'], b['solve'], b['limit'], b['beforeReachStepCm'], b['hipStepCm']))
    if peak['key'] == 1:
        # Middle third of the station's 6 m/s cruise excludes the launch and braking transients.
        cruise = [r for r in active if abs(norm(r['rideV']) - 600) < 0.1 and 'predictedHipDeviationCm' in r]
        middle = cruise[len(cruise)//3:2*len(cruise)//3]
        if middle:
            def rms(name):
                return math.sqrt(sum(r[name + 'DeviationCm']**2 for r in middle) / len(middle))
            print('  Cruise RMS deviation (cm)  pose {:.3f}  simulated {:.3f}  predicted {:.3f}'.format(
                rms('hip'), rms('simHip'), rms('predictedHip')))


def expand(row):
    flat = {}
    for name, value in row.items():
        if isinstance(value, tuple):
            for axis, number in zip('XYZW', value):
                flat[name + '_' + axis] = round(number, 8)
        else:
            flat[name] = round(value, 7) if isinstance(value, float) else value
    return flat


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path, help='Unreal log captured with game.climbing.DebugHangSwing 1')
    args = parser.parse_args()
    rows = sorted(samples(args.log), key=lambda r: (r['actor'], r['frame'], r['id']))
    if not rows:
        parser.error('No complete ride and pose samples found. Enable the trace before triggering a swing.')
    runs = []
    for r in rows:
        if (not runs or any(r[k] != runs[-1][-1][k] for k in ('actor', 'source', 'key'))
                or r['frame'] != runs[-1][-1]['frame'] + 1):
            runs.append([])
        runs[-1].append(r)
    for run in runs:
        measure(run)
        report(run)
    out = args.log.with_suffix('.swing.csv')
    flat = [expand(r) for r in rows]
    columns = dict.fromkeys(k for r in flat for k in r)
    with out.open('w', newline='', encoding='utf-8') as f:
        writer = csv.DictWriter(f, fieldnames=columns)
        writer.writeheader()
        writer.writerows(flat)
    print('Wrote {} samples to {}'.format(len(rows), out))


if __name__ == '__main__':
    main()
