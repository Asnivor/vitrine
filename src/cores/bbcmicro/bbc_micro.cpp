// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The BBC Micro (see docs/bbcmicro.md). The machine is in machine.h; this is the core around it:
// settings, the controller, the firmware, the media slots and the services.

#include "cores/bbcmicro/bbc_micro.h"

#include "common/hash.h"
#include "cores/bbcmicro/keyboard.h"
#include "cores/bbcmicro/machine.h"
#include "devices/cpu/m6502/m6502_disassembler.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/acorn/acorn_formats.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using bbc::Model;

constexpr int kCpuHz = 2'000'000;
constexpr int kNominalFrame = 40'000;  // 312.5 lines of 64 us at 2 MHz: an interlaced field, 50 Hz

constexpr std::array<const char*, 9> kTapeControls = {"Play Tape",       "Stop Tape",       "RTZ Tape",
                                                      "Record Tape",     "Insert Next Tape", "Insert Previous Tape",
                                                      "Next Tape Block", "Prev Tape Block", "Get Tape Status"};

// ---- settings ----

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("machine", "Model",
               "The BBC to emulate. The Model B is the default: most software was written for it. The Model A "
               "has 16K. The B+ adds 32K of shadow and private RAM; the Master 128 has the 65C12, 128K and a "
               "battery-backed clock; the Master Compact is the Master on a smaller board, with 3.5\" discs. "
               "Olivetti's Prodest PC 128 S is the Master Compact as sold in Italy.",
               "B",
               {{"B", "Model B"},
                {"A", "Model A"},
                {"BPlus", "Model B+ 64K"},
                {"Master128", "Master 128"},
                {"MasterCompact", "Master Compact"},
                {"PC128S", "Olivetti Prodest PC 128 S"}});
    s.add_enum("master_mos", "Master MOS",
               "The Master 128's operating system: MOS 3.20, as it shipped, or the later 3.50.", "MOS320",
               {{"MOS320", "MOS 3.20"}, {"MOS350", "MOS 3.50"}});
    s.add_enum("second_processor", "Second processor",
               "A second processor on the Tube: Acorn's 6502 Second Processor (a 65C02 at 3 MHz with 64K of its "
               "own), which the co-processor versions of Elite and other games need. Its client ROM, Tube 1.10, "
               "is needed then. Or Torch's Z80 Communicator in the Tube's socket (a Z80 at 4 MHz with 64K), which "
               "runs CP/M's programs under Torch's own CPN from Torch's own discs: *CPN starts it. It needs Acorn's "
               "1770 or 8271 disc interface, its own ROM and the MCP ROM for that interface.",
               "None",
               {{"None", "None"}, {"6502", "6502 Second Processor"}, {"TorchZ80", "Torch Z80 Communicator"}})
        .option_models("second_processor", "TorchZ80", {"B", "BPlus", "Master128"});
    s.add_enum("disc_interface", "Disc interface",
               "The disc interface fitted to a Model A or B, with its filing system ROM: Acorn's 1770 board (DFS "
               "2.26), the original Intel 8271 (DFS 0.90: for discs whose protection needs the 8271), Opus's "
               "DDOS, Watford's DDFS, or none (tape only). The B+ and the Masters have their own.",
               "Acorn1770",
               {{"Acorn1770", "Acorn 1770 (DFS 2.26)"}, {"Acorn8271", "Acorn 8271 (DFS 0.90)"},
                {"Opus", "Opus 1770 (DDOS 3.45)"},
                {"Watford", "Watford 1770 (DDFS 1.53)"}, {"None", "None"}});
    s.add_bool("auto_tape", "Auto start/stop tape",
               "Start the tape when the machine closes the cassette motor relay, and stop it when it opens it, as "
               "a recorder plugged into the motor socket does.",
               true);
    s.add_bool("amx_mouse", "AMX mouse",
               "An AMX mouse on the user port, for AMX Art, Stop Press and the like (not on the Master Compact). A "
               "click on the running picture gives it the host's mouse.",
               false);
    s.add_bool("printer", "Printer",
               "A parallel printer on the printer port, printing to a file: the MOS prints to it (VDU 2, *FX5,1, its "
               "default) as it acknowledges each byte (the GUI keeps each print job in userdata/printer; the CLI's "
               "--printer names the file). Without it the MOS waits for a printer that never answers.",
               false);
    s.add_bool("music5000", "Music 5000",
               "A Hybrid Music 5000 synthesiser (or Acorn's Music 500, the same hardware) on the 1 MHz bus: sixteen "
               "channels of wavetable synthesis in stereo, played by Hybrid's Ample. Its software (the Ample ROM or "
               "the Music System disc) isn't included.",
               false);
    s.add_bool("speech", "Speech",
               "Acorn's speech system on a Model B or B+: the TMS5220 speech processor in its sockets, with PHROM "
               "A, the word ROM recorded by the newsreader Kenneth Kendall. The MOS finds it at start-up and drives "
               "it through OSBYTEs 158 and 159. PHROM A is needed then.",
               false);
    s.add_bool("boot_on_break", "Boot on BREAK",
               "Boot the disc in drive 0 on BREAK and at power-on, without holding SHIFT (SHIFT+BREAK then "
               "doesn't). On the Model A, B and B+ this is the keyboard link that reverses SHIFT+BREAK; on the "
               "Master it is *CONFIGURE BOOT. Off, as the machines shipped: SHIFT+BREAK boots a disc.",
               false);
    s.add_enum("startup_mode", "Startup mode",
               "The keyboard links of the Model A, B and B+ (the eight DIP switches at the front of the board): "
               "the screen mode the machine starts in. The Master keeps it in its CMOS memory instead.",
               "7",
               {{"0", "MODE 0"}, {"1", "MODE 1"}, {"2", "MODE 2"}, {"3", "MODE 3"}, {"4", "MODE 4"},
                {"5", "MODE 5"}, {"6", "MODE 6"}, {"7", "MODE 7"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The SN76489's volume.", 75, 0, 100);
    s.add_enum("display", "Monitor or TV",
               "What the BBC is plugged into, and the bezel drawn round it: the Microvitec Cub (the classic school "
               "monitor, through the RGB socket) or a TV through the UHF modulator.",
               "Cub", {{"Cub", "Microvitec Cub colour monitor"}, {"TV", "TV through the modulator"}});
    s.add_int("monitor_brightness", "Monitor brightness", "The Cub's brightness: turning it up lifts the black level.",
              0, -100, 100);
    s.add_bool("blend_frames", "Blend frames",
               "Each field mixed with the one before, as the tube's persistence mixes them: an interlaced picture "
               "(mode 7's rounded characters) shows both fields steady, as on the Cub.",
               true);
    return s;
  }();
  return schema;
}

Model model_of(const std::string& v) {
  if (v == "A") return Model::A;
  if (v == "BPlus") return Model::BPlus;
  if (v == "Master128") return Model::Master128;
  if (v == "MasterCompact") return Model::MasterCompact;
  if (v == "PC128S")
    return Model::PC128S;
  return Model::B;
}

std::string hex(std::uint64_t v, int digits) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%0*llX", digits, static_cast<unsigned long long>(v));
  return buf;
}

