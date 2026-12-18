"""Aimbot reactivity scratch model: time from a press (or from the loss, for an auto switch re-lock) to the first frame
both aim errors are within 1 deg, and to the first dead-zone entry ("on the head").

Replicates StepTracking as built on headbone 98b194cb, per frame:
- lag L: a value published at frame k is taken by the game at k + 1 (the predictor's c) and shows in the pose at k + L;
- the predictor law v = k (e - g c + w) + w, the lock speed cap (720 deg/s, frame time capped at 1/30 s);
- the soft start: cap 1 deg/frame until the camera turned 0.5 to 2x what was sent (checked from 0.3 deg expected),
  -0.5 or less stops; within 1 s of a shot it starts over every frame (c_RecoilProgressGrace);
- the 3-frame re-lock hold (soft start and progress restart, forward camera-jump check off);
- the dead zone (3 cm in, 6 cm out, error change under 0.02 deg/frame to enter);
- the lead: foot velocity, exponential filter 0.08 s from 0, used from 4 samples;
- the stops that matter for a wrong gain: turned away 6 frames (off within 0.3 s of a shot), oscillation (4 sign
  changes in 16 frames), camera jumped (forward over max(5, 3x the expected turn of this frame and the 2 before)),
  soft start wrong way, total turn 2x FOV + 20.
- a cached press's aim-in: the real look gain is 1.3x the cached one for the first 0.3 s (as hl_model.py).
Camera at the origin at eye height, no orbit (rho = 1), the head joint read every frame (bone, seeded at the lock).

Builds compared:
  before = headbone 98b194cb.
  warm   = shipped (aimreact): the lead filter's first 4 samples are averaged (weight max(dt / (tau + dt), 1 / (n + 1))
           while n < 4) instead of filtering up from 0, so the lead is at full speed when it is switched on.
  cap2, cap3, nocap = NOT shipped, options for the user: a gain the camera has already confirmed (the soft start passed
           or the calibration measured it, no frame gap, scene change or drop since) starts later locks with the soft
           start cap at 2 / 3 deg a frame / none instead of 1. The soft start check still runs (wrong way stops), and a
           turn over 2x what was sent takes the raised cap away for that lock. Table D shows why they are not shipped.
Everything here is the scratch model: nothing ran in the game.
"""
import math, random, statistics, sys

DEG = 180 / math.pi
EYE = 1.6
JOINT = 1.55
OFFSET_UP = 0.06
FALLBACK = 1.65


def wrap(a):
    return (a + 180) % 360 - 180


def angles(p):
    x, y, z = p
    return math.atan2(y, x) * DEG, math.atan2(z, math.hypot(x, y)) * DEG


def dz_deg(metres, dist, cap):
    return min(cap, math.atan(metres / dist) * DEG)


class Npc:
    """Foot path in metres, camera at the origin, the floor at -EYE. Moving at speed along heading (deg)."""

    def __init__(self, dist, bearing_deg, speed=0.0, heading_deg=90.0):
        b = bearing_deg / DEG
        self.p0 = (dist * math.cos(b), dist * math.sin(b), -EYE)
        h = heading_deg / DEG
        self.v = (speed * math.cos(h), speed * math.sin(h), 0.0)

    def foot(self, t):
        return tuple(self.p0[i] + self.v[i] * t for i in range(3))

    def head(self, t):
        f = self.foot(t)
        return (f[0], f[1], f[2] + JOINT + OFFSET_UP)

    def angle_from(self, cam, t):
        ay, ap = angles(self.head(t))
        return math.hypot(wrap(ay - cam[0]), ap - cam[1])


