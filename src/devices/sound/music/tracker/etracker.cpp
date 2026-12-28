// SPDX-License-Identifier: LGPL-3.0-only AND GPL-3.0-or-later
// Copyright (c) Vitamin/CAIG (ZXTune)
// Derived from: ZXTune @ 427aaa958b src/formats/chiptune/saa/etracker.cpp, src/module/players/saa/etracker.cpp,
//               saa_base.cpp (https://github.com/vitamin-caig/zxtune, LGPL-3.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later
//
// E-Tracker modules for the SAA 1099. As ZXTune does, the patterns are read whole into lines when the
// module is opened, then played a frame at a time: each frame builds the registers afresh (levels,
// tones, octaves, the tone and noise mixers, the noise clocks) and writes those it set, plus an
// envelope when a line asks for one.

#include "devices/sound/music/tracker/etracker.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <vector>

namespace vitrine::devices::ay {

namespace {

constexpr std::size_t kMinSize = 96, kMaxSize = 0x8000;
constexpr std::size_t kMaxPositions = 255, kMaxPatternSize = 64, kMaxObjects = 32;
constexpr char kSignature[] = "ETracker (C) BY ESI.";
constexpr std::size_t kSignatureAt = 10, kHeaderSize = 0x1E;

struct SampleLine {
  int left = 0, right = 0;  // 0-15
  bool tone = false, noise = false;
  int deviation = 0, noise_freq = 0;
};
template <class Line> struct Lines {
  std::vector<Line> lines;
  std::size_t loop = 0;
};
using Sample = Lines<SampleLine>;
using Ornament = Lines<int>;

// A channel's cell on a line: what is set, in the order the player applies it.
struct Cell {
  bool rest = false;
  std::optional<int> note, sample, ornament, attenuation;
  std::optional<bool> swap;
  std::optional<int> envelope, noise;
};
struct Line {
  std::optional<int> tempo;
  std::array<Cell, 6> cells;
};
struct Pattern {
  std::vector<std::optional<Line>> lines;  // by line number; empty lines are nullopt
};
struct Position {
  int pattern = 0, transposition = 0;
};

struct Module {
  std::vector<Position> positions;
  std::size_t loop = 0;
  std::array<Pattern, kMaxObjects> patterns;
  std::array<Sample, kMaxObjects> samples;
  std::array<Ornament, kMaxObjects> ornaments;
};

struct Bad : std::runtime_error {
  using std::runtime_error::runtime_error;
};

class Reader {
public:
  explicit Reader(std::span<const std::uint8_t> d) : d_(d.first(std::min(d.size(), kMaxSize))) {}

  Module read() {
    Module m;
    read_decode_table();
    read_positions(m);
    std::array<bool, kMaxObjects> used_patterns{}, used_samples{}, used_ornaments{};
    for (const auto& p : m.positions) {
      used_patterns[static_cast<std::size_t>(p.pattern)] = true;
    }
    for (std::size_t p = 0; p < kMaxObjects; ++p) {
      if (used_patterns[p]) {
        m.patterns[p] = read_pattern(p, used_samples, used_ornaments);
      }
    }
    if (std::none_of(used_samples.begin(), used_samples.end(), [](bool b) { return b; })) {
      throw Bad("no samples are used");
    }
    for (std::size_t i = 0; i < kMaxObjects; ++i) {
      if (used_samples[i]) {
        m.samples[i] = read_sample(word(header(4) + i * 2));
      }
      if (used_ornaments[i]) {
        m.ornaments[i] = read_ornament(word(header(6) + i * 2));
      }
    }
    return m;
  }

private:
  std::uint8_t byte(std::size_t at) const {
    if (at >= d_.size()) {
      throw Bad("the module runs past its end");
    }
    return d_[at];
  }
  std::size_t word(std::size_t at) const { return byte(at) | (byte(at + 1) << 8); }
  std::size_t header(std::size_t at) const { return word(at); }  // positions 0, patterns 2, samples 4, ornaments 6, decode 8

