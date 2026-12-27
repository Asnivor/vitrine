// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Acorn Electron (see docs/electron.md). The machine is in machine.h; this is the core around it: settings,
// the controller, the firmware, the media slots and the services.

#include "cores/electron/electron.h"

#include "common/hash.h"
#include "common/sha1.h"
#include "cores/electron/keyboard.h"
#include "cores/electron/machine.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using electron::Plus3;

constexpr std::array<const char*, 9> kTapeControls = {"Play Tape",       "Stop Tape",        "RTZ Tape",
                                                      "Record Tape",     "Insert Next Tape", "Insert Previous Tape",
                                                      "Next Tape Block", "Prev Tape Block",  "Get Tape Status"};

// ---- settings ----

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The Acorn Electron (1983): the BBC Micro's little brother, its circuits in one ULA, 32K of RAM shared "
               "with the screen, the BBC's BASIC and much of its OS.",
               "Electron",
               {{"Electron", "Acorn Electron"},
                {"Electron64", "Electron 64 (Master RAM Board)"},
                {"ElectronTurbo", "Electron with Slogger's Turbo-Driver"}});
    s.add_enum("mrb_mode", "Master RAM Board",
               "The Electron 64's switch (Slogger's Master RAM Board, 32K of fast RAM, and its OS 3.00): Normal (as an "
               "Electron), Turbo (the bottom 12K in the fast RAM: programs run at 2 MHz in any mode) or 64K (a shadow "
               "mode: all of RAM fast and free, the screen apart, seen only by the OS's VDU drivers).",
               "Shadow", {{"Normal", "Normal"}, {"Turbo", "Turbo"}, {"Shadow", "64K (shadow)"}});
    s.add_bool("plus1", "Plus 1",
               "Acorn's Plus 1 expansion: two ROM cartridge sockets, an analogue port for joysticks (an ADC0844) and "
               "a parallel printer port. Most Electrons that played games had one; cartridges and joysticks need it. "
               "Its ROM is needed then.",
               true);
    s.add_enum("plus3", "Plus 3",
               "Acorn's Plus 3: a WD1770 disc interface with a 3.5\" drive (and a socket for a second), and ADFS. "
               "With a 1770 DFS too (ACP's), it reads the DFS discs much Electron disc software came on (the DFS "
               "then the filing system it starts in; *ADFS for the other). Their ROMs are needed then.",
               "None", {{"None", "None"}, {"ADFS", "ADFS"}, {"ADFSDFS", "ADFS and DFS"}});
    s.add_enum("rear_socket", "Plus 1 rear socket",
               "What the Plus 1's rear socket holds: a cartridge from Media, or one of the expansion cartridges: a disc "
               "interface (Slogger's Pegasus 400 with its DFS; P.R.E.S.'s Advanced Plus 3 with ADFS 1.15, ACP's "
               "Advanced Plus 4 with its 1770 DFS, or both: the Plus 3's controller in a cartridge, with the drives "
               "in Media; or Cumana's, with its own 1793 and a clock), a Sound Expansion (an SN76489 for three-voice music, v1 or v3), or a RAM cartridge (ABR's "
               "32K of sideways RAM, or AQR's 256K). Each needs its ROM, and the Plus 1; a disc interface replaces "
               "the Plus 3.",
               "Cartridge",
               {{"Cartridge", "Cartridge"},
                {"Pegasus400", "Pegasus 400 (DFS)"},
                {"AP3", "Advanced Plus 3 (ADFS)"},
                {"AP4", "Advanced Plus 4 (DFS)"},
                {"AP34", "Advanced Plus 3 and 4"},
                {"SoundExpansion", "Sound Expansion v1"},
                {"SoundExpansion3", "Sound Expansion v3"},
                {"ABR", "ABR (32K RAM)"},
                {"AQR", "AQR (256K RAM)"},
                {"Cumana", "Cumana Floppy Disc System (DFS)"}});
    s.add_bool("sideways", "Sideways ROM/RAM board",
               "A board of four ROM sockets, as P.R.E.S.'s Advanced Plus 6 and Slogger's Rombox Plus carry: ROMs 4 to 7, "
               "each a ROM put in from Media or, empty, 16K of sideways RAM (for ROM images loaded with *SRLOAD or a "
               "program's own loader). The Plus 3's ADFS (ROM 4) and DFS (ROM 7) take their sockets' places.",
               false);
    s.add_bool("voxbox", "Voxbox speech synthesiser",
               "Millsgrade's Voxbox: an SP0256-AL2 speech chip on the expansion bus, which programs give allophones to "
               "(a write to &C000-&C03F, the allophone in the address), its readiness signalled on the NMI. Needs the "
               "SP0256-AL2's ROM.",
               false);
    s.add_bool("first_byte", "First Byte joystick interface",
               "First Byte's joystick interface: an Atari-style (digital) joystick on the expansion bus, read at &FCC0, "
               "which many games offer beside the keys (some only it). It takes joystick 1.",
               false);
    s.add_bool("auto_tape", "Auto start/stop tape",
               "Start the tape when the machine closes the cassette motor relay, and stop it when it opens it, as a "
               "recorder plugged into the motor socket does.",
               true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "The OS's tape filing system takes each byte from the tape at once, the tape moving on as it would "
               "have (Clock Signal's fast loading): *LOAD, CHAIN and *RUN in a fraction of the time, the bytes the "
               "same. Only the OS's own loading; a game's own loader runs as ever. It changes emulation, so movies "
               "and states record it.",
               true);
    s.add_bool("printer", "Printer",
               "A printer on the Plus 1's parallel port, printing to a file (the GUI keeps each print job in "
               "userdata/printer; the CLI's --printer names the file): VDU 2 and *FX5 print to it. Without it the "
               "port is BUSY and the OS waits for a printer that never answers.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The ULA's sound: its one square-wave channel, through the Electron's speaker.", 75,
              0, 100);
    s.add_enum("display", "Monitor or TV",
               "What the Electron is plugged into, and the bezel drawn round it: a colour monitor through the RGB "
               "socket (a Microvitec Cub, as schools had for the BBC) or a TV through the UHF modulator.",
               "TV", {{"Cub", "Microvitec Cub colour monitor"}, {"TV", "TV through the modulator"}});
    s.add_int("monitor_brightness", "Monitor brightness", "The monitor's brightness: turning it up lifts the black level.",
              0, -100, 100);
    s.add_bool("blend_frames", "Blend frames",
               "Each field mixed with the one before, as the tube's persistence mixes them: the ULA's interlaced "
               "picture shows steady, as on a TV.",
               true);
    return s;
  }();
  return schema;
}

