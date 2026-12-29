"""Measure every OD/DIST/AMP effect's per-mode DSP cost on the physical pedal -- the AA
switch's modes on the drives and the clean amp heads / SL-100, HORSE's OS modes, and the
STOCK-only effects (the lead heads, BASSAMP, NAM). The method is measure_horse_os.py's:
the chain holds one effect at slot 0 (its knobs at the pedal's defaults; HORSE's at the
measurement values GAIN 70 / TREBLE 50 / OUTPUT 50 / INSTR 0, as the old table), each mode
alone against an empty-chain baseline; the cost is the block mean minus the baseline.
Nothing is written to the pedal's flash; the chain ends empty.
    python tools/measure_aa_modes.py --stage <stage> --output <fresh dir> [--seconds 10]
"""
import argparse, datetime, json, struct, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import measure_horse_os as mho
from measure_horse_os import Pedal, record, median_mean, open_link, EMPTY, N

AA_LABELS = ['STOCK', '2x_AA', '4x_AA']


def catalog():
    return json.loads((ROOT / 'web' / 'effects-48k.json').read_text(encoding='utf-8'))


def phases(cat):
    """[(type, short, mode param, mode value, mode name, knob overrides)] -- every mode of
    every OD/DIST/AMP effect, in the picker's order."""
    out = []
    for group, name in ((0, 'OD'), (1, 'DIST'), (7, 'AMP')):
        for t in cat['picker'][group]:
            e = cat['effects'][str(t)]
            mp = next((i for i, p in enumerate(e['params']) if p['name'] in ('AA', 'OS')), None)
            if mp is None:
                out.append((t, e['short'], None, 0, 'STOCK', {}))
                continue
            if e['params'][mp]['name'] == 'OS':
                for m in range(int(e['params'][mp]['max']) + 1):
                    out.append((t, e['short'], mp, m, f'os{m}', {0: 70.0, 1: 50.0, 2: 50.0, 3: 0.0}))
            else:
                labels = e['params'][mp].get('labels') or AA_LABELS   # TS808 OPNR: its own labels (STOCK / ADAA / 2x / 2x+ADAA)
                for m in range(int(e['params'][mp]['max']) + 1):
                    out.append((t, e['short'], mp, m, labels[m], {}))
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stage', type=Path, required=True, help='the build stage (tools + firmware protocol)')
    p.add_argument('--output', type=Path, required=True, help='fresh private log directory')
    p.add_argument('--seconds', type=float, default=10.0, help='recording seconds per phase (the median gate is 6 windows)')
    a = p.parse_args()
    if a.output.exists():
        p.error('output exists; choose a new name')
    sys.path.insert(0, str(a.stage / 'tools'))
    import gp5_link
    mho.gp5_link = gp5_link                      # the Pedal/record helpers resolve it in their module
    a.output.mkdir(parents=True, exist_ok=True)
    journal = (a.output / 'observations.jsonl').open('w', encoding='utf-8')
    cat = catalog()
    result = dict(date=datetime.datetime.now(datetime.timezone.utc).isoformat(),
                  kind='physical per-mode DSP profiling', image='flashed 0.5.8',
                  sha256=(ROOT / 'build' / 'frost-0.5.8' / 'SHA256SUMS.txt').read_text(encoding='utf-8').split()[0],
                  phases={})
    error = None
    try:
        link = open_link()
        pedal = Pedal(link)
        # Baseline: the empty chain, the cost of everything but the effect.
        rs = pedal.wait_idle()
        status = pedal.route_write([EMPTY] * N, list(range(N)), 0, rs['revision'])
        if status not in (0, 1, 15):
            raise RuntimeError(f'baseline route write status {status}')
        rs = pedal.wait_idle()
        obs = record(pedal, a.seconds, journal)
        base = median_mean(obs, 6)
        result['phases']['baseline'] = dict(mean=base, windows=len(obs))
        print(f'baseline: {base} cycles/block over {len(obs)} windows', flush=True)

        for t, short, mp, m, name, knobs in phases(cat):
            rs = pedal.wait_idle()
            status = pedal.route_write([t] + [EMPTY] * (N - 1), list(range(N)), 1, rs['revision'])
            if status not in (0, 1, 15):
                raise RuntimeError(f'{short} route write status {status}')
            rs = pedal.wait_idle()
            status = pedal.enable_mask(1, rs['revision'])
            if status != 0:
                raise RuntimeError(f'{short} enable mask status {status}')
            g = pedal.slot_get(0)
            if g['type'] != t or not g['enabled']:
                raise RuntimeError(f'{short} slot not ready: {g}')
            rev = pedal.route_status()['revision']
            for param, value in sorted(knobs.items()):
                status = pedal.param_write(0, t, param, value, rev)
                if status != 0:
                    raise RuntimeError(f'{short} param {param} status {status}')
                rev += 1
            if mp is not None:
                status = pedal.param_write(0, t, mp, float(m), rev)
                if status != 0:
                    raise RuntimeError(f'{short} {name} write status {status}')
                # Verify it read back. The windowed GET quantizes the base down to a
                # multiple of FROST_SLOT_WINDOW (3) -- slots.c: base = v[6] - v[6]%3 --
                # so the windows are 0..2, 3..5, 6..8; the base below is the one that
                # covers mp, and the pedal echoes it in the reply's count field.
                base_i = mp - mp % 3
                w = pedal.slot_get_window(0, base_i)
                if w['base'] != base_i or w['params'][mp - base_i] != float(m):
                    raise RuntimeError(f'{short} {name} read back {w["params"][mp - base_i]} (base {w["base"]})')
            time.sleep(0.5)
            obs = record(pedal, a.seconds, journal)
            mean = median_mean(obs, 6)
            result['phases'][f'{t}:{short}:{name}'] = dict(mean=mean, cost=mean - base, windows=len(obs))
            print(f'{short} {name}: {mean:.1f} cycles/block, cost {mean - base:+.1f} over {len(obs)} windows', flush=True)

        # Leave the pedal on the empty chain.
        rs = pedal.wait_idle()
        pedal.route_write([EMPTY] * N, list(range(N)), 0, rs['revision'])
    except BaseException as exc:
        error = repr(exc)
        journal.write(json.dumps(dict(kind='error', value=error)) + '\n')
        journal.flush()
    finally:
        journal.close()
        try:
            link.close()
        except Exception:
            pass
    result['error'] = error
    report = a.output / 'report.json'
    with report.open('x', encoding='utf-8') as f:
        json.dump(result, f, indent=2)
        f.write('\n')
    print('report', report, 'error', error)
    if error:
        sys.exit(1)


if __name__ == '__main__':
    main()
