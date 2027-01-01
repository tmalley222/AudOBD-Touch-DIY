"""Measure actual AudOBD sample intervals from a read-only phone Drives folder.

Usage: python3 tools/audit_logging.py /path/to/Documents/Drives /path/to/output
Uses only the standard library. Writes aggregate stats, never routes or values.
current_catalogue.csv and coverage.csv use the matching signal catalogue.
latest.csv is the newest drive. all.csv includes earlier catalogues by name.
"""
import argparse
from collections import Counter, defaultdict
import csv
from datetime import datetime, timezone
import json
import math
from pathlib import Path


class Coverage:
    """Count complete seconds with engine activity, then check related readings together."""
    pairs = {
        'RPM, boost and load': ('engine_speed', 'boost_actual_a', 'load_calculated'),
        'Throttle': ('throttle_position', 'throttle_commanded'),
        'Charge air': ('charge_air_temp_b1s1', 'charge_air_temp_b2s1'),
        'STFT': ('stft_b1', 'stft_b2'),
        'Lambda': ('lambda_b1s1', 'lambda_b2s1'),
        'Lambda and target': ('lambda_b1s1', 'lambda_b2s1', 'lambda_commanded'),
        'Fuel rail': ('fuel_rail_pressure', 'rail_pressure_target'),
        'Knock': tuple(f'timing_retard_cyl{i}' for i in range(1, 7)),
    }

    def __init__(self):
        self.seconds = self.demand = 0
        self.present, self.loaded, self.counts, self.together = (Counter() for _ in range(4))

    def add(self, names, points, start, duration):
        # Floor from the start of each drive. Never carry a value into a new
        # second or count an incomplete final second. This is a coverage metric,
        # separate from the gauge's transient detection and two-second hold.
        bins = defaultdict(Counter)
        running, high = set(), set()
        for i, name in enumerate(names):
            for t, value in points[i]:
                index = int((t - start) // 1000)
                if index < 0 or index >= duration // 1000:
                    continue
                bins[index][name] += 1
                if name == 'engine_speed' and value > 400:
                    running.add(index)
                if (name == 'pedal_d' and value >= 50) or (name == 'load_calculated' and value >= 70):
                    high.add(index)
        self.seconds += len(running)
        for i in running:
            self.present.update(bins[i].keys())
            if i not in high:
                continue
            self.demand += 1
            self.loaded.update(bins[i].keys())
            self.counts.update(bins[i])
            for label, group in self.pairs.items():
                self.together[label] += all(name in bins[i] for name in group)

    def write(self, catalogue, output):
        with (output / 'coverage.csv').open('w', newline='') as file:
            writer = csv.writer(file)
            writer.writerow(['id','key','engine_seconds','with_reading','high_demand_seconds',
                             'high_demand_with_reading','high_demand_valid'])
            for i, signal in enumerate(catalogue['signals']):
                name = signal['name']
                writer.writerow([i,name,self.seconds,self.present[name],self.demand,self.loaded[name],self.counts[name]])
        for label in self.pairs:
            print(label, self.together[label], 'of', self.demand, 'high-demand seconds')


class Stats:
    def __init__(self):
        self.gaps = Counter()
        self.drives = self.good = self.bad = self.changed = self.eligible = 0
        self.seconds = 0.0

    def add(self, samples, invalid, duration):
        self.eligible += 1
        self.good += len(samples)
        self.bad += invalid
        self.seconds += duration
        self.drives += bool(samples)
        for (t, value), (next_t, new_value) in zip(samples, samples[1:]):
            self.gaps[round(next_t - t)] += 1
            self.changed += value != new_value

    def row(self):
        intervals = sum(self.gaps.values())
        def percentile(fraction):
            n = math.ceil(fraction * intervals)
            for gap in sorted(self.gaps):
                n -= self.gaps[gap]
                if n <= 0:
                    return gap
            return ''
        return [self.eligible, self.drives, self.good, self.bad,
                round(self.good / self.seconds, 5) if self.seconds else '',
                percentile(.5), percentile(.95), max(self.gaps, default=''),
                round(100 * self.changed / intervals, 2) if intervals else '']


def frames(folder):
    # Mirror DriveArchive.scanMerged: the phone wins over a matching offline frame.
    keys = set() if (folder / 'offline.jsonl').exists() else None
    for filename in ('recording.jsonl', 'offline.jsonl'):
        overlay = filename == 'offline.jsonl'
        if overlay and keys is None:
            continue
        with (folder / filename).open('rb') as journal:
            for line in journal:
                if b'"samples"' not in line:
                    continue
                try:
                    frame = json.loads(line)
                except json.JSONDecodeError:
                    if line.endswith(b'\n'):
                        raise
                    continue  # interrupted last write
                if frame.get('type') != 'frame':
                    continue
                if keys is not None:
                    key = (frame['boot'], frame['seq'])
                    if overlay and key in keys:
                        continue
                    keys.add(key)
                yield frame


def audit(drives, output):
    catalogue = json.loads((Path(__file__).resolve().parents[1] / 'signals/catalogue.json').read_bytes())
    stats = {key: defaultdict(Stats) for key in ('current_catalogue', 'all', 'latest')}
    indexes = sorted((d for d in (json.loads(p.read_bytes()) for p in drives.glob('*/drive.json'))
                      if not d.get('superseded')), key=lambda d: d['startedAt'])
    if not indexes:
        raise ValueError('No recorded drives found')
    totals = Counter()
    coverage = Coverage()
    for d in indexes:
        folder = drives / d['id']
        names = [s['name'] for s in json.loads((folder / 'catalogue.json').read_bytes())['signals']]
        samples, invalid = defaultdict(list), Counter()
        for row in frames(folder):
            for sample in row['samples']:
                i, v = sample['id'], sample.get('v')
                if sample['q'] == 0 and v is not None and math.isfinite(v):
                    samples[i].append((row['t'], v))
                else:
                    invalid[i] += 1
        for i in samples:
            samples[i].sort(key=lambda pair: pair[0])
        current = catalogue['catalogue_hash'] == d['catalogueHash']
        seconds = d['durationMs'] / 1000
        groups = ['all']
        if current:
            coverage.add(names, samples, d['startedAt'], d['durationMs'])
            groups.append('current_catalogue')
        if d is indexes[-1]:
            groups.append('latest')
        for group in groups:
            for i, name in enumerate(names):
                stats[group][name].add(samples[i], invalid[i], seconds)
            totals[group] += 1
            totals[group + '_seconds'] += seconds
        if current:
            print(datetime.fromtimestamp(d['startedAt']/1000, timezone.utc).isoformat(timespec='minutes'),
                  round(seconds, 1), 's, lost', d.get('framesLost'), 'frames, valid',
                  {name:len(samples[i]) for i, name in enumerate(names) if name in ('engine_speed','stft_b1','ltft_b1','stft_b2','ltft_b2')}, flush=True)

    output.mkdir(parents=True, exist_ok=True)
    coverage.write(catalogue, output)
    for group, data in stats.items():
        print(group, totals[group], round(totals[group + '_seconds'], 3), 's',
              sum(s.good for s in data.values()), 'valid', sum(s.bad for s in data.values()), 'invalid')
        with (output / (group + '.csv')).open('w', newline='') as file:
            writer = csv.writer(file)
            writer.writerow(['id','key','reading','module','service','identifier','supported','catalogue_drives',
                             'drives_with_samples','valid','invalid','whole_drive_hz','median_gap_ms',
                             'p95_gap_ms','max_gap_ms','changed_percent'])
            for i, signal in enumerate(catalogue['signals']):
                method = signal['method']
                writer.writerow([i,signal['name'],signal['label'],method['tx'],
                                 method['type'],method['key'],signal['supported']] + data[signal['name']].row())


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('drives', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    audit(args.drives, args.output)
