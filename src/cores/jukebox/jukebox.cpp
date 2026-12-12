// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/jukebox/jukebox.h"

#include "common/hash.h"
#include "cores/jukebox/ay_file.h"
#include "cores/jukebox/pixel_font.h"
#include "cores/jukebox/tracker.h"
#include "cores/jukebox/vgm.h"
#include "cores/jukebox/sid_file.h"
#include "cores/c64/machine.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/sound/reverb/freeverb.h"
#include "devices/sound/saa1099/saa1099.h"
#include "devices/sound/sn76489/sn76489.h"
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
// A VGM log: its own clock, a hundredth of a VGM sample (44.1 kHz), so a 50 Hz frame is 88,200.
constexpr Timing kVgm{4'410'000, 1'773'400, 88'200};
constexpr int kVgmFrameSamples = vgm::kSampleRate / 50;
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
    s.add_enum("ay_chip", "AY chip's sound",
               "Whose volume steps the AY music is heard through: the AY-3-8912's, or the YM2149F's (its quiet "
               "steps quieter), which much scene music (Vortex Tracker II, zxart.ee's) was written for. "
               "Automatic: the YM where the file says so (a VGM's header), else the AY.",
               "Automatic", {{"Automatic", "Automatic"}, {"AY", "AY-3-8912"}, {"YM", "YM2149F"}});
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
    // the SAA 1099 (SAM Coupé music)
    s.add_int("saa_volume", "SAA volume", "The SAA 1099's volume.", 75, 0, 100);
    for (int ch = 1; ch <= 6; ++ch) {
      const auto n = std::to_string(ch);
      s.add_int("saa_gain_" + n, "SAA channel " + n + " level",
                "SAA channel " + n + "'s level in the mix, in percent (100: as the chip).", 100, 0, 200);
      s.add_bool("saa_mute_" + n, "Mute SAA channel " + n, "Silence SAA channel " + n + ".", false);
    }
    // the SN76489 (BBC Micro music, and VGM logs of Sega's and others')
    s.add_int("sn_volume", "SN76489 volume", "The SN76489's volume.", 75, 0, 100);
    for (int ch = 1; ch <= 4; ++ch) {
      const auto n = std::to_string(ch);
      const std::string name = ch == 4 ? "SN76489 noise" : "SN76489 tone " + n;
      s.add_int("sn_gain_" + n, name + " level", name + "'s level in the mix, in percent (100: as the chip).", 100, 0, 200);
      s.add_bool("sn_mute_" + n, "Mute " + name, "Silence " + name + ".", false);
    }
    // a reverb on what is heard and exported (the jukebox only)
    s.add_bool("reverb", "Reverb", "A room's reverb on the music, for listening (off: the chips as they are).", false);
    s.add_int("reverb_room", "Reverb room", "The room's size: how long the reverb rings.", 50, 0, 100);
    s.add_int("reverb_damping", "Reverb damping", "How fast the reverb's high notes die away.", 50, 0, 100);
    s.add_int("reverb_wet", "Reverb level", "The reverb's level against the music.", 30, 0, 100);
    s.add_int("reverb_width", "Reverb width", "The reverb's stereo spread.", 100, 0, 100);
    return s;
  }();
  return schema;
}

class Jukebox;

std::string extension_of(const std::string& name) {
  const auto dot = name.rfind('.');
  std::string e = dot == std::string::npos ? std::string() : name.substr(dot);
  std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return e;
}

