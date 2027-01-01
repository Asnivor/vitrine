// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Sord M5 (1983). Vitrine's own, written from the machine's manual and the monitor ROM's own code (read at
// &1598-&17C0 for the cassette, the CTC init at &1C2 and the keyboard scan), with MAME's m5 driver (BSD-3-Clause)
// read for the ports, the memory expansion modules and the input map. See docs/m5.md.
//
// The machine: a Z80 at 3.58 MHz (the 10.738636 MHz master / 3) interrupted only through a Z80 CTC; a TMS9928A
// (NTSC, Japan) or TMS9929A (PAL, Europe) on the master clock / 2, 16K of VRAM, its /INT pin clocking CTC channel
// 3; an SN76489A on the CPU clock; 4K of internal RAM at &7000 and a cartridge slot at &2000; a keyboard on
// ports &30-&37 (active high), joysticks on &37; a cassette and a Centronics port on port &50.

#include "cores/m5/m5.h"

#include "common/hash.h"
#include "common/least.h"
#include "cores/m5/brno.h"
#include "cores/m5/keyboard.h"
#include "cores/m5/m5_tape.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/mfm_format.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/tms9918/tms9918.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using devices::Sn76489;
using devices::Tms9918;
using devices::Upd765;
using devices::Z80Ctc;

// ---- clocks: a 3.579545 MHz CPU (the 10.738636 MHz master, three times NTSC's colour subcarrier, / 3) and the
// VDP on the master's half (5.369 MHz dots) ----
constexpr std::uint64_t kMasterNum = 118'125'000, kMasterDen = 11; // 10.738636... MHz
constexpr double kCpuHzExact = static_cast<double>(kMasterNum) / static_cast<double>(kMasterDen) / 3.0;
constexpr int kCpuHz = 3'579'545;
constexpr std::int64_t dot_of(std::int64_t cycle) { return cycle * 3 / 2; }
constexpr std::int64_t cycle_of(std::int64_t dot) { return (dot * 2 + 2) / 3; } // the first cycle at or after

// The CTC channel 2 clock (the master / 24) against the CPU: one edge every 8 CPU cycles.
constexpr int kCtc2Divider = 8;
// The monitor's cassette timing: the delay at &7019 is &21, and the save routine's half-period is ~560 CPU cycles
// for a 1 bit (2x for a 0). Kept in 3.5 MHz T-states, the tape deck's reference.
constexpr double kHalfOneCpu = 560.0;
constexpr double kHalfOneTstates = kHalfOneCpu * 3'500'000.0 / kCpuHzExact;
// Loader acceleration plays the tape at this multiple of its real speed: the monitor's loader calibrates its
// bit threshold from the leader and reads every bit from the faster signal, in a fraction of the time.
constexpr double kTapeTurbo = 1.5;

enum class Model { Japan, Europe };
enum class Expansion { None, EM5, KBI64, KBF64, KRX64, Brno };

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The Sord M5 as sold in Japan (NTSC, 60 Hz, the Japanese monitor ROM) or in Europe (PAL, 50 Hz).",
               "Japan", {{"Japan", "Sord M5 (Japan, NTSC)"}, {"Europe", "Sord M5 (Europe, PAL)"}});
    s.add_enum("expansion", "Memory expansion",
               "The module in the expansion port. Sord's EM-5 has 32K. The others have 64K, and were made in "
               "Czechoslovakia: the 64KBI, the 64KBF with BASIC-F in it, and the 64KRX with either BASIC-I, F and G or "
               "MSX BASIC. The Brno board has a megabyte and two disk drives, and runs CP/M.",
               "None",
               {{"None", "None (4K)"},
                {"EM5", "EM-5 (32K)"},
                {"64KBI", "EM-64/64KBI (64K)"},
                {"64KBF", "64KBF (64K, BASIC-F)"},
                {"64KRX", "64KRX (64K, BASIC-I, F and G)"},
                {"64KRX-MSX", "64KRX (64K, MSX BASIC)"},
                {"Brno", "Brno board (1M, two disk drives)"}});
    s.add_bool("auto_tape", "Auto-load/stop tape",
               "The tape plays and stops as the monitor turns the cassette's motor on and off (port &50 bit 1).",
               true);
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the monitor's loader waits for the tape's next edge, the tape is moved on to just before "
               "it: every bit is still read from the signal, in a fraction of the time.", true);
    s.add_bool("printer", "Printer", "A printer on the Centronics port, printing to a file.", false);
    s.add_bool("fd5", "FD-5 floppy unit",
               "Sord's FD-5 floppy disk unit on the expansion port: its own Z80, a uPD765 and one 3-inch drive, "
               "linked to the M5 through the 8255 at ports &70-&73. It needs the FD-5 ROM (m5.fd5), and doesn't go "
               "with the Brno board, which has drives of its own.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("palette", "Palette",
               "The VDP's colours: from TI's data manual's levels, MEMU's, or black and white (the luminance).",
               "Datasheet",
               {{"Datasheet", "TMS9918A data manual"}, {"Memu", "MEMU"}, {"Monochrome", "Black and white"}});
    s.add_int("sn_volume", "Sound volume", "The SN76489A's volume.", 75, 0, 100);
    return s;
  }();
  return schema;
}

const char* monitor_id(Model m) { return m == Model::Europe ? "m5.monitor_eu" : "m5.monitor_jp"; }

struct Setup {
  Model model = Model::Japan;
  Expansion expansion = Expansion::None;
  std::vector<std::uint8_t> monitor; // 8K
  bool pal = false;
  bool fd5 = false;
  std::vector<std::uint8_t> fd5_rom; // 16K
  // A module's own ROMs. The 64KBF's: BASIC-F, 20K. The 64KRX's: 8K each for &2000 and &4000, then 32K for &8000.
  // The Brno board's: 8K each of its own and BASIC-I.
  std::vector<std::uint8_t> module_rom;
  bool krx_msx = false; // the 64KRX's switch: MSX BASIC in the place of BASIC-F and G
};

std::vector<std::uint8_t> module_rom(const CoreCreateParams& params, const char* id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error(std::string("This memory expansion needs its ROM (") + id +
                             "): see the firmware manager.");
  }
  return std::move(*rom);
}

Setup make_setup(const CoreCreateParams& params) {
  const auto& sync = params.sync_settings;
  Setup s;
  s.model = sync.get_string("model") == "Europe" ? Model::Europe : Model::Japan;
  s.pal = s.model == Model::Europe;
  const auto& e = sync.get_string("expansion");
  s.expansion = e == "EM5"     ? Expansion::EM5
                : e == "64KBI" ? Expansion::KBI64
                : e == "64KBF" ? Expansion::KBF64
                : e == "Brno"  ? Expansion::Brno
                : e == "None"  ? Expansion::None
                               : Expansion::KRX64;
  auto rom = params.firmware ? params.firmware(monitor_id(s.model)) : std::nullopt;
  if (!rom || rom->size() != 0x2000) {
    throw std::runtime_error(std::string("The Sord M5 needs its monitor ROM (") + monitor_id(s.model) +
                             "): see the firmware manager.");
  }
  s.monitor = std::move(*rom);
  if (s.expansion == Expansion::KBF64) {
    s.module_rom = module_rom(params, "m5.basic_f", 0x5000);
  } else if (s.expansion == Expansion::KRX64) {
    s.module_rom = module_rom(params, "m5.krx_2", 0x2000);
    const bool msx = s.krx_msx = e == "64KRX-MSX";
    for (const auto& [id, size] : {std::pair{"m5.basic_i", 0x2000}, std::pair{msx ? "m5.krx_6" : "m5.krx_4", 0x4000},
                                   std::pair{msx ? "m5.krx_7" : "m5.basic_g", 0x4000}}) {
      const auto part = module_rom(params, id, static_cast<std::size_t>(size));
      s.module_rom.insert(s.module_rom.end(), part.begin(), part.end());
    }
  } else if (s.expansion == Expansion::Brno) {
    s.module_rom = module_rom(params, "m5.brno", 0x4000);
  }
  s.fd5 = sync.get_bool("fd5") && s.expansion != Expansion::Brno;
  if (s.fd5) {
    auto fd5 = params.firmware ? params.firmware("m5.fd5") : std::nullopt;
    if (!fd5 || fd5->size() != 0x4000) {
      throw std::runtime_error("The FD-5 needs its ROM (m5.fd5, 16K: sordfd5.rom): see the firmware manager.");
    }
    s.fd5_rom = std::move(*fd5);
  }
  return s;
}

