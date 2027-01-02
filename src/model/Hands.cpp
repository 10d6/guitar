#include "Hands.h"

#include <algorithm>
#include <cmath>

#include "Even.h"

namespace guitar {
namespace {
constexpr double kDecay = 6.907755;       // 60 dB, in nepers
constexpr double kRestingHand = 30;       // 1/s: strings nobody plays, with Ring at 0
constexpr double kStill = 1e-3;           // m/s; a medium pluck starts near 1
constexpr double kFade = 0.012;           // s
constexpr double kTaken = 1000;           // the cost of a held note's string: more than any stretch
constexpr double kStuck = 3;              // a note that costs more is worth planning the hand again for
constexpr double kHandRests = 2;          // s without a pluck or a key down, and the hand goes back to the first fret
constexpr double kLanding = 0.005;        // s
constexpr double kTogether = 0.03;         // s: keys closer than this are a chord, not a slur
constexpr int kMostBeside = 2;             // other notes held while one is slurred: with more it is a chord being changed
constexpr double kHammerReach = 5.5, kSlideReach = 12.5;     // semitones
constexpr double kComesBack = 0.02;        // s: two keys let go this close together were let go at once
constexpr double kTap = 0.36, kPullOff = 0.5;                // of the pull a pluck as hard would have
constexpr double kPassing = 0.42, kArriving = 1.05;          // of a hammer-on: a sliding finger at each fret it passes, and where it stops
constexpr double kTouch = 360, kTouches = 0.3, kLifts = 0.05;    // 1/s, s, s: a harmonic's finger, until it lifts and while it does
constexpr double kHarmonicDb[5] = {0, 0, -0.5, 6.5, 8.5};         // players pluck the higher ones harder
constexpr double kPalmDullDb = 9, kUsualPalm = 200;              // a pluck under the palm is rounder: dB off its highs, at this 1/s
constexpr double kScrape = 0.006, kScrapeRiseDb = 11, kVaryScrape = 5;   // N at medium strength; dB more at hard, less at soft; dB, standard deviation
constexpr double kGoesBack = 0.01;         // s: a bent string that was let go, following the wheel back
constexpr double kUsualPlace = 0.12;      // m from the bridge, where a touch's pull is meant for
constexpr double kFurthest = 0.56;        // of the string's length from the bridge: no further than past the middle
// The fret a pitch would be at: below the open string it is that string, slacker, and counts below 0.
int fretFor(const GuitarSpec& g, int string, double pitch) { return static_cast<int>(std::floor(pitch + 0.5)) - g.strings[string].midi; }
constexpr double kSoftPull = 0.0008, kMediumPull = 0.0016, kHardPull = 0.003;   // m, the research's
constexpr double kBrightLoudness[2][2] = {{0.2, 0.32}, {0.27, 0.45}};   // dB louder per dB of Brightness: nylon, steel; down, up
constexpr double kRadian = 0.017453292519943295;
constexpr double kFlattest = 15, kSteepest = 70;             // degrees: a pluck along the top itself would hardly be heard
constexpr double kVaryPlace = 0.12, kVaryLevel = 1, kVaryTone = 1.5, kVaryAngle = 8;     // standard deviations with Variation at 1: share, dB, dB, degrees

// A number near 0, standard deviation 1, never past 2.5: the same for the same pluck.
double chance(std::uint64_t pluck, int which) {
  std::uint64_t x = pluck * 0x9E3779B97F4A7C15ull + static_cast<std::uint64_t>(which + 1) * 0xD1B54A32D192ED03ull;
  double sum = 0;
  for (int i = 0; i < 6; ++i) {
    x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 27; x *= 0x94D049BB133111EBull; x ^= x >> 31;
    sum += static_cast<double>(x >> 11) / 9007199254740992.0 - 0.5;
  }
  return std::clamp(sum * 1.41421356, -2.5, 2.5);
}
}  // namespace

Pluck touch(const GuitarSpec& spec, double velocity, double dynamics) {
  const double v = std::clamp(velocity, 0.0, 1.0);
  const double hard = dynamics <= 1 ? 0.5 + (v - 0.5) * dynamics : 1 - (1 - v) * dynamics;      // below 0: softer than the softest
  const double tone = std::clamp(hard, 0.0, 1.0);
  const int k = tone < 0.5 ? 0 : 1;
  const double t = 2 * tone - k;
  const Stroke &a = spec.strokes[k], &b = spec.strokes[k + 1];
  Pluck p;
  p.pull = kMediumPull * std::pow(hard < 0.5 ? kMediumPull / kSoftPull : kHardPull / kMediumPull, 2 * hard - 1);
  p.halfWidth = a.halfWidth + (b.halfWidth - a.halfWidth) * t;
  p.touchDb = a.touchDb + (b.touchDb - a.touchDb) * t;
  p.place = spec.pluckPlace;
  p.hardness = tone;
  return p;
}

void brighten(Pluck& p, int guitar, double db) {
  p.touchDb += db;
  p.gain *= std::pow(10.0, -kBrightLoudness[guitar][db > 0] * db / 20);
}

double evenShelf(const GuitarSpec& spec, int string) {
  const auto shelf = [&](int i) { return spec.strings[std::clamp(i, 0, 5)].shelfDb; };
  return (shelf(string - 1) + shelf(string + 1) - 2 * shelf(string)) / 4;
}

void Hands::prepare(double sampleRate) {
  rate_ = sampleRate;
  for (auto& g : guitars_) { g.prepare(sampleRate); g.setSpec(kGuitars[now_.guitar]); }
  for (int i = 0; i < kPlaces; ++i) strings_[i] = {};
  for (int i = 0; i < kOwn; ++i) strings_[i].string = i;
  fade_ = 0;
  count_ = look_ = 0;
  hand_ = 1;
  idle_ = 0;
}

void Hands::swap() {
  if (!guitars_[playing_].asleep()) {
    playing_ ^= 1;
    fade_ = 1;
  }
  guitars_[playing_].setSpec(kGuitars[now_.guitar]);
  for (int i = 0; i < kPlaces; ++i) strings_[i] = {};
  for (int i = 0; i < kOwn; ++i) strings_[i].string = i;
}

void Hands::stop() { swap(); }

void Hands::hush() {
  for (String& s : strings_) s.hushed = true;
}

void Hands::set(const Settings& s) {
  const bool other = s.guitar != now_.guitar || s.keyboard != now_.keyboard;
  now_ = s;
  if (other) swap();
}

int Hands::fretAt(int string, double pitch) const { return fretFor(kGuitars[now_.guitar], string, pitch); }

Hands::Neck Hands::look() const {
  Neck n;
  n.hand = hand();
  for (int i = 0; i < kPlaces; ++i) {
    const String& s = strings_[i];
    if (!s.id || s.on < 0) continue;
    n.at[s.on] = i;
    n.taken[s.on] = true;
    n.held[s.on] = s.held;
    n.fret[s.on] = fretAt(s.on, s.pitch);
    n.since[s.on] = static_cast<double>(s.since);
  }
  n.newest = static_cast<double>(order_);
  return n;
}

// How unwelcome a note is there. The unit is about a fret of stretching.
double Hands::cost(const Neck& n, int string, int fret) const {
  double c = 0.1 * fret;                                                   // low on the neck, all else equal
  if (n.held[string]) c += kTaken + 1 / (1 + n.newest - n.since[string]);  // if it has to be, the oldest
  else if (n.taken[string]) c += 0.5;                                      // it would cut off a note that rings
  if (fret == 0) return c + (now_.position > 1 ? 4 : n.hand >= 4 ? 1.5 : 0);
  const int away = std::max({0, n.hand - fret, fret - (n.hand + 3)});
  if (away) c += (now_.position ? 2 : 1) + (now_.position ? 1.0 : 0.5) * away;
  int lowest = fret, highest = fret;                                       // the fingers already down
  for (int i = 0; i < kOwn; ++i)
    if (i != string && n.held[i] && n.fret[i] > 0) { lowest = std::min(lowest, n.fret[i]); highest = std::max(highest, n.fret[i]); }
  const int reach = highest - lowest;
  if (reach > 3) c += reach == 4 ? 2 : 8 * (reach - 4);
  return c;
}

void Hands::put(Neck& n, int string, int fret, bool stays) {
  n.taken[string] = true;
  n.at[string] = -1;
  n.held[string] = true;
  n.fret[string] = fret;
  n.since[string] = ++n.newest;
  if (fret > 0 && !stays) n.hand = std::clamp(n.hand, std::max(1, fret - 3), fret);
}

// The cheapest way to place notes[at] and those after it, from low to high.
void Hands::search(const Note* const* notes, int count, int at, const Neck& n, double soFar, Plan& now, Plan& best, int& budget) const {
  if (soFar >= best.cost || (budget-- <= 0 && best.cost < 1e29)) return;
  if (at == count) { best = now; best.cost = soFar; return; }
  const GuitarSpec& spec = kGuitars[now_.guitar];
  const Note& note = *notes[at];
  const int only = note.string >= 0 ? note.string : now_.string;
  struct { double cost; int string, fret; } open[kOwn];
  int found = 0;
  for (const bool any : {false, true}) {                                    // the string asked for, if it has the note
    for (int i = 0; i < kOwn; ++i) {
      const int fret = fretFor(spec, i, note.pitch);
      if (fret < 0 || fret > kFrets || (!any && i != only)) continue;
      const bool same = n.at[i] >= 0 && std::abs(strings_[n.at[i]].pitch - note.pitch) < 0.01;
      const double c = same ? 0 : cost(n, i, fret);                         // the same note again is the same string again
      int k = found++;
      for (; k > 0 && open[k - 1].cost > c; --k) open[k] = open[k - 1];     // cheapest first
      open[k] = {c, i, fret};
    }
    if (found) break;
  }
  for (int k = 0; k < found; ++k) {
    if (now_.keyboard && open[k].cost >= kTaken) break;
    now.spot[at] = {open[k].string, open[k].fret, false};
    Neck next = n;
    put(next, open[k].string, open[k].fret, now_.position > 0);
    search(notes, count, at + 1, next, soFar + open[k].cost, now, best, budget);
  }
  if (now_.keyboard && (!found || open[0].cost >= kTaken / 2)) {            // a string of its own: a copy of the one it suits best
    int string = found ? open[0].string : fretFor(spec, 0, note.pitch) > kFrets ? 0 : kOwn - 1;
    double least = 1e30;
    Neck idle = n;
    for (bool& h : idle.held) h = false;
    for (int k = 0; k < found; ++k) if (const double c = cost(idle, open[k].string, open[k].fret); c < least) { least = c; string = open[k].string; }
    now.spot[at] = {string, std::max(0, fretFor(spec, string, note.pitch)), true};     // below the lowest string: that one, slacker
    search(notes, count, at + 1, n, soFar + kTaken / 2, now, best, budget);
  }
}

int Hands::spare() const {
  int oldest = kOwn;
  for (int i = kOwn; i < kPlaces; ++i) {
    const String &s = strings_[i], &o = strings_[oldest];
    if (!s.id) return i;
    if (s.held < o.held || (s.held == o.held && s.since < o.since)) oldest = i;
  }
  return oldest;
}

void Hands::play(Note* notes, int count) {
  const double lowest = now_.keyboard ? kLowestKey : kLowest, highest = now_.keyboard ? kHighestKey : kHighest;
  const Note* order[16];
  int n = 0;
  for (int i = 0; i < std::min(count, 16); ++i) {
    notes[i].place = -1;
    if (notes[i].pitch < lowest - 0.5 || notes[i].pitch >= highest + 0.5) continue;
    int k = n++;
    for (; k > 0 && order[k - 1]->pitch > notes[i].pitch; --k) order[k] = order[k - 1];
    order[k] = &notes[i];
  }
  if (count == 1 && n == 1 && notes[0].slur && slur(notes[0])) {
    for (int i = 0; i < kPlaces; ++i) if (strings_[i].id == notes[0].id) notes[0].place = i;
    return;
  }
  Plan now, best;
  int budget = 3000;                                                       // steps: a six-note chord takes some hundreds
  search(order, n, 0, look(), 0, now, best, budget);
  if (n == 1 && count == 1 && best.cost > kStuck && again(notes[0], best.cost)) return;
  for (int i = 0; i < std::min(count, 16); ++i)                            // plucked in the order they came
    for (int k = 0; k < n; ++k)
      if (order[k] == &notes[i] && best.spot[k].string >= 0) pluck(notes[i], best.spot[k]);
}

// Plans the hand again for the keys that are down and this note. False if that is no better.
bool Hands::again(Note& note, double stuck) {
  if (note.string >= 0 || now_.string >= 0) return false;
  Neck empty = look();
  Note down[kOwn];
  int slot[kOwn], count = 0;
  double before = stuck;
  {
    Neck so = empty;                                                       // what the hand as it is costs
    for (int i = 0; i < kOwn; ++i) if (so.held[i]) so.taken[i] = so.held[i] = false;
    for (int i = kOwn - 1; i >= 0; --i) {                                  // from low to high, as the search does
      if (!empty.held[i]) continue;
      before += cost(so, i, empty.fret[i]);
      put(so, i, empty.fret[i], now_.position > 0);
      slot[count] = empty.at[i];
      down[count++] = Note{1, strings_[empty.at[i]].pitch, {}};
    }
  }
  if (count == 0 || count == kOwn) return false;
  for (int i = 0; i < kOwn; ++i) { empty.at[i] = -1; if (empty.held[i]) empty.taken[i] = empty.held[i] = false; }
  const Note* order[kOwn];
  for (int i = 0; i <= count; ++i) {
    const Note* n = i < count ? &down[i] : &note;
    int k = i;
    for (; k > 0 && order[k - 1]->pitch > n->pitch; --k) order[k] = order[k - 1];
    order[k] = n;
  }
  Plan now, best;
  int budget = 3000;
  search(order, count + 1, 0, empty, 0, now, best, budget);
  if (best.cost >= kTaken / 2 || best.cost >= before) return false;
  int moved[kPlaces];
  for (int& m : moved) m = -1;
  Spot mine;
  for (int k = 0; k <= count; ++k) {
    if (order[k] == &note) { mine = best.spot[k]; continue; }
    moved[slot[order[k] - down]] = best.spot[k].string;
  }
  for (int i = 0; i < kPlaces; ++i) {
    String& s = strings_[i];
    if (!s.id) continue;
    if (moved[i] >= 0) s.on = moved[i];
    else if (s.on >= 0)                                                    // a ringing note whose string a held one counts as now
      for (const int m : moved) if (m == s.on) { s.on = -1; s.hushed = true; break; }
  }
  pluck(note, mine);
  return true;
}

void Hands::pluck(Note& n, const Spot& spot) {
  const double pitch = n.pitch;
  const Pluck& p = n.pluck;
  const double even = n.even < 0 ? now_.even : n.even, vary = n.vary < 0 ? now_.vary : n.vary, scrape = n.scrape < 0 ? now_.scrape : n.scrape;
  int place = -1;
  for (int i = 0; i < kPlaces; ++i) {
    String& s = strings_[i];
    if (!s.id || s.on != (spot.spare ? -1 : spot.string)) continue;
    if (std::abs(s.pitch - pitch) < 0.01) place = i;                       // the same note again, where it is ringing
    else if (!spot.spare && i != spot.string) { s.on = -1; s.held = false; s.hushed = true; s.waiting = 0; }   // its string is needed
  }
  if (place < 0) place = !spot.spare && (!strings_[spot.string].id || strings_[spot.string].on == spot.string) ? spot.string : spare();
  n.place = place;
  String& s = strings_[place];
  s.string = spot.string;
  s.fret = spot.fret;
  s.on = spot.spare ? -1 : spot.string;
  if (s.fret > 0) hand_ = std::clamp(hand_, std::max(1, s.fret - 3), s.fret);
  idle_ = 0;
  s.id = n.id;
  s.held = true;
  s.hushed = false;
  for (String& other : strings_) if (!other.id) other.hushed = false;       // idle strings may ring along again
  s.since = ++order_;
  s.pitch = pitch;
  s.age = 0;
  s.bend = s.want = n.bend;
  s.waiting = 0;
  s.left = false;
  s.now = s.fret;
  s.slid = 1;
  s.last = p;
  s.soon = s.loss = 0;
  Guitar<float>& g = guitars_[playing_];
  g.fret(place, s.string, s.fret, pitch + s.bend);
  g.palm(place, palm_);
  s.touched = now_.harmonic ? kTouches + kLifts : 0;
  if (now_.harmonic) g.touch(place, kGuitars[now_.guitar].length / std::exp2(s.fret / 12.0) / now_.harmonic, kTouch);
  // The fingers pull about as hard wherever they are, and near the bridge that moves the string less far.
  const double length = kGuitars[now_.guitar].length / std::exp2(s.fret / 12.0), most = kFurthest * length;
  const double wander = vary > 0 ? std::exp(vary * kVaryPlace * chance(order_, 0)) : 1;
  const double here = std::min(p.place * wander, most), usual = std::min(kUsualPlace, most);
  Pluck q = p;
  q.pull *= here * (length - here) / (usual * (length - usual));
  q.place = here;
  if (even > 0) {
    q.gain *= evened(s.string, pitch, p.hardness, even);
    q.touchDb += even * evenShelf(kGuitars[now_.guitar], s.string);
  }
  if (vary > 0) {
    q.gain *= std::pow(10.0, vary * kVaryLevel * chance(order_, 1) / 20);
    q.touchDb += vary * kVaryTone * chance(order_, 2);
    q.angle = std::clamp(q.angle + vary * kVaryAngle * chance(order_, 3), kFlattest, kSteepest);
    q.gain *= std::sin(p.angle * kRadian) / std::sin(q.angle * kRadian);      // the bridge hears the up-and-down part: how it dies away changes, not how loud it is
  }
  if (palm_ > 0) q.touchDb -= kPalmDullDb * std::min(1.5, std::sqrt(palm_ / kUsualPalm));
  q.gain *= std::pow(10.0, kHarmonicDb[now_.harmonic] / 20);
  if (scrape > 0 && now_.guitar == 1)
    q.scrape = scrape * kScrape * std::pow(10.0, (kScrapeRiseDb * (2 * p.hardness - 1) + vary * kVaryScrape * chance(order_, 4)) / 20);
  g.pluck(place, q);
}

double Hands::evened(int string, double pitch, double hardness, double even) const {
  const int at = std::clamp(fretFor(kGuitars[now_.guitar], string, pitch), kEvenLowest, kEvenHighest) - kEvenLowest, k = hardness < 0.5 ? 0 : 1;
  const double soft = kEven[now_.guitar][k][string][at], hard = kEven[now_.guitar][k + 1][string][at];
  return std::pow(10.0, even * (soft + (hard - soft) * (2 * hardness - k)) / 20);
}

bool Hands::waits(int place, std::uint32_t id) const {
  const String& s = strings_[place];
  for (int i = 0; i < s.waiting; ++i) if (s.behind[i].id == id) return true;
  return false;
}

// A new key slurs from the last one still down, if its string has the note near enough, and neither is part of a chord.
bool Hands::slur(const Note& n) {
  if (now_.slurs == Slurs::Off || now_.harmonic) return false;
  int place = -1, held = 0;
  for (int i = 0; i < kPlaces; ++i) {
    const String& s = strings_[i];
    if (s.id && s.age < kTogether) return false;
    if (!s.id || !s.held) continue;
    ++held;
    if (place < 0 || s.since > strings_[place].since) place = i;
  }
  if (place < 0 || held - 1 > kMostBeside) return false;
  String& s = strings_[place];
  if (s.on >= 0 && s.on != s.string) return false;                         // the hand was planned again: it only counts as there
  const int only = n.string >= 0 ? n.string : now_.string, fret = fretFor(kGuitars[now_.guitar], s.string, n.pitch);
  const double apart = std::abs(n.pitch - s.pitch);
  if ((only >= 0 && only != s.string) || fret < 0 || fret > kFrets || fret == s.now || apart < 0.5) return false;
  if (apart > (now_.slurs == Slurs::Slide && fret > 0 && s.now > 0 ? kSlideReach : kHammerReach)) return false;
  if (!s.left) {
    if (s.waiting == 4) { for (int i = 1; i < 4; ++i) s.behind[i - 1] = s.behind[i]; --s.waiting; }
    s.behind[s.waiting++] = {s.id, s.pitch};
  }
  s.left = false;
  s.id = n.id;
  s.since = ++order_;
  s.last = n.pluck;
  s.bend = s.want = n.bend;
  move(place, n.pitch);
  return true;
}

void Hands::move(int place, double pitch) {
  String& s = strings_[place];
  const int fret = std::clamp(fretFor(kGuitars[now_.guitar], s.string, pitch), 0, kFrets), before = s.now;
  s.pitch = pitch;
  s.fret = fret;
  s.age = 0;
  if (fret > 0) hand_ = std::clamp(hand_, std::max(1, fret - 3), fret);
  idle_ = 0;
  if (now_.slurs == Slurs::Slide && fret > 0 && before > 0) {
    s.from = before;
    s.slid = 0;
    return;
  }
  s.slid = 1;
  finger(place, fret, 1);
}

// A string is pressed onto the next fret up, or comes off this one and is plucked a little by the finger that leaves it.
void Hands::finger(int place, int fret, double share) {
  String& s = strings_[place];
  const double pitch = s.pitch - (s.fret - fret);
  Slur how;
  how.gain = share * s.last.gain * std::pow(10.0, now_.slurDb / 20) * (now_.even > 0 ? evened(s.string, pitch, s.last.hardness, now_.even) : 1);
  Pluck leaves = s.last;
  if (fret > s.now) {
    how.height = kTap * s.last.pull;
    how.time = (0.00025 - 0.00013 * s.last.hardness) * (share < 1 ? 2 : 1);      // a sliding finger presses more gently than one that taps
  } else {
    leaves.pull = kPullOff * s.last.pull;
    leaves.halfWidth = 0.003;
    leaves.gain = 1;
    leaves.time = how.leave;
    how.pull = &leaves;
  }
  s.now = fret;
  s.touched = 0;
  guitars_[playing_].slur(place, fret, pitch + s.bend, how);
}

void Hands::bend(int place, std::uint32_t id, double semitones) {
  if (place >= 0 && strings_[place].id == id && strings_[place].held) strings_[place].want = semitones;
}

int Hands::fill(const int* notes, int count, int* added) const {
  if (count < 2 || count > kOwn || now_.string >= 0) return 0;
  Note chord[kOwn];
  const Note* order[kOwn];
  bool tone[12] = {};
  for (int i = 0; i < count; ++i) {
    chord[i].pitch = notes[i];
    order[i] = &chord[i];
    tone[((notes[i] % 12) + 12) % 12] = true;
  }
  Neck neck;
  neck.hand = hand();
  Plan now, best;
  int budget = 3000;
  search(order, count, 0, neck, 0, now, best, budget);
  int pitch[kOwn], low = -1, high = kOwn;                    // strings are numbered from the highest
  std::fill(pitch, pitch + kOwn, -1);
  if (best.cost >= kTaken / 2) return 0;                     // no hand holds it
  for (int i = 0; i < count; ++i) {
    const Spot& s = best.spot[i];
    if (s.string < 0 || s.spare) return 0;
    put(neck, s.string, s.fret, now_.position > 0);
    pitch[s.string] = notes[i];
    low = std::max(low, s.string);
    high = std::min(high, s.string);
  }
  struct Choice { int note[kOwn]; int count = 0; double cost = 0; } trying, chosen;
  const auto playable = [&](const Neck& n) {                 // four fingers, or a barre if no string inside it is open
    int fingers = 0, lowest = 99, above = 0, open = 0;
    for (int i = high; i <= low; ++i) {
      if (!n.held[i]) continue;
      if (n.fret[i] == 0) { ++open; continue; }
      ++fingers;
      lowest = std::min(lowest, n.fret[i]);
    }
    for (int i = high; i <= low; ++i) above += n.held[i] && n.fret[i] > lowest;
    return fingers <= 4 || (!open && above <= 3);
  };
  const auto each = [&](const auto& self, int string, int below, const Neck& n) -> void {     // from the lowest string up
    while (string >= high && pitch[string] >= 0) below = pitch[string--];
    if (string < high) {
      if (trying.count > chosen.count || (trying.count == chosen.count && trying.cost < chosen.cost)) chosen = trying;
      return;
    }
    int above = string;
    while (pitch[above] < 0) --above;
    const int open = static_cast<int>(std::lround(kGuitars[now_.guitar].strings[string].midi));
    for (int fret = 0; fret <= kFrets; ++fret) {
      const int p = open + fret;
      if (p <= below || p >= pitch[above] || !tone[p % 12]) continue;
      const double c = cost(n, string, fret);
      if (c >= kStuck) continue;
      Neck next = n;
      put(next, string, fret, now_.position > 0);
      if (!playable(next)) continue;
      trying.note[trying.count++] = p;
      trying.cost += c;
      self(self, string - 1, p, next);
      trying.cost -= c;
      --trying.count;
    }
    self(self, string - 1, below, n);                        // or it is left out
  };
  each(each, low, -1, neck);
  for (int i = 0; i < chosen.count; ++i) added[i] = chosen.note[i];
  return chosen.count;
}

void Hands::letGo(int place, std::uint32_t id) {
  if (!sounds(place, id)) return;
  String& s = strings_[place];
  if (s.id != id) {                                                        // one that waited
    int k = 0;
    for (int i = 0; i < s.waiting; ++i) if (s.behind[i].id != id) s.behind[k++] = s.behind[i];
    s.waiting = k;
  } else if (s.waiting) {
    if (!s.left) { s.left = true; s.leftFor = 0; }
    return;
  } else {
    s.held = false;
  }
  if (s.left && !s.waiting) s.left = s.held = false;
}

// A string that is still again, about 90 dB down: open once more, or off the bridge. Its note is over, even if its key or the pedal is down.
void Hands::rest(int place) {
  String& s = strings_[place];
  Guitar<float>& g = guitars_[playing_];
  if (place < kOwn) {
    if (s.string != place || s.fret || s.bend != 0 || s.pitch != kGuitars[now_.guitar].strings[place].midi) g.fret(place, place, 0, kGuitars[now_.guitar].strings[place].midi);
    const double soon = s.soon, loss = s.loss;
    const bool hushed = s.hushed;
    s = {};
    s.string = place;
    s.hushed = hushed;
    s.soon = soon;
    s.loss = loss;
  } else {
    g.remove(place);
    s = {};
  }
}

void Hands::render(float* out, int frames, float* hole) {
  Guitar<float>& g = guitars_[playing_];
  g.sustain(now_.sustain);
  bool held = false;
  for (const String& s : strings_) held = held || s.held;
  const double up = 1 - std::clamp(now_.pedal, 0.0, 1.0), stop = kDecay / now_.release, lift = stop * up * up;
  const KeyUp keyUp = now_.keyboard ? KeyUp::Stop : now_.keyUp;
  const double beside = kRestingHand * (1 - now_.ring) * (1 - now_.ring);
  const double along = held || now_.pedal >= 1 || keyUp != KeyUp::Stop ? beside : lift;
  const double near = 1 - std::exp(-frames / (kLanding * rate_));     // a finger lands over a few milliseconds: at once, it clicks
  for (int i = 0; i < kPlaces; ++i) {
    if (!g.has(i)) continue;
    const String& s = strings_[i];
    const bool rings = keyUp == KeyUp::Ring || (keyUp == KeyUp::Lift && s.fret == 0);
    const double want = s.held ? 0 : now_.rest || s.hushed ? stop : !s.id ? along : rings ? 0 : lift;
    double &soon = strings_[i].soon, &loss = strings_[i].loss;        // twice over, so that it begins gently too
    soon += (want - soon) * near;
    loss += (soon - loss) * near;
    if (std::abs(want - soon) + std::abs(want - loss) < 0.01 * (want + 1)) soon = loss = want;
    g.damp(i, loss);
  }

  palm_ += (now_.palm - palm_) * near;
  if (std::abs(now_.palm - palm_) < 0.01 * (now_.palm + 1)) palm_ = now_.palm;
  for (int i = 0; i < kPlaces; ++i) if (g.has(i)) g.palm(i, palm_);
  const double back = 1 - std::exp(-frames / (kGoesBack * rate_));
  for (int i = 0; i < kPlaces; ++i) {                                      // the left hand
    String& s = strings_[i];
    s.age += frames / rate_;
    if (!s.id) continue;
    if (s.left && (s.leftFor += frames / rate_) >= kComesBack && s.waiting) {
      const String::Behind b = s.behind[--s.waiting];
      s.left = false;
      s.id = b.id;
      move(i, b.pitch);
    }
    if (s.touched > 0) {
      s.touched = std::max(0.0, s.touched - frames / rate_);
      if (s.touched < kLifts) g.lift(i, kTouch * s.touched / kLifts);
    }
    if (s.slid < 1) {                                                      // a fretted string changes note at each fret it is slid over
      const auto finger = [&] { return s.from + (s.fret - s.from) * s.slid * s.slid * (3 - 2 * s.slid); };
      const double was = finger();
      s.slid = std::min(1.0, s.slid + frames / (rate_ * std::max(0.005, now_.slide)));
      const double is = finger(), moved = kGuitars[now_.guitar].length * std::abs(std::exp2(-was / 12) - std::exp2(-is / 12));
      if (now_.squeak > 0) g.scrape(i, s.slid < 1 ? moved * rate_ / frames : 0, frames / rate_, now_.squeak);
      const int at = static_cast<int>(std::lround(is));
      if (at != s.now) this->finger(i, at, at == s.fret ? kArriving : kPassing);
    }
    double bent = s.want;
    if (!s.held) bent = std::abs(now_.wheel) < std::abs(s.bend) ? s.bend + (now_.wheel - s.bend) * back : s.bend;
    if (std::abs(bent) < 1e-4) bent = 0;
    if (bent != s.bend) { s.bend = bent; g.bend(i, s.pitch - (s.fret - s.now) + bent); }
  }

  idle_ = held ? 0 : idle_ + frames / rate_;
  if (idle_ > kHandRests) hand_ = 1;

  count_ += frames;
  if (count_ >= 256) {
    count_ -= 256;
    look_ = (look_ + 1) % kPlaces;
    if (strings_[look_].id && g.motion(look_) < kStill) rest(look_);      // whether or not its key is still down
  }

  g.render(out, frames, hole);
  if (fade_ > 0) {
    float last[32], air[32];
    for (int done = 0; done < frames; done += 32) {
      const int n = std::min(32, frames - done);
      std::fill(last, last + n, 0.0f);
      std::fill(air, air + n, 0.0f);
      guitars_[playing_ ^ 1].render(last, n, hole ? air : nullptr);
      for (int i = 0; i < n; ++i) {
        const auto left = static_cast<float>(fade_ * fade_ * (3 - 2 * fade_));
        out[done + i] += last[i] * left;
        if (hole) hole[done + i] += air[i] * left;
        fade_ = std::max(0.0, fade_ - 1 / (kFade * rate_));
      }
    }
  }
}

}  // namespace guitar
