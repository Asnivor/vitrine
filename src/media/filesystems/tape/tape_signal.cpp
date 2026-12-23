// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/filesystems/tape/tape_signal.h"

#include "devices/storage/tape/formats/oric_tap/oric_tap.h"
#include "devices/storage/tape/formats/wavpack/wavpack_format.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace vitrine::media {
namespace {

using Runs = std::span<const devices::SignalRun>;

constexpr std::int64_t kShortestPilot = 350, kLongestPilot = 5000; // T-states a pulse
constexpr std::size_t kPilotPulses = 200;                          // fewer are no tone to lock on to
constexpr std::int64_t kGap = 14000;                               // 4 ms: no bit is as long
constexpr std::uint32_t kPalC64 = 985248;

bool near(double value, double wanted, double share) { return std::abs(value - wanted) <= wanted * share; }

// How many runs from `at` make one steady tone, and its mean.
struct Tone {
  std::size_t count = 0;
  double mean = 0;
};

Tone tone_at(Runs runs, std::size_t at, bool exact) {
  Tone t;
  if (runs[at].tstates < kShortestPilot || runs[at].tstates > kLongestPilot) {
    return t;
  }
  // Recordings are often a little lopsided, so a pulse is judged with the one after it.
  double sum = 0;
  std::size_t i = at;
  while (i < runs.size()) {
    const auto length = static_cast<double>(runs[i].tstates);
    const double mean = t.count == 0 ? length : sum / static_cast<double>(t.count);
    if (exact ? runs[i].tstates != runs[at].tstates : !near(length, mean, 0.25)) {
      break;
    }
    sum += length;
    ++t.count;
    ++i;
  }
  t.mean = t.count == 0 ? 0 : sum / static_cast<double>(t.count);
  return t;
}

int rounded(double v) { return static_cast<int>(std::lround(v)); }

// The bits from run `at` on, a pair of pulses longer than `border` being a 1; 0: to be found out. False if there is no
// whole byte of them.
bool read_bits(Runs runs, std::size_t at, bool exact, SignalPart& part, double border = 0) {
  const auto pilot = static_cast<double>(part.pilot);
  // The two sorts of bit are told apart by the shortest and longest among the first; a block may start with many of one
  // sort, so the sync says what they are likely to be: the Spectrum's is a third of its tone, the CPC's one of its 0s.
  const bool spectrum = part.sync1 + part.sync2 < pilot * 0.84;
  const bool known = border != 0;
  border = known ? border : pilot * (spectrum ? 0.59 : 0.75) * 2;
  double low = 1e9, high = 0;
  for (std::size_t i = at; i + 1 < runs.size() && i < at + 4096; i += 2) {
    const auto pair = static_cast<double>(runs[i].tstates + runs[i + 1].tstates);
    if (pair > pilot * 4) {
      break;
    }
    low = std::min(low, pair);
    high = std::max(high, pair);
  }
  if (!known && high > low * 1.5) {
    border = (low + high) / 2;
  }
  double sums[2]{};
  std::size_t counts[2]{};
  std::vector<bool> bits;
  std::size_t i = at;
  for (; i < runs.size(); i += 2) {
    const auto a = static_cast<double>(runs[i].tstates);
    const auto b = i + 1 < runs.size() ? static_cast<double>(runs[i + 1].tstates) : 0.0;
    if (a > border) {
      break;
    }
    const bool ends = b > border || i + 1 == runs.size(); // its second half runs into the silence
    const double pair = ends ? a * 2 : a + b;
    const bool bit = pair > border;
    if (counts[bit] > 8 && !near(pair, sums[bit] / static_cast<double>(counts[bit]), exact ? 0.0001 : 0.22)) {
      break;
    }
    if (exact && (counts[bit] > 0 && !near(pair, sums[bit] / static_cast<double>(counts[bit]), 0.0001))) {
      break;
    }
    if (exact && a != b) {
      break;
    }
    sums[bit] += pair;
    ++counts[bit];
    bits.push_back(bit);
    if (ends) {
      ++i;
      break;
    }
  }
  if (bits.size() < 8) {
    return false;
  }
  part.last = std::min(i, runs.size());
  part.zero = counts[0] != 0 ? rounded(sums[0] / static_cast<double>(counts[0]) / 2) : 0;
  part.one = counts[1] != 0 ? rounded(sums[1] / static_cast<double>(counts[1]) / 2) : 0;
  part.zero = part.zero != 0 ? part.zero : rounded(part.one / 2.0);
  part.one = part.one != 0 ? part.one : part.zero * 2;
  // A recording has a stray bit or two where the sound stops; an image doesn't.
  part.bits_in_last = exact && bits.size() % 8 != 0 ? static_cast<int>(bits.size() % 8) : 8;
  const std::size_t bytes = exact ? (bits.size() + 7) / 8 : bits.size() / 8;
  part.bytes.assign(bytes, 0);
  for (std::size_t n = 0; n < bits.size() && n / 8 < bytes; ++n) {
    if (bits[n]) {
      part.bytes[n / 8] |= static_cast<std::uint8_t>(0x80 >> (n % 8));
    }
  }
  return true;
}

} // namespace

