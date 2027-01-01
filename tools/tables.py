"""
Generates the guitars' tables and reference numbers from the research model.

  src/model/Tables.h           two guitars: strings, body, sound hole, radiation, and how they are plucked at three strengths
  tests/reference/notes.csv    what the research model plays: every string, frets 0-19, soft, medium and hard, both guitars
  tests/reference/traces.csv   its sound, sample for sample, for a few short scenes (TRACES below)
  tests/reference/targets.csv  the same kind of numbers for the recorded guitars, as measured in the research

The model lives in 10d6/instrument-research (tools/analysis/guitar_*.py; private). Its commit is recorded in what this writes.
Nothing in the references is random.

Usage (needs numpy, scipy, numba; about 5 minutes on two cores):
  python3 tools/tables.py ../instrument-research            write the files
  python3 tools/tables.py ../instrument-research --check    make them again and compare with the ones here
"""
import csv, json, os, re, subprocess, sys
for v in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS", "NUMBA_NUM_THREADS"): os.environ[v] = "1"
from multiprocessing import Pool
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = ("src/model/Tables.h", "tests/reference/notes.csv", "tests/reference/traces.csv", "tests/reference/targets.csv")
FS, FRETS = 48000, 19
STRENGTHS = ("soft", "medium", "hard")
MM = (.8, 1.6, 3.)                                              # how far the string is pulled: the research's pp, mf and ff
GUITARS = dict(                                                  # the order is the Guitar parameter's: never reorder
    nylon=dict(preset="nylon_mis", names=("pp", "mf", "ff"), measured="guitar_nylon_iowa", plucks="guitar_nylon_mis", core=5e9),
    steel=dict(preset="steel_meta", names=("soft", "medium", "hard"), measured="guitar_steel_meta", plucks="guitar_steel_meta", core=2e11))
PARTIALS, DROPS = 16, 8                                          # in notes.csv
WINDOW, FIRST, SECOND, STEP = .3, .05, .55, .02                   # s: where partials are measured, and how far apart for pitch
FLOOR = -70.                                                     # dB below the strongest partial: below this they are only rounding
# name: guitar, stretching on, notes (release time, string, fret, strength, silence only?)
TRACES = dict(
    steel_alone=("steel", True, ((0, 5, 3, 2, False),)),
    steel_no_stretch=("steel", False, ((0, 5, 3, 2, False),)),
    steel_refret=("steel", True, ((0, 3, 2, 1, False), (.12, 3, 4, 1, False))),
    nylon_beside=("nylon", True, ((0, 6, 0, 1, False), (.08, 4, 5, 2, False))),
    nylon_stopped=("nylon", True, ((0, 2, 1, 1, False), (.12, 2, 1, 1, True))))
TRACE_STEP, TRACE_LENGTH = 7, .25                                # every 7th sample at 48 kHz; seconds


def load(path, kind):
    """The guitar, its radiation curve, and the settings it is plucked with."""
    sys.path.insert(0, os.path.join(path, "tools", "analysis"))
    import guitar_model as M
    with open(os.path.join(path, "data/plucked_string_model/guitar_sets.json")) as f: S = json.load(f)[GUITARS[kind]["preset"]]
    g, eq = M.preset(GUITARS[kind]["preset"])
    return M, g, eq, S


def pluck(g, S, kind, t, string, fret, k, stop=False):
    name = GUITARS[kind]["names"][k]
    q = dict(t=t, string=string, fret=fret, mm=MM[k], width_mm=S["width_mm"][name], touch_db=S["touch_db"][name],
             beta=S["pluck_from_bridge_m"]["median"] / (g.s["L"] / 2 ** (fret / 12)))
    return dict(t=t, string=string, fret=fret, stop=True) if stop else q


def line(y, hz, t):
    """Complex amplitude at hz over WINDOW seconds from t, Hann-weighted. A sine of amplitude 1 gives 1."""
    n = int(round(WINDOW * FS)); a = int(round(t * FS)); w = .5 - .5 * np.cos(2 * np.pi * np.arange(n) / n)
    return 2 * np.sum(y[a:a + n] * w * np.exp(-2j * np.pi * hz * np.arange(a, a + n) / FS)) / w.sum()