  void read_decode_table() {
    std::size_t at = header(8);
    marker_ = byte(at++);
    while (at < d_.size()) {
      const int code = byte(at++);
      if (code == 0) {
        break;
      }
      lengths_.push_back({code, byte(at++)});
    }
  }
  int decode_length(int code) const {
    for (const auto& [c, n] : lengths_) {
      if (c == code) {
        return n;
      }
    }
    return 0;
  }

  void read_positions(Module& m) const {
    Position entry;
    for (std::size_t at = header(0);; ++at) {
      if (m.positions.size() > kMaxPositions) {
        throw Bad("too many positions");
      }
      const int v = byte(at);
      if (v == 0xFF) {
        break;
      }
      if (v == 0xFE) {
        m.loop = m.positions.size();
      } else if (v >= 0x60) {
        entry.transposition = v - 0x60;
      } else {
        if (v % 3 != 0) {
          throw Bad("a position that isn't a pattern");
        }
        entry.pattern = v / 3;
        m.positions.push_back(entry);
      }
    }
    if (m.positions.empty()) {
      throw Bad("no positions");
    }
    m.loop = std::min(m.loop, m.positions.size() - 1);
  }

  struct Cursor {
    std::size_t offset = 0;
    int counter = 0;
  };

  bool has_line(const std::array<Cursor, 6>& cs) const {
    for (const auto& c : cs) {
      if (c.counter != 0) {
        continue;
      }
      if (c.offset >= d_.size() || d_[c.offset] == 0x51) {
        return false;
      }
    }
    return true;
  }

  Pattern read_pattern(std::size_t index, std::array<bool, kMaxObjects>& samples,
                       std::array<bool, kMaxObjects>& ornaments) const {
    std::array<Cursor, 6> cs;
    const std::size_t table = header(2) + index * 12;
    for (std::size_t ch = 0; ch < 6; ++ch) {
      cs[ch].offset = word(table + ch * 2);
      if (cs[ch].offset < kHeaderSize || cs[ch].offset >= d_.size()) {
        throw Bad("a pattern outside the module");
      }
    }
    Pattern p;
    std::size_t line = 0;
    std::size_t size = kMaxPatternSize;
    for (; line < kMaxPatternSize; ++line) {
      const int skip = std::min_element(cs.begin(), cs.end(), [](const Cursor& a, const Cursor& b) {
                         return a.counter < b.counter;
                       })->counter;
      if (skip != 0) {
        for (auto& c : cs) {
          c.counter -= skip;
        }
        line += static_cast<std::size_t>(skip);
      }
      if (!has_line(cs)) {
        size = std::max<std::size_t>(line, 1);
        break;
      }
      Line l;
      for (std::size_t ch = 0; ch < 6; ++ch) {
        auto& c = cs[ch];
        if (c.counter != 0) {
          --c.counter;
          continue;
        }
        read_channel(c, l.cells[ch], l.tempo, samples, ornaments);
      }
      if (line < kMaxPatternSize) {
        p.lines.resize(line + 1);
        p.lines[line] = l;
      }
    }
    p.lines.resize(std::min(size, kMaxPatternSize));
    return p;
  }

  void read_channel(Cursor& c, Cell& cell, std::optional<int>& tempo, std::array<bool, kMaxObjects>& samples,
                    std::array<bool, kMaxObjects>& ornaments) const {
    while (c.offset < d_.size()) {
      const int cmd = d_[c.offset++];
      if (cmd >= 0xD2) {
        c.counter = cmd - 0xD2;
        break;
      } else if (cmd >= 0x72) {
        cell.note = cmd - 0x72;
      } else if (cmd >= 0x52) {
        cell.sample = cmd - 0x52;
        samples[static_cast<std::size_t>(cmd - 0x52)] = true;
      } else if (cmd == 0x51) {
        break;
      } else if (cmd == 0x50) {
        cell.rest = true;
      } else if (cmd >= 0x30) {
        cell.ornament = cmd - 0x30;
        ornaments[static_cast<std::size_t>(cmd - 0x30)] = true;
      } else if (cmd >= 0x2E) {
        cell.swap = cmd > 0x2E;
      } else if (cmd >= 0x21) {
        cell.envelope = cmd - 0x21;
      } else if (cmd >= 0x11) {
        cell.attenuation = cmd - 0x11;
      } else if (cmd >= 0x0F) {
        cell.noise = cmd != 0x0F ? 3 : 0;
      } else {
        tempo = cmd + 1;
      }
    }
  }

