// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Samsung SPC-1000 of 1982 (spc1500.cpp has the SPC-1500, and the factory here offers both), Samsung's first
// computer: a Z80 at 4 MHz with Hudson's HuBASIC in ROM, 64K of RAM, an MC6847 with 6K of its own, an AY-3-8910 and a
// cassette recorder in the case.
//
//   &0000  RAM, 64K. Until the first access to port &A000, and after every second one, the CPU reads the 32K of ROM
//          instead, twice over; it always writes to the RAM.
//
// Everything else is on the Z80's sixteen-bit ports, 8K each: the video RAM, the picture's mode, the AY, the recorder
// and the printer's strobe, the keyboard, the ROM's switch and the expansion bus.
//
// Written from the machine's ROM and from MAME's driver, as behaviour (src/mame/samsung/spc1000.cpp, BSD-3-Clause,
// Miodrag Milanovic, Robbbert). See docs/spc1000.md.

#include "cores/spc1000/spc1000.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/vdg_screen.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "cores/spc1000/keyboard.h"
#include "cores/spc1000/spc1500.h"
#include "devices/cpu/z80/z80.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"
#include "devices/video/tms9918/tms9918.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// The machine's clock is the picture's, four times the VDG's own; the CPU's 4 MHz crystal is another: 315/88 of its
// ticks a T-state.
constexpr int kClockHz = 14'318'180;
constexpr int kCpuTicks = 315;
constexpr int kCpuCycles = 88;
constexpr int kFrameTicks = 262 * 912;
constexpr int kSoundHz = 2'000'000;

constexpr std::size_t kRomSize = 0x8000;
constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kVideoSize = 0x2000;
constexpr std::uint16_t kAttributes = 0x0800; // after each character
constexpr std::uint16_t kPatterns = 0x1000;   // of the 128 characters whose attribute asks for them
constexpr unsigned kPatternSize = 16;
constexpr unsigned kPageSize = 0x0200;

// The attributes.
constexpr std::uint8_t kInverse = 0x01;
constexpr std::uint8_t kCharacterCss = 0x02;
constexpr std::uint8_t kSemigraphics = 0x04;
constexpr std::uint8_t kOwnPattern = 0x08;
// The picture's mode, port &2000. GM2 is tied high.
constexpr std::uint8_t kModeGm1 = 0x02;
constexpr std::uint8_t kModeGm0 = 0x04;
constexpr std::uint8_t kModeGraphics = 0x08;
constexpr std::uint8_t kModeCss = 0x80;
// Port &6000.
constexpr std::uint8_t kTapeOut = 0x01;
constexpr std::uint8_t kMotorPulse = 0x02;
constexpr std::uint8_t kPrinterStrobe = 0x04;
// The AY's port A, all inputs.
constexpr std::uint8_t kStickContacts = 0x1F;
constexpr std::uint8_t kMotorStopped = 0x40;
constexpr std::uint8_t kTapeIn = 0x80;

constexpr std::size_t kPortA = 14;
constexpr std::size_t kPortB = 15;
constexpr std::size_t kKeyLines = 10;

// The ROM's waits for an edge of the tape (&0230 and &0244): each pass looks at the Break key first.
constexpr std::array<std::uint8_t, 18> kWaitLow = {0x3E, 0x80, 0xDB, 0x00, 0xE6, 0x12, 0xC2, 0x3B, 0x02,
                                                   0x37, 0xC9, 0x3E, 0x40, 0xDB, 0x01, 0xE6, 0x80, 0xC2};
constexpr std::array<std::uint8_t, 18> kWaitHigh = {0x3E, 0x80, 0xDB, 0x00, 0xE6, 0x12, 0xC2, 0x4F, 0x02,
                                                    0x37, 0xC9, 0x3E, 0x40, 0xDB, 0x01, 0xE6, 0x80, 0xCA};
