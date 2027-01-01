// Strumming: the keys that are held, spread over time as a hand crosses the strings.
//
// A stroke crosses the held notes from low to high (down) or high to low (up). Either a key of its own starts it, or, with
// `automatic`, the keys themselves do: they wait a moment, until the chord is there.
//
// The times come from GuitarSet (Xi et al. 2018, CC BY 4.0), 2895 strokes over four or more neighbouring strings by six
// players: 7.4 ms from string to string going down and 7.5 going up (the middle 90 %: 3.4 to 17), with each gap differing by
// about 0.46 of its size. It has no loudness, so `accent` is the player's to set.
// A stroke is one movement of the arm: all its strings are struck as hard, but for the accent.
//
// In each sample the kit puts note-offs before note-ons. So a note never ends, or starts again, in the sample it started in:
// its end would be lost, and it would sound for ever.
//
// Plain C++, no allocation. Times are in any unit, as long as all are in the same one.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace guitar {

class Strum {
 public:
  static constexpr double kUsual = 0.0075, kUneven = 0.44;   // s from string to string; how the logarithm of a gap spreads
  enum class Auto { Off, Down, Up, Alternate };
  enum class Part { All, Low, High };                        // of the chord: its lower half, its upper half
  struct Settings {
    Auto automatic = Auto::Off;
    bool silent = false;        // keys only hold the chord, for the strum keys to play
    double gap = kUsual;        // from string to string
    double uneven = 0;          // 1: as much as the players measured
    double accent = 0;          // dB, from the stroke's first string to its last; they are struck that much harder, too
    int (*fill)(const void* with, const int* notes, int count, int* added) = nullptr;   // notes for the strings between the chord's
    const void* with = nullptr;
    double wait = 0.025;        // how long a chord is waited for
    double join = 0.04;         // a silent key this soon after a stroke began is still part of it
    double tail = 0.03;         // how long a note lasts whose key was up before it was played
    double restart = 1.2;       // alternating starts with a downstroke again after this long
  };
  struct Event { bool on; int note, channel; double velocity, gain, at; };

  void set(const Settings& s) { now_ = s; }

  // A key goes down or up. True: it is to be passed on as it is. Call run(at) first.
  template <class Send>
  bool press(double at, int note, int channel, double velocity, double gain, Send&& send) {
    Key* k = find(note, channel);
    if (k && k->sounds && at - k->began < apart()) {          // it has just been strummed: that was it
      k->held = true;
      k->filled = false;
      k->ends = k->waits = false;
      return false;
    }
    const bool passed = now_.automatic == Auto::Off && !now_.silent;
    if (k && k->sounds && (!k->held || (k->filled && passed))) { send(Event{false, note, channel, 0, 1, at}); k->sounds = false; }
    if (!k) for (Key& free : keys_) if (!free.used) { k = &free; break; }
    if (!k) return true;
    const bool sounds = k->used && k->sounds, strummed = k->strummed;
    const double began = k->began;
    *k = Key{};
    k->used = k->held = true;
    k->sounds = sounds;
    k->strummed = strummed;
    k->began = began;
    k->note = note;
    k->channel = channel;
    k->velocity = velocity;
    k->gain = gain;
    if (now_.automatic != Auto::Off) {
      k->gathered = true;
      if (!gathering_) { gathering_ = true; gatherAt_ = at + now_.wait; }
      return false;
    }
    if (now_.silent) {
      if (struck_ && at - last_.at < now_.join) { k->waits = true; k->at = at; k->velocity = last_.velocity; k->level = gain; }
      return false;
    }
    k->sounds = true;
    k->strummed = false;
    k->began = at;
    return true;
  }
  template <class Send>
  bool release(double at, int note, int channel, Send&& send) {
    Key* k = find(note, channel);
    if (!k || k->filled) return true;
    const bool pass = let(*k, at);
    if (!holding())                                           // what was added to the chord goes with its last key
      for (Key& f : keys_) if (f.used && f.filled && f.held && let(f, at)) send(Event{false, f.note, f.channel, 0, 1, at});
    return pass;
  }
  // A strum key. The stroke starts once every key that goes down at the same moment is there.
  void stroke(double at, bool up, Part part, double velocity) { last_ = {at, velocity, up, part}; struck_ = due_ = true; }

  // Everything that happens before `until`, in order.
  template <class Send>
  void run(double until, Send&& send) {
    for (;;) {
      int what = -1;
      double at = until;
      const auto first = [&](double t, int w) { if (t < at) { at = t; what = w; } };
      if (due_) first(last_.at, 1000);
      if (gathering_) first(gatherAt_, 1001);
      for (int i = 0; i < kKeys; ++i) if (keys_[i].used && (keys_[i].waits || keys_[i].ends)) first(keys_[i].at, i);
      if (what < 0) return;
      if (what == 1000) { due_ = false; cross(at, last_.up, last_.part, false, last_.velocity, send); continue; }
      if (what == 1001) {
        gathering_ = false;
        up_ = now_.automatic == Auto::Up || (now_.automatic == Auto::Alternate && !up_ && at - turned_ < now_.restart);
        turned_ = at;
        cross(at, up_, Part::All, true, 0, send);
        continue;
      }
      Key& k = keys_[what];
      if (k.sounds && at - k.began < apart()) { k.at = k.began + 1.001 * apart(); continue; }
      if (k.sounds) send(Event{false, k.note, k.channel, 0, 1, at});
      k.sounds = false;
      if (k.ends) { k = Key{}; continue; }
      send(Event{true, k.note, k.channel, k.velocity, k.level, at});
      k.sounds = k.strummed = true;
      k.waits = false;
      k.began = at;
      if (!k.held) { k.ends = true; k.at = at + now_.tail; }
    }
  }
  void clear() { for (Key& k : keys_) k = Key{}; gathering_ = due_ = struck_ = false; }
  void jump(double at) {                                      // the clock moved: what was to come, comes now
    for (Key& k : keys_) k.at = at;
    gatherAt_ = at;
    turned_ = at - 2 * now_.restart;
    if (due_) last_.at = at; else struck_ = false;
  }