  Sample read_sample(std::size_t at) const {
    Sample s;
    std::optional<std::size_t> loop;
    SampleLine line;
    for (int dev_skip = 0, vol_skip = 0;;) {
      if (dev_skip == 0) {
        dev_skip = 1;
        bool finished = false;
        for (;;) {
          const int v = byte(at++);
          if ((v & 1) == 0) {
            if (v == 0xFE) {
              loop = s.lines.size();
              continue;
            }
            if (v == 0xFC) {
              finished = true;
              break;
            }
            dev_skip = 2 + (v >> 1);
          } else {
            line.tone = (v & 16) != 0;
            line.noise = (v & 32) != 0;
            line.noise_freq = v >> 6;
            line.deviation = (((v & 0x0E) >> 1) << 8) | byte(at++);
            break;
          }
        }
        if (finished) {
          break;
        }
      }
      if (vol_skip == 0) {
        const int v = byte(at++);
        int level = v;
        if (v == marker_) {
          vol_skip = byte(at++);
          level = byte(at++);
        } else if ((vol_skip = decode_length(v)) != 0) {
          level = byte(at++);
        } else {
          vol_skip = 1;
        }
        line.left = level & 15;
        line.right = level >> 4;
      }
      if (const int n = std::min(dev_skip, vol_skip); n != 0) {
        s.lines.insert(s.lines.end(), static_cast<std::size_t>(n), line);
        dev_skip -= n;
        vol_skip -= n;
      }
      if (s.lines.size() > 0x4000) {
        throw Bad("a sample that doesn't end");
      }
    }
    s.loop = std::min(loop.value_or(s.lines.size()), s.lines.size());
    return s;
  }

  Ornament read_ornament(std::size_t at) const {
    Ornament o;
    std::optional<std::size_t> loop;
    int line = 0;
    std::size_t skip = 1;
    for (;;) {
      const int v = byte(at++);
      if (v < 0x60) {
        line = v;
      } else if (v == 0xFF) {
        break;
      } else if (v == 0xFE) {
        loop = o.lines.size();
        continue;
      } else {
        skip = static_cast<std::size_t>(v + 2 - 0x60);
        continue;
      }
      o.lines.insert(o.lines.end(), skip, line);
      skip = 1;
      if (o.lines.size() > 0x4000) {
        throw Bad("an ornament that doesn't end");
      }
    }
    o.loop = std::min(loop.value_or(o.lines.size()), o.lines.size());
    return o;
  }

  std::span<const std::uint8_t> d_;
  int marker_ = 0;
  std::vector<std::pair<int, int>> lengths_;
};

// A sample's or ornament's place: past its end it comes back to its loop (a loop at the end stays off).
struct Iter {
  int object = -1;  // -1: none (silent)
  std::size_t position = 0;
};

class Player final : public TrackerPlayer {
public:
  explicit Player(const Module* m) : m_(m) { take_tempo(); }