def track(fps, lag, npc, cam0, build, t0=0.0, since_shot=None, relock=False, aim_in=True, real_gain=1.0,
          trusted=False, fov=15.0, seconds=2.0, k=0.4, lock_speed=720.0, lead=1.0, start_frame=0, noise=0.0, seed=0,
          trust_cap=None, snaps=()):
    """snaps: (frame, metres, glitch) root steps along +y (the walk direction of heading 90). glitch: the foot is off on
    that frame only (the head isn't); else the whole NPC moves and stays moved."""
    """One lock. Frame 0 of the lock is at time t0 (seconds since the start: the press, or the loss). since_shot: seconds
    from the last shot to time 0, None = none. Returns a dict of results (times in ms from the start)."""
    dt = 1 / fps
    cam = list(cam0)
    pending = [[0.0, 0.0] for _ in range(lag)]
    consumed_next = [0.0, 0.0]
    res = dict(one=None, head=None, soft=None, capped=0, stop=None, swing=0.0, frames_one=None)
    verified = False
    trust = trusted and build in ('cap2', 'cap3', 'nocap')
    if trust_cap is None:
        trust_cap = {'cap2': 2.0, 'cap3': 3.0}.get(build, float('inf'))
    rng = random.Random(seed)
    stats = dict(dz=0, worst_sc=0, worst_away=0, misses=[])
    vstart = list(cam)
    vexp = [0.0, 0.0]
    hold = 3 if relock else 0
    in_dz = False
    last_e = [math.nan, math.nan]
    last_cam = list(cam)
    sent_hist = 0
    away = 0
    signs = [0, 0]
    changes = [0, 0]
    exp_hist = [0.0, 0.0]
    has_last = False
    start_fwd = list(cam)
    vel = [0.0, 0.0, 0.0]
    samples = 0
    last_foot = None
    warm = build == 'warm'
    e0 = None
    n_frames = int(seconds * fps)
    for f in range(n_frames):
        t = t0 + f * dt
        land = pending.pop(0)
        cam[0] += land[0]
        cam[1] += land[1]
        consumed = consumed_next
        shot_age = None if since_shot is None else since_shot + t
        recoil = shot_age is not None and shot_age <= 0.3
        recoil_long = shot_age is not None and shot_age <= 1.0
        moved = sum(m for (fs, m, g) in snaps if not g and f >= fs)
        head = npc.head(t)
        head = (head[0], head[1] + moved, head[2])
        dist = math.sqrt(sum(c * c for c in head))
        ay, ap = angles(head)
        e = [wrap(ay - cam[0]), ap - cam[1]]
        if e0 is None:
            e0 = math.hypot(*e)
        # largest error away from the target (wrong gain): how far past the start the view swung
        res['swing'] = max(res['swing'], math.hypot(*e) - e0)
        ms = 1000 * t
        # CheckCamera: forward jump (gain known, not recoil, no re-lock hold)
        expected_now = math.hypot(consumed[0], consumed[1])
        if has_last and hold == 0 and not recoil:
            lim = max(5.0, 3 * max(expected_now, exp_hist[0], exp_hist[1]))
            if math.hypot(wrap(cam[0] - last_cam[0]), cam[1] - last_cam[1]) > lim:
                res['stop'] = 'camera jumped'
                break
        exp_hist = [expected_now, exp_hist[0]]
        has_last = True
        # UpdateLockedTarget: cone 2x FOV, then StepAimbot: within 1 deg, total turn
        if math.hypot(*e) > 2 * fov:
            res['stop'] = 'left the cone'
            break
        if res['one'] is None and max(abs(e[0]), abs(e[1])) <= 1.0:
            res['one'] = ms
            res['frames_one'] = start_frame + f
        if math.hypot(wrap(cam[0] - start_fwd[0]), cam[1] - start_fwd[1]) > 2 * fov + 20:
            res['stop'] = 'total turn'
            break
        # lead estimate (foot)
        foot = npc.foot(t)
        glitch = sum(m for (fs, m, g) in snaps if g and f == fs)
        foot = (foot[0], foot[1] + moved + glitch, foot[2])
        if noise:
            foot = tuple(foot[i] + (rng.uniform(-noise, noise) if i < 2 else 0.0) for i in range(3))
        if last_foot is not None:
            step = [foot[i] - last_foot[i] for i in range(3)]
            w = dt / (0.08 + dt)
            if warm and samples < 4:
                w = max(w, 1.0 / (samples + 1))
            if math.sqrt(sum(c * c for c in step)) > 10 * dt + 0.02:
                vel = [0.0, 0.0, 0.0]
                samples = 0
                stats['restarts'] = stats.get('restarts', 0) + 1
            else:
                vel = [vel[i] + (step[i] / dt - vel[i]) * w for i in range(3)]
                sp = math.sqrt(sum(c * c for c in vel))
                if sp > 10:
                    vel = [c * 10 / sp for c in vel]
                samples = min(samples + 1, 4)
        last_foot = foot
        # StepTracking: re-lock hold, soft start
        if hold > 0:
            hold -= 1
            vstart = list(cam)
            vexp = [0.0, 0.0]
        if not verified:
            if recoil_long:
                vstart = list(cam)
                vexp = [0.0, 0.0]
            else:
                ex2 = vexp[0] ** 2 + vexp[1] ** 2
                if ex2 >= 0.09:
                    ratio = (wrap(cam[0] - vstart[0]) * vexp[0] + (cam[1] - vstart[1]) * vexp[1]) / ex2
                    if 0.5 <= ratio <= 2.0:
                        verified = True
                        if res['soft'] is None:
                            res['soft'] = ms
                    elif ratio <= -0.5:
                        res['stop'] = 'wrong way at the start'
                        break
                    elif ratio > 2.0:
                        trust = False
            if not verified:
                vexp = [vexp[0] + consumed[0], vexp[1] + consumed[1]]
        enter = dz_deg(0.03, dist, 0.2)
        restart = dz_deg(0.06, dist, 0.4)
        # turned away
        le = math.hypot(last_e[0], last_e[1]) if not math.isnan(last_e[0]) else 0.0
        if le > restart and sent_hist != 0 and not recoil:
            turn = [wrap(cam[0] - last_cam[0]), cam[1] - last_cam[1]]
            along = (turn[0] * last_e[0] + turn[1] * last_e[1]) / le
            away = away + 1 if along < -0.01 else 0
        else:
            away = 0
        if away >= 6:
            res['stop'] = 'turned away 6 frames'
            break
        # oscillation
        floor = max(restart, 0.25)
        count = sent_hist != 0 and not recoil
        for a in range(2):
            changes[a] = (changes[a] << 1) & 0xFFFF
            if abs(e[a]) > floor:
                s = 1 if e[a] > 0 else -1
                if count and signs[a] != 0 and s != signs[a]:
                    changes[a] |= 1
                signs[a] = s
        stats['worst_sc'] = max(stats['worst_sc'], bin(changes[0]).count('1'), bin(changes[1]).count('1'))
        stats['worst_away'] = max(stats['worst_away'], away)
        stats.setdefault('all_miss', []).append(math.hypot(*e) / DEG * dist * 100)
        if t - t0 >= 0.5:
            stats['misses'].append(math.hypot(*e) / DEG * dist * 100)
        if max(bin(changes[0]).count('1'), bin(changes[1]).count('1')) >= 4:
            res['stop'] = 'view shaking'
            break
        size = max(abs(e[0]), abs(e[1]))
        change = max(abs(e[0] - last_e[0]), abs(e[1] - last_e[1])) if not math.isnan(last_e[0]) else 1e9
        was_dz = in_dz
        in_dz = (not size > restart) if in_dz else (size < enter and change < 0.02)
        stats['dz'] += in_dz != was_dz
        if in_dz and res['head'] is None:
            res['head'] = ms
        # lead turn
        wl = [0.0, 0.0]
        if lead > 0 and samples >= 4:
            ahead = [head[i] + vel[i] * min(dt, 1 / 30) for i in range(3)]
            by, bp = angles(ahead)
            wl = [lead * wrap(by - ay), lead * (bp - ap)]
        if in_dz:
            u = list(wl)
        else:
            u = [k * (e[a] - consumed[a] + wl[a]) + wl[a] for a in range(2)]
        mag = math.hypot(*u)
        speed_cap = lock_speed * min(dt, 1 / 30)
        cap = speed_cap if verified else min(speed_cap, trust_cap if trust else 1.0)
        if mag > cap:
            u = [c * cap / mag for c in u]
            if cap < speed_cap:
                res['capped'] += 1
        sent = u[0] != 0 or u[1] != 0
        sent_hist = ((sent_hist << 1) | (1 if sent else 0)) & 0b111
        gain = real_gain * (1.3 if (aim_in and not relock and t < 0.3) else 1.0)
        pending.append([gain * u[0], gain * u[1]])
        consumed_next = u
        last_e = e
        last_cam = list(cam)
    res.update(stats)
    return res


