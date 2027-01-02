// The guitar: stiff, lossy strings, each moving up-and-down and across, joined at one bridge to a body of resonators.
//
// A string, seen from the bridge, is a straight line from the nut to the bridge plus a sum of modes. The two share only
// inertia, so each mode is an oscillator pushed by the bridge's acceleration, and all the modes' accelerations push back.
// The body is resonators with positive masses. The trapezoidal rule keeps the energy balance exactly, so nothing can grow.
// A swinging string is also pulled longer; that drives a wave along it, whose pull on the bridge adds tones at the sums
// of the partials' frequencies. The physics and its sources: instrument-research, docs/plucked_strings/guitar_model.md.
//
// A mode's state is kept as a force on the bridge: velocity v and displacement q times (mass shared with the bridge) x
// (2 / time step), q also divided by the time step. Then the force is a plain sum, and a step is one pass:
//     v' = h - g A;  q += v';  v = 2 v' - v;      then, for the next sample,   h = a (v - b q)
//
// R is float to play, double to check against the research. Nothing here allocates after prepare().
#pragma once

#include <cstdint>
#include <memory>

#include "Radiation.h"
#include "Simd.h"
#include "Tables.h"

namespace guitar {

// Letting go of a string that was pulled aside.
struct Pluck {
  double pull = 0.0016;       // m
  double place = 0.12;        // m from the bridge
  double halfWidth = 0.0015;  // m, contact with the finger or pick: wider is duller
  double touchDb = 0;         // everything above kTouchHighHz, against everything below kTouchLowHz
  double time = 0;            // s over which it is let go: 0 at once, as a nail or pick does; a fingertip rolls off, and that is softer
  double angle = kPluckAngle; // degrees from the top's plane
  double hardness = 0.5;      // 0 soft to 1 hard: which of Even.h's corrections fits it. No part of the physics
  double scrape = 0;          // N: how hard a pick drags over the windings as it lets go (wound strings only)
  double gain = 1;            // louder or softer with exactly the same tone: a further pull brings more stretching
  bool balance = true;        // the string's own level and shelf, and the open strings'
};

// A finger that lands on a moving string, or leaves it.
struct Slur {
  double height = 0;          // m: a string tapped down onto its fret from here sounds by that alone
  double time = 0.00015;      // s the finger takes over it: shorter is brighter
  double hold = 0.0003;       // s it takes to bring a moving string to rest under it: softer, as the flesh gives
  double leave = 0.0002;      // s a finger takes to come off a moving string
  double gain = 1;
  const Pluck* pull = nullptr;   // the finger that leaves pulls the string aside by this much; `place` is set to where it was
};

// Fitted to 817 palm-muted notes of seven steel-string guitars (AG-PT-set, CC BY 4.0) against the same notes picked normally.
inline constexpr double kPalmFrom = 0.0128, kPalmTo = 0.0721, kPalmMass = 0.2;   // m from the bridge; heavier strings mind it less
inline constexpr double kTouchWide = 0.01;                                       // m
inline constexpr double kTouchHolds = 0.8;   // of how far a mode would be pulled aside there, the touching finger keeps back

inline constexpr double kRestBelow = 1e-7, kRestTrim = 1e-5;   // see setRest

template <class R>
class Guitar {
 public:
  static constexpr int kStrings = 6, kMaxStrings = 22, kMaxModes = 192;

  Guitar();                             // silent until prepare()
  ~Guitar();

  void prepare(double sampleRate);      // allocates
  void setSpec(const GuitarSpec& spec); // another guitar, at rest, with its six strings open

