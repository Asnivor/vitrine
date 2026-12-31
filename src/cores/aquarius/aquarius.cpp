// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders: Nathan Woods, Nigel Barnes
// Derived from: MAME @ db241df3f0
//               src/mame/mattel/aquarius.cpp, aquarius.h and aquarius_v.cpp (the memory map and its CP/M
// swap, the ports, the keyboard matrix, the character and colour RAM, the display's 44 x 29 tiles and border) and
// src/devices/bus/aquarius/{slot,rom,ram,mini}.cpp (the cartridge port, the ROM and RAM cartridges, the Mini
// Expander's AY-3-8910 and the hand controllers' input masks)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// The Mattel Aquarius, Vitrine's own. Written from the Aquarius manuals in the reference set and MAME's aquarius
// driver for the items listed above. The TEA1002 palette lives in devices/video/tea1002; the .caq cassette format
// is in caq.cpp. See docs/aquarius.md.
//
// The machine: a Z80 at 3.579545 MHz (7.15909 MHz / 2); 12K of system ROM (the 8K BASIC plus, on the Aquarius II,
// its 4K extension); 2K of user RAM at &3800; 1K of character RAM at &3000 and 1K of colour RAM at &3400; a 40 x 25
// character display whose 44 x 29 tile picture has a border of the first character cell; and the expansion bus:
// RAM cartridges at &4000-&BFFF, ROM cartridges at &C000-&FFFF, both through the software scrambler on port &FF.
// Port &FC bit 0 is the speaker and the cassette output (one pin); port &FD bit 0 reads the vertical sync and, on a
// write, swaps the lower 16K with the upper 16K for CP/M; port &FE is the printer. The 3.579545 MHz / 2 AY-3-8910
// of the Mini Expander is on ports &F6 (data) and &F7 (register), and its own two cartridge slots hold the ROM and
// RAM cartridges.

#include "cores/aquarius/aquarius.h"

#include "common/hash.h"
#include "cores/aquarius/caq.h"
#include "cores/aquarius/keyboard.h"
#include "devices/storage/quickdisk/quickdisk.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tea1002/tea1002.h"
#include "devices/video/tv_decoder/tv_decoder.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using devices::Ay3891x;
using devices::StereoSynth;
using devices::TapeBlock;
using devices::TapeDeck;

// ---- clocks and the television ----
constexpr std::int64_t kCrystalHz = 7'159'090; // the Aquarius's crystal
constexpr int kCpuHz = 3'579'545;              // the crystal / 2
constexpr double kCpuHzExact = 3'579'545.0;
constexpr int kDotsPerCpuCycle = 2;                             // the video dot clock is the crystal
constexpr int kDotsPerLine = 458;                               // MAME's raw parameters
constexpr int kCyclesPerLine = kDotsPerLine / kDotsPerCpuCycle; // 229, a whole number of CPU cycles
constexpr int kLinesNtsc = 262;
constexpr int kLinesPal = 312;
constexpr int kVsyncFirstLine = 16; // MAME's window: 16..215
constexpr int kVsyncLastLine = 215;

// ---- the display ----
constexpr int kScreenColumns = 40;
constexpr int kTileColumns = 44;                // two border tiles at each side
constexpr int kTileRows = 29;                   // two at the top and bottom
constexpr int kPictureWidth = kTileColumns * 8; // 352
constexpr int kPictureHeight = kTileRows * 8;   // 232

// ---- the AY-3-8910 of the Mini Expander ----
constexpr int kAyHz = 1'789'773; // the crystal / 4 (1,789,772.5)

enum class Model { Ntsc, Pal, Aquarius2 };

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine: the Aquarius in its NTSC (60 Hz) or PAL (50 Hz) version, or the Aquarius II "
               "(Radofin's 1984 machine with 20K of RAM, a typewriter keyboard and an extended BASIC ROM).",
               "NTSC", {{"NTSC", "Aquarius (NTSC)"}, {"PAL", "Aquarius (PAL)"}, {"II", "Aquarius II"}});
    s.add_enum("ram_cart", "RAM cartridge",
               "The RAM cartridge in the Mini Expander's second slot: none, or 4K, 16K or 32K at &4000-&BFFF. "
               "The Mini Expander's default in MAME is a 16K cartridge, and most cartridge software uses it.",
               "16K", {{"None", "None"}, {"4K", "4K"}, {"16K", "16K"}, {"32K", "32K"}});
    s.add_bool("mini_expander", "Mini Expander",
               "The Mini Expander: its AY-3-8910 sound chip (ports &F6/&F7), its two hand controllers and its two "
               "cartridge slots (the ROM cartridge in the first, the RAM cartridge in the second).",
               true);
    s.add_bool("quick_disk", "Quick Disk",
               "Radofin's Quick Disk cartridge: AQ-DOS in the cartridge port and two Mitsumi 2.8\" Quick Disk "
               "drives (a Z80 SIO each, at ports &E4-&E7 and &E8-&EB). AQ-DOS adds DIR, INIT, SAVE, LOAD, KILL, "
               "WRITE and DISKCOPY; it takes the place of a ROM cartridge.",
               false);
    s.add_bool("accelerate_loaders", "Accelerate CLOAD",
               "While the BASIC ROM waits for the cassette signal's next edge, the tape is moved on to just before "
               "it: every bit is still read from the signal, in a fraction of the time. Off, a tape loads in real "
               "time, as on the machine.",
               true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("speaker_volume", "Speaker volume", "The volume of the Aquarius's one-bit speaker.", 75, 0, 100);
    s.add_int("ay_volume", "AY volume", "The volume of the Mini Expander's AY-3-8910.", 75, 0, 100);
    s.add_enum("signal", "Picture",
               "How the TEA1002's fixed palette reaches the screen: clean, or through the television decoder.", "Clean",
               {{"Clean", "Clean"}, {"Composite", "Composite"}});
    return s;
  }();
  return schema;
}

Model model_of(const std::string& value) {
  return value == "PAL" ? Model::Pal : value == "II" ? Model::Aquarius2 : Model::Ntsc;
}

class Aquarius;

