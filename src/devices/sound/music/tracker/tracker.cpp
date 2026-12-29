// SPDX-License-Identifier: LGPL-3.0-only AND GPL-3.0-or-later
// Copyright (c) Vitamin/CAIG (ZXTune)
// Derived from: ZXTune @ 427aaa958b src/formats/chiptune/aym/protracker2.cpp, soundtracker_compiled.cpp,
//               soundtracker.h, src/module/players/aym/protracker2.cpp, soundtracker.cpp,
//               aym_base_track.cpp, freq_tables.cpp (https://github.com/vitamin-caig/zxtune, LGPL-3.0)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later
//
// ProTracker 2 and compiled Sound Tracker modules, and the formats' common entry points. As for
// ProTracker 3 (pt3.cpp), the patterns are decoded as the module plays, with ZXTune's logic for what
// each line does. Registers keep their last values between frames: a silent channel's tone isn't
// written, nor the noise or envelope when nothing sets them.

#include "devices/sound/music/tracker/tracker.h"

#include "devices/sound/music/tracker/etracker.h"
#include "devices/sound/music/tracker/pt3.h"

#include <algorithm>
#include <map>
#include <optional>
#include <vector>

namespace vitrine::devices::ay {

namespace {

using Table = std::array<std::uint16_t, 96>;

// clang-format off
constexpr Table kSoundTrackerTable = {
  0xef8, 0xe10, 0xd60, 0xc80, 0xbd8, 0xb28, 0xa88, 0x9f0, 0x960, 0x8e0, 0x858, 0x7e0,
  0x77c, 0x708, 0x6b0, 0x640, 0x5ec, 0x594, 0x544, 0x4f8, 0x4b0, 0x470, 0x42c, 0x3f0,
  0x3be, 0x384, 0x358, 0x320, 0x2f6, 0x2ca, 0x2a2, 0x27c, 0x258, 0x238, 0x216, 0x1f8,
  0x1df, 0x1c2, 0x1ac, 0x190, 0x17b, 0x165, 0x151, 0x13e, 0x12c, 0x11c, 0x10b, 0x0fc,
  0x0ef, 0x0e1, 0x0d6, 0x0c8, 0x0bd, 0x0b2, 0x0a8, 0x09f, 0x096, 0x08e, 0x085, 0x07e,
  0x077, 0x070, 0x06b, 0x064, 0x05e, 0x059, 0x054, 0x04f, 0x04b, 0x047, 0x042, 0x03f,
  0x03b, 0x038, 0x035, 0x032, 0x02f, 0x02c, 0x02a, 0x027, 0x025, 0x023, 0x021, 0x01f,
  0x01d, 0x01c, 0x01a, 0x019, 0x017, 0x016, 0x015, 0x013, 0x012, 0x011, 0x010, 0x00f};
constexpr Table kProTracker2Table = {
  0xef8, 0xe10, 0xd60, 0xc80, 0xbd8, 0xb28, 0xa88, 0x9f0, 0x960, 0x8e0, 0x858, 0x7e0,
  0x77c, 0x708, 0x6b0, 0x640, 0x5ec, 0x594, 0x544, 0x4f8, 0x4b0, 0x470, 0x42c, 0x3fd,
  0x3be, 0x384, 0x358, 0x320, 0x2f6, 0x2ca, 0x2a2, 0x27c, 0x258, 0x238, 0x216, 0x1f8,
  0x1df, 0x1c2, 0x1ac, 0x190, 0x17b, 0x165, 0x151, 0x13e, 0x12c, 0x11c, 0x10a, 0x0fc,
  0x0ef, 0x0e1, 0x0d6, 0x0c8, 0x0bd, 0x0b2, 0x0a8, 0x09f, 0x096, 0x08e, 0x085, 0x07e,
  0x077, 0x070, 0x06b, 0x064, 0x05e, 0x059, 0x054, 0x04f, 0x04b, 0x047, 0x042, 0x03f,
  0x03b, 0x038, 0x035, 0x032, 0x02f, 0x02c, 0x02a, 0x027, 0x025, 0x023, 0x021, 0x01f,
  0x01d, 0x01c, 0x01a, 0x019, 0x017, 0x016, 0x015, 0x013, 0x012, 0x011, 0x010, 0x00f};
// clang-format on

int tone_of(const Table& t, int half_tone, int offset) {
  return (t[static_cast<std::size_t>(std::clamp(half_tone, 0, 95))] + offset) & 0xFFF;
}

std::uint16_t le16(std::span<const std::uint8_t> d, std::size_t at) {
  return at + 1 < d.size() ? static_cast<std::uint16_t>(d[at] | (d[at + 1] << 8)) : 0;
}

std::string clean(std::span<const std::uint8_t> d, std::size_t at, std::size_t n) {
  std::string s;
  for (std::size_t i = at; i < at + n && i < d.size(); ++i) {
    s.push_back(d[i] >= 32 && d[i] < 127 ? static_cast<char>(d[i]) : ' ');
  }
  while (!s.empty() && s.back() == ' ') {
    s.pop_back();
  }
  while (!s.empty() && s.front() == ' ') {
    s.erase(s.begin());
  }
  return s;
}

void sync_int(emu::StateArchive& ar, const char* name, int& v) { ar.sync(name, v); }
void sync_size(emu::StateArchive& ar, const char* name, std::size_t& v) {
  auto u = static_cast<std::uint64_t>(v);
  ar.sync(name, u);
  v = static_cast<std::size_t>(u);
}

// ---- ProTracker 3: the module and player of pt3.cpp behind the common interface ----

class Pt3Tracker final : public TrackerModule {
public:
  explicit Pt3Tracker(Pt3Module m) : m_(std::move(m)) {
    title = m_.title;
    author = m_.author;
    program = m_.program;
  }
  [[nodiscard]] std::unique_ptr<TrackerPlayer> player() const override { return std::make_unique<Pt3Player>(&m_); }

private:
  Pt3Module m_;
};

// ---- ProTracker 2 ----

struct Pt2Module {
  struct Line {
    int level = 0, noise = 0, vibrato = 0;
    bool tone_mask = true, noise_mask = true;
  };
  struct Sample {
    std::vector<Line> lines;
    std::size_t loop = 0;
  };
  struct Ornament {
    std::vector<int> lines;
    std::size_t loop = 0;
  };
  int tempo = 3;
  std::vector<int> positions;
  std::size_t loop = 0;
  std::vector<std::array<std::size_t, 3>> patterns;
  std::array<Sample, 32> samples;
  std::array<Ornament, 16> ornaments;
  std::vector<std::uint8_t> data;
};

class Pt2Player final : public TrackerPlayer {
public:
  explicit Pt2Player(const Pt2Module* m) : m_(m), tempo_(m->tempo) { start_position(); }