class BbcMicro final : public Core,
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
                       private SoundChipLog,
                       private SaveRam,
                       private emu::Printer {
public:
  explicit BbcMicro(const CoreCreateParams& params) : controller_def_("BBC Micro Controller") {
    const auto& sync = params.sync_settings;
    message_ = params.message;
    bbc::Config config;
    config.model = model_of(sync.get_string("machine"));
    model_ = config.model;

    const auto firmware = [&](std::string_view id, const char* what) {
      auto rom = params.firmware ? params.firmware(id) : std::nullopt;
      if (!rom) {
        throw std::runtime_error(std::string("The ") + what + " is missing (" + std::string(id) +
                                 "): see the firmware manager.");
      }
      return std::move(*rom);
    };
    switch (config.model) {
    case Model::A:
    case Model::B:
      config.mos = firmware("bbc.os12", "OS 1.20 ROM");
      config.roms[15] = firmware("bbc.basic2", "BASIC II ROM");
      break;
    case Model::BPlus:
      config.mos = firmware("bbc.bplusmos", "B+ MOS ROM");
      config.roms[15] = firmware("bbc.basic2", "BASIC II ROM");
      break;
    case Model::Master128: {
      const bool v350 = sync.get_string("master_mos") == "MOS350";
      const std::string p = v350 ? "bbc.m128_350_" : "bbc.m128_320_";
      const char* label = v350 ? "MOS 3.50" : "MOS 3.20";
      const auto rom = [&](const char* part) {
        return firmware(p + part, (std::string(label) + " " + part + " ROM").c_str());
      };
      config.mos = rom("mos");
      config.roms[15] = rom("terminal");
      config.roms[14] = rom("view");
      config.roms[13] = rom("adfs");
      config.roms[12] = rom("basic4");
      config.roms[11] = rom("edit");
      config.roms[10] = rom("viewsheet");
      config.roms[9] = rom("dfs");
      for (int b = 4; b <= 7; ++b) {
        config.sideways_ram[static_cast<std::size_t>(b)] = true;
      }
      // the CMOS as b2 configures a Master: BASIC, DFS, MODE 7, the floppy drive, no Tube
      config.cmos.assign(50, 0);
      config.cmos[5] = 0xC9;         // LANG 12 (BASIC IV), FS 9 (DFS)
      config.cmos[6] = 0xFF;         // INSERT 0-7
      config.cmos[7] = 0xFF;         // INSERT 8-15
      config.cmos[10] = 0x17;        // MODE 7, SHADOW 0, TV 0,1
      config.cmos[11] = 0x80;        // FLOPPY
      config.cmos[12] = 55;          // DELAY 55
      config.cmos[13] = 0x03;        // REPEAT 3
      config.cmos[15] = 1 << 5;      // PRINT 1, NOTUBE
      config.cmos[16] = 0x02;        // LOUD
      break;
    }
    case Model::MasterCompact:
    case Model::PC128S:
      if (config.model == Model::PC128S) {
        // one chip: the MOS, then ADFS, BASIC and the utilities in the sockets 13 to 15
        const auto rom = firmware("bbc.pc128s", "Olivetti PC 128 S ROM (MOS I5.10C)");
        const auto part = [&](std::size_t n) {
          const auto from = rom.begin() + static_cast<std::ptrdiff_t>(n * 0x4000);
          return std::vector<std::uint8_t>(from, from + 0x4000);
        };
        config.mos = part(0);
        config.roms[13] = part(1);
        config.roms[14] = part(2);
        config.roms[15] = part(3);
      } else {
        config.mos = firmware("bbc.compact_mos", "Master Compact MOS 5.10 ROM");
        config.roms[15] = firmware("bbc.compact_utils", "Master Compact utilities ROM");
        config.roms[14] = firmware("bbc.compact_basic4", "Master Compact BASIC IV ROM");
        config.roms[13] = firmware("bbc.compact_adfs", "Master Compact ADFS ROM");
      }
      for (int b = 4; b <= 7; ++b) {
        config.sideways_ram[static_cast<std::size_t>(b)] = true;
      }
      // the EEPROM as b2 configures a Compact: BASIC, ADFS, MODE 7, &B0 at 127 marking it valid
      config.cmos.assign(128, 0);
      config.cmos[5] = 0xED;    // LANG 14 (BASIC IV), FS 13 (ADFS)
      config.cmos[6] = 0xFF;    // INSERT 0-7
      config.cmos[7] = 0xFF;    // INSERT 8-15
      config.cmos[10] = 0x17;   // MODE 7, SHADOW 0, TV 0,1
      config.cmos[11] = 0xC0;   // FLOPPY, NODIR
      config.cmos[12] = 55;     // DELAY 55
      config.cmos[13] = 0x03;   // REPEAT 3
      config.cmos[15] = 0x01;   // TUBE
      config.cmos[16] = 0x02;   // LOUD
      config.cmos[127] = 0xB0;  // valid, for MOS 5.10
      if (config.model == Model::PC128S) {
        // as the PC 128 S's own reset writes it: mode 129, noise, and 32h to mark it valid
        config.cmos[1] = 0xFE;
        config.cmos[3] = 0xEB;
        config.cmos[10] = 0xF9;
        config.cmos[11] = 0xE3;
        config.cmos[12] = 0x20;
        config.cmos[13] = 0x08;
        config.cmos[14] = 0x0A;
        config.cmos[15] = 0x2C;
        config.cmos[16] = 0x80;
        config.cmos[18] = 0x03;
        config.cmos[19] = 0x04;
        config.cmos[127] = 0x32;
      }
      break;
    }
    // the disc interface and its filing system, in socket 14
    switch (config.model) {
    case Model::A:
    case Model::B: {
      const auto& di = sync.get_string("disc_interface");
      if (di == "Opus") {
        config.disc = bbc::DiscInterface::Opus1770;
        config.roms[14] = firmware("bbc.opus_ddos345", "Opus DDOS 3.45 ROM");
      } else if (di == "Watford") {
        config.disc = bbc::DiscInterface::Watford1770;
        config.roms[14] = firmware("bbc.watford_ddfs153", "Watford DDFS 1.53 ROM");
      } else if (di == "Acorn8271") {
        config.disc = bbc::DiscInterface::Acorn8271;
        config.roms[14] = firmware("bbc.dfs090", "Acorn DFS 0.90 ROM");
      } else if (di == "Acorn1770") {
        config.disc = bbc::DiscInterface::Acorn1770;
        config.roms[14] = firmware("bbc.dfs226", "Acorn 1770 DFS 2.26 ROM");
      }
      break;
    }
    case Model::BPlus:
      config.disc = bbc::DiscInterface::Acorn1770;
      config.roms[14] = firmware("bbc.dfs226", "Acorn 1770 DFS 2.26 ROM");
      break;
    default: config.disc = bbc::DiscInterface::Master; break;
    }
    if (!bbc::is_master(config.model)) {
      // the links read back inverted: all open is mode 7
      const int mode = std::stoi(sync.get_string("startup_mode"));
      config.startup_links = static_cast<std::uint8_t>((mode ^ 7) & 7);
      if (sync.get_bool("boot_on_break")) {
        config.startup_links |= 0x08;  // the link that reverses SHIFT+BREAK (*FX255 bit 3)
      }
    } else if (sync.get_bool("boot_on_break") && config.cmos.size() > 16) {
      config.cmos[16] |= 0x10;  // *CONFIGURE BOOT
    }
    config.auto_tape = sync.get_bool("auto_tape");
    config.amx_mouse = sync.get_bool("amx_mouse") && !bbc::is_compact(config.model);
    config.printer = sync.get_bool("printer");
    config.music5000 = sync.get_bool("music5000");
    if (sync.get_bool("speech") && (config.model == Model::B || config.model == Model::BPlus)) {
      config.phrom = firmware("bbc.phrom_a", "Acorn speech system PHROM A");
    }
    if (sync.get_string("second_processor") == "6502") {
      config.tube_rom = firmware("bbc.tube110", "6502 Second Processor client ROM (Tube 1.10)");
      if (config.cmos.size() > 15) {
        config.cmos[15] |= 0x01;  // *CONFIGURE TUBE (the Masters' default is NOTUBE)
      }
    }
    if (sync.get_string("second_processor") == "TorchZ80") {
      fit_torch_card(config, firmware);
    }
    machine_ = std::make_unique<bbc::Machine>(std::move(config));
    machine_->printed.reserve(bbc::Machine::kPrintedRoom);
    build_controller();
    if (machine_->has_disc()) {
      for (int d = 0; d < 2; ++d) {
        drive_slot_[static_cast<std::size_t>(d)] = media_slots_.size();
        media_slots_.push_back(
            {d == 0 ? "drive_0" : "drive_1", d == 0 ? "Drive 0" : "Drive 1",
             devices::with_flux_extensions({"ssd", "dsd", "fsd", "adf", "ads", "adm", "adl", "td0"})});
      }
    }
    tape_slot_ = media_slots_.size();
    media_slots_.push_back({"tape", "Tape", {"uef", "csw", "wav"}});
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
  [[nodiscard]] Rational refresh_rate() const override { return Rational{kCpuHz, kNominalFrame}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    auto& m = *machine_;
    m.set_volume(static_cast<int>(s.get_int("volume")));
    m.monitor.set_brightness(static_cast<int>(s.get_int("monitor_brightness")));
    m.monitor.set_blend_frames(s.get_bool("blend_frames"));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("bbcmicro", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.sync_array("held", std::span(held_));
      // the media are not in the state; which were queued and which were in is
      ar.section("media", 1, [&] {
        tapes_.sync_state(ar, "bbcmicro/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        for (std::size_t d = 0; d < disks_.size(); ++d) {
          disks_[d].sync_state(ar, "bbcmicro/disk" + std::to_string(d));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
        }
      });
      machine_->sync_state(ar);
      // what the machine wrote to every disc in the queues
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
    case ServiceId::DriveActivity: return machine_->has_disc() ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo: return machine_->has_disc() ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::OnScreenKeyboard: return static_cast<OnScreenKeyboard*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler: return static_cast<Disassembler*>(this);
    case ServiceId::Tracer: return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks: return static_cast<ExecHooks*>(this);
    case ServiceId::SoundChipLog: return static_cast<SoundChipLog*>(this);
    case ServiceId::Printer: return machine_->config().printer ? static_cast<emu::Printer*>(this) : nullptr;
    case ServiceId::SaveRam: return machine_->cmos().empty() ? nullptr : static_cast<SaveRam*>(this);
    default: return nullptr;
    }
  }

  // ---- SaveRam: the Master's CMOS, its *CONFIGURE settings ----
  [[nodiscard]] std::string save_ram_name() const override {
    const auto model = machine_->model();
    return std::string(model == Model::PC128S          ? "PC128S"
                       : model == Model::MasterCompact ? "MasterCompact"
                                                       : "Master128") +
           "-cmos";
  }
  [[nodiscard]] std::vector<std::uint8_t> save_ram() const override { return machine_->cmos(); }
  void load_save_ram(std::span<const std::uint8_t> data) override { machine_->set_cmos(data); }

  // ---- SoundChipLog: the SN76489 at 4 MHz ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    return {{SoundChipLog::Kind::Sn76489, 4'000'000, 0}};
  }
  [[nodiscard]] std::uint32_t log_hz() const override { return kCpuHz; }
  void set_chip_logging(bool on) override {
    machine_->chip_logging = on;
    machine_->chip_log.clear();
    if (on) {
      machine_->chip_log.reserve(1 << 14);
    }
  }
  [[nodiscard]] std::span<const SoundChipLog::Write> chip_writes() const override { return machine_->chip_log; }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return machine_->printed; }
  [[nodiscard]] std::uint32_t logged_frame_cycles() const override {
    return static_cast<std::uint32_t>(machine_->last_frame_cycles());
  }
  [[nodiscard]] std::vector<std::uint8_t> chip_registers(SoundChipLog::Kind chip) const override {
    if (chip != SoundChipLog::Kind::Sn76489) {
      return {};
    }
    // the bytes that set every latch
    const auto r = machine_->sn.restore_bytes();
    return {r.begin(), r.end()};
  }