struct Link {
  Aquarius* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

// The machine, its buses and its services. Time is CPU cycles from the start of the run (frame_base_ carries the
// frames before this one); the video is composed from the character and colour RAM at the end of each frame, as
// MAME's screen_update does, and every sound source adds its level changes to the shared StereoSynth.
class Aquarius final : public Core,
                       private MemoryDomains,
                       private MediaBay,
                       private OnScreenKeyboard,
                       private DriveLight,
                       private DriveActivity,
                       private TapeDeckStatus,
                       private Debuggable,
                       private Disassembler,
                       private Tracer,
                       private ExecHooks {
  friend struct Link;

public:
  explicit Aquarius(const CoreCreateParams& params) : cpu_(Link{this}), controller_def_("Aquarius") {
    const auto& sync = params.sync_settings;
    model_ = model_of(sync.get_string("model"));
    pal_ = model_ == Model::Pal;
    lines_ = pal_ ? kLinesPal : kLinesNtsc;
    frame_cycles_ = kCyclesPerLine * lines_;
    mini_ = sync.get_bool("mini_expander");
    accelerate_ = sync.get_bool("accelerate_loaders");
    quick_disk_ = sync.get_bool("quick_disk");

    const auto get = [&](const char* id, std::size_t size, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom || rom->size() != size) {
        throw std::runtime_error(std::string("The Aquarius needs its ") + what + " (" + id +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    system_rom_.assign(0x3000, 0x00);
    char_rom_ = get("aquarius.char", 0x800, "2K character ROM");
    if (model_ == Model::Aquarius2) {
      const auto basic = get("aquarius.rom_s2", 0x2000, "S2 system ROM");
      const auto extension = get("aquarius.aq2_2", 0x1000, "Aquarius II extension ROM");
      std::copy(basic.begin(), basic.end(), system_rom_.begin());
      std::copy(extension.begin(), extension.end(), system_rom_.begin() + 0x2000);
    } else {
      const auto basic = get("aquarius.rom", 0x2000, "8K system ROM");
      std::copy(basic.begin(), basic.end(), system_rom_.begin());
    }

    if (quick_disk_) {
      aqdos_ = get("aquarius.aqdos", 0x2000, "Quick Disk's AQ-DOS ROM");
    }

    const std::string ram_size = sync.get_string("ram_cart");
    const std::size_t ram_bytes = ram_size == "4K"    ? 0x1000
                                  : ram_size == "16K" ? 0x4000
                                  : ram_size == "32K" ? 0x8000
                                                      : 0;
    ram_cart_.assign(ram_bytes, 0x00);

    basic_ram_.fill(0x00);
    video_ram_.fill(0x00);
    color_ram_.fill(0x00);
    const auto picture_size = static_cast<std::size_t>(kPictureWidth) * kPictureHeight;
    frame_.assign(picture_size, devices::tea1002_palette()[0]);
    picture_colours_.assign(picture_size, 0);
    sig_y_.assign(picture_size, 0.0f);
    sig_u_.assign(picture_size, 0.0f);
    sig_v_.assign(picture_size, 0.0f);
    decoded_.assign(picture_size, 0xFF000000u);

    // The cartridge's key: the system ROM finds the cartridge's header at &E011, computes the XOR pattern and
    // writes it to port &FF before jumping to &E010. The board's scrambler is the same for the RAM cartridge.
    find_caq_loader();

    // The keyboard: the matrix's 48 keys, then the console controls.
    for (std::size_t row = 0; row < aquarius::kMatrix.size(); ++row) {
      for (std::size_t bit = 0; bit < aquarius::kMatrix[row].size(); ++bit) {
        key_index_[row][bit] = controller_def_.add_button(aquarius::kMatrix[row][bit], "Keyboard");
      }
    }
    btn_rst_ = controller_def_.add_button("RST", "Keyboard");
    if (mini_) {
      for (std::size_t p = 0; p < 2; ++p) {
        const auto player = std::to_string(p + 1);
        const auto group = "Hand Controller " + player;
        for (const char* direction : {"Up", "Down", "Left", "Right"}) {
          pad_index_[p][pad_direction(direction)] = controller_def_.add_button("P" + player + " " + direction, group);
        }
        for (int b = 0; b < 6; ++b) {
          pad_index_[p][4 + static_cast<std::size_t>(b)] =
              controller_def_.add_button("P" + player + " Button " + std::to_string(b + 1), group);
        }
        pad_index_[p][10] = controller_def_.add_axis("P" + player + " Horizontal", {-127, 127, 0}, group);
        pad_index_[p][11] = controller_def_.add_axis("P" + player + " Vertical", {-127, 127, 0}, group);
      }
    }
    for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    media_slots_.push_back({"cartridge", "Cartridge", {"bin", "rom"}});
    media_slots_.push_back({"tape", "Tape", {"caq", "wav", "csw"}});
    if (quick_disk_) {
      media_slots_.push_back({"quick_disk_1", "Quick Disk 1", {"qd", "qdf", "mzq"}});
      media_slots_.push_back({"quick_disk_2", "Quick Disk 2", {"qd", "qdf", "mzq"}});
    }

    psg_.set_variant(Ay3891x::Variant::AY_3_8910);
    psg_.init_variable(kAyHz, kCpuHz);
    psg_.set_pan(Ay3891x::Pan::Mono);
    psg_.port_a_input = [this] { return pad_code(0); };
    psg_.port_b_input = [this] { return pad_code(1); };
    synth_.set_rates(kCpuHzExact, kAudioSampleRate);

    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(btn_power_);
    const bool reset = input.pressed(btn_reset_) || input.pressed(btn_rst_);
    if (power && !power_held_) {
      power_on();
    } else if (reset && !reset_held_) {
      reset_machine();
    }
    power_held_ = power;
    reset_held_ = reset;
    for (std::size_t b = 0; b < tape_buttons_.size(); ++b) {
      const bool down = input.pressed(tape_buttons_[b]);
      if (down && !tape_held_[b]) {
        tape_button(static_cast<int>(b));
      }
      tape_held_[b] = down;
    }
    read_controls(input);
    polled_ = false;

    if (reset_held_) {
      // The RST key pulls the CPU's /RESET low: it waits, and the rest of the machine runs on.
      cpu_.TotalExecutedCycles = frame_cycles_;
    } else {
      while (cpu_.TotalExecutedCycles < frame_cycles_) {
        cpu_.ExecuteOne();
      }
    }

    if (flags.render_video) {
      render_picture();
      if (composite_) {
        decode_composite();
      }
    }
    if (quick_disk_) {
      for (auto& qd : qd_) {
        qd.advance(now());
      }
    }
    psg_.end_frame(synth_, static_cast<int>(frame_cycles_));
    audio_ = synth_.end_frame(static_cast<std::uint32_t>(frame_cycles_));
    if (!flags.render_audio) {
      audio_ = {};
    }
    cpu_.TotalExecutedCycles -= frame_cycles_;
    frame_base_ += frame_cycles_;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(frame_cycles_)};
  }

  [[nodiscard]] VideoView video() const override {
    // The picture is 352 x 232 dots. A TV shows the full 458 x 262 (NTSC) or 458 x 312 (PAL) raster in 4:3, so a
    // dot is 0.763 as wide as it is high at 60 Hz and 0.908 at 50 Hz: the picture is 352 x 304 NTSC, 352 x 256 PAL.
    const auto& picture = composite_ ? decoded_ : frame_;
    return {picture.data(), kPictureWidth, kPictureHeight, kPictureWidth, kPictureWidth, pal_ ? 256 : 304};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCrystalHz),
                    static_cast<std::uint64_t>(kDotsPerLine) * static_cast<std::uint64_t>(lines_)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    speaker_amp_ = static_cast<int>(s.get_int("speaker_volume")) * 40;
    psg_.set_volume(static_cast<int>(s.get_int("ay_volume")));
    composite_ = s.get_string("signal") == "Composite";
    devices::TvDecoder::Params p;
    p.standard = pal_ ? devices::TvDecoder::Standard::Pal : devices::TvDecoder::Standard::Ntsc;
    p.input = devices::TvDecoder::Input::Composite;
    p.subcarrier_num = pal_ ? 79 : 1; // 4.43 MHz in dots of 5.5 MHz
    p.subcarrier_den = pal_ ? 98 : 2;
    p.pixel_hz = pal_ ? 5'500'000.0 : 7'159'090.0;
    p.luma_hz = pal_ ? 3'000'000.0 : 2'800'000.0;
    p.chroma_hz = pal_ ? 800'000.0 : 900'000.0;
    p.delay_line = pal_;
    p.chroma_scale = 1.0f;
    decoder_.set_params(p);
    if (composite_) {
      decode_composite();
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("aquarius", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 1, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("swapped", swapped_);
        ar.sync("scrambler", scrambler_);
        ar.sync("speaker", speaker_);
        ar.sync("speaker_amp", speaker_amp_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("matrix", std::span(matrix_));
        ar.sync_array("pad", std::span(pad_));
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("basic_ram", std::span(basic_ram_));
        ar.sync_array("video_ram", std::span(video_ram_));
        ar.sync_array("color_ram", std::span(color_ram_));
        ar.sync_vector("ram_cart", ram_cart_);
      });
      ar.section("cartridge", 1, [&] {
        carts_.sync_state(ar, "aquarius/cartridge");
        if (ar.is_reading()) {
          load_cartridge();
        }
      });
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "aquarius/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      if (quick_disk_) {
        ar.section("quick_disk", 1, [&] {
          for (std::size_t d = 0; d < qd_.size(); ++d) {
            disks_[d].sync_state(ar, d == 0 ? "aquarius/quick_disk_1" : "aquarius/quick_disk_2");
            if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
              load_disk(d);
            }
            qd_[d].sync_state(ar);
          }
        });
      }
      cpu_.sync_state(ar);
      psg_.sync_state(ar);
      synth_.sync_state(ar);
    });
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    if (!swapped_) {
      if (a < 0x3000) {
        return system_rom_[a];
      }
      if (a < 0x3400) {
        return video_ram_[a - 0x3000];
      }
      if (a < 0x3800) {
        return color_ram_[a - 0x3400];
      }
      if (a < 0x4000) {
        return basic_ram_[a - 0x3800];
      }
      if (a < 0xC000) {
        return static_cast<std::uint8_t>(expansion_read(a - 0x4000) ^ scrambler_);
      }
      return static_cast<std::uint8_t>(expansion_ce_read(a - 0xC000) ^ scrambler_);
    }
    // CP/M: the cartridge at the bottom, the system ROM at the top, the video and RAM at &F000.
    if (a < 0x4000) {
      return static_cast<std::uint8_t>(expansion_ce_read(a) ^ scrambler_);
    }
    if (a < 0xC000) {
      return static_cast<std::uint8_t>(expansion_read(a - 0x4000) ^ scrambler_);
    }
    if (a < 0xF000) {
      return system_rom_[a - 0xC000];
    }
    if (a < 0xF400) {
      return video_ram_[a - 0xF000];
    }
    if (a < 0xF800) {
      return color_ram_[a - 0xF400];
    }
    return basic_ram_[a - 0xF800];
  }

  [[nodiscard]] std::uint8_t expansion_read(std::size_t offset) const {
    if (offset < ram_cart_.size()) {
      return ram_cart_[offset];
    }
    return 0xFF;
  }
  [[nodiscard]] std::uint8_t expansion_ce_read(std::size_t offset) const {
    if (quick_disk_) {
      return aqdos_[offset & 0x1FFF];  // the Quick Disk cartridge's AQ-DOS, 8K, mirrored over &C000-&FFFF
    }
    if (!cart_rom_.empty()) {
      return cart_rom_[offset & (cart_rom_.size() - 1)];
    }
    return 0xFF;
  }

  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true); // (the debugger's Write watchpoints)
    }
    if (!swapped_) {
      if (a < 0x3000) {
        return; // the system ROM
      }
      if (a < 0x3400) {
        video_ram_[a - 0x3000] = v;
        return;
      }
      if (a < 0x3800) {
        color_ram_[a - 0x3400] = v;
        return;
      }
      if (a < 0x4000) {
        basic_ram_[a - 0x3800] = v;
        return;
      }
      if (a < 0xC000) {
        expansion_write(a - 0x4000, static_cast<std::uint8_t>(v ^ scrambler_));
        return;
      }
      expansion_ce_write(a - 0xC000, static_cast<std::uint8_t>(v ^ scrambler_));
      return;
    }
    if (a < 0x4000) {
      expansion_ce_write(a, static_cast<std::uint8_t>(v ^ scrambler_));
    } else if (a < 0xC000) {
      expansion_write(a - 0x4000, static_cast<std::uint8_t>(v ^ scrambler_));
    } else if (a < 0xF000) {
      return; // the system ROM
    } else if (a < 0xF400) {
      video_ram_[a - 0xF000] = v;
    } else if (a < 0xF800) {
      color_ram_[a - 0xF400] = v;
    } else {
      basic_ram_[a - 0xF800] = v;
    }
  }

  void expansion_write(std::size_t offset, std::uint8_t v) {
    if (offset < ram_cart_.size()) {
      ram_cart_[offset] = v;
    }
  }
  void expansion_ce_write(std::size_t, std::uint8_t) {} // a ROM cartridge ignores writes

  // ---- the ports ----

  std::uint8_t in(std::uint16_t port) {
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    switch (low) {
    case 0xFC: // the cassette input (the same pin as the speaker: its level)
      return deck_.ear_bit(now()) ? 0x01 : 0x00;
    case 0xFD: // the vertical sync
      return vsync() ? 0x01 : 0x00;
    case 0xFE: // the printer's clear to send: ready
      return 0x01;
    case 0xFF: { // the keyboard matrix, the column selected by A15-A8
      polled_ = true;
      std::uint8_t result = 0xFF;
      for (std::size_t row = 0; row < matrix_.size(); ++row) {
        if ((port & (0x0100u << row)) == 0) {
          result = static_cast<std::uint8_t>(result & matrix_[row]);
        }
      }
      return result;
    }
    case 0xF6: // the Mini Expander's AY-3-8910
      return mini_ ? static_cast<std::uint8_t>(psg_.read()) : 0xFF;
    case 0xE4: // the Quick Disk cartridge's SIOs: drive 1 at &E4-&E7, drive 2 at &E8-&EB (A data, B data, A
    case 0xE5: // control, B control). See devices/storage/quickdisk.
    case 0xE6:
    case 0xE7:
    case 0xE8:
    case 0xE9:
    case 0xEA:
    case 0xEB:
      return quick_disk_ ? qd_[(low - 0xE4) / 4].read((low - 0xE4) & 3, now()) : 0xFF;
    default:
      return 0xFF;
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    switch (port & 0xFF) {
    case 0xFC: { // the speaker and the cassette output share bit 0
      const bool level = (v & 1) != 0;
      if (level != speaker_) {
        speaker_ = level;
        const int delta = level ? speaker_amp_ : -speaker_amp_;
        synth_.add_delta(static_cast<std::uint32_t>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0)), delta, delta);
      }
      deck_.record_level(level, now());
      return;
    }
    case 0xFD: // the memory map's swap (CP/M)
      swapped_ = (v & 1) != 0;
      return;
    case 0xFE: // the printer's serial output (the thermal printer is out of scope)
      return;
    case 0xFF: // the software scrambler's key
      scrambler_ = v;
      return;
    case 0xF6: // the AY's data
      if (mini_) {
        psg_.update(synth_, static_cast<int>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0)));
        psg_.write(v);
      }
      return;
    case 0xF7: // the AY's register
      if (mini_) {
        psg_.select_register(v & 0x0F);
      }
      return;
    case 0xE4: // the Quick Disk cartridge's SIOs (see in())
    case 0xE5:
    case 0xE6:
    case 0xE7:
    case 0xE8:
    case 0xE9:
    case 0xEA:
    case 0xEB:
      if (quick_disk_) {
        const int low = port & 0xFF;
        qd_[static_cast<std::size_t>((low - 0xE4) / 4)].write((low - 0xE4) & 3, v, now());
      }
      return;
    default:
      return;
    }
  }

  [[nodiscard]] bool vsync() const {
    const auto line = static_cast<int>((cpu_.TotalExecutedCycles / kCyclesPerLine) % lines_);
    return line >= kVsyncFirstLine && line <= kVsyncLastLine;
  }

  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains:
      return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay:
      return static_cast<MediaBay*>(this);
    case ServiceId::OnScreenKeyboard:
      return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::DriveLight:
      return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity:
      return quick_disk_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::TapeDeck:
      return static_cast<TapeDeckStatus*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    default:
      return nullptr;
    }
  }

