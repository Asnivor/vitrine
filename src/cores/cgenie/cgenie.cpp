// SPDX-License-Identifier: GPL-2.0-or-later
// copyright-holders:Dirk Best
// Derived from: MAME @ db241df3f0 src/mame/eaca/cgenie.cpp (the memory map, the I/O ports and control register,
//               the keyboard scan, the display and palette rules), src/mame/bus/cgenie/expansion/
//               floppy.cpp and floppy.h (the EG2013's map, drive latch and timer) and
//               src/devices/bus/cgenie/parallel/joystick.cpp (the joysticks on the AY's ports)
//               src/mame/bus/cgenie/parallel/cgprn.cpp (the EG2012 printer's AY port mapping)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
// The EACA Colour Genie EG2000, written from MAME's cgenie driver (GPL-2.0-or-later, Dirk Best; see
// docs/cgenie.md) and the machine's 1982 manuals' descriptions of its layout: a Z80 at 2.2168 MHz
// (17.73447 MHz / 8), 16K of ROM, 16K or 32K of RAM from &4000, the 1K colour RAM at &F000, the 1K
// font RAM at &F400, the scanned keyboard at &F800, a HD6845S driving a 40-column text display or a
// 160 x 96 four-colour graphics one, an AY-3-8910 at &F8/&F9 (its ports carry the joysticks and
// the EG2012 parallel printer), the
// cassette and control port at &FF, and the EG2013 disk controller at &C000 and &FFE0-&FFEF.

#include "cores/cgenie/cgenie.h"

#include "common/hash.h"
#include "cores/cgenie/disk.h"
#include "cores/cgenie/keyboard.h"
#include "cores/cgenie/tape.h"
#include "cores/cgenie/video.h"
#include "cores/shared/parallel_printer.h"
#include "devices/cpu/z80/z80.h"
#include "devices/cpu/z80/z80_trace.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/synth/band_limited_synth.h"
#include "devices/storage/floppy/analysis/disk_info.h"
#include "devices/storage/floppy/formats/disk_formats.h"
#include "devices/storage/floppy/formats/flux/flux_tools.h"
#include "devices/storage/tape/deck/tape_deck.h"
#include "devices/storage/tape/formats/tape_formats.h"
#include "devices/video/crt_monitor/crt_monitor.h"
#include "devices/video/crtc6845/crtc6845.h"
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

// ---- clocks ----
// The 17.73447 MHz crystal: the Z80 at /8 (2.21680875 MHz), the 6845 at /16 (one character of 8
// dots every two CPU T-states), and the screen at /2 (8.867235 MHz): 71 characters of 8 dots a line,
// 312 lines a frame, so 142 CPU T-states a line and 44,304 a frame (50.036 Hz).
constexpr std::int64_t kCrystalHz = 17'734'470;
constexpr std::int64_t kCpuHz = kCrystalHz / 8;
constexpr std::int64_t kPixelHz = kCrystalHz / 2;
constexpr int kLineDots = 568;
constexpr int kFrameLines = 312;
constexpr int kDotsPerTstate = 4;
constexpr int kLineTstates = kLineDots / kDotsPerTstate;
constexpr int kFrameCycles = kLineTstates * kFrameLines;
constexpr int kVisibleDots = 384;
constexpr int kVisibleLines = 256;
constexpr std::uint16_t kRamBase = 0x4000;
constexpr std::uint16_t kColourRamBase = 0xF000;
constexpr std::uint16_t kColourRamEnd = 0xF400;
constexpr std::uint16_t kFontRamBase = 0xF400;
constexpr std::uint16_t kFontRamEnd = 0xF800;
constexpr std::uint16_t kKeyboardBase = 0xF800;
constexpr std::uint16_t kKeyboardEnd = 0xFC00;
constexpr std::uint16_t kDiskRomBase = 0xC000;
constexpr std::uint16_t kDiskRomEnd = 0xE000;
constexpr std::uint16_t kIoBase = 0xFF00;
constexpr std::uint16_t kAyRegisterPort = 0xF8;
constexpr std::uint16_t kAyDataPort = 0xF9;
constexpr std::uint16_t kCrtcAddressPort = 0xFA;
constexpr std::uint16_t kCrtcDataPort = 0xFB;
constexpr std::uint16_t kControlPort = 0xFF;
constexpr std::uint8_t kCassetteInputBit = 0x01;
constexpr std::uint8_t kRs232IdleBits = 0x06;

enum class Model { Europe, NewZealand };

Model model_of(const std::string& value) { return value == "cgenienz" ? Model::NewZealand : Model::Europe; }

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model",
               "The machine: the Colour Genie EG2000 (the European ROM, 40 x 25 text) or the New Zealand "
               "model (its own BASIC, 40 x 24 on version 1).",
               "cgenie", {{"cgenie", "Colour Genie EG2000"}, {"cgenienz", "Colour Genie EG2000 (New Zealand)"}});
    s.add_enum("ram", "RAM", "16K as shipped, or the 32K expansion.", "16K", {{"16K", "16K"}, {"32K", "32K"}});
    s.add_enum("nz_rom", "New Zealand BASIC",
               "The New Zealand model's ROM: version 1 (40 x 24 text) or version 2 (40 x 25).", "v1",
               {{"v1", "Version 1"}, {"v2", "Version 2"}});
    s.add_bool("joysticks", "Joysticks",
               "The EG2013 joystick interface on the parallel port: two joysticks with their 12-key "
               "keypads, read through the AY's ports as MAME's joystick.cpp.",
               true);
    s.add_bool("printer", "Printer",
               "The EG2012 parallel printer on the AY's ports: register 14 holds its data and register 15 "
               "bit 0 is its strobe. What it prints is kept in a file. It takes the port that the joysticks use.",
               false);
    s.add_bool("disk_controller", "Disk controller",
               "The EG2013 disk controller: its 8K DOS ROM at &C000 and a WD2793 at &FFE0-&FFEF with "
               "5.25\" drives. Off, the machine is the cassette-only EG2000.",
               false);
    s.add_enum("disk_drives", "Disk drives", "The drives on the controller.", "2", {{"1", "One"}, {"2", "Two"}});
    s.add_bool("accelerate_loaders", "Accelerate loaders",
               "While the ROM's cassette routine waits for the signal's next edge, the tape is moved on to "
               "just before it. Every bit is still read from the signal, in a fraction of the time. Off, it "
               "loads in real time.",
               true);
    s.add_bool("auto_tape", "Auto-play tape",
               "The tape starts when the ROM's cassette reader first polls the signal, as a hand on the Play "
               "key at CLOAD's prompt would.",
               true);
    s.add_bool("wait_states", "Video wait states",
               "Hold the CPU for one T-state in every five while the video circuit fetches from RAM (MAME's "
               "TODO: the machine is otherwise too fast). Off, the CPU runs at the full 2.2168 MHz.",
               true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_int("volume", "Volume", "The AY-3-8910's output.", 70, 0, 100);
    return s;
  }();
  return schema;
}