constexpr int kWaitCycles = 70;
constexpr int kWaitFetches = 8;
constexpr std::size_t kTapeReadAt = 13;
constexpr std::array<Z80TapeSkip::PollLoop, 2> kPollLoops = {
    {{kWaitLow, kWaitCycles, kWaitFetches, -1, true, 1, kTapeReadAt},
     {kWaitHigh, kWaitCycles, kWaitFetches, -1, true, 1, kTapeReadAt}}};
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

constexpr const char* kRomId = "spc1000.rom";

constexpr std::array<const char*, 5> kStick = {"P1 Fire", "P1 Right", "P1 Left", "P1 Up", "P1 Down"};
constexpr std::array<const char*, 5> kStickKeys = {"Pad1 A", "Pad1 Right", "Pad1 Left", "Pad1 Up", "Pad1 Down"};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::read_spc1000_tape(image);
}

class Spc1000;

struct Link {
  Spc1000* machine_;
  std::uint8_t FetchMemory(std::uint16_t address);
  std::uint8_t ReadMemory(std::uint16_t address);
  void WriteMemory(std::uint16_t address, std::uint8_t value);
  std::uint8_t ReadHardware(std::uint16_t port);
  void WriteHardware(std::uint16_t port, std::uint8_t value);
  std::uint8_t FetchDB() { return 0xFF; }
  void OnExecFetch(std::uint16_t address);
  void IRQCallback() {}
  void NMICallback() {}
  void IRQACKCallback();
};
using Cpu = devices::Z80<Link>;

class Spc1000 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;
  friend class VdgScreen<Spc1000>;

