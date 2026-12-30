#pragma once
#include <span>
#include <string>
#include <vector>

namespace f1 {

/** A recording that runs on into its own start. */
struct Recording {
  double rate = 48000;
  std::vector<float> samples;
};

/** An engine recorded at one note. Playing it faster or slower gives the others. */
struct EngineLoop {
  double hz = 0;
  Recording recording;
};

/** The recordings behind the replay's sound; the same files as the page's. */
struct SoundBank {
  std::vector<EngineLoop> f1, safetyCar;  // lowest note first
  Recording wind, rain, crowd, cheer, rotor;
};

/** Reads a 16-bit mono WAV file. Throws std::runtime_error for anything else. */
Recording parseWav(std::span<const char> bytes);

/** Reads sounds.json in the folder and every recording it lists. Throws std::runtime_error. */
SoundBank loadSoundBank(const std::string& folder);

/**
 * How loud to play each of an engine's loops for a note, from 0 to 1. The total power is always 1.
 * The same rule as src/web/static/sound-bank.js.
 */
std::vector<double> loopWeights(const std::vector<EngineLoop>& loops, double frequency);

}  // namespace f1
