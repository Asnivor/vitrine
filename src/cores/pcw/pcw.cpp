// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) Kevin Thacker (MAME's PCW driver)
// Derived from: MAME @ db241df3f0
//               src/mame/amstrad/pcw.cpp, pcw_v.cpp (license:GPL-2.0+, copyright-holders:Kevin Thacker): the
//               I/O map, the paging registers, the roller RAM's line entries, the system control commands, the
//               boot program's place in the printer controller's ROM, the keyboard controller's wiring and its
//               serial link to the gate array.
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later
//
// The Amstrad PCW. Its gate array does nearly everything: a Z80 at 4 MHz, 256K or 512K of RAM paged in 16K blocks
// (the CPC-like mode with separate read and write blocks, and the extended mode), the screen of 720 x 256 pixels
// drawn from RAM through the "roller RAM" (a table giving each scan line's address, so the screen scrolls by
// rewriting the table, or by the top line's offset), a 300 Hz interrupt counted in a 4-bit counter, the beeper,
// and the keyboard: its 8048 scans the matrix and sends the keys to the gate array, which shows them in the top 16
// bytes of block 3. The FDC (a uPD765A, in non-DMA mode) interrupts on INT or NMI as the gate array is told.
//
// The machine has no ROM: at power-on the printer controller feeds the Z80 a short boot program (it loads track 0
// sector 1 to &F000 and jumps to &F010). As MAME does, the program is taken from the printer controller's ROM, where
// it lies at &300, and put in RAM at &0002 (the RAM starting cleared, so the CPU runs into it from &0000).

#include "cores/pcw/pcw.h"

#include "common/hash.h"
#include "cores/pcw/keyboard.h"
#include "cores/pcw/printer.h"
#include "devices/cpu/mcs48/mcs48.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_disassembler.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

// ---- timing: the 32 MHz crystal / 8 for the Z80; the screen's 16 MHz pixels, 1024 a line (64 us), 312 lines ----
constexpr int kCpuHz = 4'000'000;
// The dk'tronics board's sound chip. No document gives its clock: the games' note tables (Bounder, Head over Heels,
// Spirits, Pac-Mania) are in tune at 1 MHz (C is 3822 or a part of it).
constexpr int kAyHz = 1'000'000;
constexpr int kLineCycles = 256;
constexpr int kLines = 312;
constexpr int kFrameCycles = kLineCycles * kLines; // 79,872: 50.08 Hz
constexpr int kDisplayLines = 256;
constexpr int kTickLines = 52;   // the 300 Hz interrupt: every 52 lines, six a frame
constexpr int kVsyncLine = 280;  // the frame sync: 4 lines from here
constexpr int kVsyncLines = 4;
// The gate array's screen fetches hold the Z80 off the bus: it runs about 15% slower than 4 MHz (MAME: 47 cycles a
// displayed line).
constexpr int kVideoWait = 47;
constexpr int kFdcPoll = 16;     // how often a busy FDC is caught up (cycles)
constexpr int kKbDivider = 12;   // the 8048 at 5 MHz: a machine cycle (15 clocks) is 12 of the Z80's
// the picture: 720 pixels with a border round them; in the line, the picture from pixel kActiveStart after the
// line sync's leading edge
constexpr int kBorder = 16;
constexpr int kPicW = 720 + 2 * kBorder;
constexpr int kPicH = kDisplayLines + 2 * kBorder;
constexpr int kLinePixels = 1024;
constexpr int kHsyncPixels = 75;
constexpr int kActiveStart = 184;

enum class Model { Pcw8256, Pcw8512, Pcw9512, Pcw9256, Pcw9512Plus };
enum class DriveKind { None, Ss3, Ds3, Ds35 };
enum class Joystick { None, Kempston, Spectravideo, Cascade, DkTronics };

struct ModelInfo {
  const char* key;
  const char* name;
  int ram_kb;
  DriveKind a, b;
  bool white;        // the paper-white monitor
  bool parallel;     // a Centronics port at &FC/&FD (the 8256/8512 have the dot-matrix printer's controller there)
  const char* printer_fw;
};

constexpr std::array<ModelInfo, 5> kModels = {{
    {"PCW8256", "PCW8256", 256, DriveKind::Ss3, DriveKind::None, false, false, "pcw.printer"},
    {"PCW8512", "PCW8512", 512, DriveKind::Ss3, DriveKind::Ds3, false, false, "pcw.printer"},
    {"PCW9512", "PCW9512", 512, DriveKind::Ds3, DriveKind::None, true, true, "pcw.printer9512"},
    {"PCW9256", "PCW9256", 256, DriveKind::Ds35, DriveKind::None, true, true, "pcw.printer"},
    {"PCW9512Plus", "PCW9512+", 512, DriveKind::Ds35, DriveKind::None, true, true, "pcw.printer9512"},
}};

Model model_of(const std::string& key) {
  for (std::size_t i = 0; i < kModels.size(); ++i) {
    if (key == kModels[i].key) {
      return static_cast<Model>(i);
    }
  }
  return Model::Pcw8256;
}