  TrackerFrame next_frame() override {
    TrackerFrame f;
    f.registers = registers_;
    f.registers[7] = 0;
    if (tempo_counter_ <= 0) {
      read_line(f);
      tempo_counter_ = tempo_;
    }
    --tempo_counter_;
    for (int i = 0; i < 3; ++i) {
      synthesize(channels_[static_cast<std::size_t>(i)], i, f);
    }
    registers_ = f.registers;
    return f;
  }
  [[nodiscard]] int loops() const override { return loops_; }
  void sync_state(emu::StateArchive& ar) override {
    ar.section("pt2", 1, [&] {
      sync_size(ar, "position", position_);
      sync_int(ar, "tempo", tempo_);
      sync_int(ar, "tempo_counter", tempo_counter_);
      sync_int(ar, "loops", loops_);
      ar.sync("first_line", first_line_);
      ar.sync_array("registers", std::span(registers_));
      for (auto& c : channels_) {
        sync_size(ar, "offset", c.offset);
        for (int* v : {&c.skip_period, &c.skip_counter, &c.note, &c.sample, &c.sample_pos, &c.ornament, &c.ornament_pos,
                       &c.volume, &c.noise_add, &c.sliding, &c.target, &c.glissade}) {
          ar.sync("v", *v);
        }
        ar.sync("enabled", c.enabled);
        ar.sync("envelope", c.envelope);
      }
    });
  }

private:
  struct Channel {
    std::size_t offset = 0;
    int skip_period = 0, skip_counter = 0;
    bool enabled = false, envelope = false;
    int note = 0, sample = 1, sample_pos = 0, ornament = 0, ornament_pos = 0, volume = 15;
    int noise_add = 0, sliding = 0, target = -1, glissade = 0;
  };

  void start_position() {
    const auto& offsets = m_->patterns[static_cast<std::size_t>(m_->positions[position_])];
    for (std::size_t c = 0; c < 3; ++c) {
      channels_[c].offset = offsets[c];
      channels_[c].skip_period = channels_[c].skip_counter = 0;
    }
  }