  TrackerFrame next_frame() override {
    TrackerFrame f;
    auto& r = f.saa_registers;
    auto& written = f.saa_written;
    const auto set = [&](int reg, int v) {
      r[static_cast<std::size_t>(reg)] = static_cast<std::uint8_t>(v);
      written |= 1u << reg;
    };
    const auto add = [&](int reg, int v) {
      r[static_cast<std::size_t>(reg)] |= static_cast<std::uint8_t>(v);
      written |= 1u << reg;
    };
    const auto set_masked = [&](int reg, int v, int mask) {
      r[static_cast<std::size_t>(reg)] &= static_cast<std::uint8_t>(~mask);
      add(reg, v);
    };
    set(0x14, 0);  // the tone and noise mixers: each channel adds itself
    set(0x15, 0);
    if (quirk_ == 0) {
      if (line_ == 0) {
        transposition_ = m_->positions[position_].transposition;
      }
      if (const auto* l = current_line()) {
        for (std::size_t ch = 0; ch < 6; ++ch) {
          new_cell(ch, l->cells[ch], set);
        }
      }
    }
    for (std::size_t ch = 0; ch < 6; ++ch) {
      synthesize(ch, set, add, set_masked);
      if (const int n = noise_[ch >= 3 ? 1 : 0]; n != 0) {
        add(0x16, n << (ch >= 3 ? 4 : 0));
      }
    }
    advance();
    return f;
  }
  [[nodiscard]] int loops() const override { return loops_; }
  void sync_state(emu::StateArchive& ar) override {
    ar.section("etracker", 1, [&] {
      auto u = [&](const char* name, std::size_t& v) {
        auto x = static_cast<std::uint64_t>(v);
        ar.sync(name, x);
        v = static_cast<std::size_t>(x);
      };
      u("position", position_);
      u("line", line_);
      ar.sync("quirk", quirk_);
      ar.sync("tempo", tempo_);
      ar.sync("loops", loops_);
      ar.sync("transposition", transposition_);
      ar.sync("noise_a", noise_[0]);
      ar.sync("noise_b", noise_[1]);
      for (auto& c : channels_) {
        ar.sync("note", c.note);
        ar.sync("attenuation", c.attenuation);
        ar.sync("swap", c.swap);
        ar.sync("sample", c.sample.object);
        u("sample_pos", c.sample.position);
        ar.sync("ornament", c.ornament.object);
        u("ornament_pos", c.ornament.position);
      }
    });
  }

private:
  struct Channel {
    int note = 0;
    Iter sample, ornament;
    int attenuation = 0;
    bool swap = false;
  };

  const Line* current_line() const {
    const auto& p = m_->patterns[static_cast<std::size_t>(m_->positions[position_].pattern)];
    return line_ < p.lines.size() && p.lines[line_] ? &*p.lines[line_] : nullptr;
  }
  std::size_t pattern_size() const {
    return std::max<std::size_t>(1, m_->patterns[static_cast<std::size_t>(m_->positions[position_].pattern)].lines.size());
  }

  // ZXTune's track state: a line lasts `tempo` frames; a line's tempo applies as it starts.
  void advance() {
    if (++quirk_ < tempo_) {
      return;
    }
    quirk_ = 0;
    if (++line_ >= pattern_size()) {
      line_ = 0;
      if (++position_ >= m_->positions.size()) {
        position_ = m_->loop;
        ++loops_;
      }
    }
    take_tempo();
  }
  void take_tempo() {
    if (const auto* l = current_line(); l != nullptr && l->tempo) {
      tempo_ = *l->tempo;
    }
  }

  template <class Set> void new_cell(std::size_t ch, const Cell& cell, const Set& set) {
    static constexpr std::array<int, 13> kEnvelopes = {0x00, 0x96, 0x9E, 0x9A, 0x86, 0x8E, 0x8A,
                                                       0x97, 0x9F, 0x9B, 0x87, 0x8F, 0x8B};
    auto& c = channels_[ch];
    if (cell.rest) {
      c.sample.position = sample_size(c.sample);  // off
      c.ornament.position = 0;
    }
    if (cell.note) {
      c.note = *cell.note;
      c.sample.position = 0;
      c.ornament.position = 0;
    }
    if (cell.sample) {
      c.sample = {*cell.sample, 0};
      c.ornament.position = 0;
    }
    if (cell.ornament) {
      c.ornament = {*cell.ornament, 0};
    }
    if (cell.attenuation) {
      c.attenuation = *cell.attenuation;
    }
    if (cell.envelope) {
      set(0x18 + (ch >= 3 ? 1 : 0), kEnvelopes[static_cast<std::size_t>(*cell.envelope)]);
    }
    if (cell.swap) {
      c.swap = *cell.swap;
    }
    if (cell.noise) {
      noise_[ch >= 3 ? 1 : 0] = *cell.noise;
    }
  }

  std::size_t sample_size(const Iter& i) const {
    return i.object < 0 ? 0 : m_->samples[static_cast<std::size_t>(i.object)].lines.size();
  }

