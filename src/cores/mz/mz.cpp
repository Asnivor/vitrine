// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Juergen Buchmueller, Dirk Best
// Derived from: MAME @ db241df3f0 src/mame/sharp/mz700.cpp and mz700_m.cpp
// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Miodrag Milanovic
// Derived from: MAME @ db241df3f0 src/mame/sharp/mz80.cpp, mz80_m.cpp and mz80_v.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/mz/mz.h"

#include "common/hash.h"
#include "cores/mz/cassette.h"
#include "cores/mz/gdg.h"
#include "cores/mz/keyboard.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/sn76489/sn76489.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/controllers/wd1772/wd1772.h"
#include "devices/storage/floppy/drives/floppy_drive.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/floppy/media/flux_disk.h"
#include "devices/storage/floppy/media/fm_format.h"
#include "devices/storage/quickdisk/quickdisk.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <bit>
#include <stdexcept>

namespace vitrine::cores {
namespace {
using namespace vitrine::emu;

constexpr int kMasterHz = 17'734'470;
constexpr int kColourHz = kMasterHz / 5;
constexpr int kMonoHz = 2'000'000;
constexpr int kLineDots = 568;
constexpr int kPalLines = 312;
// The Japanese colour machine runs from the NTSC crystal. The MZ-1500 Owner's Manual gives the CPU
// 3.58 MHz (p.61) and the 8253 895 kHz and the 15.7 kHz line rate (p.66). The clock routine in 9Z-502M
// counts &3D54 (15700) lines a second at &033E, where the European 1Z-013A counts &3CFB (15611), so
// a line is 228 CPU cycles or 456 dots.
constexpr int kNtscMasterHz = 14'318'180;
constexpr int kNtscLineDots = 456;
constexpr int kNtscLines = 262;
constexpr int kMonoLines = 262;
constexpr int kColumns = 40;
constexpr int kWidth = kColumns * 8;
constexpr int kHeight = 25 * 8;
constexpr int kVideo = 0xd000;
constexpr int kAttributes = 0xd800;
constexpr int kPeripheral = 0xe000;
constexpr int kTimer = 0xe004;
constexpr int kStrobe = 0xe008;
// The MZ-80A's switches, each thrown by a read of its address (Owner's Manual, Table 3.1).
constexpr int kSwap = 0xe00c;
constexpr int kUnswap = 0xe010;
constexpr int kNormalPicture = 0xe014;
constexpr int kReversedPicture = 0xe015;
constexpr int kScroll = 0xe200;
constexpr int kSwappedRam = 0xc000;
constexpr int kRomSize = 0x1000;
constexpr int kCursorReset = 0x80;
constexpr int kMotorPulse = 0x08;
constexpr int kInterruptEnable = 0x04;
constexpr int kWriteData = 0x02;
constexpr int kMotor = 0x10;
constexpr int kReadData = 0x20;
constexpr int kCursor = 0x40;
constexpr int kBlank = 0x80;
constexpr int kSoundGate = 1;
constexpr int kMonitorMark = 0x04ec; // SP-1002, 1Z-013A and 1Z-009B
constexpr int kDesktopMark = 0x04e3; // SA-1510
constexpr int kBasicMark = 0x0a8c;   // 1Z-013B
constexpr int kFloppyBase = 0xf000;  // the MZ-1E05's 4K ROM and the MZ-80FD's 1K ROM
constexpr int kFdcSlice = 64;        // CPU cycles between FDC clock updates

// 9Z-502M at E833 (both PSGs), E881 (palette), E89B (PCG banks) and FC26 (SIO).
enum ExpansionPort {
  kPpi = 0xd0,
  kPit = 0xd4,
  kBothSound = 0xe9,
  kPriority = 0xf0,
  kPalettePort,
  kLeftSound,
  kRightSound,
  kQuickDisk,
  kPrinter = 0xfc
};
// MZ-1500 Owner's Manual p.88, the MZ-1R18 RAM file.
constexpr int kRamFileData = 0xea;
constexpr int kRamFileAddress = 0xeb;
// MZ-1500 Owner's Manual p.78 (port F0) and p.76 (the second screen's colour table).
constexpr int kTilesShown = 1;
constexpr int kTilesInFront = 2;
constexpr int kTileEnable = 0x08;
constexpr int kGdgStatus = 0xce;
constexpr int kBitmap = 0x8000;
constexpr int kCharacterRam = 0xc000;
constexpr int kGdgClock = 3'546'875;
constexpr int kExtendedRom = 0xe800;
constexpr int kPcgPlaneSize = 0x2000;

enum BankPort { kLowRam = 0xe0, kHighRam, kMonitor, kDisplay, kNormal, kLock, kUnlock };

enum class FloppyInterface { None, Mz1e05, Mz80fd };

// Sharp service manual section 4-2. G, R, B in descending bit order.
constexpr std::uint32_t kPalette[] = {0xff000000, 0xff0000ff, 0xffff0000, 0xffff00ff,
                                      0xff00ff00, 0xff00ffff, 0xffffff00, 0xffffffff};

devices::CrtMonitor::Profile profile(int lines, int line_dots, int scale) {
  devices::CrtMonitor::Profile tube;
  tube.line_pixels = tube.buffer_width = line_dots * scale;
  tube.pixel_hz = lines == kPalLines              ? kMasterHz / 2
                  : line_dots == kNtscLineDots ? kNtscMasterHz / 2
                                               : line_dots * lines * 60;
  tube.pixel_hz *= scale;
  tube.field_lines = lines;
  tube.buffer_lines = 2 * lines;
  tube.trim_left = tube.trim_right = (line_dots - 384) * scale / 2;
  // The beam starts at the end of the three-line sync pulse. Each
  // scanline occupies two rows in the CRT buffer.
  tube.trim_top = lines - 240 - 6;
  tube.trim_bottom = lines - 240 + 6;
  return tube;
}

class Mz;

struct Link {
  Mz* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB();
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

// Sharp's clean computers share the same I/O page. One ExecuteOne per T-state,
// carrying fractional clocks across lines. The CRT sees the entire raster,
// including the time the display grants video memory to the CPU.
class Mz final : public Core,
                 private MemoryDomains,
                 private MediaBay,
                 private OnScreenKeyboard,
                 private DriveLight,
                 private DriveActivity,
                 private DiskInfo,
                 private TapeDeckStatus,
                 private Debuggable,
                 private Disassembler,
                 private Tracer,
                 private ExecHooks {
  friend struct Link;
  friend class devices::Ppi8255<Mz>;

public:
  explicit Mz(const CoreCreateParams& params)
      : model_(params.sync_settings.get_string("model")), mz1500_(model_ == "MZ-1500"), mz800_(model_ == "MZ-800"),
        enhanced_(mz1500_ || mz800_), colour_(enhanced_ || model_.starts_with("MZ-700")),
        clock_hz_(mz800_    ? kGdgClock
                  : mz1500_ ? kNtscMasterHz / 4
                  : colour_ ? kColourHz
                            : kMonoHz),
        lines_(mz1500_   ? kNtscLines
               : colour_ ? kPalLines
                         : kMonoLines),
        line_dots_(mz1500_ ? kNtscLineDots : kLineDots), crystal_divider_(mz1500_ ? 4 : 5),
        monitor_(profile(lines_, line_dots_, mz800_ ? 2 : 1)),
        keyboard_(controller_, model_), deck_(tape_link_, clock_hz_ / 3'500'000.0) {
    const std::string id = model_ == "MZ-700"    ? "700"
                           : model_ == "MZ-700J" ? "700j"
                           : model_ == "MZ-80A"  ? "80a"
                                                 : "80k";
    const auto load = [&](const std::string& part, auto& destination, std::size_t size) {
      const auto data = params.firmware ? params.firmware("mz." + part) : std::nullopt;
      if (!data || data->size() != size) {
        throw std::runtime_error(model_ +
                                 (part.ends_with("cg") ? " needs its character ROM" : " needs its monitor ROM"));
      }
      std::copy(data->begin(), data->end(), destination.begin());
    };
    if (mz800_) {
      compatibility_ = params.sync_settings.get_bool("mz700_mode");
      std::array<std::uint8_t, 0x4000> monitor{};
      load(params.sync_settings.get_string("monitor800"), monitor, monitor.size());
      std::copy_n(monitor.begin(), kRomSize, rom_.begin());
      std::copy_n(monitor.begin() + kRomSize, kRomSize, character_rom_.begin());
      std::copy(monitor.begin() + 2 * kRomSize, monitor.end(), upper_rom_.begin());
    } else if (mz1500_) {
      std::array<std::uint8_t, 0x2800> monitor{};
      load("1500", monitor, monitor.size());
      std::copy_n(monitor.begin(), kRomSize, rom_.begin());
      std::copy(monitor.begin() + kRomSize, monitor.end(), upper_rom_.begin() + (kExtendedRom - kPeripheral));
      load("700jcg", font_, kRomSize); // identical Japanese dump
    } else {
      load(id, rom_, kRomSize);
      load(id + "cg", font_, colour_ ? kRomSize : kRomSize / 2);
    }
    if (enhanced_) {
      slots_.push_back({"quick_disk", "Quick Disk", {"qd", "qdf", "mzq"}});
      // The shared PIO exposes externally driven pins on channel B. Use that channel
      // for Sharp's status port A and the other for the printer data latch.
      pio_.in_pb = [this] { return printer_status(); };
      pio_.int_callback = [this](bool level) { pio_irq_ = level; };
      right_synth_.set_rates(clock_hz_, kAudioSampleRate);
    }
    const std::string floppy = params.sync_settings.get_string("floppy");
    if (floppy == "MZ-1E05") {
      interface_ = FloppyInterface::Mz1e05;
    } else if (floppy == "MZ-80FD") {
      interface_ = FloppyInterface::Mz80fd;
    }
    if (interface_ == FloppyInterface::Mz1e05) {
      if (!colour_ || enhanced_) {
        throw std::runtime_error("The MZ-1E05 is an MZ-700 interface");
      }
      const auto data = params.firmware ? params.firmware("mz.1e05") : std::nullopt;
      if (!data || data->size() != kRomSize) {
        throw std::runtime_error(model_ + " with the MZ-1E05 needs its floppy interface ROM");
      }
      std::copy(data->begin(), data->end(), floppy_rom_.begin());
      for (auto& drive : floppy_drives_) {
        drive.set_profile(devices::FloppyDriveProfile::kFloppy525);
      }
      fdc_.drives = {&floppy_drives_[0], &floppy_drives_[1]};
      fdc_.set_1791(true);
      fdc_.set_inverted_bus(true);
      fdc_.configure_timing(clock_hz_);
      disk_slot_[0] = slots_.size();
      slots_.push_back({"drive_0", "Drive 0", devices::with_flux_extensions({"dsk"})});
      disk_slot_[1] = slots_.size();
      slots_.push_back({"drive_1", "Drive 1", devices::with_flux_extensions({"dsk"})});
    } else if (interface_ == FloppyInterface::Mz80fd) {
      if (colour_) {
        throw std::runtime_error("The MZ-80FD is an MZ-80K interface");
      }
      const auto data = params.firmware ? params.firmware("mz.80kfd") : std::nullopt;
      if (!data || data->size() != 1024) {
        throw std::runtime_error(model_ + " with the MZ-80FD needs its floppy interface ROM");
      }
      std::copy(data->begin(), data->end(), floppy_rom_.begin());
      for (auto& drive : floppy_drives_) {
        drive.set_profile(devices::FloppyDriveProfile{35, 2, 300, 500, 6, 15});
        drive.configure_timing(clock_hz_);
      }
      disk_slot_[0] = slots_.size();
      slots_.push_back({"drive_0", "Drive 0", devices::with_flux_extensions({"dsk"})});
      disk_slot_[1] = slots_.size();
      slots_.push_back({"drive_1", "Drive 1", devices::with_flux_extensions({"dsk"})});
    }
    accelerate_ = params.sync_settings.get_bool("accelerate");
    if (mz1500_ && params.sync_settings.get_bool("ram_file")) {
      ram_file_.resize(65536);
    }
    bus_.machine_ = this;
    tape_link_.machine_ = this;
    synth_.set_rates(clock_hz_, kAudioSampleRate);
    for (const char* label :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_.add_button(label, "Tape"));
    }
    reset_button_ = controller_.add_button("Reset", "Power");
    power_button_ = controller_.add_button("Power", "Power");
    reset(true);
  }