  void read_line(TrackerFrame& f) {
    const auto& d = m_->data;
    bool ended = false;
    for (std::size_t c = 0; c < 3; ++c) {
      const auto& ch = channels_[c];
      if (ch.skip_counter == 0 && (ch.offset >= d.size() || (c == 0 && d[ch.offset] == 0x00))) {
        ended = true;
      }
    }
    if (ended && first_line_) {
      return;
    }
    if (ended) {
      if (++position_ >= m_->positions.size()) {
        position_ = m_->loop;
        ++loops_;
      }
      start_position();
    }
    first_line_ = false;
    for (auto& ch : channels_) {
      read_channel(ch, f);
    }
  }

  // ZXTune protracker2.cpp: the cell (ParseChannel), then what it does (GetNewChannelState)
  void read_channel(Channel& c, TrackerFrame& f) {
    if (c.skip_counter > 0) {
      --c.skip_counter;
      return;
    }
    const auto& d = m_->data;
    auto byte = [&]() -> int { return c.offset < d.size() ? d[c.offset++] : 0; };
    std::optional<bool> enabled;
    std::optional<int> note, sample, ornament, volume, gliss_target;
    struct Cmd {
      int type, p1 = 0, p2 = 0;  // 1 env, 2 no env, 3 gliss, 4 note gliss, 5 no gliss, 6 noise add
    };
    std::vector<Cmd> cmds;
    while (c.offset < d.size()) {
      const int cmd = byte();
      if (cmd == 0) {
        continue;
      }
      if (cmd >= 0xE1) {
        sample = cmd - 0xE0;
      } else if (cmd == 0xE0) {
        enabled = false;
        break;
      } else if (cmd >= 0x80) {
        enabled = true;
        const auto gliss = std::find_if(cmds.begin(), cmds.end(), [](const Cmd& x) { return x.type == 4; });
        if (gliss != cmds.end()) {
          gliss->p2 = cmd - 0x80;
        } else {
          note = cmd - 0x80;
        }
        break;
      } else if (cmd == 0x7F) {
        cmds.push_back({2});
      } else if (cmd >= 0x71) {
        const int lo = byte(), hi = byte();
        cmds.push_back({1, cmd - 0x70, lo | (hi << 8)});
      } else if (cmd == 0x70) {
        break;
      } else if (cmd >= 0x60) {
        ornament = cmd - 0x60;
      } else if (cmd >= 0x20) {
        c.skip_period = cmd - 0x20;
      } else if (cmd >= 0x10) {
        volume = cmd - 0x10;
      } else if (cmd == 0x0F) {
        const int tempo = byte();
        if (tempo != 0) {
          tempo_ = tempo;
        }
      } else if (cmd == 0x0E) {
        cmds.push_back({3, static_cast<std::int8_t>(byte())});
      } else if (cmd == 0x0D) {
        const int step = static_cast<std::int8_t>(byte());
        byte(), byte();  // the limit, unused
        cmds.push_back({4, step, -1});
      } else if (cmd == 0x0C) {
        cmds.push_back({5});
      } else {
        cmds.push_back({6, static_cast<std::int8_t>(byte())});
      }
    }
    c.skip_counter = c.skip_period;
    (void)gliss_target;

    if (enabled) {
      c.enabled = *enabled;
      if (!c.enabled) {
        c.sliding = c.glissade = 0;
        c.target = -1;
      }
      c.sample_pos = c.ornament_pos = 0;
    }
    if (note) {
      c.note = *note;
      c.sliding = c.glissade = 0;
      c.target = -1;
    }
    if (sample) {
      c.sample = *sample;
      c.sample_pos = 0;
    }
    if (ornament) {
      c.ornament = *ornament;
      c.ornament_pos = 0;
    }
    if (volume) {
      c.volume = *volume;
    }
    for (const auto& x : cmds) {
      switch (x.type) {
      case 1:
        f.registers[13] = static_cast<std::uint8_t>(x.p1);
        f.write_envelope_shape = true;
        f.registers[11] = static_cast<std::uint8_t>(x.p2 & 0xFF);
        f.registers[12] = static_cast<std::uint8_t>(x.p2 >> 8);
        c.envelope = true;
        break;
      case 2: c.envelope = false; break;
      case 6: c.noise_add = x.p1; break;
      case 4:
        c.sliding = 0;
        c.glissade = x.p1;
        c.target = x.p2;
        break;
      case 3:
        c.glissade = x.p1;
        c.target = -1;
        break;
      case 5: c.glissade = 0; break;
      default: break;
      }
    }
  }

