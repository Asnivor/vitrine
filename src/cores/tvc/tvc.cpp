// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
//
// Derived from: MAME @ db241df3f0
//               src/mame/videoton/tvc.cpp (the memory pages, the I/O ports, the interrupt flip-flop, the colours
// and
//               the three picture modes) and tvc_a.cpp (the tone generator)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
//
// The Videoton TV-Computer (TVC 64, TVC 64+, Russian TVC 64+). The Z80 runs at 3.125 MHz; a 6845 at 1.5625 MHz (one
// character time every two T-states) scans 64 displayed characters of 100 and 60 displayed rows of 78, four lines each:
// 512 x 240 dots and 314 lines a frame, about 49.76 Hz. Its cursor output, on the last character of the picture, is the
// frame's interrupt. Port 2 selects what is in each 16K page (see read()), port 6 the picture's mode and the volume.
// The firmware's own code confirms the keys, the cursor and the tape's ports; see docs/tvc.md.

#include "cores/tvc/tvc.h"

#include "common/hash.h"
#include "cores/tvc/cassette.h"
#include "cores/tvc/hbf.h"
#include "cores/tvc/keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/z80_tape_skip.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crtc6845/crtc6845.h"
#include "emu/core.h"
#include "emu/media_queue.h"
#include "emu/settings.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr std::int64_t kCpuHz = 3'125'000;
constexpr std::int64_t kCharCycles = 2; // CPU T-states per 6845 character
constexpr int kNominalCycles = 62'800;  // 314 lines x 100 characters x 2 T-states (49.76 Hz)
constexpr int kFirstColumn = 17;        // shown, from the HSYNC: the firmware's 64 are in the middle then
constexpr int kFirstLine = 26;          // from the VSYNC
constexpr int kFrameWidth = 640;
constexpr int kFrameHeight = 288;
constexpr int kVirtualWidth = 384; // 4:3
constexpr int kTapeTstatesPerSecond = 3'500'000;

enum class Model { Tvc64, Tvc64p, Tvc64p21, Tvc64pru };

struct Setup {
  Model model = Model::Tvc64;
  std::vector<std::uint8_t> rom_main;
  std::vector<std::uint8_t> rom_ext;
  bool hbf_fitted = false;
  std::string hbf_rom;
  bool plus = false; // a TVC 64+: 64K of picture memory
  bool accelerate = true;
};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine. The TVC 64 runs BASIC 1.2; the TVC 64+ adds BASIC 2.1 and 2.2; the Russian "
               "clone is a 64+ with its own ROMs.",
               "tvc64",
               {{"tvc64", "TVC 64 (BASIC 1.2)"},
                {"tvc64p", "TVC 64+ (BASIC 2.2)"},
                {"tvc64p21", "TVC 64+ (BASIC 2.1)"},
                {"tvc64pru", "TVC 64+ Russian"}});
    s.add_bool("hbf", "HBF floppy interface",
               "Fit the HBF expansion card: a WD1793 with its own ROM and two 5.25 inch drives. When off, "
               "the cassette's LOAD and SAVE have the machine's own loader to themselves.",
               false);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While a tape loads, the loader's waits for the signal are cut short and the tape is moved on by as much. "
               "Every bit is still read from the signal. Off, a tape loads in real time.",
               true);
    s.add_enum("hbf_rom", "HBF ROM",
               "The 16K ROM on the disk interface: VT-DOS, which LOAD and SAVE use and EXT 2 opens, or UPM, "
               "a system like CP/M that starts from its own disk.",
               "vtdos11", {{"vtdos11", "VT-DOS 1.1"}, {"vtdos12", "VT-DOS 1.2"}, {"upm", "UPM"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The tone generator's volume.", 75, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> require_firmware(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != size) {
    throw std::runtime_error(std::string("The TVC needs its firmware ") + id +
                             " (see the firmware manager; docs/tvc.md lists the files).");
  }
  return std::move(*data);
}

Setup make_setup(const CoreCreateParams& params) {
  const auto& sync = params.sync_settings;
  Setup s;
  const auto& model = sync.get_string("model");
  const char* low_id = "tvc64.d4";
  const char* high_id = "tvc64.d3";
  const char* ext_id = "tvc64.d7";
  if (model == "tvc64p") {
    s.model = Model::Tvc64p;
    low_id = "tvc64p.d6";
    high_id = "tvc64p.d4";
    ext_id = "tvc64p.d7";
  } else if (model == "tvc64p21") {
    s.model = Model::Tvc64p21;
    low_id = "tvc64p21.d6";
    high_id = "tvc64p21.d4";
    ext_id = "tvc64p21.d7";
  } else if (model == "tvc64pru") {
    s.model = Model::Tvc64pru;
    low_id = "tvc64pru.d6";
    high_id = "tvc64pru.d4";
    ext_id = "tvc64pru.d7";
  }
  const auto low = require_firmware(params, low_id, 0x2000);
  const auto high = require_firmware(params, high_id, 0x2000);
  const auto ext = require_firmware(params, ext_id, 0x2000);
  s.rom_main.resize(0x4000);
  std::copy(low.begin(), low.end(), s.rom_main.begin());
  std::copy(high.begin(), high.end(), s.rom_main.begin() + 0x2000);
  s.rom_ext = ext;
  s.plus = s.model != Model::Tvc64;
  s.hbf_fitted = sync.get_bool("hbf");
  s.hbf_rom = sync.get_string("hbf_rom");
  s.accelerate = sync.get_bool("accelerate_loaders");
  return s;
}

class Tvc;

struct CrtcListener {
  Tvc* tvc = nullptr;
  void crtc_hsync_on();
  void crtc_hsync_off() {}
  void crtc_vsync_on();
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int, int) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }
};
using Crtc = devices::Crtc6845<CrtcListener>;