class M5;

struct Link {
  M5* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class M5;
class Fd5;

struct Fd5Link {
  Fd5* f = nullptr;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t) {}
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Fd5Cpu = devices::Z80<Fd5Link>;

// The Sord FD-5 floppy disk unit: its own Z80 at 16 MHz / 4 (4 MHz), 16K of ROM, 48K of RAM, a uPD765 at the
// Z80's clock and one single-sided 3-inch drive. It hangs off the M5's 8255 at ports &70-&73 (the M5's CPU sees
// the 8255; this CPU has data port &10, status-to-M5 latch &20, status-from-M5 port &30, motor timeout &40 and
// the uPD765's TC pulse &50). MAME's m5.cpp (BSD-3-Clause) and the FD-5 ROM's own code gave the wiring; the ROM
// runs unpatched, clocked in step with the M5's Z80 (4 MHz against 3.579545 MHz: 352/315 T-states).
class Fd5 {
public:
  Fd5(M5& m, std::vector<std::uint8_t> rom);

  void power_on();
  void reset_line();
  void run_cycles(int tstates);
  void set_nmi(bool asserted);
  void set_disk(std::shared_ptr<devices::FluxDisk> disk);
  void sync_state(emu::StateArchive& ar);

  [[nodiscard]] std::uint8_t fetch_memory(std::uint16_t a) const { return read_memory(a); }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t a) const {
    return a < 0x4000 ? rom_[a] : ram_[a - 0x4000];
  }
  void write_memory(std::uint16_t a, std::uint8_t v) {
    if (a >= 0x4000) {
      ram_[a - 0x4000] = v;
    }
  }
  [[nodiscard]] std::uint8_t read_io(std::uint16_t port);
  void write_io(std::uint16_t port, std::uint8_t v);

  [[nodiscard]] devices::FloppyDrive& drive() { return drive_; }
  [[nodiscard]] const devices::FloppyDrive& drive() const { return drive_; }
  [[nodiscard]] const Upd765& fdc() const { return fdc_; }
  [[nodiscard]] std::span<std::uint8_t> ram() { return ram_; }
  [[nodiscard]] std::span<const std::uint8_t> rom() const { return rom_; }

private:
  M5* m_;
  std::vector<std::uint8_t> rom_, ram_;
  Upd765 fdc_;
  devices::FloppyDrive drive_{devices::FloppyDriveProfile::kEme150};
  Fd5Cpu cpu_;
  int motor_timer_ = 0; // FD-5 T-states until the drive motor stops (3 s at 4 MHz)
};

constexpr const char* kStick[] = {"Up", "Down", "Left", "Right"};

// An FD-5 disk image in the unit's own raw order: 40 cylinders, one side, sixteen 256-byte sectors numbered 1-16
// (the geometry the FD-5 ROM formats: C31C=40, C31F=1, C321=16, N=1, R one more than the block's low nibble), or
// an Extended DSK. The M5's FD-5 ROM/DOS uses the raw order; a blank/test image can be built to it directly.
devices::FluxDisk load_fd5_disk(std::span<const std::uint8_t> data) {
  if (devices::is_flux_image(data)) {
    return devices::load_disk_image(data);
  }
  if (devices::is_cpc_dsk(data)) {
    return devices::flux_from_cpc_dsk(data);
  }
  constexpr std::size_t kTrackBytes = 16 * 256;
  if (data.empty() || data.size() % kTrackBytes != 0 || data.size() / kTrackBytes > 40) {
    throw devices::DiskFormatError(
        "an FD-5 disk image is 40 tracks of sixteen 256-byte sectors (163840 bytes), or an Extended DSK");
  }
  const int tracks = static_cast<int>(data.size() / kTrackBytes);
  // gap 3 of 60 bytes fits 16 sectors of 256 in one 6250-byte revolution (99.7% of the 100,000-cell track).
  devices::DiskGeometry geometry = devices::DiskGeometry::fd5();
  geometry.cylinders = tracks;
  return devices::flux_from_raw_sectors(data, geometry);
}

// The disk the machine wrote to, back as the FD-5's raw sector order.
std::vector<std::uint8_t> fd5_raw_from_flux(const devices::FluxDisk& disk) {
  const int tracks = std::max(1, disk.cylinders());
  std::vector<std::uint8_t> out(static_cast<std::size_t>(tracks) * 16 * 256, 0);
  devices::WeakBitRng rng(0);
  for (int cyl = 0; cyl < tracks; ++cyl) {
    const auto track = disk.track(cyl, 0);
    if (!track) {
      continue;
    }
    const auto base = static_cast<std::size_t>(cyl) * 16 * 256;
    for (const auto& s : devices::mfm_format::decode_sectors(*track, rng)) {
      if (s.r >= 1 && s.r <= 16 && s.has_data) {
        const auto at = base + static_cast<std::size_t>(s.r - 1) * 256;
        std::copy_n(s.data.begin(), std::min<std::size_t>(256, s.data.size()),
                    out.begin() + static_cast<std::ptrdiff_t>(at));
      }
    }
  }
  return out;
}

