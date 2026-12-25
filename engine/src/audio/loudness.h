// Loudness and peaks as in ITU-R BS.1770-4, and the limiter that keeps peaks under a ceiling.
#pragma once

#include <optional>

#include "audio/sound.h"

namespace ae {

double db_to_gain(double db);
double gain_to_db(double gain);  // -200 for silence.

// Integrated loudness in LUFS. Nothing if the sound is silent or shorter than 0.4 s.
std::optional<double> integrated_loudness(const Sound& sound);

// The highest level between samples too, found at four times the sample rate, as a gain (1 is full scale).
double true_peak(const Sound& sound);

// Turns the sound down around peaks that would pass the ceiling, a few milliseconds ahead. Returns the
// smallest gain it used.
double limit(Sound& sound, double ceiling);

}  // namespace ae