  const ControllerDefinition& controller() const override { return controller_; }
  std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  KeyboardStyle keyboard_style() const override { return {mz1500_ ? "mz1500" : colour_ ? "mz700" : "mz80k"}; }
  Rational refresh_rate() const override {
    if (mz800_) {
      return {50, 1};
    }
    if (mz1500_) {
      return {kNtscMasterHz, 2 * kNtscLineDots * kNtscLines};
    }
    return colour_ ? Rational{kMasterHz, 2 * kLineDots * kPalLines} : Rational{60, 1};
  }
  FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  AudioView audio() const override { return {audio_}; }
  VideoView video() const override {
    return {monitor_.picture().data(),
            monitor_.width(),
            monitor_.height(),
            monitor_.width(),
            monitor_.width(),
            monitor_.virtual_height(),
            2};
  }
  void put_settings(const SettingsValues&) override {}

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const bool power = input.pressed(power_button_);
    const bool restart = input.pressed(reset_button_);
    if ((power && !power_held_) || (restart && !reset_held_)) {
      reset(power);
    }
    power_held_ = power;
    reset_held_ = restart;
    keyboard_.sample(input);
    for (std::size_t index = 0; index < tape_buttons_.size(); ++index) {
      const bool down = input.pressed(tape_buttons_[index]);
      if (down && !tape_held_[index]) {
        tape_button(static_cast<int>(index));
      }
      tape_held_[index] = down;
    }
    polled_ = false;
    const auto start = now();
    const int top = (lines_ - kHeight) / 2;
    for (int line = 0; line < lines_; ++line) {
      const int y = line - top;
      vblank_ = y < 0 || y >= kHeight;
      if (mz800_) {
        // 1Z-016A at 44DC unmasks PA4 to time the startup tune through IM 2.
        pio_.port_b_write(printer_status());
      }
      draw_line(line, y, flags.render_video);
      // 568 dots at master/2 against the CPU's master/5, or 456 against master/4 on the MZ-1500.
      fraction_ += mz800_ ? kGdgClock : colour_ ? line_dots_ * 2 : kMonoHz;
      const int denominator = mz800_ ? lines_ * 50 : colour_ ? crystal_divider_ : lines_ * 60;
      const int cycles = fraction_ / denominator;
      fraction_ %= denominator;
      const int left = (cycles - cycles * kWidth / line_dots_) / 2;
      for (int cycle = 0; cycle < cycles; ++cycle) {
        hblank_ = cycle < left || cycle >= cycles - left;
        if (mz800_ && (cycle == left || cycle == cycles - left)) {
          // Uridium initialises the PIO with CF 3F D7 DF at 37CB, enabling
          // interrupts on the PA5 blanking signal before HALT at 8FA8.
          pio_.port_b_write(printer_status());
        }
        if (reset_held_ || video_wait()) {
          ++cpu_.TotalExecutedCycles;
        } else {
          cpu_.ExecuteOne();
        }
        tick(static_cast<std::uint32_t>(now() - start - 1));
      }
    }
    if (deck_.playing()) {
      deck_.ear_bit(now());
    }
    if (enhanced_) {
      quick_disk_.advance(now());
    }
    monitor_.end_frame();
    const auto cycles = static_cast<std::uint32_t>(now() - start);
    audio_ = synth_.end_frame(cycles);
    if (mz1500_) {
      // Each PSG drives one output socket. The PIT joins the first (Owner's Manual p.79).
      const auto right = right_synth_.end_frame(cycles);
      for (std::size_t i = 0; i < audio_.size(); i += 2) {
        stereo_[i] = audio_[i];
        stereo_[i + 1] = right[i + 1];
      }
      audio_ = std::span(stereo_).first(audio_.size());
    }
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, cycles};
  }

private:
  std::int64_t now() const { return cpu_.TotalExecutedCycles; }

  void reset(bool power) {
    if (power) {
      ram_.fill(0);
      video_.fill(0);
      pcg_.fill(0);
      std::fill(ram_file_.begin(), ram_file_.end(), std::uint8_t{0});
      ram_file_address_ = 0;
    }
    if (enhanced_) {
      quick_disk_.reset();
      pio_.reset();
      pio_irq_ = false;
      vector_ = 0xff;
      last_fetch_ = 0;
      left_.reset(false);
      right_.reset(false);
      priority_ = 0;
      palette_ = {0, 1, 2, 3, 4, 5, 6, 7};
    }
    if (mz800_) {
      gdg_.reset(power);
      if (power) {
        font_.fill(0);
      }
    }
    cpu_.ResetLine();
    ppi_.reset();
    timer_.reset();
    timer_.gate(1, true);
    timer_.gate(2, true);
    bank(kNormal);
    keyboard_row_ = 0;
    port_c_ = 0;
    swapped_ = reversed_ = false;
    scroll_ = 0;
    cursor_phase_ = 0;
    cursor_enabled_ = false;
    audio_divider_ = false;
    sound_gate_ = false;
    if (has_floppy()) {
      fdc_pending_ = 0;
      selected_drive_ = 0;
      fdc_motor_ = false;
      hs_latch_ = 0xff; // head 0 (the ROM's inverted head select)
      for (auto& drive : floppy_drives_) {
        drive.motor_on = false;
        if (power) {
          drive.seek_to(0);
        }
      }
      if (interface_ == FloppyInterface::Mz1e05) {
        fdc_.reset();
        fdc_.select(0, hs_latch_ & 1, true);
      } else if (interface_ == FloppyInterface::Mz80fd) {
        fd_stream_.clear();
        fd_pos_ = 0;
        fd_state_ = FdState::Idle;
        fd_drive_ = 0;
        fd_track_ = 0;
        fd_side_ = 0;
        fd_sector_ = 1;
        fd_fa_ = 0;
      }
    }
  }