  void synthesize(Channel& c, int index, TrackerFrame& f) {
    auto& r = f.registers;
    if (!c.enabled) {
      r[static_cast<std::size_t>(8 + index)] = 0;
      return;
    }
    static const Pt2Module::Sample kNoSample{};
    static const Pt2Module::Ornament kNoOrnament{};
    const auto& sample = c.sample >= 0 && c.sample < 32 ? m_->samples[static_cast<std::size_t>(c.sample)] : kNoSample;
    const auto& orn = c.ornament >= 0 && c.ornament < 16 ? m_->ornaments[static_cast<std::size_t>(c.ornament)] : kNoOrnament;
    const auto line = static_cast<std::size_t>(c.sample_pos) < sample.lines.size() ? sample.lines[static_cast<std::size_t>(c.sample_pos)]
                                                                                    : Pt2Module::Line{};
    const int offset = static_cast<std::size_t>(c.ornament_pos) < orn.lines.size() ? orn.lines[static_cast<std::size_t>(c.ornament_pos)] : 0;
    const int tone = tone_of(kProTracker2Table, c.note + offset, c.sliding + line.vibrato);
    r[static_cast<std::size_t>(index * 2)] = static_cast<std::uint8_t>(tone & 0xFF);
    r[static_cast<std::size_t>(index * 2 + 1)] = static_cast<std::uint8_t>(tone >> 8);
    if (line.tone_mask) {
      r[7] = static_cast<std::uint8_t>(r[7] | (1 << index));
    }
    r[static_cast<std::size_t>(8 + index)] =
        static_cast<std::uint8_t>(std::clamp((c.volume * 17 + (c.volume > 7 ? 1 : 0)) * line.level / 256, 0, 15));
    if (c.envelope) {
      r[static_cast<std::size_t>(8 + index)] |= 0x10;
    }
    if (!line.noise_mask) {
      r[6] = static_cast<std::uint8_t>((line.noise + c.noise_add) & 31);
    } else {
      r[7] = static_cast<std::uint8_t>(r[7] | (8 << index));
    }
    if (c.target >= 0) {
      const int range = (kProTracker2Table[static_cast<std::size_t>(std::clamp(c.target, 0, 95))] -
                         kProTracker2Table[static_cast<std::size_t>(std::clamp(c.note, 0, 95))]) -
                        (c.sliding + c.glissade);
      if ((c.glissade > 0 && range <= 0) || (c.glissade < 0 && range >= 0)) {
        c.note = c.target;
        c.target = -1;
        c.sliding = c.glissade = 0;
      }
    }
    c.sliding += c.glissade;
    if (static_cast<std::size_t>(++c.sample_pos) >= sample.lines.size()) {
      c.sample_pos = static_cast<int>(sample.loop);
    }
    if (static_cast<std::size_t>(++c.ornament_pos) >= orn.lines.size()) {
      c.ornament_pos = static_cast<int>(orn.loop);
    }
  }

