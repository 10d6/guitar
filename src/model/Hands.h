// The player's hands: which string a note gets, how hard it is plucked, and what stops it.
//
// As a Guitar there are six strings with a note on each, and a new note takes another's string only if no free one can
// play it. As a Keyboard a note that finds no free string gets a further copy of one, on the same bridge, which leaves once
// it is still. Either way a chord a guitar can play gets the same strings.
//
// Plain C++ on top of Guitar.h; nothing allocates after prepare().
#pragma once

#include <cstdint>

#include "Guitar.h"

namespace guitar {

// How hard a key was struck (0 to 1), as a pluck: through the research's soft, medium and hard.
Pluck touch(const GuitarSpec& spec, double velocity);

class Hands {
 public:
  struct Settings {
    int guitar = 0;            // of kGuitars
    bool keyboard = false;
    double release = 0.1;      // s for a string let go to fade by 60 dB
    double ring = 1;           // 0 to 1: how freely strings nobody plays ring along while others are held
    double pedal = 0;          // 0 to 1: 1 lets every string ring
  };
  static constexpr double kLowest = 40, kHighest = 83;                     // E2 to B5, a guitar's
  static constexpr double kLowestKey = 28, kHighestKey = 96;               // E1 to C7, as a keyboard

  void prepare(double sampleRate);      // allocates
  void set(const Settings& s);          // another guitar, or another way to play, fades what sounds and starts afresh

  // Plucks a note, a MIDI pitch. Returns its string's place, or -1 if this guitar hasn't got it. `id` is never 0.
  int play(std::uint32_t id, double pitch, const Pluck& p);
  void letGo(int place, std::uint32_t id);
  bool sounds(int place, std::uint32_t id) const { return place >= 0 && strings_[place].id == id; }   // false once it's still, or taken
  void stop();                          // all sound: fades within a few milliseconds
  void render(float* out, int frames);  // ADDS

  int stringOf(int place) const { return strings_[place].string; }
  int fretOf(int place) const { return strings_[place].fret; }

 private:
  static constexpr int kPlaces = Guitar<float>::kMaxStrings, kOwn = Guitar<float>::kStrings;
  struct String {
    std::uint32_t id = 0;            // the note on it, until it's still; 0: nobody plays it
    int string = 0, fret = 0;
    bool held = false;
    std::uint64_t since = 0;
    double pitch = 0;
    double soon = 0, loss = 0;       // what rests on the string now, by way of `soon`, so that a hand lands gently
  };

  void swap();
  int choose(double pitch);
  void rest(int place);

  Settings now_;
  Guitar<float> guitars_[2];            // the one playing, and the last one, fading
  int playing_ = 0;
  double rate_ = 48000, fade_ = 0;
  String strings_[kPlaces];
  std::uint64_t order_ = 0;
  int count_ = 0, look_ = 0;
};

}  // namespace guitar
