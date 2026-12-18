"""As-built ResolveLockedHead logic (hold 3, back after 4 good reads, ramp 3 m/s only after a joint<->fallback change)
fed into hb_model.run. Seated NPC (joint 1.15 m, fallback 1.65 m), reads failing at random, and a walking NPC whose
reads fail in bursts."""
import importlib.util, io, contextlib, math, random, sys
spec = importlib.util.spec_from_file_location("hb", "hb_model.py")
hb = importlib.util.module_from_spec(spec)
with contextlib.redirect_stdout(io.StringIO()):
    spec.loader.exec_module(hb)

HOLD, BACK, SPEED = 3, 4, 3.0

def resolver(fps, joint_fn, fail_fn, head_height=1.65):
    st = dict(has=False, off=None, held=0, fb=False, good=0, aim=None, wasfb=False, blend=False, fbframes=0)
    def f(t):
        foot, joint = joint_fn(t)
        ok = not fail_fn(t)
        st['good'] = min(st['good'] + 1, BACK) if ok else 0
        if ok and (not st['fb'] or st['good'] >= BACK):
            st.update(fb=False, has=True, off=[joint[i] - foot[i] for i in range(3)], held=0); target = st['off']; isfb = False
        elif not ok and st['has'] and st['held'] < HOLD:
            st['held'] += 1; target = st['off']; isfb = False
        else:
            st.update(fb=True, has=False); target = [0, 0, head_height]; isfb = True
        st['fbframes'] += isfb
        if st['aim'] is None:
            st['aim'] = list(target)
        else:
            st['blend'] = st['blend'] or isfb != st['wasfb']
            step = [target[i] - st['aim'][i] for i in range(3)]
            ln = math.sqrt(sum(c * c for c in step)); lim = SPEED / fps
            if st['blend'] and ln > lim:
                st['aim'] = [st['aim'][i] + step[i] * lim / ln for i in range(3)]
            else:
                st['aim'] = list(target); st['blend'] = False
        st['wasfb'] = isfb
        return foot, tuple(foot[i] + st['aim'][i] for i in range(3)), 'x'
    return f, st

print("As built: oscillation stops per 10 s (10 seeds), worst sign changes in 16 frames, worst turned-away run, % on fallback")
for name, mk in (("seated, still", lambda d: (lambda t: ((d, 0.5, -1.6), (d, 0.5, -1.6 + 1.15))))
                 , ("walker 1.5 m/s", lambda d: (lambda t: ((d, -3 + 1.5 * t, -1.6), (d, -3 + 1.5 * t, -1.6 + 1.55 + 0.025 * math.sin(2 * math.pi * 1.9 * t)))))):
    for dist in (3, 10):
        for fps in (60, 165):
            parts = []
            for p in (0.0, 0.2, 0.5, 0.8, 0.95):
                stops = 0; wsc = 0; waway = 0; fb = 0
                for seed in range(10):
                    rng = random.Random(seed)
                    f, st = resolver(fps, mk(dist), lambda t, rng=rng, p=p: rng.random() < p)
                    r = hb.run(fps, 2, 10, f, 'foot')
                    stops += r['osc_stops']; wsc = max(wsc, r['worst_changes']); waway = max(waway, r['worst_away']); fb += st['fbframes']
                parts.append(f"p{p}: {stops/10:.1f}/{wsc}/{waway}/{100*fb/(10*10*fps):.0f}%")
            print(f"  {name:15} {dist:>2} m {fps:>3} fps  " + "  ".join(parts))
