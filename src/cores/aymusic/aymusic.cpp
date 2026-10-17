// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/aymusic/aymusic.h"

#include "common/hash.h"
#include "cores/aymusic/ay_file.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cmath>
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
    return s;
  }();
  return schema;
}

class AyMusic;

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

    if (file() != nullptr) {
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
      ay_.sync_state(ar);
      beeper_.sync_state(ar);
      synth_.sync_state(ar);
    });
  }

  void put_settings(const SettingsValues& settings) override {
    ay_.set_volume(static_cast<int>(settings.get_int("ay_volume")));
    beeper_.set_volume(static_cast<int>(settings.get_int("beeper_volume")));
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

  [[nodiscard]] const ay::File* file() const {
    const auto c = files_.current();
    return c ? &files_.entries()[*c].value : nullptr;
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

  // Bars per channel: the volume (or the envelope, in its own colour), with the tone's pitch as a
  // marker and the noise as a flag; the beeper's level, and the song's progress along the bottom.
  void render() {
    std::fill(framebuffer_.begin(), framebuffer_.end(), rgb(14, 17, 24));
    const auto& r = ay_.registers();
    auto box = [&](int x0, int y0, int w, int h, std::uint32_t c) {
      for (int y = std::max(0, y0); y < std::min(kHeight, y0 + h); ++y) {
        for (int x = std::max(0, x0); x < std::min(kWidth, x0 + w); ++x) {
          framebuffer_[static_cast<std::size_t>(y) * kWidth + x] = c;
        }
      }
    };
    const std::array<std::uint32_t, 3> colour = {rgb(90, 160, 255), rgb(120, 220, 140), rgb(255, 150, 90)};
    for (int ch = 0; ch < 3; ++ch) {
      const int x = 30 + ch * 90;
      const bool tone = (r[7] & (1 << ch)) == 0;
      const bool noise = (r[7] & (8 << ch)) == 0;
      const bool envelope = (r[8 + ch] & 0x10) != 0;
      const int level = envelope ? 15 : (r[8 + ch] & 0x0F);
      box(x, 20, 60, 140, rgb(28, 33, 44));
      const int h = level * 140 / 15;
      box(x, 160 - h, 60, h, envelope ? rgb(220, 120, 255) : colour[static_cast<std::size_t>(ch)]);
      if (tone && level > 0) {
        // the pitch, on a log scale from about 30 Hz (period 3700) to 8 kHz (period 14)
        const int period = std::max(1, ((r[ch * 2 + 1] & 0x0F) << 8) | r[ch * 2]);
        const double pos = std::clamp(std::log2(3700.0 / period) / std::log2(3700.0 / 14.0), 0.0, 1.0);
        box(x - 4, 160 - static_cast<int>(pos * 140) - 1, 68, 3, rgb(240, 240, 240));
      }
      box(x, 166, 28, 8, noise && level > 0 ? rgb(230, 230, 120) : rgb(40, 44, 56));
      box(x + 32, 166, 28, 8, envelope ? rgb(220, 120, 255) : rgb(40, 44, 56));
    }
    box(300, 20, 8, 140, beeper_.level() ? rgb(250, 250, 250) : rgb(28, 33, 44));
    if (const auto* f = file()) {
      const auto& s = f->songs[static_cast<std::size_t>(song_)];
      if (s.length_frames > 0) {
        const auto w = static_cast<int>(std::min<std::uint64_t>(song_frames_, s.length_frames) * 260 / s.length_frames);
        box(30, 186, 260, 4, rgb(40, 44, 56));
        box(30, 186, w, 4, rgb(90, 160, 255));
      }
      // which song, as a row of dots
      for (int i = 0; i < std::min(song_count(), 40); ++i) {
        box(30 + i * 7, 180, 4, 3, i == song_ ? rgb(250, 250, 250) : rgb(60, 66, 80));
      }
    }
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      bus_domain_.rebind(ram_);
      ay_domain_.rebind(ay_registers_);
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &ay_domain_};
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
    auto parsed = ay::parse(image, &error);
    if (!parsed) {
      throw std::runtime_error(name + ": " + error);
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = files_.add(std::move(name), hash, std::move(*parsed));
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
  MediaQueue<ay::File> files_;

  std::vector<std::uint32_t> framebuffer_;
  std::span<const std::int16_t> audio_;
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain bus_domain_{"System Bus", {}};
  // the AY's registers as the frame ended (read-only: a view, not the chip)
  std::array<std::uint8_t, 16> ay_registers_{};
  ByteSpanDomain ay_domain_{"AY registers", {}, false};
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{{"ay", "AY music", {"ay"}}};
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