def cam_offset(npc, yaw_off, pitch_off=0.0):
    ay, ap = angles(npc.head(0))
    return [ay + yaw_off, ap + pitch_off]


def fmt(x):
    return 'never' if x is None else f'{x:.0f}'


def fmt(x):
    return 'never' if x is None else f'{x:.0f}'


def press(fps, lag, speed, off, build, shot, **kw):
    npc = Npc(10, 0, speed, 90)
    return track(fps, lag, npc, cam_offset(npc, -off), build, since_shot=shot, trusted=True, **kw)


def fights(fps, n, build, shot, count=300):
    """Auto switch: ms from the loss to within 1 deg (median, 90th pct), to on the head (median), never."""
    ones, heads, never = [], [], 0
    rng = random.Random(n * 1000 + fps)
    for _ in range(count):
        npcs = []
        for _ in range(n):
            u = rng.random()
            spd = 0.0 if u < 0.4 else (1.5 if u < 0.8 else 4.0)
            npcs.append(Npc(rng.uniform(8, 25), rng.uniform(-15, 15), spd, rng.uniform(0, 360)))
        cam = [0.0, angles(npcs[0].head(0))[1]]
        t_lock = math.ceil(0.15 * fps - 1e-9) / fps
        best = min(npcs, key=lambda z: z.angle_from(cam, t_lock))
        r = track(fps, 2, best, cam, build, t0=t_lock, since_shot=shot, relock=True, trusted=True)
        if r['one'] is None:
            never += 1
        else:
            ones.append(r['one'])
        if r['head'] is not None:
            heads.append(r['head'])
    ones.sort()
    return statistics.median(ones), ones[int(0.9 * len(ones))], statistics.median(heads), never