struct Setup {
  Model model_ = Model::Europe;
  bool nz_v2_ = false;
  int ram_kb = 16;
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> fdc_rom_;
  bool disk = false;
  int drives = 2;
};

std::vector<std::uint8_t> require_firmware(const CoreCreateParams& params, const char* id, std::size_t bytes) {
  auto data = params.firmware ? params.firmware(id) : std::nullopt;
  if (!data.has_value() || data->size() != bytes) {
    throw std::runtime_error(std::string("The Colour Genie needs its firmware ") + id +
                             " (see the firmware manager): " + std::to_string(bytes) + " bytes expected.");
  }
  return std::move(*data);
}

Setup make_setup(const CoreCreateParams& params) {
  const auto& sync = params.sync_settings;
  Setup s;
  s.model_ = model_of(sync.get_string("model"));
  s.ram_kb = sync.get_string("ram") == "32K" ? 32 : 16;
  s.disk = sync.get_bool("disk_controller");
  s.drives = sync.get_string("disk_drives") == "1" ? 1 : 2;
  if (s.model_ == Model::NewZealand) {
    s.nz_v2_ = sync.get_string("nz_rom") == "v2";
    s.rom_ = require_firmware(params, s.nz_v2_ ? "cgenienz.rom2" : "cgenienz.rom1", 0x4000);
  } else {
    auto rom1 = require_firmware(params, "cgenie.rom1", 0x1000);
    auto rom2 = require_firmware(params, "cgenie.rom2", 0x1000);
    auto rom3 = require_firmware(params, "cgenie.rom3", 0x1000);
    auto rom4 = require_firmware(params, "cgenie.rom4", 0x1000);
    s.rom_.assign(kRamBase, 0xFF);
    std::copy(rom1.begin(), rom1.end(), s.rom_.begin());
    std::copy(rom2.begin(), rom2.end(), s.rom_.begin() + 0x1000);
    std::copy(rom3.begin(), rom3.end(), s.rom_.begin() + 0x2000);
    std::copy(rom4.begin(), rom4.end(), s.rom_.begin() + 0x3000);
  }
  // The German character ROM is an alternative set (its umlauts); MAME loads it first and the default
  // set over it, so the default is the ideal dump and the German one an acceptable substitute.
  s.font_ = require_firmware(params, "cgenie.font", 0x800);
  if (s.disk) {
    s.fdc_rom_ = require_firmware(params, "cgenie.fdc", 0x2000);
  }
  return s;
}

class Cgenie;

// The 6845's output pins: the machine does not wire HSYNC/VSYNC to an interrupt, so they are only
// counted (the display's frame is the machine's fixed 312-line one).
struct CrtcListener {
  Cgenie* machine = nullptr;
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on();
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  int crtc_split_address(int /*c4*/, int /*c9*/) { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }
};

using Crtc = devices::Crtc6845<CrtcListener>;

struct Link {
  Cgenie* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback() {}
};
using Cpu = devices::Z80<Link>;