bool SignalPart::is_rom_speed() const {
  const double speed = pilot / 2168.0; // a recorder's own, a little fast or slow
  return !bytes.empty() && bits_in_last == 8 && pilot_count >= 256 && near(speed, 1, 0.12) &&
         near(zero, 855 * speed, 0.09) && near(one, 1710 * speed, 0.09) && near(sync1, 667 * speed, 0.25) &&
         near(sync2, 735 * speed, 0.25);
}

std::vector<SignalPart> find_parts(Runs runs, bool exact) {
  std::vector<SignalPart> parts;
  std::size_t other = 0; // where the pulses that are no data began
  const auto end_other = [&](std::size_t at) {
    if (at > other) {
      SignalPart p;
      p.first = other;
      p.last = at;
      parts.push_back(std::move(p));
    }
  };
  for (std::size_t i = 0; i < runs.size();) {
    const auto tone = tone_at(runs, i, exact);
    const std::size_t sync = i + tone.count;
    if (tone.count < kPilotPulses || sync + 2 >= runs.size()) {
      i += std::max<std::size_t>(tone.count, 1);
      continue;
    }
    SignalPart p;
    p.first = i;
    p.pilot = rounded(tone.mean);
    p.pilot_count = static_cast<int>(tone.count);
    p.sync1 = static_cast<int>(std::min<std::int64_t>(runs[sync].tstates, kGap));
    p.sync2 = static_cast<int>(std::min<std::int64_t>(runs[sync + 1].tstates, kGap));
    if (p.sync1 >= p.pilot || p.sync2 >= p.pilot || !read_bits(runs, sync + 2, exact, p)) {
      i = sync;
      continue;
    }
    end_other(i);
    // Up to three runs of silence follow it: the ROM's last edge, and the pause.
    std::size_t after = p.last;
    std::int64_t silence = 0;
    while (after < runs.size() && after < p.last + 3 && tone_at(runs, after, exact).count < 4) {
      silence += runs[after++].tstates;
    }
    if (!exact && p.last > 0 && runs[p.last - 1].tstates > kGap) {
      silence += runs[p.last - 1].tstates;
    }
    if (silence >= kGap || after == runs.size()) {
      p.pause = silence;
      p.last = after;
    }
    i = other = p.last;
    parts.push_back(std::move(p));
    // Some loaders' blocks follow one another with a few odd pulses between them and no tone.
    while (parts.back().pause == 0) {
      const auto& before = parts.back();
      constexpr std::size_t kBetween = 24, kFewest = 8; // pulses, bytes
      SignalPart next;
      std::size_t from = other;
      for (; from < other + kBetween && from + 16 * kFewest < runs.size(); ++from) {
        next = {};
        next.first = from;
        next.pilot = before.one;
        if (read_bits(runs, from, exact, next, before.zero + before.one) && next.bytes.size() >= kFewest) {
          break;
        }
        next.bytes.clear();
      }
      if (next.bytes.empty()) {
        break;
      }
      next.pilot = 0;
      end_other(from);
      std::int64_t silence = 0;
      std::size_t end = next.last;
      while (end < runs.size() && end < next.last + 3 && tone_at(runs, end, exact).count < 4) {
        silence += runs[end++].tstates;
      }
      if (silence >= kGap) {
        next.pause = silence;
        next.last = end;
      }
      i = other = next.last;
      parts.push_back(std::move(next));
    }
  }
  end_other(runs.size());
  return parts;
}

bool is_sound(std::string_view format) { return format == "wav" || format == "csw" || format == "wv"; }

bool tape_blocks_known(std::string_view format) {
  static constexpr std::array<std::string_view, 12> kKnown{"tap", "tzx",    "pzx", "csw",     "wav",    "wv",
                                                           "uef", "msxcas", "cas", "orictap", "svicas", "c64tap"};
  return std::ranges::find(kKnown, format) != kKnown.end();
}

std::vector<devices::TapeBlock> tape_blocks(std::string_view format, std::span<const std::uint8_t> data) {
  if (format == "msxcas") {
    return devices::read_msx_cas(data);
  }
  if (format == "svicas") {
    return devices::read_svi_cas(data);
  }
  if (format == "cas") {
    return devices::read_cas(data);
  }
  if (format == "orictap") {
    return devices::read_oric_tap(data);
  }
  if (format == "c64tap") {
    return devices::read_c64_tap(data, kPalC64);
  }
  return tape_blocks_known(format) ? devices::read_tape(data) : std::vector<devices::TapeBlock>();
}

} // namespace vitrine::media