  const Pt2Module* m_;
  std::array<Channel, 3> channels_{};
  std::size_t position_ = 0;
  int tempo_ = 3, tempo_counter_ = 0, loops_ = 0;
  bool first_line_ = true;
  std::array<std::uint8_t, 14> registers_{};
};

class Pt2Tracker final : public TrackerModule {
public:
  explicit Pt2Tracker(Pt2Module m) : m_(std::move(m)) {}
  [[nodiscard]] std::unique_ptr<TrackerPlayer> player() const override { return std::make_unique<Pt2Player>(&m_); }

private:
  Pt2Module m_;
};

std::shared_ptr<const TrackerModule> parse_pt2(std::span<const std::uint8_t> d, std::string* error) {
  auto fail = [&](const char* why) -> std::shared_ptr<const TrackerModule> {
    if (error != nullptr) {
      *error = why;
    }
    return nullptr;
  };
  if (d.size() < 132 || d[0] < 2) {
    return fail("not a ProTracker 2 module");
  }
  Pt2Module m;
  m.data.assign(d.begin(), d.end());
  m.tempo = d[0];
  for (std::size_t i = 131; i < d.size() && d[i] != 0xFF && m.positions.size() < 255; ++i) {
    m.positions.push_back(d[i]);
  }
  if (m.positions.empty()) {
    return fail("a ProTracker 2 module with no positions");
  }
  m.loop = std::min<std::size_t>(d[2], m.positions.size() - 1);
  const std::size_t patterns_at = le16(d, 99);
  const int max_pattern = *std::max_element(m.positions.begin(), m.positions.end());
  for (int p = 0; p <= max_pattern; ++p) {
    const auto at = patterns_at + static_cast<std::size_t>(p) * 6;
    if (at + 6 > d.size()) {
      return fail("a ProTracker 2 module whose patterns are cut short");
    }
    m.patterns.push_back({le16(d, at), le16(d, at + 2), le16(d, at + 4)});
  }
  for (std::size_t s = 0; s < 32; ++s) {
    const std::size_t at = le16(d, 3 + s * 2);
    if (at == 0 || at + 2 > d.size()) {
      continue;
    }
    auto& sample = m.samples[s];
    const std::size_t size = d[at];
    const std::size_t base = at + 2;
    for (std::size_t i = 0; i < size; ++i) {
      // the lines are read through an 8-bit offset, as the replay routine does
      const auto o = static_cast<std::uint8_t>(i * 3);
      auto byte = [&](std::uint8_t k) -> int { return base + k < d.size() ? d[base + k] : 0; };
      const int b0 = byte(o), b1 = byte(static_cast<std::uint8_t>(o + 1)), b2 = byte(static_cast<std::uint8_t>(o + 2));
      Pt2Module::Line l;
      l.noise_mask = (b0 & 1) != 0;
      l.tone_mask = (b0 & 2) != 0;
      l.noise = b0 >> 3;
      l.level = b1 >> 4;
      const int vib = ((b1 & 0x0F) << 8) | b2;
      l.vibrato = (b0 & 4) != 0 ? vib : -vib;
      sample.lines.push_back(l);
    }
    sample.loop = std::min<std::size_t>(d[at + 1], sample.lines.size());
  }
  for (std::size_t o = 0; o < 16; ++o) {
    const std::size_t at = le16(d, 67 + o * 2);
    if (at == 0 || at + 2 > d.size()) {
      continue;
    }
    auto& orn = m.ornaments[o];
    const std::size_t size = d[at];
    for (std::size_t i = 0; i < size; ++i) {
      const auto k = at + 2 + static_cast<std::uint8_t>(i);
      orn.lines.push_back(k < d.size() ? static_cast<std::int8_t>(d[k]) : 0);
    }
    orn.loop = std::min<std::size_t>(d[at + 1], orn.lines.size());
  }
  auto t = std::make_shared<Pt2Tracker>(std::move(m));
  t->title = clean(d, 101, 30);
  t->program = "ProTracker 2";
  return t;
}

// ---- Sound Tracker (compiled) ----

struct StcModule {
  struct Line {
    int level = 0, noise = 0, effect = 0;
    bool noise_mask = true, tone_mask = true;  // ZXTune's EnvelopeMask: it turns the tone off
  };
  struct Sample {
    std::array<Line, 32> lines{};
    int loop = 0, loop_limit = 0;
  };
  struct Position {
    int pattern = 0, transposition = 0;
  };
  int tempo = 3;
  std::vector<Position> positions;
  std::map<int, std::array<std::size_t, 3>> patterns;
  std::map<int, Sample> samples;
  std::map<int, std::array<int, 32>> ornaments;
  std::vector<std::uint8_t> data;
};

class StcPlayer final : public TrackerPlayer {
public:
  explicit StcPlayer(const StcModule* m) : m_(m), tempo_(m->tempo) { start_position(); }

  TrackerFrame next_frame() override {
    TrackerFrame f;
    f.registers = registers_;
    f.registers[7] = 0;
    if (tempo_counter_ <= 0) {
      read_line();
      tempo_counter_ = tempo_;
    }
    --tempo_counter_;
    const int transposition = m_->positions[position_].transposition;
    for (int i = 0; i < 3; ++i) {
      synthesize(channels_[static_cast<std::size_t>(i)], i, transposition, f);
    }
    if (env_type_ != 0) {
      f.registers[13] = static_cast<std::uint8_t>(env_type_);
      f.write_envelope_shape = true;
      f.registers[11] = static_cast<std::uint8_t>(env_tone_ & 0xFF);
      f.registers[12] = static_cast<std::uint8_t>((env_tone_ >> 8) & 0xFF);
    }
    for (auto& c : channels_) {
      next(c.countdown, c.position, sample_of(c));
      if (c.countdown >= 0) {
        if (c.env == 2) {
          env_type_ = 0;
        } else if (c.env == 1) {
          c.env = 2;
          env_type_ = 0;
        }
      }
    }
    registers_ = f.registers;
    return f;
  }
  [[nodiscard]] int loops() const override { return loops_; }
  void sync_state(emu::StateArchive& ar) override {
    ar.section("stc", 1, [&] {
      sync_size(ar, "position", position_);
      sync_int(ar, "tempo", tempo_);
      sync_int(ar, "tempo_counter", tempo_counter_);
      sync_int(ar, "loops", loops_);
      sync_int(ar, "env_type", env_type_);
      sync_int(ar, "env_tone", env_tone_);
      ar.sync("first_line", first_line_);
      ar.sync_array("registers", std::span(registers_));
      for (auto& c : channels_) {
        sync_size(ar, "offset", c.offset);
        for (int* v : {&c.skip_period, &c.skip_counter, &c.note, &c.sample, &c.ornament, &c.countdown, &c.position, &c.env}) {
          ar.sync("v", *v);
        }
      }
    });
  }

private:
  struct Channel {
    std::size_t offset = 0;
    int skip_period = 0, skip_counter = 0;
    int note = 0, sample = -1, ornament = -1;  // -1: none chosen yet (silent)
    int countdown = -1, position = 0;          // the sample's place: -1 is stopped
    int env = 0;                               // 1: just set, 2: running
  };

