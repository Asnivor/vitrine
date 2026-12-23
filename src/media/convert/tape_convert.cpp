// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "media/convert/tape_convert.h"

#include "devices/storage/tape/formats/tape_formats.h"
#include "media/filesystems/tape/tape_signal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <functional>
#include <numeric>
#include <stdexcept>
#include <string>

namespace vitrine::media {
namespace {

using devices::SignalRun;
using devices::TapeBlock;
using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;

constexpr auto kTapeTargets = std::to_array<Target>({
    {"tzx", "tzx", "TZX", "ZX Spectrum and, named .cdt, Amstrad CPC; keeps every pulse"},
    {"tap", "tap", "TAP (ZX Spectrum)", "what the Spectrum's ROM can load; not a game's own loader"},
    {"wav", "wav", "WAV sound", "to play to a real machine"},
    {"csw", "csw", "CSW", "a recording's pulses, made small"},
    {"c64tap", "tap", "C64 TAP", "Commodore's machines"},
});

constexpr double kTStates = 3'500'000.0;      // a second
constexpr double kPauseTStates = 3494.4;      // a millisecond of a pause, as the TZX reader has it
constexpr std::uint32_t kPalC64 = 985248;     // Hz
constexpr std::int64_t kLongestPulse = 65535; // what a TZX's pulse can be
constexpr int kSampleRate = 44100;

void put(Bytes& to, std::uint32_t value, int bytes) {
  for (int i = 0; i < bytes; ++i) {
    to.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
  }
}

std::uint32_t milliseconds(std::int64_t tstates) {
  return static_cast<std::uint32_t>(
      std::clamp<long>(std::lround(static_cast<double>(tstates) / kPauseTStates), 0, 65535));
}

// ---- TZX ----

class TzxWriter {
public:
  TzxWriter() {
    for (const char c : {'Z', 'X', 'T', 'a', 'p', 'e', '!'}) {
      out.push_back(static_cast<std::uint8_t>(c));
    }
    out.push_back(0x1A);
    put(out, 1, 1);
    put(out, 20, 1);
  }

  void rom_block(View data, std::uint32_t pause) {
    out.push_back(0x10);
    put(out, std::max(pause, 1u), 2); // the readers take 0 for a second
    put(out, static_cast<std::uint32_t>(data.size()), 2);
    out.insert(out.end(), data.begin(), data.end());
    level_ = false;
  }

  void data_block(const SignalPart& p) {
    const bool tone = p.pilot_count != 0;
    out.push_back(tone ? 0x11 : 0x14);
    const std::array<int, 3> before{p.pilot, p.sync1, p.sync2};
    for (const int v : std::span(before).first(tone ? 3 : 0)) {
      put(out, static_cast<std::uint32_t>(std::min(v, 65535)), 2);
    }
    put(out, static_cast<std::uint32_t>(p.zero), 2);
    put(out, static_cast<std::uint32_t>(p.one), 2);
    if (tone) {
      put(out, static_cast<std::uint32_t>(std::min(p.pilot_count, 65535)), 2);
    }
    put(out, static_cast<std::uint32_t>(p.bits_in_last), 1);
    put(out, milliseconds(p.pause), 2);
    put(out, static_cast<std::uint32_t>(p.bytes.size()), 3);
    out.insert(out.end(), p.bytes.begin(), p.bytes.end());
    level_ = p.pause == 0 && (p.pilot_count % 2 != 0) != level_; // the sync and each bit are two edges
  }

  void pulses(std::span<const SignalRun> runs) {
    for (std::size_t i = 0; i < runs.size();) {
      if (runs[i].tstates > kLongestPulse) {
        set_level(!runs[i].level);
        out.push_back(0x20);
        put(out, std::max(milliseconds(runs[i].tstates), 1u), 2);
        level_ = false;
        ++i;
        continue;
      }
      set_level(!runs[i].level); // the first pulse goes away from it
      std::size_t same = i;
      while (same < runs.size() && runs[same].tstates == runs[i].tstates && same - i < 65535) {
        ++same;
      }
      if (same - i >= 4) {
        out.push_back(0x12);
        put(out, static_cast<std::uint32_t>(runs[i].tstates), 2);
        put(out, static_cast<std::uint32_t>(same - i), 2);
        level_ = runs[same - 1].level;
        i = same;
        continue;
      }
      std::size_t end = i;
      while (end < runs.size() && end - i < 255 && runs[end].tstates <= kLongestPulse &&
             !(end + 3 < runs.size() && runs[end].tstates == runs[end + 1].tstates &&
               runs[end].tstates == runs[end + 2].tstates && runs[end].tstates == runs[end + 3].tstates)) {
        ++end;
      }
      out.push_back(0x13);
      put(out, static_cast<std::uint32_t>(end - i), 1);
      for (; i < end; ++i) {
        put(out, static_cast<std::uint32_t>(runs[i].tstates), 2);
        level_ = runs[i].level;
      }
    }
  }

  void stop() {
    out.push_back(0x20);
    put(out, 0, 2);
  }

