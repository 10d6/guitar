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

// How hard a key was struck (0 to 1), as a pluck: from the research's soft at 0, through its medium at 0.5, to its hard
// at 1. `dynamics` 1 is that; 0 makes every key medium; up to 2 makes soft keys softer still and leaves hard ones alone.
Pluck touch(const GuitarSpec& spec, double velocity, double dynamics = 1);

// Turns the pluck's highs up or down and keeps it about as loud.
void brighten(Pluck& p, int guitar, double db);

// What evens out a string's tone against its neighbours', in dB on the touch.
double evenShelf(const GuitarSpec& spec, int string);

enum class KeyUp { Ring, Lift, Stop };   // the string rings on; a fretted one stops, as the finger comes off, and an open one rings; it stops

class Hands {
 public:
  struct Settings {
    int guitar = 0;            // of kGuitars
    bool keyboard = false;
    KeyUp keyUp = KeyUp::Stop; // as a guitar; a keyboard's keys always stop
    double release = 0.1;      // s for a string that is stopped to fade by 60 dB
    double ring = 1;           // 0 to 1: how freely strings nobody plays ring along while others are held
    double pedal = 0;          // 0 to 1: 1 lets every string ring
    bool rest = false;         // the hand rests on the strings: all stop but those whose keys are down
    double even = 0;           // 0 to 1: how far notes are brought to the same loudness, and strings to the same tone
    double vary = 0;           // 0 to 1: how much one pluck differs from the next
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
  void hush();                          // all notes off: the hand stops every string, until each is played again
  void render(float* out, int frames);  // ADDS

  int stringOf(int place) const { return strings_[place].string; }
  int fretOf(int place) const { return strings_[place].fret; }

 private:
  static constexpr int kPlaces = Guitar<float>::kMaxStrings, kOwn = Guitar<float>::kStrings;
  struct String {
    std::uint32_t id = 0;            // the note on it, until it's still; 0: nobody plays it
    int string = 0, fret = 0;
    bool held = false;
    bool hushed = false;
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