  [[nodiscard]] const StcModule::Sample& sample_of(const Channel& c) const {
    static const StcModule::Sample kNone{};
    const auto it = m_->samples.find(c.sample);
    return it != m_->samples.end() ? it->second : kNone;
  }
  // ZXTune soundtracker.cpp, StateCursor::Next
  static void next(int& countdown, int& position, const StcModule::Sample& s) {
    if (countdown < 0) {
      return;
    }
    --countdown;
    position = (position + 1) & 0x1F;
    if (countdown == 0) {
      if (s.loop != 0) {
        position = s.loop & 0x1F;
        countdown = s.loop_limit - s.loop + 1;
      } else {
        countdown = -1;
      }
    }
  }

  void start_position() {
    const auto it = m_->patterns.find(m_->positions[position_].pattern);
    for (std::size_t c = 0; c < 3; ++c) {
      channels_[c].offset = it != m_->patterns.end() ? it->second[c] : m_->data.size();
      channels_[c].skip_period = channels_[c].skip_counter = 0;
    }
  }

  void read_line() {
    const auto& d = m_->data;
    bool ended = false;
    for (std::size_t c = 0; c < 3; ++c) {
      const auto& ch = channels_[c];
      if (ch.skip_counter == 0 && (ch.offset >= d.size() || (c == 0 && d[ch.offset] == 0xFF))) {
        ended = true;
      }
    }
    if (ended && first_line_) {
      return;
    }
    if (ended) {
      if (++position_ >= m_->positions.size()) {
        position_ = 0;
        ++loops_;
      }
      start_position();
    }
    first_line_ = false;
    for (auto& ch : channels_) {
      read_channel(ch);
    }
  }

  // ZXTune soundtracker_compiled.cpp ParseChannel, and ChannelState::SetNewState
  void read_channel(Channel& c) {
    if (c.skip_counter > 0) {
      --c.skip_counter;
      return;
    }
    const auto& d = m_->data;
    auto byte = [&]() -> int { return c.offset < d.size() ? d[c.offset++] : 0; };
    while (c.offset < d.size()) {
      const int cmd = byte();
      if (cmd <= 0x5F) {
        c.countdown = 32;
        c.note = cmd;
        c.position = 0;
        break;
      }
      if (cmd <= 0x6F) {
        c.sample = cmd - 0x60;
      } else if (cmd <= 0x7F) {
        c.env = 0;
        c.ornament = cmd - 0x70;
      } else if (cmd == 0x80) {
        c.countdown = -1;
        break;
      } else if (cmd == 0x81) {
        break;
      } else if (cmd == 0x82) {
        c.ornament = 0;
        c.env = 0;
      } else if (cmd <= 0x8E) {
        c.ornament = 0;
        env_type_ = cmd - 0x80;
        env_tone_ = byte();
        c.env = 1;
      } else {
        c.skip_period = (cmd + 0x100 - 0xA1) & 0xFF;
      }
    }
    c.skip_counter = c.skip_period;
  }