  bool video_wait() const {
    // Service manual p.6, HBLK versus BLNK. Assert WAIT on a video bus
    // request during display. MEMRQ holds the high-byte register at T1.
    if ((mz800_ && !gdg_.text()) || !colour_ || !display_ || locked_ || hblank_ || vblank_) {
      return false;
    }
    const auto request = cpu_.MEMRQ[static_cast<std::size_t>(cpu_.bus_pntr)];
    return request != 0 && request < cpu_.Regs.size() && (cpu_.Regs[request] & 0xf0) == (kVideo >> 8);
  }

  void tick(std::uint32_t time) {
    // Service manual pp.5 and 14, PAL LOAD = 1.108404 MHz and CLK1 = H.
    // On the 80K the 8 MHz crystal supplies /4 and /256 (MAME mz80).
    if (enhanced_ && (now() & 15) == 0) {
      left_.tick(false, 0, synth_, time);
      if (mz1500_) {
        right_.tick(false, 0, right_synth_, time);
      }
    }
    sound_phase_ += colour_ ? crystal_divider_ : 16;
    if (sound_phase_ >= 16) {
      sound_phase_ -= 16;
      // MZ-80K service manual p.8. A divide-by-two flip-flop follows
      // OUT0. On the 700 OUT0 feeds the amplifier directly (p.31).
      if (timer_.clock(0) != 0) {
        audio_divider_ = !audio_divider_;
      }
      const bool high = sound_gate_ && (colour_ ? timer_.output(0) : audio_divider_);
      if (high != speaker_) {
        const int delta = high ? 6000 : -6000;
        synth_.add_delta(time, delta, delta);
        speaker_ = high;
      }
    }
    if (mz1500_ && printer_status() != timer_pins_) {
      timer_pins_ = printer_status();
      pio_.port_b_write(timer_pins_);
    }
    clock_phase_ += colour_ ? crystal_divider_ : 1;
    const int divider = colour_ ? line_dots_ * 2 : 64;
    if (clock_phase_ >= divider) {
      clock_phase_ -= divider;
      if (timer_.clock(1) != 0) {
        timer_.clock(2);
      }
    }
    cpu_.FlagI = pio_irq_ || ((!(colour_ || desktop_) || (port_c_ & kInterruptEnable) != 0) && timer_.output(2));
    if (cursor_enabled_) {
      cursor_phase_ += 3; // 556, 1.5 cycles per second
      cursor_phase_ %= clock_hz_ * 2;
    }
    tempo_phase_ = (tempo_phase_ + 64) % (clock_hz_ * 2);
    if (interface_ == FloppyInterface::Mz1e05) {
      ++fdc_pending_;
      if (fdc_pending_ >= kFdcSlice) {
        flush_fdc();
      }
    }
  }

  void flush_fdc() {
    if (fdc_pending_ <= 0) {
      return;
    }
    const int cycles = fdc_pending_;
    fdc_pending_ = 0;
    fdc_.clock(cycles);
  }

  void draw_line(int line, int y, bool render) {
    const int origin = scroll_ * 8;
    const int left = (line_dots_ - kWidth) / 2;
    const int scale = mz800_ ? 2 : 1;
    const bool graphics = mz800_ && !gdg_.text();
    std::array<std::uint32_t, 2 * kLineDots> dots;
    for (int dot = 0; dot < line_dots_ * scale; ++dot) {
      const int x = dot / scale - left;
      std::uint32_t pixel = kPalette[0];
      const bool active = render && !vblank_ && x >= 0 && x < kWidth;
      if (graphics) {
        pixel = active ? gdg_.pixel(dot - left * scale, y) : gdg_.border();
      } else if (active) {
        const int cell = (origin + y / 8 * kColumns + x / 8) & 0x7ff;
        const auto attribute = colour_ ? video_[kAttributes - kVideo + cell] : 0;
        const int character = video_[cell] | ((attribute & 0x80) << 1); // ATB selects CG bank
        const auto bits = font_[character * 8 + y % 8];
        const auto ink = colour_ ? kPalette[(attribute >> 4) & 7] : 0xff66ff88;
        // CG ROM &0029, the upright of E, is &02 on both 700s but
        // &40 on the K and A. The shift registers run opposite ways.
        const int mask = colour_ ? 1 << (x % 8) : 0x80 >> (x % 8);
        const bool foreground = ((bits & mask) != 0) != reversed_;
        pixel = foreground ? ink : kPalette[attribute & 7];
        if (mz1500_) {
          // The second screen's tile codes and colour table fill the other half of each text page
          // (Owner's Manual pp.74-76). Bits 7 and 6 of the table pick one of four blocks of 256
          // tiles and bit 3 shows the cell. Colour 0 lets the first screen through.
          const int text = foreground ? (attribute >> 4) & 7 : attribute & 7;
          const int tile_attribute = video_[cell + 0xc00];
          int colour = 0;
          if ((priority_ & kTilesShown) != 0 && (tile_attribute & kTileEnable) != 0) {
            const int tile = video_[cell + 0x400] | ((tile_attribute & 0xc0) << 2);
            const int offset = tile * 8 + y % 8;
            for (int plane = 0; plane < 3; ++plane) {
              if ((pcg_[plane * kPcgPlaneSize + offset] & (0x80 >> (x & 7))) != 0) {
                colour |= 1 << plane;
              }
            }
          }
          // The first screen's background is always behind both (p.78).
          const bool tile_wins = colour != 0 && (!foreground || (priority_ & kTilesInFront) != 0);
          pixel = kPalette[palette_[tile_wins ? colour : text]];
        }
      }
      dots[dot] = pixel;
    }
    monitor_.video_line(dots.data(), line_dots_ * scale, (line_dots_ - 46) * scale, (line_dots_ - 6) * scale, line < 3,
                        render);
  }

  // MZ-700 memory switching, service manual p.7. Writes always
  // reach the RAM behind the monitor. E6 restores the previous upper bank.
  void bank(int port, int value = 0) {
    // E0 and E2 only switch the bottom 4K (Owner's Manual p.63).
    if (mz1500_ && port != kLowRam && port != kMonitor) {
      // 9Z-502M clears the planes at D000-EFFF. Flappy returns to RAM with OUT E1.
      pcg_bank_ = port == kLock ? value & 3 : 0;
      if (pcg_bank_ != 0) {
        return;
      }
      locked_ = false;
    }
    if (mz800_) {
      if (port == kNormal) {
        character_mapped_ = graphics_mapped_ = !gdg_.text();
      } else if (port == kLowRam) {
        character_mapped_ = false;
      }
    }
    switch (port) {
    case kLowRam:
      rom_enabled_ = false;
      break;
    case kMonitor:
      rom_enabled_ = true;
      break;
    case kNormal:
      rom_enabled_ = true;
      display_ = true;
      locked_ = false;
      break;
    case kHighRam:
    case kDisplay:
      if (!locked_) {
        display_ = port == kDisplay;
      }
      break;
    case kLock:
      locked_ = true;
      break;
    case kUnlock:
      locked_ = false;
      break;
    }
  }

  bool graphics_window(int address) const {
    return graphics_mapped_ && !gdg_.text() && address >= kBitmap && address < kBitmap + gdg_.size();
  }

  std::uint8_t peek_bus(std::uint16_t address) const {
    if (mz800_) {
      if (character_mapped_ && address >= kRomSize && address < 2 * kRomSize) {
        return character_rom_[address - kRomSize];
      }
      if (graphics_window(address)) {
        return gdg_.read(address - kBitmap);
      }
      if (graphics_mapped_ && gdg_.text() && address >= kCharacterRam && address < kVideo) {
        return font_[address - kCharacterRam];
      }
      if (!gdg_.text() && address >= kVideo && address < kPeripheral) {
        return ram_[address];
      }
    }
    if (pcg_bank_ != 0 && address >= kVideo && address < kFloppyBase) {
      return pcg_[(pcg_bank_ - 1) * kPcgPlaneSize + address - kVideo];
    }
    if (enhanced_ && display_ && !locked_ && address >= (mz800_ ? kPeripheral + 16 : kExtendedRom)) {
      return upper_rom_[address - kPeripheral];
    }
    if (swapped_ && address >= kSwappedRam && address < kVideo) {
      return rom_[address - kSwappedRam];
    }
    if (address < kRomSize && rom_enabled_) {
      return swapped_ ? ram_[kSwappedRam + address] : rom_[address];
    }
    if (address >= kVideo) {
      if (locked_) {
        // OUT E5 with 0 opens the MZ-1500's character generator (Owner's Manual p.62).
        return mz1500_ && address < kPeripheral ? font_[address - kVideo] : 0xff;
      }
      if (display_) {
        if (has_floppy() && address >= kFloppyBase) {
          const int offset = address - kFloppyBase;
          const int size = interface_ == FloppyInterface::Mz80fd ? 1024 : kRomSize;
          if (offset < size) {
            return floppy_rom_[static_cast<std::size_t>(offset)];
          }
          return 0xff;
        }
        return address < picture_end_ ? video_[(address - kVideo) & picture_mask_] : 0xff;
      }
    }
    return ram_[address];
  }

