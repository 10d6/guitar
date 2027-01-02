// The player's hands: which string a note gets, how hard it is plucked, and what stops it.
//
// A note goes where a guitarist would put it: near where the hand already is, within reach of the fingers that are down,
// low on the neck and on open strings where nothing speaks against it. Notes that start together are placed together.
//
// Keys come one at a time, and a chord's first notes can sit on strings its last ones need. Then the hand is planned again
// for all the keys that are down. A note that sounds goes on just as it was plucked; only the string it counts as changes.
// So a chord a guitarist could hold keeps all its notes, in whatever order they come.
//
// As a Guitar there are six strings with a note on each, and a new note takes a held note's string only if no other can
// play it. As a Keyboard it then gets a further copy of a string, on the same bridge, which leaves once it is still. Either
// way a chord a guitar can play gets the same strings.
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

enum class Slurs { Off, Hammer, Slide };   // Hammer: a finger lands or pulls off; Slide: it stays down and moves, where it can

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
    double sustain = 1;        // how many times as long the strings keep what they don't give to the body
    double even = 0;           // 0 to 1: how far notes are brought to the same loudness, and strings to the same tone
    double vary = 0;           // 0 to 1: how much one pluck differs from the next
    int position = 0;          // the fret the first finger stays at; 0: the hand goes where the notes are
    int string = -1;           // every note on this string, if it has it: 0 (the highest) to 5; -1: wherever fits
    Slurs slurs = Slurs::Off;  // what a key does that goes down while the last one is held, near enough for the same string
    double slide = 0.12;       // s a slide takes
    double slurDb = 0;         // how hard fingers land, pull off and slide
    double palm = 0;           // 1/s: how hard the side of the plucking hand rests on the strings by the bridge (Guitar::palm)
    int harmonic = 0;          // notes are plucked while a finger touches the string at this share of its length: 2 (an octave up), 3, 4; 0: none
    double scrape = 0;         // how hard a pick drags over a wound string as it lets go: 1 as recorded on steel. Fingers on nylon don't
    double squeak = 0;         // N per m/s: how loud a finger is along a wound string
    double wheel = 0;          // semitones: where the pitch wheel is, for strings that were let go bent
  };
  static constexpr double kLowest = 40, kHighest = 83;                     // E2 to B5, a guitar's
  static constexpr double kLowestKey = 28, kHighestKey = 96;               // E1 to C7, as a keyboard

  void prepare(double sampleRate);      // allocates
  void set(const Settings& s);          // another guitar, or another way to play, fades what sounds and starts afresh

  // A note to pluck: a MIDI pitch, and the string it must be on (-1: any; one that hasn't got it is passed over). `id` is never
  // 0. `place` becomes its string's place, or -1 if this guitar hasn't got the note.
  struct Note { std::uint32_t id; double pitch; Pluck pluck; int string = -1; int place = -1; double bend = 0; bool slur = false;
    double even = -1, vary = -1, scrape = -1; };   // this note's own, where it has one: below 0, as in Settings
  void play(Note* notes, int count);    // notes that start together: 16 at most
  int play(std::uint32_t id, double pitch, const Pluck& p) { Note n{id, pitch, p}; play(&n, 1); return n.place; }
  // The notes a hand holding these could add on the strings between them: at most one a string, each one of the chord's own
  // notes in some octave, and in order with the rest. `notes` are MIDI notes from low to high. Returns how many; 4 at most.
  int fill(const int* notes, int count, int* added) const;
  // A note that was slurred from waits behind the new one while its key is down, and comes back when the new one is let go.
  void letGo(int place, std::uint32_t id);
  bool sounds(int place, std::uint32_t id) const { return place >= 0 && (strings_[place].id == id || waits(place, id)); }   // false once it's still, or taken
  bool waits(int place, std::uint32_t id) const;
  void bend(int place, std::uint32_t id, double semitones);   // while its key is down; afterwards it can only go back
  void stop();                          // all sound: fades within a few milliseconds
  void hush();                          // all notes off: the hand stops every string, until each is played again
  void render(float* out, int frames, float* hole = nullptr);  // ADDS, and to `hole` the part that is the sound hole's

  // Where the hand has it: how it was plucked can differ, when the hand was planned again since.
  int stringOf(int place) const { return strings_[place].on >= 0 ? strings_[place].on : strings_[place].string; }
  int fretOf(int place) const { return strings_[place].on >= 0 ? fretAt(strings_[place].on, strings_[place].pitch) : strings_[place].fret; }
  int stateOf(int place) const { return !strings_[place].id ? 0 : strings_[place].held ? 2 : 1; }   // still; ringing; its key is down
  int hand() const { return now_.position ? now_.position : hand_; }                                // the first finger's fret
  static constexpr int places() { return kPlaces; }

 private:
  static constexpr int kPlaces = Guitar<float>::kMaxStrings, kOwn = Guitar<float>::kStrings;
  struct String {
    std::uint32_t id = 0;            // the note on it, until it's still; 0: nobody plays it
    int string = 0, fret = 0;        // as it was plucked
    int on = -1;                     // the string of the neck it counts as, -1: none
    bool held = false;
    bool hushed = false;
    std::uint64_t since = 0;
    double pitch = 0;
    double age = 1e9;                // s since a finger or the plucking hand last did something to it
    double bend = 0, want = 0;       // semitones off `pitch`, now and asked for
    struct Behind { std::uint32_t id; double pitch; } behind[4] = {};
    int waiting = 0;                 // how many of those
    bool left = false;               // its key is up, with others waiting: in a moment the last of them comes back
    double leftFor = 0;
    int now = 0;                     // the fret that sounds: on the way to `fret` while it slides
    int from = 0;
    double slid = 1;                 // 0 to 1: how far
    Pluck last;
    double touched = 0;              // s left of a finger that touches it for a harmonic
    double soon = 0, loss = 0;       // what rests on the string now, by way of `soon`, so that a hand lands gently
  };

  // The neck as a note finds it, and where it could go.
  struct Neck { int at[kOwn] = {-1, -1, -1, -1, -1, -1};   // the place whose note counts as this string
    bool taken[kOwn] = {}; bool held[kOwn] = {}; int fret[kOwn] = {}; int hand = 1; double since[kOwn] = {}; double newest = 0; };
  struct Spot { int string = -1, fret = 0; bool spare = false; };
  struct Plan { Spot spot[16]; double cost = 1e30; };

  void swap();
  Neck look() const;
  int fretAt(int string, double pitch) const;
  double cost(const Neck& n, int string, int fret) const;
  static void put(Neck& n, int string, int fret, bool stays);
  void search(const Note* const* notes, int count, int at, const Neck& n, double soFar, Plan& now, Plan& best, int& budget) const;
  int spare() const;
  bool again(Note& n, double stuck);
  void pluck(Note& n, const Spot& spot);
  void rest(int place);
  bool slur(const Note& n);
  void finger(int place, int fret, double share);   // stops or frees the sounding string there, as hard as `share` of a hammer-on
  void move(int place, double pitch);        // the sounding string to another note, by the left hand alone
  double evened(int string, double pitch, double hardness, double even) const;

  Settings now_;
  Guitar<float> guitars_[2];            // the one playing, and the last one, fading
  int playing_ = 0;
  double rate_ = 48000, fade_ = 0;
  String strings_[kPlaces];
  std::uint64_t order_ = 0;
  int count_ = 0, look_ = 0;
  int hand_ = 1;                        // the fret the first finger is at
  double palm_ = 0;                     // as it is now: a hand takes a moment to land
  double idle_ = 0;                     // s since the last pluck
};

}  // namespace guitar