// The bus, called by the Z80 directly.
struct Link {
  Jukebox* m;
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

class Jukebox final : public Core, private MemoryDomains, private MediaBay, private SoundChipLog {
public:
  explicit Jukebox(const CoreCreateParams& params) : cpu_(Link{this}), controller_def_("Jukebox Controller") {
    const auto& system = params.sync_settings.get_string("system");
    forced_ = system == "Spectrum" ? Bus::Spectrum : system == "CPC" ? Bus::Cpc : Bus::Unknown;
    btn_next_ = controller_def_.add_button("Next Track", "Player");
    btn_previous_ = controller_def_.add_button("Previous Track", "Player");
    ram_.assign(0x10000, 0);
    framebuffer_.assign(static_cast<std::size_t>(kWidth) * kHeight, 0);
    // a C64 for SID tunes: Commodore's ROMs when they are found, else the MEGA65 Open ROMs (shipped)
    if (params.firmware) {
      const auto get = [&](std::string_view id) { return params.firmware(id); };
      auto kernal = get("c64.kernal");
      auto basic = get("c64.basic");
      if (!kernal || !basic) {
        kernal = get("c64.openroms_kernal");
        basic = get("c64.openroms_basic");
      }
      auto chargen = get("c64.chargen");
      if (kernal && basic && chargen) {
        c64_roms_ = {std::move(*kernal), std::move(*basic), std::move(*chargen)};
      }
    }
    sid_audio_.reserve(16384);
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
    chip_log_.clear();

    if (c64_ != nullptr) {
      // a SID tune: the C64 runs whole frames against the 50th of a second (an NTSC tune's 60 Hz frames as
      // they come), its SID's samples on both channels
      const auto hz = static_cast<std::int64_t>(c64_->cpu_hz());
      sid_budget_ += hz;
      sid_audio_.clear();
      while (sid_budget_ > 0) {
        c64_->execute_frame();
        sid_budget_ -= static_cast<std::int64_t>(c64_->last_frame_cycles()) * 50;
        // one SID on both channels; two in stereo (the first left, the second right, as sidplayfp); a third in the
        // middle
        const auto first = c64_->frame_audio();
        const auto second = c64_->frame_audio_extra(0), third = c64_->frame_audio_extra(1);
        for (std::size_t i = 0; i < first.size(); ++i) {
          if (sid_audio_.size() + 2 > sid_audio_.capacity()) {
            break;
          }
          int l = first[i], r = first[i];
          if (!second.empty()) {
            r = second[i];
          }
          if (!third.empty()) {
            l = (l + third[i]) / 2 + (l + third[i]) / 4;
            r = (r + third[i]) / 2 + (r + third[i]) / 4;
          }
          sid_audio_.push_back(static_cast<std::int16_t>(std::clamp(l, -32768, 32767)));
          sid_audio_.push_back(static_cast<std::int16_t>(std::clamp(r, -32768, 32767)));
        }
      }
      audio_ = sid_audio_;
      if (reverb_on_ && !audio_.empty()) {
        reverbed_.assign(audio_.begin(), audio_.end());
        reverb_.process(reverbed_);
        audio_ = reverbed_;
      }
      if (!flags.render_audio) {
        audio_ = {};
      }
      ++counters_.frame;
      ++song_frames_;
      chips_[0] = 8;  // the SID
      sid_registers_ = c64_->sid_registers();
      if (flags.render_video) {
        render();
      }
      counters_.is_lag = false;
      return {false, static_cast<std::uint64_t>(timing_.frame_length)};
    }

    if (vgm_player_ != nullptr) {
      // a VGM log: its writes, each at its moment in the frame
      vgm_player_->next(kVgmFrameSamples, writes_);
      for (const auto& w : writes_) {
        const auto t = static_cast<int>(w.at * (kVgm.frame_length / kVgmFrameSamples));
        if (w.chip == vgm::Chip::Ay) {
          ay_.update(synth_, t);
          ay_.select_register(w.reg);
          ay_write(t, w.value);
        } else if (w.chip == vgm::Chip::Sn) {
          sn_run(t);
          sn_write(t, w.value);
        } else {
          saa_.update(synth_, t);
          saa_.write_address(w.reg);
          saa_write(t, w.value);
        }
      }
    } else if (player_ != nullptr && uses_saa()) {
      // an SAA module: the registers its player set this frame, written as the frame starts
      const auto f = player_->next_frame();
      for (int r = 0; r < 32; ++r) {
        if ((f.saa_written >> r & 1) != 0) {
          saa_.write_address(r);
          saa_write(0, f.saa_registers[static_cast<std::size_t>(r)]);
        }
      }
    } else if (player_ != nullptr) {
      // a tracker module: its player gives this frame's registers, written as the frame starts
      const auto f = player_->next_frame();
      for (int r = 0; r < 13; ++r) {
        ay_.select_register(r);
        ay_write(0, f.registers[static_cast<std::size_t>(r)]);
      }
      if (f.write_envelope_shape) {
        ay_.select_register(13);
        ay_write(0, f.registers[13]);
      }
      if (f.second && ts_) {
        // TurboSound's second AY (not shown, nor in the VGM log, which has the first)
        ay2_.update(synth_, 0);
        for (int r = 0; r < 13; ++r) {
          ay2_.select_register(r);
          ay2_.write(f.registers2[static_cast<std::size_t>(r)]);
        }
        if (f.write_envelope_shape2) {
          ay2_.select_register(13);
          ay2_.write(f.registers2[13]);
        }
      }
    } else if (file() != nullptr) {
      while (cpu_.TotalExecutedCycles < timing_.frame_length) {
        cpu_.FlagI = cpu_.TotalExecutedCycles < kInterruptLength;
        cpu_.ExecuteOne();
      }
      cpu_.FlagI = false;
      cpu_.TotalExecutedCycles -= timing_.frame_length;  // the next frame starts at 0
    }
    if (timing_.cpu_hz == kVgm.cpu_hz) {  // a VGM log or an SAA module: the chips on the log's clock
      ay_.end_frame(synth_, timing_.frame_length);
      saa_.end_frame(synth_);
      if (uses_sn()) {
        sn_run(timing_.frame_length);
        sn_next_ -= static_cast<std::int64_t>(timing_.frame_length) * sn_clock_;
      }
    } else {
      if (ts_) {
        ay2_.end_frame(synth_);
      }
      ay_.end_frame(synth_);
    }
    audio_ = synth_.end_frame(static_cast<std::uint32_t>(timing_.frame_length));
    if (reverb_on_ && !audio_.empty()) {
      reverbed_.assign(audio_.begin(), audio_.end());
      reverb_.process(reverbed_);
      audio_ = reverbed_;
    }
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
    saa_registers_ = saa_.registers();
    chips_[0] = static_cast<std::uint8_t>((uses_ay() ? 1 : 0) | (uses_saa() ? 2 : 0) | (uses_sn() ? 4 : 0));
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
    ar.section("jukebox", 2, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("media", 1, [&] { files_.sync_state(ar, "jukebox/file"); });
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
      ar.section("vgm", 1, [&] {
        bool playing = vgm_player_ != nullptr;
        ar.sync("playing", playing);
        if (ar.is_reading()) {
          vgm_player_.reset();
          if (playing && files_.current()) {
            vgm_player_ = std::make_unique<vgm::Player>(files_.entries()[*files_.current()].value.vgm);
            configure_vgm(*vgm_file());
          }
        }
        if (vgm_player_ != nullptr) {
          vgm_player_->sync_state(ar);
          saa_.sync_state(ar);
          if (uses_sn()) {
            sn_.sync_state(ar);
            ar.sync("sn_next", sn_next_);
          }
        }
      });
      ar.section("module", 2, [&] {
        bool playing = player_ != nullptr;
        ar.sync("playing", playing);
        if (ar.is_reading()) {
          player_ = playing && tracker() != nullptr ? tracker()->player() : nullptr;
          if (player_ != nullptr && saa_module()) {
            vgm::File clocks;
            clocks.saa_clock = 8'000'000;
            configure_vgm(clocks);
          }
        }
        if (player_ != nullptr) {
          player_->sync_state(ar);
          if (saa_module()) {
            saa_.sync_state(ar);
          }
        }
      });
      ay_.sync_state(ar);
      if (ar.section_version() >= 2) {
        ar.section("turbosound", 1, [&] {
          ar.sync("on", ts_);
          if (ts_) {
            ay2_.sync_state(ar);
          }
        });
      }
      beeper_.sync_state(ar);
      synth_.sync_state(ar);
      ar.section("sid", 1, [&] {
        bool playing = c64_ != nullptr;
        ar.sync("playing", playing);
        if (ar.is_reading()) {
          if (playing && sid_file() != nullptr) {
            make_c64(*sid_file());
          } else {
            c64_.reset();
            bind_c64_ram();
          }
        }
        ar.sync("budget", sid_budget_);
        if (c64_ != nullptr) {
          c64_->sync_state(ar);
        }
      });
    });
  }