def measure(y, partials):
    """Peak, level over 0.5 s, level of the first 20 ms, the lowest partial's pitch, partials' levels, and their fall in 0.5 s."""
    db = lambda v: 20 * np.log10(max(float(v), 1e-12)); rms = lambda v: np.sqrt(np.mean(v ** 2))
    A = [line(y, f, FIRST) for f in partials[:PARTIALS]]; f1 = partials[0]
    turn = np.angle(line(y, f1, FIRST + STEP) / A[0]) / (2 * np.pi * STEP)
    lv = [db(abs(a)) for a in A]; top = max(lv); rel = [max(v - top, FLOOR) for v in lv] + [FLOOR] * (PARTIALS - len(lv))
    late = [db(abs(line(y, f, SECOND))) for f in partials[:DROPS]]
    drop = [lv[i] - late[i] if rel[i] > FLOOR else 0. for i in range(len(late))]
    return [db(np.abs(y).max()), db(rms(y[:FS // 2])), db(rms(y[:FS // 50])), f1 + turn, top], rel, drop


def note(job):
    path, kind, string, fret, k = job
    M, g, eq, S = load(path, kind)
    y = M.render(g, [pluck(g, S, kind, 0, string, fret, k)], SECOND + WINDOW + .05, eq=eq)
    head, rel, drop = measure(y, g.string(string - 1, fret)[0])
    return [kind, STRENGTHS[k], string, fret] + ["%.2f" % v for v in head[:3]] + ["%.3f" % head[3], "%.2f" % head[4]] + ["%.1f" % v for v in rel] + ["%.1f" % v for v in drop]


def traces(path):
    """Bridge acceleration (raw) and the finished sound (out) for each scene."""
    T = {}
    for name, (kind, stretch, notes) in TRACES.items():
        M, g, eq, S = load(path, kind)
        if not stretch: g.stretch = 0.
        ev = [pluck(g, S, kind, *n) for n in notes]
        for what, raw in (("raw", True), ("out", False)): T[f"{name}_{what}"] = M.render(g, ev, TRACE_LENGTH, eq=eq, raw=raw)[::TRACE_STEP]
    return T


def targets(path):
    rows = []
    for kind, G in GUITARS.items():
        P = {}
        d = os.path.join(path, "data")
        with open(f"{d}/pizzicato_measurements/{G['measured']}_partials.csv") as f:
            for r in csv.DictReader(f): P.setdefault(r["note"], {})[int(r["n"])] = (r["level_db"], r["sigma_per_s"])
        with open(f"{d}/plucked_string_model/{G['plucks']}_plucks.csv") as f: place = {r["note"]: r["pluck_m"] for r in csv.DictReader(f)}
        with open(f"{d}/pizzicato_measurements/{G['measured']}_notes.csv") as f:
            for r in csv.DictReader(f):
                p = P.get(r["note"], {}); cell = lambda n, j: p[n][j] if n in p else ""
                rows.append([kind, STRENGTHS[G["names"].index(r["dynamic"])], r["string"], r["fret"], r["level_db"], r["centroid_hz"], r["f0_hz"], r["B"], place.get(r["note"], "")]
                            + [cell(n, 0) for n in range(1, PARTIALS + 1)] + [cell(n, 1) for n in range(1, PARTIALS + 1)])
    return rows


def header(path, commit):
    g_ = lambda x: "%.12g" % x; row = lambda v: "{" + ", ".join(g_(x) for x in v) + "}"
    o = ["// Generated by tools/tables.py from the research model: don't edit by hand.", f"// instrument-research {commit}",
         "// Strings, bodies and their fits rest on Woodhouse et al. (2012) and Carcagno et al. (2018), both CC BY 4.0: see README.md.",
         "#pragma once", "", "namespace guitar {", "",
         "// These are physical constants, not filter coefficients, so they serve every sample rate.",
         "struct StringSpec {", "  int midi;               // open, sounding pitch", "  double massPerLength;   // kg/m. Tension follows: mass (2 L f)^2",
         "  double stiffness;       // B of the open string; doubles every 6 frets", "  double lossFriction, lossBending, lossAir;   // eta_F, eta_B, eta_A (1/s) in Woodhouse's equation 4",
         "  double coreStiffness;   // N: how hard the core resists being stretched (EA)", "  double levelDb, shelfDb; // this string's own level, and shelf on the touch", "};", "",
         "// A resonance of the body: moves the bridge along (up, across), a unit vector.",
         "struct BodyMode { double hz, q, kg, up, across; };", "",
         "struct Point { double hz, db; };", "",
         "// How the research plucks at one strength.", "struct Stroke {", "  double pull;      // m", "  double halfWidth; // m, contact with the finger or pick",
         "  double touchDb;   // shelf on the pluck: 0 below kTouchLowHz, this much above kTouchHighHz", "};", "",
         "inline constexpr int kMaxBodyModes = 64, kRadiationPoints = 17;", "", "struct GuitarSpec {", "  const char* name;", "  double length;         // m, nut to bridge",
         "  StringSpec strings[6]; // 1 (highest) to 6", "  double openLevelDb, openShelfDb;   // added on open strings", "  double stretch;        // share of the lengthwise pull that rocks the bridge",
         "  double pluckPlace;     // m from the bridge", "  Stroke strokes[3];     // soft, medium, hard", "  double holeDamping, holeSquared;   // the air in the hole against its own opening: s^2 + c s + w^2, 1/s and 1/s^2",
         "  Point radiation[kRadiationPoints];   // from the body to the microphone: straight lines on a log axis, held beyond the ends",
         "  int bodyModeCount;", "  BodyMode body[kMaxBodyModes];", "};", "",
         f"inline constexpr int kFrets = {FRETS};                 // the highest fret any reference covers on every string",
         "inline constexpr double kHighestPartialHz = 16000;  // string modes above this are left out",
         "inline constexpr double kTouchLowHz = 500, kTouchHighHz = 1200;",
         "inline constexpr double kPluckAngle = 35;           // degrees from the top's plane",
         "inline constexpr double kSphereHz = 250;            // the radiating sphere's low-pass",
         "inline constexpr double kFingerDamping = 350;       // 1/s, a finger resting on a string",
         "inline constexpr int kLengthwiseModes = 10;", "inline constexpr double kLengthwiseQ = 150, kSlopeTopHz = 8000;   // the stretching uses partials up to this", "",
         f"inline constexpr GuitarSpec kGuitars[{len(GUITARS)}] = {{"]
    for kind, G in GUITARS.items():
        M, g, eq, S = load(path, kind); s, b = g.s, g.balance
        d = (s["B"] * 64 * g.T * s["L"] ** 2 / (np.pi ** 3 * G["core"])) ** .25; EA = G["core"] * np.pi / 4 * d ** 2     # as in render()
        z = g.hole()
        if z is None or g.fmax != 16000 or g.mic != 1 or len(eq[0]) != 17 or len(g.body) > 64: sys.exit(f"{kind}: the research model has changed shape")
        o += [f"  {{\"{kind}\", {g_(s['L'])}, {{"]
        o += ["    " + row([M.OPEN[i], s["mu"][i], s["B"][i], s["etaF"][i], s["etaB"][i], s["etaA"][i], EA[i], b["string_db"][i], b["string_shelf_db"][i]]) + "," for i in range(6)]
        o += [f"  }}, {g_(b['open_db'])}, {g_(b['open_shelf_db'])}, {g_(g.stretch)}, {g_(S['pluck_from_bridge_m']['median'])}, {{"
              + ", ".join(row([MM[k] * 1e-3, S["width_mm"][n] * 1e-3, S["touch_db"][n]]) for k, n in enumerate(G["names"])) + "},",
              f"  {g_(-2 * z.real)}, {g_(abs(z) ** 2)}, {{", "    " + ", ".join(row(p) for p in zip(*eq)) + f"}}, {len(g.body)}, {{"]
        o += ["    " + row([*m, *u]) + "," for m, u in zip(g.body, g.u)] + ["  }},"]
    return "\n".join(o + ["};", "", "}  // namespace guitar", ""])


def make(path):
    git = lambda *a: subprocess.run(["git", "-C", path, *a], capture_output=True, text=True, check=True).stdout.strip()
    if git("status", "--porcelain", "tools/analysis", "data/plucked_string_model", "data/pizzicato_measurements"):
        sys.exit("instrument-research has uncommitted changes: commit them first, so the recorded commit is true")
    commit = git("rev-parse", "--short=10", "HEAD"); head = f"# generated by tools/tables.py from instrument-research {commit}\n"
    text = lambda names, rows: head + ",".join(names) + "\n" + "".join(",".join(map(str, r)) + "\n" for r in rows)
    T = traces(path)                                                                # first, so the compiled model is cached for the workers
    with Pool(os.cpu_count()) as P: N = P.map(note, [(path, kind, s, f, k) for kind in GUITARS for k in range(3) for s in range(1, 7) for f in range(FRETS + 1)], 8)
    p = range(1, PARTIALS + 1)
    notes = text("guitar strength string fret peak_db level_db start_db f1_hz top_db".split() + [f"p{n}_db" for n in p] + [f"fall{n}_db" for n in range(1, DROPS + 1)], N)
    trace = text(["sample"] + list(T), [[i * TRACE_STEP] + ["%.7g" % v[i] for v in T.values()] for i in range(len(next(iter(T.values()))))])
    target = text("guitar strength string fret level_db centroid_hz f0_hz B pluck_m".split() + [f"p{n}_db" for n in p] + [f"decay{n}_per_s" for n in p], targets(path))
    return header(path, commit), notes, trace, target


NUMBER = re.compile(r"(?<![A-Za-z_0-9.])-?\d+(?:\.\d+)?(?:e[-+]?\d+)?")


def compare(name, new):
    """Another machine can differ in the last digits: numbers may differ by 1 part in a million, or by one unit in notes.csv's last place."""
    with open(os.path.join(ROOT, name)) as f: old = f.read()
    skip = lambda s: "\n".join(l for l in s.split("\n") if "instrument-research " not in l)
    old, new = skip(old), skip(new)
    if NUMBER.sub("#", old) != NUMBER.sub("#", new): return f"{name}: the text or layout differs"
    tol = .11 if name.endswith("notes.csv") else 1e-5 if name.endswith("traces.csv") else 1e-12
    bad = sum(abs(float(a) - float(b)) > max(tol, 1e-6 * abs(float(a))) for a, b in zip(NUMBER.findall(old), NUMBER.findall(new)))
    return f"{name}: {bad} numbers differ" if bad else None


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if a != "--check"]
    if len(args) != 1: sys.exit(__doc__)
    out = make(os.path.abspath(args[0]))
    if "--check" in sys.argv:
        bad = [b for b in map(compare, FILES, out) if b]
        print("\n".join(bad) or "OK: the tables are what the research model gives"); sys.exit(bool(bad))
    for name, t in zip(FILES, out):
        with open(os.path.join(ROOT, name), "w") as f: f.write(t)
        print(name, len(t) // 1024, "KB")
