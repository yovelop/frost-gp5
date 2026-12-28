"""Measure HORSE's per-OS DSP cost on the physical pedal: the chain is configured over
USB MIDI (route write 0x7f42, slot parameter 0x7f40, enable mask), the cost comes from
the 0x7f3d load windows -- the method engine/load_costs.h already uses: the block mean
over the same chain without it. Each OS mode runs alone (HORSE at slot 0, GAIN 70,
TREBLE/OUTPUT/INSTR at their defaults) against an empty-chain baseline. Nothing is
written to the pedal's flash.
    python tools/measure_horse_os.py --stage <stage> --output <fresh dir> [--seconds 15]
"""
import argparse, datetime, json, statistics, struct, sys, time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import load_meter, line_meter

EMPTY = 255
HORSE = 11
N = 9                              # FROST_SLOT_COUNT (nine-slot firmware)
NOS = 11                      # the OS switch steps 0..10 (0.5.2)
GAIN, TREBLE, OUTPUT, INSTR = 70.0, 50.0, 50.0, 0.0   # the measurement values
OS = 4                                                 # the OS parameter index (library.h FROST_LIB_KLON)


def open_link():
    import mido, gp5tool
    ins = [n for n in mido.get_input_names() if 'GP-5' in n]
    outs = [n for n in mido.get_output_names() if 'GP-5' in n]
    if len(ins) != 1 or len(outs) != 1:
        raise RuntimeError('expected exactly one GP-5 MIDI input/output')
    return gp5tool.MidiLink(mido, mido.open_output(outs[0]), mido.open_input(ins[0]))


class Pedal:
    """The pedal's slot/route protocol over the link bridge. Good statuses: APPLIED, REPLAYED, ACCEPTED."""

    def __init__(self, link):
        # The DSP keeps a replay cache of the last write's token (shared by the route
        # and slot commands); reusing tokens across runs collides with it. Seed from
        # the clock so every run's tokens are fresh.
        self.link, self.token = link, int(time.time() * 1000) % 0x7ffff0 + 1

    def exchange(self, payload):
        reply = gp5_link.raw(self.link, payload, wait_ms=500)
        if reply is None or reply[0] != 1:
            raise RuntimeError('read failed; no retry/reset performed')
        return bytes(reply[1])

    def route_status(self):
        self.token += 1
        r = self.exchange(struct.pack('<HHII', 0x7f41, 12, 1, self.token))
        cmd, n, ver, tok, status, rev, tr, fade, pre = struct.unpack_from('<HHIIIIIII', r, 0)
        if cmd != 0x7f41 or n != 52:
            raise ValueError('invalid route status reply')
        return dict(status=status, revision=rev, transition=tr, fade=fade, pre_count=pre,
                    types=list(r[32:32 + N]), order=list(r[32 + N:32 + 2 * N]))

    def route_write(self, types, order, pre, revision):
        self.token += 1
        slot_bytes = (2 * N + 3) & ~3          # ROUTE_SLOT_BYTES: types+order padded to a word
        body = struct.pack('<HHIIII', 0x7f42, 20 + slot_bytes, 1, self.token, revision, pre) \
               + bytes(types) + bytes(order) + bytes(slot_bytes - 2 * N)
        r = self.exchange(body)
        cmd, n, ver, tok, status = struct.unpack_from('<HHIII', r, 0)
        if cmd != 0x7f42:
            raise ValueError('invalid route write reply')
        return status

    def slot_get(self, slot):
        self.token += 1
        r = self.exchange(struct.pack('<HH8I', 0x7f40, 36, 1, self.token, 0, 0, slot, EMPTY, 0xffffffff, 0))
        cmd, n, ver, tok, status, rev, sl, ty, en, cnt = struct.unpack_from('<HHIIIIIIII', r, 0)
        if cmd != 0x7f40:
            raise ValueError('invalid slot reply')
        return dict(status=status, type=ty, enabled=en, count=cnt, params=struct.unpack_from('<3f', r, 36))

    def slot_get_window(self, slot, base):
        """Version-2 windowed GET: the reply's values are parameters base..base+2."""
        self.token += 1
        r = self.exchange(struct.pack('<HH8I', 0x7f40, 36, 2, self.token, 0, 0, slot, EMPTY, base, 0))
        cmd, n, ver, tok, status, rev, sl, ty, en, cnt = struct.unpack_from('<HHIIIIIIII', r, 0)
        if cmd != 0x7f40:
            raise ValueError('invalid slot reply')
        return dict(type=ty, enabled=en, base=cnt >> 16, params=struct.unpack_from('<3f', r, 36))

    def param_write(self, slot, type_, param, value, revision):
        self.token += 1
        bits = struct.unpack('<I', struct.pack('<f', value))[0]
        r = self.exchange(struct.pack('<HH8I', 0x7f40, 36, 1, self.token, 1, revision, slot, type_, param, bits))
        cmd, n, ver, tok, status = struct.unpack_from('<HHIII', r, 0)
        if cmd != 0x7f40:
            raise ValueError('invalid parameter reply')
        return status

    def enable_mask(self, mask, revision):
        self.token += 1
        r = self.exchange(struct.pack('<HH8I', 0x7f40, 36, 1, self.token, 3, revision, 0, EMPTY, 0xffffffff, mask))
        cmd, n, ver, tok, status = struct.unpack_from('<HHIII', r, 0)
        if cmd != 0x7f40:
            raise ValueError('invalid enable reply')
        return status

    def wait_idle(self, timeout=3.0):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            rs = self.route_status()
            if not rs['transition']:
                time.sleep(0.3)
                return rs
            time.sleep(0.05)
        raise RuntimeError('chain transition did not settle')