  void put_settings(const SettingsValues& settings) override {
    ay_.set_volume(static_cast<int>(settings.get_int("ay_volume")));
    ay2_.set_volume(static_cast<int>(settings.get_int("ay_volume")));
    beeper_.set_volume(settings.get_bool("mute_beeper") ? 0 : static_cast<int>(settings.get_int("beeper_volume")));
    int ch = 0;
    for (const char* c : {"a", "b", "c"}) {
      const bool mute = settings.get_bool(std::string("mute_") + c);
      ay_.set_channel_gain(ch++, mute ? 0 : static_cast<int>(settings.get_int(std::string("gain_") + c)));
    }
    saa_.set_volume(static_cast<int>(settings.get_int("saa_volume")));
    for (int k = 1; k <= 6; ++k) {
      const auto n = std::to_string(k);
      saa_.set_channel_gain(k - 1, settings.get_bool("saa_mute_" + n) ? 0 : static_cast<int>(settings.get_int("saa_gain_" + n)));
    }
    sn_.set_volume(static_cast<int>(settings.get_int("sn_volume")));
    for (int k = 1; k <= 4; ++k) {
      const auto n = std::to_string(k);
      sn_.set_channel_gain(k - 1, settings.get_bool("sn_mute_" + n) ? 0 : static_cast<int>(settings.get_int("sn_gain_" + n)));
    }
    const bool reverb = settings.get_bool("reverb");
    if (reverb && !reverb_on_) {
      reverb_.clear();  // a fresh room, not the last song's tail
    }
    reverb_on_ = reverb;
    reverb_.set(static_cast<int>(settings.get_int("reverb_room")), static_cast<int>(settings.get_int("reverb_damping")),
                static_cast<int>(settings.get_int("reverb_wet")), static_cast<int>(settings.get_int("reverb_width")));
    const auto& chip = settings.get_string("ay_chip");
    ay_.set_dac(chip == "AY"   ? devices::Ay3891x::Dac::Ay
                : chip == "YM" ? devices::Ay3891x::Dac::Ym
                               : devices::Ay3891x::Dac::Automatic);
    const auto& stereo = settings.get_string("stereo");
    ay_.set_pan(stereo == "Mono" ? devices::Ay3891x::Pan::Mono
                : stereo == "ACB" ? devices::Ay3891x::Pan::ACB
                                  : devices::Ay3891x::Pan::ABC);
    // the second AY (TurboSound) as the first
    for (int c = 0; c < 3; ++c) {
      const char* n[] = {"a", "b", "c"};
      ay2_.set_channel_gain(c, settings.get_bool(std::string("mute_") + n[c]) ? 0 : static_cast<int>(settings.get_int(std::string("gain_") + n[c])));
    }
    ay2_.set_dac(chip == "AY"   ? devices::Ay3891x::Dac::Ay
                 : chip == "YM" ? devices::Ay3891x::Dac::Ym
                                : devices::Ay3891x::Dac::Automatic);
    ay2_.set_pan(stereo == "Mono" ? devices::Ay3891x::Pan::Mono
                 : stereo == "ACB" ? devices::Ay3891x::Pan::ACB
                                   : devices::Ay3891x::Pan::ABC);
  }

  // ---- the bus ----

  std::uint8_t read(std::uint16_t a) const {
    pages_read_[a >> 8] = 1;
    return ram_[a];
  }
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
        ay_write(t, v);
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
          ay_write(t, cpc_f4_);
        }
      }
    }
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::SoundChipLog: return static_cast<SoundChipLog*>(this);
    default: return nullptr;
    }
  }

  // ---- SoundChipLog: the chips the music in the slot uses (a tune saved as a VGM log) ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    std::vector<SoundChipLog::Chip> chips;
    if (uses_ay()) {
      const auto* v = vgm_file();
      // the type as heard: the file's, unless the listener picked the other chip's levels
      const std::uint8_t file_type = v != nullptr ? v->ay_type : std::uint8_t{1};
      const bool file_ym = file_type == 0x10 || file_type == 0x11;
      const std::uint8_t type = ay_.ym_dac() == file_ym ? file_type : ay_.ym_dac() ? std::uint8_t{0x10} : std::uint8_t{1};
      chips.push_back({SoundChipLog::Kind::Ay, static_cast<std::uint32_t>(timing_.ay_hz), type});
    }
    if (uses_saa()) {
      const auto* v = vgm_file();
      chips.push_back({SoundChipLog::Kind::Saa, v != nullptr && v->saa_clock != 0 ? v->saa_clock : 8'000'000u, 0});
    }
    if (uses_sn()) {
      const auto* v = vgm_file();
      chips.push_back({SoundChipLog::Kind::Sn76489, v->sn_clock, 0, v->sn_feedback, v->sn_width, v->sn_flags});
    }
    return chips;
  }
  [[nodiscard]] std::uint32_t log_hz() const override { return static_cast<std::uint32_t>(timing_.cpu_hz); }
  void set_chip_logging(bool on) override {
    chip_logging_ = on;
    chip_log_.clear();
    if (on) {
      chip_log_.reserve(1 << 16);
    }
  }
  [[nodiscard]] std::span<const SoundChipLog::Write> chip_writes() const override { return chip_log_; }
  [[nodiscard]] std::uint32_t logged_frame_cycles() const override { return static_cast<std::uint32_t>(timing_.frame_length); }
  [[nodiscard]] std::vector<std::uint8_t> chip_registers(SoundChipLog::Kind chip) const override {
    std::vector<std::uint8_t> r;
    if (chip == SoundChipLog::Kind::Ay) {
      for (const int v : ay_.registers()) {
        r.push_back(static_cast<std::uint8_t>(v));
      }
    } else if (chip == SoundChipLog::Kind::Sn76489) {
      const auto b = sn_.restore_bytes();
      r.assign(b.begin(), b.end());
    } else {
      r.assign(saa_.registers().begin(), saa_.registers().end());
    }
    return r;
  }
  // A chip write, logged while a VGM log is made: a value a register already holds is left out (the
  // players write every register every frame), except where writing does something itself (the AY's
  // envelope shape; the SAA's envelopes and its control).
  void ay_write(int t, int v) {
    const int r = ay_.selected_register();
    const bool same = r < 13 && ay_.registers()[static_cast<std::size_t>(r & 15)] == v;
    if (chip_logging_ && !same && chip_log_.size() < chip_log_.capacity()) {
      chip_log_.push_back({static_cast<std::uint32_t>(std::max(t, 0)), SoundChipLog::Kind::Ay,
                           static_cast<std::uint8_t>(ay_.selected_register()), static_cast<std::uint8_t>(v)});
    }
    ay_.write(v);
  }
  void saa_write(int t, int v) {
    const int r = saa_.selected_register();
    const bool same = r < 0x18 && saa_.registers()[static_cast<std::size_t>(r & 31)] == v;
    if (chip_logging_ && !same && chip_log_.size() < chip_log_.capacity()) {
      chip_log_.push_back({static_cast<std::uint32_t>(std::max(t, 0)), SoundChipLog::Kind::Saa,
                           static_cast<std::uint8_t>(saa_.selected_register()), static_cast<std::uint8_t>(v)});
    }
    saa_.write_data(v);
  }

  // The SN76489 has no registers to compare: every byte is logged (a latch byte alone changes the chip).
  void sn_write(int t, int v) {
    if (chip_logging_ && chip_log_.size() < chip_log_.capacity()) {
      chip_log_.push_back({static_cast<std::uint32_t>(std::max(t, 0)), SoundChipLog::Kind::Sn76489, 0, static_cast<std::uint8_t>(v)});
    }
    sn_.write_byte(static_cast<std::uint8_t>(v));
  }
  // The SN76489's ticks (its clock / 16) before log cycle `t`: `sn_next_` is the next one's moment in log
  // cycles x the SN's clock, so the rates needn't divide.
  void sn_run(std::int64_t t) {
    const std::int64_t limit = t * sn_clock_;
    while (sn_next_ < limit) {
      sn_.tick(false, 0, synth_, static_cast<std::uint32_t>(sn_next_ / sn_clock_));
      sn_next_ += 16LL * kVgm.cpu_hz;
    }
  }