class Cgenie final : public Core,
                     private MemoryDomains,
                     private MediaBay,
                     private OnScreenKeyboard,
                     private DriveLight,
                     private TapeDeckStatus,
                     private Debuggable,
                     private Disassembler,
                     private Tracer,
                     private ExecHooks,
                     private DriveActivity,
                     private DiskInfo {
  friend struct Link;
  friend struct CrtcListener;

public:
  explicit Cgenie(const CoreCreateParams& params)
      : setup_(make_setup(params)), cpu_(Link{this}),
        video_(setup_.model_ == Model::Europe ? cgenie::Video::Model::Europe : cgenie::Video::Model::NewZealand),
        controller_def_("Colour Genie Controller"), crtc_listener_{this}, crtc_(Crtc::Type::Type0, crtc_listener_),
        monitor_(monitor_profile()), synth_(2048),
        deck_(tape_link_,
              static_cast<double>(kCpuHz) / 3'500'000.0 * (params.sync_settings.get_bool("wait_states") ? 1.2 : 1.0)) {
    const auto& sync = params.sync_settings;
    ram_.assign(static_cast<std::size_t>(setup_.ram_kb) * 1024, 0);
    accelerate_ = sync.get_bool("accelerate_loaders");
    auto_tape_ = sync.get_bool("auto_tape");
    joysticks_ = sync.get_bool("joysticks");
    has_printer_ = sync.get_bool("printer");
    wait_states_ = sync.get_bool("wait_states");

    for (const auto& k : cgenie::keys()) {
      Contact c;
      c.index = controller_def_.add_button(k.control, "Keyboard");
      c.row = k.row;
      c.bit = k.bit;
      contacts_.push_back(c);
    }
    if (joysticks_) {
      for (int p = 0; p < 2; ++p) {
        Stick& s = sticks_[static_cast<std::size_t>(p)];
        const auto prefix = "P" + std::to_string(p + 1) + " ";
        const auto category = "Joystick " + std::to_string(p + 1);
        static const char* kDirections[] = {"Up", "Down", "Left", "Right", "Fire"};
        for (int b = 0; b < 5; ++b) {
          s.direction[static_cast<std::size_t>(b)] = controller_def_.add_button(prefix + kDirections[b], category);
        }
        static const char* kPadNames[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "#"};
        for (int k = 0; k < 12; ++k) {
          s.keypad[static_cast<std::size_t>(k)] =
              controller_def_.add_button(prefix + "Keypad " + kPadNames[k], category);
        }
      }
    }
    for (const char* t : {"Play Tape", "Stop Tape", "RTZ Tape", "Next Tape Block", "Prev Tape Block", "Record Tape"}) {
      tape_buttons_.push_back(controller_def_.add_button(t, "Tape"));
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    btn_power_ = controller_def_.add_button("Power", "Power");

    media_slots_.push_back({"tape", "Tape", {"cas", "wav", "csw"}});
    tape_slot_ = media_slots_.size() - 1;
    if (setup_.disk) {
      disk_ = std::make_unique<cgenie::Disk>(kCpuHz);
      disk_->set_drive_count(setup_.drives);
      disk_slot_ = media_slots_.size();
      media_slots_.push_back({"disk", "Drive A", devices::with_flux_extensions({"dsk", "img", "cgd", "td0"})});
      if (setup_.drives > 1) {
        media_slots_.push_back({"disk2", "Drive B", devices::with_flux_extensions({"dsk", "img", "cgd", "td0"})});
      }
    }

    ay_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    ay_.set_pan(devices::Ay3891x::Pan::Mono);
    ay_.init(static_cast<int>(kCpuHz), static_cast<int>(kCpuHz), kFrameCycles);
    ay_.port_a_input = [this] { return ay_port_a_read(); };
    ay_.port_b_input = [this] { return ay_port_b_read(); };
    synth_.set_rates(static_cast<double>(kCpuHz), kAudioSampleRate);

    screen_.assign(static_cast<std::size_t>(kVisibleDots) * kVisibleLines, 0xFF000000u);
    picture_width_ = monitor_.width();
    picture_height_ = monitor_.height() / 2;
    picture_.assign(static_cast<std::size_t>(picture_width_) * static_cast<std::size_t>(picture_height_), 0xFF000000u);
    find_tape_loops();
    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }
  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCrystalHz), static_cast<std::uint64_t>(8 * kFrameCycles)};
  }
  [[nodiscard]] VideoView video() const override {
    // The monitor draws two buffer rows a scanline (its field's lines and the interlace); the picture
    // handed out takes one, so the buffer is half the monitor's height and looks square in a PNG.
    return {
        picture_.data(), picture_width_, picture_height_, picture_width_, picture_width_, monitor_.virtual_height(), 1};
  }
  [[nodiscard]] AudioView audio() const override { return {audio_}; }

  void put_settings(const SettingsValues& s) override { ay_.set_volume(static_cast<int>(s.get_int("volume"))); }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    printer_.begin_frame();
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
    if (disk_ != nullptr) {
      disk_->catch_up(now());
      cpu_.FlagI = disk_->irq_asserted();
    }

    while (cpu_.TotalExecutedCycles < kFrameCycles) {
      tick_video();
      if (disk_ != nullptr) {
        cpu_.FlagI = disk_->irq_asserted();
      }
      if (reset_held_) {
        ++cpu_.TotalExecutedCycles;
        continue;
      }
      cpu_.ExecuteOne();
      if (disk_ != nullptr) {
        disk_->catch_up(now());
      }
      if (wait_states_ && ++wait_phase_ >= 5) {
        wait_phase_ = 0;
        ++cpu_.TotalExecutedCycles; // the video's fetch holds the CPU
        tick_video();
      }
    }
    cpu_.TotalExecutedCycles -= kFrameCycles;
    frame_base_ += kFrameCycles;
    if (disk_ != nullptr) {
      disk_->catch_up(now());
    }
    render_frame(flags.render_video);
    ay_.end_frame(synth_);
    audio_ = synth_.end_frame(static_cast<std::uint32_t>(kFrameCycles));
    if (!flags.render_audio) {
      audio_ = {};
    }
    ++counters_.frame;
    counters_.is_lag = !polled_;
    if (!polled_) {
      ++counters_.lag_count;
    }
    return {counters_.is_lag, static_cast<std::uint64_t>(kFrameCycles)};
  }

  // ---- the bus ----

  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (address < kRamBase) {
      return setup_.rom_[address];
    }
    if (address >= kRamBase && address < kRamBase + static_cast<int>(ram_.size())) {
      return ram_[static_cast<std::size_t>(address - kRamBase)];
    }
    if (address >= kColourRamBase && address < kColourRamEnd) {
      return static_cast<std::uint8_t>(colour_ram_[address - kColourRamBase] | 0xF0);
    }
    if (address >= kFontRamBase && address < kFontRamEnd) {
      return font_ram_[address - kFontRamBase];
    }
    if (address >= kKeyboardBase && address < kKeyboardEnd) {
      return keyboard_read(static_cast<std::uint8_t>(address & 0xFF));
    }
    if (disk_ != nullptr && address >= kDiskRomBase && address < kDiskRomEnd) {
      return setup_.fdc_rom_[address - kDiskRomBase];
    }
    if (disk_ != nullptr && address >= kIoBase) {
      std::uint8_t value = 0xFF;
      if (disk_->read(address, now(), value)) {
        cpu_.FlagI = disk_->irq_asserted();
        return value;
      }
    }
    return 0xFF;
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address < kRamBase) {
      return setup_.rom_[address];
    }
    if (address >= kRamBase && address < kRamBase + static_cast<int>(ram_.size())) {
      return ram_[static_cast<std::size_t>(address - kRamBase)];
    }
    if (address >= kColourRamBase && address < kColourRamEnd) {
      return static_cast<std::uint8_t>(colour_ram_[address - kColourRamBase] | 0xF0);
    }
    if (address >= kFontRamBase && address < kFontRamEnd) {
      return font_ram_[address - kFontRamBase];
    }
    if (address >= kKeyboardBase && address < kKeyboardEnd) {
      std::uint8_t value = 0;
      const auto keyboard_address = static_cast<std::uint8_t>(address & 0xFF);
      for (std::size_t row = 0; row < 8; ++row) {
        if ((keyboard_address & (1u << row)) != 0) {
          value = static_cast<std::uint8_t>(value | matrix_[row]);
        }
      }
      return value;
    }
    if (disk_ != nullptr && address >= kDiskRomBase && address < kDiskRomEnd) {
      return setup_.fdc_rom_[address - kDiskRomBase];
    }
    return 0xFF;
  }

  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kRamBase && address < kRamBase + static_cast<int>(ram_.size())) {
      ram_[static_cast<std::size_t>(address - kRamBase)] = value;
      return;
    }
    if (address >= kColourRamBase && address < kColourRamEnd) {
      colour_ram_[address - kColourRamBase] = static_cast<std::uint8_t>(value & 0x0F);
      return;
    }
    if (address >= kFontRamBase && address < kFontRamEnd) {
      font_ram_[address - kFontRamBase] = value;
      return;
    }
    if (address >= kKeyboardBase && address < kKeyboardEnd) {
      return;
    }
    if (disk_ != nullptr && address >= kIoBase) {
      if (disk_->write(address, value, now())) {
        cpu_.FlagI = disk_->irq_asserted();
      }
    }
  }

  [[nodiscard]] std::uint8_t in(std::uint16_t port) {
    switch (static_cast<std::uint8_t>(port)) {
    case kAyDataPort:
      return static_cast<std::uint8_t>(ay_.read());
    case kControlPort:
      return control_read();
    default:
      return 0xFF;
    }
  }

  void out(std::uint16_t port, std::uint8_t value) {
    if (port_write_hook_ != nullptr) [[unlikely]] {
      port_write_hook_(port, value);
    }
    switch (static_cast<std::uint8_t>(port)) {
    case kAyRegisterPort:
      ay_.select_register(value);
      break;
    case kAyDataPort:
      ay_.update(synth_, ay_time());
      ay_.write(value);
      if (has_printer_ && ay_.selected_register() == 14) {
        printer_.data(value);
      }
      if (has_printer_ && ay_.selected_register() == 15) {
        // MAME's cgprn.cpp: port B bit 0 is the printer's strobe, low when it is given.
        printer_.strobe((value & 0x01) == 0);
      }
      if (ay_.selected_register() == 7 || ay_.selected_register() == 14) {
        // Port A drives the joystick interface; an input port's lines float high.
        const bool output = (ay_.registers()[7] & 0x40) != 0;
        joystick_select_ = static_cast<std::uint8_t>(output ? ay_.registers()[14] & 0x3F : 0x3F);
      }
      break;
    case kCrtcAddressPort:
      crtc_.write_port(0x0000, value); // the address register (port bits 9-8 = 0)
      break;
    case kCrtcDataPort:
      crtc_.write_port(0x0100, value); // the selected register (port bits 9-8 = 1)
      break;
    case kControlPort:
      control_write(value);
      break;
    default:
      break;
    }
  }

  // ---- the control port ----

  void control_write(std::uint8_t value) {
    control_ = value;
    // The cassette output is heard at a low level (MAME adds it at 0.05 beside the AY).
    const bool level = (value & kCassetteInputBit) != 0;
    if (level != cassette_output_) {
      const int delta = level ? kCassetteLevel : -kCassetteLevel;
      synth_.add_delta(static_cast<std::uint32_t>(ay_time()), -delta, -delta);
      cassette_output_ = level;
      if (deck_.recording()) {
        deck_.record_level(level, now());
      }
    }
  }

  std::uint8_t control_read() {
    polled_ = true;
    // Bit 0 the cassette's input; bits 1 and 2 the RS-232's RX and DCD (idle high).
    return static_cast<std::uint8_t>(kRs232IdleBits | (cassette_input() != 0 ? kCassetteInputBit : 0u));
  }

  [[nodiscard]] std::int64_t now() const { return frame_base_ + cpu_.TotalExecutedCycles; }

  [[nodiscard]] int ay_time() const {
    return static_cast<int>(std::clamp<std::int64_t>(cpu_.TotalExecutedCycles, 0, kFrameCycles - 1));
  }

  // ---- the cassette ----

  std::uint8_t cassette_input() {
    // Auto-play starts the tape when the ROM's reader polls it, as pressing Play at the prompt would.
    if (auto_tape_ && deck_.loaded() && !deck_.playing() && !deck_.recording() && near_tape_reader()) {
      deck_.play();
    }
    return deck_.ear_bit(now()) ? 1 : 0;
  }

  [[nodiscard]] bool near_tape_reader() const {
    const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
    return slow_loop_ >= 0 && pc >= slow_loop_ - 8 && pc <= slow_loop_ + 0x28;
  }

  // ---- loader acceleration ----
  //
  // The ROM's bit reader is at &0206: a loop that waits for the signal to change level and a delay
  // loop that times the second sample (found by its bytes, so another BASIC's copy is found where it
  // is):
  //   &020C IN A,(&FF) : AND &01 : XOR E : RRA : JR NC,&020C     (38 T-states a pass)
  //   &021B DJNZ &021B                                           (13 T-states a pass)
  // The passes before the next edge are made at once: the tape moves on by their time and R steps as
  // it would; the loop then meets the edge itself, so every bit is still read from the signal.
  static constexpr int kPollPass = 38;
  static constexpr int kDelayPass = 13;
  static constexpr int kPollMargin = 1;

  void find_tape_loops() {
    const auto& rom = setup_.rom_;
    for (std::size_t i = 0; i + 8 < rom.size(); ++i) {
      if (rom[i] == 0xDB && rom[i + 1] == 0xFF && rom[i + 2] == 0xE6 && rom[i + 3] == 0x01 && rom[i + 4] == 0xAB &&
          rom[i + 5] == 0x1F && rom[i + 6] == 0x30 && rom[i + 7] == 0xF8) {
        slow_loop_ = static_cast<int>(i);
      }
      if (rom[i] == 0x10 && rom[i + 1] == 0xFE) {
        delay_loop_ = static_cast<int>(i);
      }
    }
  }

  void step_r(int m1s) {
    auto& refresh = cpu_.Regs[Cpu::R];
    refresh = static_cast<std::uint16_t>((refresh & 0x80) | ((refresh + m1s) & 0x7F));
  }

  // How many machine T-states `cpu_cycles` of executed code take with the video's wait states. The
  // wait takes one T-state in five.
  [[nodiscard]] std::int64_t machine_cycles(std::int64_t cpu_cycles) const {
    if (!wait_states_) {
      return cpu_cycles;
    }
    return cpu_cycles + (wait_phase_ + cpu_cycles) / 5;
  }
  void advance_wait_phase(std::int64_t cpu_cycles) {
    if (wait_states_) {
      wait_phase_ = static_cast<int>((wait_phase_ + cpu_cycles) % 5);
    }
  }

  // The passes made at once, with the tape moved on by their time.
  void skip_passes(int passes, int pass_tstates, int m1s_per_pass) {
    const auto cpu_cycles = static_cast<std::int64_t>(passes) * pass_tstates;
    const auto machine = machine_cycles(cpu_cycles);
    advance_wait_phase(cpu_cycles);
    step_r(passes * m1s_per_pass);
    deck_.advance(now(), machine);
  }

  void accelerate_poll() {
    // Only while the loop is waiting: the level it sees now must equal E's bit 0.
    const auto time = now();
    if (deck_.ear_bit(time) != ((cpu_.Regs[Cpu::E] & 0x01) != 0)) {
      return;
    }
    const auto to_edge = deck_.cycles_to_next_edge(time);
    if (to_edge < 0) {
      return;
    }
    // A pass takes 38 T-states of CPU time, or 45.6 machine T-states with the waits: 46 is the
    // conservative whole pass count (it never overshoots the edge by more than a pass).
    auto passes = to_edge / (wait_states_ ? 46 : kPollPass) - kPollMargin;
    passes = std::min<std::int64_t>(passes, 200'000);
    if (passes <= 0) {
      return;
    }
    skip_passes(static_cast<int>(passes), kPollPass, 5);
    ++accelerated_;
  }

  void accelerate_delay(std::uint16_t address) {
    if (address != delay_loop_ || delay_loop_ < 0) {
      return;
    }

    int remaining = cpu_.Regs[Cpu::B];
    if (remaining == 0) {
      remaining = 256;
    }
    if (remaining <= 1) {
      return;
    }
    // The remaining passes of DJNZ are made at once, the tape moving on by their time.
    const auto cpu_cycles = static_cast<std::int64_t>(remaining - 1) * kDelayPass;
    const auto machine = machine_cycles(cpu_cycles);
    advance_wait_phase(cpu_cycles);
    cpu_.Regs[Cpu::B] = 1;
    step_r(remaining - 1);
    deck_.advance(now(), machine);
    ++accelerated_;
  }

  void on_exec_fetch(std::uint16_t address) {
    if (!accelerate_ || !deck_.playing() || deck_.recording()) {
      return;
    }
    if (address == slow_loop_) {
      accelerate_poll();
    } else {
      accelerate_delay(address);
    }
  }

  // ---- the keyboard and joysticks ----

  struct Contact {
    std::size_t index = 0;
    std::uint8_t row = 0, bit = 0;
  };
  struct Stick {
    std::array<std::size_t, 5> direction{};
    std::array<std::size_t, 12> keypad{};
    std::array<bool, 5> down{};
    std::array<bool, 12> keys{};
  };

  void read_controls(const InputFrame& input) {
    matrix_.fill(0);
    for (const auto& c : contacts_) {
      if (input.pressed(c.index)) {
        matrix_[c.row] = static_cast<std::uint8_t>(matrix_[c.row] | (1u << c.bit));
      }
    }
    for (auto& s : sticks_) {
      for (std::size_t b = 0; b < s.direction.size(); ++b) {
        s.down[b] = input.pressed(s.direction[b]);
      }
      for (std::size_t k = 0; k < s.keypad.size(); ++k) {
        s.keys[k] = input.pressed(s.keypad[k]);
      }
    }
  }

  std::uint8_t keyboard_read(std::uint8_t address) {
    polled_ = true;
    std::uint8_t value = 0;
    for (std::size_t row = 0; row < 8; ++row) {
      if ((address & (1u << row)) != 0) {
        value = static_cast<std::uint8_t>(value | matrix_[row]);
      }
    }
    return value;
  }

  [[nodiscard]] int stick_axis(int player, bool vertical) const {
    const auto& s = sticks_[static_cast<std::size_t>(player)];
    // MAME's interface compares a 6-bit axis with the AY port A register; a digital stick sits at
    // the middle when no direction is pressed. MAME's vertical axes are reversed.
    int value = 32;
    if (vertical) {
      if (s.down[0]) {
        value = 63;
      }
      if (s.down[1]) {
        value = 0;
      }
    } else {
      if (s.down[2]) {
        value = 0;
      }
      if (s.down[3]) {
        value = 63;
      }
    }
    return value;
  }

  // MAME's joystick.cpp: port B reads the keypad's columns and the four direction comparators.
  std::uint8_t ay_port_b_read() {
    polled_ = true;
    if (has_printer_) {
      // MAME's cgprn.cpp: ready and unit selected, no error or busy.
      return 0x3F;
    }
    if (!joysticks_) {
      return 0xFF;
    }
    std::uint8_t data = 0x0F;
    // Bits 0-2 select the first keypad's columns and bits 3-5 the second's, low; the four rows read low
    // when pressed. The order is the one that the BASIC ROM's own table at 3AE4 expects.
    static constexpr std::uint8_t kColumns[3][4] = {{3, 6, 9, 11}, {2, 5, 8, 0}, {1, 4, 7, 10}};
    for (int column = 0; column < 6; ++column) {
      if ((joystick_select_ & (1u << column)) != 0) {
        continue;
      }
      const auto& s = sticks_[static_cast<std::size_t>(column / 3)];
      for (int row = 0; row < 4; ++row) {
        const std::uint8_t key = kColumns[column % 3][row];
        // The stick has no button of its own: Fire presses the keypad's 0, which games fire with.
        if (s.keys[key] || (key == 0 && s.down[4])) {
          data = static_cast<std::uint8_t>(data & ~(1u << row));
        }
      }
    }
    data = static_cast<std::uint8_t>(data | (stick_axis(1, true) > joystick_select_ ? 0x10 : 0x00));
    data = static_cast<std::uint8_t>(data | (stick_axis(1, false) > joystick_select_ ? 0x20 : 0x00));
    data = static_cast<std::uint8_t>(data | (stick_axis(0, true) > joystick_select_ ? 0x40 : 0x00));
    data = static_cast<std::uint8_t>(data | (stick_axis(0, false) > joystick_select_ ? 0x80 : 0x00));
    return data;
  }

  std::uint8_t ay_port_a_read() {
    polled_ = true;
    return 0xFF;
  }

  // ---- power and reset ----

  void power_on() {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x100) == 0 ? 0x00 : 0xFF;
    }
    colour_ram_.fill(0);
    font_ram_.fill(0);
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    reset_machine();
  }

  void reset_machine() {
    cpu_.ResetLine();
    control_ = 0;
    cassette_output_ = false;
    joystick_select_ = 0x3F;
    printer_.data(0);
    printer_.strobe(false);
    wait_phase_ = 0;
    video_tstate_ = 0;
    fields_ = 0;
    crtc_.hard_reset();
    ay_.reset();
    synth_.clear();
    monitor_.reset();
    if (disk_ != nullptr) {
      disk_->reset(now());
    }
    deck_.stop(false);
  }

  // ---- video ----

  static devices::CrtMonitor::Profile monitor_profile() {
    // The signal the machine's video circuit gives a TV through its modulator: 568 dots a line at
    // 8.867 MHz, 312 lines, the picture in the middle 384 x 256 dots, the line sync at R2's
    // character (the 6845's HSYNC) and the field sync at the frame's start (the machine's frame is
    // the standard 50 Hz one; the CRTC's own field is not used to move the picture, so both display
    // modes stay still).
    devices::CrtMonitor::Profile::Signal signal;
    signal.pixel_hz = static_cast<int>(kPixelHz);
    signal.line_pixels = kLineDots;
    signal.field_lines = kFrameLines;
    signal.sync_pixels = 48;
    signal.pal = true;
    signal.active_start = 32;
    signal.active_width = kVisibleDots;
    signal.active_first_line = 28;
    signal.active_lines = kVisibleLines;
    return devices::CrtMonitor::Profile::tv(signal);
  }

  // The machine's video position, in T-states. The 6845's register file (R0-R15) is what the
  // display is composed from; its own scan counters are not used, because the machine's field is the
  // fixed 312-line PAL one and the CRTC's graphics-mode registers describe a shorter field (MAME's
  // driver renders into the same fixed screen). Clocking its engine would cost a third of the frame
  // and change nothing on the screen.
  void tick_video() {
    ++video_tstate_;
    if (video_tstate_ >= kFrameCycles) {
      video_tstate_ = 0;
    }
  }

  void render_frame(bool render) {
    if (!render) {
      return;
    }
    std::array<std::uint8_t, 16> regs{};
    for (int r = 0; r < 16; ++r) {
      regs[static_cast<std::size_t>(r)] = crtc_.reg(r);
    }
    fields_ = counters_.frame; // the cursor's blink, as the field count would have it
    video_.render(ram_, colour_ram_, font_ram_, setup_.font_, control_, regs, fields_, screen_.data());
    feed_monitor(regs);
    monitor_.end_frame();
    // The monitor draws two buffer rows a scanline (for an interlaced signal's separate fields); a
    // progressive picture takes one, so the buffer handed out is half its height.
    const int width = monitor_.width();
    const int height = monitor_.height() / 2;
    picture_width_ = width;
    picture_height_ = height;
    picture_.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    const auto& src = monitor_.picture();
    for (int y = 0; y < height; ++y) {
      std::copy_n(src.data() + static_cast<std::size_t>(2 * y) * width, width,
                  picture_.data() + static_cast<std::size_t>(y) * width);
    }
  }

  // One field of the machine's signal into the monitor, a dot at a time.
  void feed_monitor(const std::array<std::uint8_t, 16>& regs) {
    // The line sync at the start of the line and the picture after it, as the monitor's PLL sees a
    // line: the CRTC's HSYNC position register (R2) is the signal's own, but a monitor's picture sits
    // after the pulse, so the picture's start is fixed 32 dots in.
    const int hsync_width = std::max(1, regs[3] & 0x0F) * 8;
    const int vsync_width = std::max(1, (regs[3] >> 4) & 0x0F);
    for (int line = 0; line < kFrameLines; ++line) {
      const bool v_sync = line < vsync_width;
      std::array<std::uint32_t, kLineDots> dots;
      dots.fill(0xFF000000u);
      const int y = line - 28;
      if (y >= 0 && y < kVisibleLines) {
        std::copy_n(screen_.data() + static_cast<std::size_t>(y) * kVisibleDots, kVisibleDots, dots.data() + 32);
      }
      monitor_.video_line(dots.data(), kLineDots, 0, hsync_width, v_sync, true);
    }
  }

  // ---- media: tapes ----

  struct TapeLink final : devices::TapeHost {
    Cgenie* machine = nullptr;
    [[nodiscard]] std::int64_t total_cycles() const override { return machine->now(); }
  };
  TapeLink tape_link_ = [this] {
    TapeLink l;
    l.machine = this;
    return l;
  }();
  devices::TapeDeck deck_;

  void tape_button(int button) {
    switch (button) {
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
  }
  void load_tape() {
    in_deck_ = tapes_.current();
    deck_.eject();
    if (const auto* e = tapes_.current_entry()) {
      deck_.load(e->value);
    }
  }

  // ---- media: disks ----

  void load_drive(int drive) {
    in_drive_[static_cast<std::size_t>(drive)] = disks_[static_cast<std::size_t>(drive)].current();
    if (disk_ == nullptr) {
      return;
    }
    const auto* entry = disks_[static_cast<std::size_t>(drive)].current_entry();
    disk_->drive(drive).disk = entry != nullptr ? entry->value : nullptr;
  }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }

  [[nodiscard]] bool disk_slot(std::size_t slot) const {
    return disk_ != nullptr && slot >= disk_slot_ && slot < media_slots_.size();
  }

  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    if (disk_slot(slot)) {
      devices::FluxDisk flux;
      try {
        flux = cgenie::load_cgenie_disk(image);
      } catch (const devices::DiskFormatError& e) {
        throw std::runtime_error(e.what());
      }
      const auto d = slot - disk_slot_;
      const auto index = disks_[d].add(std::move(name), hash, std::make_shared<devices::FluxDisk>(std::move(flux)));
      if (!disks_[d].current()) {
        select(slot, index);
      }
      return index;
    }
    if (slot != tape_slot_) {
      throw std::out_of_range("no such slot on this Colour Genie");
    }
    std::vector<devices::TapeBlock> blocks;
    try {
      const bool cas =
          name.size() >= 4 && (name.ends_with(".cas") || name.ends_with(".CAS")) && cgenie::is_cgenie_cas(image);
      blocks = cas ? cgenie::read_cgenie_cas(image) : devices::read_tape(image);
    } catch (const devices::TapeFormatError& e) {
      throw std::runtime_error(e.what());
    }
    const auto index = tapes_.add(std::move(name), hash, std::move(blocks));
    if (!tapes_.current()) {
      select(tape_slot_, index);
    }
    return index;
  }

  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (disk_slot(slot)) {
      if (disk_ != nullptr) {
        disk_->catch_up(now());
      }
      const auto d = slot - disk_slot_;
      disks_[d].set_current(index);
      load_drive(static_cast<int>(d));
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
    return slot == tape_slot_ ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    if (disk_slot(slot)) {
      return disks_[slot - disk_slot_].current();
    }
    return slot == tape_slot_ ? tapes_.current() : std::nullopt;
  }
  bool seek(std::size_t slot, std::size_t position) override {
    if (slot != tape_slot_ || position >= deck_.blocks().size()) {
      return false;
    }
    deck_.set_current_block(static_cast<int>(position));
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
  // A flux dump's files, one for each track, make a disk together.
  [[nodiscard]] std::optional<std::vector<std::uint8_t>> merge_files(std::size_t slot,
                                                                     std::span<const NamedFile> files) const override {
    return disk_slot(slot) ? devices::merge_flux_streams(files) : std::nullopt;
  }
  [[nodiscard]] std::optional<Written> written(std::size_t slot, std::size_t index) const override {
    if (disk_slot(slot)) {
      const auto& q = disks_[slot - disk_slot_];
      if (index >= q.entries().size() || !q.entries()[index].value->has_writes()) {
        return std::nullopt;
      }
      if (auto captured = devices::written_capture(*q.entries()[index].value, q.entries()[index].name)) {
        return captured;
      }
      auto out = cgenie::cgenie_disk_image(*q.entries()[index].value);
      if (out.empty()) {
        return std::nullopt;
      }
      return Written{std::move(out), "dsk"};
    }
    if (slot != tape_slot_ || tapes_.current() != index || !deck_.has_recordings()) {
      return std::nullopt;
    }
    return Written{devices::write_csw(deck_.blocks()), "csw"};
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

  [[nodiscard]] bool light_on() const override { return deck_.playing() || (disk_ != nullptr && disk_->busy()); }
  [[nodiscard]] std::string light_label() const override { return disk_ != nullptr && disk_->busy() ? "Disk" : "Tape"; }

  [[nodiscard]] std::vector<DriveActivity::Drive> drives() const override {
    std::vector<DriveActivity::Drive> out;
    if (disk_ == nullptr) {
      return out;
    }
    for (int d = 0; d < disk_->drive_count(); ++d) {
      const auto& drive = disk_->drive(d);
      DriveActivity::Drive activity;
      activity.kind = "5.25inch";
      activity.motor = drive.motor_on;
      activity.disk = drive.disk != nullptr;
      activity.steps = drive.steps_taken;
      activity.step_ms = 12;
      out.push_back(activity);
    }
    return out;
  }
  [[nodiscard]] int disk_drives() const override { return disk_ != nullptr ? disk_->drive_count() : 0; }
  [[nodiscard]] DiskInfo::Live disk_live(int drive) const override {
    if (disk_ == nullptr) {
      return {};
    }
    const auto& d = disk_->drive(drive);
    return {d.current_cylinder(), d.motor_on};
  }
  [[nodiscard]] std::optional<DiskInfo::Report> disk_report(int drive) const override {
    if (disk_ == nullptr) {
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
      if (const auto c = disks_[d].current(); c.has_value() && *c < disks_[d].entries().size()) {
        name = disks_[d].entries()[*c].name;
      }
      report_[d] = devices::disk_info_report(devices::analyse_disk(*disk), std::move(name));
    }
    return report_[d];
  }

  // ---- OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return cgenie::keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"cgenie"}; }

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
    auto disassembly = devices::disassemble_z80(static_cast<std::uint16_t>(address), peek_fn());
    return {std::move(disassembly.text), disassembly.length};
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
    if (trace_sink_ == nullptr && exec_hook_ == nullptr && step_hook_ == nullptr) {
      cpu_.TraceCallback = nullptr;
      return;
    }
    cpu_.TraceCallback = [this](const char* event) {
      if (event != nullptr) {
        if (trace_sink_ != nullptr) {
          trace_sink_({event, {}});
        }
        interrupt_taken_ = true;
        return;
      }
      const auto pc = cpu_.reg16(Cpu::PCl, Cpu::PCh);
      if (trace_sink_ != nullptr) {
        trace_sink_({devices::z80_trace_disassembly(pc, peek_fn()), devices::z80_trace_registers(cpu_)});
      }
      if (exec_hook_ != nullptr) {
        exec_hook_(pc);
      }
      if (step_hook_ != nullptr) {
        step_hook_({pc, cpu_.reg16(Cpu::SPl, Cpu::SPh), interrupt_taken_});
      }
      interrupt_taken_ = false;
    };
  }
  [[nodiscard]] std::function<std::uint8_t(std::uint16_t)> peek_fn() const {
    return [this](std::uint16_t address) { return peek(address); };
  }

  // ---- MemoryDomains ----

  struct SystemBusDomain final : MemoryDomain {
    Cgenie* machine = nullptr;
    [[nodiscard]] std::string_view name() const override { return "System Bus"; }
    [[nodiscard]] std::uint64_t size() const override { return 0x10000; }
    [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
      return machine->peek(static_cast<std::uint16_t>(address));
    }
    void poke(std::uint64_t address64, std::uint8_t value) override {
      const auto address = static_cast<std::uint16_t>(address64);
      if (address >= kRamBase && address < kRamBase + static_cast<int>(machine->ram_.size())) {
        machine->ram_[address - kRamBase] = value;
      } else if (address >= kColourRamBase && address < kColourRamEnd) {
        machine->colour_ram_[address - kColourRamBase] = static_cast<std::uint8_t>(value & 0x0F);
      } else if (address >= kFontRamBase && address < kFontRamEnd) {
        machine->font_ram_[address - kFontRamBase] = value;
      }
    }
  };

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      colour_domain_.rebind(colour_ram_);
      font_domain_.rebind(font_ram_);
      rom_domain_.rebind(setup_.rom_);
      chargen_domain_.rebind(setup_.font_);
      bus_domain_.machine = this;
      domain_ptrs_ = {&bus_domain_, &ram_domain_, &colour_domain_, &font_domain_, &rom_domain_, &chargen_domain_};
      if (!setup_.fdc_rom_.empty()) {
        fdc_domain_.rebind(setup_.fdc_rom_);
        domain_ptrs_.push_back(&fdc_domain_);
      }
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- state ----

  void sync_state(StateArchive& ar) override {
    ar.section("cgenie", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
      });
      ar.section("machine", 3, [&] {
        ar.sync("frame_base", frame_base_);
        ar.sync("video_tstate", video_tstate_);
        ar.sync("wait_phase", wait_phase_);
        ar.sync("fields", fields_);
        ar.sync("control", control_);
        ar.sync("cassette_output", cassette_output_);
        ar.sync("joystick_select", joystick_select_);
        ar.sync("accelerated", accelerated_);
        ar.sync("power_held", power_held_);
        ar.sync("reset_held", reset_held_);
        ar.sync_array("tape_held", std::span(tape_held_));
        ar.sync_array("colour_ram", std::span(colour_ram_));
        ar.sync_array("font_ram", std::span(font_ram_));
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("matrix", std::span(matrix_));
        for (auto& s : sticks_) {
          ar.sync_array("stick_down", std::span(s.down));
          ar.sync_array("stick_keys", std::span(s.keys));
        }
        if (ar.section_version() >= 3) {
          printer_.sync_state(ar);
        }
      });
      ar.section("cpu", 1, [&] { cpu_.sync_state(ar); });
      ar.section("crtc", 1, [&] { crtc_.sync_state(ar); });
      ar.section("ay", 1, [&] { ay_.sync_state(ar); });
      ar.section("tape", 1, [&] {
        tapes_.sync_state(ar, "cgenie/tape");
        if (ar.is_reading() && tapes_.current() != in_deck_) {
          load_tape();
        }
        deck_.sync_state(ar);
      });
      if (disk_ != nullptr) {
        ar.section("disks", 1, [&] {
          disk_->sync_state(ar);
          for (std::size_t d = 0; d < 2; ++d) {
            disks_[d].sync_state(ar, "cgenie/disk" + std::to_string(d));
            if (ar.is_reading() && disks_[d].current() != in_drive_[d]) {
              load_drive(static_cast<int>(d));
            }
            for (auto& e : disks_[d].entries()) {
              e.value->sync_writes(ar);
            }
          }
        });
      }
      ar.section("synth", 1, [&] { synth_.sync_state(ar); });
      ar.section("monitor", 1, [&] { monitor_.sync_state(ar); });
    });
  }

  // ---- the machine ----

  Setup setup_;
  Cpu cpu_;
  cgenie::Video video_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, 0x400> colour_ram_{};
  std::array<std::uint8_t, 0x400> font_ram_{};
  std::array<std::uint8_t, 8> matrix_{};
  std::vector<Contact> contacts_;
  std::array<Stick, 2> sticks_{};
  ControllerDefinition controller_def_;
  std::vector<std::size_t> tape_buttons_;
  std::array<bool, 6> tape_held_{};
  std::size_t btn_reset_ = 0, btn_power_ = 0;

  CrtcListener crtc_listener_;
  Crtc crtc_;
  devices::CrtMonitor monitor_;
  devices::StereoSynth synth_;
  devices::Ay3891x ay_;
  ParallelPrinter printer_;
  std::span<const std::int16_t> audio_;
  bool joysticks_ = true;
  bool has_printer_ = false;
  std::uint8_t joystick_select_ = 0x3F;
  std::vector<std::uint32_t> screen_;
  std::vector<std::uint32_t> picture_;
  int picture_width_ = 0, picture_height_ = 0;

  std::int64_t frame_base_ = 0;
  int video_tstate_ = 0;
  int wait_phase_ = 0;
  std::uint64_t fields_ = 0;
  std::uint8_t control_ = 0;
  bool cassette_output_ = false;
  bool wait_states_ = true;
  bool accelerate_ = true, auto_tape_ = true;
  bool polled_ = false;
  bool power_held_ = false, reset_held_ = false;
  int slow_loop_ = -1, delay_loop_ = -1;
  std::uint64_t accelerated_ = 0; // not state: for tests
  static constexpr int kCassetteLevel = 1600;
  FrameCounters counters_;

  // media
  std::size_t tape_slot_ = 0, disk_slot_ = 0;
  std::vector<MediaSlot> media_slots_;
  MediaQueue<std::vector<devices::TapeBlock>> tapes_;
  std::array<MediaQueue<std::shared_ptr<devices::FluxDisk>>, 2> disks_;
  std::array<std::optional<std::size_t>, 2> in_drive_;
  std::optional<std::size_t> in_deck_;
  std::unique_ptr<cgenie::Disk> disk_;
  mutable std::array<const devices::FluxDisk*, 2> report_disk_{};
  mutable std::array<std::uint64_t, 2> report_changes_{};
  mutable std::array<std::optional<DiskInfo::Report>, 2> report_{};

  // debug hooks (not state)
  std::function<void(const TraceLine&)> trace_sink_;
  std::function<void(std::uint64_t)> exec_hook_;
  std::function<void(const Step&)> step_hook_;
  std::function<void(std::uint64_t, std::uint8_t)> port_write_hook_;
  std::function<void(std::uint64_t, bool)> ram_access_hook_;
  bool interrupt_taken_ = false;

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain colour_domain_{"Colour RAM", {}};
  ByteSpanDomain font_domain_{"Font RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
  ByteSpanDomain chargen_domain_{"Character ROM", {}, false};
  ByteSpanDomain fdc_domain_{"Disk ROM", {}, false};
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
    case ServiceId::Printer:
      return has_printer_ ? static_cast<emu::Printer*>(&printer_) : nullptr;
    case ServiceId::Debuggable:
      return static_cast<Debuggable*>(this);
    case ServiceId::Disassembler:
      return static_cast<Disassembler*>(this);
    case ServiceId::Tracer:
      return static_cast<Tracer*>(this);
    case ServiceId::ExecHooks:
      return static_cast<ExecHooks*>(this);
    case ServiceId::DriveActivity:
      return disk_ != nullptr ? static_cast<DriveActivity*>(this) : nullptr;
    case ServiceId::DiskInfo:
      return disk_ != nullptr ? static_cast<DiskInfo*>(this) : nullptr;
    default:
      return nullptr;
    }
  }
};