std::string hex(std::uint64_t v, int digits) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%0*llX", digits, static_cast<unsigned long long>(v));
  return buf;
}

std::string lowered(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string lower_ext(const std::string& name) {
  const auto dot = name.find_last_of('.');
  std::string e = dot == std::string::npos ? std::string() : name.substr(dot + 1);
  for (auto& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return e;
}

class Electron final : public Core,
                       private MemoryDomains,
                       private MediaBay,
                       private TapeDeckStatus,
                       private DriveLight,
                       private DriveActivity,
                       private DiskInfo,
                       private OnScreenKeyboard,
                       private Debuggable,
                       private Disassembler,
                       private Tracer,
                       private ExecHooks,
                       private CartridgeInfo,
                       private SaveRam,
                       private emu::Printer {
public:
  explicit Electron(const CoreCreateParams& params) : controller_def_("Electron Controller") {
    const auto& sync = params.sync_settings;
    const auto firmware = [&](std::string_view id, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom) {
        throw std::runtime_error(std::string("The ") + what + " is missing (" + std::string(id) +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    if (sync.get_string("model") == "Electron64") {
      base_.os = firmware("electron.os300", "Master RAM Board OS 3.00 ROM");
      const auto& m = sync.get_string("mrb_mode");
      base_.mrb = m == "Normal" ? electron::Mrb::Normal : m == "Turbo" ? electron::Mrb::Turbo : electron::Mrb::Shadow;
    } else if (sync.get_string("model") == "ElectronTurbo") {
      // Slogger's Turbo-Driver: the Master RAM Board's turbo mode alone (the bottom 12K in its static RAM, at 2 MHz
      // in every mode), on the Acorn OS
      base_.os = firmware("electron.os", "Electron OS 1.00 ROM");
      base_.mrb = electron::Mrb::Turbo;
    } else {
      base_.os = firmware("electron.os", "Electron OS 1.00 ROM");
    }
    std::vector<std::uint8_t> chip_basic;
    if (base_.os.size() == 0x8000) {
      // the 32K chip as MAME dumps it (os_basic.ic2): BASIC, then the OS
      chip_basic.assign(base_.os.begin(), base_.os.begin() + 0x4000);
      base_.os.erase(base_.os.begin(), base_.os.begin() + 0x4000);
    }
    if (auto basic = params.firmware ? params.firmware("electron.basic") : std::nullopt) {
      base_.basic = std::move(*basic);
    } else if (!chip_basic.empty()) {
      base_.basic = std::move(chip_basic);
    } else {
      base_.basic = firmware("electron.basic", "BASIC II ROM");
    }
    base_.plus1 = sync.get_bool("plus1");
    if (base_.plus1) {
      base_.plus1_rom = firmware("electron.plus1", "Plus 1 expansion ROM");
    }
    const auto& p3 = sync.get_string("plus3");
    if (p3 == "ADFS" || p3 == "ADFSDFS") {
      base_.plus3 = p3 == "ADFS" ? Plus3::Adfs : Plus3::AdfsDfs;
      base_.adfs_rom = firmware("electron.adfs", "Plus 3 ADFS 1.00 ROM");
      if (base_.plus3 == Plus3::AdfsDfs) {
        base_.dfs_rom = firmware("electron.dfs", "ACP 1770 DFS ROM");
      }
    }
    if (const auto& rs = sync.get_string("rear_socket"); rs != "Cartridge" && base_.plus1) {
      using electron::Socket;
      base_.rear = rs == "Pegasus400"        ? Socket::Pegasus400
                   : rs == "AP3"             ? Socket::Ap3
                   : rs == "AP4"             ? Socket::Ap4
                   : rs == "AP34"            ? Socket::Ap34
                   : rs == "SoundExpansion"  ? Socket::SoundExpansion
                   : rs == "SoundExpansion3" ? Socket::SoundExpansion3
                   : rs == "ABR"             ? Socket::Abr
                   : rs == "Cumana"          ? Socket::Cumana
                                             : Socket::Aqr;
      const bool disc = base_.rear == Socket::Pegasus400 || base_.rear == Socket::Ap3 || base_.rear == Socket::Ap4 ||
                        base_.rear == Socket::Ap34 || base_.rear == Socket::Cumana;
      if (disc && base_.plus3 != Plus3::None) {
        throw std::runtime_error("A disc interface cartridge and the Plus 3 can't both be fitted (the same addresses): "
                                 "choose one");
      }
      switch (base_.rear) {
        case Socket::Pegasus400: base_.rear_rom_lo = firmware("electron.pegasus400", "Pegasus 400 DFS ROM"); break;
        case Socket::Ap3: base_.rear_rom_hi = firmware("electron.ap_adfs", "Advanced Plus 3 ADFS 1.15 ROM"); break;
        case Socket::Ap4: base_.rear_rom_lo = firmware("electron.ap_dfs", "Advanced Plus 4 DFS ROM"); break;
        case Socket::Ap34:
          base_.rear_rom_lo = firmware("electron.ap_dfs", "Advanced Plus 4 DFS ROM");
          base_.rear_rom_hi = firmware("electron.ap_adfs", "Advanced Plus 3 ADFS 1.15 ROM");
          break;
        case Socket::Cumana: base_.rear_rom_lo = firmware("electron.cumana", "Cumana DFS 1.00 ROM"); break;
        case Socket::Abr:
          if (auto utils = params.firmware ? params.firmware("electron.abr_utils") : std::nullopt) {
            base_.rear_rom_lo = std::move(*utils);  // (optional: without it the RAM starts empty)
          }
          break;
        case Socket::SoundExpansion: base_.rear_rom_lo = firmware("electron.sndexp", "Sound Expansion v1 ROM"); break;
        case Socket::SoundExpansion3: base_.rear_rom_lo = firmware("electron.sndexp3", "Sound Expansion v3 ROM"); break;
        default: break;
      }
    }
    base_.sideways = sync.get_bool("sideways");
    if (sync.get_bool("voxbox")) {
      base_.voxbox_rom = firmware("electron.sp0256al2", "SP0256-AL2 speech ROM");
    }
    base_.auto_tape = sync.get_bool("auto_tape");
    base_.accelerate_loaders = sync.get_bool("accelerate_loaders");
    base_.printer = sync.get_bool("printer") && base_.plus1;
    base_.first_byte = sync.get_bool("first_byte");
    machine_ = std::make_unique<electron::Machine>(base_);
    build_controller();
    tape_slot_ = media_slots_.size();
    media_slots_.push_back({"tape", "Tape", {"uef", "csw", "wav"}});
    if (base_.plus1) {
      for (int c = 0; c < (base_.rear == electron::Socket::Cartridge ? 2 : 1); ++c) {
        cart_slot_[static_cast<std::size_t>(c)] = media_slots_.size();
        media_slots_.push_back({c == 0 ? "cartridge" : "cartridge_2", c == 0 ? "Cartridge (front)" : "Cartridge (rear)",
                                {"rom", "bin"}});
      }
    }
    if (base_.sideways) {
      for (int r = 0; r < 4; ++r) {
        rom_slot_[static_cast<std::size_t>(r)] = media_slots_.size();
        media_slots_.push_back({"rom" + std::to_string(4 + r), "ROM " + std::to_string(4 + r), {"rom", "bin"}});
      }
    }
    if (machine_->has_plus3()) {
      for (int d = 0; d < 2; ++d) {
        drive_slot_[static_cast<std::size_t>(d)] = media_slots_.size();
        media_slots_.push_back(
            {d == 0 ? "drive_0" : "drive_1", d == 0 ? "Drive 0" : "Drive 1",
             devices::with_flux_extensions({"adf", "adl", "adm", "ads", "ssd", "dsd", "fsd", "td0"})});
      }
    }
    put_settings(params.settings);
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    poll_input(input);
    auto& m = *machine_;
    m.input_read = false;
    m.execute_frame(flags.render_video);
    audio_ = m.end_audio_frame();
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !m.input_read;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(m.last_frame_cycles())};
  }

  [[nodiscard]] VideoView video() const override {
    const auto& mon = machine_->monitor;
    return {mon.picture().data(), mon.width(), mon.height(), mon.width(), mon.width(), mon.virtual_height(), 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{electron::Machine::kTickHz, electron::Machine::kNominalFrameTicks};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume"));
    brightness_ = static_cast<int>(s.get_int("monitor_brightness"));
    blend_ = s.get_bool("blend_frames");
    apply_settings();
  }

  void sync_state(StateArchive& ar) override {
    ar.section("electron", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      ar.section("media", 1, [&] {
        for (std::size_t c = 0; c < carts_.size(); ++c) {
          carts_[c].sync_state(ar, "electron/cartridge" + std::to_string(c));
        }
        for (std::size_t r = 0; r < roms_.size(); ++r) {
          if (base_.sideways) {
            roms_[r].sync_state(ar, "electron/rom" + std::to_string(4 + r));
          }
        }
        bool changed = carts_[0].current() != in_socket_[0] || carts_[1].current() != in_socket_[1];
        for (std::size_t r = 0; r < roms_.size(); ++r) {
          changed = changed || roms_[r].current() != in_rom_[r];
        }
        if (ar.is_reading() && changed) {
          rebuild();
        }
        tapes_.sync_state(ar, "electron/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        for (std::size_t d = 0; d < disks_.size(); ++d) {
          disks_[d].sync_state(ar, "electron/disk" + std::to_string(d));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
        }
      });
      machine_->sync_state(ar);
      for (auto& q : disks_) {
        for (auto& e : q.entries()) {
          e.value->sync_writes(ar);
        }
      }
    });
  }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    case ServiceId::TapeDeck: return static_cast<TapeDeckStatus*>(this);
    case ServiceId::DriveLight: return static_cast<DriveLight*>(this);
    case ServiceId::DriveActivity: return machine_->has_plus3() ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo: return machine_->has_plus3() ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    case ServiceId::CartridgeInfo: return base_.plus1 ? static_cast<CartridgeInfo*>(this) : nullptr;
    case ServiceId::SaveRam: return machine_->has_battery_ram() ? static_cast<SaveRam*>(this) : nullptr;
    case ServiceId::Printer: return machine_->config().printer ? static_cast<emu::Printer*>(this) : nullptr;
    default: return nullptr;
    }
  }

private:
  void apply_settings() {
    auto& m = *machine_;
    m.set_volume(volume_);
    m.monitor.set_brightness(brightness_);
    m.monitor.set_blend_frames(blend_);
  }

  // ---- the controller ----

  void build_controller() {
    for (const auto& k : electron::keys()) {
      const auto index = controller_def_.add_button(k.control, "Keyboard");
      if (k.column < 0) {
        btn_break_ = index;
      } else {
        key_buttons_.push_back({index, k.column, k.row});
      }
    }
    if (base_.plus1 || base_.first_byte) {
      // the Plus 1's analogue port: two joysticks, each direction driving its pot to the end; the pots themselves
      // for an analogue stick (-127 to 127, 0 centred; a direction button wins)
      for (int p = 0; p < 2; ++p) {
        const std::string n = "P" + std::to_string(p + 1) + " ";
        const std::string cat = "Joystick " + std::to_string(p + 1);
        for (const char* d : {"Up", "Down", "Left", "Right", "Fire"}) {
          joy_buttons_[static_cast<std::size_t>(p)].push_back(controller_def_.add_button(n + d, cat));
        }
        joy_axes_[static_cast<std::size_t>(p)][0] = controller_def_.add_axis(n + "X", {-127, 127, 0}, cat);
        joy_axes_[static_cast<std::size_t>(p)][1] = controller_def_.add_axis(n + "Y", {-127, 127, 0}, cat);
      }
    }
    btn_power_ = controller_def_.add_button("Power", "Power");
    for (const char* t : kTapeControls) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Cassette"));
    }
  }

  void poll_input(const InputFrame& input) {
    auto& m = *machine_;
    const bool power = input.pressed(btn_power_);
    if (power && !held_[0]) {
      m.power_on();
    }
    held_[0] = power;
    m.set_break(input.pressed(btn_break_));
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      const bool down = input.pressed(tape_buttons_[t]);
      const bool fresh = down && !held_[1 + t];
      held_[1 + t] = down;
      if (!fresh) {
        continue;
      }
      switch (t) {
      case 0: m.deck.play(); break;
      case 1: m.deck.stop(); break;
      case 2: m.deck.rewind(); break;
      case 4:
      case 5:
        if (const auto n = tapes_.neighbour(t == 4)) {
          select(tape_slot_, *n);
        }
        break;
      case 6: m.deck.skip_block(true); break;
      case 7: m.deck.skip_block(false); break;
      case 3: m.deck.record(); break;  // RECORD with PLAY: what the ULA sends goes onto the tape (decision 20)
      default: break;
      }
    }
    m.clear_keys();
    for (const auto& kb : key_buttons_) {
      if (input.pressed(kb.index)) {
        m.set_key(kb.column, kb.row, true);
      }
    }
    if (base_.first_byte) {
      const auto& b = joy_buttons_[0];
      std::uint8_t bits = 0;
      for (std::size_t i = 0; i < 5; ++i) {
        if (input.pressed(b[i])) bits = static_cast<std::uint8_t>(bits | (1 << i));
      }
      m.digital_joystick = bits;
    }
    if (base_.plus1) {
      // channels 0 and 1: joystick 1's X and Y, 2 and 3 joystick 2's; left and up read high (as the BBC's pots run)
      std::uint8_t fire = 0;
      for (std::size_t p = 0; p < 2; ++p) {
        const auto& b = joy_buttons_[p];
        const bool up = input.pressed(b[0]), down = input.pressed(b[1]), left = input.pressed(b[2]),
                   right = input.pressed(b[3]);
        const int ax = std::clamp(input.axis(joy_axes_[p][0]), -127, 127);
        const int ay = std::clamp(input.axis(joy_axes_[p][1]), -127, 127);
        m.adc.inputs[p * 2] = static_cast<std::uint8_t>(left ? 255 : right ? 0 : 128 - ax);
        m.adc.inputs[p * 2 + 1] = static_cast<std::uint8_t>(up ? 255 : down ? 0 : 128 - ay);
        if (input.pressed(b[4])) {
          fire = static_cast<std::uint8_t>(fire | (1 << p));
        }
      }
      m.joystick_fire = fire;
    }
  }

  // ---- MediaBay ----

  static electron::CartKind banked_kind(const std::vector<std::uint8_t>& image, const std::string& name) {
    using K = electron::CartKind;
    if (image.size() == 0x400000) {
      return K::MegaGames;  // (4M: nothing else is)
    }
    const auto sha = sha1_hex(std::as_bytes(std::span(image)));
    static const std::pair<const char*, K> kKnown[] = {
        {"d22a61a61cda401fe571f4741c53cfe61235ba00", K::Click},      {"a46ecc9da40976eeeb95a8823f42078a3a4ae491", K::Click},
        {"5fbe78d09b1b989c1ff3939a9d29f7597d0e66d9", K::Click},      {"03492c8cc0bfdb46ccb4a53caa28016b2d4e1cb2", K::Click},
        {"f185873106e7e7225b2e0c718803dc1ec4ebc685", K::StopPress64}, {"1eb89f06337f48f6f9bab8351541a6db48d6f573", K::RomPlus144},
        {"682603274a5f8b36c4b1a43e44ede5235a92383c", K::RomPlus144}};
    for (const auto& [h, k] : kKnown) {
      if (sha == h) return k;
    }
    const auto n = lowered(name);
    if (image.size() == 0x8000 && n.find("click") != std::string::npos) return K::Click;
    if (image.size() == 0x8000 && (n.find("stop press") != std::string::npos || n.find("stoppress") != std::string::npos)) {
      return K::StopPress64;
    }
    if (image.size() == 0x2000 && (n.find("romplus") != std::string::npos || n.find("rom plus") != std::string::npos)) {
      return K::RomPlus144;
    }
    return K::Rom;
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    if (const auto* e = tapes_.current_entry()) {
      machine_->deck.load(e->value);
    } else {
      machine_->deck.eject();
    }
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    machine_->insert_disk(static_cast<int>(d), e != nullptr ? e->value : nullptr);
  }

  // A cartridge in or out builds the machine anew (it is part of what the machine is) and powers it on, as it would
  // be: a cartridge goes in with the power off. While a state is loaded the state has the machine's contents.
  void rebuild() {
    const auto battery = machine_ ? machine_->battery_ram() : std::vector<std::uint8_t>{};
    electron::Config c = base_;
    for (std::size_t s = 0; s < 2; ++s) {
      in_socket_[s] = carts_[s].current();
      if (const auto* e = carts_[s].current_entry()) {
        c.carts[s] = e->value;
      }
    }
    for (std::size_t r = 0; r < roms_.size(); ++r) {
      in_rom_[r] = roms_[r].current();
      if (const auto* e = roms_[r].current_entry()) {
        c.sideways_roms[r] = e->value;
      }
    }
    machine_ = std::make_unique<electron::Machine>(c);
    machine_->set_battery_ram(battery);  // (a battery: the rear socket's RAM through a cartridge change)
    apply_settings();
    if (const auto* t = tapes_.current_entry()) {
      machine_->deck.load(t->value);
    }
    for (std::size_t d = 0; d < disks_.size(); ++d) {
      load_drive(d);
    }
    domain_ptrs_.clear();
    hook_cpu();
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] int drive_of(std::size_t slot) const {
    for (int d = 0; d < 2; ++d) {
      if (drive_slot_[static_cast<std::size_t>(d)] == slot) return d;
    }
    return -1;
  }
  [[nodiscard]] int rom_of(std::size_t slot) const {
    for (int r = 0; r < 4; ++r) {
      if (rom_slot_[static_cast<std::size_t>(r)] == slot) return r;
    }
    return -1;
  }
  [[nodiscard]] int socket_of(std::size_t slot) const {
    for (int c = 0; c < 2; ++c) {
      if (cart_slot_[static_cast<std::size_t>(c)] == slot) return c;
    }
    return -1;
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (const int r = rom_of(slot); r >= 0) {
      if (image.empty() || image.size() > 0x4000) {
        throw std::runtime_error(name + " is not a sideways ROM (16K at most)");
      }
      auto& queue = roms_[static_cast<std::size_t>(r)];
      const auto index = queue.add(std::move(name), hash, std::move(image));
      if (!queue.current()) select(slot, index);
      return index;
    }
    if (const int d = drive_of(slot); d >= 0) {
      std::shared_ptr<devices::FluxDisk> disk;
      try {
        if (devices::is_acorn_disc_name(name)) {
          disk = std::make_shared<devices::FluxDisk>(devices::load_acorn_disc(name, image));
        } else if (devices::is_known_disk_image(image)) {
          disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
        } else {
          throw std::runtime_error(name + " is not a disc image the Plus 3 reads");
        }
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      auto& queue = disks_[static_cast<std::size_t>(d)];
      const auto index = queue.add(std::move(name), hash, std::move(disk));
      if (!queue.current()) select(slot, index);
      return index;
    }
    if (const int c = socket_of(slot); c >= 0) {
      // a banked cartridge, by its ROM (MAME's electron_cart list) or its name and size
      if (const auto kind = banked_kind(image, name); kind != electron::CartKind::Rom) {
        auto& queue = carts_[static_cast<std::size_t>(c)];
        const auto index = queue.add(std::move(name), hash, electron::Cartridge{std::move(image), kind});
        if (!queue.current()) select(slot, index);
        return index;
      }
      // a ROM (8K, mirrored), a cartridge's lower ROM (16K), or both its ROMs (32K: lower, then upper)
      if (image.empty() || image.size() > 0x8000 || (image.size() % 0x2000) != 0) {
        throw std::runtime_error(name + " is not a cartridge ROM (8K, 16K or 32K; or a Mega Games Cartridge's 4M)");
      }
      if (image.size() == 0x2000) {
        image.resize(0x4000);
        std::copy(image.begin(), image.begin() + 0x2000, image.begin() + 0x2000);  // an 8K ROM appears twice
      }
      auto& queue = carts_[static_cast<std::size_t>(c)];
      // TOSEC's two-ROM cartridges come as two files, "[lorom]" and "[uprom]": the upper put in after the lower
      // makes one cartridge of the two
      if (const auto tag = lowered(name).find("[uprom]"); tag != std::string::npos && image.size() <= 0x4000) {
        std::vector<std::uint8_t> rom(0x8000, 0xFF);
        std::copy(image.begin(), image.end(), rom.begin() + 0x4000);
        std::string joined = name;
        joined.erase(tag, 7);
        std::uint64_t joined_hash = hash;
        if (const auto* cur = queue.current_entry()) {
          auto partner = lowered(cur->name);
          if (const auto lo = partner.find("[lorom]"); lo != std::string::npos) {
            partner.replace(lo, 7, "[uprom]");
            if (partner == lowered(name) && cur->value.kind == electron::CartKind::Rom) {
              std::copy(cur->value.rom.begin(), cur->value.rom.begin() + 0x4000, rom.begin());
              joined_hash = cur->hash * 0x100000001B3ull ^ hash;
            }
          }
        }
        const auto index = queue.add(std::move(joined), joined_hash, electron::Cartridge{std::move(rom)});
        select(slot, index);
        return index;
      }
      image.resize(0x8000, 0xFF);
      const auto index = queue.add(std::move(name), hash, electron::Cartridge{std::move(image)});
      if (!queue.current()) select(slot, index);
      return index;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("no such media slot");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      blocks = devices::read_tape(image);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) select(slot, index);
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == tape_slot_) {
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (const int c = socket_of(slot); c >= 0) {
      carts_[static_cast<std::size_t>(c)].set_current(index);
      rebuild();
      return;
    }
    if (const int r = rom_of(slot); r >= 0) {
      roms_[static_cast<std::size_t>(r)].set_current(index);
      rebuild();
      return;
    }
    if (const int d = drive_of(slot); d >= 0) {
      disks_[static_cast<std::size_t>(d)].set_current(index);
      load_drive(static_cast<std::size_t>(d));
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (const int d = drive_of(slot); d >= 0) {
      auto& q = disks_[static_cast<std::size_t>(d)];
      if (q.current() == index) select(slot, std::nullopt);
      q.remove(index);
      in_drive_[static_cast<std::size_t>(d)] = q.current();
      return;
    }
    if (const int c = socket_of(slot); c >= 0) {
      auto& q = carts_[static_cast<std::size_t>(c)];
      if (q.current() == index) select(slot, std::nullopt);
      q.remove(index);
      in_socket_[static_cast<std::size_t>(c)] = q.current();
      return;
    }
    if (const int r = rom_of(slot); r >= 0) {
      auto& q = roms_[static_cast<std::size_t>(r)];
      if (q.current() == index) select(slot, std::nullopt);
      q.remove(index);
      in_rom_[static_cast<std::size_t>(r)] = q.current();
      return;
    }
    if (slot != tape_slot_) return;
    if (tapes_.current() == index) select(slot, std::nullopt);
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) return disks_[static_cast<std::size_t>(d)].names();
    if (const int c = socket_of(slot); c >= 0) return carts_[static_cast<std::size_t>(c)].names();
    if (const int r = rom_of(slot); r >= 0) return roms_[static_cast<std::size_t>(r)].names();
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) return disks_[static_cast<std::size_t>(d)].current();
    if (const int c = socket_of(slot); c >= 0) return carts_[static_cast<std::size_t>(c)].current();
    if (const int r = rom_of(slot); r >= 0) return roms_[static_cast<std::size_t>(r)].current();
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    if (e == nullptr) return false;
    e->value->write_protected = on;
    return true;
  }
  // A disc the machine wrote to, back as a file (decision 20): its own format (an ADFS image as an ADF, a DFS one
  // as an SSD or DSD).
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == tape_slot_) {
      if (tapes_.current() != index || !machine_->deck.has_recordings()) return std::nullopt;
      return Written{devices::write_csw(machine_->deck.blocks()), "csw"};
    }
    const int d = drive_of(slot);
    const auto* q = d >= 0 ? &disks_[static_cast<std::size_t>(d)] : nullptr;
    if (q == nullptr || index >= q->entries().size()) return std::nullopt;
    const auto& e = q->entries()[index];
    if (!e.value || !e.value->has_writes()) return std::nullopt;
    return devices::write_disk_image(*e.value, e.name, "adf");
  }
  // A zip of a two-ROM cartridge's ROMs ("[lorom]" and "[uprom]"): the cartridge.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    if (drive_of(slot) >= 0)
      return devices::merge_flux_streams(files);
    if (socket_of(slot) < 0 || files.size() != 2) return std::nullopt;
    const NamedFile* lo = nullptr;
    const NamedFile* up = nullptr;
    for (const auto& f : files) {
      const auto n = lowered(f.name);
      if (n.find("[lorom]") != std::string::npos) lo = &f;
      if (n.find("[uprom]") != std::string::npos) up = &f;
    }
    if (lo == nullptr || up == nullptr || lo->data.size() > 0x4000 || up->data.size() > 0x4000) return std::nullopt;
    std::vector<std::uint8_t> rom(0x8000, 0xFF);
    std::copy(lo->data.begin(), lo->data.end(), rom.begin());
    std::copy(up->data.begin(), up->data.end(), rom.begin() + 0x4000);
    return rom;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= machine_->deck.blocks().size()) return false;
    machine_->deck.set_current_block(static_cast<int>(position));
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && machine_->deck.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(machine_->deck.current_block()))
               : std::nullopt;
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return machine_->deck.loaded(); }
  [[nodiscard]] bool playing() const override { return machine_->deck.playing(); }
  [[nodiscard]] int current_block() const override { return machine_->deck.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : machine_->deck.blocks()) {
      std::string name = devices::tape_block_type_name(b.type);
      for (const auto& [kind, value] : b.info) {
        if (kind == devices::TapeInfo::Program) name += ": " + value;
      }
      out.push_back(std::move(name));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(machine_->deck.elapsed_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(machine_->deck.length_tstates()) / 3'500'000.0;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return machine_->deck.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};  // (as a recording is written back)
  }

  // ---- DriveLight: the cassette motor's LED, and the disc drive's ----

  [[nodiscard]] bool light_on() const override { return machine_->tape_motor() || machine_->fdc_active(); }
  [[nodiscard]] std::string light_label() const override {
    return machine_->fdc_active() || (machine_->has_plus3() && !machine_->tape_motor()) ? "Disc" : "Tape";
  }

  // ---- DriveActivity and DiskInfo: the Plus 3's 3.5" drives ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < 2; ++d) {
      const auto& drive = machine_->drive(d);
      DriveActivity::Drive a;
      a.kind = "3.5inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 6;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return 2; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = machine_->drive(drive);
    return DiskInfo::Live{d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = machine_->drive(drive).disk.get();
    if (disk == nullptr) return std::nullopt;
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();
      std::string name;
      if (const auto c = disks_[d].current(); c && *c < disks_[d].entries().size()) {
        name = disks_[d].entries()[*c].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }

  // ---- CartridgeInfo: the Plus 1's sockets ----

  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    for (std::size_t s = 0; s < 2; ++s) {
      if (const auto* e = carts_[s].current_entry()) {
        const char* where = s == 0 ? " (front socket)" : " (rear socket)";
        switch (e->value.kind) {
          case electron::CartKind::MegaGames:
            return CartridgeInfo::Report{e->name, std::string("Mega Games Cartridge") + where, "4M of flash: 256 pages of 16K", "", false};
          case electron::CartKind::Click:
            return CartridgeInfo::Report{e->name, std::string("Click") + where, "32K: four pages of 8K", "32K battery-backed, and a clock", false};
          case electron::CartKind::StopPress64:
            return CartridgeInfo::Report{e->name, std::string("Stop Press 64") + where, "32K: two pages of 16K", "8K", false};
          case electron::CartKind::RomPlus144:
            return CartridgeInfo::Report{e->name, std::string("ROMPlus-144") + where, "8K", "32K", false};
          default: break;
        }
        const bool upper = e->value.rom.size() > 0x4000 &&
                           std::any_of(e->value.rom.begin() + 0x4000, e->value.rom.end(), [](std::uint8_t b) { return b != 0xFF; });
        return CartridgeInfo::Report{e->name, s == 0 ? "ROM cartridge (front socket)" : "ROM cartridge (rear socket)",
                                     upper ? "32K: two ROMs of 16K" : "16K", "", false};
      }
    }
    return std::nullopt;
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override { return {}; }

  // ---- SaveRam: the rear socket's battery RAM (ABR, the Cumana) ----

  [[nodiscard]] std::string save_ram_name() const override {
    return base_.rear == electron::Socket::Abr ? "Electron-ABR" : "Electron-Cumana";
  }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return machine_->battery_ram(); }
  void load_save_ram(std::span<const std::uint8_t> data) override {
    if (data.empty()) {
      rebuild();  // (the defaults: a fresh battery)
    } else {
      machine_->set_battery_ram(data);
    }
  }

  // ---- Printer ----

  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return machine_->printed; }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return electron::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"electron"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return machine_->caps_led() ? std::vector<std::string>{"Key CAPS LK"} : std::vector<std::string>{};
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    const auto u = machine_->ula();
    return {{"A", c.A, 8},
            {"X", c.X, 8},
            {"Y", c.Y, 8},
            {"S", c.S, 8},
            {"P", c.P, 8},
            {"PC", c.PC, 16},
            {"ISR", u.isr, 8},
            {"IER", u.ier, 8},
            {"ROM", u.page, 8},
            {"MODE", static_cast<std::uint64_t>(u.mode), 8},
            {"CAPS", static_cast<std::uint64_t>(machine_->caps_led() ? 0x80 : 0), 8},
            {"SCREEN", u.screen_base, 16},
            {"LINE", static_cast<std::uint64_t>(machine_->scanline()), 16}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = machine_->cpu;
    const auto v8 = static_cast<std::uint8_t>(value);
    if (name == "A") { c.A = v8; return true; }
    if (name == "X") { c.X = v8; return true; }
    if (name == "Y") { c.Y = v8; return true; }
    if (name == "S") { c.S = v8; return true; }
    if (name == "P") { c.P = v8; return true; }
    if (name == "PC") { c.PC = static_cast<std::uint16_t>(value); return true; }
    if (name == "CAPS") {
      machine_->set_caps_led((v8 & 0x80) != 0);
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return machine_->cycles(); }

  [[nodiscard]] std::string cpu_name() const override { return "6502"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6502(static_cast<std::uint16_t>(address), peek(), devices::M6502Variant::Nmos6502);
    return {std::move(d.text), d.length};
  }
  [[nodiscard]] std::string trace_header() const override {
    return "6502: PC, opcode, registers (A, X, Y, S, P), cycles";
  }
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
    port_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  // The CPU's data reads and writes (not its opcode fetches): the debugger's Read and Write watchpoints.
  bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> hook) override {
    mem_hook_ = std::move(hook);
    hook_cpu();
    return true;
  }
  void hook_cpu() {
    auto& m = *machine_;
    m.mem_access_hook = mem_hook_;
    if (port_hook_) {
      m.io_write_hook = [this](std::uint16_t a, std::uint8_t v) { port_hook_(a, v); };
    } else {
      m.io_write_hook = nullptr;
    }
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      m.step_hook = nullptr;
      return;
    }
    m.step_hook = [this](std::uint16_t pc, bool interrupt) {
      if (trace_sink_) {
        if (interrupt) trace_sink_({"====IRQ====", {}});
        const auto& c = machine_->cpu;
        const auto d = devices::disassemble_m6502(pc, peek(), devices::M6502Variant::Nmos6502);
        std::string flags = "nv-bdizc";
        for (int i = 0; i < 8; ++i) {
          if ((c.P & (0x80 >> i)) != 0) {
            flags[static_cast<std::size_t>(i)] = static_cast<char>(flags[static_cast<std::size_t>(i)] - 32);
          }
        }
        trace_sink_({"&" + hex(pc, 4) + "  " + d.text,
                     "A:" + hex(c.A, 2) + " X:" + hex(c.X, 2) + " Y:" + hex(c.Y, 2) + " S:" + hex(c.S, 2) + " P:" + flags +
                         " Cy:" + std::to_string(machine_->cycles())});
      }
      if (exec_hook_) exec_hook_(pc);
      if (step_hook_) step_hook_({pc, 0x100u + machine_->cpu.S, interrupt});
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(std::span(machine_->ram));
      os_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->config().os)));
      basic_domain_.rebind(std::span(const_cast<std::vector<std::uint8_t>&>(machine_->config().basic)));
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &os_domain_, &basic_domain_};
      if (!machine_->mrb_memory().empty()) {
        mrb_domain_.rebind(machine_->mrb_memory());
        domain_ptrs_.push_back(&mrb_domain_);
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  std::unique_ptr<electron::Machine> machine_;
  electron::Config base_;
  int volume_ = 75, brightness_ = 0;
  bool blend_ = true;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  ControllerDefinition controller_def_;
  struct KeyButton {
    std::size_t index;
    int column, row;
  };
  std::vector<KeyButton> key_buttons_;
  std::size_t btn_break_ = 0, btn_power_ = 0;
  std::array<std::vector<std::size_t>, 2> joy_buttons_;
  std::array<std::array<std::size_t, 2>, 2> joy_axes_{};
  std::array<bool, 10> held_{};  // power, 9 tape

  std::vector<std::size_t> tape_buttons_;
  std::vector<MediaSlot> media_slots_;
  std::size_t tape_slot_ = 0;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  std::array<std::size_t, 2> cart_slot_{~std::size_t{0}, ~std::size_t{0}};
  std::array<MediaQueue<electron::Cartridge>, 2> carts_;
  std::array<std::optional<std::size_t>, 2> in_socket_;
  std::array<std::size_t, 4> rom_slot_{~std::size_t{0}, ~std::size_t{0}, ~std::size_t{0}, ~std::size_t{0}};
  std::array<MediaQueue<std::vector<std::uint8_t>>, 4> roms_;  // the sideways board's ROMs 4-7
  std::array<std::optional<std::size_t>, 4> in_rom_;
  std::array<std::size_t, 2> drive_slot_{~std::size_t{0}, ~std::size_t{0}};
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_hook_;
  std::function<void(std::uint64_t, bool)> mem_hook_;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain os_domain_{"OS ROM", {}, false};
  ByteSpanDomain basic_domain_{"BASIC ROM", {}, false};
  ByteSpanDomain mrb_domain_{"Master RAM Board", {}};
  // The 6502's view: RAM, the paged ROM (or the keyboard), the OS and the I/O registers, read without side effects;
  // writes go to RAM only (the Master RAM Board's where the CPU sees it).
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<electron::Machine>& m) : m_(m) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return m_->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      m_->poke_ram(static_cast<std::uint16_t>(address), value);
    }

  private:
    const std::unique_ptr<electron::Machine>& m_;
  };
  BusDomain bus_domain_{machine_};
  std::vector<MemoryDomain*> domain_ptrs_;
};

