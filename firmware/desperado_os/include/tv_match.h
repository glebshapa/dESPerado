#pragma once
#include "tv_ir_profiles.h"
#include <algorithm>
#include <cstring>
#include <vector>

struct TvCandidate {
  const TvIrBrand* brand;
  const TvIrProfile* profile;
  const TvIrSignal& key(TvKey k) const { return profile->buttons[static_cast<int>(k)]; }
};

inline bool sameTvSignal(const TvIrSignal& a, const TvIrSignal& b) {
  if (a.protocol != b.protocol || a.bits != b.bits || a.value != b.value) return false;
  if (a.protocol != TvIrProtocol::Raw) return true;
  return a.carrierKhz == b.carrierKhz && a.timingCount == b.timingCount &&
         std::memcmp(a.timings, b.timings, sizeof(uint16_t) * a.timingCount) == 0;
}

inline std::vector<TvCandidate> tvProbes(const std::vector<TvCandidate>& remaining, TvKey k) {
  std::vector<TvCandidate> probes;
  for (const auto& candidate : remaining) {
    if (!candidate.key(k).available()) continue;
    const auto duplicate = [&](const TvCandidate& other) { return sameTvSignal(candidate.key(k), other.key(k)); };
    if (std::none_of(probes.begin(), probes.end(), duplicate)) probes.push_back(candidate);
  }
  return probes;
}

inline void filterTvMatches(std::vector<TvCandidate>& remaining, TvKey k, const TvIrSignal& signal, bool matched) {
  remaining.erase(std::remove_if(remaining.begin(), remaining.end(), [&](const TvCandidate& c) {
    return sameTvSignal(c.key(k), signal) != matched;
  }), remaining.end());
}