private:
  // ---- the picture ----
  //
  // MAME's tilemap: 44 x 29 tiles of 8 x 8. The first two and last two tile rows and columns show the first
  // character cell (its character and its colour); the 40 x 25 in the middle show &3000/&3400. A colour byte is
  // foreground in its high nibble and background in its low one, and a set bit of the character ROM is foreground.
  void decode_composite() {
    std::array<std::array<float, 3>, 16> yuv{};
    const auto& palette = devices::tea1002_palette();
    for (int i = 0; i < 16; ++i) {
      const auto signal = devices::tea1002_signal(palette[static_cast<std::size_t>(i)]);
      // so that plain areas come out in the machine's colours: the PAL set's scale, and for NTSC the set's tint and
      // colour turned to undo its own mix of the two (R - Y = 1.54 V - 0.62 U, B - Y = 2.0 U)
      const float u = pal_ ? 0.493111f * signal.b_y / 1.772f : signal.b_y / 2.0f;
      const float v = pal_ ? 0.877283f * signal.r_y / 1.402f : (signal.r_y + 0.62f * u) / 1.54f;
      yuv[static_cast<std::size_t>(i)] = {signal.y, u, v};
    }
    const auto n = static_cast<std::size_t>(kPictureWidth) * kPictureHeight;
    for (std::size_t i = 0; i < n; ++i) {
      const auto& v = yuv[picture_colours_[i] & 0x0Fu];
      sig_y_[i] = v[0];
      sig_u_[i] = v[1];
      sig_v_[i] = v[2];
    }
    const auto& p = decoder_.params();
    const double ratio = static_cast<double>(p.subcarrier_num) / p.subcarrier_den;
    const double per_line = std::fmod(static_cast<double>(kDotsPerLine) * ratio, 1.0);
    const double phase0 = pal_ ? std::fmod(static_cast<double>(counters_.frame) * ratio, 1.0) : 0.0;
    decoder_.decode(sig_y_.data(), sig_u_.data(), sig_v_.data(), kPictureWidth, kPictureHeight, kPictureWidth, phase0,
                    per_line, (counters_.frame & 1) != 0, decoded_.data(), kPictureWidth);
  }

  void render_picture() {
    const auto& palette = devices::tea1002_palette();
    const std::uint8_t border_code = video_ram_[0];
    const std::uint8_t border_color = color_ram_[0];
    for (int tile_y = 0; tile_y < kTileRows; ++tile_y) {
      for (int tile_x = 0; tile_x < kTileColumns; ++tile_x) {
        std::uint8_t code;
        std::uint8_t color;
        const bool border = tile_y < 2 || tile_y >= kTileRows - 2 || tile_x < 2 || tile_x >= kTileColumns - 2;
        if (border) {
          code = border_code;
          color = border_color;
        } else {
          const auto cell = static_cast<std::size_t>((tile_y - 2) * kScreenColumns + (tile_x - 2));
          code = video_ram_[cell];
          color = color_ram_[cell];
        }
        const std::uint32_t foreground = palette[(color >> 4) & 0x0F];
        const std::uint32_t background = palette[color & 0x0F];
        const std::uint8_t* glyph = char_rom_.data() + static_cast<std::size_t>(code) * 8;
        for (int y = 0; y < 8; ++y) {
          const std::uint8_t bits = glyph[y];
          std::uint32_t* out = frame_.data() + static_cast<std::size_t>(tile_y * 8 + y) * kPictureWidth +
                               static_cast<std::size_t>(tile_x * 8);
          std::uint8_t* colour_out = picture_colours_.data() +
                                     static_cast<std::size_t>(tile_y * 8 + y) * kPictureWidth +
                                     static_cast<std::size_t>(tile_x * 8);
          for (int x = 0; x < 8; ++x) {
            const bool lit = (bits & (0x80u >> x)) != 0;
            out[x] = lit ? foreground : background;
            colour_out[x] =
                lit ? static_cast<std::uint8_t>((color >> 4) & 0x0Fu) : static_cast<std::uint8_t>(color & 0x0Fu);
          }
        }
      }
    }
  }

  // ---- input ----

  static std::size_t pad_direction(std::string_view name) {
    return name == "Up" ? 0 : name == "Down" ? 1 : name == "Left" ? 2 : 3;
  }

  // MAME's MINI input masks: active low, the disc on bits 0-3 (down, right, up, left) and the six buttons as the
  // hand controller's matrix encodes them. A diagonal is two direction bits at once.
  static constexpr std::array<std::uint8_t, 4> kPadDirections = {0xFB, 0xFE, 0xF7, 0xFD}; // up, down, left, right
  static constexpr std::array<std::uint8_t, 6> kPadButtons = {0xBF, 0x7B, 0x5F, 0xDF, 0x7D, 0x7E};
  // The disc's sixteen places, clockwise from the right: the lines of the Intellivision's disc, grounded.
  static constexpr std::array<std::uint8_t, 16> kPadDisc = {0xFD, 0xED, 0xEC, 0xFC, 0xFE, 0xEE, 0xE6, 0xF6,
                                                            0xF7, 0xE7, 0xE3, 0xF3, 0xFB, 0xEB, 0xE9, 0xF9};

  static int disc_direction(std::int32_t right, std::int32_t down) {
    constexpr std::array<std::int64_t, 4> kTurns = {199, 668, 1497, 5027};
    constexpr int kDirections = 16;
    constexpr int kHalf = kDirections / 2;
    const std::int64_t across = 1000 * std::int64_t{std::abs(right)};
    const std::int64_t along = std::abs(down);
    int turned = 0;
    for (const std::int64_t turn : kTurns) {
      turned += across > turn * along ? 1 : 0;
    }
    int direction;
    if (right >= 0) {
      direction = down < 0 ? turned : kHalf - turned;
    } else {
      direction = down < 0 ? (kDirections - turned) % kDirections : kHalf + turned;
    }
    return (direction - 4 + kDirections) % kDirections;
  }

  [[nodiscard]] std::uint8_t pad_code(std::size_t player) {
    polled_ = true; // the hand controllers are read through the AY's ports
    return pad_[player];
  }

  void read_controls(const InputFrame& input) {
    for (std::size_t row = 0; row < matrix_.size(); ++row) {
      std::uint8_t bits = 0xFF;
      for (std::size_t bit = 0; bit < 6; ++bit) {
        if (input.pressed(key_index_[row][bit])) {
          bits = static_cast<std::uint8_t>(bits & ~(1u << bit));
        }
      }
      matrix_[row] = bits;
    }
    if (mini_) {
      for (std::size_t p = 0; p < 2; ++p) {
        std::uint8_t code = 0xFF;
        bool direction_pressed = false;
        for (std::size_t direction = 0; direction < 4; ++direction) {
          if (input.pressed(pad_index_[p][direction])) {
            code = static_cast<std::uint8_t>(code & kPadDirections[direction]);
            direction_pressed = true;
          }
        }
        for (std::size_t b = 0; b < 6; ++b) {
          if (input.pressed(pad_index_[p][4 + b])) {
            code = static_cast<std::uint8_t>(code & kPadButtons[b]);
          }
        }
        if (!direction_pressed) {
          const int right = input.pressed(pad_index_[p][3])
                                ? 127
                                : input.pressed(pad_index_[p][2]) ? -127 : std::clamp(input.axis(pad_index_[p][10]), -127, 127);
          const int down = input.pressed(pad_index_[p][1])
                               ? 127
                               : input.pressed(pad_index_[p][0]) ? -127 : std::clamp(input.axis(pad_index_[p][11]), -127, 127);
          if (right * right + down * down >= 40 * 40) {
            code = kPadDisc[static_cast<std::size_t>(disc_direction(right, down))];
          }
        }
        pad_[p] = code;
      }
    } else {
      pad_.fill(0xFF);
    }
  }

  // ---- power and reset ----

  void power_on() {
    std::fill(basic_ram_.begin(), basic_ram_.end(), std::uint8_t{0x00});
    std::fill(video_ram_.begin(), video_ram_.end(), std::uint8_t{0x00});
    std::fill(color_ram_.begin(), color_ram_.end(), std::uint8_t{0x00});
    std::fill(ram_cart_.begin(), ram_cart_.end(), std::uint8_t{0x00});
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    cpu_.FlagI = false;
    psg_.reset();
    synth_.clear();
    speaker_ = false;
    for (auto& qd : qd_) {
      qd.reset();
    }
    reset_machine();
    counters_ = {};
    render_picture();
  }

  void reset_machine() {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    swapped_ = false;
    scrambler_ = 0;
    matrix_.fill(0xFF);
    pad_.fill(0xFF);
    deck_.set_ear_level(false);
  }

  // ---- the tape ----

  struct TapeLink final : devices::TapeHost {
    Aquarius* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };

  void tape_button(int b) {
    switch (b) {
    case 0:
      deck_.play();
      break;
    case 1:
      deck_.stop();
      break;
    case 2:
      deck_.rewind();
      break;
    case 3:
      deck_.skip_block(true);
      break;
    case 4:
      deck_.skip_block(false);
      break;
    case 5:
      deck_.record();
      break;
    default:
      break;
    }
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    const auto* entry = tapes_.current_entry();
    deck_.eject();
    if (entry != nullptr) {
      deck_.load(entry->value);
    }
  }

  // The BASIC ROM's CLOAD bit reader: EXX; LD C,&FC; then a byte's eight bits, each timed by two loops around
  // IN A,(C). The signature is the same in the S1 and S2 ROMs (found by its bytes, at &1B62).
  static constexpr std::array<std::uint8_t, 27> kTapeReader = {0xED, 0x78, 0x1F, 0x38, 0xFB, 0xED, 0x78, 0x1F, 0x30,
                                                               0xFB, 0xAF, 0x3C, 0xED, 0x40, 0xCB, 0x18, 0x38, 0xF9,
                                                               0x3C, 0xED, 0x40, 0xCB, 0x18, 0x30, 0xF9, 0xFE, 0x49};

  void find_caq_loader() {
    for (std::size_t i = 0; i + kTapeReader.size() <= system_rom_.size(); ++i) {
      if (std::equal(kTapeReader.begin(), kTapeReader.end(), system_rom_.begin() + static_cast<std::ptrdiff_t>(i))) {
        tape_reader_ = static_cast<int>(i);
        return;
      }
    }
    tape_reader_ = -1;
  }

  // The two wait loops and the two counting loops of the reader. Each pass is 28 or 36 CPU cycles. Skipping
  // passes moves the tape on without spending the time, so the next pass sees the signal's edge where it would
  // have: the bit's count (A) is the same as a real-time load's.
  static constexpr int kWaitPass = 28, kCountPass = 36, kCountMargin = 2;

  void skip_wait_loop() {
    const auto to_edge = deck_.cycles_to_next_edge(now());
    if (to_edge <= 0) {
      return;
    }
    const auto passes = to_edge / kWaitPass;
    if (passes > 1) {
      deck_.advance(now(), passes * kWaitPass);
    }
  }

  void skip_count_loop(bool high_phase) {
    if (deck_.ear_bit(now()) != high_phase) {
      return;
    }
    const auto to_edge = deck_.cycles_to_next_edge(now());
    if (to_edge <= 0) {
      return;
    }
    auto passes = std::min<std::int64_t>(to_edge / kCountPass - kCountMargin, 255);
    if (passes <= 0) {
      return;
    }
    auto& a = cpu_.Regs[Cpu::A];
    if (a + passes > 0xFF) {
      passes = 0xFF - a;
    }
    if (passes <= 0) {
      return;
    }
    a = static_cast<std::uint16_t>(a + passes);
    deck_.advance(now(), passes * kCountPass);
  }

  void accelerate(std::uint16_t a) {
    if (!accelerate_ || tape_reader_ < 0 || !deck_.playing()) {
      return;
    }
    const auto base = static_cast<std::uint16_t>(tape_reader_);
    if (a == base) {
      if (deck_.ear_bit(now())) { // it waits while the input is high
        skip_wait_loop();
      }
    } else if (a == base + 5) {
      if (!deck_.ear_bit(now())) { // and here while it is low
        skip_wait_loop();
      }
    } else if (a == base + 11) {
      skip_count_loop(true);
    } else if (a == base + 18) {
      skip_count_loop(false);
    }
  }

  // ---- MediaBay ----

  static constexpr std::size_t kCartridgeSlot = 0, kTapeSlot = 1, kFirstDiskSlot = 2;

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot == kCartridgeSlot) {
      if (image.size() != 0x1000 && image.size() != 0x2000 && image.size() != 0x4000) {
        throw std::runtime_error("An Aquarius cartridge is 4K, 8K or 16K (this file is " +
                                 std::to_string(image.size()) + " bytes).");
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index = carts_.add(std::move(name), hash, std::move(image));
      if (!carts_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (const auto drive = disk_drive(slot)) {
      auto parsed = devices::read_quick_disk(image, extension_of(name));
      if (!parsed) {
        throw std::runtime_error("Not a Quick Disk image (.qd, .qdf or .mzq): " + name);
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index = disks_[*drive].add(std::move(name), hash, std::move(*parsed));
      if (!disks_[*drive].current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("no such slot on this Aquarius");
    }
    std::vector<TapeBlock> blocks;
    try {
      blocks = is_caq(name) ? aquarius::read_caq(image, name) : devices::read_tape(image);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }

  static bool is_caq(const std::string& name) {
    auto lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return lower.size() >= 4 && lower.compare(lower.size() - 4, 4, ".caq") == 0;
  }

  // The Quick Disk drives' slots follow the tape's when the cartridge is fitted.
  [[nodiscard]] std::optional<std::size_t> disk_drive(std::size_t slot) const {
    if (quick_disk_ && slot >= kFirstDiskSlot && slot < kFirstDiskSlot + qd_.size()) {
      return slot - kFirstDiskSlot;
    }
    return std::nullopt;
  }

  static std::string extension_of(const std::string& name) {
    const auto dot = name.find_last_of('.');
    return dot == std::string::npos ? std::string() : name.substr(dot + 1);
  }

  void load_disk(std::size_t drive) {
    const auto* entry = disks_[drive].current_entry();
    if (entry != nullptr) {
      qd_[drive].drive().insert(entry->value);
    } else {
      qd_[drive].drive().eject();
    }
    in_drive_[drive] = disks_[drive].current();
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (const auto drive = disk_drive(slot)) {
      disks_[*drive].set_current(index);
      load_disk(*drive);
      return;
    }
    if (slot == kCartridgeSlot) {
      carts_.set_current(index);
      load_cartridge();
      reset_machine();
      return;
    }
    if (slot == kTapeSlot) {
      tapes_.set_current(index);
      load_tape();
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (const auto drive = disk_drive(slot)) {
      if (disks_[*drive].current() == index) {
        select(slot, std::nullopt);
      }
      disks_[*drive].remove(index);
      in_drive_[*drive] = disks_[*drive].current();
      return;
    }
    if (slot == kCartridgeSlot) {
      if (carts_.current() == index) {
        select(slot, std::nullopt);
      }
      carts_.remove(index);
      return;
    }
    if (slot == kTapeSlot) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
      in_deck_ = tapes_.current();
    }
  }

  void load_cartridge() {
    const auto* entry = carts_.current_entry();
    cart_rom_ = entry != nullptr ? entry->value : std::vector<std::uint8_t>{};
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (const auto drive = disk_drive(slot)) {
      return disks_[*drive].names();
    }
    if (slot == kCartridgeSlot) {
      return carts_.names();
    }
    return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (const auto drive = disk_drive(slot)) {
      return disks_[*drive].current();
    }
    if (slot == kCartridgeSlot) {
      return carts_.current();
    }
    return slot == kTapeSlot ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (const auto drive = disk_drive(slot)) {
      const auto& d = qd_[*drive].drive();
      if (disks_[*drive].current() != index || !d.dirty()) {
        return std::nullopt;
      }
      return Written{devices::write_quick_disk(d.image()), devices::quick_disk_extension(d.image())};
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- TapeDeckStatus ----
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& block : deck_.blocks()) {
      std::string title;
      for (const auto& [key, value] : block.info) {
        if (key == devices::TapeInfo::Title) {
          title = value;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(block.type) : title);
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight ----
  [[nodiscard]] bool disk_motor() const {
    return quick_disk_ && (qd_[0].motor() || qd_[1].motor());
  }
  [[nodiscard]] bool light_on() const override { return deck_.playing() || disk_motor(); }
  [[nodiscard]] std::string light_label() const override { return disk_motor() ? "Quick Disk" : "Tape"; }

  // ---- DriveActivity: the Quick Disk drives, heard as a small drive's motor (there are no head steps to hear) ----
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (quick_disk_) {
      for (const auto& qd : qd_) {
        DriveActivity::Drive d;
        d.kind = "3inch";
        d.motor = qd.motor();
        d.disk = qd.drive().inserted();
        out.push_back(d);
      }
    }
    return out;
  }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return aquarius::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"aquarius"}; }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    return {{"A", c.Regs[C::A], 8},
            {"F", c.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", c.Regs[C::I], 8},
            {"R", c.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8},
            {"IFF1", c.IFF1() ? 1u : 0u, 1},
            {"IFF2", c.IFF2() ? 1u : 0u, 1},
            {"Scrambler", scrambler_, 8},
            {"P1 Hand Controller", pad_[0], 8},
            {"P2 Hand Controller", pad_[1], 8}};
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = cpu_;
    using C = Cpu;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {{"AF", C::F, C::A},     {"BC", C::C, C::B},     {"DE", C::E, C::D},
                                      {"HL", C::L, C::H},     {"IX", C::Ixl, C::Ixh}, {"IY", C::Iyl, C::Iyh},
                                      {"SP", C::SPl, C::SPh}, {"PC", C::PCl, C::PCh}};
    for (const auto& pair : kPairs) {
      if (name == pair.name) {
        c.set_reg16(pair.lo, pair.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t reg;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        c.Regs[single.reg] = v8;
        return true;
      }
    }
    if (name == "Scrambler") {
      scrambler_ = static_cast<std::uint8_t>(v8);
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override { return devices::kZ80TraceHeader; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_sink_ = std::move(sink);
    hook_cpu();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_hook_ = std::move(hook);
    hook_cpu();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_write_hook_ = std::move(hook);
    return true;
  }
  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    ram_access_hook_ = std::move(hook);
    return true;
  }
  void hook_cpu() {
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek()), devices::z80_trace_registers(cpu_)});
      }
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [this](std::uint16_t a) { return read(a); };
  }

  // ---- MemoryDomains ----

  struct SystemBusDomain final : MemoryDomain {
    Aquarius* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override { return m->read(static_cast<std::uint16_t>(a)); }
    void poke(std::uint64_t a, std::uint8_t v) override { m->write(static_cast<std::uint16_t>(a), v); }
  };
  struct CartridgeDomain final : MemoryDomain {
    const Aquarius* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "Cartridge ROM"; }
    [[nodiscard]] std::uint64_t size() const override { return std::max<std::uint64_t>(1, m->cart_rom_.size()); }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < m->cart_rom_.size() ? m->cart_rom_[static_cast<std::size_t>(a)] : 0xFF;
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(basic_ram_);
      video_domain_.rebind(video_ram_);
      color_domain_.rebind(color_ram_);
      rom_domain_.rebind(system_rom_);
      cart_domain_.m = this;
      bus_domain_.m = this;
      domain_ptrs_ = {&bus_domain_, &ram_domain_, &video_domain_, &color_domain_, &rom_domain_, &cart_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- the machine ----
  Model model_ = Model::Ntsc;
  bool pal_ = false;
  bool mini_ = true;
  bool accelerate_ = true;
  int lines_ = kLinesNtsc;
  std::int64_t frame_cycles_ = kCyclesPerLine * kLinesNtsc;

  Cpu cpu_;
  std::vector<std::uint8_t> system_rom_; // 0x3000: 8K BASIC and the Aquarius II's 4K extension (else zeros)
  std::vector<std::uint8_t> char_rom_;   // 2K: 256 characters of 8 x 8
  std::array<std::uint8_t, 0x800> basic_ram_{};
  std::array<std::uint8_t, 0x400> video_ram_{};
  std::array<std::uint8_t, 0x400> color_ram_{};
  std::vector<std::uint8_t> ram_cart_;
  std::vector<std::uint8_t> cart_rom_;
  std::vector<std::uint32_t> frame_;
  std::vector<std::uint8_t> picture_colours_;
  std::vector<float> sig_y_, sig_u_, sig_v_;
  std::vector<std::uint32_t> decoded_;
  bool composite_ = false;
  devices::TvDecoder decoder_;

  bool swapped_ = false;
  std::uint8_t scrambler_ = 0;
  bool speaker_ = false;
  int speaker_amp_ = 3000;
  std::int64_t frame_base_ = 0;
  bool power_held_ = false, reset_held_ = false;
  bool polled_ = false;
  FrameCounters counters_;

  std::array<std::uint8_t, 8> matrix_{};
  std::array<std::uint8_t, 2> pad_{};
  std::array<std::array<std::size_t, 12>, 2> pad_index_{};
  std::array<bool, 6> tape_held_{};
  int tape_reader_ = -1;

  Ay3891x psg_;
  StereoSynth synth_;
  std::span<const std::int16_t> audio_;

  TapeLink tape_link_ = [this] {
    TapeLink link;
    link.m = this;
    return link;
  }();
  TapeDeck deck_{tape_link_, kCpuHzExact / 3'500'000.0};
  MediaQueue<std::vector<TapeBlock>> tapes_;
  MediaQueue<std::vector<std::uint8_t>> carts_;
  // The Quick Disk cartridge: AQ-DOS and a Z80 SIO and drive for each of the two drives.
  bool quick_disk_ = false;
  std::vector<std::uint8_t> aqdos_;
  std::array<devices::QuickDiskInterface, 2> qd_{devices::QuickDiskInterface(kCpuHz),
                                                  devices::QuickDiskInterface(kCpuHz)};
  std::array<MediaQueue<devices::QuickDiskImage>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_{};
  std::optional<std::size_t> in_deck_;

  ControllerDefinition controller_def_;
  std::array<std::array<std::size_t, 6>, 8> key_index_{};
  std::vector<std::size_t> tape_buttons_;
  std::size_t btn_rst_ = 0, btn_reset_ = 0, btn_power_ = 0;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"Video RAM", {}};
  ByteSpanDomain color_domain_{"Colour RAM", {}};
  ByteSpanDomain rom_domain_{"System ROM", {}, false};
  CartridgeDomain cart_domain_;
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_;
};

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  // the CPU's data reads (not its opcode fetches): the debugger's Read watchpoints
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
void Link::OnExecFetch(std::uint16_t a) { m->accelerate(a); }

class AquariusFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Mattel ");
    presets.push_back({"aquarius-qd",
                       "Mattel Aquarius with the Quick Disk",
                       "The Aquarius (NTSC) with the Mini Expander and the Quick Disk.",
                       {{"model", emu::SettingValue(std::string("NTSC"))}, {"quick_disk", emu::SettingValue(true)}}});
    presets.push_back(
        {"aquarius-32k",
         "Mattel Aquarius with 32K",
         "The Aquarius (NTSC) with the Mini Expander and a 32K RAM cartridge.",
         {{"model", emu::SettingValue(std::string("NTSC"))}, {"ram_cart", emu::SettingValue(std::string("32K"))}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"aquarius",
                                "",
                                "Mattel Aquarius",
                                "Mattel Aquarius",
                                "Vitrine contributors",
                                "Mattel's Aquarius (NTSC and PAL) and the Aquarius II, with the Mini Expander, "
                                "cartridges, RAM cartridges, cassettes and the TEA1002 colour encoder.",
                                "Mattel", 1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "Mattel TEA1002 and gate array",
         "beeper, General Instrument AY-3-8914 (Mini Expander)", "4K", "cassette, cartridge"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"aquarius.rom",
         "Aquarius 8K system ROM (BASIC, S1)",
         true,
         {{"58019da049b611a07adc6456cc9d77d92423d62a", 8192, "aq.u2 (S1)", S::Ideal}}},
        {"aquarius.char",
         "Aquarius 2K character ROM (256 characters of 8 x 8)",
         true,
         {{"3588c0267c67dfbbda615bcf8dc3d3a5c5bd815a", 2048, "aq2.u5", S::Ideal}}},
        {"aquarius.rom_s2",
         "Aquarius II 8K S2 system ROM (the Aquarius II's BASIC)",
         false,
         {{"02c8ee11e911d1aa346812492d14284b6870cb3e", 8192, "aq_s2.u2", S::Ideal}}},
        {"aquarius.aq2_2",
         "Aquarius II 4K extension ROM (at &2000)",
         false,
         {{"6ee8571a93b9b371dfdd26334ae886a69c5b3daf", 4096, "aq2_2.rom", S::Ideal}}},
        {"aquarius.aqdos",
         "Aquarius Quick Disk AQ-DOS ROM (8K, the Quick Disk cartridge's)",
         false,
         {{"5520ed2aa36ae6ff2cd7d9b496590b877d388396", 8192, "qd1_02.bin (AQ-DOS 1.02)", S::Ideal},
          {"94a0a0e947d44ffb1139e2776b4f7cf59a21b875", 8192, "qd1_01.bin (AQ-DOS 1.01)", S::Acceptable}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Aquarius>(params);
  }
  [[nodiscard]] std::vector<std::string> per_model_sync_keys() const override { return {"ram_cart", "mini_expander"}; }
  [[nodiscard]] std::map<std::string, SettingValue> model_sync_defaults(std::string_view) const override {
    return {{"ram_cart", std::string("16K")}, {"mini_expander", true}};
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Ctrl", "Left Ctrl, Right Ctrl"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Backspace", "Backspace"},
        {"Key Colon", "'"},
        {"Key Semicolon", ";"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"RST", "Delete"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto name = "P" + std::to_string(p) + " ";
      b[name + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[name + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[name + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[name + "Right"] = pad + "Right, " + pad + "LStickRight";
      b[name + "Button 1"] = pad + "A";
      b[name + "Button 2"] = pad + "B";
      b[name + "Button 3"] = pad + "X";
      b[name + "Button 4"] = pad + "Y";
      b[name + "Button 5"] = pad + "LB";
      b[name + "Button 6"] = pad + "RB";
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& aquarius_factory() {
  static const AquariusFactory factory;
  return factory;
}

} // namespace vitrine::cores