class ElectronFactory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"electron",
         "Electron with the Plus 1",
         "The Electron with Acorn's Plus 1 (cartridges, joysticks, printer).",
         {{"model", s("Electron")}}},
        {"electron-bare",
         "Electron",
         "The Electron alone, as it came.",
         {{"model", s("Electron")}, {"plus1", SettingValue(false)}}},
        {"electron-plus3",
         "Electron with the Plus 3",
         "The Electron with the Plus 1 and the Plus 3's 3.5-inch drive (ADFS).",
         {{"model", s("Electron")}, {"plus3", s("ADFS")}}},
        {"electron-firstbyte",
         "Electron with a First Byte joystick",
         "The Electron with First Byte's joystick interface.",
         {{"model", s("Electron")}, {"first_byte", SettingValue(true)}}},
        {"electron64",
         "Electron with the Master RAM Board",
         "The Electron with Slogger's Master RAM Board.",
         {{"model", s("Electron64")}}},
    };
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "electron",
        "Electron",
        "Acorn Electron",
        "Electron",
        "Vitrine contributors",
        "The Acorn Electron, a cheaper relative of the BBC Micro, with its Plus 1 and Plus 3 expansions.",
        "Acorn",
        1983};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502A, 2 MHz", "Ferranti ULA", "Ferranti ULA", "32K", "cassette, disk (WD1770), cartridge"},
        {"Electron64", "", "", "", "64K", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    // The OS's dumps differ only at &FC00-&FEFF (its credits), which the CPU never sees: the I/O pages are there. A
    // dump read through a running machine has them garbled or zeroed; any is as good as the chip.
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"electron.os", "Electron OS 1.00", true,
         {{"2863b45dc880a7ed91ad9828795a3eb5ed0bcdd4", 16384, "OS 1.00 (I/O pages as read)", S::Ideal},
          {"a48b8fa0cfb09140e808ac8a187316c605a0b32e", 16384, "OS 1.00 (I/O pages zero)", S::Ideal},
          {"9f110b21d64dd6fa8f76c47109540de57d9ea310", 16384, "OS 1.00 (I/O pages as read)", S::Ideal},
          {"4a66c83aba07d0a8e76ed8a5545af04e11c19fdc", 32768, "OS 1.00 and BASIC II, the 32K chip (MAME's os_basic.ic2)",
           S::Ideal}}},
        {"electron.os300", "Slogger OS 3.00 (the Master RAM Board's)", false,
         {{"e759e77efd8073c74a04b3907adcca4c6edd1cc8", 16384, "OS 3.00", S::Ideal},
          {"165e42ff4164a842e56f08ebd420d5027af99fdd", 16384, "OS 3.00 (MAME's)", S::Ideal}}},
        {"electron.basic", "BASIC II", true, {{"4a7393f3a45ea309f744441c16723e2ef447a281", 16384, "BASIC II", S::Ideal}}},
        {"electron.plus1", "Plus 1 expansion ROM (Expansion 1.00)", true,
         {{"2de04ab7c81414d6c9c967f965c53fc276392463", 4096, "Expansion 1.00", S::Ideal}}},
        {"electron.adfs", "Plus 3 ADFS 1.00", false, {{"e7c7a1094d50a3579751df2007269067c8ff6812", 16384, "ADFS 1.00", S::Ideal}}},
        {"electron.dfs", "ACP 1770 DFS (for the Plus 3)", false,
         {{"eaf340b64a0a747ec479e575cc7b07cf928fd845", 16384, "ACP DFS 2.20", S::Ideal}}},
        // the Plus 1's rear socket's expansion cartridges (MAME's electron_cart list; TOSEC's Expansion Carts)
        {"electron.pegasus400", "Slogger Pegasus 400 DFS", false,
         {{"fb6c3adc719b1a2034ec15fc41ecc10345885449", 16384, "Pegasus 400 DFS 1.02", S::Ideal}}},
        {"electron.ap_adfs", "P.R.E.S. ADFS 1.15 (the Advanced Plus 3's)", false,
         {{"32007425058a7b0f8bd5c17b3c22552aa3a03eca", 16384, "ADFS 1.15", S::Ideal}}},
        {"electron.ap_dfs", "ACP 1770 DFS (the Advanced Plus 4's)", false,
         {{"666f5dc77724ae5c625d2134b34dcee78073f0e3", 16384, "ACP 1770 DFS 2.20 (MAME's)", S::Ideal},
          {"99449db032a16795efa28c211d8a257ec36c1eae", 16384, "Advanced Plus 4 (TOSEC's)", S::Acceptable},
          {"eaf340b64a0a747ec479e575cc7b07cf928fd845", 16384, "ACP DFS 2.20", S::Acceptable}}},
        {"electron.abr_utils", "ABR utilities (its battery RAM's contents as sold)", false,
         {{"b0066d9ee83a9144eb5942f106776174ae5df0d9", 16360, "ABR utilities 1.10", S::Ideal},
          {"be245a32bba1f18614963587a61bcb622f404c95", 16384, "ABR utilities 1.04", S::Acceptable}}},
        {"electron.sp0256al2", "SP0256-AL2 speech ROM (the Voxbox's)", false,
         {{"e60fcb5fa16ff3f3b69d36c7a6e955744d3feafc", 2048, "SP0256-AL2", S::Ideal}}},
        {"electron.cumana", "Cumana Floppy Disc System DFS 1.00", false,
         {{"d6f7af671bf78b3ea7b9a235d47ef8b22b9bee31", 16384, "Cumana DFS 1.00", S::Ideal}}},
        {"electron.sndexp", "Sound Expansion v1.00 ROM", false,
         {{"9f570abbff97e6615a29c9d2de5ec9f37d22c564", 8192, "Sound Expansion 1.00", S::Ideal}}},
        {"electron.sndexp3", "Sound Expansion v3.0 ROM", false,
         {{"2e409b92c97cda34ff25c2951e5f799125fe7e32", 16384, "Sound Expansion 3.0", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Electron>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    // where the Electron's keys sit on a UK PC keyboard: the cursor keys on the PC's, and on the keys their symbols
    // are (= for ^ ~, \ for | \, [ for the pound sign and {, ] for _ and })
    std::map<std::string, std::string> b{
        {"Key ESCAPE", "Escape"},      {"Key Minus", "-"},         {"Key Left", "Left, ="},
        {"Key Right", "Right, \\"},    {"Key Up", "Up, ["},        {"Key Down", "Down, ]"},
        {"Key COPY", "End"},           {"Key CAPS LK", "Tab, CapsLock, Left Alt"},
        {"Key CTRL", "Left Ctrl, Right Ctrl"},                     {"Key SemiColon", ";"},
        {"Key Colon", "'"},            {"Key RETURN", "Return"},   {"Key SHIFT", "Left Shift, Right Shift"},
        {"Key Comma", ","},            {"Key Period", "."},        {"Key Slash", "/"},
        {"Key DELETE", "Backspace"},   {"Key SPACE", "Space"},
        {"Key BREAK", "Insert"},  // (the PC's Pause is the pause hotkey, which would win)
        {"P1 Fire", "Pad1 A"},         {"P2 Fire", "Pad2 A"},
    };
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto n = "P" + std::to_string(p) + " ";
      b[n + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[n + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[n + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[n + "Right"] = pad + "Right, " + pad + "LStickRight";
    }
    for (char c = '0'; c <= '9'; ++c) b[std::string("Key ") + c] = std::string(1, c);
    for (char c = 'A'; c <= 'Z'; ++c) b[std::string("Key ") + c] = std::string(1, c);
    return b;
  }
};

} // namespace

const emu::CoreFactory& electron_factory() {
  static const ElectronFactory factory;
  return factory;
}

} // namespace vitrine::cores