 private:
  static constexpr int kKeys = 32;
  struct Key {
    bool used = false, held = false, sounds = false, strummed = false;   // sounds: a note-off is owed; strummed: for a note sent from here
    bool gathered = false, waits = false, ends = false;   // in the chord being waited for; to be played at `at`; to stop at `at`
    bool filled = false, wanted = false;                // no key: added to the chord; and still part of it
    int note = 0, channel = 0;
    double velocity = 0, gain = 1, level = 1, at = 0, began = -1e9;
  };
  double apart() const { return now_.tail / 30; }        // 1 ms
  Key* find(int note, int channel) {
    for (Key& k : keys_) if (k.used && k.note == note && k.channel == channel) return &k;
    return nullptr;
  }
  bool holding() const { for (const Key& k : keys_) if (k.used && k.held && !k.filled) return true; return false; }
  bool let(Key& k, double at) {                               // true: it sounds, and is to end now
    k.held = false;
    if (k.waits || k.gathered) return false;                  // it still gets its turn
    if (k.sounds && k.strummed && at - k.began < now_.tail) { k.ends = true; k.at = k.began + now_.tail; return false; }
    const bool sounded = k.sounds;
    const int note = k.note, channel = k.channel;
    k = Key{};
    k.note = note;                                            // for the caller, who sends the end
    k.channel = channel;
    return sounded;
  }
  static void sort(Key** order, int& n, Key& k) {
    int i = n++;
    for (; i > 0 && order[i - 1]->note > k.note; --i) order[i] = order[i - 1];
    order[i] = &k;
  }
  template <class Send>
  void cross(double at, bool up, Part part, bool gathered, double velocity, Send&& send) {
    Key* order[kKeys];
    int n = 0;
    double strength = 0;
    for (Key& k : keys_) {
      if (!k.used || k.filled || (gathered ? !k.gathered : !k.held)) continue;
      strength += k.velocity;
      sort(order, n, k);
    }
    if (gathered && n) velocity = strength / n;
    if (n > 1) {
      int notes[kKeys], added[8] = {};
      for (int i = 0; i < n; ++i) notes[i] = order[i]->note;
      const int more = now_.fill ? now_.fill(now_.with, notes, n, added) : 0, channel = order[0]->channel;
      const double gain = order[0]->gain;
      for (Key& k : keys_) k.wanted = false;
      for (int i = 0; i < more; ++i) {
        Key* k = find(added[i], channel);
        if (k && !k->filled) continue;                        // its key is down, from before
        if (!k) for (Key& free : keys_) if (!free.used) { k = &free; *k = Key{}; break; }
        if (!k) break;
        k->used = k->filled = k->wanted = true;
        k->held = holding();
        k->note = added[i];
        k->channel = channel;
        k->gain = gain;
        sort(order, n, *k);
      }
      for (Key& k : keys_)                                    // the last chord's
        if (k.used && k.filled && !k.wanted && let(k, at)) send(Event{false, k.note, k.channel, 0, 1, at});
    }
    const int half = (n + 1) / 2, from = part == Part::High ? n - half : 0, count = part == Part::All ? n : half;
    for (int i = 0; i < count; ++i) {
      Key& k = *order[from + (up ? count - 1 - i : i)];
      k.gathered = k.ends = false;
      k.waits = true;
      k.at = at;
      const double lean = count > 1 ? now_.accent * (static_cast<double>(i) / (count - 1) - 0.5) : 0;      // dB
      k.velocity = std::clamp(velocity + lean / 24, std::min(velocity, 0.05), 1.0);
      k.level = k.gain * std::pow(10.0, lean / 20);
      at += now_.gap * std::exp(now_.uneven * kUneven * chance());
    }
  }
  double chance() {                                           // about a normal distribution, within 2.4
    double sum = -2;
    for (int i = 0; i < 4; ++i) { seed_ = seed_ * 1664525u + 1013904223u; sum += static_cast<double>(seed_ >> 8) / 16777216.0; }
    return std::clamp(sum * 1.7320508, -2.4, 2.4);
  }

  struct Last { double at = 0, velocity = 0; bool up = false; Part part = Part::All; };
  Settings now_;
  Key keys_[kKeys];
  Last last_;
  bool struck_ = false, due_ = false, gathering_ = false, up_ = true;
  double gatherAt_ = 0, turned_ = -1e9;
  std::uint32_t seed_ = 1;
};

}  // namespace guitar