  template <class Set, class Add, class Masked>
  void synthesize(std::size_t ch, const Set& set, const Add& add, const Masked& set_masked) {
    auto& c = channels_[ch];
    SampleLine line;
    if (c.sample.object >= 0) {
      const auto& s = m_->samples[static_cast<std::size_t>(c.sample.object)];
      if (c.sample.position < s.lines.size()) {
        line = s.lines[c.sample.position];
        if (++c.sample.position == s.lines.size()) {
          c.sample.position = s.loop;
        }
      }
    }
    int half_tones = c.note;
    if (c.ornament.object >= 0) {
      const auto& o = m_->ornaments[static_cast<std::size_t>(c.ornament.object)];
      if (c.ornament.position < o.lines.size()) {
        half_tones += o.lines[c.ornament.position];
        if (++c.ornament.position == o.lines.size()) {
          c.ornament.position = o.loop;
        }
      }
    }
    // the tone: octave and offset, from the note and the sample's deviation
    static constexpr std::array<int, 12> kTones = {0x05, 0x21, 0x3C, 0x55, 0x6D, 0x84,
                                                   0x99, 0xAD, 0xC0, 0xD2, 0xE3, 0xF3};
    unsigned value = 0x7FF;
    if (half_tones != 0x5F) {
      auto h = static_cast<unsigned>(half_tones + transposition_);
      if (h >= 0x100) {
        h -= 0x60;
      }
      value = ((h / 12) << 8) + static_cast<unsigned>(kTones[h % 12]);
    }
    value += static_cast<unsigned>(line.deviation);
    const int octave = static_cast<int>((value >> 8) & 7), number = static_cast<int>(value & 0xFF);
    const auto i = static_cast<int>(ch);
    set(0x08 + i, number);
    add(0x10 + i / 2, (i & 1) != 0 ? octave << 4 : octave);
    if (line.tone) {
      add(0x14, 1 << i);
    }
    // the levels
    int left = line.left, right = line.right;
    if (c.swap) {
      std::swap(left, right);
    }
    left = std::clamp(left - c.attenuation, 0, 15);
    right = std::clamp(right - c.attenuation, 0, 15);
    set(i, 16 * right + left);
    // the noise
    if (line.noise) {
      add(0x15, 1 << i);
    }
    if (line.noise || ch == 0) {
      const int shift = ch >= 3 ? 4 : 0;
      set_masked(0x16, line.noise_freq << shift, 7 << shift);
    }
  }

  const Module* m_;
  std::array<Channel, 6> channels_;
  std::array<int, 2> noise_{};
  std::size_t position_ = 0, line_ = 0;
  int quirk_ = 0, tempo_ = 6, loops_ = 0, transposition_ = 0;
};

class ETrackerModule final : public TrackerModule {
public:
  explicit ETrackerModule(Module m) : m_(std::move(m)) {
    program = "E-Tracker v1.x";
    saa = true;
  }
  [[nodiscard]] std::unique_ptr<TrackerPlayer> player() const override {
    return std::make_unique<Player>(&m_);
  }

private:
  Module m_;
};

} // namespace

bool looks_like_etracker(std::span<const std::uint8_t> d) {
  if (d.size() < kMinSize) {
    return false;
  }
  for (std::size_t i = 1; i < kSignatureAt; i += 2) {
    if (d[i] > 0x7F) {
      return false;
    }
  }
  return std::memcmp(d.data() + kSignatureAt, kSignature, sizeof kSignature - 1) == 0;
}

std::shared_ptr<const TrackerModule> parse_etracker(std::span<const std::uint8_t> bytes, std::string* error) {
  if (!looks_like_etracker(bytes)) {
    if (error != nullptr) {
      *error = "not an E-Tracker module";
    }
    return nullptr;
  }
  try {
    return std::make_shared<ETrackerModule>(Reader(bytes).read());
  } catch (const Bad& e) {
    if (error != nullptr) {
      *error = std::string("a damaged E-Tracker module: ") + e.what();
    }
    return nullptr;
  }
}

} // namespace vitrine::devices::ay