struct Link {
  Tvc* m = nullptr;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

// The ROMs' waits for an edge of the tape: INC E; CALL Z,<too long>; IN A,(59h); XOR C; AND 20h; JR back, for the edge
// one way and the other. The address called is the one difference between BASIC 1.2 and the later ones.
constexpr std::array<std::uint8_t, 11> wait_edge(std::uint16_t too_long, std::uint8_t jump) {
  return {0x1C, 0xCC, static_cast<std::uint8_t>(too_long & 0xFF), static_cast<std::uint8_t>(too_long >> 8),
          0xDB, 0x59, 0xA9, 0xE6, 0x20, jump, 0xF5};
}
constexpr std::array<std::array<std::uint8_t, 11>, 4> kWaitEdges = {
    {wait_edge(0xF969, 0x28), wait_edge(0xF969, 0x20), wait_edge(0xE9B5, 0x28), wait_edge(0xE9B5, 0x20)}};
constexpr Z80TapeSkip::PollLoop poll_loop(const std::array<std::uint8_t, 11>& code) {
  return {.code = code, .cycles = 4 + 10 + 11 + 4 + 7 + 12, .fetches = 6, .counter = Cpu::E, .look = 4, .ends_at_zero = true};
}
constexpr std::array<Z80TapeSkip::PollLoop, 4> kPollLoops = {
    {poll_loop(kWaitEdges[0]), poll_loop(kWaitEdges[1]), poll_loop(kWaitEdges[2]), poll_loop(kWaitEdges[3])}};
constexpr std::int64_t kLoaderWindow = 3'125'000 / 50;

struct TapeLink final : devices::TapeHost {
  Tvc* m = nullptr;
  [[nodiscard]] std::int64_t total_cycles() const override;
};

std::uint32_t rgbi_colour(int code) {
  // Bit 0 blue, bit 1 red, bit 2 green, bit 3 full intensity.
  const std::uint32_t level = (code & 8) != 0 ? 0xFF : 0x7F;
  return 0xFF000000u | ((code & 2) != 0 ? level << 16 : 0u) | ((code & 4) != 0 ? level << 8 : 0u) |
         ((code & 1) != 0 ? level : 0u);
}

// The registers hold a colour's four bits in every other bit.
int spread_to_code(std::uint8_t value) {
  return (((value >> 6) & 1) << 3) | (((value >> 4) & 1) << 2) | (((value >> 2) & 1) << 1) | (value & 1);
}

class Tvc final : public Core,
                  private MemoryDomains,
                  private MediaBay,
                  private OnScreenKeyboard,
                  private DriveLight,
                  private TapeDeckStatus,
                  private DriveActivity,
                  private DiskInfo,
                  private Debuggable,
                  private Disassembler,
                  private Tracer,
                  private ExecHooks,
                  private CartridgeInfo {
  friend struct Link;
  friend struct CrtcListener;
  friend struct TapeLink;

public:
  explicit Tvc(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}), controller_def_("Videoton TVC Controller"),
        crtc_(Crtc::Type::Type0, crtc_listener_),
        deck_(tape_link_, static_cast<double>(kCpuHz) / kTapeTstatesPerSecond) {
    ram_.assign(0x10000, 0);
    vram_.assign(setup_.plus ? 0x10000 : 0x4000, 0);
    if (setup_.hbf_fitted) {
      hbf_ = std::make_unique<tvc::Hbf>(kCpuHz);
      const char* rom_id = setup_.hbf_rom == "upm"       ? "tvc_hbf.upm"
                           : setup_.hbf_rom == "vtdos12" ? "tvc_hbf.vtdos12"
                                                         : "tvc_hbf.vtdos11";
      hbf_->set_rom(require_firmware(params, rom_id, 0x4000));
    }
    media_slots_.assign(
        {{"tape", "Tape", {"cas", "wav", "csw", "tzx"}}, {"cart", "Cartridge", {"crt", "bin", "rom"}, false}});
    if (hbf_) {
      media_slots_.push_back({"disk1", "Disk drive 1", devices::with_flux_extensions({"dsk", "img"})});
      media_slots_.push_back({"disk2", "Disk drive 2", devices::with_flux_extensions({"dsk", "img"})});
    }
    for (const auto& key : tvc::matrix(setup_.model == Model::Tvc64pru)) {
      if (key.control[0] != '\0') {
        key_buttons_.push_back(controller_def_.add_button(key.control, "Keyboard"));
      } else {
        key_buttons_.push_back(std::nullopt);
      }
    }
    for (const char* n : {"P1 Up", "P1 Down", "P1 Left", "P1 Right", "P1 Fire", "P1 Fire 2", "P2 Up", "P2 Down",
                          "P2 Left", "P2 Right", "P2 Fire", "P2 Fire 2"}) {
      joy_buttons_.push_back(controller_def_.add_button(n, "Joysticks"));
    }
    for (const char* n :
         {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(n, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");
    crtc_listener_.tvc = this;
    tape_link_.m = this;
    synth_.set_rates(static_cast<double>(kCpuHz), kAudioSampleRate);
    put_settings(params.settings);
    power_on();
  }

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    render_ = flags.render_video;
    printer_.begin_frame();
    const bool power = input.pressed(btn_power_);
    const bool reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine();
    }
    power_held_ = power;
    reset_held_ = reset;
    read_controls(input);
    for (std::size_t b = 0; b < tape_buttons_.size(); ++b) {
      const bool down = input.pressed(tape_buttons_[b]);
      if (down && !tape_held_[b]) {
        tape_button(static_cast<int>(b));
      }
      tape_held_[b] = down;
    }
    polled_ = false;
    frame_done_ = false;
    frame_start_ = now();
    sound_clock_ = 0;

    while (!frame_done_ && now() - frame_start_ < 3 * kNominalCycles) {
      const auto t = now();
      if (crtc_enabled_ && t >= crtc_due()) {
        crtc_tick();
        continue;
      }
      if (!crtc_enabled_ && now() - frame_start_ >= kNominalCycles) {
        frame_done_ = true;
        break;
      }
      if (reset_held_) {
        cpu_.TotalExecutedCycles += std::max<std::int64_t>(1, crtc_enabled_ ? crtc_due() - t : 1);
        sound_tick(now() - frame_start_);
        continue;
      }
      sound_tick(now() - frame_start_);
      cpu_.ExecuteOne();
      if (deck_.loaded()) {
        deck_.tape_cycle();
      }
    }
    const auto frame_cycles = now() - frame_start_;
    if (hbf_) {
      hbf_->catch_up(now());
    }
    const auto cycles = static_cast<std::uint32_t>(frame_cycles);
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    cpu_.TotalExecutedCycles -= frame_cycles;
    frame_base_ += frame_cycles;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(frame_cycles)};
  }

  [[nodiscard]] VideoView video() const override {
    return {display_.data(), kFrameWidth, kFrameHeight, kFrameWidth, kVirtualWidth, kFrameHeight};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCpuHz), static_cast<std::uint64_t>(kNominalCycles)};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume"));
    sound_update_output(static_cast<std::uint32_t>(std::max<std::int64_t>(0, now() - frame_start_)));
  }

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
    case ServiceId::DriveActivity:
      return hbf_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return hbf_ ? static_cast<DiskInfo*>(this) : nullptr;
    case ServiceId::CartridgeInfo:
      return static_cast<CartridgeInfo*>(this);
    case ServiceId::Printer:
      return static_cast<Printer*>(&printer_);
    default:
      return nullptr;
    }
  }

