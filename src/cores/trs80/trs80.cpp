// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Juergen Buchmueller, Robbbert
// Derived from: MAME src/mame/trs/trs80.cpp, trs80_m.cpp, trs80_v.cpp, trs80_quik.cpp, trs80m3.cpp,
//               trs80m3_m.cpp and trs80m3_v.cpp (the machine's wiring, memory map, ports, interrupts,
//               cassette port, display and /CMD quickload)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The TRS-80 Model I and Model III, written from Radio Shack's technical reference handbooks, the
// Model III's technical reference manual, and MAME's trs80/trs80m3 drivers and their disk and tape
// formats (all BSD-3-Clause; see docs/trs80.md). The machine: a Z80 at 1.774083 MHz (Model I, the
// 10.6445 MHz master / 6) or 2.02752 MHz (Model III, 20.2752 MHz / 10); the ROM at &0000; the
// memory-mapped keyboard at &3800; the 1K video RAM at &3C00; RAM from &4000; the cassette port at
// &FF with its motor relay; the Model I's Expansion Interface (the 25 ms interrupt, the FD1771 at
// &37EC-&37EF, the printer at &37E8, 32K more RAM); the Model III's ports
// (E0 the interrupt mask and status, E4 the NMI mask and status, EC the hardware latch, F0-F4 the
// FD1793 and its drive select, F8 the printer) and its 30 Hz interrupt and 1500-baud cassette.

#include "cores/trs80/trs80.h"

#include "common/hash.h"
#include "cores/trs80/disk.h"
#include "cores/trs80/keyboard.h"
#include "cores/trs80/tape.h"
#include "cores/trs80/video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using trs80::Disk;
using trs80::DiskWritten;
using trs80::Video;

constexpr double kModelICpuHzExact = 10'644'500.0 / 6.0;
constexpr int kModelICpuHz = 1'774'083;
constexpr int kModelIFrameCycles = 29'568;  // the 672-dot line, 264 lines, / 6
constexpr int kModelIIICpuHz = 2'027'520;
constexpr int kModelIIIFrameCycles = 33'792;  // 60 Hz exactly
constexpr int kModelIRtcHz = 40;              // the Expansion Interface's 25 ms timer
constexpr int kModelIIIRtcHz = 30;            // the Model III's 1/33 second timer
constexpr std::int64_t kNever = std::numeric_limits<std::int64_t>::max();

enum class Machine { LevelI, LevelII, ModelIII };

Machine machine_of(const std::string& value) {
  if (value == "LevelI") {
    return Machine::LevelI;
  }
  if (value == "ModelIII") {
    return Machine::ModelIII;
  }
  return Machine::LevelII;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine: the Model I with Level I BASIC (4K) or Level II BASIC (16K), or the Model III "
               "(48K, its Level II BASIC and built-in disk controller).",
               "LevelII", {{"LevelI", "Model I (Level I BASIC, 4K)"},
                           {"LevelII", "Model I (Level II BASIC, 16K)"},
                           {"ModelIII", "Model III (48K)"}});
    s.add_bool("expansion_interface", "Expansion Interface",
               "The Model I's Expansion Interface: 32K more RAM (48K in all), the 25 ms interrupt, the "
               "FD1771 disk controller and the printer port. Without it the Model I has 16K, no disks and "
               "no timer interrupt.",
               false);
    s.add_enum("disk_drives", "Disk drives",
               "The drives: the Expansion Interface's FD1771 with its 5.25\" single-sided drives (the Model I) "
               "or the Model III's built-in FD1793 and drives. None: a machine with no disk controller.",
               "2", {{"None", "None"}, {"1", "One"}, {"2", "Two"}});
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the ROM's cassette routine waits for the signal's next edge, the tape is moved on to "
               "just before it, and the loop's passes are accounted for. Every bit is still read from the "
               "signal, in a fraction of the time. Off, it loads in real time.",
               true);
    s.add_bool("auto_tape", "Auto-play tape",
               "The tape runs while the ROM's cassette relay is on (the Model I's port &FF bit 2, the Model "
               "III's port &EC bit 1), as a recorder's remote lead would.",
               true);
    s.add_bool("printer", "Printer",
               "A printer on the printer port, printing to a file (the GUI keeps each job in userdata/printer). "
               "Without one the status reads busy.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The speaker fed from the cassette port's output.", 70, 0, 100);
    return s;
  }();
  return schema;
}

// The firmware and the machine's shape, worked out before the chips are made.
struct Setup {
  Machine machine = Machine::LevelII;
  bool expansion = false;
  int drive_count = 0;
  int cpu_hz = kModelICpuHz;
  int frame_cycles = kModelIFrameCycles;
  int ram_kb = 16;
  std::vector<std::uint8_t> rom;      // 0x3800 bytes, &FF where the machine has none
  std::vector<std::uint8_t> chargen;  // 1K (Model I) or 2K (Model III)

  [[nodiscard]] bool model_iii() const { return machine == Machine::ModelIII; }
  [[nodiscard]] bool seven_bit() const { return machine == Machine::LevelII; }
  [[nodiscard]] Rational refresh_rate() const {
    return model_iii() ? Rational{60, 1} : Rational{10'644'500, 177'408};
  }
};

std::vector<std::uint8_t> require_firmware(const CoreCreateParams& params, const char* id, std::size_t bytes) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data || data->size() != bytes) {
    throw std::runtime_error(std::string("The TRS-80 needs its firmware ") + id +
                             " (see the firmware manager): " + std::to_string(bytes) + " bytes expected.");
  }
  return std::move(*data);
}

Setup make_setup(const CoreCreateParams& params) {
  const auto& sync = params.sync_settings;
  Setup s;
  s.machine = machine_of(sync.get_string("model"));
  s.expansion = s.machine != Machine::ModelIII && sync.get_bool("expansion_interface");
  s.rom.assign(0x3800, 0xFF);
  if (s.machine == Machine::LevelI) {
    const auto rom = require_firmware(params, "trs80.level1", 0x1000);
    std::copy(rom.begin(), rom.end(), s.rom.begin());
    s.chargen = require_firmware(params, "trs80.chargen", 0x400);
    s.ram_kb = 4;
    s.expansion = false;
  } else if (s.machine == Machine::LevelII) {
    auto a = require_firmware(params, "trs80.l2a", 0x1000);
    auto b = require_firmware(params, "trs80.l2b", 0x1000);
    auto c = require_firmware(params, "trs80.l2c", 0x1000);
    std::copy(a.begin(), a.end(), s.rom.begin());
    std::copy(b.begin(), b.end(), s.rom.begin() + 0x1000);
    std::copy(c.begin(), c.end(), s.rom.begin() + 0x2000);
    s.chargen = require_firmware(params, "trs80.chargen", 0x400);
    s.ram_kb = s.expansion ? 48 : 16;
  } else {
    auto a = require_firmware(params, "trs80.m3a", 0x2000);
    auto b = require_firmware(params, "trs80.m3b", 0x1000);
    auto c = require_firmware(params, "trs80.m3c", 0x800);
    std::copy(a.begin(), a.end(), s.rom.begin());
    std::copy(b.begin(), b.end(), s.rom.begin() + 0x2000);
    std::copy(c.begin(), c.end(), s.rom.begin() + 0x3000);
    s.chargen = require_firmware(params, "trs80.m3chargen", 0x800);
    s.cpu_hz = kModelIIICpuHz;
    s.frame_cycles = kModelIIIFrameCycles;
    s.ram_kb = 48;
  }
  const auto& drives = sync.get_string("disk_drives");
  s.drive_count = drives == "None" ? 0 : drives == "1" ? 1 : 2;
  if (s.machine == Machine::LevelI || (s.machine == Machine::LevelII && !s.expansion)) {
    s.drive_count = 0;
  }
  return s;
}