public:
  explicit Spc1000(const CoreCreateParams& params)
      : MachineBase("Samsung SPC-1000", kClockHz, kFrameTicks), cpu_(Link{this}), screen_(*this),
        keyboard_(controller_, spc1000::keyboard_rows()), cassette_({"tap", "cas", "spc"}, read_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { ram_[address] = value; }) {
    const auto& sync = params.sync_settings;
    accelerate_ = sync.get_bool("accelerate");
    if (sync.get_bool("vdp")) {
      vdp_ = std::make_unique<devices::Tms9918>(devices::Tms9918::Model::Tms9928A);
    }
    load_rom(params);
    ram_.resize(kRamSize);
    video_.resize(kVideoSize);
    for (const char* name : kStick) {
      stick_buttons_.push_back(controller_.add_button(name, "Joystick"));
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);
    sound_.init(kSoundHz, kClockHz, kFrameTicks);
    sound_.port_a_input = [this] { return read_port_a(); };
    sound_.port_b_input = [] { return std::uint8_t{0xFF}; };

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    video_domain_.rebind(std::span<std::uint8_t>(video_));
    rom_domain_.rebind(std::span<std::uint8_t>(rom_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    if (vdp_) {
      vdp_domain_.rebind(std::span<std::uint8_t>(vdp_->vram()));
      add_domain(vdp_domain_);
    }
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer<Printer>(printer_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    printer_.begin_frame();
    keyboard_.sample(input);
    cassette_.sample(input);
    stick_ = 0;
    for (std::size_t contact = 0; contact < stick_buttons_.size(); ++contact) {
      if (input.pressed(stick_buttons_[contact])) {
        stick_ = static_cast<std::uint8_t>(stick_ | (1 << contact));
      }
    }
    while (frame_cycle_ < kFrameTicks) {
      cpu_.ExecuteOne();
      cpu_phase_ += kCpuTicks;
      advance_clock(cpu_phase_ / kCpuCycles);
      cpu_phase_ %= kCpuCycles;
      screen_.run_to(clock_);
    }
    if (vdp_) {
      vdp_->run_to(vdp_time());
    }
    sound_.end_frame(synth_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return shows_vdp() ? VideoView{vdp_->pixels(),
                                   devices::Tms9918::kVisibleWidth,
                                   vdp_->visible_lines(),
                                   devices::Tms9918::kVisibleWidth,
                                   kVdpVirtualWidth,
                                   2 * vdp_->visible_lines(),
                                   1}
                       : screen_.video();
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
    monitor_ = settings.get_string("monitor");
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("spc1000", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("video", std::span(video_));
      archive.sync("cpu_phase", cpu_phase_);
      archive.sync("rom_in", rom_in_);
      archive.sync("mode", mode_);
      archive.sync("latch", latch_);
      archive.sync("relay", relay_);
      archive.sync("interrupt", interrupt_);
      cpu_.sync_state(archive);
      screen_.sync_state(archive);
      sound_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      printer_.sync_state(archive);
      if (vdp_) {
        vdp_->sync_state(archive);
      }
    });
  }

private:
  static constexpr int kVdpVirtualWidth = 648; // 284 dots at 5.37 MHz, on an NTSC line of square dots

  void load_rom(const CoreCreateParams& params) {
    const auto data = params.firmware ? params.firmware(kRomId) : std::nullopt;
    if (!data || data->size() != kRomSize) {
      throw std::runtime_error(std::string("The SPC-1000 needs its ROM (") + kRomId + "): see the firmware manager.");
    }
    rom_ = *data;
  }

  // ---- power and reset ----
  void power_on() override {
    ram_.assign(kRamSize, 0);
    video_.assign(kVideoSize, 0);
    screen_.power_on(clock_ - frame_cycle_);
    if (vdp_) {
      vdp_->power_on();
    }
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    interrupt_ = false;
    rom_in_ = true;
    sound_.update(synth_, static_cast<int>(sound_time()));
    sound_.reset();
    if (vdp_) {
      vdp_->reset();
    }
    write_mode(0);
    relay_ = false;
    write_latch(0);
  }

  // ---- the CPU ----
  void instruction_start(std::uint16_t pc) {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_, kCpuTicks, kCpuCycles}, pc,
                                [this](std::uint16_t at) { return peek(at); });
    }
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    return rom_in_ ? rom_[address & (kRomSize - 1)] : ram_[address];
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    switch (port >> 13) {
    case 0:
      return video_[port & (kVideoSize - 1)];
    case 1:
      return mode_;
    case 2:
      return (port & 1) != 0 ? read_sound() : 0xFF;
    case 4:
      return read_keys(port & 0x0F);
    case 5:
      rom_in_ = !rom_in_;
      return 0xFF;
    case 6:
      return read_expansion(port);
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    switch (port >> 13) {
    case 0:
      screen_.touch(clock_);
      video_[port & (kVideoSize - 1)] = value;
      break;
    case 1:
      write_mode(value);
      break;
    case 2:
      if ((port & 1) != 0) {
        sound_.update(synth_, static_cast<int>(sound_time()));
        sound_.write(value);
      } else {
        sound_.select_register(value & 0x0F);
      }
      break;
    case 3:
      write_latch(value);
      break;
    case 5:
      rom_in_ = !rom_in_;
      break;
    case 6:
      write_expansion(port, value);
      break;
    default:
      break;
    }
  }

  void write_mode(std::uint8_t value) {
    mode_ = value;
    const unsigned graphics_mode = 4u | ((value & kModeGm1) != 0 ? 2u : 0u) | ((value & kModeGm0) != 0 ? 1u : 0u);
    screen_.set_mode((value & kModeGraphics) != 0, graphics_mode, (value & kModeCss) != 0, clock_);
  }

  [[nodiscard]] std::uint8_t read_keys(std::size_t line) {
    polled_ = true;
    return line < kKeyLines ? static_cast<std::uint8_t>(~keyboard_.line(line)) : 0xFF;
  }

  [[nodiscard]] std::uint8_t read_sound() {
    polled_ = polled_ || sound_.selected_register() == static_cast<int>(kPortA);
    return static_cast<std::uint8_t>(sound_.read());
  }
  // The joystick, the printer's busy line (low: ready), the motor and the tape.
  [[nodiscard]] std::uint8_t read_port_a() {
    const bool tape = cassette_.playing() && cassette_.ear();
    tape_skip_.seen(tape);
    return static_cast<std::uint8_t>((~stick_ & kStickContacts) | (motor_runs() ? 0 : kMotorStopped) |
                                     (tape ? kTapeIn : 0));
  }

  // The motor's relay follows a flip-flop, which each pulse turns over; the ROM looks whether it runs and pulses until
  // it does. The sensor is behind the recorder's keys, so with Play up the ROM pulses in vain, asks for the key and
  // then waits: the relay has to be on by then.
  [[nodiscard]] bool motor_runs() const { return relay_ && cassette_.play_down(); }
  void write_latch(std::uint8_t value) {
    const std::uint8_t raised = static_cast<std::uint8_t>(value & ~latch_);
    latch_ = value;
    if ((raised & kMotorPulse) != 0) {
      relay_ = !cassette_.play_down() || !relay_;
    }
    cassette_.motor(relay_);
    const bool level = (value & kTapeOut) == 0;
    cassette_.output(level);
    tape_sound_.set_level(synth_, sound_time(), level);
    printer_.data(static_cast<std::uint8_t>(sound_.registers()[kPortB]));
    printer_.strobe((value & kPrinterStrobe) != 0);
  }

  // ---- the expansion bus: the unit with a TMS9918 ----
  static constexpr std::uint16_t kVdpSelect = 0x0800;
  [[nodiscard]] std::int64_t vdp_time() const { return clock_ * 3 / 8; }
  [[nodiscard]] std::uint8_t read_expansion(std::uint16_t port) {
    if (!vdp_ || (port & kVdpSelect) == 0) {
      return 0xFF;
    }
    return (port & 1) != 0 ? vdp_->read_status(vdp_time()) : vdp_->read_data(vdp_time());
  }
  void write_expansion(std::uint16_t port, std::uint8_t value) {
    if (!vdp_ || (port & kVdpSelect) == 0) {
      return;
    }
    if ((port & 1) != 0) {
      vdp_->write_control(value, vdp_time());
    } else {
      vdp_->write_data(value, vdp_time());
    }
  }
  // It has a video output of its own. "auto" turns the monitor's switch when a program puts a picture there.
  [[nodiscard]] bool shows_vdp() const {
    constexpr std::uint8_t kDisplayOn = 0x40;
    return vdp_ && (monitor_ == "vdp" || (monitor_ == "auto" && (vdp_->reg(1) & kDisplayOn) != 0));
  }

  // ---- VdgScreen's host ----
  [[nodiscard]] std::uint16_t vdg_data(unsigned address, unsigned row) const {
    if ((mode_ & kModeGraphics) != 0) {
      return video_[address & (kVideoSize - 1)];
    }
    const unsigned page = ((mode_ >> 4) & 3u) * kPageSize;
    const unsigned at = page + (address & (kAttributes - 1));
    std::uint8_t character = video_[at & (kVideoSize - 1)];
    const std::uint8_t attribute = video_[(at + kAttributes) & (kVideoSize - 1)];
    if ((attribute & kOwnPattern) != 0 && (attribute & kSemigraphics) == 0) {
      character = video_[kPatterns + (character & 0x7Fu) * kPatternSize + row];
    }
    return static_cast<std::uint16_t>(
        character | ((attribute & kInverse) != 0 ? 0x100 : 0) | ((attribute & kSemigraphics) != 0 ? 0x200 : 0) |
        ((attribute & kOwnPattern) != 0 ? 0x400 : 0) | 0x800 | ((attribute & kCharacterCss) != 0 ? 0x1000 : 0));
  }
  void vdg_field_sync(bool level) {
    if (!level) {
      interrupt_ = true;
      cpu_.FlagI = true;
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"spc1000"}; }

  Cpu cpu_;
  VdgScreen<Spc1000> screen_;
  std::unique_ptr<devices::Tms9918> vdp_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  ParallelPrinter printer_;
  devices::Ay3891x sound_;
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> video_;
  std::vector<std::size_t> stick_buttons_;
  int cpu_phase_ = 0; // of a tick, in 1/88ths
  bool rom_in_ = true;
  std::uint8_t mode_ = 0;
  std::uint8_t latch_ = 0;
  std::uint8_t stick_ = 0;
  bool relay_ = false;
  bool interrupt_ = false; // held from the field sync until the CPU takes it
  bool accelerate_ = true;
  std::string monitor_ = "auto";

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow, true};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain vdp_domain_{"VDP unit RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  if (!machine_->rom_in_) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->ram_[address] = value;
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }
void Link::IRQACKCallback() {
  machine_->interrupt_ = false;
  machine_->cpu_.FlagI = false;
}