public:
  void sync_state(StateArchive& ar) override {
    ar.section("tvc", 2, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 1, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("crtc_base", crtc_base_);
        ar.sync("crtc_index", crtc_index_);
        ar.sync("crtc_enabled", crtc_enabled_);
        ar.sync("port0", port0_);
        ar.sync("port1", port1_);
        ar.sync("port2", port2_);
        ar.sync("port3", port3_);
        ar.sync("vram_bank", vram_bank_);
        ar.sync("tape_out", tape_out_);
        ar.sync("no_interrupt", no_interrupt_);
        ar.sync("cursor", cursor_);
        ar.sync("line", line_);
        ar.sync("column", column_);
        ar.sync("mode", mode_);
        ar.sync_array("palette", std::span(palette_));
        ar.sync_array("sound_ports", std::span(sound_ports_));
        ar.sync("sound_enabled", sound_enabled_);
        ar.sync("sound_volume", sound_volume_);
        ar.sync("sound_irq_enabled", sound_irq_enabled_);
        ar.sync("sound_period", sound_period_);
        ar.sync("sound_half_period", sound_half_period_);
        ar.sync("sound_timer", sound_timer_);
        ar.sync("sound_irq_timer", sound_irq_timer_);
        ar.sync("sound_irq_period", sound_irq_period_);
        ar.sync("sound_signal", sound_signal_);
        ar.sync("sound_out", sound_out_);
        ar.sync("sound_clock", sound_clock_);
        ar.sync("volume", volume_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("matrix", std::span(matrix_));
        ar.sync("cart_size", cart_size_);
        ar.sync_vector("cart", cart_);
        ar.sync_vector("ram", ram_);
        ar.sync_vector("vram", vram_);
        if (ar.is_reading()) {
          const int pitch = (sound_ports_[0] | (sound_ports_[1] << 8)) & 0x0FFF;
          sound_freq_ = pitch == 0x0FFF ? 0.0 : 195312.5 / (4096 - pitch);
        }
      });
      crtc_.sync_state(ar);
      cpu_.sync_state(ar);
      synth_.sync_state(ar);
      printer_.sync_state(ar);
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "tvc/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
        tape_skip_.sync_state(ar);
      });
      if (hbf_) {
        ar.section("disks", 1, [&] {
          hbf_->sync_state(ar);
          for (std::size_t d = 0; d < 2; ++d) {
            disks_[d].sync_state(ar, "tvc/disk" + std::to_string(d + 1));
            if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
              load_drive(d);
            }
          }
          for (auto& q : disks_) {
            for (auto& e : q.entries()) {
              e.value->sync_writes(ar);
            }
          }
        });
      }
      if (ar.is_reading()) {
        std::fill(display_.begin(), display_.end(), 0xFF000000u);
        std::fill(picture_.begin(), picture_.end(), 0xFF000000u);
      }
    });
  }

  // ---- the bus and the memory map ----

  // Port 2: bits 3 and 4 the first page (0 the system ROM, 1 the cartridge, 2 RAM, 3 a TVC 64+'s picture memory); bit 5
  // the third (0 the picture memory, 1 RAM); bits 6 and 7 the fourth (0 the cartridge, 1 the system ROM, 2 RAM, 3 a
  // card in one of the four slots, which port 3's bits 6 and 7 select, and the extension ROM). The second page is
  // always RAM.
  [[nodiscard]] std::uint8_t cartridge(std::uint16_t off) const {
    return cart_size_ == 0 ? 0xFF : cart_[cart_size_ == 0x2000 ? off & 0x1FFFu : off];
  }
  [[nodiscard]] bool disk_card_selected() const { return hbf_ != nullptr && (port3_ & 0xC0) == 0; }

  // Port 0x0F of a TVC 64+: bits 0-1 the bank of its 64K in the first page, 2-3 in the third, 4-5 the one shown.
  [[nodiscard]] std::size_t vram_at(int shift, std::uint16_t off) const {
    return (static_cast<std::size_t>((vram_bank_ >> shift) & 3) << 14) | off;
  }

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    const std::uint16_t off = a & 0x3FFF;
    switch (a >> 14) {
    case 0:
      switch ((port2_ >> 3) & 3) {
      case 0:
        return setup_.rom_main[off];
      case 1:
        return cartridge(off);
      case 2:
        return ram_[off];
      default:
        return setup_.plus ? vram_[vram_at(0, off)] : 0xFF;
      }
    case 1:
      return ram_[0x4000 + off];
    case 2:
      return (port2_ & 0x20) != 0 ? ram_[0x8000 + off] : vram_[vram_at(2, off)];
    default:
      break;
    }
    switch (port2_ >> 6) {
    case 0:
      return cartridge(off);
    case 1:
      return setup_.rom_main[off];
    case 2:
      return ram_[0xC000 + off];
    default:
      if (off >= 0x2000) {
        return setup_.rom_ext[off - 0x2000];
      }
      return disk_card_selected() ? hbf_->read(off) : 0x00;
    }
  }

  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true);
    }
    const std::uint16_t off = a & 0x3FFF;
    switch (a >> 14) {
    case 0:
      if ((port2_ & 0x18) == 0x10) {
        ram_[off] = v;
      } else if ((port2_ & 0x18) == 0x18 && setup_.plus) {
        vram_[vram_at(0, off)] = v;
      }
      break;
    case 1:
      ram_[0x4000 + off] = v;
      break;
    case 2:
      if ((port2_ & 0x20) != 0) {
        ram_[0x8000 + off] = v;
      } else {
        vram_[vram_at(2, off)] = v;
      }
      break;
    default:
      if ((port2_ >> 6) == 2) {
        ram_[0xC000 + off] = v;
      } else if ((port2_ >> 6) == 3 && off < 0x2000 && disk_card_selected()) {
        hbf_->write(off, v);
      }
      break;
    }
  }

  // The frame's interrupt and the tone generator's share a flip-flop, which any write to port 7 sets again.
  void raise_interrupt() {
    no_interrupt_ = false;
    cpu_.FlagI = true;
  }

  std::uint8_t in(std::uint16_t port) {
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    if (low == 0x58) {
      polled_ = true;
      const int row = port3_ & 0x0F;
      return row < 10 ? matrix_[static_cast<std::size_t>(row)] : std::uint8_t{0xFF};
    }
    if (low == 0x59) {
      polled_ = true;
      // Bits 0-3 the slots' interrupts (none), 4 the flip-flop, 5 the tape, 6 the strap for colour, 7 the printer is
      // ready.
      std::uint8_t value = no_interrupt_ ? 0xDF : 0xCF;
      const bool ear = deck_.playing() && deck_.ear_bit(now());
      tape_skip_.seen(ear);
      if (ear) {
        value = static_cast<std::uint8_t>(value | 0x20);
      }
      return value;
    }
    if (low == 0x5A) {
      return hbf_ ? 0x02 : 0x00; // two bits a slot say what is in it
    }
    if (low == 0x5B) {
      sound_tick(now() - frame_start_);
      restart_tone(static_cast<std::uint32_t>(std::max<std::int64_t>(0, now() - frame_start_)));
      return 0xFF;
    }
    if (low >= 0x10 && low <= 0x1F && hbf_) {
      hbf_->catch_up(now());
      return hbf_->io_read(low);
    }
    if (low == 0x71) {
      int value = 0xFF;
      crtc_.read_port(0x0200, value);
      return static_cast<std::uint8_t>(value);
    }
    return 0xFF;
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const auto low = static_cast<std::uint8_t>(port & 0xFF);
    const auto t = static_cast<std::uint32_t>(std::max<std::int64_t>(0, now() - frame_start_));
    if (low == 0x00) {
      port0_ = v;
      return;
    }
    if (low == 0x01) {
      port1_ = v;
      printer_.data(v);
      return;
    }
    if (low == 0x02) {
      port2_ = v;
      return;
    }
    if (low == 0x03) {
      port3_ = v;
      return;
    }
    if (low >= 0x04 && low <= 0x06) {
      sound_write(static_cast<int>(low - 0x04), v, t);
      if (low == 0x06) {
        printer_.strobe((v & 0x80) == 0);
      }
      return;
    }
    if (low == 0x07) {
      no_interrupt_ = true;
      cpu_.FlagI = false;
      return;
    }
    if (low == 0x0F && setup_.plus) {
      vram_bank_ = v;
      return;
    }
    if (low >= 0x10 && low <= 0x1F && hbf_) {
      hbf_->io_write(low, v, now());
      return;
    }
    if (low == 0x50) { // any write turns the tape's output over
      tape_out_ = !tape_out_;
      if (deck_.recording()) {
        deck_.record_level(tape_out_, now());
      }
      return;
    }
    if (low >= 0x60 && low <= 0x63) {
      palette_[static_cast<std::size_t>(low - 0x60)] = v;
      return;
    }
    if (low == 0x70) {
      crtc_.write_port(0x0000, v);
      return;
    }
    if (low == 0x71) {
      crtc_.write_port(0x0100, v);
      const bool ready = crtc_.reg(0) != 0 && crtc_.reg(1) != 0 && crtc_.reg(4) != 0 && crtc_.reg(6) != 0;
      if (!crtc_enabled_ && ready) {
        crtc_enabled_ = true;
        crtc_.reset();
        crtc_base_ = now();
        crtc_index_ = 0;
      }
      return;
    }
  }

  // ---- the video ----

  [[nodiscard]] std::int64_t crtc_due() const { return crtc_base_ + crtc_index_ * kCharCycles; }

  void crtc_tick() {
    crtc_.clock();
    ++crtc_index_;
    const bool cursor = crtc_.cudisp();
    if (cursor && !cursor_) {
      raise_interrupt();
    }
    cursor_ = cursor;
    if (render_) {
      draw_character();
    }
    ++column_;
  }

  void on_hsync() {
    column_ = 0;
    ++line_;
  }

  void on_vsync() {
    line_ = 0;
    std::swap(picture_, display_);
    if (now() - frame_start_ >= kNominalCycles / 2) {
      frame_done_ = true;
    }
  }

  // Eight dots where the beam is.
  void draw_character() {
    const int x = (column_ - kFirstColumn) * 8;
    const int y = line_ - kFirstLine;
    if (x < 0 || x >= kFrameWidth || y < 0 || y >= kFrameHeight) {
      return;
    }
    auto* dots = picture_.data() + static_cast<std::size_t>(y) * kFrameWidth + static_cast<std::size_t>(x);
    if (!crtc_.disptmg()) {
      std::fill_n(dots, 8, rgbi_colour(spread_to_code(static_cast<std::uint8_t>(port0_ >> 1))));
      return;
    }
    const int ma = crtc_.vma();
    const auto off = static_cast<std::uint16_t>(((ma & 0x3F) | ((crtc_.ra() & 3) << 6) | ((ma & 0xFC0) << 2)) & 0x3FFF);
    const std::uint8_t byte = vram_[vram_at(4, off)];
    if (mode_ == 0) { // eight dots of two colours
      for (int k = 0; k < 8; ++k) {
        dots[k] = ink((byte >> (7 - k)) & 1);
      }
    } else if (mode_ == 1) { // four of four
      for (int k = 0; k < 4; ++k) {
        dots[k * 2] = dots[k * 2 + 1] = ink(((byte >> (7 - k)) & 1) | (((byte >> (3 - k)) & 1) << 1));
      }
    } else { // two of sixteen, their bits alternating
      std::fill_n(dots, 4, rgbi_colour(spread_to_code(static_cast<std::uint8_t>(byte >> 1))));
      std::fill_n(dots + 4, 4, rgbi_colour(spread_to_code(byte)));
    }
  }
  [[nodiscard]] std::uint32_t ink(int i) const {
    return rgbi_colour(spread_to_code(palette_[static_cast<std::size_t>(i)]));
  }

  // ---- the tone generator (MAME's tvc_a.cpp) ----

  void sound_write(int offset, std::uint8_t data, std::uint32_t t) {
    sound_ports_[static_cast<std::size_t>(offset)] = data;
    if (offset == 1) {
      sound_enabled_ = (data & 0x10) != 0;
    }
    if (offset == 0 || offset == 1) {
      const int pitch = (sound_ports_[0] | (sound_ports_[1] << 8)) & 0x0FFF;
      sound_freq_ = pitch == 0x0FFF ? 0.0 : 195312.5 / (4096 - pitch);
      sound_irq_enabled_ = (sound_ports_[1] & 0x20) != 0 && sound_freq_ != 0.0;
      if (sound_freq_ != 0.0) {
        sound_half_period_ = 8 * (4096 - pitch);
        sound_irq_period_ = 2 * sound_half_period_;
        sound_irq_timer_ = sound_irq_period_;
      }
      sound_update_output(t);
    } else if (offset == 2) {
      sound_volume_ = (data >> 2) & 0x0F;
      mode_ = data & 0x03;
      sound_update_output(t);
    }
  }

  // Reading port 0x5B starts the divider again: the tape's routines time each edge from it.
  void restart_tone(std::uint32_t t) {
    sound_signal_ = 1;
    sound_timer_ = sound_half_period_;
    sound_irq_timer_ = sound_irq_period_;
    sound_update_output(t);
  }

  void sound_update_output(std::uint32_t t) {
    int target = 0;
    if (sound_enabled_ && sound_freq_ != 0.0) {
      target = sound_signal_ * sound_volume_ * volume_ * 2;
    }
    const int delta = target - sound_out_;
    if (delta != 0) {
      synth_.add_delta(t, delta, delta);
      sound_out_ = target;
    }
  }

  // Advances the tone generator and its interrupt timer by the CPU cycles from sound_clock_ up to
  // `t` (counted from the start of the frame), stopping at each timer expiry so that a tone edge or
  // interrupt lands at the right T-state even when a long instruction covers several of them.
  void sound_tick(std::int64_t t) {
    while (sound_clock_ < t) {
      auto step = static_cast<int>(std::min<std::int64_t>(t - sound_clock_, 0x7FFFFFFF));
      if (sound_irq_enabled_ && sound_irq_period_ > 0) {
        step = std::min(step, std::max(sound_irq_timer_, 1));
      }
      if (sound_enabled_ && sound_freq_ != 0.0 && sound_half_period_ > 0) {
        step = std::min(step, std::max(sound_timer_, 1));
      }
      sound_clock_ += step;
      if (sound_irq_enabled_ && sound_irq_period_ > 0) {
        sound_irq_timer_ -= step;
        if (sound_irq_timer_ <= 0) {
          sound_irq_timer_ += sound_irq_period_;
          raise_interrupt();
        }
      }
      if (sound_enabled_ && sound_freq_ != 0.0 && sound_half_period_ > 0) {
        sound_timer_ -= step;
        if (sound_timer_ <= 0) {
          sound_timer_ += sound_half_period_;
          sound_signal_ = -sound_signal_;
          sound_update_output(static_cast<std::uint32_t>(sound_clock_));
        }
      }
    }
  }

  // ---- tape ----

  // Stops a recording: the deck closes the captured block and puts it at the head of the tape.
  void stop_recording() {
    if (deck_.recording()) {
      deck_.stop(false);
    }
  }

  void tape_button(int b) {
    switch (b) {
    case 0:
      deck_.play();
      break;
    case 1:
      if (deck_.recording()) {
        stop_recording();
      } else {
        deck_.stop(false);
      }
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
    const auto* e = tapes_.current_entry();
    deck_.stop(false);
    deck_.eject();
    if (e != nullptr) {
      deck_.load(e->value);
      deck_.play();
    }
  }

  // ---- media slots ----

  static constexpr std::size_t kTapeSlot = 0, kCartSlot = 1, kDiskSlot1 = 2, kDiskSlot2 = 3;

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }
  [[nodiscard]] bool disk_slot(std::size_t slot) const { return hbf_ && slot >= kDiskSlot1 && slot <= kDiskSlot2; }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    hbf_->drives[d].disk = e != nullptr ? e->value : nullptr;
  }

  void load_cart() {
    const auto* e = carts_.current_entry();
    if (e != nullptr) {
      cart_ = e->value;
      cart_size_ = static_cast<int>(cart_.size());
    } else {
      cart_.clear();
      cart_size_ = 0;
    }
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (disk_slot(slot)) {
      std::shared_ptr<devices::FluxDisk> disk;
      try {
        disk = tvc::Hbf::load_disk(image, name);
      } catch (const std::exception& e) {
        throw std::runtime_error(e.what());
      }
      const auto d = slot - kDiskSlot1;
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto at = disks_[d].add(std::move(name), hash, std::move(disk));
      if (!disks_[d].current()) {
        select(slot, at);
      }
      return at;
    }
    if (slot == kCartSlot) {
      if (image.size() != 0x2000 && image.size() != 0x4000) {
        throw std::runtime_error("not a TVC cartridge: " + std::to_string(image.size()) + " bytes");
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto at = carts_.add(std::move(name), hash, std::move(image));
      if (!carts_.current()) {
        select(slot, at);
      }
      return at;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("no such slot on this TVC");
    }
    std::vector<devices::TapeBlock> blocks;
    std::string extension;
    if (const auto dot = name.find_last_of('.'); dot != std::string::npos) {
      extension = name.substr(dot + 1);
      std::transform(extension.begin(), extension.end(), extension.begin(),
                     [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    }
    try {
      if (extension == "cas" || (image.size() >= 0x90 && image[0] == 0x11)) {
        blocks = tvc::read_tvc_cas(image);
      } else {
        blocks = devices::read_tape(image);
      }
    } catch (const std::exception& e) {
      throw std::runtime_error(e.what());
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto at = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(slot, at);
    }
    return at;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (disk_slot(slot)) {
      hbf_->catch_up(now());
      disks_[slot - kDiskSlot1].set_current(index);
      load_drive(slot - kDiskSlot1);
      return;
    }
    if (slot == kCartSlot) {
      carts_.set_current(index);
      load_cart();
      return;
    }
    if (slot != kTapeSlot) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (disk_slot(slot)) {
      auto& q = disks_[slot - kDiskSlot1];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[slot - kDiskSlot1] = q.current();
      return;
    }
    if (slot == kCartSlot) {
      if (carts_.current() == index) {
        select(slot, std::nullopt);
      }
      carts_.remove(index);
      return;
    }
    if (slot != kTapeSlot) {
      return;
    }
    if (tapes_.current() == index) {
      select(slot, std::nullopt);
    }
    tapes_.remove(index);
    in_deck_ = tapes_.current();
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - kDiskSlot1].names();
    }
    if (slot == kCartSlot) {
      return carts_.names();
    }
    return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
  }

  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - kDiskSlot1].current();
    }
    if (slot == kCartSlot) {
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
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = disk_slot(slot) ? disks_[slot - kDiskSlot1].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = disk_slot(slot) ? disks_[slot - kDiskSlot1].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return disk_slot(slot) ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (disk_slot(slot)) {
      const auto& q = disks_[slot - kDiskSlot1];
      if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      if (auto captured = devices::written_capture(*q.entries()[index].value, q.entries()[index].name)) {
        return captured;
      }
      const auto image = tvc::Hbf::write_disk(*q.entries()[index].value);
      if (!image) {
        return std::nullopt;
      }
      return Written{*image, "dsk"};
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- DriveLight, TapeDeckStatus ----

  [[nodiscard]] bool light_on() const override {
    return deck_.playing() || (hbf_ && (hbf_->drives[0].motor_on || hbf_->drives[1].motor_on));
  }
  [[nodiscard]] std::string light_label() const override {
    return hbf_ && (hbf_->drives[0].motor_on || hbf_->drives[1].motor_on) ? "Disk" : "Tape";
  }
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : deck_.blocks()) {
      std::string title;
      for (const auto& [kind, value] : b.info) {
        if (kind == devices::TapeInfo::Title) {
          title = value;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(b.type) : title);
    }
    return out;
  }
  [[nodiscard]] double position_seconds() const override {
    return static_cast<double>(deck_.elapsed_tstates()) / kTapeTstatesPerSecond;
  }
  [[nodiscard]] double length_seconds() const override {
    return static_cast<double>(deck_.length_tstates()) / kTapeTstatesPerSecond;
  }
  [[nodiscard]] Controls controls() const override {
    return {"Play Tape", "Stop Tape", "Rewind Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveActivity, DiskInfo ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (!hbf_) {
      return out;
    }
    for (const auto& drive : hbf_->drives) {
      DriveActivity::Drive a;
      a.kind = "5.25inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 6;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return hbf_ ? 2 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    if (!hbf_ || drive < 0 || drive > 1) {
      return {};
    }
    const auto& d = hbf_->drives[static_cast<std::size_t>(drive)];
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!hbf_ || drive < 0 || drive > 1) {
      return std::nullopt;
    }
    const auto d = static_cast<std::size_t>(drive);
    const devices::FluxDisk* disk = hbf_->drives[d].disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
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
  [[nodiscard]] std::string drive_slot_id(int drive) const override { return drive == 0 ? "disk1" : "disk2"; }

  // ---- OnScreenKeyboard and CartridgeInfo ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return tvc::keyboard_rows(setup_.model == Model::Tvc64pru);
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"tvc"}; }
  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    if (cart_size_ == 0) {
      return std::nullopt;
    }
    CartridgeInfo::Report r;
    if (const auto* e = carts_.current_entry()) {
      r.name = e->name;
    }
    r.type = "TVC cartridge";
    r.rom = cart_size_ == 0x2000 ? "8K (mirrored)" : "16K";
    return r;
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override { return {}; }

  // ---- Debuggable, Disassembler, Tracer, ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    const auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    return {{"A", c.Regs[Cpu::A], 8},
            {"F", c.Regs[Cpu::F], 8},
            {"AF", r16(Cpu::F, Cpu::A), 16},
            {"BC", r16(Cpu::C, Cpu::B), 16},
            {"DE", r16(Cpu::E, Cpu::D), 16},
            {"HL", r16(Cpu::L, Cpu::H), 16},
            {"IX", r16(Cpu::Ixl, Cpu::Ixh), 16},
            {"IY", r16(Cpu::Iyl, Cpu::Iyh), 16},
            {"SP", r16(Cpu::SPl, Cpu::SPh), 16},
            {"PC", r16(Cpu::PCl, Cpu::PCh), 16},
            {"I", c.Regs[Cpu::I], 8},
            {"R", c.Regs[Cpu::R], 8},
            {"Shadow AF", r16(Cpu::F_s, Cpu::A_s), 16},
            {"Shadow BC", r16(Cpu::C_s, Cpu::B_s), 16},
            {"Shadow DE", r16(Cpu::E_s, Cpu::D_s), 16},
            {"Shadow HL", r16(Cpu::L_s, Cpu::H_s), 16},
            {"IM", static_cast<std::uint64_t>(c.InterruptMode()), 8},
            {"IFF1", c.IFF1() ? 1u : 0u, 1},
            {"IFF2", c.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& c = cpu_;
    const auto v16 = static_cast<std::uint16_t>(value);
    const auto v8 = static_cast<std::uint16_t>(value & 0xFF);
    struct Pair {
      std::string_view name;
      std::uint16_t lo, hi;
    };
    static constexpr Pair kPairs[] = {
        {"AF", Cpu::F, Cpu::A},     {"BC", Cpu::C, Cpu::B},     {"DE", Cpu::E, Cpu::D},     {"HL", Cpu::L, Cpu::H},
        {"IX", Cpu::Ixl, Cpu::Ixh}, {"IY", Cpu::Iyl, Cpu::Iyh}, {"SP", Cpu::SPl, Cpu::SPh}, {"PC", Cpu::PCl, Cpu::PCh}};
    for (const auto& p : kPairs) {
      if (name == p.name) {
        c.set_reg16(p.lo, p.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", Cpu::A}, {"F", Cpu::F}, {"I", Cpu::I}, {"R", Cpu::R}};
    for (const auto& s : kSingles) {
      if (name == s.name) {
        c.Regs[s.r] = v8;
        return true;
      }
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
    return [this](std::uint16_t a) { return peek_bus(a); };
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const { return read(a); }
  void exec_fetch(std::uint16_t pc) {
    if (!setup_.accelerate || !deck_.playing() || deck_.recording()) {
      return;
    }
    tape_skip_.at_instruction(cpu_, deck_, {now()}, pc, [this](std::uint16_t a) { return peek_bus(a); });
    constexpr std::uint8_t kHalt = 0x76;
    if (tape_skip_.loading(now()) && peek_bus(pc) == kHalt) {
      shorten_sleep();
    }
  }

  // Between two edges the loader sleeps until the tone generator's interrupt: the interrupt is brought forward, and the
  // tape moved on by as much.
  void shorten_sleep() {
    constexpr int kLeft = 16;
    if (!sound_irq_enabled_ || sound_irq_timer_ <= kLeft) {
      return;
    }
    std::int64_t skipped = sound_irq_timer_ - kLeft;
    sound_irq_timer_ = kLeft;
    while (skipped > 0) {
      const std::int64_t edge = deck_.cycles_to_next_edge(now());
      if (edge < 0) {
        return;
      }
      if (skipped < edge) {
        deck_.advance(now(), skipped);
        return;
      }
      deck_.skip_edge(now(), 0);
      skipped -= edge;
    }
  }

  // ---- MemoryDomains ----

  struct SystemBusDomain final : MemoryDomain {
    Tvc* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override { m->write(static_cast<std::uint16_t>(a), v); }
  };
  struct CrtcDomain final : MemoryDomain {
    const Tvc* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "6845 Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 18; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < 18 ? m->crtc_.reg(static_cast<int>(a)) : 0;
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override;
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- power and reset ----

  void power_on() {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0x00});
    std::fill(vram_.begin(), vram_.end(), std::uint8_t{0x00});
    tape_out_ = true;
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    crtc_.hard_reset();
    crtc_enabled_ = false;
    port0_ = 0;
    port1_ = 0;
    port2_ = 0x00;
    port3_ = 0;
    vram_bank_ = 0;
    no_interrupt_ = true;
    cursor_ = false;
    line_ = column_ = 0;
    mode_ = 0;
    palette_ = {0x00, 0x55, 0x50, 0x44};
    sound_ports_ = {0, 0, 0};
    sound_enabled_ = false;
    sound_freq_ = 0.0;
    sound_volume_ = 0;
    sound_irq_enabled_ = false;
    sound_period_ = 0;
    sound_half_period_ = 0;
    sound_irq_period_ = 0;
    sound_timer_ = 0;
    sound_irq_timer_ = 0;
    sound_signal_ = 1;
    sound_clock_ = 0;
    sound_out_ = 0;
    synth_.clear();
    matrix_.fill(0xFF);
    if (hbf_) {
      hbf_->reset(now());
    }
    crtc_base_ = now();
    crtc_index_ = 0;
    std::fill(display_.begin(), display_.end(), 0xFF000000u);
    std::fill(picture_.begin(), picture_.end(), 0xFF000000u);
    cpu_.FlagI = false;
  }

  // ---- the controls ----

  void read_controls(const InputFrame& input) {
    polled_ = false;
    matrix_.fill(0xFF);
    for (std::size_t i = 0; i < key_buttons_.size(); ++i) {
      if (!key_buttons_[i] || !input.pressed(*key_buttons_[i])) {
        continue;
      }
      const auto& key = tvc::matrix(setup_.model == Model::Tvc64pru)[i];
      if (key.row < 10 && key.bit < 8) {
        matrix_[static_cast<std::size_t>(key.row)] =
            static_cast<std::uint8_t>(matrix_[static_cast<std::size_t>(key.row)] & ~(1u << key.bit));
      }
    }
    // The first stick shares its line with the keyboard's own; the second has the last.
    static constexpr int kStickBits[6] = {1, 2, 6, 5, 3, 4};
    for (std::size_t i = 0; i < joy_buttons_.size(); ++i) {
      if (input.pressed(joy_buttons_[i])) {
        matrix_[8 + i / 6] = static_cast<std::uint8_t>(matrix_[8 + i / 6] & ~(1u << kStickBits[i % 6]));
      }
    }
  }

  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  // ---- the machine ----
  Setup setup_;
  Cpu cpu_;
  CrtcListener crtc_listener_;
  Crtc crtc_{Crtc::Type::Type0, crtc_listener_};
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> vram_;
  std::unique_ptr<tvc::Hbf> hbf_;
  ParallelPrinter printer_; // what is sent to it goes to the host
  std::uint8_t port0_ = 0, port1_ = 0, port2_ = 0, port3_ = 0, vram_bank_ = 0;
  bool tape_out_ = true, no_interrupt_ = true, cursor_ = false;
  int mode_ = 0;
  std::array<std::uint8_t, 4> palette_{0x00, 0x55, 0x50, 0x44};

  // video
  std::vector<std::uint32_t> picture_ = std::vector<std::uint32_t>(std::size_t(kFrameWidth) * kFrameHeight);
  std::vector<std::uint32_t> display_ = std::vector<std::uint32_t>(std::size_t(kFrameWidth) * kFrameHeight);
  bool render_ = true;

  // timing
  std::int64_t frame_base_ = 0;
  std::int64_t frame_start_ = 0;
  std::int64_t crtc_base_ = 0;
  std::int64_t crtc_index_ = 0;
  bool crtc_enabled_ = false;
  bool frame_done_ = false;

  // sound (MAME's tvc_a.cpp)
  std::array<std::uint8_t, 3> sound_ports_{};
  bool sound_enabled_ = false;
  double sound_freq_ = 0.0;
  int sound_volume_ = 0;
  bool sound_irq_enabled_ = false;
  int sound_period_ = 0, sound_half_period_ = 0, sound_irq_period_ = 0;
  int sound_timer_ = 0, sound_irq_timer_ = 0;
  int sound_signal_ = 1;
  int sound_out_ = 0;
  std::int64_t sound_clock_ = 0;
  int volume_ = 75;
  devices::StereoSynth synth_;
  std::span<const std::int16_t> audio_;

  // the tape
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow};
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};

  // the cartridge
  MediaQueue<std::vector<std::uint8_t>> carts_;
  std::vector<std::uint8_t> cart_;
  int cart_size_ = 0;

  // the disks
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  // the keys and joysticks
  ControllerDefinition controller_def_;
  std::vector<std::optional<std::size_t>> key_buttons_;
  std::vector<std::size_t> joy_buttons_;
  std::array<std::uint8_t, 10> matrix_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;
  bool power_held_ = false, reset_held_ = false;
  bool polled_ = false;
  FrameCounters counters_;
  std::vector<MediaSlot> media_slots_;

  // debug hooks
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  int line_ = 0, column_ = 0; // since the last VSYNC and HSYNC

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain vram_domain_{"Video RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  SystemBusDomain bus_domain_;
  CrtcDomain crtc_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

std::span<MemoryDomain* const> Tvc::domains() {
  if (domain_ptrs_.empty()) {
    ram_domain_.rebind(ram_);
    vram_domain_.rebind(vram_);
    rom_domain_.rebind(setup_.rom_main);
    bus_domain_.m = this;
    crtc_domain_.m = this;
    domain_ptrs_ = {&bus_domain_, &ram_domain_, &vram_domain_, &rom_domain_, &crtc_domain_};
  }
  return domain_ptrs_;
}

void CrtcListener::crtc_vsync_on() { tvc->on_vsync(); }
void CrtcListener::crtc_hsync_on() { tvc->on_hsync(); }

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
void Link::OnExecFetch(std::uint16_t a) { m->exec_fetch(a); }
void Link::IRQACKCallback() {}
std::int64_t TapeLink::total_cycles() const { return m->now(); }

class TvcFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Videoton ");
    presets.push_back({"tvc64p-hbf",
                       "Videoton TVC 64+ with the HBF disk interface",
                       "The TVC 64+ (BASIC 2.2) with the HBF floppy interface.",
                       {{"model", emu::SettingValue(std::string("tvc64p"))}, {"hbf", emu::SettingValue(true)}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"tvc",
                                "Videoton TV-Computer",
                                "Videoton TV-Computer",
                                "Videoton TV-Computer",
                                "Vitrine contributors",
                                "Videoton's Hungarian TV-Computer: the TVC 64 (BASIC 1.2) and the TVC 64+ "
                                "(BASIC 2.1 and 2.2) with a Z80, 6845 graphics in 2, 4 and 16 colours, "
                                "cassette, cartridges and the HBF floppy interface.",
                                "Videoton",
                                1986};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.125 MHz", "Motorola 6845 CRTC", "4-bit volume and a tone counter",
         "64K, 16K for the picture", "cassette, cartridge, disk (WD1793)"},
        {"tvc64p|tvc64p21|tvc64pru", "", "", "", "64K, 64K for the picture", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"tvc64.d3",
         "TVC 64 BASIC 1.2 upper ROM (D3, 8K)",
         false,
         {{"d9a1905cf55c532b3380c83158fb5254ee503829", 8192, "tvc12_d3.64k", KnownDump::Status::Ideal}}},
        {"tvc64.d4",
         "TVC 64 BASIC 1.2 lower ROM (D4, 8K)",
         false,
         {{"c333318c1c6185aae2d3dfb86d55e3a4a3071a73", 8192, "tvc12_d4.64k", KnownDump::Status::Ideal}}},
        {"tvc64.d7",
         "TVC 64 boot/monitor ROM (D7, 8K)",
         false,
         {{"54b29c9ca9942f04620fbf3edab3b8e3cd21c194", 8192, "tvc12_d7.64k", KnownDump::Status::Ideal}}},
        {"tvc64p.d4",
         "TVC 64+ BASIC 2.2 upper ROM (D4, 8K)",
         false,
         {{"e5c8a6db506836a327d901387a8dc8c681a272db", 8192, "tvc22_d4.64k", KnownDump::Status::Ideal}}},
        {"tvc64p.d6",
         "TVC 64+ BASIC 2.2 lower ROM (D6, 8K)",
         false,
         {{"bdc7eda5fd53f806dca8c4929ee498e8e59eb787", 8192, "tvc22_d6.64k", KnownDump::Status::Ideal}}},
        {"tvc64p.d7",
         "TVC 64+ BASIC 2.2 boot/monitor ROM (D7, 8K)",
         false,
         {{"abf119cf947ea32defd08b29a8a25d75f6bd4987", 8192, "tvc22_d7.64k", KnownDump::Status::Ideal}}},
        {"tvc64p21.d4",
         "TVC 64+ BASIC 2.1 upper ROM (D4, 8K)",
         false,
         {{"c8ca8d5a4d092604de01e2cafc2a2dabe94e6380", 8192, "tvc21_d4.64k", KnownDump::Status::Ideal}}},
        {"tvc64p21.d6",
         "TVC 64+ BASIC 2.1 lower ROM (D6, 8K)",
         false,
         {{"7b27a91504dd864170451949ada5f938d6532cae", 8192, "tvc21_d6.64k", KnownDump::Status::Ideal}}},
        {"tvc64p21.d7",
         "TVC 64+ BASIC 2.1 boot ROM (the 64+ set's D7, 8K)",
         false,
         {{"abf119cf947ea32defd08b29a8a25d75f6bd4987", 8192, "tvc22_d7.64k", KnownDump::Status::Ideal}}},
        {"tvc64pru.d4",
         "Russian TVC 64+ upper ROM (D4, 8K)",
         false,
         {{"665a1b8c80b6ad82090803621f0c73ef9243c7d4", 8192, "tvcru_d4.bin", KnownDump::Status::Ideal}}},
        {"tvc64pru.d6",
         "Russian TVC 64+ lower ROM (D6, 8K)",
         false,
         {{"9bebb6c8f03f9641bd35c9fd45ffc13a48e5c572", 8192, "tvcru_d6.bin", KnownDump::Status::Ideal}}},
        {"tvc64pru.d7",
         "Russian TVC 64+ boot/monitor ROM (D7, 8K)",
         false,
         {{"c49662af9f6653347ead641e85777c3463cc161b", 8192, "tvcru_d7.bin", KnownDump::Status::Ideal}}},
        {"tvc_hbf.vtdos11",
         "HBF VT-DOS 1.1 ROM (16K)",
         false,
         {{"96c4154c04086c537ae1272fe051a256d2f5be3f", 16384, "hbf.rom", KnownDump::Status::Ideal}}},
        {"tvc_hbf.upm",
         "HBF UPM ROM (16K)",
         false,
         {{"f92df6074b07f5f19e8c96ff1315da0cfeec9f74", 16384, "d_tvcupm.128", KnownDump::Status::Ideal}}},
        {"tvc_hbf.vtdos12",
         "HBF VT-DOS 1.2 ROM (16K)",
         false,
         {{"07bf39b633a564f98dd4b2e93bd889501b341550", 16384, "d_tvcdos.128", KnownDump::Status::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Tvc>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Control", "Left Ctrl, Right Ctrl"},
        {"Key Alt", "Left Alt, Right Alt"},
        {"Key Delete", "Backspace"},
        {"Key Escape", "Escape"},
        {"Key Shift Lock", "CapsLock"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Left", "Left"},
        {"Key Right", "Right"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Minus", "-"},
        {"Key Caret", "="},
        {"Key At", "`"},
        {"Key Semicolon", ";"},
        {"Key Less", "/"},
        {"Key Backslash", "\\"},
        {"Key Bracket Left", "["},
        {"Key Bracket Right", "]"},
        {"Key Asterisk", "', Keypad *"},
        {"P1 Up", "Pad1 Up"},
        {"P1 Down", "Pad1 Down"},
        {"P1 Left", "Pad1 Left"},
        {"P1 Right", "Pad1 Right"},
        {"P1 Fire", "Pad1 A"},
        {"P1 Fire 2", "Pad1 B"},
        {"P2 Up", "Pad2 Up"},
        {"P2 Down", "Pad2 Down"},
        {"P2 Left", "Pad2 Left"},
        {"P2 Right", "Pad2 Right"},
        {"P2 Fire", "Pad2 A"},
        {"P2 Fire 2", "Pad2 B"},
        {"Key Insert", "Insert"},
        {"Key Underscore", "Keypad -"},
        {"Key Colon", "'"},
        {"Key Slash", "/"},
        {"Key Delete Character", "Delete"},
        {"Key Delete Line", "End"},
        {"Key Insert Line", "Home"},
        {"Key Insert Character", "Page Up"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    b["Key I Acute"] = "Right Alt+I";
    b["Key O Acute"] = "Right Alt+O";
    b["Key O Diaeresis"] = "Right Alt+0";
    b["Key U Diaeresis"] = "Right Alt+9";
    b["Key E Acute"] = "Right Alt+E";
    b["Key U Double Acute"] = "Right Alt+J";
    b["Key A Acute"] = "Right Alt+A";
    b["Key O Double Acute"] = "Right Alt+P";
    b["Key U Acute"] = "Right Alt+U";
    return b;
  }
};

} // namespace

const emu::CoreFactory& tvc_factory() {
  static const TvcFactory factory;
  return factory;
}

} // namespace vitrine::cores