class M5 final : public Core,
                 private MemoryDomains,
                 private MediaBay,
                 private OnScreenKeyboard,
                 private DriveLight,
                 private TapeDeckStatus,
                 private SoundChipLog,
                 private Debuggable,
                 private Disassembler,
                 private Tracer,
                 private ExecHooks,
                 private emu::Printer,
                 private CartridgeInfo,
                 private DriveActivity,
                 private DiskInfo {
  friend struct Link;
  friend class Fd5;

public:
  explicit M5(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}),
        vdp_(setup_.pal ? Tms9918::Model::Tms9929A : Tms9918::Model::Tms9928A, 16384), ppi_(*this),
        tape_link_{[this] {
          TapeLink l;
          l.m = this;
          return l;
        }()},
        deck_(tape_link_, kCpuHzExact / 3'500'000.0 /
                             (params.sync_settings.get_bool("accelerate_loaders") ? kTapeTurbo : 1.0)),
        controller_def_("Sord M5 Controller") {
    ram_.assign(0x1000, 0);
    empty_.assign(0x1000, 0xFF);
    if (setup_.expansion == Expansion::EM5) {
      xram_.assign(0x8000, 0);
    } else if (setup_.expansion == Expansion::Brno) {
      brno_ = std::make_unique<m5::BrnoBoard>(kCpuHz);
      for (const auto& slot : brno_->bay().slots()) {
        media_slots_.push_back(slot);
      }
    } else if (setup_.expansion != Expansion::None) {
      xram_.assign(0x10000, 0);
    }
    const auto& sync = params.sync_settings;
    auto_tape_ = sync.get_bool("auto_tape");
    printer_fitted_ = sync.get_bool("printer");
    printed_.reserve(kPrintedRoom);
    if (setup_.fd5) {
      fd5_ = std::make_unique<Fd5>(*this, setup_.fd5_rom);
      media_slots_.push_back({"disk", "FD-5 Disk", devices::with_flux_extensions({"dsk", "img", "edsk"})});
    }

    for (std::size_t row = 0; row < m5::kMatrix.size(); ++row) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        if (m5::kMatrix[row][bit] != nullptr) {
          key_index_[row][bit] = static_cast<int>(controller_def_.add_button(m5::kMatrix[row][bit], "Keyboard"));
        }
      }
    }
    for (std::size_t p = 0; p < 2; ++p) {
      for (std::size_t b = 0; b < 4; ++b) {
        stick_index_[p][b] = controller_def_.add_button("P" + std::to_string(p + 1) + " " + kStick[b],
                                                        "Joystick");
      }
    }
    for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    ctc_.set_trigger_clock(2, kCtc2Divider, 0);
    sn_.reset(true);
    synth_.set_rates(kCpuHzExact, kAudioSampleRate);
    vdp_frame_end_ = vdp_.frame_dots();
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    chip_log_.clear();
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reset_machine(); // the machine comes out of reset as the button is let go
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

    const auto frame_end = cycle_of(vdp_frame_end_) - frame_base_;
    while (cpu_.TotalExecutedCycles < frame_end) {
      if (now() >= next_sync_) {
        sync();
      }
      if (reset_held_) {
        cpu_.TotalExecutedCycles = std::min<std::int64_t>(frame_end, next_sync_ - frame_base_);
        continue;
      }
      cpu_.ExecuteOne();
      if (fd5_) {
        // The FD-5's Z80 runs on 16 MHz / 4 = 4 MHz against the M5's 10.738636 MHz / 3 = 3.579545 MHz:
        // 352/315 FD-5 T-states for every M5 T-state.
        fd5_accum_ += 352;
        int fd5_ticks = 0;
        while (fd5_accum_ >= 315) {
          fd5_accum_ -= 315;
          ++fd5_ticks;
        }
        if (fd5_ticks > 0) {
          fd5_->run_cycles(fd5_ticks);
        }
      }
    }
    sync();
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    vdp_.run_to(vdp_frame_end_);
    sn_catch_up(now());
    cpu_.TotalExecutedCycles -= frame_end;
    frame_base_ += frame_end;
    sn_cycle_ -= frame_end;
    vdp_frame_end_ += vdp_.frame_dots();
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    logged_cycles_ = cycles;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  [[nodiscard]] VideoView video() const override {
    const int w = Tms9918::kVisibleWidth, h = vdp_.visible_lines();
    return {vdp_.pixels(), w, h, w, setup_.pal ? w * 206 / 75 : w * 16 / 7, h * 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{kMasterNum, kMasterDen * 2 * static_cast<std::uint64_t>(vdp_.frame_dots())};
  }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    const auto& p = s.get_string("palette");
    vdp_.set_palette(p == "Memu"         ? Tms9918::Palette::Memu
                     : p == "Monochrome" ? Tms9918::Palette::Monochrome
                                         : Tms9918::Palette::Datasheet);
    sn_.set_volume(static_cast<int>(s.get_int("sn_volume")));
  }

  void sync_state(StateArchive& ar) override {
    ar.section("m5", 2, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 2, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("vdp_frame_end", vdp_frame_end_);
        ar.sync("reset_held", reset_held_);
        ar.sync("power_held", power_held_);
        ar.sync("ram_mode", ram_mode_);
        ar.sync("tape_out", tape_out_);
        ar.sync("tape_level", tape_level_);
        ar.sync("motor", motor_);
        ar.sync("printer_data", printer_data_);
        ar.sync("printer_strobe", printer_strobe_);
        ar.sync("sound_latch", sound_latch_);
        ar.sync("sn_write", sn_write_);
        ar.sync("sn_cycle", sn_cycle_);
        ar.sync("ack_vector", ack_vector_);
        ar.sync("fd5_data", fd5_data_);
        ar.sync("fd5_com", fd5_com_);
        ar.sync("pb", pb_);
        ar.sync("fd5_accum", fd5_accum_);
        ppi_.sync_state(ar);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("matrix", std::span(matrix_));
        ar.sync_array("stick", std::span(stick_));
        ar.sync_array("ram", std::span(ram_));
        ar.sync_vector("xram", xram_);
        if (ar.section_version() >= 2) {
          ar.sync("last_fetch", last_fetch_);
        }
      });
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "m5/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      ar.section("fd5", 1, [&] {
        bool fitted = fd5_ != nullptr;
        ar.sync("fitted", fitted);
        if (ar.is_reading() && fitted != (fd5_ != nullptr)) {
          throw emu::StateError("this state has a different FD-5 fitted");
        }
        if (fd5_) {
          fd5_->sync_state(ar);
          disks_.sync_state(ar, "m5/disk");
          if (ar.is_reading() && disks_.current() != in_drive_) {
            load_drive();
          }
          for (auto& e : disks_.entries()) {
            e.value->sync_writes(ar);
          }
        }
      });
      if (brno_) {
        brno_->sync_state(ar);
      }
      cpu_.sync_state(ar);
      vdp_.sync_state(ar);
      ctc_.sync_state(ar);
      sn_.sync_state(ar);
      synth_.sync_state(ar);
      if (ar.is_reading()) {
        rebuild_map();
      }
    });
    if (ar.is_reading()) {
      next_sync_ = now();
    }
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) const {
    const auto p = static_cast<std::size_t>(a >> 12);
    return read_[p][a & 0xFFF];
  }

  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const { return read(a); }

  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true);
    }
    const auto p = static_cast<std::size_t>(a >> 12);
    if (auto* w = write_[p]) {
      w[a & 0xFFF] = v;
    }
  }

  std::uint8_t in(std::uint16_t port) {
    const auto t = now();
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    switch (p & 0xF0) {
    case 0x00:
      return ctc_.read(p & 3, t);
    case 0x10:
      if ((p & 1) == 0) {
        const auto v = vdp_.read_data(dot_of(t));
        next_sync_ = t;
        return v;
      } else {
        const auto v = vdp_.read_status(dot_of(t));
        next_sync_ = t; // (the interrupt line drops)
        return v;
      }
    case 0x20:
      return 0xFF;
    case 0x30: {
      polled_ = true;
      const auto row = static_cast<std::size_t>(p & 7);
      if (row < m5::kMatrix.size()) {
        return matrix_[row];
      }
      return static_cast<std::uint8_t>(stick_[0] | (stick_[1] << 4));
    }
    case 0x50:
      return status();
    case 0x60:
      if (brno_) {
        return brno_->read(p, t);
      }
      if (p == 0x6C && setup_.expansion == Expansion::KBI64) {
        return ram_mode_;
      }
      return 0xFF;
    case 0x70:
      if (brno_) {
        return brno_->read(p, t);
      }
      if (fd5_ && p <= 0x73) {
        return static_cast<std::uint8_t>(ppi_.read(p & 3));
      }
      return 0xFF;
    default:
      return 0xFF;
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const auto t = now();
    const auto p = static_cast<std::uint8_t>(port & 0xFF);
    switch (p & 0xF0) {
    case 0x00:
      ctc_.write(p & 3, v, t);
      next_sync_ = t;
      return;
    case 0x10:
      if ((p & 1) == 0) {
        vdp_.write_data(v, dot_of(t));
      } else {
        vdp_.write_control(v, dot_of(t));
      }
      next_sync_ = t;
      return;
    case 0x20:
      sn_catch_up(t);
      sound_latch_ = v;
      sn_write_ = true;
      return;
    case 0x40:
      printer_data_ = v;
      return;
    case 0x50:
      com_write(v, t);
      return;
    case 0x30:
      if (p == 0x30 && setup_.expansion == Expansion::KBF64) {
        set_ram_mode(v & 7);
      }
      return;
    case 0x60:
    case 0x70:
      if (brno_) {
        if (brno_->write(port, v, t)) {
          rebuild_map();
        }
        return;
      }
      if (p == 0x6C && setup_.expansion == Expansion::KBI64) {
        set_ram_mode(v & 1);
      } else if (p == 0x7F && setup_.expansion == Expansion::KRX64) {
        set_ram_mode(v);
      }
      if (fd5_ && p <= 0x73) {
        switch (p & 3) {
        case 0:
          ppi_.write(0, v);
          break;
        case 1:
          ppi_.write(1, v);
          pb_ = ppi_.port_b_latch();
          fd5_->set_nmi((pb_ & 0x40) == 0); // PB6 low is !NMI to the FD-5's Z80
          break;
        case 2:
          ppi_.write(2, v);
          break;
        default:
          ppi_.write(3, v);
          break;
        }
      }
      return;
    default:
      return;
    }
  }

  // ---- the 8255's ports (Ppi8255's listener): the FD-5 ----

  int ppi_port_a_input() { return 0xFF; }
  void ppi_port_a_output(int value) { fd5_data_ = static_cast<std::uint8_t>(value); }
  int ppi_port_b_input() { return 0xFF; }
  void ppi_port_c_output(int, bool, bool) {}
  // The FD-5's port-0x20 latch, as the M5 sees it on the 8255's port C: FD-5 bit 1 -> M5 bit 0,
  // bit 2 -> bit 1, bit 0 -> bit 2, bit 3 -> bit 4, bit 4 -> bit 6 (MAME's ppi_pc_r).
  int ppi_port_c_pins() {
    int out = 0;
    if ((fd5_com_ & 0x02) != 0) {
      out |= 0x01;
    }
    if ((fd5_com_ & 0x04) != 0) {
      out |= 0x02;
    }
    if ((fd5_com_ & 0x01) != 0) {
      out |= 0x04;
    }
    if ((fd5_com_ & 0x08) != 0) {
      out |= 0x10;
    }
    if ((fd5_com_ & 0x10) != 0) {
      out |= 0x40;
    }
    return out;
  }

  // The FD-5's side of the 8255 link.
  std::uint8_t fd5_data_read() {
    const auto v = fd5_data_;
    ppi_.ack_output();
    return v;
  }
  void fd5_data_write(std::uint8_t v) {
    fd5_data_ = v;
    ppi_.strobe_input(v);
  }
  std::uint8_t fd5_com_read() {
    const auto pc = static_cast<std::uint8_t>(ppi_.read(2));
    const auto obf = (pc >> 7) & 1;
    const auto ibf = (pc >> 5) & 1;
    const auto dev = (pb_ & 0x0F) != 0 ? 1 : 0;
    const auto rty = ((pb_ >> 7) & 1) << 1;
    return static_cast<std::uint8_t>((obf << 3) | (ibf << 2) | rty | dev);
  }
  void fd5_com_write(std::uint8_t v) { fd5_com_ = v; }

  // ---- the devices' clocks, brought up to the CPU ----

  void sync() {
    const auto t = now();
    ctc_.run_to(t);
    vdp_.run_to(dot_of(t));
    if (brno_) {
      brno_->catch_up(t);
    }
    ctc_.set_trigger(3, !vdp_.interrupt(), t); // (the /INT pin: low while the chip interrupts)
    std::int64_t tape_next = Z80Ctc::kNever;
    if (deck_.playing()) {
      tape_level_ = deck_.ear_bit(t);
      const auto to_edge = deck_.cycles_to_next_edge(t);
      if (to_edge >= 0) {
        tape_next = t + std::max<std::int64_t>(to_edge, 1);
      }
    }
    cpu_.FlagI = interrupt_line();
    next_sync_ = least(ctc_.next_event(), cycle_of(vdp_.next_event()), tape_next);
    next_sync_ = std::max(next_sync_, t + 1);
  }

  [[nodiscard]] bool interrupt_line() const { return ctc_.interrupt_request(); }

  void acknowledge() {
    ctc_.run_to(now());
    ack_vector_ = ctc_.interrupt_request() ? ctc_.acknowledge() : 0xFF;
    cpu_.FlagI = interrupt_line();
    next_sync_ = now();
  }
  void reti() {
    ctc_.reti();
    next_sync_ = now();
  }

  // The SN76489A runs on the CPU clock / 16: it takes the latched byte on the tick after the write.
  void sn_catch_up(std::int64_t t) {
    while (frame_base_ + sn_cycle_ + 16 <= t) {
      sn_cycle_ += 16;
      const auto at = static_cast<std::uint32_t>(std::max<std::int64_t>(sn_cycle_, 0));
      if (sn_write_ && chip_logging_ && chip_log_.size() < chip_log_.capacity()) {
        chip_log_.push_back({at, SoundChipLog::Kind::Sn76489, 0, sound_latch_});
      }
      sn_.tick(sn_write_, sound_latch_, synth_, at);
      sn_write_ = false;
    }
  }

  // ---- power and reset ----

  void power_on() {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    std::fill(xram_.begin(), xram_.end(), std::uint8_t{0xFF});
    if (brno_) {
      brno_->power_on();
    }
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    vdp_.power_on();
    sn_.reset(true);
    ctc_.reset();
    ack_vector_ = 0xFF;
    if (fd5_) {
      ppi_.reset();
      fd5_data_ = 0;
      fd5_com_ = 0;
      pb_ = 0;
      fd5_->set_nmi(false);
      fd5_->power_on();
    }
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    vdp_.reset();
    ctc_.reset();
    ram_mode_ = setup_.expansion == Expansion::KRX64 ? 0xFF : 0;
    if (brno_) {
      brno_->reset(now());
    }
    motor_ = false;
    if (fd5_) {
      ppi_.reset();
      fd5_data_ = 0;
      fd5_com_ = 0;
      pb_ = 0;
      fd5_->set_nmi(false);
      fd5_->reset_line();
    }
    rebuild_map();
    next_sync_ = now();
  }

  // ---- the memory map ----

  void map_cart() {
    // The cartridge ROM at &2000 (up to 20K, &2000-&6FFF): each 4K page it fills.
    const std::size_t pages = std::min<std::size_t>(5, cart_.size() / 0x1000);
    for (std::size_t p = 0; p < pages; ++p) {
      read_[2 + p] = cart_.data() + p * 0x1000;
      write_[2 + p] = nullptr;
    }
  }

  void rebuild_map() {
    for (std::size_t p = 0; p < read_.size(); ++p) {
      read_[p] = empty_.data();
      write_[p] = nullptr;
    }
    // the monitor ROM at &0000-&1FFF
    read_[0] = setup_.monitor.data();
    read_[1] = setup_.monitor.data() + 0x1000;
    // the machine's own 4K RAM at &7000-&7FFF
    read_[7] = ram_.data();
    write_[7] = ram_.data();
    if (setup_.expansion == Expansion::EM5) {
      map_cart();
      for (std::size_t p = 8; p < 16; ++p) {
        read_[p] = xram_.data() + (p - 8) * 0x1000;
        write_[p] = xram_.data() + (p - 8) * 0x1000;
      }
      return;
    }
    if (setup_.expansion == Expansion::KBI64) {
      // 64KBI (EM-64): the module's 64K RAM is visible everywhere except the monitor and the internal 4K; port
      // &6C bit 0 pages the monitor and cartridge out (RAM only).
      if ((ram_mode_ & 1) == 0) {
        map_cart();
        for (std::size_t p : {2u, 3u, 4u, 5u, 6u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u}) {
          if (read_[p] == empty_.data()) { // (not taken by the cartridge)
            read_[p] = xram_.data() + p * 0x1000;
            write_[p] = xram_.data() + p * 0x1000;
          }
        }
      } else {
        for (std::size_t p = 0; p < 16; ++p) {
          if (p == 7) {
            continue; // the internal 4K stays
          }
          read_[p] = xram_.data() + p * 0x1000;
          write_[p] = xram_.data() + p * 0x1000;
        }
      }
      return;
    }
    if (setup_.expansion == Expansion::KBF64) {
      map_kbf();
    } else if (setup_.expansion == Expansion::KRX64) {
      map_krx();
    } else if (brno_) {
      map_brno();
    } else {
      map_cart();
    }
  }

  // The module's memory in a page of the processor's; the machine's own 4K keeps its place.
  void map_module(std::size_t page, bool readable, bool writable) {
    if (page == 7) {
      return;
    }
    if (readable) {
      read_[page] = xram_.data() + page * 0x1000;
    }
    write_[page] = writable ? xram_.data() + page * 0x1000 : nullptr;
  }

  // The 64KBF: port &30 chooses one of eight arrangements of the monitor, BASIC-F and the module's 64K. A read may come
  // from a ROM while the write goes to the memory behind it.
  void map_kbf() {
    constexpr std::size_t kNone = 0, kMonitor = 2, kBasic = 7; // the first page that isn't a ROM's
    struct Mode {
      std::size_t rom_end;    // reads below it come from the ROMs
      std::size_t write_from; // writes from it on reach the module
    };
    static constexpr std::array<Mode, 7> kModes = {
        {{kBasic, 7}, {kNone, 0}, {kMonitor, 0}, {kNone, 7}, {kNone, 4}, {kBasic, 0}, {kMonitor, 0}}};
    if (ram_mode_ >= kModes.size()) { // 7: the whole space is left to other hardware
      read_[0] = read_[1] = empty_.data();
      return;
    }
    const Mode& mode = kModes[ram_mode_];
    for (std::size_t p = 0; p < 16; ++p) {
      map_module(p, p >= mode.rom_end, p >= mode.write_from);
      if (p >= 2 && p < mode.rom_end) {
        read_[p] = setup_.module_rom.data() + (p - 2) * 0x1000;
      }
    }
    if (ram_mode_ == 6) { // a cartridge in the second slot stands in for BASIC-F
      for (std::size_t p = 2; p < 7; ++p) {
        read_[p] = (p - 1) * 0x1000 <= cart_.size() ? cart_.data() + (p - 2) * 0x1000 : empty_.data();
      }
    }
  }

  // The 64KRX: each bit of port &7F puts a ROM over 8K of the module's 64K (16K for the two high ones); what is written
  // always reaches the memory.
  void map_krx() {
    const auto* rom = setup_.module_rom.data();
    const bool msx = setup_.krx_msx;
    for (std::size_t p = 0; p < 16; ++p) {
      map_module(p, true, true);
    }
    const auto over = [&](int bit, std::size_t page, std::size_t pages, const std::uint8_t* from) {
      if ((ram_mode_ >> bit & 1) != 0) {
        for (std::size_t p = 0; p < pages; ++p) {
          read_[page + p] = from + p * 0x1000;
        }
      }
    };
    over(0, 0, 2, setup_.monitor.data());
    over(1, 2, 2, rom);
    over(2, 4, 2, rom + 0x2000);
    over(msx ? 6 : 4, 8, 4, rom + 0x4000);
    over(msx ? 7 : 5, 12, 4, rom + 0x8000);
  }

  void map_brno() {
    const bool memory_only = brno_->memory_only();
    if (memory_only || !brno_->memory_closed()) {
      for (std::size_t p = memory_only ? 0 : 2; p < 16; ++p) {
        if (p != 7 || memory_only) {
          read_[p] = write_[p] = brno_->memory(p);
        }
      }
    }
    if (memory_only) {
      return;
    }
    if (!cart_.empty()) {
      map_cart();
      return;
    }
    const std::size_t rom = brno_->rom() == m5::BrnoBoard::Rom::BasicI ? m5::BrnoBoard::kRomSize : 0;
    for (std::size_t p = 0; p < 2; ++p) {
      read_[2 + p] = setup_.module_rom.data() + rom + p * 0x1000;
      write_[2 + p] = nullptr;
    }
  }

  void set_ram_mode(std::uint8_t v) {
    if (v != ram_mode_) {
      ram_mode_ = v;
      rebuild_map();
    }
  }

  // ---- port &50: the cassette's input and the Centronics status; its output and the motor ----

  [[nodiscard]] std::uint8_t status() {
    std::uint8_t v = 0;
    if (deck_.playing() && deck_.ear_bit(now())) {
      v |= 1; // cassette input
    }
    if (printer_busy_) {
      v |= 2;
    }
    return v;
  }

  void com_write(std::uint8_t v, std::int64_t t) {
    const bool out = (v & 1) != 0;
    if (out != tape_out_) {
      tape_out_ = out;
      deck_.record_level(out, t);
    }
    // the printer's strobe is the same line (active low): a byte goes on the falling edge
    const bool strobe = !out;
    if (strobe && !printer_strobe_ && printer_fitted_ && printed_.size() < kPrintedRoom) {
      printed_.push_back(printer_data_);
    }
    printer_strobe_ = strobe;
    const bool motor = (v & 2) != 0;
    if (motor != motor_) {
      motor_ = motor;
      if (auto_tape_ && deck_.loaded()) {
        if (motor && !deck_.playing() && !deck_.recording()) {
          deck_.play();
        } else if (!motor && deck_.playing()) {
          deck_.stop(false);
        }
      }
      next_sync_ = t;
    }
  }

  // ---- the joysticks and keyboard ----

  void read_controls(const InputFrame& input) {
    for (std::size_t row = 0; row < m5::kMatrix.size(); ++row) {
      std::uint8_t bits = 0;
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const int b = key_index_[row][bit];
        if (b >= 0 && input.pressed(static_cast<std::size_t>(b))) {
          bits = static_cast<std::uint8_t>(bits | (1u << bit));
        }
      }
      matrix_[row] = bits;
    }
    for (std::size_t p = 0; p < 2; ++p) {
      std::uint8_t v = 0;
      for (std::size_t b = 0; b < 4; ++b) {
        if (input.pressed(stick_index_[p][b])) {
          v = static_cast<std::uint8_t>(v | (1u << b));
        }
      }
      stick_[p] = v;
    }
  }

  // ---- the tape ----

  struct TapeLink final : devices::TapeHost {
    M5* m = nullptr;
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
    next_sync_ = now();
  }

  void load_tape() {
    in_deck_ = tapes_.current();
    const auto* e = tapes_.current_entry();
    deck_.eject();
    if (e != nullptr) {
      deck_.load(e->value);
    }
    next_sync_ = now();
  }

  // ---- MediaBay: the cartridge, the tape and the FD-5's disk ----

  static constexpr std::size_t kCartSlot = 0, kTapeSlot = 1, kDiskSlot = 2;

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  void load_drive() {
    in_drive_ = disks_.current();
    const auto* e = disks_.current_entry();
    if (fd5_) {
      fd5_->set_disk(e != nullptr ? e->value : nullptr);
    }
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (brno_ && slot >= kDiskSlot) {
      return brno_->bay().add(slot - kDiskSlot, std::move(image), std::move(name));
    }
    if (slot == kCartSlot) {
      // pad to 4K so each page is whole
      const std::size_t padded = (image.size() + 0xFFF) & ~std::size_t{0xFFF};
      image.resize(padded, 0xFF);
      cart_ = std::move(image);
      cart_name_ = std::move(name);
      rebuild_map();
      power_on();
      return 0;
    }
    if (slot == kDiskSlot) {
      if (!fd5_) {
        throw std::out_of_range("no such slot on this M5");
      }
      devices::FluxDisk flux;
      try {
        flux = load_fd5_disk(image);
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto hash = fnv1a64(std::as_bytes(std::span(image)));
      const auto index = disks_.add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
      if (!disks_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("no such slot on this M5");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      blocks = m5::is_m5_cas(image) ? m5::read_m5_cas(image, kHalfOneTstates) : devices::read_tape(image);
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

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (brno_ && slot >= kDiskSlot) {
      brno_->bay().select(slot - kDiskSlot, index);
      return;
    }
    if (slot == kCartSlot) {
      if (!index && !cart_.empty()) {
        cart_.clear();
        cart_name_.clear();
        rebuild_map();
        power_on();
      }
      return;
    }
    if (slot == kDiskSlot) {
      if (!fd5_) {
        return;
      }
      disks_.set_current(index);
      load_drive();
      return;
    }
    if (slot != kTapeSlot) {
      return;
    }
    tapes_.set_current(index);
    load_tape();
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (brno_ && slot >= kDiskSlot) {
      brno_->bay().remove(slot - kDiskSlot, index);
      return;
    }
    if (slot == kCartSlot) {
      select(slot, std::nullopt);
      return;
    }
    if (slot == kDiskSlot) {
      if (!fd5_) {
        return;
      }
      if (disks_.current() == index) {
        select(slot, std::nullopt);
      }
      disks_.remove(index);
      in_drive_ = disks_.current();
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
    if (brno_ && slot >= kDiskSlot) {
      return brno_->bay().queue(slot - kDiskSlot);
    }
    if (slot == kCartSlot) {
      return cart_.empty() ? std::vector<std::string>{} : std::vector<std::string>{cart_name_};
    }
    if (slot == kDiskSlot) {
      return fd5_ ? disks_.names() : std::vector<std::string>{};
    }
    return slot == kTapeSlot ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (brno_ && slot >= kDiskSlot) {
      return brno_->bay().current(slot - kDiskSlot);
    }
    if (slot == kCartSlot) {
      return cart_.empty() ? std::nullopt : std::optional<std::size_t>(0);
    }
    if (slot == kDiskSlot) {
      return fd5_ ? disks_.current() : std::nullopt;
    }
    return slot == kTapeSlot ? tapes_.current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    if (brno_ && slot >= kDiskSlot) {
      return brno_->bay().write_protected(slot - kDiskSlot);
    }
    const auto* e = slot == kDiskSlot && fd5_ ? disks_.current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    if (brno_ && slot >= kDiskSlot) {
      return brno_->bay().set_write_protected(slot - kDiskSlot, on);
    }
    const auto* e = slot == kDiskSlot && fd5_ ? disks_.current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != kTapeSlot || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    next_sync_ = now();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == kTapeSlot && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    if (slot == kTapeSlot) {
      return m5::join_m5_cas(files);
    }
    return slot >= kDiskSlot ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (brno_ && slot >= kDiskSlot) {
      return brno_->bay().written(slot - kDiskSlot, index);
    }
    if (slot == kDiskSlot) {
      if (!fd5_ || index >= disks_.entries().size() || !disks_.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      const auto& disk = *disks_.entries()[index].value;
      if (auto captured = devices::written_capture(disk, disks_.entries()[index].name)) {
        return captured;
      }
      return devices::checked_disk(disk, fd5_raw_from_flux(disk), "dsk", load_fd5_disk);
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- CartridgeInfo ----
  [[nodiscard]] std::optional<CartridgeInfo::Report> cartridge_report() const override {
    if (cart_.empty()) {
      return std::nullopt;
    }
    CartridgeInfo::Report r;
    r.name = cart_name_;
    r.type = "Plain ROM";
    r.rom = std::to_string(cart_.size() / 1024) + "K";
    return r;
  }
  [[nodiscard]] CartridgeInfo::Live cartridge_live() const override { return {}; }

  // ---- TapeDeckStatus ----
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& b : deck_.blocks()) {
      std::string title;
      for (const auto& [k, v] : b.info) {
        if (k == devices::TapeInfo::Title) {
          title = v;
        }
      }
      out.push_back(title.empty() ? devices::tape_block_type_name(b.type) : title);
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

  // ---- DriveLight, DriveActivity, DiskInfo ----
  [[nodiscard]] bool light_on() const override {
    return deck_.playing() || (brno_ && brno_->disks().busy()) ||
           (fd5_ && (fd5_->fdc().active() || fd5_->drive().motor_on));
  }
  [[nodiscard]] std::string light_label() const override {
    const bool disk = brno_ ? brno_->disks().busy() : fd5_ && (fd5_->fdc().active() || fd5_->drive().motor_on);
    return disk ? "Disk" : "Tape";
  }

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    if (brno_) {
      return brno_->disks().drives();
    }
    if (!fd5_) {
      return {};
    }
    const auto& d = fd5_->drive();
    DriveActivity::Drive a;
    a.kind = "3inch";
    a.motor = d.motor_on;
    a.disk = d.disk != nullptr;
    a.steps = d.steps_taken;
    a.step_ms = d.track_to_track_ms();
    return {a};
  }
  [[nodiscard]] int disk_drives() const override { return brno_ ? brno_->disks().disk_drives() : fd5_ ? 1 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    if (brno_) {
      return brno_->disks().disk_live(drive);
    }
    if (!fd5_ || drive != 0) {
      return {};
    }
    const auto& d = fd5_->drive();
    return DiskInfo::Live{d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (brno_) {
      return brno_->disks().disk_report(drive);
    }
    if (!fd5_ || drive != 0) {
      return std::nullopt;
    }
    const devices::FluxDisk* disk = fd5_->drive().disk.get();
    if (disk == nullptr) {
      return std::nullopt;
    }
    if (disk != report_disk_ || disk->changes() != report_changes_) {
      report_disk_ = disk;
      report_changes_ = disk->changes();
      std::string name;
      if (const auto c = disks_.current(); c && *c < disks_.entries().size()) {
        name = disks_.entries()[*c].name;
      }
      report_ = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_;
  }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return m5::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"m5"}; }

  // ---- SoundChipLog ----
  [[nodiscard]] std::vector<SoundChipLog::Chip> sound_chips() const override {
    SoundChipLog::Chip c;
    c.kind = SoundChipLog::Kind::Sn76489;
    c.clock = kCpuHz;
    return {c};
  }
  [[nodiscard]] std::uint32_t log_hz() const override { return kCpuHz; }
  void set_chip_logging(bool on) override {
    chip_logging_ = on;
    chip_log_.clear();
    if (on) {
      chip_log_.reserve(1 << 16);
    }
  }
  [[nodiscard]] std::span<const SoundChipLog::Write> chip_writes() const override { return chip_log_; }
  [[nodiscard]] std::uint32_t logged_frame_cycles() const override { return logged_cycles_; }
  [[nodiscard]] std::vector<std::uint8_t> chip_registers(SoundChipLog::Kind chip) const override {
    if (chip != SoundChipLog::Kind::Sn76489) {
      return {};
    }
    const auto b = sn_.restore_bytes();
    return {b.begin(), b.end()};
  }

  // ---- Debuggable, Disassembler, Tracer and ExecHooks ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& c = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return c.reg16(lo, hi); };
    std::vector<RegisterValue> out{{"A", c.Regs[C::A], 8},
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
                                   {"IFF2", c.IFF2() ? 1u : 0u, 1}};
    return out;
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
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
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

  // ---- MemoryDomains ----

  struct SystemBusDomain final : MemoryDomain {
    M5* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override {
      const auto p = static_cast<std::size_t>((a & 0xFFFF) >> 12);
      if (m->write_[p] != nullptr) {
        m->write_[p][a & 0xFFF] = v;
      }
    }
  };
  struct VdpRegsDomain final : MemoryDomain {
    const M5* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "VDP Registers"; }
    [[nodiscard]] std::uint64_t size() const override { return 9; }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < 8 ? m->vdp_.reg(static_cast<int>(a)) : m->vdp_.status();
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };
  struct CartDomain final : MemoryDomain {
    const M5* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "Cartridge ROM"; }
    [[nodiscard]] std::uint64_t size() const override { return std::max<std::uint64_t>(1, m->cart_.size()); }
    [[nodiscard]] bool writable() const override { return false; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return a < m->cart_.size() ? m->cart_[static_cast<std::size_t>(a)] : 0xFF;
    }
    void poke(std::uint64_t, std::uint8_t) override {}
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      bios_domain_.rebind(setup_.monitor);
      vram_domain_.rebind(vdp_.vram());
      bus_domain_.m = this;
      cart_domain_.m = this;
      vdp_regs_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &vram_domain_, &bios_domain_, &cart_domain_, &vdp_regs_domain_};
      if (fd5_) {
        fd5_ram_domain_.rebind(fd5_->ram());
        fd5_rom_domain_.rebind(
            std::span<std::uint8_t>(const_cast<std::uint8_t*>(fd5_->rom().data()), fd5_->rom().size()));
        domain_ptrs_.push_back(&fd5_ram_domain_);
        domain_ptrs_.push_back(&fd5_rom_domain_);
      }
      if (brno_ || !xram_.empty()) {
        module_domain_.rebind(brno_ ? brno_->all_memory() : xram_);
        domain_ptrs_.push_back(&module_domain_);
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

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
    case ServiceId::SoundChipLog:
      return static_cast<SoundChipLog*>(this);
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::Printer:
      return printer_fitted_ ? static_cast<emu::Printer*>(this) : nullptr;
    case ServiceId::CartridgeInfo:
      return static_cast<CartridgeInfo*>(this);
    case ServiceId::DriveActivity:
      return fd5_ || brno_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return fd5_ || brno_ ? static_cast<DiskInfo*>(this) : nullptr;
    default:
      return nullptr;
    }
  }

private:
  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  // ---- the machine ----
  Setup setup_;
  Cpu cpu_;
  Tms9918 vdp_;
  devices::Ppi8255<M5> ppi_;
  Z80Ctc ctc_;
  Sn76489 sn_;
  devices::StereoSynth synth_;
  std::vector<std::uint8_t> ram_, empty_, xram_;
  std::vector<std::uint8_t> cart_;
  std::string cart_name_;
  std::array<const std::uint8_t*, 16> read_{};
  std::array<std::uint8_t*, 16> write_{};
  std::uint8_t ram_mode_ = 0;
  // the keyboard (active high) and joysticks
  std::array<std::uint8_t, 7> matrix_{};
  std::array<std::uint8_t, 2> stick_{};
  bool tape_out_ = false, tape_level_ = false, motor_ = false;
  std::uint8_t printer_data_ = 0;
  bool printer_strobe_ = false, printer_busy_ = false;
  std::uint8_t sound_latch_ = 0;
  bool sn_write_ = false;
  std::int64_t sn_cycle_ = 0;
  std::uint8_t ack_vector_ = 0xFF;
  std::uint8_t fd5_data_ = 0, fd5_com_ = 0, pb_ = 0;
  std::int64_t fd5_accum_ = 0;
  std::int64_t frame_base_ = 0;
  std::int64_t vdp_frame_end_ = 0;
  std::int64_t next_sync_ = 0;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  FrameCounters counters_;

  // the tape
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::optional<std::size_t> in_deck_;
  bool auto_tape_ = true;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};

  // the FD-5 disk unit and its drive's media
  std::unique_ptr<Fd5> fd5_;
  std::unique_ptr<m5::BrnoBoard> brno_;
  MediaQueue<std::shared_ptr<devices::FluxDisk>> disks_;
  std::optional<std::size_t> in_drive_;
  mutable const devices::FluxDisk* report_disk_ = nullptr;
  mutable std::uint64_t report_changes_ = 0;
  mutable std::optional<DiskInfo::Report> report_;

  // the controls
  ControllerDefinition controller_def_;
  std::array<std::array<int, 8>, 7> key_index_{};
  std::array<std::array<std::size_t, 4>, 2> stick_index_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;

  // the printer
  bool printer_fitted_ = false;
  std::vector<std::uint8_t> printed_;
  static constexpr std::size_t kPrintedRoom = 32768;
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // sound chip logging (not state)
  bool chip_logging_ = false;
  std::vector<SoundChipLog::Write> chip_log_;
  std::uint32_t logged_cycles_ = 0;
  std::span<const std::int16_t> audio_;

  // the debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  std::uint8_t last_fetch_ = 0;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain vram_domain_{"VRAM", {}};
  ByteSpanDomain bios_domain_{"Monitor ROM", {}, false};
  ByteSpanDomain module_domain_{"Expansion RAM", {}};
  ByteSpanDomain fd5_ram_domain_{"FD-5 RAM", {}};
  ByteSpanDomain fd5_rom_domain_{"FD-5 ROM", {}, false};
  CartDomain cart_domain_;
  VdpRegsDomain vdp_regs_domain_;
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{{"cart", "Cartridge", {"bin", "rom"}, false},
                                      {"tape", "Tape", {"cas", "wav", "csw", "tzx"}}};
};

std::uint8_t Link::FetchMemory(std::uint16_t a) {
  const auto v = m->read(a);
  // RETI (ED 4D), seen on the bus by the daisy chain as the CPU fetches it
  if (v == 0x4D && m->last_fetch_ == 0xED) {
    m->reti();
  }
  m->last_fetch_ = v;
  return v;
}
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) { m->write(a, v); }
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
std::uint8_t Link::FetchDB() { return m->ack_vector_; }
void Link::IRQACKCallback() { m->acknowledge(); }
void Link::OnExecFetch(std::uint16_t /*a*/) {}