  int decode(int address) const {
    if (colour_) {
      return kPeripheral | (address & 15);
    }
    // The K's decoder leaves out A5 to A11 (service manual, circuit diagram 4 of the CPU board).
    return !desktop_ && address < kFloppyBase ? address & 0xf01f : address;
  }

  // The MZ-80A: SA-1510 scrolls by a read of E2nn, which makes the cell at nn * 8 the picture's first.
  void throw_switch(int address) {
    if (address == kSwap || address == kUnswap) {
      swapped_ = address == kSwap;
    } else if (address == kNormalPicture || address == kReversedPicture) {
      reversed_ = address == kReversedPicture;
    } else if (address >= kScroll && address < kScroll + 0x100) {
      scroll_ = address - kScroll;
    }
  }

  std::uint8_t read(std::uint16_t address) {
    if ((enhanced_ && address >= (mz800_ ? kPeripheral + 16 : kExtendedRom)) || pcg_bank_ != 0) {
      return peek_bus(address);
    }
    if (address < kPeripheral || !display_ || locked_ || (has_floppy() && address >= kFloppyBase)) {
      return peek_bus(address);
    }
    if (desktop_) {
      throw_switch(address);
    }
    const int device = decode(address);
    if (device < kTimer) {
      return static_cast<std::uint8_t>(ppi_.read(device & 3));
    }
    if (device < kStrobe) {
      return timer_.read(device & 3);
    }
    if (device < kStrobe + 4) {
      polled_ = polled_ || colour_;
      const int pins = (colour_ ? keyboard_.joystick() : 0x7e) | ((colour_ || desktop_) && hblank_ ? kBlank : 0);
      return static_cast<std::uint8_t>(pins | (tempo_phase_ >= clock_hz_ ? 1 : 0));
    }
    return 0xff;
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (mz800_) {
      if (graphics_window(address)) {
        gdg_.write(address - kBitmap, value);
        return;
      }
      if (graphics_mapped_ && gdg_.text() && address >= kCharacterRam && address < kVideo) {
        font_[address - kCharacterRam] = value;
        return;
      }
      if (!gdg_.text() && address >= kVideo && address < kPeripheral) {
        ram_[address] = value;
        return;
      }
    }
    if (pcg_bank_ != 0 && address >= kVideo && address < kFloppyBase) {
      pcg_[(pcg_bank_ - 1) * kPcgPlaneSize + address - kVideo] = value;
      return;
    }
    if (enhanced_ && display_ && address >= (mz800_ ? kPeripheral + 16 : kExtendedRom)) {
      return;
    }
    if (has_floppy() && display_ && !locked_ && address >= kFloppyBase) {
      return; // the interface ROM's window: writes do nothing
    }
    if (swapped_ && address >= kSwappedRam && address < kVideo) {
      return; // the monitor
    }
    if (swapped_ && address < kRomSize) {
      ram_[kSwappedRam + address] = value;
    } else if (address < kVideo || (!display_ && !locked_)) {
      if (colour_ || address >= kRomSize) {
        ram_[address] = value;
      }
    } else if (!locked_ && address < picture_end_) {
      video_[(address - kVideo) & picture_mask_] = value;
    } else if (!locked_ && address >= kPeripheral) {
      const int device = decode(address);
      if (device < kTimer) {
        ppi_.write(device & 3, value);
        if (device == kPeripheral + 3 && (value & 0x80) != 0) {
          port_c_ = 0; // 8255 mode set clears the output latches.
          ppi_port_a_output(0);
        }
      } else if (device < kStrobe) {
        timer_.write(device & 3, value);
      } else if (device < kStrobe + 4) {
        sound_gate_ = (value & kSoundGate) != 0;
        timer_.gate(0, sound_gate_);
      }
    }
  }

  // MZ-700 service manual pp.12-14, MZ-80K service manual p.7.
  void ppi_port_a_output(int value) {
    keyboard_row_ = value & 15;
    cursor_enabled_ = !colour_ || (value & kCursorReset) != 0;
    if (!cursor_enabled_) {
      cursor_phase_ = 0;
    }
  }
  int ppi_port_a_input() const { return 0xff; }
  int ppi_port_b_input() {
    polled_ = true;
    return keyboard_.row(keyboard_row_);
  }
  int ppi_port_c_pins() {
    int pins = vblank_ ? kBlank : 0;
    if (cursor_phase_ >= clock_hz_) {
      pins |= kCursor;
    }
    if (deck_.playing() || deck_.recording()) {
      pins |= kMotor;
      if (deck_.playing() && deck_.ear_bit(now())) {
        pins |= kReadData;
      }
    }
    return pins;
  }
  void ppi_port_c_output(int value, bool lower, bool) {
    if (!lower) {
      return;
    }
    // PC3 clocks the motor flip-flop, PC4 reads it back (mz700_m.cpp).
    if ((value & kMotorPulse) != 0 && (port_c_ & kMotorPulse) == 0 && play_pressed_) {
      if (deck_.playing()) {
        deck_.stop(false);
      } else {
        deck_.play();
      }
    }
    if (deck_.recording()) {
      deck_.record_level(((value & kWriteData) != 0) == colour_, now());
    }
    port_c_ = value;
  }

  // After the motor check and before the CALL to find the tape mark, BC
  // is the requested length and HL the destination. Rejoin at XOR A before
  // POP HL/BC/DE so the monitor handles the motor, interrupts and return.
  void accelerate_load(std::uint16_t address) {
    // 1Z-013B copies its own loader to low RAM. &0a8c calls the mark
    // and data readers conditionally, then &0a92 branches to motor stop.
    constexpr std::array<std::uint8_t, 6> kReadCalls{0xd4, 0x2a, 0x0c, 0xd4, 0x66, 0x0c};
    const bool basic = !rom_enabled_ && address == kBasicMark && (cpu_.Regs[Cpu::F] & 1) == 0 &&
                       std::equal(kReadCalls.begin(), kReadCalls.end(), ram_.begin() + kBasicMark);
    const int checksum_address = basic ? 0x0ebf : 0x1197;
    const int mark = desktop_ ? kDesktopMark : kMonitorMark;
    const int success = desktop_ ? 0x0551 : colour_ ? 0x0553 : 0x0562;
    const bool monitor = rom_enabled_ && !swapped_ && address == mark && rom_[mark] == 0xcd && rom_[success] == 0xaf;
    if (!accelerate_ || (!monitor && !basic) || !deck_.playing()) {
      return;
    }
    const auto index = static_cast<std::size_t>(deck_.current_block());
    const auto& blocks = deck_.blocks();
    if (index >= blocks.size() || blocks[index].type != devices::TapeBlockType::PureData) {
      return; // Sampled recordings always go through the ROM.
    }
    const auto& data = blocks[index].data;
    if (data.size() != cpu_.reg16(Cpu::C, Cpu::B)) {
      return;
    }
    auto destination = cpu_.reg16(Cpu::L, Cpu::H);
    int checksum = 0;
    for (auto byte : data) {
      write(destination++, byte);
      checksum += std::popcount(byte);
    }
    ram_[checksum_address] = static_cast<std::uint8_t>(checksum);
    ram_[checksum_address + 1] = static_cast<std::uint8_t>(checksum >> 8);
    deck_.set_current_block(static_cast<int>(index + 1));
    if (basic) {
      cpu_.set_reg16(Cpu::F, Cpu::A, 0x0044); // XOR A at &0CA8
      cpu_.RegPC = static_cast<std::uint16_t>(kBasicMark + kReadCalls.size());
    } else {
      cpu_.RegPC = static_cast<std::uint16_t>(success);
    }
  }