  void synthesize(const Channel& c, int index, int transposition, TrackerFrame& f) const {
    auto& r = f.registers;
    int countdown = c.countdown, position = c.position;
    const auto& s = sample_of(c);
    next(countdown, position, s);
    if (countdown < 0) {
      r[static_cast<std::size_t>(8 + index)] = 0;
      return;
    }
    const auto at = static_cast<std::size_t>((position - 1) & 0x1F);
    const auto& line = s.lines[at];
    r[static_cast<std::size_t>(8 + index)] = static_cast<std::uint8_t>(std::clamp(line.level, 0, 15));
    const auto orn = m_->ornaments.find(c.ornament);
    const int offset = orn != m_->ornaments.end() ? orn->second[at] : 0;
    const int tone = tone_of(kSoundTrackerTable, c.note + offset + transposition, line.effect);
    r[static_cast<std::size_t>(index * 2)] = static_cast<std::uint8_t>(tone & 0xFF);
    r[static_cast<std::size_t>(index * 2 + 1)] = static_cast<std::uint8_t>(tone >> 8);
    if (line.tone_mask) {
      r[7] = static_cast<std::uint8_t>(r[7] | (1 << index));
    }
    if (!line.noise_mask) {
      r[6] = static_cast<std::uint8_t>(line.noise & 31);
    } else {
      r[7] = static_cast<std::uint8_t>(r[7] | (8 << index));
    }
    if (c.env != 0) {
      r[static_cast<std::size_t>(8 + index)] |= 0x10;
    }
  }