  // Places 0 to 5 are the guitar's own strings (0 is the highest). Any further place can hold another copy of one of
  // them, on the same bridge.
  // Stops string `string` at `fret` in this place: it starts again from rest, at the pitch given (a MIDI note).
  void fret(int place, int string, int fret, double pitch);
  void remove(int place);                    // takes a further string off the bridge
  void sustain(double times);                // the strings' own losses take this many times as long; what the body takes stays. 1: as measured
  void damp(int place, double perSecond);    // extra loss while something rests on the string; 0: none
  // Flesh that rests on a stretch of the string takes from each mode as much as that mode moves there.
  void palm(int place, double strength);     // the side of the hand by the bridge, kPalmFrom to kPalmTo: 1/s, 0: none. Stays as notes change
  void touch(int place, double x, double strength);   // a finger x m from the bridge, for harmonics; 0: none. Gone with the next length
  void lift(int place, double strength) { if (slots_ && has(place)) touch(place, -1, strength); }   // the same finger, lighter
  // A finger slides along a wound string: m/s, reached by the end of `seconds`. Each winding it crosses is a push. It stops by
  // itself unless it is told again by then, so nobody can forget it there.
  void scrape(int place, double speed, double seconds, double level);
  void pluck(int place, const Pluck& p);     // at once: the string (at rest until now) is let go
  // While the string sounds. bend: more or less tension, as a finger pushes it sideways; its motion goes on. slur: another
  // length. What moves between bridge and finger goes on as it was, and hears of the finger when a wave from there arrives.
  void bend(int place, double pitch);
  void slur(int place, int fret, double pitch, const Slur& how);
  double shapeAt(int place, double x, bool across, bool speed) const;   // m or m/s, x m from the bridge: for tests
  bool has(int place) const;
  double motion(int place) const;            // how much the string moves: m/s, roughly

  void render(float* out, int frames, float* hole = nullptr);   // ADDS the sound, and to `hole` the sound hole's part of it
  double step();                             // one sample: the bridge's up-and-down acceleration, m/s^2

  // The research's finger, for tests: pushes the string with `force` of the pluck's full pull during the next step.
  void push(int place, const Pluck& p, double force);

  void setStretch(double share) { stretch_ = share; }
  // To save work: the stretching stops on strings whose slope squared sums to less than this (0: never rests), and
  // leaves out the highest modes while they hold less than `trim` of that sum.
  void setRest(double slopeSquared, double trim) { restBelow_ = slopeSquared; trim_ = trim; }
  bool asleep() const { return asleep_; }    // everything has died away: step() costs nothing until the next pluck
  double energy() const;                     // joules, in strings and body, without the stretching

 private:
  struct Slot;
  void tune(Slot& s, int fret, double pitch);   // what depends on length and tension; not the string's motion
  double balance(const Slot& s, double& touchDb) const;
  void restretch(Slot& s);
  void drag(Slot& s, double force);
  void lean(double up, double across);          // the bridge and body take the place they would have under this steady force
  void pluck(Slot& s, const Pluck& p, bool add);
  void shape(const Slot& s, const Pluck& p, double* g, double& force) const;
  void predict(Slot& s);                     // h and the force, after the state was changed from outside
  void predictBody();
  void losses(Slot& s);
  void rests(Slot& s);                          // what each mode loses to palm and finger
  void settleBridge();
  double squeak(Slot& s);
  double lengthwise(Slot& s, bool standing = false);
  void rest(Slot& s);
  void clear(double bridge);
  void silence();
  static int slopesOf(const Slot& s);

  const GuitarSpec* spec_ = &kGuitars[0];
  double rate_ = 48000, h_ = 1 / 48000.0, stretch_ = 0, restBelow_ = kRestBelow, trim_ = kRestTrim, wear_ = 1;
  std::unique_ptr<Slot[]> slots_;
  int places_ = kStrings;

  // the body
  int bodyModes_ = 0;
  double bq_[kMaxBodyModes] = {}, bv_[kMaxBodyModes] = {}, bh_[kMaxBodyModes] = {}, ba_[kMaxBodyModes] = {}, bb_[kMaxBodyModes] = {};
  double up_[kMaxBodyModes] = {}, across_[kMaxBodyModes] = {}, gUp_[kMaxBodyModes] = {}, gAcross_[kMaxBodyModes] = {}, bw2_[kMaxBodyModes] = {}, bm_[kMaxBodyModes] = {};
  double sumUp_ = 0, sumAcross_ = 0;

  // the bridge, up-and-down [0] and across [1]
  double w_[2] = {}, v_[2] = {}, push_[2] = {}, pull_ = 0;
  double tension_ = 0, inertia_ = 0, load_ = 0, inv_[2][2] = {};
  bool unsettled_ = true, asleep_ = false;
  double winding_[kStrings] = {};   // m from turn to turn; 0: a plain string
  int count_ = 0, scraping_ = 0;
  std::uint32_t seed_ = 1;

  Radiation radiation_;
};

extern template class Guitar<float>;
extern template class Guitar<double>;

}  // namespace guitar
