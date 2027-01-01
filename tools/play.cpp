// Plays the guitar model on its own, for listening and measurements:
//
//   guitar_play OUT.f32 GUITAR RATE SECONDS < SCORE     mono floats; GUITAR is nylon or steel
//     SCORE, a line per event, in order of time:
//       T pluck PLACE STRING FRET PULL_MM PLACE_MM HALFWIDTH_MM TOUCH_DB ANGLE      PLACE 1-6: the guitar's own strings, 7-16: further ones
//       T damp PLACE LOSS          LOSS per second, 0 none
//   guitar_play --speed GUITAR [STRINGS] [SECONDS]      how many times real time, every string plucked hard four times a second
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#include "../src/model/Guitar.h"

using namespace guitar;

static const GuitarSpec* find(const char* name) {
  for (const auto& g : kGuitars) if (!std::strcmp(g.name, name)) return &g;
  std::fprintf(stderr, "no guitar called %s\n", name);
  std::exit(2);
}

static int speed(const GuitarSpec& g, int strings, double seconds) {
  for (int kind = 0; kind < 3; ++kind) {
    double best = 0, block128 = 1;
    for (int run = 0; run < 3; ++run) {
      auto m = std::make_unique<Guitar<float>>();
      m->prepare(48000);
      m->setSpec(g);
      if (kind == 1) m->setRest(0, 0);
      if (kind == 2) m->setStretch(0);
      Pluck p;
      p.pull = 0.003;
      p.place = g.pluckPlace;
      const auto t0 = std::chrono::steady_clock::now();
      float block[128], sum = 0;
      double longest = 0;
      for (int t = 0; t < seconds * 48000; t += 128) {
        const auto b0 = std::chrono::steady_clock::now();
        if (t % 12000 < 128) for (int i = 0; i < strings; ++i) { m->fret(i, i % 6, i / 6, g.strings[i % 6].midi + i / 6); m->pluck(i, p); }
        std::memset(block, 0, sizeof block);
        m->render(block, 128);
        sum += block[5];
        longest = std::max(longest, std::chrono::duration<double>(std::chrono::steady_clock::now() - b0).count());
      }
      const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      if (seconds / took > best) best = seconds / took;
      block128 = std::min(block128, longest);
      if (sum == 12345.f) std::puts("");
    }
    std::printf("%s, %d strings, %s: %.1fx real time; longest block of 128 samples %.0f%% of its time\n", g.name, strings, kind == 0 ? "as played" : kind == 1 ? "stretching never rests" : "no stretching", best, block128 * 48000 / 128 * 100);
  }
  return 0;
}

int main(int argc, char** argv) {
  if (argc >= 3 && !std::strcmp(argv[1], "--speed")) return speed(*find(argv[2]), argc > 3 ? std::atoi(argv[3]) : 6, argc > 4 ? std::atof(argv[4]) : 5);
  if (argc != 5) { std::puts("see the top of tools/play.cpp"); return 2; }
  const GuitarSpec& g = *find(argv[2]);
  const double rate = std::atof(argv[3]);
  auto m = std::make_unique<Guitar<float>>();
  m->prepare(rate);
  m->setSpec(g);
  std::vector<float> y(static_cast<std::size_t>(std::atof(argv[4]) * rate));
  std::size_t at = 0;
  const auto until = [&](double t) {
    const auto to = static_cast<std::size_t>(t * rate + 0.5);
    if (to > at && to <= y.size()) { m->render(y.data() + at, static_cast<int>(to - at)); at = to; }
  };
  double t;
  char what[16];
  while (std::scanf("%lf %15s", &t, what) == 2) {
    until(t);
    int place;
    if (!std::strcmp(what, "pluck")) {
      int string, fret;
      double pull, from, half, touch, angle;
      if (std::scanf("%d %d %d %lf %lf %lf %lf %lf", &place, &string, &fret, &pull, &from, &half, &touch, &angle) != 8) break;
      Pluck p;
      p.pull = pull * 1e-3; p.place = from * 1e-3; p.halfWidth = half * 1e-3; p.touchDb = touch; p.angle = angle;
      m->fret(place - 1, string - 1, fret, g.strings[string - 1].midi + fret);
      m->pluck(place - 1, p);
    } else {
      double loss;
      if (std::scanf("%d %lf", &place, &loss) != 2) break;
      m->damp(place - 1, loss);
    }
  }
  until(static_cast<double>(y.size()) / rate);
  std::FILE* f = std::fopen(argv[1], "wb");
  if (!f) return 1;
  std::fwrite(y.data(), sizeof(float), y.size(), f);
  std::fclose(f);
  return 0;
}