  void sync_state(StateArchive& archive) override {
    archive.section("mz", desktop_ ? 2 : 1, [&] {
      const bool switches = desktop_ && (!archive.is_reading() || archive.section_version() >= 2);
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video", std::span(video_));
      archive.sync_array("tape_held", std::span(tape_held_));
      archive.sync("frame", counters_.frame);
      archive.sync("lag_count", counters_.lag_count);
      archive.sync("is_lag", counters_.is_lag);
      archive.sync("fraction", fraction_);
      archive.sync("sound_phase", sound_phase_);
      archive.sync("clock_phase", clock_phase_);
      archive.sync("cursor_phase", cursor_phase_);
      archive.sync("cursor_enabled", cursor_enabled_);
      archive.sync("tempo_phase", tempo_phase_);
      archive.sync("sound_gate", sound_gate_);
      archive.sync("speaker", speaker_);
      archive.sync("audio_divider", audio_divider_);
      archive.sync("keyboard_row", keyboard_row_);
      archive.sync("port_c", port_c_);
      if (switches) {
        archive.sync("swapped", swapped_);
        archive.sync("reversed", reversed_);
        archive.sync("scroll", scroll_);
      } else if (desktop_) { // from before these switches: the monitor's own note of where its picture starts
        swapped_ = reversed_ = false;
        scroll_ = ((ram_[0x117d] | (ram_[0x117e] << 8)) & 0x7ff) / 8;
      }
      archive.sync("rom_enabled", rom_enabled_);
      archive.sync("display", display_);
      archive.sync("locked", locked_);
      archive.sync("reset_held", reset_held_);
      archive.sync("power_held", power_held_);
      archive.sync("play_pressed", play_pressed_);
      if (enhanced_) {
        if (mz800_) {
          gdg_.sync_state(archive);
          archive.sync_array("cgram", std::span(font_));
          archive.sync("graphics_mapped", graphics_mapped_);
          archive.sync("character_mapped", character_mapped_);
        }
        archive.sync_array("pcg", std::span(pcg_));
        archive.sync_array("palette", std::span(palette_));
        archive.sync("pcg_bank", pcg_bank_);
        archive.sync("priority", priority_);
        pio_.sync_state(archive);
        archive.sync("pio_irq", pio_irq_);
        archive.sync("vector", vector_);
        archive.sync("last_fetch", last_fetch_);
        left_.sync_state(archive);
        if (mz1500_) {
          archive.section("right", 2, [&] {
            right_.sync_state(archive);
            right_synth_.sync_state(archive);
            archive.sync("timer_pins", timer_pins_);
          });
          if (!ram_file_.empty()) {
            archive.section("ram_file", 1, [&] {
              archive.sync_array("data", std::span(ram_file_));
              archive.sync("address", ram_file_address_);
            });
          }
        }
        const auto previous_disk = quick_media_.current();
        quick_media_.sync_state(archive, "mz/quick");
        if (archive.is_reading()) {
          const auto selected = quick_media_.current();
          quick_media_.set_current(previous_disk);
          select(kQuickSlot, selected);
        }
        quick_disk_.sync_state(archive);
        for (auto& entry : quick_media_.entries()) {
          entry.value.sync_state(archive);
        }
      }
      cpu_.sync_state(archive);
      timer_.sync_state(archive);
      ppi_.sync_state(archive);
      synth_.sync_state(archive);
      monitor_.sync_state(archive);
      const auto previous = tapes_.current();
      tapes_.sync_state(archive, "mz/tape");
      if (archive.is_reading() && previous != tapes_.current()) {
        load_tape();
      }
      deck_.sync_state(archive);
      if (has_floppy()) {
        archive.sync("fdc_pending", fdc_pending_);
        archive.sync("selected_drive", selected_drive_);
        archive.sync("fdc_motor", fdc_motor_);
        archive.sync("hs_latch", hs_latch_);
        for (auto& drive : floppy_drives_) {
          drive.sync_state(archive);
        }
        if (interface_ == FloppyInterface::Mz1e05) {
          fdc_.sync_state(archive);
        } else if (interface_ == FloppyInterface::Mz80fd) {
          archive.sync("fd_state", fd_state_);
          archive.sync("fd_drive", fd_drive_);
          archive.sync("fd_track", fd_track_);
          archive.sync("fd_side", fd_side_);
          archive.sync("fd_sector", fd_sector_);
          archive.sync("fd_fa", fd_fa_);
          archive.sync("fd_pos", fd_pos_);
          archive.sync_vector("fd_stream", fd_stream_);
        }
        for (std::size_t d = 0; d < disks_.size(); ++d) {
          disks_[d].sync_state(archive, "mz/disk" + std::to_string(d));
          if (archive.is_reading() && disks_[d].current() != in_drive_[d]) {
            load_drive(static_cast<int>(d));
          }
        }
        for (auto& queue : disks_) {
          for (auto& entry : queue.entries()) {
            entry.value->sync_writes(archive);
          }
        }
      }
    });
  }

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
      return has_floppy() ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return has_floppy() ? static_cast<DiskInfo*>(this) : nullptr;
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

  struct TapeLink final : devices::TapeHost {
    Mz* machine_ = nullptr;
    std::int64_t total_cycles() const override { return machine_->now(); }
  };