// The drives: the 8256's and 8512's A is a single-sided 40-track 3" (180K, as the +3's); the 8512's B and the 9512's
// a double-sided 80-track 3" (720K); the 9256's and 9512+'s a 3.5" (720K).
const devices::FloppyDriveProfile kDs3{80, 2, 300, 1000, 6, 15};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The PCW8256 (256K, one 180K 3\" drive, the green monitor), the PCW8512 (512K, a second drive of "
               "720K), the PCW9512 (512K, a 720K 3\" drive, the paper-white monitor and a parallel port), the "
               "PCW9256 (256K, a 3.5\" drive) or the PCW9512+ (512K, a 3.5\" drive).",
               "PCW8256",
               {{"PCW8256", "PCW8256"},
                {"PCW8512", "PCW8512"},
                {"PCW9512", "PCW9512"},
                {"PCW9256", "PCW9256"},
                {"PCW9512Plus", "PCW9512+"}});
    s.add_enum("ram", "Memory", "The RAM fitted. Automatic: the model's (256K or 512K; many 8256s were upgraded).",
               "Automatic", {{"Automatic", "Automatic"}, {"256", "256K"}, {"512", "512K"}});
    s.add_enum("drive_b", "Second drive",
               "Drive B: the 8512's 720K drive, fitted to any model (it is the same kind of drive as the model's own "
               "on the 9512 and later). Automatic: the model's.",
               "Automatic", {{"Automatic", "Automatic"}, {"None", "None"}, {"Fitted", "Fitted"}});
    s.add_enum("joystick", "Joystick",
               "A joystick interface: Kempston's (port &9F), Spectravideo's or Cascade's (port &E0), or dk'tronics' "
               "(ports &A9 to &AB), a board that has a sound chip as well, for the games with music. Batman and Head "
               "over Heels read any of them.",
               "None",
               {{"None", "None"},
                {"Kempston", "Kempston"},
                {"Spectravideo", "Spectravideo"},
                {"Cascade", "Cascade"},
                {"DKTronics", "dk'tronics, with sound"}});
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("display", "Display",
               "The picture through the PCW's own monitor (its scan and phosphor: green on the 8256 and 8512, "
               "paper-white on the 9512 and later), or clean (the pixels alone).",
               "Monitor", {{"Monitor", "Monitor"}, {"Clean", "Clean"}});
    s.add_int("brightness", "Brightness", "The monitor's brightness knob.", 0, -50, 50);
    s.add_int("beep_volume", "Beeper volume", "The beeper's volume.", 60, 0, 100);
    s.add_int("sound_volume", "Sound board volume", "The volume of the dk'tronics board's sound chip.", 75, 0, 100);
    return s;
  }();
  return schema;
}

class Pcw;

struct Link {
  Pcw* m;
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
using Cpu = devices::Z80<Link>;

// The keyboard's 8048: P1 and P2's top four bits pick the line (low), BUS reads it (low for a key down); P2 bit 1
// is the serial link's clock and bit 0 its data, to the gate array.
struct KbLink {
  Pcw* m;
  std::uint8_t port_in(int port);
  void port_out(int port, std::uint8_t v);
  std::uint8_t bus_in();
  void bus_out(std::uint8_t) {}
  bool t0() { return false; }
  bool t1() { return true; }
  bool irq() { return false; }
};
using KbCpu = devices::Mcs48<KbLink>;

constexpr const char* kStick[] = {"Up", "Down", "Left", "Right", "Fire"};

class Pcw final : public Core,
                  private MemoryDomains,
                  private MediaBay,
                  private OnScreenKeyboard,
                  private DriveLight,
                  private DriveActivity,
                  private DiskInfo,
                  private Debuggable,
                  private Disassembler,
                  private Tracer,
                  private ExecHooks,
                  private devices::FdcHost {
  friend struct Link;
  friend struct KbLink;

public:
  explicit Pcw(const CoreCreateParams& params)
      : model_(model_of(params.sync_settings.get_string("model"))), info_(kModels[static_cast<std::size_t>(model_)]),
        kb_rom_(load_firmware(params, "pcw.keyboard", 0x400)), printer_rom_(load_firmware(params, info_.printer_fw, 0)),
        cpu_(Link{this}), kbd_(KbLink{this}, kb_rom_, 64), controller_def_("PCW Controller") {
    const auto& sync = params.sync_settings;
    const auto& ram = sync.get_string("ram");
    const int ram_kb = ram == "Automatic" ? info_.ram_kb : std::stoi(ram);
    ram_.assign(static_cast<std::size_t>(ram_kb) * 1024, 0);
    blocks_ = static_cast<int>(ram_.size() / 0x4000);
    const auto& j = sync.get_string("joystick");
    joystick_ = j == "Kempston"       ? Joystick::Kempston
                : j == "Spectravideo" ? Joystick::Spectravideo
                : j == "Cascade"      ? Joystick::Cascade
                : j == "DKTronics"    ? Joystick::DkTronics
                                      : Joystick::None;
    if (joystick_ == Joystick::DkTronics) {
      ay_.emplace();
      ay_->init(kAyHz, kCpuHz, kFrameCycles);
      ay_->set_pan(devices::Ay3891x::Pan::Mono);
      // the joystick on the chip's port: b6 fire, b5 up, b4 down, b3 right, b2 left (low when pressed)
      ay_->port_a_input = [this] { return static_cast<std::uint8_t>(~stick_bits({5, 4, 2, 3, 6})); };
    }

    // the drives
    const auto& b = sync.get_string("drive_b");
    drive_kind_[0] = info_.a;
    drive_kind_[1] = b == "None" ? DriveKind::None : b == "Fitted" ? (info_.a == DriveKind::Ds35 ? DriveKind::Ds35 : DriveKind::Ds3) : info_.b;
    for (std::size_t d = 0; d < 2; ++d) {
      if (drive_kind_[d] == DriveKind::None) {
        continue;
      }
      drives_[d] = std::make_unique<devices::FloppyDrive>(profile_of(drive_kind_[d]));
      media_slots_.push_back({d == 0 ? "drive_a" : "drive_b", d == 0 ? "Drive A" : "Drive B",
                              devices::with_flux_extensions({"dsk", "edsk", "udi", "fdi", "td0", "img"})});
    }
    // only US0 is wired: units 2 and 3 are drives A and B again
    fdc_.drives[0] = fdc_.drives[2] = drives_[0].get();
    fdc_.drives[1] = fdc_.drives[3] = drives_[1].get();
    fdc_.host = this;
    fdc_.configure_timing(kCpuHz);
    fdc_.fm_reads = false; // (an MFM-only data separator, as Amstrad's other machines with this FDC)
    if (!info_.parallel) {
      printer_ = std::make_unique<pcw::Printer8041>(printer_rom_);
    }

    for (std::size_t line = 0; line < pcw::kMatrix.size(); ++line) {
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const char* name = pcw::kMatrix[line][bit];
        key_index_[line][bit] = name != nullptr ? static_cast<int>(controller_def_.add_button(name, "Keyboard")) : -1;
      }
    }
    if (joystick_ != Joystick::None) {
      for (std::size_t i = 0; i < 5; ++i) {
        stick_index_[i] = controller_def_.add_button(std::string("P1 ") + kStick[i], "Joystick");
      }
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    synth_.set_rates(kCpuHz, kAudioSampleRate);
    picture_.assign(static_cast<std::size_t>(kPicW) * kPicH, 0xFF000000u);
    signal_line_.assign(kLinePixels, 0xFF000000u);
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
      reboot(); // (the machine comes out of reset as the button is let go)
    }
    power_held_ = power;
    reset_held_ = reset;
    read_controls(input);
    polled_ = false;
    render_ = flags.render_video;

    while (cpu_.TotalExecutedCycles < kFrameCycles) {
      if (cpu_.TotalExecutedCycles >= next_line_) {
        line_event();
        continue;
      }
      if (fdc_.active() && cpu_.TotalExecutedCycles >= fdc_next_) [[unlikely]] {
        // a command under way: the FDC is followed closely (a byte every 128 cycles), for its interrupt's timing
        fdc_catch_up();
        fdc_next_ = cpu_.TotalExecutedCycles + kFdcPoll;
      }
      if (reset_held_) {
        cpu_.TotalExecutedCycles = std::min<std::int64_t>(next_line_, kFrameCycles);
        continue;
      }
      cpu_.ExecuteOne();
    }
    fdc_catch_up();
    kb_catch_up();
    if (printer_) {
      printer_->catch_up(kFrameCycles);
      printer_->end_frame(kFrameCycles);
    }
    beep_to(kFrameCycles);
    if (ay_) {
      ay_->end_frame(synth_);
    }
    if (flags.render_video) {
      finish_picture();
    }
    audio_ = synth_.end_frame(kFrameCycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    // the next frame's clocks start from 0
    cpu_.TotalExecutedCycles -= kFrameCycles;
    fdc_last_ -= kFrameCycles;
    fdc_next_ -= kFrameCycles;
    kb_time_ -= kFrameCycles;
    beep_next_ -= static_cast<std::int64_t>(kFrameCycles) * 3;
    next_line_ = 0;
    line_ = 0;
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(kFrameCycles)};
  }

