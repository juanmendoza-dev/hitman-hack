"""Head bone scratch model: the tracking law of StepTracking (hard lock predictor + lead) on yaw and pitch, with the
dead zone, the oscillation stop counter and the turned-away counter, fed by a head point that comes from a bone read.

Questions:
 A. Lead velocity from the foot (root) or from the bone head point?
 B. Does a bone <-> fallback switch on the locked target (seated NPC: 0.5 m jump) trip the oscillation stop, and does a
    rate limit on the head point's offset from the foot fix it?
Camera at the origin, no orbit (rho = 1), gain known exactly, lag L frames (input sent at frame k shows at k + L).
"""
import math, random, sys

DEG = 180 / math.pi


def angles(p):
    x, y, z = p
    return math.atan2(y, x) * DEG, math.atan2(z, math.hypot(x, y)) * DEG


def wrap(a):
    return (a + 180) % 360 - 180


def dz_deg(metres, dist, cap):
    return min(cap, math.atan(metres / dist) * DEG)


def run(fps, lag, seconds, target, lead_from, k=0.4, lead=1.0, seed=0, head_mode=None):
    """target(t) -> (foot, head_point, source) ; head_mode handled inside target. Returns metrics."""
    dt = 1 / fps
    n = int(seconds * fps)
    cam = [0.0, 0.0]  # yaw, pitch of the camera
    foot0, head0, _ = target(0)
    cam = list(angles(head0))  # start on the head
    pending = [[0.0, 0.0] for _ in range(lag)]
    last_u = [0.0, 0.0]
    vel = [0.0, 0.0, 0.0]
    samples = 0
    last_pos = None
    in_dz = False
    last_e = [float('nan'), float('nan')]
    sign = [0, 0]
    changes = [0, 0]  # bit masks, 16 frames
    sent_hist = 0
    worst_changes = 0
    osc_stops = 0
    away = 0
    worst_away = 0
    dz_changes = 0
    restarts = 0
    misses = []
    last_cam = list(cam)
    for f in range(n):
        t = f * dt
        # apply inputs that land this frame
        land = pending.pop(0)
        cam[0] += land[0]
        cam[1] += land[1]
        foot, head, src = target(t)
        dist = math.sqrt(sum(c * c for c in head))
        ay, ap = angles(head)
        e = [wrap(ay - cam[0]), ap - cam[1]]
        # miss at the target, metres (true head joint is what we score against: target returns it as 4th? use head)
        miss = math.hypot(e[0], e[1]) / DEG * dist
        if t >= 1.0:
            misses.append(miss)
        # lead estimate
        pos = foot if lead_from == 'foot' else head
        if last_pos is not None:
            step = [pos[i] - last_pos[i] for i in range(3)]
            v_new = [vel[i] + (step[i] / dt - vel[i]) * (dt / (0.08 + dt)) for i in range(3)]
            sp = math.sqrt(sum(c * c for c in v_new))
            if math.sqrt(sum(c * c for c in step)) > 10 * dt + 0.02:
                vel = [0, 0, 0]
                samples = 0
                restarts += 1
            else:
                vel = v_new if sp <= 10 else [c * 10 / sp for c in v_new]
                samples = min(samples + 1, 4)
        last_pos = pos
        w = [0.0, 0.0]
        if lead > 0 and samples >= 4:
            ahead = [head[i] + vel[i] * min(dt, 1 / 30) for i in range(3)]
            by, bp = angles(ahead)
            w = [lead * wrap(by - ay), lead * (bp - ap)]
        enter = dz_deg(0.03, dist, 0.2)
        restart = dz_deg(0.06, dist, 0.4)
        # turned away: camera moved against last frame's error
        le = math.hypot(last_e[0], last_e[1]) if not math.isnan(last_e[0]) else 0
        if le > restart and sent_hist != 0:
            turn = [wrap(cam[0] - last_cam[0]), cam[1] - last_cam[1]]
            along = (turn[0] * last_e[0] + turn[1] * last_e[1]) / le
            away = away + 1 if along < -0.01 else 0
        else:
            away = 0
        worst_away = max(worst_away, away)
        # oscillation
        floor = max(restart, 0.25)
        for a in range(2):
            changes[a] = (changes[a] << 1) & 0xFFFF
            if abs(e[a]) > floor:
                s = 1 if e[a] > 0 else -1
                if sent_hist != 0 and sign[a] != 0 and s != sign[a]:
                    changes[a] |= 1
                sign[a] = s
        c_now = max(bin(changes[0]).count('1'), bin(changes[1]).count('1'))
        worst_changes = max(worst_changes, c_now)
        if c_now >= 4:
            osc_stops += 1
            changes = [0, 0]  # count separate stop events
        size = max(abs(e[0]), abs(e[1]))
        change = max(abs(e[0] - last_e[0]), abs(e[1] - last_e[1])) if not math.isnan(last_e[0]) else 1e9
        was = in_dz
        in_dz = (not size > restart) if in_dz else (size < enter and change < 0.02)
        if in_dz != was:
            dz_changes += 1
        if in_dz:
            u = list(w)
        else:
            u = [k * (e[a] - last_u[a] + w[a]) + w[a] for a in range(2)]
        mag = math.hypot(u[0], u[1])
        cap = 720 * min(dt, 1 / 30)
        if mag > cap:
            u = [c * cap / mag for c in u]
        sent = u[0] != 0 or u[1] != 0
        sent_hist = ((sent_hist << 1) | (1 if sent else 0)) & 0b111
        pending.append(u)
        last_u = u
        last_e = e
        last_cam = list(cam)
    misses.sort()
    return {
        'mean_cm': 100 * sum(misses) / len(misses),
        'p95_cm': 100 * misses[int(0.95 * len(misses))],
        'max_cm': 100 * misses[-1],
        'osc_stops': osc_stops,
        'worst_changes': worst_changes,
        'worst_away': worst_away,
        'dz_changes': dz_changes,
        'restarts': restarts,
    }


