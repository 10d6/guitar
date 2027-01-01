"""
Plays the research's demo piece and strums on the research model and on this one, for the ear and as numbers.

  OUT/piece_GUITAR.wav   each: research, a pause, the C++ model (the same gain for both)

Needs a build (build/guitar_play) and a checkout of 10d6/instrument-research, with numpy, scipy, numba and soundfile.
The research's finger lands on a string 50 ms before it stops it; here the string is damped for that long, then left.
Usage: python3 tools/listen.py ../instrument-research OUT
"""
import os, subprocess, sys
import numpy as np, soundfile as sf

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); FS = 48000
BANDS = (80, 160, 300, 1000, 2000, 4000, 8000, 16000)


def main(research, out):
    sys.path.insert(0, os.path.join(research, "tools", "analysis"))
    import guitar_model as M, guitar_play as P
    heard = []
    def both(g, ev, seconds, eq=None, **k):
        """Stands in for the research's render(): plays the same events on both models."""
        lines = []
        for q in ev:
            s = q["string"]
            if q.get("stop"):
                lines += [(q["t"] - .05, f"damp {s} 350")]                 # at the end it would be still; the next pluck frees it
                continue
            L = g.s["L"] / 2 ** (q.get("fret", 0) / 12)
            lines.append((q["t"], f"pluck {s} {s} {q.get('fret', 0)} {q.get('mm', 1.5)} {q['beta'] * L * 1e3} {q['width_mm']} {q.get('touch_db', g.touch)} {q.get('angle', 35)}"))
        score = "".join(f"{max(t, 0):.6f} {l}\n" for t, l in sorted(lines, key=lambda v: v[0]))
        path = os.path.join(out, "listen.f32")
        subprocess.run([os.path.join(ROOT, "build", "guitar_play"), path, kind, str(FS), str(seconds)], input=score, text=True, check=True)
        heard.append((M.render(g, ev, seconds, eq=eq), np.fromfile(path, np.float32).astype(float))); os.remove(path)
        return heard[-1][0]
    P.render = both; os.makedirs(out, exist_ok=True)
    for kind, preset in (("nylon", "nylon_mis"), ("steel", "steel_meta")):
        g, eq = M.preset(preset); heard.clear()
        P.piece(g, eq, kind == "steel"); P.strum(g, eq, kind == "steel"); parts = []
        for name, (a, b) in zip(("piece", "strum"), heard):
            n = min(len(a), len(b)); a, b = a[:n], b[:n]; f = np.fft.rfftfreq(n, 1 / FS); A, B = (np.abs(np.fft.rfft(v)) ** 2 for v in (a, b))
            print(f"{kind} {name}: this model less the research, dB, by band from {BANDS[0]} Hz:",
                  *("%+.1f" % (10 * np.log10(B[(f >= lo) & (f < hi)].sum() / A[(f >= lo) & (f < hi)].sum())) for lo, hi in zip(BANDS, BANDS[1:])))
            k = .8 / max(np.abs(a).max(), np.abs(b).max()); parts += [k * a, np.zeros(FS // 2), k * b, np.zeros(FS)]
        sf.write(os.path.join(out, f"piece_{kind}.wav"), np.concatenate(parts), FS, subtype="PCM_16")


if __name__ == "__main__":
    if len(sys.argv) != 3: sys.exit(__doc__)
    main(os.path.abspath(sys.argv[1]), sys.argv[2])