// ---- the FD-5 unit ----

Fd5::Fd5(M5& m, std::vector<std::uint8_t> rom)
    : m_(&m), rom_(std::move(rom)), ram_(0xC000, 0x00), cpu_(Fd5Link{this}) {
  fdc_.drives = {&drive_, nullptr, nullptr, nullptr};
  fdc_.configure_timing(4'000'000); // the FD-5's Z80 is 16 MHz / 4; the uPD765 runs on the same clock
  fdc_.reset();
}

void Fd5::power_on() {
  std::fill(ram_.begin(), ram_.end(), std::uint8_t{0x00});
  const auto disk = drive_.disk;
  drive_ = devices::FloppyDrive(devices::FloppyDriveProfile::kEme150);
  drive_.disk = disk;
  fdc_.configure_timing(4'000'000);
  fdc_.reset();
  motor_timer_ = 0;
  cpu_.Reset();
}

void Fd5::reset_line() {
  cpu_.ResetLine();
  fdc_.reset();
  drive_.motor_on = false;
  motor_timer_ = 0;
}

void Fd5::run_cycles(int tstates) {
  if (tstates <= 0) {
    return;
  }
  fdc_.clock(tstates);
  for (int i = 0; i < tstates; ++i) {
    cpu_.FlagI = fdc_.int_pending();
    cpu_.ExecuteOne();
  }
  if (motor_timer_ > 0) {
    motor_timer_ -= tstates;
    if (motor_timer_ <= 0) {
      motor_timer_ = 0;
      drive_.motor_on = false;
    }
  }
}