void CrtcListener::crtc_vsync_on() {
  // The CRTC's frame is not clocked (see tick_video); its registers carry the display.
}

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->read(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (machine_->ram_access_hook_ != nullptr) [[unlikely]] {
    machine_->ram_access_hook_(address, false);
  }
  return machine_->read(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  if (machine_->ram_access_hook_ != nullptr) [[unlikely]] {
    machine_->ram_access_hook_(address, true);
  }
  machine_->write(address, value);
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->in(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->out(port, value); }
void Link::OnExecFetch(std::uint16_t address) { machine_->on_exec_fetch(address); }

class CgenieFactory final : public CoreFactory {
public:
  // The machine's presets (docs/machine-configuration.md): each model, then its common expansions.
  [[nodiscard]] std::vector<emu::MachinePreset> presets() const override {
    auto presets = emu::model_presets(sync_schema(), "model", "");
    presets.push_back(
        {"cgenie-disk",
         "Colour Genie with the disk controller",
         "The Colour Genie with the disk controller.",
         {{"model", emu::SettingValue(std::string("cgenie"))}, {"disk_controller", emu::SettingValue(true)}}});
    return presets;
  }

  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"cgenie",
                                "CGenie",
                                "Colour Genie",
                                "Colour Genie EG2000",
                                "Vitrine contributors",
                                "The EACA Colour Genie EG2000 and its New Zealand model: Colour BASIC, the "
                                "6845's 40-column text and 160 x 96 graphics, the AY-3-8910, cassette and the "
                                "EG2013 disk controller.",
                                "EACA",
                                1982};
    return kInfo;
  }
  [[nodiscard]] std::span<const vitrine::emu::ModelParts> parts() const override {
    static constexpr vitrine::emu::ModelParts kParts[] = {
        {"", "Zilog Z80, 2.2 MHz", "Motorola 6845 CRTC", "General Instrument AY-3-8910", "32K",
         "cassette, 5.25-inch disk (WD1793), cartridge"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"cgenie.rom1",
         "Colour Genie BASIC ROM 1 (4K, &0000: Z1)",
         false,
         {{"fe7f06f8e2b648d695d4787d00a374d3e4ac5d39", 4096, "cgenie_cg_rom1.z1", S::Ideal}}},
        {"cgenie.rom2",
         "Colour Genie BASIC ROM 2 (4K, &1000: Z2)",
         false,
         {{"343d595b4eeaea627f9c36d5cef3827c79593425", 4096, "cgenie_cg_rom2.z2", S::Ideal}}},
        {"cgenie.rom3",
         "Colour Genie BASIC ROM 3 (4K, &2000: Z3)",
         false,
         {{"6ba151759fd8fd367806cf2dd5f1dfc33ee9521f", 4096, "cgenie_cg_rom3.z3", S::Ideal}}},
        {"cgenie.rom4",
         "Colour Genie BASIC ROM 4 (4K, &3000: Z4)",
         false,
         {{"d7d61208a9855ffd09ecb051618f5ed6a8816f3f", 4096, "cgenie_cg_rom4.z4", S::Ideal}}},
        {"cgenie.font",
         "Colour Genie character ROM (2K)",
         false,
         {{"d53df8212b521892cc56be690db0bb474627d2ff", 2048, "cgenie_cgenie1.fnt", S::Ideal},
          {"fb96f608fdb47391145fdcd614a9c7a79756e6a4", 2048, "cgenie_cgenieg.fnt (German umlauts)", S::Acceptable}}},
        {"cgenienz.rom1",
         "Colour Genie New Zealand BASIC version 1 (16K)",
         false,
         {{"b7f984bc5cd979c7ad11ff909e8134f694aea7aa", 16384, "cgenienz_cg-basic-rom-v1-pal-en.rom", S::Ideal}}},
        {"cgenienz.rom2",
         "Colour Genie New Zealand BASIC version 2 (16K)",
         false,
         {{"e199e4429bab6f9fca2bb05e71324538928a693a", 16384, "cgenienz_cgromv2.rom", S::Ideal}}},
        {"cgenie.fdc",
         "Colour Genie EG2013 disk controller DOS ROM (8K, &C000)",
         false,
         {{"6dcac110f87897e1ee7521aefbb3d77a14815893", 8192, "cgenie_fdc_cgdos.rom", S::Ideal},
          {"513fef9fea81bee8f5edcf831095e90941e7cd69", 8192, "cgenie_fdc_cgdos-v2.rom (version 2)", S::Acceptable}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Cgenie>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> b{
        {"Key F1", "F1"},
        {"Key F2", "F2"},
        {"Key F3", "F3"},
        {"Key F4", "F4"},
        {"Key L.P.", "Page Up"},
        {"Key @", "["},
        {"Key Colon", "'"},
        {"Key Semicolon", ";"},
        {"Key Comma", ","},
        {"Key Minus", "-"},
        {"Key Period", "."},
        {"Key Slash", "/"},
        {"Key Return", "Return"},
        {"Key Clear", "Home"},
        {"Key Break", "End"},
        {"Key Up", "Up"},
        {"Key Down", "Down"},
        {"Key Left", "Left, Backspace"},
        {"Key Right", "Right"},
        {"Key Space", "Space"},
        {"Key Shift", "Left Shift, Right Shift"},
        {"Key Ctrl", "Left Ctrl, Right Ctrl"},
        {"Key Mod Sel", "Left Alt"},
        {"Key Rpt", "Page Down"},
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
      b[n + "Fire"] = pad + "A, " + pad + "B";
      for (int k = 0; k < 10; ++k) {
        b[n + "Keypad " + std::to_string(k)] = pad + "X";
      }
    }
    return b;
  }
};

} // namespace

const emu::CoreFactory& cgenie_factory() {
  static const CgenieFactory factory;
  return factory;
}

} // namespace vitrine::cores