class Trs80;

struct Link {
  Trs80* m;
  std::uint8_t FetchMemory(std::uint16_t a);
  std::uint8_t ReadMemory(std::uint16_t a);
  void WriteMemory(std::uint16_t a, std::uint8_t v);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t v);
  std::uint8_t FetchDB() { return 0xFF; }  // IM 1 (and the pull-ups in IM 0)
  void OnExecFetch(std::uint16_t a);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Trs80 final : public Core,
                    private MemoryDomains,
                    private MediaBay,
                    private OnScreenKeyboard,
                    private DriveLight,
                    private TapeDeckStatus,
                    private Debuggable,
                    private Disassembler,
                    private Tracer,
                    private ExecHooks,
                    private emu::Printer,
                    private DriveActivity,
                    private DiskInfo {
  friend struct Link;

public:
  explicit Trs80(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}),
        video_(setup_.model_iii() ? Video::Machine::ModelIII : Video::Machine::ModelI, setup_.chargen),
        controller_def_("TRS-80 Controller"), synth_(4096) {
    const auto& sync = params.sync_settings;
    ram_.assign(static_cast<std::size_t>(setup_.ram_kb) * 1024, 0);
    accelerate_ = sync.get_bool("accelerate_loaders");
    auto_tape_ = sync.get_bool("auto_tape");
    printer_fitted_ = sync.get_bool("printer");
    printed_.reserve(kPrintedRoom);
    rtc_interval_ = setup_.cpu_hz / (setup_.model_iii() ? kModelIIIRtcHz : kModelIRtcHz);

    for (const auto& k : trs80::keys()) {
      Contact c;
      c.index = controller_def_.add_button(k.control, "Keyboard");
      c.row = k.row;
      c.bit = k.bit;
      c.row2 = k.row2;
      c.bit2 = k.bit2;
      contacts_.push_back(c);
    }
    for (const char* t :
         {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    media_slots_.push_back({"tape", "Tape", {"cas", "wav", "csw"}});
    tape_slot_ = 0;
    media_slots_.push_back({"program", "Program", {"cmd"}, false});
    program_slot_ = 1;
    if (setup_.drive_count > 0) {
      disk_ = std::make_unique<Disk>(
          setup_.model_iii() ? Disk::Machine::ModelIII : Disk::Machine::ModelI, setup_.cpu_hz);
      disk_->set_drive_count(setup_.drive_count);
      disk_->interrupt = [this](bool on) { disk_interrupt(on); };
      disk_->data_request = [this](bool on) { disk_data_request(on); };
      disk_slot_ = media_slots_.size();
      media_slots_.push_back({"disk", "Drive A", {"dsk", "dmk", "jv1", "jv3"}});
      if (setup_.drive_count > 1) {
        media_slots_.push_back({"disk2", "Drive B", {"dsk", "dmk", "jv1", "jv3"}});
      }
    }
    find_tape_loops();
    synth_.set_rates(setup_.model_iii() ? static_cast<double>(kModelIIICpuHz) : kModelICpuHzExact,
                     kAudioSampleRate);
    screen_.assign(static_cast<std::size_t>(video_.width(false)) * Video::kHeight, 0);
    picture_.assign(static_cast<std::size_t>(framed_width(false)) * kFramedHeight, 0xFF000000u);
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }
  [[nodiscard]] Rational refresh_rate() const override { return setup_.refresh_rate(); }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  [[nodiscard]] VideoView video() const override {
    // the screen in its black border, the aspect as the screen alone had it (366 or 436 virtual lines for its
    // 192), scaled to the framed picture
    const int width = framed_width(wide_);
    const int normal = framed_width(false);
    const int virtual_height = (setup_.model_iii() ? 436 : 366) * kFramedHeight / Video::kHeight;
    return {picture_.data(), width, kFramedHeight, width, normal, virtual_height, 1};
  }

  // The picture is the 64 x 16 screen inside the black border a monitor shows round it: an eighth of the screen's
  // width either side and 24 lines above and below (the TRS-80 draws no border colour; its tube is black there).
  static constexpr int kBorderLines = 24;
  static constexpr int kFramedHeight = Video::kHeight + 2 * kBorderLines;
  [[nodiscard]] int border_dots(bool wide) const { return video_.width(wide) / 8; }
  [[nodiscard]] int framed_width(bool wide) const { return video_.width(wide) + 2 * border_dots(wide); }
  void frame_screen() {
    const int width = video_.width(wide_);
    const int framed = framed_width(wide_);
    std::fill(picture_.begin(), picture_.end(), 0xFF000000u);
    for (int y = 0; y < Video::kHeight; ++y) {
      std::copy_n(screen_.data() + static_cast<std::size_t>(y) * width, width,
                  picture_.data() + static_cast<std::size_t>(y + kBorderLines) * framed + border_dots(wide_));
    }
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }

  void put_settings(const SettingsValues& s) override {
    volume_ = static_cast<int>(s.get_int("volume")) * 60;
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printed_.clear();
    const bool power = input.pressed(btn_power_), reset = input.pressed(btn_reset_);
    if (power && !power_held_) {
      power_on();
    } else if (!reset && reset_held_) {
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
    update_irq();

    const auto frame_end = setup_.frame_cycles;
    while (cpu_.TotalExecutedCycles < frame_end) {
      const auto t = now();
      if (rtc_next_ <= t) {
        fire_rtc();
      }
      if (tape_next_ != kNever && tape_next_ <= t) {
        service_tape(t);
      }
      if (reset_held_) {
        cpu_.TotalExecutedCycles = frame_end;  // the reset button holds the CPU; the rest of the machine runs
        break;
      }
      cpu_.ExecuteOne();
      if (cpu_.FlagW && disk_) {
        disk_->catch_up(now());  // the disk runs while /WAIT holds the CPU
      }
    }
    service_tape(now());
    cpu_.TotalExecutedCycles -= frame_end;
    frame_base_ += frame_end;
    if (disk_) {
      disk_->catch_up(now());
    }
    if (flags.render_video) {
      video_.render(video_ram_.data(), wide_, setup_.seven_bit(), screen_.data());
      frame_screen();
    }
    const auto cycles = static_cast<std::uint32_t>(frame_end);
    audio_ = synth_.end_frame(cycles);
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(cycles)};
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t a) {
    if (a >= 0x4000) {
      const auto offset = static_cast<std::size_t>(a - 0x4000);
      return offset < ram_.size() ? ram_[offset] : 0xFF;
    }
    if (a >= 0x3C00) {
      return video_ram_[a - 0x3C00];
    }
    if (a >= 0x3800) {
      return keyboard_read(static_cast<std::uint8_t>(a));
    }
    if (setup_.model_iii()) {
      return a == 0x37E8 || a == 0x37E9 ? printer_status() : setup_.rom[a];
    }
    if (setup_.expansion && a >= 0x37E0 && a <= 0x37EF) {
      if (a <= 0x37E3) {
        return irq_status();
      }
      if (a == 0x37E8 || a == 0x37E9) {
        return printer_status();
      }
      if (a >= 0x37EC) {
        return disk_->read(now(), a - 0x37EC);
      }
    }
    return setup_.rom[a];
  }

  // The same without side effects (the debugger's and disassembler's view).
  [[nodiscard]] std::uint8_t peek(std::uint16_t a) const {
    if (a >= 0x4000) {
      const auto offset = static_cast<std::size_t>(a - 0x4000);
      return offset < ram_.size() ? ram_[offset] : 0xFF;
    }
    if (a >= 0x3C00) {
      return video_ram_[a - 0x3C00];
    }
    if (a >= 0x3800) {
      std::uint8_t v = 0;
      for (std::size_t row = 0; row < 8; ++row) {
        if ((static_cast<std::uint8_t>(a) & (1u << row)) != 0) {
          v = static_cast<std::uint8_t>(v | matrix_[row]);
        }
      }
      return v;
    }
    if (setup_.model_iii()) {
      return a == 0x37E8 || a == 0x37E9 ? printer_status() : setup_.rom[a];
    }
    if (setup_.expansion && a >= 0x37E0 && a <= 0x37EF) {
      if (a <= 0x37E3) {
        return irq_latch_;
      }
      if (a == 0x37E8 || a == 0x37E9) {
        return printer_status();
      }
      if (a >= 0x37EC) {
        return disk_->peek(a - 0x37EC);
      }
    }
    return setup_.rom[a];
  }

  void write(std::uint16_t a, std::uint8_t v) {
    if (a >= 0x4000) {
      const auto offset = static_cast<std::size_t>(a - 0x4000);
      if (offset < ram_.size()) {
        ram_[offset] = v;
      }
      return;
    }
    if (a >= 0x3C00) {
      video_ram_[a - 0x3C00] = v;
      return;
    }
    if (a >= 0x3800) {
      return;  // the keyboard is read only
    }
    if (!setup_.model_iii() && setup_.expansion && a >= 0x37E0 && a <= 0x37EF) {
      if (a <= 0x37E3) {
        disk_->select_model1(now(), v);
      } else if (a <= 0x37EB) {
        printer_write(v);
      } else {
        disk_->write(now(), a - 0x37EC, v);
      }
    } else if (setup_.model_iii() && (a == 0x37E8 || a == 0x37E9)) {
      printer_write(v);
    }
  }

  [[nodiscard]] std::uint8_t in(std::uint16_t port) {
    const auto p = static_cast<std::uint8_t>(port);
    if (!setup_.model_iii()) {
      return p == 0xFF ? port_ff_read_model1() : 0xFF;
    }
    switch (p) {
    case 0xE0:
      return irq_status_model3();
    case 0xE4:
      return nmi_status();
    case 0xE8:
      return 0x00;  // the UART's modem status: nothing wired
    case 0xEA:
      return 0x7F;  // the UART's status: transmitter empty, no character
    case 0xEB:
      return 0x00;
    case 0xEC:
    case 0xED:
    case 0xEE:
    case 0xEF:
      irq_latch_ = static_cast<std::uint8_t>(irq_latch_ & ~0x04);
      update_irq();
      return 0x00;
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      return disk_ ? disk_->read(now(), p - 0xF0) : 0xFF;
    case 0xF4:
    case 0xF5:
    case 0xF6:
    case 0xF7:
      return 0xFF;
    case 0xF8:
    case 0xF9:
    case 0xFA:
    case 0xFB:
      return printer_status();
    default:
      return port_ff_read_model3();
    }
  }

  void out(std::uint16_t port, std::uint8_t v) {
    const auto p = static_cast<std::uint8_t>(port);
    if (port_write_hook_) [[unlikely]] {
      port_write_hook_(port, v);
    }
    if (!setup_.model_iii()) {
      if (p == 0xFF) {
        port_ff_write_model1(v);
      }
      return;
    }
    switch (p) {
    case 0xE0:
      irq_mask_ = v;
      update_irq();
      break;
    case 0xE4:
      nmi_mask_ = v;
      cpu_.SetNonMaskableInterrupt(false);
      break;
    case 0xE8:
    case 0xE9:
    case 0xEA:
    case 0xEB:
      break;  // the UART: nothing wired
    case 0xEC:
    case 0xED:
    case 0xEE:
    case 0xEF:
      port_ec_write(v);
      break;
    case 0xF0:
    case 0xF1:
    case 0xF2:
    case 0xF3:
      if (disk_) {
        disk_->write(now(), p - 0xF0, v);
      }
      break;
    case 0xF4:
    case 0xF5:
    case 0xF6:
    case 0xF7:
      if (disk_) {
        disk_->select_model3(now(), v);
        wait_enabled_ = (v & 0x40) != 0;
        update_wait();
      }
      break;
    default:
      if (p == 0xFC || p == 0xFD || p == 0xFE || p == 0xFF) {
        port_ff_write_model3(v);
      } else if (p >= 0xF8 && p <= 0xFB) {
        printer_write(v);
      }
      break;
    }
  }

  // ---- timers, interrupts and the cassette ----

  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  void update_irq() {
    if (setup_.model_iii()) {
      cpu_.FlagI = irq_line_ && (irq_mask_ & irq_latch_) != 0;
    } else {
      cpu_.FlagI = irq_latch_ != 0;
    }
  }
  void raise_irq(std::uint8_t bit) {
    irq_latch_ = static_cast<std::uint8_t>(irq_latch_ | bit);
    irq_line_ = true;
    update_irq();
  }
  void fire_rtc() {
    rtc_next_ += rtc_interval_;
    if (setup_.model_iii()) {
      raise_irq(0x04);
    } else {
      raise_irq(0x80);
    }
  }
  std::uint8_t irq_status() {
    const auto v = irq_latch_;
    irq_latch_ = 0;
    update_irq();
    return v;
  }
  std::uint8_t irq_status_model3() {
    const auto v = static_cast<std::uint8_t>(~(irq_mask_ & irq_latch_));
    irq_line_ = false;
    update_irq();
    return v;
  }
  std::uint8_t nmi_status() {
    const auto v = static_cast<std::uint8_t>(~(nmi_mask_ & nmi_data_));
    nmi_data_ = 0;
    cpu_.SetNonMaskableInterrupt(false);
    return v;
  }
  // The Model III's &F4 bit 6 holds the CPU (/WAIT) until the controller wants it: the boot ROM
  // writes it after every byte, so it reads one byte a 32 us MFM period (MAME's trs80m3 driver).
  void update_wait() {
    const bool hold = wait_enabled_ && !disk_drq_ && !disk_intrq_;
    cpu_.FlagW = hold;
    wait_on_ = hold;
  }
  void release_wait() {
    if (wait_on_) {
      cpu_.FlagW = false;
      wait_on_ = false;
    }
  }
  void disk_data_request(bool on) {
    disk_drq_ = on;
    if (on) {
      release_wait();
    }
  }
  void disk_interrupt(bool on) {
    disk_intrq_ = on;
    if (on) {
      release_wait();
    }
    if (setup_.model_iii()) {
      if (on && (nmi_mask_ & 0x80) != 0) {
        nmi_data_ = static_cast<std::uint8_t>(nmi_data_ | 0x80);
        cpu_.SetNonMaskableInterrupt(true);
      }
      return;
    }
    if (on) {
      irq_latch_ = static_cast<std::uint8_t>(irq_latch_ | 0x40);
    } else {
      irq_latch_ = static_cast<std::uint8_t>(irq_latch_ & ~0x40);
    }
    update_irq();
  }

  void service_tape(std::int64_t t) {
    while (tape_next_ != kNever && tape_next_ <= t) {
      const auto at = tape_next_;
      const bool level = deck_.ear_bit(at);
      tape_edge(level);
      if (!deck_.playing()) {
        tape_next_ = kNever;
        return;
      }
      const auto next = deck_.cycles_to_next_edge(at);
      tape_next_ = next < 0 ? kNever : at + std::max<std::int64_t>(1, next);
    }
  }
  void schedule_tape() {
    if (!deck_.playing()) {
      tape_next_ = kNever;
      return;
    }
    const auto next = deck_.cycles_to_next_edge(now());
    tape_next_ = next < 0 ? kNever : now() + std::max<std::int64_t>(1, next);
  }
  void tape_edge(bool level) {
    if (level == tape_level_) {
      return;
    }
    if (!level) {
      // A falling edge: the Model I's input latch (bit 7 of port &FF) sets; the Model III's fast
      // cassette raises its falling-edge interrupt and clears its data bit. The input detector holds the
      // SR latch's set input active for the audio pulse (Technical Reference Handbook, Figure 12), so the
      // ROM's short OUTSIG* reset cannot clear it until that pulse has ended. A CASSOUT pulse is the two
      // equal phases of 01D9's high and low run, and the recorded signal keeps the high one. The pulse is
      // measured in tape T-states, so accelerated loading sees the same hold.
      tape_latch_ = true;
      const auto at = deck_.elapsed_tstates();
      const auto width = tape_pulse_start_ > 0 && at > tape_pulse_start_ ? at - tape_pulse_start_ : 0;
      tape_latch_until_ = at + 2 * width;
      if (setup_.model_iii()) {
        cass_data_ = 0;
        raise_irq(0x02);
      }
    } else {
      tape_pulse_start_ = deck_.elapsed_tstates();
      if (setup_.model_iii()) {
        cass_data_ = 0x01;
        raise_irq(0x01);
      }
    }
    tape_level_ = level;
  }
  void tape_motor(bool on) {
    if (on == motor_) {
      return;
    }
    motor_ = on;
    if (auto_tape_ && deck_.loaded()) {
      if (on && !deck_.playing() && !deck_.recording()) {
        deck_.play();
      } else if (!on && deck_.playing()) {
        deck_.stop(false);
      }
    }
    schedule_tape();
  }

  // ---- the cassette port ----

  std::uint8_t port_ff_read_model1() {
    service_tape(now());
    std::uint8_t v = 0x3F;
    if ((port_ff_ & 0x08) == 0) {
      v = static_cast<std::uint8_t>(v | 0x40);
    }
    if (tape_latch_) {
      v = static_cast<std::uint8_t>(v | 0x80);
    }
    return v;
  }
  void port_ff_write_model1(std::uint8_t v) {
    port_ff_ = v;
    // While the detector's pulse is still on the input its set holds the latch (see tape_edge).
    if (!deck_.playing() || deck_.elapsed_tstates() >= tape_latch_until_) {
      tape_latch_ = false;
    }
    tape_motor((v & 0x04) != 0);
    wide_ = (v & 0x08) != 0;
    if (!motor_) {
      set_speaker(static_cast<int>(v & 0x03));
    }
    if (deck_.recording()) {
      deck_.record_level((v & 0x03) == 0x01, now());
    }
  }
  std::uint8_t port_ff_read_model3() {
    service_tape(now());
    irq_latch_ = static_cast<std::uint8_t>(irq_latch_ & ~0x03);
    update_irq();
    return static_cast<std::uint8_t>(port_ec_ | (cass_data_ & 0x81));
  }
  void port_ff_write_model3(std::uint8_t v) {
    port_ff_ = v;
    cass_data_ = static_cast<std::uint8_t>(cass_data_ & ~0x80);
    if (!motor_) {
      set_speaker(static_cast<int>(v & 0x03));
    }
    if (deck_.recording()) {
      deck_.record_level((v & 0x03) == 0x01, now());
    }
  }
  void port_ec_write(std::uint8_t v) {
    port_ec_ = static_cast<std::uint8_t>(v & 0x7E);
    wide_ = (v & 0x04) != 0;
    tape_motor((v & 0x02) != 0);
    if (!motor_) {
      set_speaker(static_cast<int>(port_ff_ & 0x03));
    }
  }
  void set_speaker(int value) {
    const int level = value == 1 ? volume_ : value == 2 ? -volume_ : 0;
    if (level != speaker_level_) {
      const auto t = static_cast<std::uint32_t>(std::max<std::int64_t>(cpu_.TotalExecutedCycles, 0));
      synth_.add_delta(t, level - speaker_level_, level - speaker_level_);
      speaker_level_ = level;
    }
  }

  // ---- the printer ----

  std::uint8_t printer_status() const { return printer_fitted_ ? 0x7F : 0xFF; }
  void printer_write(std::uint8_t v) {
    printer_data_ = v;
    if (printer_fitted_ && printed_.size() < kPrintedRoom) {
      printed_.push_back(v);
    }
  }
  [[nodiscard]] std::span<const std::uint8_t> printed() const override { return printed_; }

  // ---- loader acceleration ----
  //
  // The ROM's polling loops are recognised by their bytes (the Level I, Level II and Model III ROMs
  // all have them; another ROM's copy is found where it is):
  //   slow: IN A,(&FF) : RLA : JR NC,back                                  (27 T-states a pass)
  //   M3:   IN A,(&FF) : RLA : JR C,on : CALL BREAK-check : JR Z,back      (81 T-states a pass)
  // The passes before the next edge are made at once: R steps as it would, the tape moves on, and the
  // loop meets the edge itself, so every bit is still read from the signal with its own timing.
  static constexpr int kSlowPass = 27, kFastPass = 81, kSlowMargin = 2, kFastMargin = 1;

  void find_tape_loops() {
    const auto& b = setup_.rom;
    for (std::size_t i = 0; i + 4 < b.size(); ++i) {
      if (b[i] == 0xDB && b[i + 1] == 0xFF && b[i + 2] == 0x17 && b[i + 3] == 0x30 && b[i + 4] == 0xFB) {
        slow_loop_ = static_cast<int>(i);
      }
      if (b[i] == 0xDB && b[i + 1] == 0xFF && b[i + 2] == 0x17 && b[i + 3] == 0x38 && b[i + 4] == 0x08) {
        fast_loop_ = static_cast<int>(i);
      }
    }
    // The read routine's two fixed delays (LD B,n : DJNZ here): they time the sample after the
    // signal edge, so the tape is moved through them and the loop's passes accounted for.
    for (const int centre : {slow_loop_, fast_loop_}) {
      if (centre < 0) {
        continue;
      }
      for (int i = std::max(0, centre - 0x20); i + 1 < std::min<int>(static_cast<int>(b.size()), centre + 0x40); ++i) {
        if (b[static_cast<std::size_t>(i)] == 0x10 && b[static_cast<std::size_t>(i) + 1] == 0xFE) {
          delay_loops_.push_back(i);
        }
      }
    }
  }
  // The tape moved on `cycles` at once, each edge in that time taken as it would be.
  void warp_tape(std::int64_t cycles) {
    const auto t = now();
    while (cycles > 0) {
      const auto to_edge = deck_.cycles_to_next_edge(t);
      if (to_edge < 0) {
        deck_.advance(t, cycles);
        return;
      }
      if (to_edge > cycles) {
        deck_.advance(t, cycles);
        return;
      }
      deck_.advance(t, to_edge);
      const bool level = deck_.ear_bit(t);
      tape_edge(level);
      cycles -= to_edge;
    }
  }
  void accelerate_delay(std::uint16_t a) {
    if (!accelerate_ || !deck_.playing()) {
      return;
    }
    if (std::find(delay_loops_.begin(), delay_loops_.end(), static_cast<int>(a)) == delay_loops_.end()) {
      return;
    }
    int b = cpu_.Regs[Cpu::B];
    if (b == 0) {
      b = 256;
    }
    if (b <= 1) {
      return;
    }
    const int passes = b - 1;
    warp_tape(static_cast<std::int64_t>(passes) * 13);
    step_r(passes);
    cpu_.Regs[Cpu::B] = 1;
    schedule_tape();
  }
  void step_r(int m1s) {
    auto& r = cpu_.Regs[Cpu::R];
    r = static_cast<std::uint16_t>((r & 0x80) | ((r + m1s) & 0x7F));
  }
  void accelerate(std::uint16_t a) {
    if (!accelerate_ || !deck_.playing()) {
      return;
    }
    service_tape(now());
    const auto t = now();
    const auto to_edge = deck_.cycles_to_next_edge(t);
    if (to_edge < 0) {
      return;
    }
    if (a == slow_loop_) {
      if (tape_latch_) {
        return;  // the loop's next read sees the edge and leaves
      }
      auto passes = to_edge / kSlowPass - kSlowMargin;
      passes = std::min<std::int64_t>(passes, 200'000);
      if (passes <= 0) {
        return;
      }
      step_r(static_cast<int>(passes) * 3);
      deck_.advance(t, passes * kSlowPass);
      ++accelerated_;
    } else if (a == fast_loop_ && setup_.model_iii()) {
      if ((cass_data_ & 0x80) != 0) {
        return;
      }
      auto passes = to_edge / kFastPass - kFastMargin;
      passes = std::min<std::int64_t>(passes, 200'000);
      if (passes <= 0) {
        return;
      }
      step_r(static_cast<int>(passes) * 7);
      deck_.advance(t, passes * kFastPass);
      ++accelerated_;
    } else {
      return;
    }
    schedule_tape();
  }
  void on_exec_fetch(std::uint16_t a) {
    if (!accelerate_) {
      return;
    }
    if (a == slow_loop_ || (setup_.model_iii() && a == fast_loop_)) {
      accelerate(a);
    } else {
      accelerate_delay(a);
    }
  }

  // ---- the keyboard ----

  struct Contact {
    std::size_t index = 0;
    std::uint8_t row = 0, bit = 0, row2 = 0xFF, bit2 = 0;
  };
  void read_controls(const InputFrame& input) {
    matrix_.fill(0);
    for (const auto& c : contacts_) {
      if (input.pressed(c.index)) {
        matrix_[c.row] = static_cast<std::uint8_t>(matrix_[c.row] | (1u << c.bit));
        if (c.row2 != 0xFF) {
          matrix_[c.row2] = static_cast<std::uint8_t>(matrix_[c.row2] | (1u << c.bit2));
        }
      }
    }
  }
  std::uint8_t keyboard_read(std::uint8_t address) {
    polled_ = true;
    std::uint8_t v = 0;
    for (std::size_t row = 0; row < 8; ++row) {
      if ((address & (1u << row)) != 0) {
        v = static_cast<std::uint8_t>(v | matrix_[row]);
      }
    }
    return v;
  }

  // ---- power and reset ----

  void power_on() {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    video_ram_.fill(0);
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    reset_machine();
  }
  void reset_machine() {
    cpu_.ResetLine();
    irq_latch_ = 0;
    irq_mask_ = 0;
    irq_line_ = false;
    nmi_mask_ = 0;
    nmi_data_ = 0;
    port_ec_ = 0;
    port_ff_ = 0;
    tape_latch_ = false;
    tape_pulse_start_ = 0;
    tape_latch_until_ = 0;
    cass_data_ = 0;
    tape_level_ = false;
    motor_ = false;
    wait_enabled_ = wait_on_ = disk_drq_ = disk_intrq_ = false;
    cpu_.FlagW = false;
    speaker_level_ = 0;
    wide_ = false;
    rtc_next_ = now() + rtc_interval_;
    if (disk_) {
      disk_->reset(now());
    }
    deck_.stop(false);
    tape_next_ = kNever;
    update_irq();
  }

  // ---- media: the tape deck ----

  struct TapeLink final : devices::TapeHost {
    Trs80* m = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return m->now(); }
  };
  TapeLink tape_link_ = [this] {
    TapeLink l;
    l.m = this;
    return l;
  }();
  devices::TapeDeck deck_{tape_link_, setup_.model_iii()
                                          ? static_cast<double>(kModelIIICpuHz) / 3'500'000.0
                                          : kModelICpuHzExact / 3'500'000.0};

  void tape_button(int b) {
    switch (b) {
    case 0:
      deck_.play();
      break;
    case 1:
      deck_.stop(false);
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
    schedule_tape();
  }
  void load_tape() {
    in_deck_ = tapes_.current();
    const auto* e = tapes_.current_entry();
    deck_.eject();
    if (e != nullptr) {
      deck_.load(e->value);
    }
    if (motor_ && auto_tape_ && deck_.loaded()) {
      deck_.play();
    }
    tape_level_ = deck_.ear_bit(now());
    schedule_tape();
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] bool disk_slot(std::size_t slot) const {
    return disk_ && slot >= disk_slot_ && slot < media_slots_.size();
  }
  void load_drive(int d) {
    in_drive_[static_cast<std::size_t>(d)] = disks_[static_cast<std::size_t>(d)].current();
    const auto* e = disks_[static_cast<std::size_t>(d)].current_entry();
    disk_->drive(d).disk = e != nullptr ? e->value : nullptr;
  }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (disk_slot(slot)) {
      devices::FluxDisk flux;
      try {
        flux = trs80::load_trs80_disk(image, name);
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto d = slot - disk_slot_;
      const auto index =
          disks_[d].add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
      if (!disks_[d].current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot == program_slot_) {
      if (!valid_cmd(image)) {
        throw std::runtime_error(name + " is not a TRS-80 /CMD program");
      }
      const auto index = programs_.add(std::move(name), hash, std::move(image));
      if (!programs_.current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("no such slot on this TRS-80");
    }
    std::vector<devices::TapeBlock> blocks;
    bool fast = false;
    try {
      const bool cas =
          name.size() >= 4 && (name.ends_with(".cas") || name.ends_with(".CAS")) && trs80::is_trs80_cas(image, fast);
      blocks = cas ? trs80::read_trs80_cas(image) : devices::read_tape(image);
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
    if (disk_slot(slot)) {
      disk_->catch_up(now());
      const auto d = slot - disk_slot_;
      disks_[d].set_current(index);
      load_drive(static_cast<int>(d));
      return;
    }
    if (slot == program_slot_) {
      programs_.set_current(index);
      load_program();
      return;
    }
    if (slot == tape_slot_) {
      tapes_.set_current(index);
      load_tape();
    }
  }

  void remove(std::size_t slot, std::size_t index) override {
    if (disk_slot(slot)) {
      auto& q = disks_[slot - disk_slot_];
      if (q.current() == index) {
        select(slot, std::nullopt);
      }
      q.remove(index);
      in_drive_[slot - disk_slot_] = q.current();
      return;
    }
    if (slot == program_slot_) {
      if (programs_.current() == index) {
        select(slot, std::nullopt);
      }
      programs_.remove(index);
      return;
    }
    if (slot == tape_slot_) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
      in_deck_ = tapes_.current();
    }
  }

  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - disk_slot_].names();
    }
    if (slot == program_slot_) {
      return programs_.names();
    }
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - disk_slot_].current();
    }
    if (slot == program_slot_) {
      return programs_.current();
    }
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
    tape_level_ = deck_.ear_bit(now());
    schedule_tape();
    return true;
  }
  [[nodiscard]] std::optional<std::size_t> position(std::size_t slot) const override {
    return slot == tape_slot_ && deck_.loaded()
               ? std::optional<std::size_t>(static_cast<std::size_t>(deck_.current_block()))
               : std::nullopt;
  }
  [[nodiscard]] std::optional<bool> write_protected(std::size_t slot) const override {
    const auto* e = disk_slot(slot) ? disks_[slot - disk_slot_].current_entry() : nullptr;
    return e != nullptr ? std::optional<bool>(e->value->write_protected) : std::nullopt;
  }
  bool set_write_protected(std::size_t slot, bool on) override {
    const auto* e = disk_slot(slot) ? disks_[slot - disk_slot_].current_entry() : nullptr;
    if (e == nullptr) {
      return false;
    }
    e->value->write_protected = on;
    return true;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (disk_slot(slot)) {
      const auto& q = disks_[slot - disk_slot_];
      if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      auto out = trs80::disk_from_flux(*q.entries()[index].value, q.entries()[index].name);
      if (out.image.empty()) {
        return std::nullopt;
      }
      return Written{std::move(out.image), std::move(out.extension)};
    }
    if (slot != tape_slot_ || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
  }

  // ---- the /CMD quickload ----

  // A /CMD file's loader records: 01 loads a block (its length includes the address; a length of
  // two is a full 256 bytes), 02 sets the transfer address, and every other code is a comment the
  // loader skips (the Model 4 technical reference, "File Loader").
  static bool valid_cmd(std::span<const std::uint8_t> data) {
    std::size_t pos = 0;
    bool loads = false;
    while (pos + 2 <= data.size()) {
      const int type = data[pos];
      const int length = data[pos + 1];
      pos += 2;
      if (pos + static_cast<std::size_t>(length) > data.size()) {
        return false;
      }
      if (type == 0x02) {
        return loads && pos + 2 <= data.size();
      }
      if (type == 0x01) {
        if (length < 2 || pos + 2 > data.size()) {
          return false;
        }
        const int block = length == 2 ? 256 : length - 2;
        if (pos + 2 + static_cast<std::size_t>(block) > data.size()) {
          return false;
        }
        loads = true;
        pos += 2 + static_cast<std::size_t>(block);
        continue;
      }
      pos += static_cast<std::size_t>(length);
    }
    return loads && pos == data.size();
  }
  bool apply_cmd(std::span<const std::uint8_t> data) {
    std::size_t pos = 0;
    while (pos + 2 <= data.size()) {
      const int type = data[pos];
      int length = data[pos + 1];
      pos += 2;
      if (pos + static_cast<std::size_t>(length) > data.size()) {
        return false;
      }
      if (type == 0x01) {
        if (length < 2) {
          return false;
        }
        const int address = data[pos] | (data[pos + 1] << 8);
        length -= 2;
        pos += 2;
        const int block = length == 0 ? 256 : length;
        if (pos + static_cast<std::size_t>(block) > data.size() || address < 0x4000 ||
            static_cast<std::size_t>(address - 0x4000) + static_cast<std::size_t>(block) > ram_.size()) {
          return false;
        }
        for (int i = 0; i < block; ++i) {
          ram_[static_cast<std::size_t>(address - 0x4000) + static_cast<std::size_t>(i)] =
              data[pos + static_cast<std::size_t>(i)];
        }
        pos += static_cast<std::size_t>(block);
      } else if (type == 0x02) {
        if (length < 2 || pos + 2 > data.size()) {
          return false;
        }
        const auto address = static_cast<std::uint16_t>(data[pos] | (data[pos + 1] << 8));
        cpu_.set_reg16(Cpu::PCl, Cpu::PCh, address);
        return true;
      } else {
        pos += static_cast<std::size_t>(length);  // a comment record
      }
    }
    return true;
  }
  void load_program() {
    in_program_ = programs_.current();
    if (const auto* e = programs_.current_entry()) {
      if (!apply_cmd(e->value)) {
        throw std::runtime_error(e->name + " is not a /CMD this machine can load");
      }
    }
  }

  // ---- TapeDeckStatus ----

  [[nodiscard]] std::size_t media_slot() const override { return tape_slot_; }
  [[nodiscard]] bool loaded() const override { return deck_.loaded(); }
  [[nodiscard]] bool playing() const override { return deck_.playing(); }
  [[nodiscard]] bool tape_recording() const override { return deck_.recording(); }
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
  [[nodiscard]] std::optional<BlankTape> blank_tape() const override {
    return BlankTape{devices::write_csw({}), "csw"};
  }

  // ---- DriveLight, DriveActivity, DiskInfo ----

  [[nodiscard]] bool light_on() const override { return deck_.playing() || (disk_ && disk_->busy()); }
  [[nodiscard]] std::string light_label() const override { return disk_ && disk_->busy() ? "Disk" : "Tape"; }
  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (!disk_) {
      return out;
    }
    for (int d = 0; d < disk_->drive_count(); ++d) {
      const auto& drive = disk_->drive(d);
      DriveActivity::Drive a;
      a.kind = "5.25inch";
      a.motor = drive.motor_on;
      a.disk = drive.disk != nullptr;
      a.steps = drive.steps_taken;
      a.step_ms = 12;
      out.push_back(a);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return disk_ ? disk_->drive_count() : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    if (!disk_) {
      return {};
    }
    const auto& d = disk_->drive(drive);
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (!disk_) {
      return std::nullopt;
    }
    const auto d = static_cast<std::size_t>(drive & 1);
    const devices::FluxDisk* disk = disk_->drive(drive).disk.get();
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
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return trs80::keyboard_rows(setup_.model_iii());
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"trs80"}; }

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
            {"IFF2", c.IFF2() ? 1u : 0u, 1}};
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
    auto d = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek_fn());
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
        trace_sink_({devices::z80_trace_disassembly(pc, peek_fn()), devices::z80_trace_registers(cpu_)});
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
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek_fn() const {
    return [this](std::uint16_t a) { return peek(a); };
  }

  // ---- MemoryDomains ----

  struct SystemBusDomain final : MemoryDomain {
    Trs80* m = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t a) const override {
      return m->peek(static_cast<std::uint16_t>(a));
    }
    void poke(std::uint64_t a, std::uint8_t v) override {
      const auto address = static_cast<std::uint16_t>(a);
      if (address >= 0x4000) {
        const auto offset = static_cast<std::size_t>(address - 0x4000);
        if (offset < m->ram_.size()) {
          m->ram_[offset] = v;
        }
      } else if (address >= 0x3C00 && address < 0x4000) {
        m->video_ram_[address - 0x3C00] = v;
      }
    }
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      video_domain_.rebind(video_ram_);
      rom_domain_.rebind(setup_.rom);
      chargen_domain_.rebind(setup_.chargen);
      bus_domain_.m = this;
      domain_ptrs_ = {&ram_domain_, &bus_domain_, &video_domain_, &rom_domain_, &chargen_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- state ----

  void sync_state(StateArchive& ar) override {
    ar.section("trs80", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 2, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("rtc_next", rtc_next_);
        ar.sync("irq_latch", irq_latch_);
        ar.sync("irq_mask", irq_mask_);
        ar.sync("irq_line", irq_line_);
        ar.sync("nmi_mask", nmi_mask_);
        ar.sync("nmi_data", nmi_data_);
        ar.sync("port_ff", port_ff_);
        ar.sync("port_ec", port_ec_);
        ar.sync("tape_latch", tape_latch_);
        if (ar.section_version() >= 2) {
          ar.sync("tape_pulse_start", tape_pulse_start_);
          ar.sync("tape_latch_until", tape_latch_until_);
        }
        ar.sync("tape_level", tape_level_);
        ar.sync("cass_data", cass_data_);
        ar.sync("tape_next", tape_next_);
        ar.sync("motor", motor_);
        ar.sync("wait_enabled", wait_enabled_);
        ar.sync("disk_drq", disk_drq_);
        ar.sync("disk_intrq", disk_intrq_);
        ar.sync("wide", wide_);
        ar.sync("speaker_level", speaker_level_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("video_ram", std::span(video_ram_));
        ar.sync_array("ram", std::span(ram_));
      });
      ar.section("cpu", 1, [&] { cpu_.sync_state(ar); });
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "trs80/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      ar.section("programs", 1, [&] {
        programs_.sync_state(ar, "trs80/program");
        if (ar.is_reading() && programs_.current() != in_program_) {
          load_program();
        }
      });
      if (disk_) {
        ar.section("disks", 1, [&] {
          disk_->sync_state(ar);
          for (std::size_t d = 0; d < 2; ++d) {
            disks_[d].sync_state(ar, "trs80/disk" + std::to_string(d));
            if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
              load_drive(static_cast<int>(d));
            }
            for (auto& e : disks_[d].entries()) {
              e.value->sync_writes(ar);
            }
          }
        });
      }
      synth_.sync_state(ar);
    });
    if (ar.is_reading()) {
      schedule_tape();
      update_irq();
    }
  }

  // ---- the machine ----

  Setup setup_;
  Cpu cpu_;
  Video video_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 0x400> video_ram_{};
  std::array<std::uint8_t, 8> matrix_{};
  std::vector<Contact> contacts_;
  ControllerDefinition controller_def_;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;

  devices::StereoSynth synth_;
  std::span<const std::int16_t> audio_;
  int volume_ = 4200;
  int speaker_level_ = 0;
  std::vector<std::uint32_t> screen_;   // the screen as the video circuit draws it
  std::vector<std::uint32_t> picture_;  // and framed in its border (video())
  bool wide_ = false;

  std::int64_t frame_base_ = 0;
  std::int64_t rtc_next_ = 0;
  std::int64_t rtc_interval_ = 44'352;
  std::uint8_t irq_latch_ = 0, irq_mask_ = 0;
  bool irq_line_ = false;
  std::uint8_t nmi_mask_ = 0, nmi_data_ = 0;
  std::uint8_t port_ff_ = 0, port_ec_ = 0;
  bool tape_latch_ = false, tape_level_ = false;
  std::int64_t tape_pulse_start_ = 0, tape_latch_until_ = 0;
  std::uint8_t cass_data_ = 0;
  std::int64_t tape_next_ = kNever;
  bool motor_ = false;
  bool wait_enabled_ = false, wait_on_ = false, disk_drq_ = false, disk_intrq_ = false;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  bool accelerate_ = true, auto_tape_ = true;
  int slow_loop_ = -1, fast_loop_ = -1;
  std::vector<int> delay_loops_;
  std::uint64_t accelerated_ = 0;  // not state: for tests
  FrameCounters counters_;

  // media
  std::size_t tape_slot_ = 0, program_slot_ = 1, disk_slot_ = 2;
  std::vector<MediaSlot> media_slots_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  MediaQueue<std::vector<std::uint8_t>> programs_;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  std::optional<std::size_t> in_deck_, in_program_;
  std::unique_ptr<Disk> disk_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  // the printer (output only)
  bool printer_fitted_ = false;
  std::uint8_t printer_data_ = 0;
  std::vector<std::uint8_t> printed_;
  static constexpr std::size_t kPrintedRoom = 32768;

  // debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain video_domain_{"Video RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  ByteSpanDomain chargen_domain_{"Character ROM", {}, false};
  SystemBusDomain bus_domain_;
  std::vector<MemoryDomain*> domain_ptrs_;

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
    case ServiceId::Printer:
      return printer_fitted_ ? static_cast<emu::Printer*>(this) : nullptr;
    case ServiceId::DriveActivity:
      return disk_ ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return disk_ ? static_cast<DiskInfo*>(this) : nullptr;
    default:
      return nullptr;
    }
  }
};