void Fd5::set_nmi(bool asserted) { cpu_.SetNonMaskableInterrupt(asserted); }

void Fd5::set_disk(std::shared_ptr<devices::FluxDisk> disk) { drive_.disk = std::move(disk); }

void Fd5::sync_state(emu::StateArchive& ar) {
  ar.section("fd5_unit", 1, [&] {
    ar.sync_vector("ram", ram_);
    ar.sync("motor_timer", motor_timer_);
    drive_.sync_state(ar);
    fdc_.sync_state(ar);
    cpu_.sync_state(ar);
  });
}

std::uint8_t Fd5::read_io(std::uint16_t port) {
  switch (port & 0xFF) {
  case 0x00:
    return fdc_.read_status();
  case 0x01:
    return fdc_.read_data();
  case 0x10:
    return m_->fd5_data_read();
  case 0x30:
    return m_->fd5_com_read();
  default:
    return 0xFF;
  }
}

void Fd5::write_io(std::uint16_t port, std::uint8_t v) {
  switch (port & 0xFF) {
  case 0x01:
    fdc_.write_data(v);
    break;
  case 0x10:
    m_->fd5_data_write(v);
    break;
  case 0x20:
    m_->fd5_com_write(v);
    break;
  case 0x40:
    // any write restarts the 3-second motor timeout (MAME's FDC_MOTOR_TIMEOUT)
    drive_.motor_on = true;
    motor_timer_ = 12'000'000;
    break;
  case 0x50:
    fdc_.terminal_count();
    break;
  default:
    break;
  }
}