  [[nodiscard]] VideoView video() const override {
    if (monitor_on_) {
      const auto& mon = *monitor_;
      return {mon.picture().data(), mon.width(), mon.height(), mon.width(), mon.width(), mon.virtual_height(), 2};
    }
    // 16 MHz pixels against square ones (14.75 MHz at 576 lines): narrower than they are high, and a scan line two
    return {picture_.data(), kPicW, kPicH, kPicW, kPicW * 59 / 64, kPicH * 2};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }
  [[nodiscard]] Rational refresh_rate() const override { return Rational{kCpuHz, kFrameCycles}; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void put_settings(const SettingsValues& s) override {
    monitor_on_ = s.get_string("display") == "Monitor";
    if (monitor_on_ && !monitor_) {
      devices::CrtMonitor::Profile::Signal sig;
      sig.pixel_hz = 16'000'000;
      sig.line_pixels = kLinePixels;
      sig.field_lines = kLines;
      sig.sync_pixels = kHsyncPixels;
      sig.pal = true;
      sig.active_start = kActiveStart - kBorder;
      sig.active_width = kPicW;
      sig.active_first_line = kLines - kBorder - kVsyncLine;
      sig.active_lines = kPicH;
      monitor_ = std::make_unique<devices::CrtMonitor>(devices::CrtMonitor::Profile::c1084s(sig));
    }
    if (monitor_) {
      monitor_->set_brightness(static_cast<int>(s.get_int("brightness")));
    }
    beep_amp_ = static_cast<int>(s.get_int("beep_volume")) * 80;
    if (ay_) {
      ay_->set_volume(static_cast<int>(s.get_int("sound_volume")));
    }
  }

  void sync_state(StateArchive& ar) override {
    ar.section("pcw", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 1, [&] {
        ar.sync_array("banks", std::span(banks_));
        ar.sync("bank_force", bank_force_);
        ar.sync("roller", roller_addr_);
        ar.sync("scroll", scroll_);
        ar.sync("video_ctrl", video_ctrl_);
        ar.sync("counter", counter_);
        ar.sync("fdc_code", fdc_code_);
        ar.sync("fdc_int", fdc_int_);
        ar.sync("nmi_flag", nmi_flag_);
        ar.sync("vblank", vblank_);
        ar.sync("next_line", next_line_);
        ar.sync("line", line_);
        ar.sync("fdc_last", fdc_last_);
        ar.sync("fdc_next", fdc_next_);
        ar.sync("motor", motor_);
        ar.sync("beep_on", beep_on_);
        ar.sync("beep_level", beep_level_);
        ar.sync("beep_next", beep_next_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_vector("ram", ram_);
      });
      ar.section("keyboard", 1, [&] {
        ar.sync("time", kb_time_);
        ar.sync_array("data", std::span(kb_data_));
        ar.sync("prev", kb_prev_);
        ar.sync("reset_seq", kb_reset_seq_);
        ar.sync("count", kb_count_);
        ar.sync("selected", kb_selected_);
        ar.sync("buffer", kb_buffer_);
        kbd_.sync_state(ar);
      });
      if (printer_) {
        printer_->sync_state(ar);
      }
      ar.section("disks", 1, [&] {
        fdc_.sync_state(ar);
        for (std::size_t d = 0; d < 2; ++d) {
          if (!drives_[d]) {
            continue;
          }
          drives_[d]->sync_state(ar);
          disks_[d].sync_state(ar, std::string("pcw/disk") + (d == 0 ? "a" : "b"));
          if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(d);
          }
          for (auto& e : disks_[d].entries()) {
            e.value->sync_writes(ar);
          }
        }
      });
      cpu_.sync_state(ar);
      synth_.sync_state(ar);
      if (ay_) {
        ay_->sync_state(ar);
      }
      if (ar.is_reading()) {
        page();
      }
    });
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) {
    const auto p = static_cast<std::size_t>(a >> 14);
    if (rd_block_[p] == 3 && (a & 0x3FF0) == 0x3FF0) [[unlikely]] {
      // the keyboard, as its controller last sent it
      kb_catch_up();
      polled_ = true;
      return kb_data_[a & 15];
    }
    return rd_[p][a & 0x3FFF];
  }
  // The same without disturbing anything (the debugger's view).
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t a) const {
    const auto p = static_cast<std::size_t>(a >> 14);
    if (rd_block_[p] == 3 && (a & 0x3FF0) == 0x3FF0) {
      return kb_data_[a & 15];
    }
    return rd_[p][a & 0x3FFF];
  }
  void write(std::uint16_t a, std::uint8_t v) {
    if (ram_access_hook_) [[unlikely]] {
      ram_access_hook_(a, true);
    }
    wr_[a >> 14][a & 0x3FFF] = v;
  }

  std::uint8_t in(std::uint16_t port) {
    const int p = port & 0xFF;
    if (p < 0x80) {
      fdc_catch_up();
      if ((p & 1) != 0) {
        const auto v = fdc_.read_data();
        fdc_lines();
        return v;
      }
      return fdc_.read_status();
    }
    switch (p) {
    case 0xF4: { // the status, clearing the 300 Hz counter (and its interrupt)
      const auto v = status();
      counter_ = 0;
      update_interrupts();
      return v;
    }
    case 0xF8:
      return status();
    case 0xFC:
    case 0xFD:
      return printer_read(p);
    default:
      return p >= 0x80 && p < 0xF0 ? expansion_read(p) : 0xFF;
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    const int p = port & 0xFF;
    if (p < 0x80) {
      if ((p & 1) != 0) {
        fdc_catch_up();
        fdc_.write_data(v);
        fdc_lines();
      }
      return;
    }
    switch (p) {
    case 0xAA:
    case 0xAB:
      if (ay_) {
        ay_out(p, v);
      }
      return;
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      banks_[static_cast<std::size_t>(p - 0xF0)] = v;
      page();
      return;
    case 0xF4:
      bank_force_ = v;
      page();
      return;
    case 0xF5: // the roller RAM: b7-5 its block, b4-0 its address / 512
      roller_addr_ = static_cast<std::uint32_t>(((v >> 5) & 7) << 14 | (v & 0x1F) << 9);
      return;
    case 0xF6: // the screen's top line
      scroll_ = v;
      return;
    case 0xF7: // b7 inverse video, b6 the screen on
      video_ctrl_ = v;
      return;
    case 0xF8:
      system_control(v);
      return;
    case 0xFC:
    case 0xFD:
      if (printer_) {
        printer_->catch_up(now());
        printer_->write(p == 0xFD, v);
      }
      return;
    default:
      return;
    }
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
    case ServiceId::DriveActivity:
      return static_cast<DriveActivity*>(this);
    case ServiceId::DiskInfo:
      return static_cast<DiskInfo*>(this);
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
  static std::vector<std::uint8_t> load_firmware(const CoreCreateParams& params, const char* id, std::size_t min) {
    auto rom = params.firmware ? params.firmware(id) : std::nullopt;
    if (!rom || rom->size() < std::max<std::size_t>(min, 0x400)) {
      throw std::runtime_error(std::string("The PCW needs its ") +
                               (std::string(id) == "pcw.keyboard" ? "keyboard controller's ROM" : "printer controller's ROM (its boot program)") +
                               " (" + id + "): see the firmware manager.");
    }
    return std::move(*rom);
  }

  static devices::FloppyDriveProfile profile_of(DriveKind k) {
    switch (k) {
    case DriveKind::Ds3:
      return kDs3;
    case DriveKind::Ds35:
      return devices::FloppyDriveProfile::kFloppy35;
    default:
      return devices::FloppyDriveProfile::kEme150;
    }
  }

  [[nodiscard]] std::int64_t now() const { return cpu_.TotalExecutedCycles; }

  // ---- the gate array ----

  // &F8 (and &F4): b6 the frame flyback, b5 the FDC's interrupt, b4 set (MAME: the 50 Hz option), b3-0 the 300 Hz
  // interrupts counted since &F4 was last read.
  [[nodiscard]] std::uint8_t status() const {
    return static_cast<std::uint8_t>(counter_ | (vblank_ ? 0x40 : 0) | 0x10 | (fdc_int_ ? 0x20 : 0));
  }

  // The interrupts: INT while the 300 Hz counter isn't cleared, or the FDC's interrupt when it is put on INT; NMI
  // held from the FDC's interrupt (put on NMI) until it is put elsewhere.
  void update_interrupts() {
    cpu_.FlagI = counter_ != 0 || (fdc_code_ == 1 && fdc_int_);
    cpu_.SetNonMaskableInterrupt(nmi_flag_);
  }

  void on_fdc_interrupt(bool) override { fdc_lines(); }

  // The FDC's interrupt line: in non-DMA mode it is also up while a byte waits in the execution phase (MSR's RQM with
  // EXM). Its rising edge, put on NMI, holds NMI until the line is put elsewhere: CP/M's NMI routine then takes every
  // byte of the sector, polling the MSR.
  void fdc_lines() {
    const bool line = fdc_.int_pending() || (fdc_.read_status() & 0xA0) == 0xA0;
    if (line && !fdc_int_ && fdc_code_ == 0) {
      nmi_flag_ = true;
    }
    fdc_int_ = line;
    update_interrupts();
  }

  void system_control(std::uint8_t v) {
    switch (v) {
    case 0: // the end of the bootstrap
      break;
    case 1: // reboot
      reboot();
      break;
    case 2: // the FDC's interrupt to NMI
      fdc_code_ = 0;
      break;
    case 3: // to INT
      fdc_code_ = 1;
      nmi_flag_ = false;
      break;
    case 4: // to neither
      fdc_code_ = 2;
      nmi_flag_ = false;
      break;
    case 5: // the FDC's terminal count on, and off
      fdc_catch_up();
      fdc_.terminal_count();
      break;
    case 6:
      break;
    case 7: // screen on, off (MAME: nothing)
    case 8:
      break;
    case 9: // the drives' motors
    case 10:
      fdc_catch_up();
      motor_ = v == 9;
      for (auto& d : drives_) {
        if (d) {
          d->motor_on = motor_;
        }
      }
      break;
    case 11: // the beeper
    case 12:
      beep_to(static_cast<int>(now()));
      set_beep(v == 11);
      break;
    default:
      break;
    }
    update_interrupts();
  }

  // ---- memory paging: &F0-&F3 for &0000, &4000, &8000, &C000. b7 set: the block in b6-0 (the extended mode);
  // clear: the write block in b2-0 and the read block in b6-4, unless &F4's bit for the bank forces reads to the
  // write block (b7 &C000, b6 &0000, b5 &8000, b4 &4000) ----

  void page() {
    static constexpr std::array<std::uint8_t, 4> kForce = {0x40, 0x10, 0x20, 0x80};
    for (std::size_t b = 0; b < 4; ++b) {
      const auto v = banks_[b];
      int rd = 0, wr = 0;
      if ((v & 0x80) != 0) {
        rd = wr = v & 0x7F;
      } else {
        wr = v & 7;
        rd = (bank_force_ & kForce[b]) != 0 ? v & 7 : (v >> 4) & 7;
      }
      rd %= blocks_;
      wr %= blocks_;
      rd_block_[b] = rd;
      rd_[b] = ram_.data() + static_cast<std::size_t>(rd) * 0x4000;
      wr_[b] = ram_.data() + static_cast<std::size_t>(wr) * 0x4000;
    }
  }

  // ---- the frame: once a line, the screen line, the 300 Hz interrupt, the flyback, the FDC ----

  void line_event() {
    const int l = line_;
    if (l < kDisplayLines) {
      if (render_) {
        draw_line(l);
      }
      cpu_.TotalExecutedCycles += kVideoWait;
    }
    vblank_ = l >= kDisplayLines;
    if (l % kTickLines == 0) {
      counter_ = static_cast<std::uint8_t>(std::min(15, counter_ + 1));
    }
    fdc_catch_up();
    update_interrupts();
    ++line_;
    next_line_ += kLineCycles;
  }

  [[nodiscard]] std::uint32_t ink() const { return info_.white ? 0xFFF4F4F0u : 0xFF4AFF20u; }
  [[nodiscard]] std::uint32_t pen(bool on) const {
    const bool lit = on != ((video_ctrl_ & 0x80) != 0);
    return lit ? ink() : 0xFF000000u;
  }

  // A line of the screen: its address from the roller RAM's entry (bits 15-13 the block, 12-3 the address in 16-byte
  // units, 2-0 the row in the character), then 90 bytes 8 apart (the screen is laid out in character cells).
  void draw_line(int l) {
    auto* row = picture_.data() + static_cast<std::size_t>(l + kBorder) * kPicW;
    const std::uint32_t paper = pen(false), lit = pen(true);
    if ((video_ctrl_ & 0x40) == 0) {
      // the screen off: all of it in the ink's colour (MAME's reading: lit, or dark when inverted; the boot program
      // keeps it dark, inverted, while it loads)
      std::fill(row, row + kPicW, lit);
      return;
    }
    std::fill(row, row + kBorder, paper);
    std::fill(row + kBorder + 720, row + kPicW, paper);
    const auto offs = static_cast<std::uint32_t>((scroll_ * 2 + l * 2) & 511);
    const auto entry_at = roller_addr_ + offs;
    const auto entry = static_cast<std::uint32_t>(ram_[entry_at % ram_.size()] | (ram_[(entry_at + 1) % ram_.size()] << 8));
    const std::uint32_t base = ((entry & 0xE000) << 1) + ((entry & 0x1FF8) << 1) + (entry & 7);
    auto* px = row + kBorder;
    for (std::uint32_t c = 0; c < 90; ++c) {
      const std::uint8_t byte = ram_[(base + c * 8) & 0x1FFFF];
      for (int b = 0; b < 8; ++b) {
        *px++ = (byte & (0x80 >> b)) != 0 ? lit : paper;
      }
    }
  }

  // The frame done: the top and bottom borders, and the picture through the monitor (its sync as the gate array
  // gives it).
  void finish_picture() {
    const std::uint32_t paper = pen((video_ctrl_ & 0x40) == 0);
    std::fill(picture_.begin(), picture_.begin() + static_cast<std::ptrdiff_t>(kBorder * kPicW), paper);
    std::fill(picture_.end() - static_cast<std::ptrdiff_t>(kBorder * kPicW), picture_.end(), paper);
    if (!monitor_on_) {
      return;
    }
    auto& mon = *monitor_;
    for (int l = 0; l < kLines; ++l) {
      // the frame's line l in the picture: the display's lines 0-255 at rows 16-271, the borders round them
      int row = -1;
      if (l < kDisplayLines + kBorder) {
        row = l + kBorder;
      } else if (l >= kLines - kBorder) {
        row = l - (kLines - kBorder);
      }
      std::fill(signal_line_.begin(), signal_line_.end(), 0xFF000000u);
      if (row >= 0) {
        const auto* src = picture_.data() + static_cast<std::size_t>(row) * kPicW;
        std::copy(src, src + kPicW, signal_line_.begin() + (kActiveStart - kBorder));
      }
      const bool vs = l >= kVsyncLine && l < kVsyncLine + kVsyncLines;
      for (int x = 0; x < kLinePixels; ++x) {
        const bool hs = vs ? x < kLinePixels - kHsyncPixels : x < kHsyncPixels;
        mon.video_clock(signal_line_[static_cast<std::size_t>(x)], hs, vs, true);
      }
    }
    mon.end_frame();
  }

  // ---- the beeper: a fixed tone (MAME's 3750 Hz) the gate array turns on and off. Its edges are kept in thirds
  // of a cycle: half a period is 1600/3 cycles. ----
  static constexpr std::int64_t kBeepHalf = 1600; // (thirds of a cycle)

  void set_beep(bool on) {
    if (on == beep_on_) {
      return;
    }
    beep_on_ = on;
    if (on) {
      beep_next_ = now() * 3 + kBeepHalf;
      beep_edge(true, now());
    } else if (beep_level_) {
      beep_edge(false, now());
    }
  }
  void beep_edge(bool level, std::int64_t at) {
    if (level == beep_level_) {
      return;
    }
    beep_level_ = level;
    const int d = level ? beep_amp_ : -beep_amp_;
    synth_.add_delta(static_cast<std::uint32_t>(std::clamp<std::int64_t>(at, 0, kFrameCycles)), d, d);
  }
  void beep_to(int t) {
    if (!beep_on_) {
      return;
    }
    while (beep_next_ <= static_cast<std::int64_t>(t) * 3) {
      beep_edge(!beep_level_, beep_next_ / 3);
      beep_next_ += kBeepHalf;
    }
  }

  // ---- the FDC ----

  void fdc_catch_up() {
    auto delta = now() - fdc_last_;
    fdc_last_ = now();
    while (delta > 0) {
      const int step = static_cast<int>(std::min<std::int64_t>(delta, 100'000));
      fdc_.clock(step);
      delta -= step;
    }
    fdc_lines();
  }

  // ---- the keyboard's 8048 and its link: 12-bit messages, the first 4 bits the byte's place (&3FF0 + n), then
  // the byte; a bit taken as the clock falls; the data line toggling four times with the clock still begins a
  // message again. ----

  void kb_catch_up() {
    while (kb_time_ < now()) {
      kb_time_ += static_cast<std::int64_t>(kbd_.step()) * kKbDivider;
    }
  }

  void kb_port2(std::uint8_t v) {
    if ((kb_prev_ & 0x02) != 0 && (v & 0x02) == 0) {
      kb_bit((v & 1) != 0);
      kb_reset_seq_ = 0;
    }
    if ((kb_prev_ & 0x01) != (v & 0x01)) {
      if (++kb_reset_seq_ > 3) {
        kb_count_ = 0;
      }
    }
    kb_prev_ = v;
  }
  void kb_bit(bool bit) {
    const int seq = kb_count_ % 12;
    if (seq < 4) {
      const auto m = static_cast<std::uint8_t>(8 >> seq);
      kb_selected_ = bit ? static_cast<std::uint8_t>(kb_selected_ | m) : static_cast<std::uint8_t>(kb_selected_ & ~m);
    } else {
      const auto m = static_cast<std::uint8_t>(0x80 >> (seq - 4));
      kb_buffer_ = bit ? static_cast<std::uint8_t>(kb_buffer_ | m) : static_cast<std::uint8_t>(kb_buffer_ & ~m);
    }
    if (++kb_count_ >= 12) {
      kb_data_[kb_selected_ & 15] = kb_buffer_;
      kb_count_ = 0;
    }
  }
  // The line the 8048 selects (P1 and P2's top bits, low), as BUS reads it: low for a key down.
  [[nodiscard]] std::uint8_t kb_line() const {
    const unsigned sel = ((kbd_.p2() & 0xF0u) << 4) | kbd_.p1();
    for (std::size_t x = 0; x < 12; ++x) {
      if ((sel & (1u << x)) == 0) {
        return x < matrix_.size() ? matrix_[x] : 0xFF;
      }
    }
    return 0xFF;
  }

  // ---- the expansion ports, the printer ----

  std::uint8_t expansion_read(int p) {
    switch (p) {
    case 0x9F: // Kempston: b4 fire, b3 up, b2 down, b1 left, b0 right (high when pressed)
      if (joystick_ == Joystick::Kempston) {
        polled_ = true;
        return stick_bits({3, 2, 1, 0, 4});
      }
      return 0xFF;
    case 0xE0: // Spectravideo: b4 right, b3 up, b2 left, b1 fire, b0 down, b6-5 set
      if (joystick_ == Joystick::Spectravideo) {
        polled_ = true;
        return static_cast<std::uint8_t>(0x60 | stick_bits({3, 0, 2, 4, 1}));
      }
      if (joystick_ == Joystick::Cascade) { // b7 fire, b4 up, b2 down, b1 right, b0 left (low when pressed)
        polled_ = true;
        return static_cast<std::uint8_t>(~stick_bits({4, 2, 0, 1, 7}));
      }
      return 0xFF;
    case 0xA9: // dk'tronics: the selected register, 14 for the joystick
      if (ay_) {
        polled_ |= ay_->selected_register() == 14;
        return static_cast<std::uint8_t>(ay_->read());
      }
      return 0xFF;
    case 0xE1:
    case 0xE3:
      return 0x7F;
    case 0x85:
      return 0xFE;
    default:
      return 0xFF;
    }
  }
  // The dk'tronics board's chip: &AA selects a register, &AB writes it.
  void ay_out(int p, std::uint8_t v) {
    if (p == 0xAA) {
      ay_->select_register(v & 15);
    } else {
      ay_->update(synth_, static_cast<int>(std::clamp<std::int64_t>(now(), 0, kFrameCycles)));
      ay_->write(v);
    }
  }
  [[nodiscard]] std::uint8_t stick_bits(std::array<int, 5> bit_of) const {
    std::uint8_t v = 0;
    for (std::size_t i = 0; i < 5; ++i) {
      if (stick_[i]) {
        v = static_cast<std::uint8_t>(v | (1u << bit_of[i]));
      }
    }
    return v;
  }

  // &FC/&FD: on the 8256 and 8512 the printer controller (an 8041: data, and status or command); on the 9512 and
  // later the parallel port. The port itself is not emulated: &FC reads as a byte the printer has taken (0), and
  // &FD as a printer that is there and idle. Its status byte is what the 9512's CP/M printer driver (and its
  // startup's DAISY command) waits on: bit 1 busy (0 = not busy) before a byte is written, bit 0 acknowledge
  // (1 = done) after it, and bits 7 and 5 (no error, selected) high before a status is taken. MAME answers &DFh,
  // which leaves bit 5 low and so spins the 9512's CP/M for ever at its first printer check.
  std::uint8_t printer_read(int p) {
    if (!printer_) {
      return p == 0xFD ? 0xBD : 0x00;
    }
    printer_->catch_up(now());
    return printer_->read(p == 0xFD);
  }

  // ---- the controls ----

  void read_controls(const InputFrame& input) {
    for (std::size_t line = 0; line < pcw::kMatrix.size(); ++line) {
      std::uint8_t bits = 0xFF;
      for (std::size_t bit = 0; bit < 8; ++bit) {
        const int k = key_index_[line][bit];
        if (k >= 0 && input.pressed(static_cast<std::size_t>(k))) {
          bits = static_cast<std::uint8_t>(bits & ~(1u << bit));
        }
      }
      matrix_[line] = bits;
    }
    for (std::size_t i = 0; i < 5; ++i) {
      stick_[i] = joystick_ != Joystick::None && input.pressed(stick_index_[i]);
    }
  }

  // ---- power and reset ----

  // Power on: the RAM cleared, the boot program at &0002 (from the printer controller's ROM, &300), the banks at
  // blocks 0-3, CPC-style reads forced to the write blocks; the keyboard controller starts.
  void power_on() {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    kb_data_.fill(0);
    kbd_.reset();
    kb_prev_ = 0xFF;
    kb_reset_seq_ = kb_count_ = 0;
    kb_selected_ = kb_buffer_ = 0;
    kb_time_ = now();
    if (printer_) {
      printer_->reset(now());
    }
    fdc_code_ = 2;
    reboot();
  }

  // The gate array's reboot (&F8 command 1, the reset button): the CPU reset and the boot program run again.
  void reboot() {
    for (std::size_t i = 0; i < 256 && 0x300 + i < printer_rom_.size(); ++i) {
      ram_[2 + i] = printer_rom_[0x300 + i];
    }
    ram_[0] = ram_[1] = 0;
    banks_ = {0x80, 0x81, 0x82, 0x83};
    bank_force_ = 0xF0;
    page();
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    fdc_catch_up();
    fdc_.reset();
    motor_ = false;
    for (auto& d : drives_) {
      if (d) {
        d->motor_on = false;
      }
    }
    beep_to(static_cast<int>(std::clamp<std::int64_t>(now(), 0, kFrameCycles)));
    set_beep(false);
    if (ay_) {
      ay_->update(synth_, static_cast<int>(std::clamp<std::int64_t>(now(), 0, kFrameCycles)));
      ay_->reset();
    }
    counter_ = 0;
    nmi_flag_ = false;
    video_ctrl_ = 0;
    update_interrupts();
  }

  // ---- MediaBay: the drives ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }
  // The drive a slot is (the slots list only the fitted drives).
  [[nodiscard]] int drive_of(std::size_t slot) const {
    if (slot >= media_slots_.size()) {
      return -1;
    }
    return media_slots_[slot].id == "drive_a" ? 0 : 1;
  }

  void load_drive(std::size_t d) {
    in_drive_[d] = disks_[d].current();
    const auto* e = disks_[d].current_entry();
    fdc_catch_up();
    drives_[d]->disk = e != nullptr ? e->value : nullptr;
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const int d = drive_of(slot);
    if (d < 0) {
      throw std::out_of_range("no such drive on this PCW");
    }
    devices::FluxDisk flux;
    try {
      flux = devices::load_disk_image(image);
    } catch (const devices::DiskFormatError& e) {
      throw std::runtime_error(e.what());
    }
    auto& q = disks_[static_cast<std::size_t>(d)];
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = q.add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
    if (!q.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    const int d = drive_of(slot);
    if (d < 0) {
      return;
    }
    disks_[static_cast<std::size_t>(d)].set_current(index);
    load_drive(static_cast<std::size_t>(d));
  }
  void remove(std::size_t slot, std::size_t index) override {
    const int d = drive_of(slot);
    if (d < 0) {
      return;
    }
    auto& q = disks_[static_cast<std::size_t>(d)];
    if (q.current() == index) {
      select(slot, std::nullopt);
    }
    q.remove(index);
    in_drive_[static_cast<std::size_t>(d)] = q.current();
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    const int d = drive_of(slot);
    return d >= 0 ? disks_[static_cast<std::size_t>(d)].names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    const int d = drive_of(slot);
    return d >= 0 ? disks_[static_cast<std::size_t>(d)].current() : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int d = drive_of(slot);
    const auto* e = d >= 0 ? disks_[static_cast<std::size_t>(d)].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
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
  // A disk the machine wrote to, back as a file: its own format where Vitrine writes it, else an Extended DSK.
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return drive_of(slot) >= 0 ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    const int d = drive_of(slot);
    if (d < 0) {
      return std::nullopt;
    }
    const auto& q = disks_[static_cast<std::size_t>(d)];
    if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
      return std::nullopt;
    }
    return devices::write_disk_image(*q.entries()[index].value, q.entries()[index].name, "dsk");
  }

  // ---- DriveLight, DriveActivity, DiskInfo ----

  [[nodiscard]] bool light_on() const override { return motor_ && fdc_.active(); }
  [[nodiscard]] std::string light_label() const override { return "Disk"; }

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    for (std::size_t d = 0; d < 2; ++d) {
      if (!drives_[d]) {
        continue;
      }
      DriveActivity::Drive a;
      a.kind = drive_kind_[d] == DriveKind::Ds35 ? "3.5inch" : "3inch";
      a.motor = drives_[d]->motor_on;
      a.disk = drives_[d]->disk != nullptr;
      a.steps = drives_[d]->steps_taken;
      a.step_ms = drives_[d]->track_to_track_ms();
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return drives_[1] ? 2 : 1; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = drives_[static_cast<std::size_t>(drive & 1)];
    return d ? DiskInfo::Live{d->current_cylinder(), d->motor_on} : DiskInfo::Live{};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = drives_[d] ? drives_[d]->disk.get() : nullptr;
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

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return pcw::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"pcw"}; }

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
            {"Bank 0", banks_[0], 8},
            {"Bank 1", banks_[1], 8},
            {"Bank 2", banks_[2], 8},
            {"Bank 3", banks_[3], 8},
            {"Bank lock", bank_force_, 8}};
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
    for (std::size_t b = 0; b < 4; ++b) {
      if (name == "Bank " + std::to_string(b)) {
        banks_[b] = static_cast<std::uint8_t>(v8);
        page();
        return true;
      }
    }
    if (name == "Bank lock") {
      bank_force_ = static_cast<std::uint8_t>(v8);
      page();
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override {
    return counters_.frame * static_cast<std::uint64_t>(kFrameCycles) + static_cast<std::uint64_t>(std::max<std::int64_t>(now(), 0));
  }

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

  // ---- MemoryDomains: the RAM, the CPU's view, the keyboard as sent, the controllers' ROMs ----

  struct SystemBusDomain final : MemoryDomain {
    Pcw* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek_bus(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override {
      m->wr_[(a >> 14) & 3][a & 0x3FFF] = v;
    }
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      kb_domain_.rebind(kb_data_);
      kb_rom_domain_.rebind(kb_rom_);
      printer_rom_domain_.rebind(printer_rom_);
      bus_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &kb_domain_, &kb_rom_domain_, &printer_rom_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- the machine ----
  Model model_;
  const ModelInfo& info_;
  std::vector<std::uint8_t> kb_rom_, printer_rom_;
  Cpu cpu_;
  KbCpu kbd_;
  devices::Upd765 fdc_;
  std::unique_ptr<pcw::Printer8041> printer_;
  std::array<std::unique_ptr<devices::FloppyDrive>, 2> drives_;
  std::array<DriveKind, 2> drive_kind_{};
  devices::StereoSynth synth_;
  std::optional<devices::Ay3891x> ay_; // the dk'tronics board's
  std::unique_ptr<devices::CrtMonitor> monitor_;
  bool monitor_on_ = true;
  std::vector<std::uint8_t> ram_;
  int blocks_ = 16;
  Joystick joystick_ = Joystick::None;
  // the gate array
  std::array<std::uint8_t, 4> banks_{0x80, 0x81, 0x82, 0x83};
  std::uint8_t bank_force_ = 0xF0;
  std::array<const std::uint8_t*, 4> rd_{};
  std::array<std::uint8_t*, 4> wr_{};
  std::array<int, 4> rd_block_{};
  std::uint32_t roller_addr_ = 0;
  std::uint8_t scroll_ = 0, video_ctrl_ = 0;
  std::uint8_t counter_ = 0;
  int fdc_code_ = 2; // the FDC's interrupt: 0 NMI, 1 INT, 2 neither
  bool fdc_int_ = false, nmi_flag_ = false, vblank_ = false, motor_ = false;
  bool beep_on_ = false, beep_level_ = false;
  std::int64_t beep_next_ = 0;
  int beep_amp_ = 4800;
  std::int64_t next_line_ = 0, fdc_last_ = 0, fdc_next_ = 0;
  int line_ = 0;
  bool render_ = true;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  FrameCounters counters_;
  // the keyboard: its 8048, the bytes it has sent, its link's receiver; the keys (low when down)
  std::int64_t kb_time_ = 0;
  std::array<std::uint8_t, 16> kb_data_{};
  std::uint8_t kb_prev_ = 0xFF, kb_reset_seq_ = 0, kb_count_ = 0, kb_selected_ = 0, kb_buffer_ = 0;
  std::array<std::uint8_t, 11> matrix_{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  std::array<bool, 5> stick_{};
  // the disks
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  // the picture (not state)
  std::vector<std::uint32_t> picture_, signal_line_;
  std::span<const std::int16_t> audio_;
  // the controls
  ControllerDefinition controller_def_;
  std::array<std::array<int, 8>, 11> key_index_{};
  std::array<std::size_t, 5> stick_index_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;
  std::vector<MediaSlot> media_slots_;

  // the debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain kb_domain_{"Keyboard", {}, false};
  ByteSpanDomain kb_rom_domain_{"Keyboard ROM", {}, false};
  ByteSpanDomain printer_rom_domain_{"Printer ROM", {}, false};
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;
};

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

std::uint8_t KbLink::port_in(int port) { return port == 1 ? m->kbd_.p1() : m->kbd_.p2(); }
void KbLink::port_out(int port, std::uint8_t v) {
  if (port == 2) {
    m->kb_port2(v);
  }
}
std::uint8_t KbLink::bus_in() { return m->kb_line(); }

class PcwFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Amstrad ");
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"pcw",
                                "PCW",
                                "Amstrad PCW",
                                "Amstrad PCW",
                                "Vitrine contributors",
                                "Amstrad's word processors that run CP/M Plus: the PCW8256, PCW8512, PCW9512, PCW9256 "
                                "and PCW9512+.",
                                "Amstrad", 1985};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.4 MHz", "Amstrad gate array", "beeper", "256K", "3-inch disk (NEC uPD765A)"},
        {"PCW8512|PCW9512", "", "", "", "512K", ""},
        {"PCW9256", "", "", "", "256K", "3.5-inch disk (NEC uPD765A)"},
        {"PCW9512Plus", "", "", "", "512K", "3.5-inch disk (NEC uPD765A)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"pcw.keyboard",
         "PCW keyboard controller (8048, 40027, IC801)",
         true,
         {{"210e7e25228c79d2920679f217d68e4f14055825", 1024, "40027.ic801", S::Ideal}}},
        {"pcw.printer",
         "PCW8256/8512/9256 printer controller (8041, 40026, IC701; holds the boot program)",
         false,
         {{"91679cc5e07464ac55ef9a10f7095b2438223332", 1024, "40026.ic701", S::Ideal}}},
        {"pcw.printer9512",
         "PCW9512 printer controller (40103, IC109; holds the boot program)",
         false,
         {{"ebbf0ef19d39912c1c127c748514dd299915f88b", 8192, "40103.ic109", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Pcw>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key Stop", "Escape"},
        {"Key Del Left", "Backspace"},
        {"Key Del Right", "Delete"},
        {"Key Tab", "Tab"},
        {"Key Shift Lock", "CapsLock"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Alt", "Left Alt"},
        {"Key Extra", "Left Ctrl, Right Ctrl"},
        {"Key Return", "Return"},
        {"Key Enter", "Keypad Enter"},
        {"Key Space", "Space"},
        {"Key Minus", "-"},
        {"Key Equals", "="},
        {"Key Left Bracket", "["},
        {"Key Right Bracket", "]"},
        {"Key Semicolon", ";"},
        {"Key Hash", "#"},
        {"Key Half", "`"},
        {"Key Section", "'"},
        {"Key Comma", ","},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Plus Box", "Page Up"},
        {"Key Minus Box", "Page Down"},
        {"Key Can", "Insert"},
        {"Key Exit", "End"},
        {"Key Ptr", "Print Screen"},
        {"Key Cut", "Keypad /"},
        {"Key Copy", "Keypad *"},
        {"Key Paste", "Keypad -"},
        {"Key Pad Period", "Keypad ."},
        // (f1-f8: the host's hotkeys are on the PC's F-keys; left for the on-screen keyboard and remapping)
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
      b[std::string("Key Pad ") + c] = std::string("Keypad ") + c;
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    b["P1 Up"] = "Pad1 Up, Pad1 LStickUp";
    b["P1 Down"] = "Pad1 Down, Pad1 LStickDown";
    b["P1 Left"] = "Pad1 Left, Pad1 LStickLeft";
    b["P1 Right"] = "Pad1 Right, Pad1 LStickRight";
    b["P1 Fire"] = "Pad1 A";
    return b;
  }
};

} // namespace

const emu::CoreFactory& pcw_factory() {
  static const PcwFactory factory;
  return factory;
}

} // namespace vitrine::cores