std::uint8_t Link::FetchMemory(std::uint16_t a) { return m->read(a); }
std::uint8_t Link::ReadMemory(std::uint16_t a) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, false);
  }
  return m->read(a);
}
void Link::WriteMemory(std::uint16_t a, std::uint8_t v) {
  if (m->ram_access_hook_) [[unlikely]] {
    m->ram_access_hook_(a, true);
  }
  m->write(a, v);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return m->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t v) { m->out(port, v); }
void Link::OnExecFetch(std::uint16_t a) { m->on_exec_fetch(a); }

class Trs80Factory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "TRS-80 ");
    presets.push_back(
        {"model1-ei",
         "TRS-80 Model I with the Expansion Interface",
         "The Level II Model I with the Expansion Interface and its disk drives.",
         {{"model", emu::SettingValue(std::string("LevelII"))}, {"expansion_interface", emu::SettingValue(true)}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"trs80",
                                "TRS80",
                                "TRS-80",
                                "TRS-80",
                                "Vitrine contributors",
                                "The TRS-80 Model I (Level I and Level II, with or without the Expansion "
                                "Interface) and Model III: BASIC, cassette and disks.",
                                "Tandy", 1977};
    return kInfo;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"trs80.level1",
         "TRS-80 Model I Level I BASIC ROM (4K)",
         false,
         {{"20d75478fbf42214381e05b14f57072f3970f765", 4096, "trs80_level1.rom", S::Ideal}}},
        {"trs80.l2a",
         "TRS-80 Model I Level II BASIC ROM A (4K, Z1)",
         false,
         {{"e8f8f6a4460a6f6755873580be6ff70cebe14969", 4096, "trs80l2_rom-a.z1", S::Ideal},
          {"0e63fc11e207bfd5288118be5d263e7428cc128b", 4096, "trs80l2_rom-a_alt.z1 (R/S L2)", S::Acceptable}}},
        {"trs80.l2b",
         "TRS-80 Model I Level II BASIC ROM B (4K, Z2)",
         false,
         {{"43c538ca77623af6417474ca5b95fb94205500c1", 4096, "trs80l2_rom-b.z2", S::Ideal},
          {"2a38e0a248f6619d38f1a108eea7b95761cf2aee", 4096, "trs80l2_rom-b_alt.z2 (R/S L2)", S::Acceptable}}},
        {"trs80.l2c",
         "TRS-80 Model I Level II BASIC ROM C (4K, Z3)",
         false,
         {{"1e1abcfb5b02d4567cf6a81ffc35318723442369", 4096, "trs80l2_rom-c.z3", S::Ideal},
          {"6279f6a68f927ea8628458b278616736f0b3c339", 4096, "trs80l2_rom-c_alt.z3 (R/S L2)", S::Acceptable}}},
        {"trs80.chargen",
         "TRS-80 Model I character generator (1K, MCM6670P Z29)",
         false,
         {{"0d2cd4197d54e2e872b515bbfdaa98efe502eda7", 1024, "trs80l2_mcm6670p.z29", S::Ideal}}},
        {"trs80.m3a",
         "TRS-80 Model III Level II BASIC ROM A (8K, U104)",
         false,
         {{"257cea6b9b46912d4681251019ec2b84f1b95fc8", 8192, "trs80m3_8041364.u104", S::Ideal}}},
        {"trs80.m3b",
         "TRS-80 Model III Level II BASIC ROM B (4K, U105)",
         false,
         {{"ec0a19d4b72f71e51965de63250009c3c4e4cab3", 4096, "trs80m3_8040332.u105", S::Ideal}}},
        {"trs80.m3c",
         "TRS-80 Model III Level II BASIC ROM C (2K, U106)",
         false,
         {{"6f395bba822d39d3cd2b73c8ea25aab4c4c26da7", 2048, "trs80m3_8040316c.u106 (rev C)", S::Ideal},
          {"297dca756a9d3c6fd13e0fa6f93d172ff795b520", 2048, "trs80m3_8040316b.u106 (rev B)", S::Acceptable},
          {"bef621e5ae2a8c1f9e7f6325b7841f5ab8ab7e6a", 2048, "trs80m3_276a.u106 (Network III v2)",
           S::Acceptable}}},
        {"trs80.m3chargen",
         "TRS-80 Model III character generator (2K, U36)",
         false,
         {{"c52ee41439bd5e57c3b113ebfd61c951e2af4446", 2048, "trs80m3_8044316a.u36", S::Ideal}}},
        {"trs80.m3l1",
         "TRS-80 Model III Level I BASIC ROM (4K, U104)",
         false,
         {{"f823ab6ceb102588d27e5f5c751e31175289291c", 4096, "trs80m3_8040032.u104", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Trs80>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key @", "2"},
        {"Key Colon", "-"},
        {"Key Semicolon", ";"},
        {"Key Comma", ","},
        {"Key Minus", "="},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Enter", "Return"},
        {"Key Clear", "Home"},
        {"Key Break", "End"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Left", "Left, Backspace"},
        {"Key Right", "Right"},
        {"Key Space", "Space"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Underscore", "\\"},
    };
    for (char c = '0'; c <= '9'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    for (char c = 'A'; c <= 'Z'; ++c) {
      b[std::string("Key ") + c] = std::string(1, c);
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& trs80_factory() {
  static const Trs80Factory factory;
  return factory;
}

} // namespace vitrine::cores