  void tape_button(int button) {
    play_pressed_ = button == 0;
    switch (button) {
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
    deck_.eject();
    if (const auto* entry = tapes_.current_entry()) {
      deck_.load(entry->value);
    }
  }

  static constexpr std::size_t kQuickSlot = 1;
  static constexpr std::size_t kTapeSlot = 0;
  [[nodiscard]] bool has_floppy() const { return interface_ != FloppyInterface::None; }
  [[nodiscard]] int disk_of(std::size_t slot) const {
    for (int d = 0; d < 2; ++d) {
      if (has_floppy() && slot == disk_slot_[static_cast<std::size_t>(d)]) {
        return d;
      }
    }
    return -1;
  }
  void load_drive(int drive) {
    const auto d = static_cast<std::size_t>(drive);
    in_drive_[d] = disks_[d].current();
    const auto* entry = disks_[d].current_entry();
    floppy_drives_[d].disk = entry != nullptr ? entry->value : nullptr;
  }
  std::span<const MediaSlot> slots() const override { return slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (enhanced_ && slot == kQuickSlot) {
      auto parsed = devices::read_quick_disk(image, name.substr(name.find_last_of('.') + 1));
      if (!parsed) {
        throw std::runtime_error("Unrecognised Quick Disk image");
      }
      devices::QuickDiskDrive disk;
      disk.insert(std::move(*parsed));
      const auto index = quick_media_.add(std::move(name), hash, std::move(disk));
      if (!quick_media_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      std::shared_ptr<devices::FluxDisk> disk;
      try {
        if (interface_ == FloppyInterface::Mz80fd && image.size() == 35u * 2u * 16u * 128u) {
          // A raw FM image: 35 cylinders, two sides, sixteen 128-byte sectors a track.
          auto mz_disk = std::make_shared<devices::FluxDisk>();
          std::size_t pos = 0;
          for (int cylinder = 0; cylinder < 35; ++cylinder) {
            for (int side = 0; side < 2; ++side) {
              std::vector<devices::TrackSector> sectors;
              for (int r = 1; r <= 16; ++r) {
                devices::TrackSector ts;
                ts.c = static_cast<std::uint8_t>(cylinder);
                ts.h = static_cast<std::uint8_t>(side);
                ts.r = static_cast<std::uint8_t>(r);
                ts.n = 0;
                ts.data.assign(image.begin() + static_cast<std::ptrdiff_t>(pos),
                               image.begin() + static_cast<std::ptrdiff_t>(pos + 128));
                pos += 128;
                sectors.push_back(std::move(ts));
              }
              mz_disk->set_track(cylinder, side, devices::fm_format::build_standard_track(sectors));
            }
          }
          disk = std::move(mz_disk);
        } else {
          disk = std::make_shared<devices::FluxDisk>(devices::load_disk_image(image));
        }
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      const auto index = queue.add(std::move(name), hash, std::move(disk));
      if (!queue.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot != kTapeSlot) {
      throw std::out_of_range("No such media slot");
    }
    const auto index = tapes_.add(std::move(name), hash, mz::read_cassette(image));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (enhanced_ && slot == kQuickSlot) {
      // Park the spiral with its queue entry so writes survive a disk swap.
      quick_disk_.reset();
      if (auto* old = quick_media_.current_entry()) {
        std::swap(old->value, quick_disk_.drive());
      }
      quick_media_.set_current(index);
      if (auto* next = quick_media_.current_entry()) {
        std::swap(next->value, quick_disk_.drive());
      }
      return;
    }
    if (slot == kTapeSlot) {
      play_pressed_ = false;
      tapes_.set_current(index);
      load_tape();
      return;
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      disks_[static_cast<std::size_t>(drive)].set_current(index);
      load_drive(drive);
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (enhanced_ && slot == kQuickSlot) {
      if (quick_media_.current() == index) {
        select(slot, std::nullopt);
      }
      quick_media_.remove(index);
      return;
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      auto& queue = disks_[static_cast<std::size_t>(drive)];
      if (queue.current() == index) {
        select(slot, std::nullopt);
      }
      queue.remove(index);
      in_drive_[static_cast<std::size_t>(drive)] = queue.current();
      return;
    }
    if (slot == kTapeSlot) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
    }
  }
  std::vector<std::string> queue(std::size_t slot) const override {
    if (enhanced_ && slot == kQuickSlot) {
      return quick_media_.names();
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].names();
    }
    return tapes_.names();
  }
  std::optional<std::size_t> current(std::size_t slot) const override {
    if (enhanced_ && slot == kQuickSlot) {
      return quick_media_.current();
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      return disks_[static_cast<std::size_t>(drive)].current();
    }
    return tapes_.current();
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const int drive = disk_of(slot);
    if (drive < 0) {
      return std::nullopt;
    }
    const auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
    return entry != nullptr ? std::optional<bool>(entry->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const int drive = disk_of(slot);
    if (drive < 0) {
      return false;
    }
    auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
    if (entry == nullptr) {
      return false;
    }
    entry->value->write_protected = on;
    return true;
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
  [[nodiscard]] std::size_t media_slot() const override { return kTapeSlot; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] int current_block() const override { return deck_.current_block(); }
  [[nodiscard]] std::vector<std::string> blocks() const override {
    std::vector<std::string> out;
    for (const auto& block : deck_.blocks()) {
      std::string title;
      for (const auto& [kind, value] : block.info) {
        if (kind == devices::TapeInfo::Title) {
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
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return disk_of(slot) >= 0 ? devices::merge_flux_streams(files) : std::nullopt;
  }
  std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (enhanced_ && slot == kQuickSlot) {
      if (index >= quick_media_.entries().size()) {
        return std::nullopt;
      }
      const auto& disk = quick_media_.current() == index ? quick_disk_.drive() : quick_media_.entries()[index].value;
      if (!disk.dirty()) {
        return std::nullopt;
      }
      return Written{devices::write_quick_disk(disk.image()), devices::quick_disk_extension(disk.image())};
    }
    if (const int drive = disk_of(slot); drive >= 0) {
      const auto& queue = disks_[static_cast<std::size_t>(drive)];
      if (index >= queue.entries().size()) {
        return std::nullopt;
      }
      const auto& entry = queue.entries()[index];
      if (!entry.value || !entry.value->has_writes()) {
        return std::nullopt;
      }
      return devices::write_disk_image(*entry.value, entry.name, "dsk");
    }
    if (slot != kTapeSlot || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  [[nodiscard]] bool floppy_active() const {
    if (quick_disk_.motor()) {
      return true;
    }
    if (!has_floppy()) {
      return false;
    }
    return fdc_.busy() || floppy_drives_[0].motor_on || floppy_drives_[1].motor_on;
  }
  bool light_on() const override { return deck_.playing() || deck_.recording() || floppy_active(); }
  std::string light_label() const override { return floppy_active() ? "Disk" : "Tape"; }

  // ---- DriveActivity and DiskInfo: the 5.25" minifloppy drives ----

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (!has_floppy()) {
      return out;
    }
    for (const auto& drive : floppy_drives_) {
      DriveActivity::Drive activity;
      activity.kind = "5.25inch";
      activity.motor = drive.motor_on;
      activity.disk = drive.disk != nullptr;
      activity.steps = drive.steps_taken;
      activity.step_ms = 6;
      out.push_back(activity);
    }
    return out;
  }

  [[nodiscard]] int disk_drives() const override { return has_floppy() ? 2 : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    const auto& d = floppy_drives_[static_cast<std::size_t>(drive & 1)];
    return DiskInfo::Live{d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!has_floppy()) {
      return std::nullopt;
    }
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = floppy_drives_[d].disk.get();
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

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    const auto& cpu = cpu_;
    using C = Cpu;
    auto r16 = [&](std::uint16_t lo, std::uint16_t hi) -> std::uint64_t { return cpu.reg16(lo, hi); };
    return {{"A", cpu.Regs[C::A], 8},
            {"F", cpu.Regs[C::F], 8},
            {"AF", r16(C::F, C::A), 16},
            {"BC", r16(C::C, C::B), 16},
            {"DE", r16(C::E, C::D), 16},
            {"HL", r16(C::L, C::H), 16},
            {"IX", r16(C::Ixl, C::Ixh), 16},
            {"IY", r16(C::Iyl, C::Iyh), 16},
            {"SP", r16(C::SPl, C::SPh), 16},
            {"PC", r16(C::PCl, C::PCh), 16},
            {"I", cpu.Regs[C::I], 8},
            {"R", cpu.Regs[C::R], 8},
            {"Shadow AF", r16(C::F_s, C::A_s), 16},
            {"Shadow BC", r16(C::C_s, C::B_s), 16},
            {"Shadow DE", r16(C::E_s, C::D_s), 16},
            {"Shadow HL", r16(C::L_s, C::H_s), 16},
            {"IM", static_cast<std::uint64_t>(cpu.InterruptMode()), 8},
            {"IFF1", cpu.IFF1() ? 1u : 0u, 1},
            {"IFF2", cpu.IFF2() ? 1u : 0u, 1}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    auto& cpu = cpu_;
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
        cpu.set_reg16(pair.lo, pair.hi, v16);
        return true;
      }
    }
    struct Single {
      std::string_view name;
      std::uint16_t r;
    };
    static constexpr Single kSingles[] = {{"A", C::A}, {"F", C::F}, {"I", C::I}, {"R", C::R}};
    for (const auto& single : kSingles) {
      if (name == single.name) {
        cpu.Regs[single.r] = v8;
        return true;
      }
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(now()); }

  [[nodiscard]] std::string cpu_name() const override { return "Z80"; }
  [[nodiscard]] std::string pc_register() const override { return "PC"; }
  [[nodiscard]] Disassembly disassemble(std::uint64_t address) const override {
    auto instruction = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek());
    return {std::move(instruction.text), instruction.length};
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
    return [this](std::uint16_t address) { return peek_bus(address); };
  }

  struct Bus final : MemoryDomain {
    Mz* machine_ = nullptr;
    std::string_view name() const override { return "System Bus"; }
    std::uint64_t size() const override { return 65536; }
    std::uint8_t peek(std::uint64_t address) const override {
      return machine_->peek_bus(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address, std::uint8_t value) override {
      machine_->write(static_cast<std::uint16_t>(address), value);
    }
  };
  std::span<MemoryDomain* const> domains() override { return domains_; }
  MemoryDomain* main_memory() override { return &ram_domain_; }

  void floppy_motor(std::uint8_t value) {
    flush_fdc();
    fdc_motor_ = (value & 0x80) != 0;
    const int drive = value & 3;
    selected_drive_ = drive < 2 ? drive : -1;
    for (int d = 0; d < 2; ++d) {
      floppy_drives_[static_cast<std::size_t>(d)].motor_on = fdc_motor_ && d == selected_drive_;
    }
    if (interface_ == FloppyInterface::Mz1e05) {
      fdc_.select(selected_drive_, hs_latch_ & 1, true);
    }
  }
  void floppy_head(std::uint8_t value) {
    flush_fdc();
    hs_latch_ = value;
    if (interface_ == FloppyInterface::Mz1e05) {
      fdc_.select(selected_drive_, hs_latch_ & 1, true);
    }
  }
  enum class FdState { Idle, Streaming };

  [[nodiscard]] bool fd_drive_valid() const { return fd_drive_ >= 0 && fd_drive_ < 2; }
  [[nodiscard]] devices::FloppyDrive* fd_drive() {
    return fd_drive_valid() ? &floppy_drives_[static_cast<std::size_t>(fd_drive_)] : nullptr;
  }
  [[nodiscard]] int fd_status() const {
    if (fd_state_ == FdState::Streaming) {
      return fd_pos_ < static_cast<int>(fd_stream_.size()) ? 0x01 : 0x02;
    }
    return 0x06; // ready, drive/index
  }
  std::uint8_t floppy_port_read(int port) {
    const int low = port & 0xff;
    if (interface_ == FloppyInterface::Mz1e05 && low >= 0xd8 && low <= 0xdb) {
      flush_fdc();
      return fdc_.read(low - 0xd8);
    }
    if (interface_ == FloppyInterface::Mz80fd) {
      switch (low) {
      case 0xf8: {
        fd_drive_ = (port >> 8) & 3;
        for (int d = 0; d < 2; ++d) {
          floppy_drives_[static_cast<std::size_t>(d)].motor_on = d == fd_drive_;
        }
        return 0xff;
      }
      case 0xf9:
        return static_cast<std::uint8_t>(fd_status());
      case 0xfa: {
        const std::uint8_t value = fd_fa_;
        fd_state_ = FdState::Idle;
        fd_stream_.clear();
        fd_pos_ = 0;
        return value;
      }
      case 0xfb: {
        if (fd_state_ == FdState::Streaming && fd_pos_ < static_cast<int>(fd_stream_.size())) {
          return fd_stream_[static_cast<std::size_t>(fd_pos_++)];
        }
        return 0xff;
      }
      default:
        break;
      }
    }
    return 0xff;
  }
  void floppy_port_write(int port, std::uint8_t value) {
    const int low = port & 0xff;
    if (interface_ == FloppyInterface::Mz1e05) {
      if (low >= 0xd8 && low <= 0xdb) {
        flush_fdc();
        fdc_.write(low - 0xd8, value);
      } else if (low == 0xdc) {
        floppy_motor(value);
      } else if (low == 0xdd) {
        floppy_head(value);
      }
      return;
    }
    if (interface_ != FloppyInterface::Mz80fd) {
      return;
    }
    switch (low) {
    case 0xf8:
      fd_sector_ = value & 0x1f;
      fd_side_ = (value >> 7) & 1;
      break;
    case 0xf9: {
      fd_track_ = value & 0x7f;
      fd_side_ = (value >> 7) & 1;
      if (fd_drive() != nullptr) {
        fd_drive()->seek_to(fd_track_);
      }
      if (value == 0) {
        fd_state_ = FdState::Idle;
        fd_stream_.clear();
        fd_pos_ = 0;
      }
      break;
    }
    case 0xfa:
      if (value == 0x70) {
        fd_stream_.clear();
        fd_pos_ = 0;
        fd_fa_ = 0xe0; // not found / unformatted until the sectors are read
        auto* drive = fd_drive();
        if (drive != nullptr && drive->disk != nullptr) {
          if (const auto track = drive->disk->track(fd_track_, fd_side_)) {
            devices::WeakBitRng rng(0);
            auto sectors = devices::fm_format::decode_sectors(*track, rng);
            std::sort(sectors.begin(), sectors.end(),
                      [](const auto& a, const auto& b) { return a.r < b.r; });
            const int first = fd_sector_ == 0 ? 1 : fd_sector_;
            bool found = false;
            for (const auto& sector : sectors) {
              if (sector.r >= first && sector.r <= 16 && sector.has_data && sector.data.size() == 128) {
                fd_stream_.insert(fd_stream_.end(), sector.data.begin(), sector.data.end());
                found = true;
              }
            }
            if (found) {
              fd_fa_ = 0x80;
              fd_state_ = FdState::Streaming;
            }
          }
        }
      } else {
        fd_state_ = FdState::Idle;
        fd_stream_.clear();
        fd_pos_ = 0;
        fd_fa_ = 0;
      }
      break;
    default:
      break;
    }
  }

  // The PIO's port A beside the printer's lines. The MZ-800 has its blanking signals on PA4 and PA5. The MZ-1500 has
  // the 8253's OUT0 and OUT2 there (Owner's Manual p.67, whose text calls the second OUT1), and 5Z001 times its music
  // by the first: at 3C23 it arms PA4 alone and loads counter 0 with &22A5, 9.9 ms.
  std::uint8_t printer_status() const {
    if (mz1500_) {
      return static_cast<std::uint8_t>((timer_.output(0) ? 0x10 : 0) | (timer_.output(2) ? 0x20 : 0));
    }
    return static_cast<std::uint8_t>((hblank_ ? 0x20 : 0) | (vblank_ ? 0 : 0x10));
  }

  std::uint8_t input(int port) {
    const int low = port & 0xff;
    if (enhanced_) {
      if (mz800_ && (low == kLowRam || low == kHighRam)) {
        // IN E0/E1 selects CGROM + CGRAM or bitmap independently of OUT E0 (9Z-504M E8A9).
        character_mapped_ = graphics_mapped_ = low == kLowRam;
        return 0xff;
      }
      if (mz800_ && low == kGdgStatus) {
        // 9Z-504M ECFC tests the rear switch before handing off a program.
        return static_cast<std::uint8_t>((compatibility_ ? 0 : 2) | (vblank_ ? 0 : 0x40) | (hblank_ ? 0 : 0x80));
      }
      if (low >= kQuickDisk && low < kQuickDisk + 4) {
        return quick_disk_.read(low - kQuickDisk, now());
      }
      if (low == kRamFileData && !ram_file_.empty()) {
        return ram_file_[ram_file_address_++];
      }
      if (low >= kPrinter) {
        return pio_.read((low - kPrinter) ^ 3); // control at FC/FD, data at FE/FF (E8BE)
      }
      if (low == kPriority || low == kPalettePort) {
        polled_ = true;
        return keyboard_.stick(low & 1);
      }
      // The MZ-1500 has these two chips in memory only (Owner's Manual p.64). Its BASIC 5Z001 finds the
      // RS-232C board's SIO at D0-D3 instead, and sets it up at 3454.
      if (mz800_ && low >= kPpi && low < kPit) {
        return static_cast<std::uint8_t>(ppi_.read(low & 3));
      }
      if (mz800_ && low >= kPit && low < kPit + 4) {
        return timer_.read(low & 3);
      }
    }
    return floppy_port_read(port);
  }

  void output(int port, std::uint8_t value) {
    const int low = port & 0xff;
    if (low >= kQuickDisk && low < kQuickDisk + 4) {
      quick_disk_.write(low - kQuickDisk, value, now());
    } else if (low >= kPrinter) {
      pio_.write((low - kPrinter) ^ 3, value);
    } else if (mz800_ && low >= kPpi && low < kPit) {
      ppi_.write(low & 3, value);
    } else if (mz800_ && low >= kPit && low < kPit + 4) {
      timer_.write(low & 3, value);
    } else if (low == kLeftSound || (mz1500_ && low == kBothSound)) {
      left_.write_byte(value);
    }
    if (mz800_) {
      gdg_.output(port, value);
    }
    if (mz1500_) {
      if (low == kRightSound || low == kBothSound) {
        right_.write_byte(value);
      } else if (low == kPriority) {
        priority_ = value;
      } else if (low == kPalettePort) {
        palette_[(value >> 4) & 7] = value & 7;
      } else if (low == kRamFileAddress) {
        // OUT (C),r carries A8-A15 in B. Each access then steps the address.
        ram_file_address_ = static_cast<std::uint16_t>((port & 0xff00) | value);
      } else if (low == kRamFileData && !ram_file_.empty()) {
        ram_file_[ram_file_address_++] = value;
      }
    }
  }

  std::string model_;
  bool mz1500_, mz800_, enhanced_;
  bool compatibility_ = false, character_mapped_ = false, graphics_mapped_ = false;
  mz::Gdg gdg_;
  std::array<std::uint8_t, kRomSize> character_rom_{};
  bool colour_;
  int clock_hz_, lines_, line_dots_, crystal_divider_;
  Cpu cpu_{Link{this}};
  devices::Ppi8255<Mz> ppi_{*this};
  devices::I8253 timer_;
  devices::QuickDiskInterface quick_disk_{clock_hz_};
  MediaQueue<devices::QuickDiskDrive> quick_media_;
  devices::Z80Pio pio_;
  bool pio_irq_ = false;
  std::uint8_t vector_ = 0xff, last_fetch_ = 0;
  devices::Sn76489 left_, right_;
  devices::StereoSynth right_synth_;
  std::array<std::int16_t, 4096> stereo_{};
  std::array<std::uint8_t, 3 * kPcgPlaneSize> pcg_{};
  std::array<std::uint8_t, 8> palette_{};
  std::array<std::uint8_t, 0x2000> upper_rom_{};
  int pcg_bank_ = 0, priority_ = 0;
  std::vector<std::uint8_t> ram_file_;
  std::uint16_t ram_file_address_ = 0;
  std::uint8_t timer_pins_ = 0; // PA4 and PA5 as the PIO last saw them
  devices::StereoSynth synth_;
  devices::CrtMonitor monitor_;
  ControllerDefinition controller_{"Sharp MZ"};
  mz::Keyboard keyboard_;
  FrameCounters counters_{};
  std::span<const std::int16_t> audio_;
  std::array<std::uint8_t, 65536> ram_{};
  std::array<std::uint8_t, kRomSize> font_{}, rom_{}, video_{};
  bool display_ = true, locked_ = false, rom_enabled_ = true;
  bool vblank_ = false, hblank_ = false, polled_ = false;
  bool sound_gate_ = false, speaker_ = false, cursor_enabled_ = false;
  bool audio_divider_ = false;
  int fraction_ = 0, clock_phase_ = 0, sound_phase_ = 0, cursor_phase_ = 0, tempo_phase_ = 0;
  int keyboard_row_ = 0, port_c_ = 0;
  const bool desktop_ = model_ == "MZ-80A"; // the MZ-80A, which has the four below
  // The MZ-80K has 1K of picture memory (service manual, circuit diagrams 4 and 6 of the CPU board), again and again as
  // far as DFFF.
  const int picture_mask_ = colour_ ? 0xfff : desktop_ ? 0x7ff : 0x3ff;
  const int picture_end_ = desktop_ ? kAttributes : kPeripheral;
  bool swapped_ = false, reversed_ = false; // the monitor at C000 and the RAM there at 0; light on dark exchanged
  int scroll_ = 0;
  std::size_t reset_button_ = 0, power_button_ = 0;
  bool reset_held_ = false, power_held_ = false;
  TapeLink tape_link_;
  devices::TapeDeck deck_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::vector<MediaSlot> slots_{{"tape", "Cassette", {"mzf", "m12", "mzt", "wav", "csw"}}};
  std::vector<std::size_t> tape_buttons_;
  std::array<std::uint8_t, 6> tape_held_{};
  bool play_pressed_ = false;
  bool accelerate_ = false;

  FloppyInterface interface_ = FloppyInterface::None;
  std::array<std::uint8_t, kRomSize> floppy_rom_{};
  devices::Wd1772 fdc_;
  std::array<devices::FloppyDrive, 2> floppy_drives_{
      devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525),
      devices::FloppyDrive(devices::FloppyDriveProfile::kFloppy525)};
  std::array<std::size_t, 2> disk_slot_{};
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_{};
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};
  int fdc_pending_ = 0;
  int selected_drive_ = 0;
  bool fdc_motor_ = false;
  std::uint8_t hs_latch_ = 0xff;
  FdState fd_state_ = FdState::Idle;
  int fd_drive_ = 0;
  int fd_track_ = 0;
  int fd_side_ = 0;
  int fd_sector_ = 1;
  std::uint8_t fd_fa_ = 0;
  int fd_pos_ = 0;
  std::vector<std::uint8_t> fd_stream_;

  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;
  Bus bus_;
  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain video_domain_{"VRAM", video_};
  ByteSpanDomain monitor_domain_{"Monitor ROM", rom_, false};
  std::array<MemoryDomain*, 4> domains_{&ram_domain_, &bus_, &video_domain_, &monitor_domain_};
};

std::uint8_t Link::FetchDB() { return machine_->vector_; }
void Link::IRQACKCallback() { machine_->vector_ = machine_->pio_irq_ ? machine_->pio_.acknowledge() : 0xff; }
std::uint8_t Link::FetchMemory(std::uint16_t address) {
  const auto value = machine_->read(address);
  if (machine_->enhanced_) {
    if (machine_->last_fetch_ == 0xed && value == 0x4d) {
      machine_->pio_.reti();
    }
    machine_->last_fetch_ = value;
  }
  return value;
}
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_) {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->input(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) {
  if (machine_->port_write_hook_) {
    machine_->port_write_hook_(port, value);
  }
  if (machine_->has_floppy()) {
    const int low = port & 0xff;
    if (machine_->interface_ == FloppyInterface::Mz1e05 && low >= 0xd8 && low <= 0xdd) {
      machine_->floppy_port_write(low, value);
      return;
    }
    if (machine_->interface_ == FloppyInterface::Mz80fd && low >= 0xf8 && low <= 0xfb) {
      machine_->floppy_port_write(port, value);
      return;
    }
  }
  if (machine_->enhanced_) {
    machine_->output(port, value);
  }
  if (machine_->colour_) {
    machine_->bank(port & 0xff, value);
  }
}
void Link::OnExecFetch(std::uint16_t address) {
  if (address == kMonitorMark || address == kDesktopMark || address == kBasicMark) {
    machine_->accelerate_load(address);
  }
}

class MzFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "Sharp ");
    presets.push_back(
        {"mz700-fd",
         "Sharp MZ-700 with the MZ-1E05",
         "The MZ-700 with the MZ-1E05 floppy interface.",
         {{"model", emu::SettingValue(std::string("MZ-700"))}, {"floppy", emu::SettingValue(std::string("MZ-1E05"))}}});
    presets.push_back(
        {"mz80k-fd",
         "Sharp MZ-80K with the MZ-80FD",
         "The MZ-80K with the MZ-80FD floppy unit.",
         {{"model", emu::SettingValue(std::string("MZ-80K"))}, {"floppy", emu::SettingValue(std::string("MZ-80FD"))}}});
    return presets;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "mz",
        "MZ",
        "Sharp MZ",
        "MZ",
        "Vitrine contributors",
        "Sharp MZ-80K, MZ-80A, MZ-700, MZ-800 and MZ-1500 with cassette and Quick Disk support.",
        "Sharp", 1978};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80A, 3.5 MHz", "custom LSI", "Intel 8253 timer", "64K", "cassette, Quick Disk"},
        {"MZ-80K|MZ-80A", "Zilog Z80, 2 MHz", "discrete logic", "Intel 8253 timer", "48K", "cassette"},
        {"MZ-1500", "", "", "Intel 8253 timer, two Texas Instruments SN76489", "", "Quick Disk, cassette"},
        {"MZ-800", "", "custom LSI (GDG)", "Intel 8253 timer, Texas Instruments SN76489", "",
         "cassette, Quick Disk, disk (WD2793)"},
    };
    return kParts;
  }
  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "Select the computer and its monitor ROM.", "MZ-700",
                      {{"MZ-700", "MZ-700 (Europe)"},
                       {"MZ-700J", "MZ-700 (Japan)"},
                       {"MZ-80K", "MZ-80K"},
                       {"MZ-80A", "MZ-80A"},
                       {"MZ-1500", "MZ-1500"},
                       {"MZ-800", "MZ-800"}});
      schema.add_enum("monitor800", "MZ-800 monitor", "Choose the monitor and its built-in font.", "800",
                      {{"800", "Sharp 9Z-504M"},
                       {"willy_en", "Willy (English)"},
                       {"willy_ge", "Willy (German)"},
                       {"willy_jap", "Willy (Japanese)"}});
      schema.add_bool("mz700_mode", "MZ-700 mode", "Set the MZ-800 rear switch for MZ-700 software.", false);
      schema.add_bool("ram_file", "RAM file (MZ-1R18)", "Fit the MZ-1500's 64K RAM file board.", false);
      schema.add_bool("accelerate", "Accelerate cassette loading", "Skip the monitor's PWM loop for Sharp files.",
                      true);
      schema.add_enum("floppy", "Floppy interface", "Adds a Sharp floppy disk interface to the machine.", "None",
                      {{"None", "None"},
                       {"MZ-1E05", "MZ-1E05 (MZ-700, 5.25\" minifloppies)"},
                       {"MZ-80FD", "MZ-80FD (MZ-80K, 5.25\" minifloppies)"}});
      return schema;
    }();
    return kSync;
  }
  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings{};
    return kSettings;
  }
  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware{
        {"mz.800",
         "MZ-800 monitor and character ROM",
         false,
         {{"950ce4b51429916f8036e41ba6130fac149b36e4", 16384, "9Z-504M"}}},
        {"mz.willy_en",
         "Willy (English)",
         false,
         {{"84a0316a3a52e6ad5c9d0f1c7365fca06f069566", 16384, "Willy (English)"}}},
        {"mz.willy_ge",
         "Willy (German)",
         false,
         {{"68d988c816b644b4e52d2474a9159311d47c3790", 16384, "Willy (German)"}}},
        {"mz.willy_jap",
         "Willy (Japanese)",
         false,
         {{"02647816cc33ba2162f84997974f7fe3bab1323a", 16384, "Willy (Japanese)"}}},
        {"mz.1500",
         "MZ-1500 monitor (9Z-502M)",
         false,
         {{"c2ad8af2ef00db32afde54d5741b07de5d4da16a", 10240, "MZ-1500 monitor (9Z-502M)"}}},
        {"mz.1e14",
         "MZ-1E14 Quick Disk ROM",
         false,
         {{"480abdb2c36def1c9ae50ae95e70a6b8d91b2575", 4096, "MZ-1E14 Quick Disk ROM"}}},
        {"mz.700",
         "MZ-700 monitor ROM (1Z-013A)",
         false,
         {{"ef8f7399e86c1dc638a5cb83efdb73369c2b5735", 4096, "MZ-700 monitor ROM (1Z-013A)"}}},
        {"mz.700cg",
         "MZ-700 character ROM (Europe)",
         false,
         {{"5128ad179a702f8e0bd9910a58bad8fbe4c20167", 4096, "MZ-700 character ROM (Europe)"}}},
        {"mz.700j",
         "MZ-700 monitor ROM (1Z-009B)",
         false,
         {{"7b10d7965c541393e33a265bcf71a00314d2db7a", 4096, "MZ-700 monitor ROM (1Z-009B)"}}},
        {"mz.700jcg",
         "MZ-700 character ROM (Japan)",
         false,
         {{"bd2cc750f2d2f63e50a59786668509e81a276e32", 4096, "MZ-700 character ROM (Japan)"}}},
        {"mz.80k",
         "MZ-80K monitor ROM (SP-1002)",
         false,
         {{"518ffbe2333582ab36e6d76d1e03879a246ffa1c", 4096, "MZ-80K monitor ROM (SP-1002)"}}},
        {"mz.80kcg",
         "MZ-80K character ROM (Europe)",
         false,
         {{"6d4d120bd0e3a8c781c581e3c379a39db610a4d2", 2048, "MZ-80K character ROM (Europe)"}}},
        {"mz.80kjcg",
         "MZ-80K character ROM (Japan)",
         false,
         {{"7058e565f338f5ec2bba85c19c9671e5c4fe258e", 2048, "MZ-80K character ROM (Japan)"}}},
        {"mz.80a",
         "MZ-80A monitor ROM (SA-1510)",
         false,
         {{"3c2180c52fc470131ba668a6c16e77656adeccf8", 4096, "MZ-80A monitor ROM (SA-1510)"}}},
        {"mz.80acg",
         "MZ-80A character ROM",
         false,
         {{"e8aefbdb48a63e5f96692af868c353ca7e1bfcd2", 2048, "MZ-80A character ROM"}}},
        {"mz.80ktc",
         "MZ-80K monitor ROM (TC)",
         false,
         {{"2bbeff916c2fa8991e718070ca4195beb45e0848", 4096, "MZ-80K monitor ROM (TC)"}}},
        {"mz.80kv44",
         "MZ-80K monitor ROM (V4.4)",
         false,
         {{"718904c011dfcfcfabbb7dbdaaa35b9f3ac41baf", 4096, "MZ-80K monitor ROM (V4.4)"}}},
        {"mz.80kfd",
         "MZ-80K floppy interface ROM (MZ-80FD)",
         false,
         {{"1f60027e8739313962a37edbf98172df7062df49", 1024, "MZ-80K floppy interface ROM (MZ-80FD)"}}},
        {"mz.1e05",
         "MZ-700 floppy interface ROM (MZ-1E05)",
         false,
         {{"8e9ba9ae25b1e527857862656f626fcf2d015401", 4096, "MZ-700 floppy interface ROM (MZ-1E05)"}}},
    };
    return kFirmware;
  }
  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Mz>(params); }
  std::map<std::string, std::string> default_bindings() const override { return mz::Keyboard::bindings(); }
};
} // namespace

const emu::CoreFactory& mz_factory() {
  static const MzFactory kFactory;
  return kFactory;
}
} // namespace vitrine::cores