std::uint8_t Fd5Link::FetchMemory(std::uint16_t a) { return f->fetch_memory(a); }
std::uint8_t Fd5Link::ReadMemory(std::uint16_t a) { return f->read_memory(a); }
void Fd5Link::WriteMemory(std::uint16_t a, std::uint8_t v) { f->write_memory(a, v); }
std::uint8_t Fd5Link::ReadHardware(std::uint16_t port) { return f->read_io(port); }
void Fd5Link::WriteHardware(std::uint16_t port, std::uint8_t v) { f->write_io(port, v); }

class M5Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    presets.push_back(
        {"m5-em5",
         "Sord M5 with the EM-5",
         "The European M5 with the EM-5 memory expansion.",
         {{"model", emu::SettingValue(std::string("Europe"))}, {"expansion", emu::SettingValue(std::string("EM5"))}}});
    presets.push_back({"m5-fd5",
                       "Sord M5 with the FD-5",
                       "The M5 with the 64KBI memory and the FD-5 floppy unit.",
                       {{"model", emu::SettingValue(std::string("Japan"))},
                        {"expansion", emu::SettingValue(std::string("64KBI"))},
                        {"fd5", emu::SettingValue(true)}}});
    const auto module = [&](const char* id, const char* label, const char* description, const char* expansion) {
      presets.push_back({id,
                         label,
                         description,
                         {{"model", emu::SettingValue(std::string("Europe"))},
                          {"expansion", emu::SettingValue(std::string(expansion))}}});
    };
    module("m5-64kbf", "Sord M5 with the 64KBF", "The European M5 with 64K and BASIC-F in one module.", "64KBF");
    module("m5-64krx", "Sord M5 with the 64KRX",
           "The European M5 with 64K and three BASICs in one module, chosen from a menu.", "64KRX");
    module("m5-64krx-msx", "Sord M5 with the 64KRX and MSX BASIC",
           "The European M5 with 64K, and MSX BASIC in the module's menu.", "64KRX-MSX");
    module("m5-brno", "Sord M5 with the Brno board",
           "The European M5 with a megabyte and two disk drives, which runs CP/M.", "Brno");
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"m5",
                                "",
                                "Sord M5",
                                "Sord M5",
                                "Vitrine contributors",
                                "The Sord M5 home computer (Japan or Europe): BASIC-I/G/F and game cartridges, "
                                "tapes on its cassette deck, the FD-5 floppy disk unit, memory modules with BASIC or "
                                "MSX BASIC in them, and the Brno board with CP/M.",
                                "Sord",
                                1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.58 MHz", "Texas Instruments TMS9918A", "Texas Instruments SN76489A", "4K",
         "cartridge, cassette, 3-inch disk (NEC uPD765A) or two 3.5-inch disks (Western Digital WD2797)"},
        {"Europe", "", "Texas Instruments TMS9929A", "", "", ""},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"m5.monitor_jp",
         "Sord M5 monitor ROM, Japanese (8K: sordjap.ic21)",
         false,
         {{"b0a4b3658fde68cb1f344dfb095bac16a78e9b3e", 8192, "sordjap.ic21 (MAME's m5)", S::Ideal}}},
        {"m5.monitor_eu",
         "Sord M5 monitor ROM, European (8K: sordint.ic21)",
         false,
         {{"ac042c4ae8272ad6abe09ae83492ef9a0026d0b2", 8192, "sordint.ic21 (MAME's m5p)", S::Ideal}}},
        {"m5.fd5",
         "FD-5 disk unit ROM (16K: its own Z80, uPD765 and 3-inch drive)",
         false,
         {{"b729500d3d2b2e807d384d44b76ea5ad23996f4a", 16384, "sordfd5.rom (MAME's m5)", S::Ideal}}},
        {"m5.basic_i",
         "BASIC-I cartridge (8K), put in for a tape that is started",
         false,
         {{"d11f7623919ee593e275e9f00f8a4acf7aed3cf5", 8192, "BASIC-I (198x)(Sord)(JP)", S::Ideal}}},
        {"m5.basic_f",
         "BASIC-F cartridge (20K), put in for a tape or disk in BASIC-F, and part of the 64KBF module",
         false,
         {{"9942b8f05a441b5dee7ab31ec5b8a643f7e268b8", 20480, "BASIC-F (198x)(Sord)(JP)", S::Ideal}}},
        {"m5.krx_2",
         "64KRX module: windows and BASIC-F's third part (8K)",
         false,
         {{"cd67d65fb51cdb3a47cc8350a878a77360a353c8", 8192, "krx_rom2.rom (MAME's 64krx)", S::Ideal}}},
        {"m5.krx_4",
         "64KRX module: BASIC-F (16K)",
         false,
         {{"be930946e7cd5f0f3e803792906e087cce122703", 16384, "krx_rom4.rom (MAME's 64krx)", S::Ideal}}},
        {"m5.basic_g",
         "BASIC-G cartridge (16K), put in for a tape in BASIC-G, and part of the 64KRX module",
         false,
         {{"071fa84c7b10d9d7841c504564825609ebf66140", 16384, "BASIC-G (198x)(Sord)(JP)", S::Ideal}}},
        {"m5.krx_6",
         "64KRX module: MSX BASIC, first part (16K)",
         false,
         {{"d8bf96fc4016e245fd84d713fd988dd503a38d0b", 16384, "krx_rom6.rom (MAME's 64krx)", S::Ideal}}},
        {"m5.krx_7",
         "64KRX module: MSX BASIC, second part (16K)",
         false,
         {{"9527236af9dd0db25498f4029793703ba8672af5", 16384, "krx_rom7.rom (MAME's 64krx)", S::Ideal}}},
        {"m5.brno",
         "Brno board: its own ROM and BASIC-I (16K)",
         false,
         {{"91f6ba97e85a2b3a317689635d425ee97413bbe3", 16384, "brno_rom12.rom (MAME's m5p_brno)", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<M5>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Return", "Return"},
        {"Key Space", "Space"},
        {"Key Ctrl", "Left Ctrl, Right Ctrl"},
        {"Key Func", "Tab"},
        {"Key Left Shift", "Left Shift"},
        {"Key Right Shift", "Right Shift"},
        {"Key Minus", "-"},
        {"Key Caret", "="},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Underscore", "`"},
        {"Key Backslash", "Backspace"},
        {"Key At", "["},
        {"Key Left Bracket", "]"},
        {"Key Semicolon", ";"},
        {"Key Colon", "'"},
        {"Key Right Bracket", "\\"},
        {"Key Comma", ","},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (int p = 1; p <= 2; ++p) {
      const auto pad = "Pad" + std::to_string(p) + " ";
      const auto n = "P" + std::to_string(p) + " ";
      b[n + "Up"] = pad + "Up, " + pad + "LStickUp";
      b[n + "Down"] = pad + "Down, " + pad + "LStickDown";
      b[n + "Left"] = pad + "Left, " + pad + "LStickLeft";
      b[n + "Right"] = pad + "Right, " + pad + "LStickRight";
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& m5_factory() {
  static const M5Factory factory;
  return factory;
}

} // namespace vitrine::cores