class Spc1000Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"spc1000",
                                "",
                                "SPC-1000",
                                "Samsung SPC-1000",
                                "Vitrine contributors",
                                "Samsung's first computer, of Korea: a Z80 with Hudson's HuBASIC, an MC6847 picture, "
                                "an AY-3-8910 and a cassette recorder in the case; and the SPC-1500, with a picture "
                                "like Sharp's X1 and Korean characters.",
                                "Samsung",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"spc-1000", "Zilog Z80A, 4 MHz", "Motorola MC6847 (and a TMS9918 unit)", "AY-3-8910", "64K",
         "cassette (built in)"},
        {"spc-1500", "Zilog Z80A, 4 MHz", "Hitachi HD6845, 640 x 400, Korean characters", "AY-3-8910",
         "64K and 58K of video RAM", "cassette (built in)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The SPC-1000A and SPC-1100 have the SPC-1000's ROM and run the same programs. The SPC-1500 is "
                      "another machine: it doesn't run them.",
                      "spc-1000", {{"spc-1000", "Samsung SPC-1000"}, {"spc-1500", "Samsung SPC-1500"}});
      schema
          .add_bool("vdp", "VDP unit",
                    "The expansion with a TMS9918 and a picture of its own, which TwinBee, Zanac and other later "
                    "games need. The machine works the same with it.",
                    true)
          .for_models({"spc-1000"});
      schema
          .add_enum("language", "Language switch", "BASIC starts with Korean or English characters.", "korean",
                    {{"korean", "Korean"}, {"english", "English"}})
          .for_models({"spc-1500"});
      schema
          .add_enum("columns", "Columns switch", "How many characters a line has when it starts.", "40",
                    {{"40", "40"}, {"80", "80"}})
          .for_models({"spc-1500"});
      schema
          .add_enum("lines", "Lines switch", "400 lines need a monitor for them. Games are made for 200.", "200",
                    {{"200", "200"}, {"400", "400"}})
          .for_models({"spc-1500"});
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The loader's waiting loops are cut short while a tape plays; the memory loaded is identical. "
                      "Off, a tape loads in real time.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema
          .add_enum(
              "monitor", "Picture shown",
              "The computer and the VDP unit have a video output each, with a switch between them.", "auto",
              {{"auto", "The VDP unit's when it has one"}, {"computer", "The computer's"}, {"vdp", "The VDP unit's"}})
          .for_models({"spc-1000"});
      schema.add_int("volume", "Sound volume", "The AY-3-8910.", 75, 0, 100);
      schema.add_int("tape_volume", "Tape output volume", "The signal sent to the cassette recorder.", 0, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list = {
          {kRomId,
           "SPC-1000 ROM",
           true,
           {{"8eb32e147c17a6d0f947b8bb3c6844750a7b64a8", kRomSize, "SPC-1000 ROM (monitor and HuBASIC 1.0)"}}}};
      const auto spc1500 = spc1000::spc1500_firmware();
      list.insert(list.end(), spc1500.begin(), spc1500.end());
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(spc1000::keyboard_rows());
    bindings.merge(MatrixKeyboard::bindings(spc1000::spc1500_keyboard_rows()));
    bindings["P1 Fire 2"] = "Pad1 B";
    for (std::size_t contact = 0; contact < kStick.size(); ++contact) {
      bindings[kStick[contact]] = kStickKeys[contact];
    }
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    if (params.sync_settings.get_string("model") == "spc-1500") {
      return spc1000::make_spc1500(params);
    }
    return std::make_unique<Spc1000>(params);
  }
};

} // namespace

const emu::CoreFactory& spc1000_factory() {
  static const Spc1000Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