# ---- A. Lead source ----
def walker(dist, speed, bob=0.025, sway=0.02, lean=0.03):
    def f(t):
        foot = (dist, -3 + speed * t, -1.6)  # camera at 1.6 m eye height
        z = 1.55 + bob * math.sin(2 * math.pi * 1.9 * t)
        y = sway * math.sin(2 * math.pi * 0.95 * t)
        x = lean * math.sin(2 * math.pi * 0.3 * t)  # slow forward lean (animation)
        head = (foot[0] + x, foot[1] + y, foot[2] + z)
        return foot, head, 'bone'
    return f


print("A. Lead velocity source, head joint as the aim point (bone read every frame), 4 s, error after 1 s")
print("   walker: root 1.5 or 4 m/s crossing, head bob +-2.5 cm at 1.9 Hz, sway +-2 cm at 0.95 Hz, lean +-3 cm at 0.3 Hz")
for dist, speed in ((10, 1.5), (5, 1.5), (10, 4.0)):
    for fps in (60, 165):
        for lag in (2, 3):
            row = []
            for src in ('foot', 'head'):
                r = run(fps, lag, 4, walker(dist, speed), src)
                row.append(r)
            a, b = row
            print(f"   {dist:>2} m {speed} m/s {fps:>3} fps lag {lag}: foot mean {a['mean_cm']:.1f} p95 {a['p95_cm']:.1f} "
                  f"max {a['max_cm']:.1f} cm dz {a['dz_changes']} sc {a['worst_changes']} | head mean {b['mean_cm']:.1f} "
                  f"p95 {b['p95_cm']:.1f} max {b['max_cm']:.1f} cm dz {b['dz_changes']} sc {b['worst_changes']}")

# Bone/fallback switching with the lead on the head point: the jump restarts it.
# ---- B. Source switching on a seated NPC ----
def seated(dist, p_fail, rate_limit, seed, hold=3, head_height=1.65, joint=1.15, fps=60):
    rng = random.Random(seed)
    state = {'held': 0, 'has': False, 'off': None, 'last_t': None}

    def f(t):
        foot = (dist, 0.5, -1.6)
        ok = rng.random() >= p_fail
        if ok:
            state['has'] = True
            state['held'] = 0
            target = joint
        elif state['has'] and state['held'] < hold:
            state['held'] += 1
            target = joint
        else:
            state['has'] = False
            target = head_height
        cur = state['off']
        if cur is None or rate_limit is None:
            cur = target
        else:
            dt = 1 / fps
            step = target - cur
            lim = rate_limit * dt
            cur = cur + max(-lim, min(lim, step))
        state['off'] = cur
        head = (foot[0], foot[1], foot[2] + cur)
        return foot, head, 'x'
    return f


print("\nB. Seated NPC, head joint 1.15 m, fallback 1.65 m; each read fails with probability p (independent), hold 3")
print("   frames then fallback. Oscillation stop events (4 sign changes in 16 frames) per 10 s, worst turned-away run")
for dist in (3, 10):
    for fps in (60, 165):
        for p in (0.2, 0.5, 0.8):
            parts = []
            for rl in (None, 3.0, 2.0):
                stops = 0
                worst_away = 0
                worst_sc = 0
                for seed in range(10):
                    r = run(fps, 2, 10, seated(dist, p, rl, seed, fps=fps), 'foot')
                    stops += r['osc_stops']
                    worst_away = max(worst_away, r['worst_away'])
                    worst_sc = max(worst_sc, r['worst_changes'])
                name = 'step' if rl is None else f'{rl:.0f} m/s'
                parts.append(f"{name}: {stops / 10:.1f} stops, away {worst_away}, sc {worst_sc}")
            print(f"   {dist:>2} m {fps:>3} fps p {p}: " + " | ".join(parts))

# B2: a genuine fast head move relative to the foot under the rate limit (NPC ducks 0.5 m in 0.25 s = 2 m/s).
print("\nB2. Rate limit cost on a real move: the head joint drops 0.5 m in 0.25 s (2 m/s) at 1 s, bone read every frame")
for rl in (None, 3.0, 2.0):
    for fps in (60, 165):
        def duck(t, fps=fps, rl=rl, st={}):
            foot = (10, 0.5, -1.6)
            joint = 1.55 - 0.5 * min(1, max(0, (t - 1.0) / 0.25))
            cur = st.get('off')
            if cur is None or rl is None:
                cur = joint
            else:
                lim = rl / fps
                cur += max(-lim, min(lim, joint - cur))
            st['off'] = cur
            return foot, (foot[0], foot[1], foot[2] + cur), 'x'
        # score against the true joint: run aims at the limited point, so compute the lag separately
        lagmax = 0
        st = {}
        for f in range(int(2 * fps)):
            t = f / fps
            joint = 1.55 - 0.5 * min(1, max(0, (t - 1.0) / 0.25))
            cur = st.get('off')
            if cur is None or rl is None:
                cur = joint
            else:
                lim = rl / fps
                cur += max(-lim, min(lim, joint - cur))
            st['off'] = cur
            lagmax = max(lagmax, abs(cur - joint))
        name = 'step' if rl is None else f'{rl:.0f} m/s'
        print(f"   {name:>7} {fps} fps: aimed point trails the joint by at most {100 * lagmax:.1f} cm")