private:
  enum class Bus : std::int32_t { Unknown, Spectrum, Cpc };

  // An .ay file, or a tracker module with what the player shows of it (its title, as one song).
  struct Music {
    ay::File info;
    std::shared_ptr<const ay::TrackerModule> module;
    std::shared_ptr<const vgm::File> vgm;  // a VGM register log (the AY, the SAA 1099)
    std::shared_ptr<const sid::SidFile> sid;    // a SID tune (played on a C64)
  };
  [[nodiscard]] const ay::File* file() const {
    const auto c = files_.current();
    return c ? &files_.entries()[*c].value.info : nullptr;
  }
  [[nodiscard]] const ay::TrackerModule* tracker() const {
    const auto c = files_.current();
    return c ? files_.entries()[*c].value.module.get() : nullptr;
  }
  [[nodiscard]] const vgm::File* vgm_file() const {
    const auto c = files_.current();
    return c ? files_.entries()[*c].value.vgm.get() : nullptr;
  }
  [[nodiscard]] const sid::SidFile* sid_file() const {
    const auto c = files_.current();
    return c ? files_.entries()[*c].value.sid.get() : nullptr;
  }
  [[nodiscard]] int song_count() const { return file() != nullptr ? static_cast<int>(file()->songs.size()) : 0; }

  void configure(const Timing& t) {
    timing_ = t;
    synth_.set_rates(t.cpu_hz, kAudioSampleRate);
    ay_.init(t.ay_hz, t.cpu_hz, t.frame_length);
  }

  // A VGM log's chips (or an SAA module's: the SAM's 8 MHz SAA), on the log's clock.
  void configure_vgm(const vgm::File& f) {
    timing_ = kVgm;
    timing_.ay_hz = f.ay_clock != 0 ? static_cast<int>(f.ay_clock) : kVgm.ay_hz;
    synth_.set_rates(kVgm.cpu_hz, kAudioSampleRate);
    ay_.init_variable(timing_.ay_hz, kVgm.cpu_hz);
    ay_.set_variant(f.ay_type == 0x10 || f.ay_type == 0x11 ? devices::Ay3891x::Variant::YM2149
                                                           : devices::Ay3891x::Variant::AY_3_8912);
    saa_.init(f.saa_clock != 0 ? static_cast<int>(f.saa_clock) : 8'000'000, kVgm.cpu_hz, kVgm.frame_length);
    if (f.sn_clock != 0) {
      sn_clock_ = f.sn_clock;
      sn_.set_variant(f.sn_feedback, f.sn_width, (f.sn_flags & 1) != 0);
      sn_next_ = 0;
    }
  }
  [[nodiscard]] bool uses_sn() const {
    const auto* v = vgm_file();
    return v != nullptr && v->sn_clock != 0;
  }
  [[nodiscard]] bool saa_module() const {
    const auto* t = tracker();
    return t != nullptr && t->saa;
  }
  [[nodiscard]] bool uses_ay() const {
    const auto* v = vgm_file();
    return file() != nullptr && !saa_module() && (v == nullptr || v->ay_clock != 0);
  }
  [[nodiscard]] bool uses_saa() const {
    const auto* v = vgm_file();
    return (v != nullptr && v->saa_clock != 0) || saa_module();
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
    vgm_player_.reset();
    ts_ = false;  // (a TurboSound module sets it again)
    c64_.reset();
    bind_c64_ram();
    if (const auto* t = sid_file()) {
      start_sid(*t);
      return;
    }
    if (const auto* v = vgm_file()) {
      configure_vgm(*v);
      ay_.reset();
      saa_.reset();
      sn_.reset(false);  // silent, as players start it
      vgm_player_ = std::make_unique<vgm::Player>(files_.entries()[*files_.current()].value.vgm);
      bus_ = Bus::Unknown;
      return;
    }
    if (timing_.cpu_hz == kVgm.cpu_hz) {
      configure(forced_ == Bus::Cpc ? kCpc : kSpectrum);  // back from a VGM log
      ay_.set_variant(devices::Ay3891x::Variant::AY_3_8912);
    }
    if (saa_module()) {
      vgm::File clocks;
      clocks.saa_clock = 8'000'000;
      configure_vgm(clocks);
      ay_.reset();
      saa_.reset();
      saa_.write_address(0x1C);  // the generators reset, then sound on, as a player starts
      saa_.write_data(0x02);
      saa_.write_data(0x01);
      player_ = tracker()->player();
      bus_ = Bus::Unknown;
      return;
    }
    if (const auto* module = tracker()) {
      player_ = module->player();
      ay_.reset();
      ts_ = module->turbosound;
      if (ts_) {
        ay2_ = ay_;  // (the second AY set up as the first)
      }
      beeper_.set_level(synth_, 0, false);
      bus_ = Bus::Spectrum;
      return;
    }
    const auto& s = f->songs[static_cast<std::size_t>(song_)];
    ay::prepare_memory(s, ram_);
    pages_read_.fill(0);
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

  // ---- SID tunes: played on a C64 (the jukebox's own Machine), as sidplay and VICE's vsid do ----

  // The C64 for the tune: its clock (PAL unless the tune is NTSC's) and its SID (the 8580 if the tune says so).
  void make_c64(const sid::SidFile& t) {
    if (!c64_roms_) {
      throw std::runtime_error("SID tunes need the C64's ROMs (the shipped Open ROMs, or Commodore's)");
    }
    c64::Config config;
    config.model = t.ntsc() ? c64::Model::C64Ntsc : c64::Model::C64Pal;
    config.kernal = c64_roms_->kernal;
    config.basic = c64_roms_->basic;
    config.chargen = c64_roms_->chargen;
    config.sid.chip = t.mos8580() ? devices::Sid::Chip::Csg8580 : devices::Sid::Chip::Mos6581;
    config.sid.sample_rate = static_cast<int>(kAudioSampleRate);
    // a 2SID or 3SID tune's other SIDs, at the addresses it names (their chip the first's unless it says)
    for (std::size_t i = 0; i < 2; ++i) {
      config.extra_sid_base[i] = t.extra_sid[i];
      const int m = t.extra_model[i] == 1 || t.extra_model[i] == 2 ? t.extra_model[i] : t.model;
      config.extra_sid_chip[i] = m == 2 ? devices::Sid::Chip::Csg8580 : devices::Sid::Chip::Mos6581;
    }
    c64_ = std::make_unique<c64::Machine>(std::move(config));
    bind_c64_ram();
  }

  void bind_c64_ram() {
    c64_ram_domain_.rebind(c64_ != nullptr ? std::span<std::uint8_t>(c64_->ram()) : std::span<std::uint8_t>());
  }

  // The memory configuration ($01) to call a routine at `a` with: the KERNAL out under $E000, BASIC under $A000.
  static std::uint8_t bank_for(std::uint16_t a) { return a >= 0xE000 ? 0x35 : a >= 0xA000 ? 0x36 : 0x37; }

  // A song: the C64 booted to READY. (once a tune, then from that state), the tune put at its load address, and a
  // driver of its own that the KERNAL's next interrupt enters (its IRQ vector at $0314). The driver quietens the
  // interrupts, sets CIA1's timer A (the screen's rate for a VBI song; the KERNAL's 60 Hz value for a CIA song,
  // which INIT may change), calls INIT with the song in A, then loops, PLAY called from the timer's interrupt. A
  // tune with no PLAY (and every RSID) installs its own.
  void start_sid(const sid::SidFile& t) {
    make_c64(t);
    if (sid_booted_.empty() || sid_booted_for_ != files_.current()) {
      for (int i = 0; i < 160; ++i) {
        c64_->execute_frame();
      }
      sid_booted_.clear();
      auto w = StateArchive::writer(sid_booted_);
      c64_->sync_state(w);
      sid_booted_for_ = files_.current();
    } else {
      auto r = StateArchive::reader(sid_booted_);
      c64_->sync_state(r);
    }
    auto& ram = c64_->ram();
    std::copy(t.data.begin(), t.data.end(), ram.begin() + t.load);
    // where the driver goes: the cassette buffer, or a page the tune leaves free
    const auto end = static_cast<int>(t.load + t.data.size());
    const auto clear = [&](int at) { return at + 0x60 <= t.load || at >= end; };
    int at = 0x033C;
    for (const int candidate : {0x033C, t.free_page != 0 ? t.free_page << 8 : 0x033C, 0xCF00, 0x7F00, 0x0200}) {
      if (clear(candidate)) {
        at = candidate;
        break;
      }
    }
    const int song = song_ + 1;
    const bool cia = t.cia_speed(song);
    const auto frame = static_cast<int>(c64_->vic().cycles_per_line() * c64_->vic().lines_per_frame());
    const int timer = cia ? (t.ntsc() ? 0x4295 : 0x4025) : frame - 1;
    const bool play = t.play != 0 && !t.rsid;
    std::vector<std::uint8_t> d;
    const auto lda = [&](int v) { d.insert(d.end(), {0xA9, static_cast<std::uint8_t>(v)}); };
    const auto sta = [&](int a) { d.insert(d.end(), {0x8D, static_cast<std::uint8_t>(a), static_cast<std::uint8_t>(a >> 8)}); };
    d.insert(d.end(), {0x78, 0xA2, 0xFF, 0x9A, 0xD8});  // SEI : LDX #$FF : TXS : CLD
    lda(0x7F);
    sta(0xDC0D);
    sta(0xDD0D);
    d.insert(d.end(), {0xAD, 0x0D, 0xDC, 0xAD, 0x0D, 0xDD});  // the CIAs' flags read away
    lda(0x00);
    sta(0xD01A);
    lda(timer & 0xFF);
    sta(0xDC04);
    lda(timer >> 8);
    sta(0xDC05);
    const int irq = at + 0x50;  // the driver's interrupt handler, below
    if (play) {
      lda(0x81);
      sta(0xDC0D);
      lda(irq & 0xFF);
      sta(0x0314);
      lda(irq >> 8);
      sta(0x0315);
    } else {
      lda(0x31);  // the KERNAL's own handler back: the tune installs its interrupt
      sta(0x0314);
      lda(0xEA);
      sta(0x0315);
      lda(0x81);
      sta(0xDC0D);
    }
    lda(0x11);
    sta(0xDC0E);
    lda(bank_for(t.init));
    sta(0x0001);
    lda(song - 1);
    d.insert(d.end(), {0x20, static_cast<std::uint8_t>(t.init), static_cast<std::uint8_t>(t.init >> 8)});  // JSR INIT
    if (!t.rsid) {
      lda(0x37);
      sta(0x0001);
    }
    d.push_back(0x58);  // CLI
    const int loop = at + static_cast<int>(d.size());
    d.insert(d.end(), {0x4C, static_cast<std::uint8_t>(loop), static_cast<std::uint8_t>(loop >> 8)});
    d.resize(0x50, 0xEA);
    // the handler, entered through the KERNAL (A, X and Y pushed)
    lda(bank_for(t.play));
    sta(0x0001);
    d.insert(d.end(), {0x20, static_cast<std::uint8_t>(t.play), static_cast<std::uint8_t>(t.play >> 8)});  // JSR PLAY
    lda(0x37);
    sta(0x0001);
    d.insert(d.end(), {0xAD, 0x0D, 0xDC, 0x68, 0xA8, 0x68, 0xAA, 0x68, 0x40});  // LDA $DC0D : PLA TAY PLA TAX PLA : RTI
    std::copy(d.begin(), d.end(), ram.begin() + at);
    // the KERNAL's next interrupt enters the driver
    ram[0x0314] = static_cast<std::uint8_t>(at);
    ram[0x0315] = static_cast<std::uint8_t>(at >> 8);
    sid_budget_ = 0;
  }

  // The SID's three voices: each one's note, waveform, gate and ADSR, its pulse width, and the filter and volume.
  void render_sid() {
    using ay::PixelFont;
    std::fill(framebuffer_.begin(), framebuffer_.end(), rgb(14, 17, 24));
    auto box = [&](int x0, int y0, int w, int h, std::uint32_t c) {
      for (int y = std::max(0, y0); y < std::min(kHeight, y0 + h); ++y) {
        for (int x = std::max(0, x0); x < std::min(kWidth, x0 + w); ++x) {
          framebuffer_[static_cast<std::size_t>(y) * kWidth + x] = c;
        }
      }
    };
    auto text = [&](int x, int y, std::string_view str, std::uint32_t c, int scale = 1) {
      PixelFont::draw(framebuffer_, kWidth, kHeight, x, y, str, c, scale);
    };
    const auto dim = rgb(70, 78, 96), label = rgb(140, 150, 170), bright = rgb(235, 240, 250);
    const auto* t = sid_file();
    const auto& r = c64_->sid_registers();
    const auto time = [&](std::uint64_t frames) {
      char b[32];
      std::snprintf(b, sizeof b, "%llu:%02llu", static_cast<unsigned long long>(frames / 50 / 60),
                    static_cast<unsigned long long>(frames / 50 % 60));
      return std::string(b);
    };
    text(12, 8, "TRACK " + std::to_string(song_ + 1) + " OF " + std::to_string(song_count()), bright);
    text(150, 8, std::string(t->mos8580() ? "8580" : "6581") + (t->ntsc() ? " NTSC" : " PAL") + (t->rsid ? " RSID" : "") +
                     (t->sids() > 1 ? " " + std::to_string(t->sids()) + "SID" : std::string()),
         dim);
    const auto clock_text = time(song_frames_);
    text(kWidth - 12 - PixelFont::text_width(clock_text), 8, clock_text, bright);
    static constexpr std::array<const char*, 12> kNotes = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const std::array<std::uint32_t, 3> colours = {rgb(90, 160, 255), rgb(120, 220, 140), rgb(255, 150, 90)};
    const double hz = static_cast<double>(c64_->cpu_hz());
    const auto note_of = [&](int freq) -> std::string {
      const double f = freq * hz / 16777216.0;
      const int midi = static_cast<int>(std::lround(69 + 12 * std::log2(f / 440.0)));
      return midi >= 0 && midi < 128 ? std::string(kNotes[static_cast<std::size_t>(midi % 12)]) + std::to_string(midi / 12 - 1)
                                     : std::string();
    };
    if (t->sids() > 1) {
      // a 2SID or 3SID tune: each SID a block of its three voices (the note, the waveform, the frequency as a bar),
      // its address, volume and filter in its label
      const int n = t->sids();
      const int block = n == 2 ? 74 : 50;
      for (int k = 0; k < n; ++k) {
        const auto& sr = k == 0 ? r : c64_->extra_sid_registers(k - 1);
        const int y = 22 + k * block;
        std::string mode;
        if ((sr[0x18] & 0x10) != 0) mode += " LP";
        if ((sr[0x18] & 0x20) != 0) mode += " BP";
        if ((sr[0x18] & 0x40) != 0) mode += " HP";
        char head[64];
        std::snprintf(head, sizeof head, "SID %d  %04X  VOLUME %d  FILTER%s", k + 1,  // (the pixel font has no $)
                      k == 0 ? 0xD400u : static_cast<unsigned>(t->extra_sid[static_cast<std::size_t>(k - 1)]), sr[0x18] & 15,
                      mode.empty() ? " OFF" : mode.c_str());
        text(12, y, head, dim);
        for (int v = 0; v < 3; ++v) {
          const auto* g = sr.data() + v * 7;
          const int x = 12 + v * 100;
          const int freq = g[0] | g[1] << 8;
          const bool gate = (g[4] & 1) != 0;
          const auto c = colours[static_cast<std::size_t>(v)];
          text(x, y + 11, std::to_string(v + 1), gate ? c : dim);
          if (freq != 0 && (g[4] & 0xF0) != 0) {
            const auto nm = note_of(freq);
            text(x + 88 - PixelFont::text_width(nm), y + 11, nm, bright);
          }
          std::string wave;
          if ((g[4] & 0x10) != 0) wave += "TRI ";
          if ((g[4] & 0x20) != 0) wave += "SAW ";
          if ((g[4] & 0x40) != 0) wave += "PUL ";
          if ((g[4] & 0x80) != 0) wave += "NOI ";
          text(x, y + 21, wave.empty() ? std::string("-") : wave, gate ? bright : label);
          box(x, y + 31, 88, 6, rgb(28, 33, 44));
          if (freq != 0) {
            const int w = std::clamp(static_cast<int>((std::log2(static_cast<double>(freq)) - 8.0) * 88.0 / 8.0), 1, 88);
            box(x, y + 31, w, 6, gate ? c : dim);
          }
          if (n == 2) {
            char b[32];
            std::snprintf(b, sizeof b, "ADSR %X%X%X%X", g[5] >> 4, g[5] & 15, g[6] >> 4, g[6] & 15);
            text(x, y + 42, b, label);
          }
        }
      }
      text(12, 180, t->name + "  " + t->author, dim);
      return;
    }
    for (int v = 0; v < 3; ++v) {
      const auto* g = r.data() + v * 7;
      const int x = 12 + v * 100;
      const int freq = g[0] | g[1] << 8;
      const bool gate = (g[4] & 1) != 0;
      const auto c = colours[static_cast<std::size_t>(v)];
      text(x, 24, std::to_string(v + 1), gate ? c : dim, 2);
      if (freq != 0 && (g[4] & 0xF0) != 0) {
        if (const auto n = note_of(freq); !n.empty()) {
          text(x + 88 - PixelFont::text_width(n, 2), 24, n, bright, 2);
        }
      }
      std::string wave;
      if ((g[4] & 0x10) != 0) wave += "TRI ";
      if ((g[4] & 0x20) != 0) wave += "SAW ";
      if ((g[4] & 0x40) != 0) wave += "PUL ";
      if ((g[4] & 0x80) != 0) wave += "NOI ";
      text(x, 46, wave.empty() ? std::string("-") : wave, gate ? bright : label);
      char b[48];
      std::snprintf(b, sizeof b, "ADSR %X%X%X%X", g[5] >> 4, g[5] & 15, g[6] >> 4, g[6] & 15);
      text(x, 58, b, label);
      std::snprintf(b, sizeof b, "PW %03X%s%s", (g[2] | g[3] << 8) & 0xFFF, (g[4] & 2) != 0 ? " SYNC" : "", (g[4] & 4) != 0 ? " RING" : "");
      text(x, 70, b, label);
      // the frequency as a bar (log scale, from about 15 Hz to 4 kHz: the register's top eight octaves)
      box(x, 84, 88, 60, rgb(28, 33, 44));
      if (freq != 0) {
        const int h = std::clamp(static_cast<int>((std::log2(static_cast<double>(freq)) - 8.0) * 60.0 / 8.0), 1, 60);
        box(x, 144 - h, 88, h, gate ? c : dim);
      }
      const bool filtered = (r[0x17] >> v & 1) != 0;
      text(x, 150, filtered ? "FILTER" : "", label);
    }
    const int cutoff = (r[0x15] & 7) | r[0x16] << 3;
    std::string mode;
    if ((r[0x18] & 0x10) != 0) mode += "LP ";
    if ((r[0x18] & 0x20) != 0) mode += "BP ";
    if ((r[0x18] & 0x40) != 0) mode += "HP ";
    char b[64];
    std::snprintf(b, sizeof b, "FILTER %s CUTOFF %d RES %d   VOLUME %d", mode.empty() ? "OFF" : mode.c_str(), cutoff, r[0x17] >> 4,
                  r[0x18] & 15);
    text(12, 166, b, label);
    text(12, 180, t->name + "  " + t->author, dim);
  }

  // The player's screen, labelled: which track and how far in; per AY channel its volume (or the
  // envelope's, in its own colour), the note it plays and whether tone, noise and the envelope are
  // on; the beeper; and the song's progress when the file gives its length.
  void render() {
    if (c64_ != nullptr) {
      render_sid();
      return;
    }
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
      // centred on the screen (the panel beside it says the same in words)
      auto centred = [&](int y, std::string_view s, std::uint32_t c, int scale = 1) {
        text((kWidth - PixelFont::text_width(s) * scale) / 2, y, s, c, scale);
      };
      centred(68, "NO MUSIC LOADED", label, 2);
      centred(92, "OPEN A MUSIC FILE, OR A GAME", dim);
      centred(102, "TAPE OR DISK TO FIND ITS MUSIC", dim);
      centred(122, "AY  SID  VGM  TRACKER MODULES", dim);
      return;
    }
    const auto& song = f->songs[static_cast<std::size_t>(song_)];
    text(12, 8, "TRACK " + std::to_string(song_ + 1) + " OF " + std::to_string(song_count()), bright);
    const auto time = clock(song_frames_) + (song.length_frames > 0 ? " / " + clock(song.length_frames) : "");
    text(kWidth - 12 - PixelFont::text_width(time), 8, time, bright);
    if (bus_ == Bus::Cpc) {
      text(150, 8, "CPC", dim);
    }
    static constexpr std::array<const char*, 12> kNoteNames = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const auto note_of = [&](double hz) -> std::string {
      const int midi = static_cast<int>(std::lround(69 + 12 * std::log2(hz / 440.0)));
      return midi >= 0 && midi < 128 ? std::string(kNoteNames[static_cast<std::size_t>(midi % 12)]) + std::to_string(midi / 12 - 1)
                                     : std::string();
    };
    if (uses_sn() && !uses_ay() && !uses_saa()) {
      // the SN76489: three tones (clock / 32 period) and the noise, each an attenuation in 2 dB steps
      text(150, 8, "SN76489", dim);
      const std::array<std::uint32_t, 4> colours = {rgb(90, 160, 255), rgb(120, 220, 140), rgb(255, 150, 90),
                                                    rgb(230, 230, 120)};
      for (int ch = 0; ch < 4; ++ch) {
        const int x = 12 + ch * 74;
        const int level = 15 - sn_.attenuation(ch);
        const auto c = colours[static_cast<std::size_t>(ch)];
        text(x, 24, ch == 3 ? std::string("N") : std::to_string(ch + 1), level > 0 ? c : dim, 2);
        if (ch < 3 && level > 0) {
          const int period = sn_.period(ch) == 0 ? 1024 : sn_.period(ch);
          const auto name = note_of(static_cast<double>(sn_clock_) / (32.0 * period));
          text(x + 66 - PixelFont::text_width(name, 2), 24, name, bright, 2);
        }
        text(x, 44, "VOLUME " + std::to_string(level), label);
        box(x, 54, 66, 94, rgb(28, 33, 44));
        const int h = level * 94 / 15;
        box(x, 148 - h, 66, h, c);
        if (ch == 3) {
          const int n = sn_.period(3);
          static constexpr std::array<const char*, 4> kRates = {"/512", "/1024", "/2048", "TONE 3"};
          text(x, 154, (n & 4) != 0 ? "WHITE" : "PERIODIC", level > 0 ? bright : dim);
          text(x, 164, kRates[static_cast<std::size_t>(n & 3)], label);
        }
      }
      if (song.length_frames > 0) {
        const auto w = static_cast<int>(std::min<std::uint64_t>(song_frames_, song.length_frames) * 296 / song.length_frames);
        box(12, 186, 296, 4, rgb(40, 44, 56));
        box(12, 186, w, 4, rgb(90, 160, 255));
      }
      return;
    }
    if (uses_saa() && !uses_ay()) {
      // the SAA 1099: six channels, each a left and a right level (an envelope drives 2 and 5 when on), its
      // note from octave and offset, and whether its tone and noise are on
      const auto& q = saa_.registers();
      const bool sound_on = (q[0x1C] & 1) != 0;
      text(150, 8, "SAA 1099", dim);
      const std::array<std::uint32_t, 6> colours = {rgb(90, 160, 255), rgb(120, 220, 140), rgb(255, 150, 90),
                                                    rgb(90, 200, 230), rgb(200, 220, 110), rgb(255, 120, 160)};
      for (int ch = 0; ch < 6; ++ch) {
        const int x = 12 + ch * 50;
        const int left = q[static_cast<std::size_t>(ch)] & 0x0F, right = q[static_cast<std::size_t>(ch)] >> 4;
        const bool tone = sound_on && (q[0x14] & (1 << ch)) != 0;
        const bool noise = sound_on && (q[0x15] & (1 << ch)) != 0;
        const bool envelope = (ch == 2 || ch == 5) && (q[ch == 2 ? 0x18 : 0x19] & 0x80) != 0;
        const bool sounding = (left > 0 || right > 0) && (tone || noise);
        const auto c = colours[static_cast<std::size_t>(ch)];
        text(x, 24, std::to_string(ch + 1), sounding ? c : dim, 2);
        const int octave = (q[static_cast<std::size_t>(0x10 + ch / 2)] >> ((ch & 1) * 4)) & 0x07;
        const int offset = q[static_cast<std::size_t>(0x08 + ch)];
        if (tone && (left > 0 || right > 0)) {
          const auto name = note_of(15625.0 * (1 << octave) / (511 - offset));
          text(x + 14, 28, name, bright);  // beside its own number, clear of the next channel's
        }
        box(x, 54, 46, 94, rgb(28, 33, 44));
        const int hl = left * 94 / 15, hr = right * 94 / 15;
        box(x + 2, 148 - hl, 20, hl, envelope ? rgb(220, 120, 255) : c);
        box(x + 24, 148 - hr, 20, hr, envelope ? rgb(220, 120, 255) : c);
        text(x + 2, 44, "L", label);
        text(x + 24, 44, "R", label);
        text(x, 154, "TONE", tone ? bright : dim);
        text(x, 164, "NOISE", noise ? rgb(230, 230, 120) : dim);
        if (envelope) {
          text(x, 174, "ENV", rgb(220, 120, 255));
        }
      }
      if (song.length_frames > 0) {
        const auto w = static_cast<int>(std::min<std::uint64_t>(song_frames_, song.length_frames) * 296 / song.length_frames);
        box(12, 186, 296, 4, rgb(40, 44, 56));
        box(12, 186, w, 4, rgb(90, 160, 255));
      }
      return;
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
      saa_domain_.rebind(saa_registers_);
      chips_domain_.rebind(chips_);
      sid_domain_.rebind(sid_registers_);
      pages_read_domain_.rebind(pages_read_);
      bind_c64_ram();
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &ay_domain_, &beeper_domain_, &saa_domain_, &chips_domain_, &sid_domain_,
                      &c64_ram_domain_, &pages_read_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot != 0) {
      throw std::out_of_range("the jukebox has one media slot");
    }
    std::string error;
    Music music;
    std::string vgm_error;
    if (sid::looks_like_sid(image)) {
      std::string sid_error;
      auto tune = sid::parse_sid(image, &sid_error);
      if (!tune) {
        throw std::runtime_error(name + ": " + sid_error);
      }
      if (!c64_roms_) {
        throw std::runtime_error(name + ": SID tunes need the C64's ROMs (the Open ROMs ship with Vitrine)");
      }
      music.info.author = tune->author;
      music.info.misc = tune->released;
      for (int k = 1; k <= tune->songs; ++k) {
        ay::Song song;
        song.name = tune->songs > 1 ? tune->name + " (" + std::to_string(k) + ")" : tune->name;
        music.info.songs.push_back(std::move(song));
      }
      music.info.first_song = static_cast<std::uint8_t>(std::min(tune->start_song - 1, 255));
      music.sid = std::make_shared<const sid::SidFile>(std::move(*tune));
    } else if (const auto ext = extension_of(name); (ext == ".vgm" || ext == ".vgz") && vgm::looks_like_vgm(image)) {
      auto log = vgm::parse(image, &vgm_error);
      if (!log) {
        throw std::runtime_error(name + ": " + vgm_error);
      }
      // one song, as long as its log (a log with a loop plays its first pass, then fades into the loop)
      music.info.author = log->author;
      music.info.misc = log->game + (log->system.empty() ? "" : " (" + log->system + ")");
      ay::Song song;
      song.name = log->title.empty() ? log->game : log->title;
      song.length_frames = static_cast<std::uint16_t>(
          std::min<std::uint32_t>((log->total_samples + kVgmFrameSamples - 1) / kVgmFrameSamples, 0xFFFF));
      song.fade_frames = log->loop_at != 0 && song.length_frames != 0 ? 50 * 5 : 0;
      music.info.songs.push_back(std::move(song));
      music.vgm = std::make_shared<const vgm::File>(std::move(*log));
    } else if (auto parsed = ay::parse(image, &error)) {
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
      throw std::runtime_error(name + ": not an .ay file, a SID tune, a tracker module (.pt3, .pt2, .stc, E-Tracker) or a VGM log (.vgm, .vgz)");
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
      vgm_player_.reset();
      c64_.reset();
      bind_c64_ram();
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
  devices::Ay3891x ay2_;  // a TurboSound module's second AY
  bool ts_ = false;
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
  devices::Saa1099 saa_;
  devices::Sn76489 sn_;
  std::uint32_t sn_clock_ = 4'000'000;
  std::int64_t sn_next_ = 0;  // the next tick: log cycles x sn_clock_
  std::unique_ptr<vgm::Player> vgm_player_;    // the log's replay, while a VGM log is in
  // a SID tune's C64 (while a tune is in), its ROMs, its state at READY. (to start each song from), and how far it
  // is ahead of the jukebox's 50ths of a second (in cycles x 50)
  struct C64Roms {
    std::vector<std::uint8_t> kernal, basic, chargen;
  };
  std::optional<C64Roms> c64_roms_;
  std::unique_ptr<c64::Machine> c64_;
  std::vector<std::byte> sid_booted_;
  std::optional<std::size_t> sid_booted_for_;
  std::int64_t sid_budget_ = 0;
  std::vector<std::int16_t> sid_audio_;
  std::vector<vgm::Write> writes_ = [] {
    std::vector<vgm::Write> w;
    w.reserve(4096);
    return w;
  }();
  devices::Freeverb reverb_{static_cast<int>(kAudioSampleRate)};
  bool reverb_on_ = false;
  bool chip_logging_ = false;  // SoundChipLog (not state)
  std::vector<SoundChipLog::Write> chip_log_;
  std::vector<std::int16_t> reverbed_ = [] {  // a frame's audio, reverberated (sized ahead: run_frame doesn't allocate)
    std::vector<std::int16_t> v;
    v.reserve(8192);
    return v;
  }();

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
  // the SAA's registers as the frame ended, and which chips the music plays (bit 0 the AY, 1 the SAA)
  std::array<std::uint8_t, 32> saa_registers_{};
  ByteSpanDomain saa_domain_{"SAA registers", {}, false};
  std::array<std::uint8_t, 1> chips_{};
  ByteSpanDomain chips_domain_{"Chips", {}, false};
  std::array<std::uint8_t, 32> sid_registers_{};  // the SID's registers as last written, while a SID tune plays
  ByteSpanDomain sid_domain_{"SID registers", {}, false};
  ByteSpanDomain c64_ram_domain_{"C64 RAM", {}};  // a SID tune's C64 (empty without one)
  // which 256-byte pages of the Z80's memory the song has read since it began (1: read), for the ripper's
  // trimming of what a ripped tune keeps
  mutable std::array<std::uint8_t, 256> pages_read_{};
  ByteSpanDomain pages_read_domain_{"Pages read", {}, false};
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{{"ay", "Music", {"ay", "sid", "pt3", "pt2", "stc", "etc", "m", "sng", "cop", "vgm", "vgz"}}};
};

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) { return m->read(a); }
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }

class JukeboxFactory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"jukebox", "", "Jukebox", "Jukebox", "Vitrine contributors",
                                "Music for every chip Vitrine has: .ay and .sid files, tracker modules and VGM logs "
                                "(AY, SAA 1099, SN76489, SID).",
                                "Vitrine"};
    return kInfo;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Jukebox>(params);
  }
  // The C64's ROMs, for SID tunes (all optional: the Open ROMs ship with Vitrine)
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"c64.kernal", "C64 KERNAL", false, {{"1d503e56df85a62fee696e7618dc5b4e781df1bb", 8192, "KERNAL 901227-03", S::Ideal}}},
        {"c64.basic", "C64 BASIC V2", false, {{"79015323128650c742a3694c9429aa91f355905e", 8192, "BASIC 901226-01", S::Ideal}}},
        {"c64.chargen", "C64 character ROM", false,
         {{"adc7c31e18c7c7413d54802ef2f4193da14711aa", 4096, "Character ROM 901225-01", S::Ideal},
          {"466e399a5e994b52f6cef6019b32b9f6b504cd14", 4096, "MEGA65 Open ROMs character set", S::Acceptable}}},
        {"c64.openroms_kernal", "MEGA65 Open ROMs KERNAL", false,
         {{"2ecf1bf1553bf77ba8a007a18a1a7c291d215b33", 8192, "Open ROMs KERNAL (generic)", S::Acceptable}}},
        {"c64.openroms_basic", "MEGA65 Open ROMs BASIC", false,
         {{"4468852d4fde3394ca750f45d1c83914e218dac5", 8192, "Open ROMs BASIC (generic)", S::Acceptable}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return {{"Next Track", "Right, Pad1 Right"}, {"Previous Track", "Left, Pad1 Left"}};
  }
};

} // namespace

const emu::CoreFactory& jukebox_factory() {
  static const JukeboxFactory factory;
  return factory;
}

} // namespace vitrine::cores