def record(pedal, seconds, journal):
    """Collect the load windows over `seconds`; the line state and late blocks gate the run.
    A malformed window reply (a transient right after a chain swap) is counted and skipped;
    the run is gated on enough valid windows at the end, not on a single bad read."""
    loads, states, late, bad = {}, [], 0, 0
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        for index in range(16):
            pedal.token += 1
            try:
                l = load_meter.read(pedal.exchange, index, pedal.token)
            except ValueError:
                bad += 1
                continue
            if l['available']:
                loads[l['seq']] = l
                if l['late_blocks']:
                    late = l['late_blocks']
        pedal.token += 1
        st = line_meter.read(pedal.exchange, pedal.token)
        states.append(st)
        if st['flags'] or st['chain_faults']:
            raise RuntimeError('line flags or chain faults observed')
        if late:
            raise RuntimeError('late blocks observed')
        time.sleep(1)
    obs = sorted(loads.values(), key=lambda w: w['seq'])
    journal.write(json.dumps(dict(kind='phase', windows=len(obs), malformed=bad,
                                  means=[w['process_mean'] for w in obs])) + '\n')
    journal.flush()
    return obs


def median_mean(obs, need=10):
    if len(obs) < need:
        raise RuntimeError(f'only {len(obs)} windows recorded; need {need}')
    return statistics.median(w['process_mean'] for w in obs)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--stage', type=Path, required=True, help='the build stage (tools + firmware protocol)')
    p.add_argument('--output', type=Path, required=True, help='fresh private log directory')
    p.add_argument('--seconds', type=float, default=15.0, help='recording seconds per phase')
    a = p.parse_args()
    if a.output.exists():
        p.error('output exists; choose a new name')
    sys.path.insert(0, str(a.stage / 'tools'))
    global gp5_link
    import gp5_link
    a.output.mkdir(parents=True, exist_ok=True)
    journal = (a.output / 'observations.jsonl').open('w', encoding='utf-8')
    link = open_link()
    pedal = Pedal(link)
    result = dict(date=datetime.datetime.now(datetime.timezone.utc).isoformat(),
                  kind='physical per-OS DSP profiling', image='flashed 0.5.2 (f43c74a2)',
                  gain=GAIN, treble=TREBLE, output=OUTPUT, instr=INSTR, phases={})
    error = None
    try:
        # Baseline: the empty chain, the cost of everything but the effect.
        rs = pedal.wait_idle()
        status = pedal.route_write([EMPTY] * N, list(range(N)), 0, rs['revision'])
        if status not in (0, 1, 15):                   # APPLIED / REPLAYED / ACCEPTED (fade running)
            raise RuntimeError(f'baseline route write status {status}')
        rs = pedal.wait_idle()
        obs = record(pedal, a.seconds, journal)
        base = median_mean(obs)
        result['phases']['baseline'] = dict(mean=base, windows=len(obs))
        print(f'baseline: {base} cycles/block over {len(obs)} windows')

        # HORSE alone, enabled, its knobs at the measurement values.
        rs = pedal.wait_idle()
        status = pedal.route_write([HORSE] + [EMPTY] * (N - 1), list(range(N)), 1, rs['revision'])
        if status not in (0, 1, 15):
            raise RuntimeError(f'HORSE route write status {status}')
        rs = pedal.wait_idle()
        status = pedal.enable_mask(1, rs['revision'])   # new blocks start off; enable slot 0
        if status != 0:
            raise RuntimeError(f'enable mask status {status}')
        g = pedal.slot_get(0)
        if g['type'] != HORSE or not g['enabled']:
            raise RuntimeError(f'HORSE slot not ready: {g}')
        rev = pedal.route_status()['revision']
        for param, value in ((0, GAIN), (1, TREBLE), (2, OUTPUT), (3, INSTR)):
            status = pedal.param_write(0, HORSE, param, value, rev)
            if status != 0:
                raise RuntimeError(f'param {param} status {status}')
            rev += 1

        # Each OS mode alone: write it, verify it read back, record the windows.
        for m in range(NOS):
            rs = pedal.wait_idle()
            rev = rs['revision']
            status = pedal.param_write(0, HORSE, OS, float(m), rev)
            if status != 0:
                raise RuntimeError(f'OS {m} status {status}')
            w = pedal.slot_get_window(0, 3)        # the window carrying parameter 4 (OS)
            if w['params'][1] != float(m):
                raise RuntimeError(f'OS {m} read back {w["params"][1]}')
            time.sleep(0.5)
            obs = record(pedal, a.seconds, journal)
            mean = median_mean(obs)
            result['phases'][f'os{m}'] = dict(mean=mean, cost=mean - base, windows=len(obs))
            print(f'OS {m:2d}: {mean:.1f} cycles/block, cost {mean - base:+.1f} over {len(obs)} windows')

        # Leave the pedal on STOCK, the default.
        rs = pedal.wait_idle()
        pedal.param_write(0, HORSE, OS, 0.0, rs['revision'])
    except BaseException as exc:
        error = repr(exc)
        journal.write(json.dumps(dict(kind='error', value=error)) + '\n')
        journal.flush()
    finally:
        journal.close()
        link.close()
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