  const StcModule* m_;
  std::array<Channel, 3> channels_{};
  std::size_t position_ = 0;
  int tempo_ = 3, tempo_counter_ = 0, loops_ = 0;
  int env_type_ = 0, env_tone_ = 0;
  bool first_line_ = true;
  std::array<std::uint8_t, 14> registers_{};
};

class StcTracker final : public TrackerModule {
public:
  explicit StcTracker(StcModule m) : m_(std::move(m)) {}
  [[nodiscard]] std::unique_ptr<TrackerPlayer> player() const override { return std::make_unique<StcPlayer>(&m_); }

private:
  StcModule m_;
};

std::shared_ptr<const TrackerModule> parse_stc(std::span<const std::uint8_t> d, std::string* error) {
  auto fail = [&](const char* why) -> std::shared_ptr<const TrackerModule> {
    if (error != nullptr) {
      *error = why;
    }
    return nullptr;
  };
  if (d.size() < 128 || d[0] == 0) {
    return fail("not a Sound Tracker module");
  }
  StcModule m;
  m.data.assign(d.begin(), d.end());
  m.tempo = d[0];
  const std::size_t positions_at = le16(d, 1), ornaments_at = le16(d, 3), patterns_at = le16(d, 5);
  if (positions_at >= d.size()) {
    return fail("a Sound Tracker module with no positions");
  }
  const std::size_t count = static_cast<std::size_t>(d[positions_at]) + 1;
  for (std::size_t i = 0; i < count; ++i) {
    const auto at = positions_at + 1 + i * 2;
    if (at + 1 >= d.size() || d[at] < 1 || d[at] > 32) {
      return fail("a Sound Tracker module with a bad position list");
    }
    m.positions.push_back({d[at] - 1, static_cast<std::int8_t>(d[at + 1])});
  }
  for (std::size_t i = 0; i < 32; ++i) {
    const auto at = patterns_at + i * 7;
    if (at + 7 > d.size() || d[at] < 1 || d[at] > 32) {
      break;
    }
    m.patterns.emplace(d[at] - 1, std::array<std::size_t, 3>{le16(d, at + 1), le16(d, at + 3), le16(d, at + 5)});
  }
  for (std::size_t i = 0; i < 16; ++i) {
    const auto at = 27 + i * 99;
    if (at + 99 > d.size()) {
      break;
    }
    StcModule::Sample s;
    for (std::size_t l = 0; l < 32; ++l) {
      const int b0 = d[at + 1 + l * 3], b1 = d[at + 2 + l * 3], b2 = d[at + 3 + l * 3];
      auto& line = s.lines[l];
      line.level = b0 & 15;
      const int value = (b0 & 240) * 16 + b2;
      line.effect = (b1 & 32) != 0 ? value : -value;
      line.noise = b1 & 31;
      line.noise_mask = (b1 & 128) != 0;
      line.tone_mask = (b1 & 64) != 0;
    }
    s.loop = std::min(d[at + 97], std::uint8_t{32});
    s.loop_limit = std::min(d[at + 97] + d[at + 98], 32);
    m.samples.emplace(d[at], s);
  }
  for (std::size_t i = 0; i < 16; ++i) {
    const auto at = ornaments_at + i * 33;
    if (at + 33 > d.size()) {
      break;
    }
    std::array<int, 32> o{};
    for (std::size_t l = 0; l < 32; ++l) {
      o[l] = static_cast<std::int8_t>(d[at + 1 + l]);
    }
    m.ornaments.emplace(d[at], o);
  }
  if (m.patterns.empty() || m.samples.empty()) {
    return fail("not a Sound Tracker module");
  }
  auto t = std::make_shared<StcTracker>(std::move(m));
  const auto id = clean(d, 7, 18);
  // a compiler's own mark ("SONG BY ST COMPILE") isn't a title
  if (id.starts_with("SONG BY") || id.starts_with("SOUND TRACKER") || id.starts_with("S.T.") ||
      id.starts_with("S.W.COMPILE") || id.starts_with("STU SONG")) {
    t->program = id;
  } else {
    t->title = id;
    t->program = "Sound Tracker";
  }
  return t;
}

} // namespace

bool is_tracker_extension(std::string_view e) {
  return e == ".pt3" || e == ".pt2" || e == ".stc" || e == ".etc" || e == ".m" || e == ".sng" || e == ".cop";
}

namespace {

// TurboSound: two modules played together, one to each AY.
class TurboSoundPlayer final : public TrackerPlayer {
public:
  TurboSoundPlayer(std::unique_ptr<TrackerPlayer> a, std::unique_ptr<TrackerPlayer> b) : a_(std::move(a)), b_(std::move(b)) {}
  TrackerFrame next_frame() override {
    auto f = a_->next_frame();
    const auto g = b_->next_frame();
    f.second = true;
    f.registers2 = g.registers;
    f.write_envelope_shape2 = g.write_envelope_shape;
    return f;
  }
  [[nodiscard]] int loops() const override { return a_->loops(); }  // (the first module's loop leads)
  void sync_state(emu::StateArchive& ar) override {
    ar.section("ts_first", 1, [&] { a_->sync_state(ar); });
    ar.section("ts_second", 1, [&] { b_->sync_state(ar); });
  }

private:
  std::unique_ptr<TrackerPlayer> a_, b_;
};

class TurboSoundModule final : public TrackerModule {
public:
  TurboSoundModule(std::shared_ptr<const TrackerModule> a, std::shared_ptr<const TrackerModule> b)
      : a_(std::move(a)), b_(std::move(b)) {
    title = a_->title;
    author = a_->author;
    program = a_->program + " (TurboSound)";
    turbosound = true;
  }
  [[nodiscard]] std::unique_ptr<TrackerPlayer> player() const override {
    return std::make_unique<TurboSoundPlayer>(a_->player(), b_->player());
  }

private:
  std::shared_ptr<const TrackerModule> a_, b_;
};

} // namespace

std::shared_ptr<const TrackerModule> parse_tracker_module(std::span<const std::uint8_t> bytes, std::string_view e,
                                                          std::string* error) {
  // TurboSound: two modules, then their footer
  if (bytes.size() > 16 && std::string_view(reinterpret_cast<const char*>(bytes.data() + bytes.size() - 4), 4) == "02TS") {
    const auto foot = bytes.subspan(bytes.size() - 16);
    const std::size_t first = le16(foot, 4), second = le16(foot, 10);
    if (first + second != bytes.size() - 16 || first == 0 || second == 0) {
      if (error != nullptr) {
        *error = "a TurboSound footer whose sizes don't add up";
      }
      return nullptr;
    }
    auto a = parse_tracker_module(bytes.first(first), e, error);
    auto b = parse_tracker_module(bytes.subspan(first, second), e, error);
    if (!a || !b || a->saa || b->saa) {
      return nullptr;
    }
    return std::make_shared<TurboSoundModule>(std::move(a), std::move(b));
  }
  if (looks_like_etracker(bytes) || e == ".etc" || e == ".m" || e == ".sng" || e == ".cop") {
    return parse_etracker(bytes, error);
  }
  if (e == ".pt2") {
    return parse_pt2(bytes, error);
  }
  if (e == ".stc") {
    return parse_stc(bytes, error);
  }
  auto m = parse_pt3(bytes, error);
  return m ? std::make_shared<Pt3Tracker>(std::move(*m)) : nullptr;
}

std::uint32_t tracker_length(const TrackerModule& module, std::uint32_t limit) {
  auto player = module.player();
  for (std::uint32_t frame = 0; frame < limit; ++frame) {
    (void)player->next_frame();
    if (player->loops() > 0) {
      return frame;
    }
  }
  return 0;
}

} // namespace vitrine::devices::ay