private:
  // Torch's Z80 Communicator, with the version of its host's ROM, MCP, that knows the disc controller: MCP reads the
  // discs itself. Its socket is above the DFS's, as it hides the Tube's start-up call from the ROMs below it (the
  // MOS takes the card's VIA for a Tube ULA); BASIC stays the language at power-on.
  template <class Firmware>
  void fit_torch_card(bbc::Config& config, const Firmware& firmware) const {
    constexpr std::size_t kDfsSocket = 14, kFreeSocket = 13, kMasterSocket = 8;
    std::vector<std::uint8_t> mcp;
    if (config.model == Model::Master128) {
      mcp = firmware("bbc.torch_mcp122abm", "Torch MCP 1.22 ROM (Master 128)");
    } else if (config.disc == bbc::DiscInterface::Acorn8271) {
      mcp = firmware("bbc.torch_mcp120cbl", "Torch MCP 1.20 ROM (8271)");
    } else if (config.disc == bbc::DiscInterface::Acorn1770) {
      mcp = firmware("bbc.torch_mcp121abw", "Torch MCP 1.21 ROM (1770)");
    } else {
      say("The Torch Z80 Communicator needs Acorn's 1770 or 8271 disc interface: left out");
      return;
    }
    config.torch_rom = firmware("bbc.torch_cccp102", "Torch Z80 Communicator ROM (CCCP 1.02)");
    if (config.model == Model::Master128) {
      config.roms[kMasterSocket] = std::move(mcp);
      return;
    }
    config.roms[kFreeSocket] = std::move(config.roms[kDfsSocket]);
    config.roms[kDfsSocket] = std::move(mcp);
  }

  void say(const std::string& text) const {
    if (message_) {
      message_(text);
    }
  }

  // ---- the controller ----

  void build_controller() {
    const bool master = bbc::is_master(model_);
    for (const auto& k : bbc::keys()) {
      if (k.master_only && !master) {
        continue;
      }
      const auto index = controller_def_.add_button(k.control, "Keyboard");
      if (k.code < 0) {
        btn_break_ = index;
      } else {
        key_buttons_.push_back({index, k.code});
      }
    }
    if (bbc::is_compact(model_)) {
      for (const char* b : {"P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 Fire"}) {
        compact_joystick_.push_back(controller_def_.add_button(b, "Joystick"));
      }
    } else if (model_ != Model::A) {
      // the analogue port's two joysticks, as switched ones: each direction drives its pot to the end
      for (int p = 0; p < 2; ++p) {
        const std::string n = "P" + std::to_string(p + 1) + " ";
        const std::string cat = "Joystick " + std::to_string(p + 1);
        for (const char* d : {"Up", "Down", "Left", "Right", "Fire"}) {
          analogue_[static_cast<std::size_t>(p)].push_back(controller_def_.add_button(n + d, cat));
        }
      }
    }
    if (machine_->config().amx_mouse) {
      // relative: the movement a frame, in the mouse's counts
      mouse_x_ = static_cast<int>(controller_def_.add_axis("Mouse X", {-127, 127, 0}, "Mouse"));
      mouse_y_ = static_cast<int>(controller_def_.add_axis("Mouse Y", {-127, 127, 0}, "Mouse"));
      for (const char* b : {"Mouse Left", "Mouse Middle", "Mouse Right"}) {
        mouse_buttons_.push_back(controller_def_.add_button(b, "Mouse"));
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
    // the cassette recorder's keys
    for (std::size_t t = 0; t < tape_buttons_.size(); ++t) {
      const bool down = input.pressed(tape_buttons_[t]);
      const bool fresh = down && !held_[1 + t];
      held_[1 + t] = down;
      if (!fresh) {
        continue;
      }
      switch (t) {
      case 0: m.tape_play(); break;
      case 1: m.tape_stop(); break;
      case 2: m.deck.rewind(); break;
      case 4:
      case 5:
        if (const auto n = tapes_.neighbour(t == 4)) {
          select(tape_slot_, *n);
        }
        break;
      case 6: m.deck.skip_block(true); break;
      case 7: m.deck.skip_block(false); break;
      case 3: m.deck.record(); break;  // RECORD with PLAY: what the ACIA sends goes onto the tape (decision 20)
      default: break;  // Get Tape Status: nothing to do
      }
    }
    if (mouse_x_ >= 0) {
      std::uint8_t buttons = 0;
      for (std::size_t b = 0; b < mouse_buttons_.size(); ++b) {
        if (input.pressed(mouse_buttons_[b])) {
          buttons = static_cast<std::uint8_t>(buttons | (1 << b));
        }
      }
      m.move_mouse(input.axis(static_cast<std::size_t>(mouse_x_)), input.axis(static_cast<std::size_t>(mouse_y_)), buttons);
    }
    m.clear_keys();
    for (const auto& [index, code] : key_buttons_) {
      if (input.pressed(index)) {
        m.set_key(code, true);
      }
    }
    if (bbc::is_compact(model_)) {
      std::uint8_t bits = 0;
      for (std::size_t i = 0; i < compact_joystick_.size(); ++i) {
        if (input.pressed(compact_joystick_[i])) {
          bits = static_cast<std::uint8_t>(bits | (1 << i));
        }
      }
      m.compact_joystick = bits;
    } else if (model_ != Model::A) {
      // channel 0 and 1: joystick 1's X and Y, 2 and 3 joystick 2's; left and up read high
      std::uint8_t fire = 0;
      for (std::size_t p = 0; p < 2; ++p) {
        const auto& b = analogue_[p];
        const bool up = input.pressed(b[0]), down = input.pressed(b[1]), left = input.pressed(b[2]),
                   right = input.pressed(b[3]);
        m.adc.channels[p * 2] = static_cast<std::uint16_t>(left ? 1023 : right ? 0 : 512);
        m.adc.channels[p * 2 + 1] = static_cast<std::uint16_t>(up ? 1023 : down ? 0 : 512);
        if (input.pressed(b[4])) {
          fire = static_cast<std::uint8_t>(fire | (1 << p));
        }
      }
      m.joystick_fire = fire;
    }
  }

  // ---- MediaBay ----

  void load_tape() {
    in_deck_ = tapes_.current();
    if (const auto* e = tapes_.current_entry()) {
      machine_->deck.load(e->value);
    } else {
      machine_->deck.eject();
    }
  }

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] int drive_of(std::size_t slot) const {
    for (int d = 0; d < 2; ++d) {
      if (drive_slot_[static_cast<std::size_t>(d)] == slot) {
        return d;
      }
    }
    return -1;
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    machine_->insert_disk(static_cast<int>(d), e != nullptr ? e->value : nullptr);
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (const int d = drive_of(slot); d >= 0) {
      std::shared_ptr<devices::FluxDisk> disk;
      try {
        if (devices::is_acorn_disc_name(name)) {
          disk = std::make_shared<devices::FluxDisk>(devices::load_acorn_disc(name, image));
        } else if (devices::is_known_disk_image(image)) {
          disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
        } else {
          throw std::runtime_error(name + " is not a disc image the BBC reads");
        }
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      auto& queue = disks_[static_cast<std::size_t>(d)];
      const auto index = queue.add(std::move(name), hash, std::move(disk));
      if (!queue.current()) {
        select(slot, index);
      }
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
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == tape_slot_) {
      tapes_.set_current(index);
      load_tape();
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
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[static_cast<std::size_t>(d)] = q.current();
      return;
    }
    if (slot != tape_slot_) {
      return;
    }
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].names();
    }
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (const int d = drive_of(slot); d >= 0) {
      return disks_[static_cast<std::size_t>(d)].current();
    }
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  // A disk the machine wrote to, back as a file (decision 20): its own format, or an SSD (a DSD with two sides).
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return drive_of(slot) >= 0 ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (slot == tape_slot_) {
      // the tape in the deck, recorded on: its whole signal as a CSW
      if (tapes_.current() != index || !machine_->deck.has_recordings()) {
        return std::nullopt;
      }
      return Written{devices::write_csw(machine_->deck.blocks()), "csw"};
    }
    const int d = drive_of(slot);
    const auto* q = d >= 0 ? &disks_[static_cast<std::size_t>(d)] : nullptr;
    if (q == nullptr || index >= q->entries().size()) {
      return std::nullopt;
    }
    const auto& e = q->entries()[index];
    if (!e.value || !e.value->has_writes()) {
      return std::nullopt;
    }
    return devices::write_disk_image(*e.value, e.name, "ssd");
  }

  bool set_write_protected(std::size_t slot, bool on) override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= machine_->deck.blocks().size()) {
      return false;
    }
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
        if (kind == devices::TapeInfo::Program) {
          name += ": " + value;
        }
      }
      out.push_back(std::move(name));
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override { return static_cast<double>(machine_->deck.elapsed_tstates()) / 3'500'000.0; }
  [[nodiscard]] double length_seconds() const override { return static_cast<double>(machine_->deck.length_tstates()) / 3'500'000.0; }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] bool tape_recording() const override { return machine_->deck.recording(); }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};  // (as a recording is written back)
  }

  // ---- DriveLight: the cassette motor's LED ----

  [[nodiscard]] bool light_on() const override { return machine_->tape_motor() || machine_->fdc_active(); }
  // what the light is showing: the cassette motor while it runs and no disc is busy
  [[nodiscard]] std::string light_label() const override {
    return machine_->fdc_active() || (machine_->has_disc() && !machine_->tape_motor()) ? "Disc" : "Tape";
  }

  // ---- DriveActivity and DiskInfo: the 5.25" drives (the Compact's 3.5") ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (int d = 0; d < 2; ++d) {
      const auto& drive = machine_->drive(d);
      DriveActivity::Drive a;
      a.kind = bbc::is_compact(machine_->model()) ? "3.5inch" : "5.25inch";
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
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_[d] || disk->changes() != report_changes_[d]) {
      report_disk_[d] = disk;
      report_changes_[d] = disk->changes();  // (re-read once the machine has written to it)
      std::string name;
      if (const auto c = disks_[d].current(); c && *c < disks_[d].entries().size()) {
        name = disks_[d].entries()[*c].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }

  // ---- OnScreenKeyboard ----

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return bbc::keyboard_rows(keyboard_style().shape);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {model_ == Model::Master128 ? "master" : bbc::is_compact(model_) ? "compact" : "bbc"};
  }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    std::vector<std::string> keys;
    if (machine_->caps_led()) {
      keys.emplace_back("Key CAPS LOCK");
    }
    if (machine_->shift_lock_led()) {
      keys.emplace_back("Key SHIFT LOCK");
    }
    return keys;
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = machine_->cpu;
    return {{"A", c.A, 8},
            {"X", c.X, 8},
            {"Y", c.Y, 8},
            {"S", c.S, 8},
            {"P", c.P, 8},
            {"PC", c.PC, 16},
            {"Latch", static_cast<std::uint64_t>(machine_->addressable_latch()), 8}};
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
    if (name == "Latch") {
      machine_->set_addressable_latch(v8);
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return machine_->cycles(); }

  [[nodiscard]] std::string cpu_name() const override { return bbc::is_master(model_) ? "65C12" : "6502"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto d = devices::disassemble_m6502(static_cast<std::uint16_t>(address), peek(), variant());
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
    if (!hook) {
      machine_->io_write_hook = nullptr;
      return true;
    }
    machine_->io_write_hook = [h = std::move(hook)](std::uint16_t a, std::uint8_t v) { h(a, v); };
    return true;
  }
  // The CPU's data reads and writes (not its opcode fetches): the debugger's Read and Write watchpoints.
  bool set_ram_access_hook(std::function<void(std::uint64_t address, bool write)> hook) override {
    machine_->mem_access_hook = std::move(hook);
    return true;
  }
  void hook_cpu() {
    auto& m = *machine_;
    if (!trace_sink_ && !exec_hook_ && !step_hook_) {
      m.step_hook = nullptr;
      return;
    }
    m.step_hook = [this](std::uint16_t pc, bool interrupt) {
      if (trace_sink_) {
        if (interrupt) {
          trace_sink_({"====IRQ====", {}});
        }
        const auto& c = machine_->cpu;
        const auto d = devices::disassemble_m6502(pc, peek(), variant());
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
      if (exec_hook_) {
        exec_hook_(pc);
      }
      if (step_hook_) {
        step_hook_({pc, 0x100u + machine_->cpu.S, interrupt});
      }
    };
  }
  [[nodiscard]] devices::M6502Variant variant() const {
    return bbc::is_master(model_) ? devices::M6502Variant::Cmos65C12 : devices::M6502Variant::Nmos6502;
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek() const {
    return [m = machine_.get()](std::uint16_t a) { return m->peek(a); };
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(std::span(machine_->ram).first(model_ == Model::A ? 0x4000 : 0x8000));
      domain_ptrs_ = {&ram_domain_, &bus_domain_};
      if (machine_->torch) {
        torch_domain_.rebind(machine_->torch->ram());
        domain_ptrs_.push_back(&torch_domain_);
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  std::unique_ptr<bbc::Machine> machine_;
  Model model_ = Model::B;
  MessageSink message_;
  FrameCounters counters_;
  std::span<const std::int16_t> audio_;

  ControllerDefinition controller_def_;
  int mouse_x_ = -1, mouse_y_ = -1;         // the AMX mouse's axes, when fitted
  std::vector<std::size_t> mouse_buttons_;  // left, middle, right
  std::vector<std::pair<std::size_t, int>> key_buttons_;
  std::size_t btn_break_ = 0, btn_power_ = 0;
  std::array<std::vector<std::size_t>, 2> analogue_;
  std::vector<std::size_t> compact_joystick_;
  std::array<bool, 10> held_{};  // power, 9 tape

  std::vector<std::size_t> tape_buttons_;
  std::vector<MediaSlot> media_slots_;
  std::size_t tape_slot_ = 0;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  std::array<std::size_t, 2> drive_slot_{~std::size_t{0}, ~std::size_t{0}};
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain torch_domain_{"Torch Z80 RAM", {}};
  // The 6502's view: RAM (shadow as the running code sees it), the paged ROM, the MOS and the I/O
  // registers, read without side effects; writes go to RAM only.
  class BusDomain final : public MemoryDomain {
  public:
    explicit BusDomain(const std::unique_ptr<bbc::Machine>& m) : m_(m) {}
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return m_->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      if ((address & 0xFFFF) < 0x8000) {
        m_->ram[address & 0x7FFF] = value;
      }
    }

  private:
    const std::unique_ptr<bbc::Machine>& m_;
  };
  BusDomain bus_domain_{machine_};
  std::vector<MemoryDomain*> domain_ptrs_;
};

class BbcMicroFactory final : public CoreFactory {
public:
  // The models, and the setups their owners commonly had (docs/machine-configuration.md §4).
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto s = [](const char* v) { return SettingValue(std::string(v)); };
    return {
        {"b", "BBC Micro Model B", "The Model B with Acorn's 1770 disc interface.", {{"machine", s("B")}}},
        {"b-8271",
         "Model B with the 8271",
         "The Model B with Acorn's original 8271 disc interface (DFS 0.90).",
         {{"machine", s("B")}, {"disc_interface", s("Acorn8271")}}},
        {"b-tape",
         "Model B with no disc interface",
         "The Model B on cassette alone.",
         {{"machine", s("B")}, {"disc_interface", s("None")}}},
        {"b-6502",
         "Model B with a 6502 Second Processor",
         "The Model B with Acorn's 6502 Second Processor on the Tube.",
         {{"machine", s("B")}, {"second_processor", s("6502")}}},
        {"b-torch",
         "Model B with a Torch Z80",
         "The Model B with Torch's Z80 Communicator: *CPN starts its CP/M.",
         {{"machine", s("B")}, {"second_processor", s("TorchZ80")}}},
        {"b-watford",
         "Model B with Watford's disc system",
         "The Model B with Watford Electronics' double-density DFS, whose *MLOAD and *MRUN many games on disc use.",
         {{"machine", s("B")}, {"disc_interface", s("Watford")}}},
        {"b-music5000",
         "Model B with the Music 5000",
         "The Model B with Hybrid Music's Music 5000 synthesiser.",
         {{"machine", s("B")}, {"music5000", SettingValue(true)}}},
        {"b-speech",
         "Model B with speech",
         "The Model B with Acorn's speech upgrade (TMS5220).",
         {{"machine", s("B")}, {"speech", SettingValue(true)}}},
        {"a", "BBC Micro Model A", "The Model A: 16K and no disc interface as sold.", {{"machine", s("A")}}},
        {"bplus", "BBC Micro B+", "The B+ with 64K and the 1770.", {{"machine", s("BPlus")}}},
        {"master128", "BBC Master 128", "The Master 128.", {{"machine", s("Master128")}}},
        {"mastercompact",
         "BBC Master Compact",
         "The Master Compact with its 3.5-inch drive.",
         {{"machine", s("MasterCompact")}}},
        {"pc128s",
         "Olivetti Prodest PC 128 S",
         "The Master Compact as Olivetti sold it in Italy.",
         {{"machine", s("PC128S")}}},
    };
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"bbcmicro",
                                "BBC",
                                "BBC Micro",
                                "BBC Micro",
                                "Vitrine contributors",
                                "The Model B, A and B+, the Master 128, the Master Compact and Olivetti's PC 128 S.",
                                "Acorn",
                                1981};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "MOS 6502A, 2 MHz", "Motorola 6845 CRTC, Acorn video ULA, Mullard SAA5050 teletext",
         "Texas Instruments SN76489", "32K", "cassette, disk (Intel 8271 or WD1770)"},
        {"A", "", "", "", "16K", "cassette"},
        {"BPlus", "MOS 6512A (a 6502), 2 MHz", "", "", "64K", "cassette, disk (WD1770)"},
        {"Master128", "65SC12 (a CMOS 6502), 2 MHz", "", "", "128K", "cassette, disk (WD1770), cartridge"},
        {"MasterCompact", "65SC12 (a CMOS 6502), 2 MHz", "", "", "128K", "3.5-inch disk (WD1770)"},
        {"PC128S", "65SC12 (a CMOS 6502), 2 MHz", "", "", "128K", "3.5-inch disk (WD1770)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    // required: the Model B's (the default); the other models' are checked as the model is built
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"bbc.os12",
         "OS 1.20 (Model A and B)",
         true,
         {{"0d9bcaf6a393c9ce2359ed700ddb53c232c2c45d", 16384, "OS 1.20", S::Ideal}}},
        {"bbc.basic2", "BASIC II", true, {{"4a7393f3a45ea309f744441c16723e2ef447a281", 16384, "BASIC II", S::Ideal}}},
        {"bbc.bplusmos",
         "B+ MOS",
         false,
         {{"1a663b9d1022aeea65f07d3d1d6e0a4ad81c0330", 16384, "B+ MOS 2.00", S::Ideal}}},
        {"bbc.dfs090",
         "Acorn DFS 0.90 (the 8271)",
         false,
         {{"5cc0f14b8f46855c70eaa653cca4ad079b458732", 8192, "DFS 0.90", S::Ideal}}},
        {"bbc.phrom_a",
         "Acorn speech system PHROM A (TMS6100, CM62024)",
         false,
         {{"b369809275cb67dfd8a749265e91adb2d2558ae6", 16384, "PHROM A", S::Ideal}}},
        {"bbc.tube110",
         "6502 Second Processor client ROM (Tube 1.10)",
         false,
         {{"5f461811edd22c08d5fb0e13a7bae99ee571c9f6", 2048, "Tube 1.10", S::Ideal}}},
        {"bbc.torch_cccp102",
         "Torch Z80 Communicator ROM (CCCP 1.02)",
         false,
         {{"e6ee738e5f2f8556002b79d18caa8ef21f14e08d", 8192, "CCCP 1.02", S::Ideal}}},
        {"bbc.torch_mcp120cbl",
         "Torch MCP 1.20 (Model B with the 8271)",
         false,
         {{"2e54ef15692ba7dd9fcfd1ef0d660464a772b156", 16384, "MCP 1.20 CBL", S::Ideal}}},
        {"bbc.torch_mcp121abw",
         "Torch MCP 1.21 (Model B and B+ with the 1770)",
         false,
         {{"27172e29f1020147c7ae52111b4234ee4a22e627", 16384, "MCP 1.21 ABW", S::Ideal}}},
        {"bbc.torch_mcp122abm",
         "Torch MCP 1.22 (Master 128)",
         false,
         {{"35843ace281494ab40463a69a263244d0cb0ecd6", 16384, "MCP 1.22 ABM", S::Ideal}}},
        {"bbc.dfs226",
         "Acorn 1770 DFS 2.26",
         true,
         {{"cf2ebc422a8d24ec6f1a0320520c38a0e704109a", 16384, "DFS 2.26", S::Ideal}}},
        {"bbc.opus_ddos345",
         "Opus DDOS 3.45",
         false,
         {{"1c5a68e08abbb7ffe663151c59088f750d2287a9", 16384, "DDOS 3.45", S::Ideal}}},
        {"bbc.watford_ddfs153",
         "Watford DDFS 1.53",
         false,
         {{"6719dc958f2631e6dc8f045429797b289bfe649a", 16384, "DDFS 1.53", S::Ideal}}},
        {"bbc.m128_320_mos",
         "Master 128 MOS 3.20",
         false,
         {{"04d5876999f93fc61a18f172b1fbb3b75db733ac", 16384, "MOS 3.20", S::Ideal}}},
        {"bbc.m128_320_terminal",
         "Master 128 MOS 3.20 Terminal",
         false,
         {{"d990f41a3a0605127083a3cf7a3a676dd30423ef", 16384, "Terminal", S::Ideal}}},
        {"bbc.m128_320_view",
         "Master 128 MOS 3.20 VIEW",
         false,
         {{"14820174e8ea802f1ae95186285a4592fd519699", 16384, "VIEW", S::Ideal}}},
        {"bbc.m128_320_adfs",
         "Master 128 MOS 3.20 ADFS",
         false,
         {{"7557e99be10d81c0395df2dc6c2f8e2f95896c29", 16384, "ADFS", S::Ideal}}},
        {"bbc.m128_320_basic4",
         "Master 128 MOS 3.20 BASIC IV",
         false,
         {{"c45fd3c0abdcd32b78d2288addd2a777b19e9a1d", 16384, "BASIC IV", S::Ideal}}},
        {"bbc.m128_320_edit",
         "Master 128 MOS 3.20 EDIT",
         false,
         {{"96d209441f4cabacf3d4e8e9da68cce918ea923e", 16384, "EDIT", S::Ideal}}},
        {"bbc.m128_320_viewsheet",
         "Master 128 MOS 3.20 ViewSheet",
         false,
         {{"b7e85a55f517959912422b02248a03a4d32f6998", 16384, "ViewSheet", S::Ideal}}},
        {"bbc.m128_320_dfs",
         "Master 128 MOS 3.20 DFS",
         false,
         {{"cff80460954b3b9f75c83bd6a301c45d24d118a6", 16384, "DFS", S::Ideal}}},
        {"bbc.m128_350_mos",
         "Master 128 MOS 3.50",
         false,
         {{"3b6f5a82a4581da9a0a4ccd203571141720ddbd2", 16384, "MOS 3.50", S::Ideal}}},
        {"bbc.m128_350_terminal",
         "Master 128 MOS 3.50 Terminal",
         false,
         {{"4ca97b439e8bcecb56531dc3864c1e5778099762", 16384, "Terminal", S::Ideal}}},
        {"bbc.m128_350_view",
         "Master 128 MOS 3.50 VIEW",
         false,
         {{"313a248dadcd9e0a3a25032c3d2cf388bee7432c", 16384, "VIEW", S::Ideal}}},
        {"bbc.m128_350_adfs",
         "Master 128 MOS 3.50 ADFS",
         false,
         {{"c81cf13f11d9783efbebebc63f5525f4373f7cd7", 16384, "ADFS", S::Ideal}}},
        {"bbc.m128_350_basic4",
         "Master 128 MOS 3.50 BASIC IV",
         false,
         {{"8e9d3eeba3797d966505a538252c73222cb5d202", 16384, "BASIC IV", S::Ideal}}},
        {"bbc.m128_350_edit",
         "Master 128 MOS 3.50 EDIT",
         false,
         {{"85519afe983a5a4cee33d4c061bc4a0c77eef922", 16384, "EDIT", S::Ideal}}},
        {"bbc.m128_350_viewsheet",
         "Master 128 MOS 3.50 ViewSheet",
         false,
         {{"7e97cd3539ab973f898bae17714285a6e85042ea", 16384, "ViewSheet", S::Ideal}}},
        {"bbc.m128_350_dfs",
         "Master 128 MOS 3.50 DFS",
         false,
         {{"0a1cc8747e49390ae0d80458649ab1df0fbd8372", 16384, "DFS", S::Ideal}}},
        {"bbc.compact_mos",
         "Master Compact MOS 5.10",
         false,
         {{"844b056bcfb4a585fc5fd0f0bdfd8a849e686ce2", 16384, "MOS 5.10", S::Ideal}}},
        {"bbc.compact_utils",
         "Master Compact utilities",
         false,
         {{"8134476d88509b024fbc81cba1b4e89cb8e3d655", 16384, "Utilities", S::Ideal}}},
        {"bbc.compact_basic4",
         "Master Compact BASIC IV",
         false,
         {{"2278018884c65ef7b4edd174505ac1138e4dc2db", 16384, "BASIC IV", S::Ideal}}},
        {"bbc.compact_adfs",
         "Master Compact ADFS",
         false,
         {{"a080fff109e19d189c324eb8537e1764b6fb0a01", 16384, "ADFS", S::Ideal}}},
        {"bbc.pc128s",
         "Olivetti PC 128 S ROM (MOS I5.10C, ADFS, BASIC, utilities)",
         false,
         {{"ad231ed21a55e493b553703285530d1cacd3de7a", 65536, "MOS I5.10C", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<BbcMicro>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    // where the BBC's keys sit, on a UK PC keyboard
    std::map<std::string, std::string> b{
        {"Key f0", "F10"},
        {"Key f1", "F1"},
        {"Key f2", "F2"},
        {"Key f3", "F3"},
        {"Key f4", "F4"},
        {"Key f5", "F5"},
        {"Key f6", "F6"},
        {"Key f7", "F7"},
        {"Key f8", "F8"},
        {"Key f9", "F9"},
        {"Key Keypad Plus", "Keypad +"},
        {"Key Keypad Minus", "Keypad -"},
        {"Key Keypad Star", "Keypad *"},
        {"Key Keypad Slash", "Keypad /"},
        {"Key Keypad Hash", "Home"},
        {"Key Keypad Comma", "Page Up"},
        {"Key Keypad Stop", "Keypad ."},
        {"Key Keypad DELETE", "Delete"},
        {"Key Keypad RETURN", "Keypad Enter"},
        {"Mouse Left", "Mouse Left"},
        {"Mouse Middle", "Mouse Middle"},
        {"Mouse Right", "Mouse Right"},
        {"Key ESCAPE", "Escape"},
        {"Key Minus", "-"},
        {"Key Caret", "="},
        {"Key Backslash", "\\"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key TAB", "Tab"},
        {"Key At", "["},
        {"Key LeftBracket", "]"},
        {"Key Underscore", "#"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key CAPS LOCK", "CapsLock"},
        {"Key CTRL", "Left Ctrl, Right Ctrl"},
        {"Key SemiColon", ";"},
        {"Key Colon", "'"},
        {"Key RightBracket", "Right Alt"},
        {"Key RETURN", "Return"},
        {"Key SHIFT LOCK", "Left Alt"},
        {"Key SHIFT", "Left Shift, Right Shift"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key DELETE", "Backspace"},
        {"Key COPY", "End"},
        {"Key SPACE", "Space"},
        {"Key BREAK", "Insert"}, // (the PC's Pause is a hotkey too)
        {"P1 Fire", "Pad1 A"},
        {"P2 Fire", "Pad2 A"},
    };
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto n = "P" + std::to_string(p) + " ";
      b[n + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[n + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[n + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[n + "Right"] = pad + "Right, " + pad + "LStickRight";
    }
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
      b[std::string("Key Keypad ") + c] = std::string("Keypad ") + c;
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& bbcmicro_factory() {
  static const BbcMicroFactory factory;
  return factory;
}

} // namespace vitrine::cores
