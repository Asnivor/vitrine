// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/aymusic/aymusic.h"

#include "common/hash.h"
#include "cores/aymusic/ay_file.h"
#include "cores/aymusic/pixel_font.h"
#include "cores/aymusic/tracker.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <memory>
#include <cmath>
#include <cstdio>
#include <string>
#include <stdexcept>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

// The two machines an .ay file is written for. The player calls INTERRUPT at 50 Hz either way.
struct Timing {
  int cpu_hz;
  int ay_hz;
  int frame_length;  // T-states between interrupts
};
constexpr Timing kSpectrum{3'500'000, 1'773'400, 69'888};
constexpr Timing kCpc{4'000'000, 1'000'000, 80'000};
constexpr int kInterruptLength = 32;  // T-states the INT line is held, as on the 48K

constexpr int kWidth = 320, kHeight = 200;

constexpr std::uint32_t rgb(std::uint32_t r, std::uint32_t g, std::uint32_t b) {
  return 0xFF000000u | (r << 16) | (g << 8) | b;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("system", "Machine",
               "The machine the music was written for. Automatic goes by the first sound port the song "
               "writes, as aylet does: a Spectrum's &FFFD/&BFFD/&FE or a CPC's &F4/&F6.",
               "Auto", {{"Auto", "Automatic"}, {"Spectrum", "ZX Spectrum (3.5 MHz, AY at 1.7734 MHz)"},
                        {"CPC", "Amstrad CPC (4 MHz, AY at 1 MHz)"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("ay_volume", "AY volume", "The sound chip's volume.", 75, 0, 100);
    s.add_int("beeper_volume", "Beeper volume", "The Spectrum beeper's volume, for songs that use it.", 50, 0, 100);
    s.add_enum("stereo", "Stereo", "Where the AY's three channels sit.", "ABC",
               {{"Mono", "Mono"}, {"ABC", "ABC (A left, B centre, C right)"}, {"ACB", "ACB (A left, C centre, B right)"}});
    // each channel's level in what is heard (and exported), and a mute: the chip's music is unchanged
    for (const char* ch : {"a", "b", "c"}) {
      const std::string up(1, static_cast<char>(ch[0] - 'a' + 'A'));
      s.add_int(std::string("gain_") + ch, "Channel " + up + " level",
                "Channel " + up + "'s level in the mix, in percent (100: as the chip).", 100, 0, 200);
      s.add_bool(std::string("mute_") + ch, "Mute channel " + up, "Silence channel " + up + ".", false);
    }
    s.add_bool("mute_beeper", "Mute the beeper", "Silence the beeper.", false);
    return s;
  }();
  return schema;
}

class AyMusic;

std::string extension_of(const std::string& name) {
  const auto dot = name.rfind('.');
  std::string e = dot == std::string::npos ? std::string() : name.substr(dot);
  std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return e;
}

// The bus, called by the Z80 directly.
struct Link {
  AyMusic* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t) { return 0xFF; }  // nothing answers an IN
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class AyMusic final : public Core, private MemoryDomains, private MediaBay {
public:
  explicit AyMusic(const CoreCreateParams& params) : cpu_(Link{this}), controller_def_("AY Music Controller") {
    const auto& system = params.sync_settings.get_string("system");
    forced_ = system == "Spectrum" ? Bus::Spectrum : system == "CPC" ? Bus::Cpc : Bus::Unknown;
    btn_next_ = controller_def_.add_button("Next Track", "Player");
    btn_previous_ = controller_def_.add_button("Previous Track", "Player");
    ram_.assign(0x10000, 0);
    framebuffer_.assign(static_cast<std::size_t>(kWidth) * kHeight, 0);
    put_settings(params.settings);
    configure(forced_ == Bus::Cpc ? kCpc : kSpectrum);
    bus_ = forced_;
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool next = input.pressed(btn_next_), previous = input.pressed(btn_previous_);
    if (file() != nullptr && song_count() > 1) {
      if (next && !next_held_) {
        start_song((song_ + 1) % song_count());
      } else if (previous && !previous_held_) {
        start_song((song_ + song_count() - 1) % song_count());
      }
    }
    next_held_ = next;
    previous_held_ = previous;

    if (player_ != nullptr) {
      // a tracker module: its player gives this frame's registers, written as the frame starts
      const auto f = player_->next_frame();
      for (int r = 0; r < 13; ++r) {
        ay_.select_register(r);
        ay_.write(f.registers[static_cast<std::size_t>(r)]);
      }
      if (f.write_envelope_shape) {
        ay_.select_register(13);
        ay_.write(f.registers[13]);
      }
    } else if (file() != nullptr) {
      while (cpu_.TotalExecutedCycles < timing_.frame_length) {
        cpu_.FlagI = cpu_.TotalExecutedCycles < kInterruptLength;
        cpu_.ExecuteOne();
      }
      cpu_.FlagI = false;
      cpu_.TotalExecutedCycles -= timing_.frame_length;  // the next frame starts at 0
    }
    ay_.end_frame(synth_);
    audio_ = synth_.end_frame(static_cast<std::uint32_t>(timing_.frame_length));
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    ++song_frames_;
    // A CPC song seen on the Spectrum's timing starts again on the CPC's, from its beginning.
    if (bus_ == Bus::Cpc && timing_.cpu_hz != kCpc.cpu_hz) {
      configure(kCpc);
      start_song(song_);
    }
    for (std::size_t r = 0; r < ay_registers_.size(); ++r) {
      ay_registers_[r] = static_cast<std::uint8_t>(ay_.registers()[r]);
    }
    beeper_view_[0] = static_cast<std::uint8_t>(beeper_toggles_ & 0xFF);
    beeper_view_[1] = static_cast<std::uint8_t>(std::min(beeper_toggles_, 0xFFFFu) >> 8);
    beeper_toggles_ = 0;
    if (flags.render_video) {
      render();
    }
    counters_.is_lag = false;  // the player is input-driven every frame
    return {false, static_cast<std::uint64_t>(timing_.frame_length)};
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kWidth, kHeight, kWidth, kWidth, kHeight * 6 / 5};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return Rational{50, 1}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void sync_state(StateArchive& ar) override {
    ar.section("aymusic", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("media", 1, [&] { files_.sync_state(ar, "aymusic/file"); });
      ar.section("player", 1, [&] {
        auto bus = static_cast<std::int32_t>(bus_);
        ar.sync("bus", bus);
        std::int32_t song = song_;
        ar.sync("song", song);
        ar.sync("song_frames", song_frames_);
        ar.sync("next_held", next_held_);
        ar.sync("previous_held", previous_held_);
        ar.sync("cpc_f4", cpc_f4_);
        if (ar.is_reading()) {
          bus_ = static_cast<Bus>(bus);
          song_ = song;
          configure(bus_ == Bus::Cpc ? kCpc : kSpectrum);
        }
        ar.sync_array("ram", std::span(ram_));
      });
      cpu_.sync_state(ar);
      ar.section("module", 2, [&] {
        bool playing = player_ != nullptr;
        ar.sync("playing", playing);
        if (ar.is_reading()) {
          player_ = playing && tracker() != nullptr ? tracker()->player() : nullptr;
        }
        if (player_ != nullptr) {
          player_->sync_state(ar);
        }
      });
      ay_.sync_state(ar);
      beeper_.sync_state(ar);
      synth_.sync_state(ar);
    });
  }

  void put_settings(const SettingsValues& settings) override {
    ay_.set_volume(static_cast<int>(settings.get_int("ay_volume")));
    beeper_.set_volume(settings.get_bool("mute_beeper") ? 0 : static_cast<int>(settings.get_int("beeper_volume")));
    int ch = 0;
    for (const char* c : {"a", "b", "c"}) {
      const bool mute = settings.get_bool(std::string("mute_") + c);
      ay_.set_channel_gain(ch++, mute ? 0 : static_cast<int>(settings.get_int(std::string("gain_") + c)));
    }
    const auto& stereo = settings.get_string("stereo");
    ay_.set_pan(stereo == "Mono" ? devices::Ay3891x::Pan::Mono
                : stereo == "ACB" ? devices::Ay3891x::Pan::ACB
                                  : devices::Ay3891x::Pan::ABC);
  }

  // ---- the bus ----

  std::uint8_t read(std::uint16_t a) const { return ram_[a]; }
  void write(std::uint16_t a, std::uint8_t v) { ram_[a] = v; }

  void out(std::uint16_t port, std::uint8_t v) {
    const int hi = port >> 8, lo = port & 0xFF;
    const int t = static_cast<int>(cpu_.TotalExecutedCycles);
    // The Spectrum: exact ports, as aylet (a real Spectrum decodes fewer bits, but loose
    // conversions write odd ports); with a low byte of &FD, the top two bits decide.
    if (bus_ != Bus::Cpc) {
      if (lo == 0xFD && (hi == 0xFF || (hi & 0xC0) == 0xC0)) {
        bus_ = Bus::Spectrum;
        ay_.select_register(v & 0x0F);
        return;
      }
      if (lo == 0xFD && (hi == 0xBF || (hi & 0xC0) == 0x80)) {
        bus_ = Bus::Spectrum;
        ay_.update(synth_, t);
        ay_.write(v);
        return;
      }
      if (lo == 0xFE) {
        bus_ = Bus::Spectrum;
        if (((v & 0x10) != 0) != beeper_.level()) {
          ++beeper_toggles_;
        }
        beeper_.set_level(synth_, static_cast<std::uint32_t>(t), (v & 0x10) != 0);
        return;
      }
    }
    // The CPC: the PPI's port A (&F4) holds the data, port C (&F6) bits 7-6 strobe it in.
    if (bus_ != Bus::Spectrum) {
      if (hi == 0xF4) {
        cpc_f4_ = v;
        bus_ = Bus::Cpc;
      } else if (hi == 0xF6) {
        if ((v & 0xC0) == 0xC0) {
          ay_.select_register(cpc_f4_ & 0x0F);
        } else if ((v & 0xC0) == 0x80) {
          ay_.update(synth_, t);
          ay_.write(cpc_f4_);
        }
      }
    }
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    default: return nullptr;
    }
  }

private:
  enum class Bus : std::int32_t { Unknown, Spectrum, Cpc };

  // An .ay file, or a tracker module with what the player shows of it (its title, as one song).
  struct Music {
    ay::File info;
    std::shared_ptr<const ay::TrackerModule> module;
  };
  [[nodiscard]] const ay::File* file() const {
    const auto c = files_.current();
    return c ? &files_.entries()[*c].value.info : nullptr;
  }
  [[nodiscard]] const ay::TrackerModule* tracker() const {
    const auto c = files_.current();
    return c ? files_.entries()[*c].value.module.get() : nullptr;
  }
  [[nodiscard]] int song_count() const { return file() != nullptr ? static_cast<int>(file()->songs.size()) : 0; }

  void configure(const Timing& t) {
    timing_ = t;
    synth_.set_rates(t.cpu_hz, kAudioSampleRate);
    ay_.init(t.ay_hz, t.cpu_hz, t.frame_length);
  }

  // The ZXAYEMUL start: memory as the format prepares it, every register pair from the song's
  // hi:lo (IX and IY as HL), I = 3, SP from the song, and PC at the stub.
  void start_song(int index) {
    const auto* f = file();
    if (f == nullptr) {
      return;
    }
    song_ = std::clamp(index, 0, song_count() - 1);
    song_frames_ = 0;
    player_.reset();
    if (const auto* module = tracker()) {
      player_ = module->player();
      ay_.reset();
      beeper_.set_level(synth_, 0, false);
      bus_ = Bus::Spectrum;
      return;
    }
    const auto& s = f->songs[static_cast<std::size_t>(song_)];
    ay::prepare_memory(s, ram_);
    cpu_.ResetLine();  // out of the last song's HALT, its instruction abandoned
    for (const auto r : {Cpu::A, Cpu::B, Cpu::D, Cpu::H, Cpu::A_s, Cpu::B_s, Cpu::D_s, Cpu::H_s}) {
      cpu_.Regs[r] = s.hi_reg;
    }
    for (const auto r : {Cpu::F, Cpu::C, Cpu::E, Cpu::L, Cpu::F_s, Cpu::C_s, Cpu::E_s, Cpu::L_s}) {
      cpu_.Regs[r] = s.lo_reg;
    }
    cpu_.Regs[Cpu::Ixh] = cpu_.Regs[Cpu::Iyh] = s.hi_reg;
    cpu_.Regs[Cpu::Ixl] = cpu_.Regs[Cpu::Iyl] = s.lo_reg;
    cpu_.Regs[Cpu::I] = 3;
    cpu_.set_reg16(Cpu::SPl, Cpu::SPh, s.stack);
    cpu_.RegPC = 0;
    cpu_.TotalExecutedCycles = 0;
    ay_.reset();
    beeper_.set_level(synth_, 0, false);
    cpc_f4_ = 0;
    if (forced_ == Bus::Unknown && timing_.cpu_hz == kSpectrum.cpu_hz) {
      bus_ = Bus::Unknown;  // found again from the song's first port
    }
  }

  // The player's screen, labelled: which track and how far in; per AY channel its volume (or the
  // envelope's, in its own colour), the note it plays and whether tone, noise and the envelope are
  // on; the beeper; and the song's progress when the file gives its length.
  void render() {
    using ay::PixelFont;
    std::fill(framebuffer_.begin(), framebuffer_.end(), rgb(14, 17, 24));
    const auto& r = ay_.registers();
    auto box = [&](int x0, int y0, int w, int h, std::uint32_t c) {
      for (int y = std::max(0, y0); y < std::min(kHeight, y0 + h); ++y) {
        for (int x = std::max(0, x0); x < std::min(kWidth, x0 + w); ++x) {
          framebuffer_[static_cast<std::size_t>(y) * kWidth + x] = c;
        }
      }
    };
    auto text = [&](int x, int y, std::string_view s, std::uint32_t c, int scale = 1) {
      PixelFont::draw(framebuffer_, kWidth, kHeight, x, y, s, c, scale);
    };
    const auto dim = rgb(70, 78, 96), label = rgb(140, 150, 170), bright = rgb(235, 240, 250);
    auto clock = [](std::uint64_t frames) {
      char t[32];
      std::snprintf(t, sizeof t, "%llu:%02llu", static_cast<unsigned long long>(frames / 50 / 60),
                    static_cast<unsigned long long>(frames / 50 % 60));
      return std::string(t);
    };

    const auto* f = file();
    if (f == nullptr) {
      text(20, 90, "NO MUSIC IN", label, 2);
      text(20, 110, "OPEN AN .AY FILE, OR A GAME", dim);
      text(20, 120, "TAPE OR DISK TO FIND ITS MUSIC", dim);
      return;
    }
    const auto& song = f->songs[static_cast<std::size_t>(song_)];
    text(12, 8, "TRACK " + std::to_string(song_ + 1) + " OF " + std::to_string(song_count()), bright);
    const auto time = clock(song_frames_) + (song.length_frames > 0 ? " / " + clock(song.length_frames) : "");
    text(kWidth - 12 - PixelFont::text_width(time), 8, time, bright);
    if (bus_ == Bus::Cpc) {
      text(150, 8, "CPC", dim);
    }

    const std::array<std::uint32_t, 3> colour = {rgb(90, 160, 255), rgb(120, 220, 140), rgb(255, 150, 90)};
    static constexpr std::array<const char*, 12> kNotes = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (int ch = 0; ch < 3; ++ch) {
      const int x = 12 + ch * 92;
      const bool tone = (r[7] & (1 << ch)) == 0;
      const bool noise = (r[7] & (8 << ch)) == 0;
      const bool envelope = (r[8 + ch] & 0x10) != 0;
      const int level = envelope ? 15 : (r[8 + ch] & 0x0F);
      const bool sounding = level > 0 && (tone || noise);
      text(x, 24, std::string(1, static_cast<char>('A' + ch)), sounding ? colour[static_cast<std::size_t>(ch)] : dim, 2);
      // the note: the AY's tone at clock / (16 x period)
      const int period = std::max(1, ((r[ch * 2 + 1] & 0x0F) << 8) | r[ch * 2]);
      if (tone && level > 0) {
        const double hz = static_cast<double>(timing_.ay_hz) / (16.0 * period);
        const int midi = static_cast<int>(std::lround(69 + 12 * std::log2(hz / 440.0)));
        if (midi >= 0 && midi < 128) {
          const auto name = std::string(kNotes[static_cast<std::size_t>(midi % 12)]) + std::to_string(midi / 12 - 1);
          text(x + 84 - PixelFont::text_width(name, 2), 24, name, bright, 2);
        }
      }
      // the volume, 0-15, as a bar (the envelope's own colour when it drives it)
      text(x, 44, envelope ? "VOLUME: ENVELOPE" : "VOLUME " + std::to_string(level), label);
      box(x, 54, 84, 94, rgb(28, 33, 44));
      const int h = level * 94 / 15;
      box(x, 148 - h, 84, h, envelope ? rgb(220, 120, 255) : colour[static_cast<std::size_t>(ch)]);
      text(x, 154, "TONE", tone && level > 0 ? bright : dim);
      text(x + 28, 154, "NOISE", noise && level > 0 ? rgb(230, 230, 120) : dim);
      text(x + 63, 154, "ENV", envelope ? rgb(220, 120, 255) : dim);
    }
    // the beeper, for songs that use it
    text(288, 44, "BEEP", dim);
    box(294, 54, 12, 94, beeper_.level() ? rgb(250, 250, 250) : rgb(28, 33, 44));
    // the noise and envelope settings, shared by the channels
    char shared[48];
    std::snprintf(shared, sizeof shared, "NOISE %d   ENVELOPE SHAPE %d", r[6] & 0x1F, r[13] & 0x0F);
    text(12, 168, shared, label);
    if (song.length_frames > 0) {
      const auto w = static_cast<int>(std::min<std::uint64_t>(song_frames_, song.length_frames) * 296 / song.length_frames);
      box(12, 184, 296, 4, rgb(40, 44, 56));
      box(12, 184, w, 4, rgb(90, 160, 255));
    }
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      bus_domain_.rebind(ram_);
      ay_domain_.rebind(ay_registers_);
      beeper_domain_.rebind(beeper_view_);
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &ay_domain_, &beeper_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot != 0) {
      throw std::out_of_range("AY music has one media slot");
    }
    std::string error;
    Music music;
    if (auto parsed = ay::parse(image, &error)) {
      music.info = std::move(*parsed);
    } else if (auto module = ay::parse_tracker_module(image, extension_of(name))) {
      // a tracker module: one song, as long as it plays before it loops, with a fade into the loop
      music.info.author = module->author;
      music.info.misc = module->program;
      ay::Song song;
      song.name = module->title;
      song.length_frames = static_cast<std::uint16_t>(std::min<std::uint32_t>(ay::tracker_length(*module), 0xFFFF));
      song.fade_frames = song.length_frames != 0 ? 50 * 5 : 0;
      music.info.songs.push_back(std::move(song));
      music.module = std::move(module);
    } else {
      throw std::runtime_error(name + ": not an .ay file or a tracker module (.pt3, .pt2, .stc)");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = files_.add(std::move(name), hash, std::move(music));
    if (!files_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot != 0) {
      return;
    }
    files_.set_current(index);
    if (const auto* f = file()) {
      start_song(f->first_song < f->songs.size() ? f->first_song : 0);
    } else {
      ay_.reset();
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot != 0) {
      return;
    }
    if (files_.current() == index) {
      select(slot, std::nullopt);
    }
    files_.remove(index);
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != 0 || file() == nullptr || position >= static_cast<std::size_t>(song_count())) {
      return false;
    }
    start_song(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::uint64_t> position_frames(std::size_t slot) const override {
    return slot == 0 && file() != nullptr ? std::optional<std::uint64_t>(song_frames_) : std::nullopt;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == 0 && file() != nullptr ? std::optional<std::size_t>(static_cast<std::size_t>(song_)) : std::nullopt;
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return slot == 0 ? files_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return slot == 0 ? files_.current() : std::nullopt;
  }

  // the machine
  Cpu cpu_;
  devices::Ay3891x ay_;
  devices::OneBitBeeper beeper_{"beeper"};
  devices::StereoSynth synth_;
  std::vector<std::uint8_t> ram_;
  Timing timing_ = kSpectrum;
  Bus forced_ = Bus::Unknown;
  Bus bus_ = Bus::Unknown;
  std::uint8_t cpc_f4_ = 0;
  int song_ = 0;
  std::uint64_t song_frames_ = 0;
  bool next_held_ = false, previous_held_ = false;
  FrameCounters counters_;

  ControllerDefinition controller_def_;
  std::size_t btn_next_ = 0, btn_previous_ = 0;
  MediaQueue<Music> files_;
  std::unique_ptr<ay::TrackerPlayer> player_;  // the module's replay, while a module is in

  std::vector<std::uint32_t> framebuffer_;
  std::span<const std::int16_t> audio_;
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain bus_domain_{"System Bus", {}};
  // the AY's registers as the frame ended (read-only: a view, not the chip)
  std::array<std::uint8_t, 16> ay_registers_{};
  ByteSpanDomain ay_domain_{"AY registers", {}, false};
  // the beeper's changes of level in the frame just run (16 bits, little-endian; a view)
  std::uint32_t beeper_toggles_ = 0;
  std::array<std::uint8_t, 2> beeper_view_{};
  ByteSpanDomain beeper_domain_{"Beeper toggles", {}, false};
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{{"ay", "Music", {"ay", "pt3", "pt2", "stc"}}};
};

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) { return m->read(a); }
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }

class AyMusicFactory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"aymusic", "", "AY music", "AY music", "Vitrine contributors",
                                "Plays .ay files: Spectrum and Amstrad CPC music, from Project AY and from Vitrine's "
                                "own rips.",
                                "Jukebox"};
    return kInfo;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<AyMusic>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return {{"Next Track", "Right, Pad1 Right"}, {"Previous Track", "Left, Pad1 Left"}};
  }
};

} // namespace

const emu::CoreFactory& aymusic_factory() {
  static const AyMusicFactory factory;
  return factory;
}

} // namespace vitrine::cores