  Bytes out;

private:
  void set_level(bool level) {
    if (level_ != level) {
      out.push_back(0x2B);
      put(out, 1, 4);
      put(out, level ? 1 : 0, 1);
      level_ = level;
    }
  }

  bool level_ = false;
};

// ---- a sound ----

Bytes write_wav(std::span<const SignalRun> runs) {
  // it starts with a quarter of a second of nothing, for the machine's (or the reader's) level to settle
  Bytes samples(kSampleRate / 4, 128);
  double carried = 0, area = 0; // of the sample being filled: how much of it, and the level times that
  constexpr double kPerSample = kTStates / kSampleRate;
  for (const auto& r : runs) {
    double left = static_cast<double>(r.tstates);
    const double level = r.level ? 1 : -1;
    while (left > 0) {
      const double part = std::min(left, kPerSample - carried);
      area += part * level;
      carried += part;
      left -= part;
      if (carried >= kPerSample - 1e-6) {
        samples.push_back(static_cast<std::uint8_t>(128 + std::lround(100 * area / kPerSample)));
        carried = area = 0;
      }
    }
  }
  Bytes out;
  const auto text = [&](std::string_view s) { out.insert(out.end(), s.begin(), s.end()); };
  text("RIFF");
  put(out, static_cast<std::uint32_t>(36 + samples.size() + samples.size() % 2), 4);
  text("WAVEfmt ");
  put(out, 16, 4);
  put(out, 1, 2); // plain samples
  put(out, 1, 2); // one channel
  put(out, kSampleRate, 4);
  put(out, kSampleRate, 4);
  put(out, 1, 2);
  put(out, 8, 2); // bits
  text("data");
  put(out, static_cast<std::uint32_t>(samples.size()), 4);
  out.insert(out.end(), samples.begin(), samples.end());
  if (samples.size() % 2 != 0) {
    out.push_back(0);
  }
  return out;
}

// ---- what is lost ----

// A pulse, or a tone: many alike in a row.
struct Token {
  std::int64_t tstates = 0;
  std::size_t count = 1;
  bool pilot = false; // a tone before a block's sync, however long
};

std::vector<Token> tokens(const std::vector<SignalRun>& runs) {
  constexpr std::int64_t kSilence = 14000; // 4 ms: a silence, which may be cut in another way
  constexpr std::size_t kTone = 64;
  std::vector<Token> out;
  for (std::size_t i = 0; i < runs.size();) {
    if (runs[i].tstates > kSilence) {
      ++i;
      continue;
    }
    std::int64_t sum = 0;
    std::size_t n = i;
    while (n < runs.size() &&
           (n == i || std::abs(runs[n].tstates * static_cast<std::int64_t>(n - i) - sum) * 4 <= sum)) {
      sum += runs[n++].tstates;
    }
    if (n - i < kTone) {
      out.push_back({runs[i++].tstates});
      continue;
    }
    const auto mean = sum / static_cast<std::int64_t>(n - i);
    const bool pilot = n - i >= 200 && n + 1 < runs.size() && (runs[n].tstates + runs[n + 1].tstates) * 2 < mean * 3;
    out.push_back({mean, n - i, pilot});
    i = n;
  }
  return out;
}

// How `to` differs from `from`, pulse by pulse, each as long as the other to within a quarter or a sound's sample.
std::vector<std::string> compare(const std::vector<SignalRun>& from, const std::vector<SignalRun>& to) {
  constexpr std::int64_t kSample = 160; // T-states, two samples of 44,100 a second
  const auto a = tokens(from), b = tokens(to);
  const auto same = [&](const Token& x, const Token& y) {
    return std::abs(x.tstates - y.tstates) <= std::max(kSample, x.tstates / 4) &&
           ((x.pilot && y.pilot) || (x.count <= y.count + 2 && y.count <= x.count + 2));
  };
  std::size_t i = 0, k = 0, wrong = 0;
  while (i < a.size() && k < b.size()) {
    if (same(a[i], b[k])) {
      ++i;
      ++k;
      continue;
    }
    // where they agree again: a few pulses on, in either
    constexpr std::size_t kLook = 64, kAgree = 8;
    std::size_t skip_a = 1, skip_b = 1;
    bool found = false;
    for (std::size_t far = 1; far <= kLook && !found; ++far) {
      for (std::size_t x = 0; x <= far && !found; ++x) {
        std::size_t agree = 0;
        while (agree < kAgree && i + x + agree < a.size() && k + far - x + agree < b.size() &&
               same(a[i + x + agree], b[k + far - x + agree])) {
          ++agree;
        }
        if (agree == kAgree) {
          skip_a = x;
          skip_b = far - x;
          found = true;
        }
      }
    }
    wrong += std::max(skip_a, skip_b);
    constexpr std::size_t kHopeless = 5000;
    if (wrong > kHopeless && !found) {
      break; // the rest are taken for wrong too
    }
    i += skip_a;
    k += skip_b;
  }
  wrong += std::max(a.size() - i, b.size() - k);
  // the edges of a silence may come out as a pulse more or less, twice for each of them
  const auto silences = std::ranges::count_if(from, [](const SignalRun& r) { return r.tstates > 14000; });
  if (wrong <= 4 + 2 * static_cast<std::size_t>(silences)) {
    return {};
  }
  return {std::format("{} of its {} pulses, which come out otherwise", wrong, from.size())};
}

// Whether it has the check the Spectrum's ROM ends a block with.
bool checks(View d) { return std::accumulate(d.begin(), d.end(), 0, std::bit_xor<int>()) == 0; }

std::string block_name(View d) {
  if (d.size() == 19 && d[0] == 0) {
    std::string name;
    for (const auto c : d.subspan(2, 10)) {
      name += c >= 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
    }
    name.erase(name.find_last_not_of(' ') + 1);
    return "the header of " + name;
  }
  return std::format("{} bytes", d.size());
}

Conversion to_tap(const std::vector<SignalRun>& runs, bool exact) {
  Conversion result;
  const auto add = [&](View d) {
    put(result.image, static_cast<std::uint32_t>(d.size()), 2);
    result.image.insert(result.image.end(), d.begin(), d.end());
  };
  std::size_t lost = 0;
  std::string first;
  const auto lose = [&](const std::string& what) {
    if (lost++ == 0) {
      first = what;
    }
  };
  for (const auto& p : find_parts(runs, exact)) {
    // a scrap of a recording that happens to sound like a block has no right check
    if (p.is_rom_speed() && p.bytes.size() < 65536 && (exact || checks(p.bytes) || p.bytes.size() > 16)) {
      add(p.bytes);
    } else if (!p.bytes.empty()) {
      lose(block_name(p.bytes));
    } else if (p.last - p.first >= 16) {
      lose(std::format("{} pulses", p.last - p.first));
    }
  }
  if (lost != 0) {
    result.losses.push_back(std::format(
        "{} blocks that aren't as the Spectrum's ROM saves them, such as a game's own loader reads (the first: {})",
        lost, first));
  }
  return result;
}

Conversion to_tzx(const std::vector<TapeBlock>& blocks, const std::vector<SignalRun>& runs, bool exact) {
  TzxWriter tzx;
  const bool plain = std::ranges::all_of(
      blocks, [](const TapeBlock& b) { return b.type == devices::TapeBlockType::StandardSpeedData; });
  if (plain) {
    for (const auto& b : blocks) {
      tzx.rom_block(b.data, static_cast<std::uint32_t>(b.pause_ms));
    }
  } else {
    const auto parts = find_parts(runs, exact);
    for (const auto& p : parts) {
      if (p.bytes.empty()) {
        // the hiss before and after a recording is no signal
        const bool outside = &p == &parts.front() || &p == &parts.back();
        if (exact || !outside || p.last - p.first >= 64) {
          tzx.pulses(std::span(runs).subspan(p.first, p.last - p.first));
        }
      } else if (p.is_rom_speed() && p.bytes.size() < 65536 && p.pause > 0 && checks(p.bytes)) {
        tzx.rom_block(p.bytes, milliseconds(p.pause));
      } else {
        tzx.data_block(p);
      }
    }
  }
  Conversion result;
  result.image = std::move(tzx.out);
  result.losses = compare(runs, devices::tape_signal(devices::read_tzx(result.image)));
  return result;
}

} // namespace

std::span<const Target> tape_targets() { return kTapeTargets; }

std::vector<const Target*> tape_targets_for(std::string_view format) {
  std::vector<const Target*> out;
  const bool spectrum = format == "tap" || format == "tzx" || format == "pzx";
  if (tape_blocks_known(format)) {
    for (const auto& t : kTapeTargets) {
      const bool suits = t.id == "wav" || t.id == "csw"   ? true
                         : t.id == "tzx" || t.id == "tap" ? spectrum || is_sound(format)
                                                          : is_sound(format);
      if (suits && t.id != format) {
        out.push_back(&t);
      }
    }
  }
  return out;
}

Conversion convert_tape(std::string_view format, View data, std::string_view target) {
  const auto suits = tape_targets_for(format);
  if (std::ranges::none_of(suits, [&](const Target* t) { return t->id == target; })) {
    throw std::runtime_error("this tape can't be written in that format");
  }
  const auto blocks = tape_blocks(format, data);
  const auto runs = devices::tape_signal(blocks);
  if (runs.empty()) {
    throw std::runtime_error("there is nothing on this tape");
  }
  const bool exact = !is_sound(format);
  Conversion result;
  if (target == "tzx") {
    result = to_tzx(blocks, runs, exact);
  } else if (target == "tap") {
    result = to_tap(runs, exact);
  } else if (target == "wav") {
    result.image = write_wav(runs);
    result.losses = compare(runs, devices::tape_signal(devices::read_wav(result.image)));
  } else if (target == "csw") {
    result.image = devices::write_csw(blocks);
    result.losses = compare(runs, devices::tape_signal(devices::read_csw(result.image)));
  } else {
    result.image = devices::write_c64_tap(blocks, kPalC64);
    result.losses = compare(runs, devices::tape_signal(devices::read_c64_tap(result.image, kPalC64)));
  }
  if (result.image.empty() && result.losses.empty()) {
    result.losses.emplace_back("anything of it");
  }
  return result;
}

} // namespace vitrine::media