ALL = ('before', 'warm', 'cap2', 'cap3', 'nocap')

if __name__ == '__main__':
    out = []
    P = lambda *a: out.append(' '.join(str(x) for x in a))

    P('T. The prompt\'s table. ms to within 1 deg / to on the head (dead zone, 3 cm). Lag 2 frames.')
    P('   Press: cached gain (confirmed on an earlier press), NPC at 10 m crossing, start 10 deg off, aim-in gain 1.3x for')
    P('   0.3 s. "shot 0.4 s" = the press comes 0.4 s after the last shot (the user\'s kill-then-press case).')
    P('   Re-lock: auto switch, the locked NPC dies 0.1 s after the shot, retarget delay 0.15 s, N NPCs in the cone')
    P('   (fights(): 300 per row), ms from the loss, median.')
    P('   columns: ' + ' | '.join(ALL) + '   (before = 98b194cb, warm = shipped, cap2/cap3/nocap = not shipped)')
    for fps in (60, 165):
        for name, spd in (('standing', 0.0), ('walking 1.5 m/s', 1.5), ('running 4 m/s', 4.0)):
            for shot in (None, 0.4):
                cells = []
                for b in ALL:
                    r = press(fps, 2, spd, 10, b, shot)
                    cells.append(f"{fmt(r['one'])}/{fmt(r['head'])}" + (f" STOP {r['stop']}" if r['stop'] else ''))
                P(f'   {fps:>3} fps press {name:16} shot {"none" if shot is None else "0.4 s":>5}: ' + ' | '.join(cells))
        for n in (1, 3, 10):
            cells = []
            for b in ALL:
                med, p90, hmed, never = fights(fps, n, b, 0.1)
                cells.append(f'{med:.0f}/{hmed:.0f}' + (f' never {never}' if never else ''))
            P(f'   {fps:>3} fps re-lock after a kill, N {n:>2}:          ' + ' | '.join(cells))

    P('')
    P('A. Soft start and the last shot, press 10 deg off, lag 2: ms to within 1 deg / on the head, frames the 1 deg')
    P('   cap cut the turn. The cap is on until the camera has turned 0.5 to 2x what was sent; within 1 s of a shot that')
    P('   check starts over every frame, so the cap stays on.')
    for fps in (60, 165):
        for name, spd in (('standing', 0.0), ('walking 1.5 m/s', 1.5), ('running 4 m/s', 4.0)):
            for shot in (None, 0.2, 0.5, 0.9):
                r = press(fps, 2, spd, 10, 'before', shot)
                P(f'   {fps:>3} fps {name:16} shot {"none" if shot is None else f"{shot:.1f} s":>6}: '
                  f"{fmt(r['one'])} / {fmt(r['head'])}, cap cut {r['capped']} frames")

    P('')
    P('A2. The user\'s case swept: walking NPC at 10 m, press 0.4 s after the shot, start 3 to 14 deg, lag 2 and 3.')
    P('    ms to within 1 deg / on the head per build. Over all 48 cells (60/165 fps, lag 2/3, standing/walking/running,')
    P('    3/7/10/14 deg): mean ms to within 1 deg, and cells slower than before.')
    for fps in (60, 165):
        for lag in (2, 3):
            for off in (3, 7, 14):
                cells = []
                for b in ALL:
                    r = press(fps, lag, 1.5, off, b, 0.4)
                    cells.append(f"{b} {fmt(r['one'])}/{fmt(r['head'])}")
                P(f'    {fps:>3} fps lag {lag} {off:>2} deg: ' + ' | '.join(cells))
    tot = {b: 0 for b in ALL}
    slower = {b: 0 for b in ALL}
    cells_n = 0
    for fps in (60, 165):
        for lag in (2, 3):
            for spd in (0.0, 1.5, 4.0):
                for off in (3, 7, 10, 14):
                    r = {b: press(fps, lag, spd, off, b, 0.4)['one'] for b in ALL}
                    cells_n += 1
                    for b in ALL:
                        tot[b] += r[b]
                        slower[b] += r[b] > r['before']
    P('    mean: ' + ', '.join(f'{b} {tot[b] / cells_n:.0f} ms' for b in ALL) + '; slower than before in: '
      + ', '.join(f'{b} {slower[b]}' for b in ALL) + f' of {cells_n} cells')

    P('')
    P('B. Re-lock after a kill (shot 0.1 s before the loss) against a re-lock with no shot in the last second, N = 3:')
    P('   ms from the loss, median / 90th pct to within 1 deg (the 150 ms retarget delay is inside).')
    for fps in (60, 165):
        cells = []
        for b in ALL:
            k1 = fights(fps, 3, b, 0.1)
            k2 = fights(fps, 3, b, None)
            cells.append(f'{b} {k1[0]:.0f}/{k1[1]:.0f} vs {k2[0]:.0f}/{k2[1]:.0f}')
        P(f'   {fps:>3} fps: ' + ' | '.join(cells))

    P('')
    P('C. Lead warm-up (shipped) with foot noise, no shot, gain confirmed, 10 seeds x start 1 and 10 deg per cell.')
    P('   head = median ms to on the head; dz = mean dead-zone changes in 2 s; sc / away = worst sign changes in 16')
    P('   frames (stop at 4) / worst turned-away run (stop at 6); miss = mean cm from 0.5 s; stops = any stop.')
    for fps in (60, 165):
        for lag in (2, 3):
            for dist, spd in ((10, 1.5), (10, 4.0), (5, 1.5)):
                for noise in (0.0, 0.01, 0.03):
                    cells = []
                    for b in ('before', 'warm'):
                        heads, dz, sc, aw, miss, stops = [], [], 0, 0, [], 0
                        for seed in range(10):
                            for off in (1, 10):
                                npc = Npc(dist, 0, spd, 90)
                                r = track(fps, lag, npc, cam_offset(npc, -off), b, aim_in=False, noise=noise,
                                          seed=seed)
                                if r['head'] is not None:
                                    heads.append(r['head'])
                                dz.append(r['dz'])
                                sc = max(sc, r['worst_sc'])
                                aw = max(aw, r['worst_away'])
                                miss += r['misses']
                                stops += r['stop'] is not None
                        cells.append(f"{b}: head {statistics.median(heads):.0f} dz {statistics.mean(dz):.1f} sc {sc} "
                                     f"away {aw} miss {statistics.mean(miss):.1f} stops {stops}")
                    P(f'   {fps:>3} fps lag {lag} {dist:>2} m {spd} m/s noise {noise * 100:.0f} cm: ' + ' | '.join(cells))

    P('')
    P('D. Safety: a cached gain that is wrong by r (real / cached) although it was confirmed before (a scope or another')
    P('   FOV, a setting changed without a frame gap). Press 10 deg off, standing NPC at 10 m; 8 runs per row: 60/165 fps,')
    P('   lag 2/3, shot none / 0.2 s. Worst swing past the start error (deg) and the stops. warm has the same soft start')
    P('   as before.')
    for r_gain in (-1.0, 0.33, 2.0, 3.0, 4.0):
        for b in ('before', 'cap2', 'cap3', 'nocap'):
            stops = {}
            worst = 0.0
            for fps in (60, 165):
                for lag in (2, 3):
                    for shot in (None, 0.2):
                        npc = Npc(10, 0, 0.0)
                        r = track(fps, lag, npc, cam_offset(npc, -10), b, since_shot=shot, real_gain=r_gain,
                                  trusted=True, aim_in=False, seconds=3.0)
                        key = r['stop'] or 'none'
                        stops[key] = stops.get(key, 0) + 1
                        worst = max(worst, r['swing'])
            P(f'   r {r_gain:>5} {b:6}: worst swing {worst:5.1f} deg, stops {dict(sorted(stops.items()))}')

    P('')
    P('F. Lead warm-up against a root snap: a walker (1.5 m/s, 10 m) starts 1 deg off; on frame 1 after the lock (or right')
    P('   after a restart forced by a 0.4 m step on frame 1, then the snap on frame 2) the root steps 0.10 or 0.15 m')
    P('   along the walk: "snap" = the NPC stays moved, "glitch" = one frame only. Largest and mean miss in cm from the')
    P('   snap to 0.5 s after the lock (the largest is the jump itself), worst turned-away run (stop at 6), worst sign changes (stop at 4), stops. A step over')
    P('   10 m/s x frame + 2 cm restarts the estimate (0.187 m at 60 fps, 0.081 m at 165 fps).')
    for fps in (60, 165):
        for lag in (2, 3):
            for where in ('lock', 'restart'):
                for size in (0.10, 0.15):
                    for glitch in (False, True):
                        sn = ((1, size, glitch),) if where == 'lock' else ((1, 0.4, False), (2, size, glitch))
                        cells = []
                        for b in ('before', 'warm'):
                            npc = Npc(10, 0, 1.5, 90)
                            r = track(fps, lag, npc, cam_offset(npc, -1), b, aim_in=False, snaps=sn, seconds=1.0)
                            first = int(0.5 * fps)
                            win = r['all_miss'][2:first]
                            peak = max(win)
                            mean = sum(win) / len(win)
                            cells.append(f"{b}: max {peak:.1f} mean {mean:.1f} cm away {r['worst_away']} sc {r['worst_sc']} "
                                         f"stop {r['stop'] or 'none'}")
                        P(f'   {fps:>3} fps lag {lag} after {where:7} {size:.2f} m {"glitch" if glitch else "snap  "}: '
                          + ' | '.join(cells))

    P('')
    P('E. Head point at the lock (ResolveLockedHead, from the code, not simulated): a good first read aims at the joint')
    P('   at once (no ramp: m_HasAimOffset is cleared by PickTarget). A failed first read with no seed from ChooseTarget')
    P('   aims at foot + 1.65 m, then needs 4 good reads and ramps at 3 m/s. Extra time on top of the lock:')
    for name, joint in (('standing', JOINT + OFFSET_UP), ('seated', 1.15 + OFFSET_UP)):
        gap = abs(FALLBACK - joint)
        for fps in (60, 165):
            extra = 1000 * (4 / fps + gap / 3.0)
            at10 = math.atan(gap / 10) * DEG
            P(f'   {name:8} {fps:>3} fps: points {gap * 100:.0f} cm apart ({at10:.2f} deg at 10 m), about {extra:.0f} ms '
              f'of glide')

    text = '\n'.join(out)
    print(text)
    with open('react_model_output.txt', 'w', encoding='utf-8') as fh:
        fh.write(text + '\n')
