// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/samsung/spc1500.cpp (BSD-3-Clause, copyright-holder Miso Kim)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later.

// The Samsung SPC-1500 of 1987: the SPC-1000's CPU, sound and recorder with a picture after Sharp's X1 and Korean
// characters in ROM.
//
//   &0000  one of three, 32K: the IPL ROM (which has half of BASIC too), the BASIC ROM, or RAM. Writes go to the RAM.
//   &8000  RAM, 32K
//
// Everything else is on the Z80's sixteen-bit ports: &1000-&1FFF the chips and the switches, &2000-&FFFF the picture's
// memory. As on the X1, raising bit 5 of the 8255's port C makes every write go to several planes at once, until a
// read. See docs/spc1000.md.

#include "cores/spc1000/spc1500.h"

#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/parallel_printer.h"
#include "cores/shared/slot_bay.h"
#include "cores/shared/z80_debug.h"
#include "cores/shared/z80_tape_skip.h"
#include "cores/spc1000/keyboard.h"
#include "cores/spc1000/spc1500_video.h"
#include "devices/cpu/z80/z80.h"
#include "devices/io/ppi8255/ppi8255.h"
#include "devices/sound/ay3891x/ay3891x.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/spc1000_tape/spc1000_tape.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores::spc1000 {
namespace {

using namespace vitrine::emu;

// The picture's crystal; the CPU's is 4 MHz: 945/88 of its ticks a T-state.
constexpr int kClockHz = 42'954'540;
constexpr int kCpuTicks = 945;
constexpr int kCpuCycles = 88;
constexpr int kSoundHz = 2'000'000;

constexpr std::size_t kRomSize = 0x8000;
constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kFontPart = 0x2000;
constexpr std::uint16_t kUpperRam = 0x8000;
constexpr std::uint16_t kPicturePorts = 0x2000;

// The AY's port B.
constexpr std::uint8_t kIplRom = 0x02; // or the BASIC ROM
constexpr std::uint8_t kMotorPulse = 0x80;
// The 8255's port C.
constexpr int kTapeOut = 0x01;
constexpr int kFortyColumns = 0x40; // bit 2 is for 400 lines, which the switch at the back sets here
constexpr int kOnePlane = 0x20;
constexpr int kPrinterStrobe = 0x80; // low

constexpr int kPortA = 14;
constexpr std::size_t kKeyLines = 10;
// A pulse that comes sooner than this after the last one doesn't turn the motor's flip-flop (MAME).
constexpr std::int64_t kPulseTicks = kClockHz / 10'000;

struct Rom {
  const char* id;
  const char* label;
  const char* sha1;
  std::size_t size;
};
constexpr std::array<Rom, 6> kRoms = {
    {{"spc1500-ipl.rom", "SPC-1500 IPL ROM", "01e4cbe8baad72effbbe01addd477c5b0ec85c16", kRomSize},
     {"spc1500-basic.rom", "SPC-1500 BASIC ROM", "fb874ea7d20078726682f2d0e03ea0d1f8bdbb07", kRomSize},
     {"ss150fnt.bin", "SPC-1500 characters", "2a93582fcccf9e40b99ae238ce585d189afe9a5a", kFontPart},
     {"ss151fnt.bin", "SPC-1500 Korean first letters", "2adf7816206dc74b9f0d32cb3b56cbab31fa6044", kFontPart},
     {"ss152fnt.bin", "SPC-1500 Korean vowels", "c9a02756107083bf602ae7c90cfe29b8b964e0df", kFontPart},
     {"ss153fnt.bin", "SPC-1500 Korean last letters", "34bfacc855c3846744cd586c150c72e5cbe948b0", kFontPart}}};

// The ROM's waits for an edge of the tape (&2290 and &22A5): each pass looks at the Break key first.
constexpr std::array<std::uint8_t, 19> kWaitLow = {0x3E, 0x19, 0xDB, 0x00, 0x2F, 0xE6, 0x12, 0xC2, 0x9C, 0x22,
                                                   0x37, 0xC9, 0x3E, 0x1A, 0xDB, 0x01, 0xE6, 0x02, 0xC2};
constexpr std::array<std::uint8_t, 19> kWaitHigh = {0x3E, 0x19, 0xDB, 0x00, 0x2F, 0xE6, 0x12, 0xC2, 0xB1, 0x22,
                                                    0x37, 0xC9, 0x3E, 0x1A, 0xDB, 0x01, 0xE6, 0x02, 0xCA};
constexpr int kWaitCycles = 7 + 11 + 4 + 7 + 10 + 7 + 11 + 7 + 10;
constexpr int kWaitFetches = 9;
constexpr std::size_t kTapeReadAt = 14;
constexpr std::array<Z80TapeSkip::PollLoop, 2> kPollLoops = {
    {{kWaitLow, kWaitCycles, kWaitFetches, -1, true, 1, kTapeReadAt},
     {kWaitHigh, kWaitCycles, kWaitFetches, -1, true, 1, kTapeReadAt}}};
constexpr std::int64_t kLoaderWindow = kClockHz / 50;

// In the order of port A's contacts: 0 to 3, 5 and 6.
constexpr std::array<std::pair<const char*, std::uint8_t>, 6> kStick = {{{"P1 Up", 0x01},
                                                                         {"P1 Down", 0x02},
                                                                         {"P1 Left", 0x04},
                                                                         {"P1 Right", 0x08},
                                                                         {"P1 Fire", 0x20},
                                                                         {"P1 Fire 2", 0x40}}};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view /*name*/) {
  return devices::read_spc1000_tape(image);
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const Rom& rom) {
  const auto data = params.firmware ? params.firmware(rom.id) : std::nullopt;
  if (!data || data->size() != rom.size) {
    throw std::runtime_error(std::string("The SPC-1500 needs its firmware (") + rom.id +
                             "): see the firmware manager.");
  }
  return {data->begin(), data->end()};
}

std::vector<std::uint8_t> load_font(const CoreCreateParams& params) {
  constexpr std::size_t kFirstFont = 2;
  std::vector<std::uint8_t> font;
  for (std::size_t index = kFirstFont; index < kRoms.size(); ++index) {
    const auto part = load_rom(params, kRoms[index]);
    font.insert(font.end(), part.begin(), part.end());
  }
  return font;
}

bool is_fine(const CoreCreateParams& params) { return params.sync_settings.get_string("lines") == "400"; }

class Spc1500;

struct Link {
  Spc1500* machine_;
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

class Spc1500 final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;
  friend class devices::Ppi8255<Spc1500>;

public:
  explicit Spc1500(const CoreCreateParams& params)
      : MachineBase("Samsung SPC-1500", kClockHz,
                    is_fine(params) ? Spc1500Video::kFineFrameTicks : Spc1500Video::kFrameTicks),
        cpu_(Link{this}), video_(load_font(params), is_fine(params)), ppi_(*this),
        keyboard_(controller_, spc1500_keyboard_rows()), cassette_({"tap", "cas", "spc"}, read_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { ram_[address] = value; }) {
    const auto& sync = params.sync_settings;
    accelerate_ = sync.get_bool("accelerate");
    eighty_switch_ = sync.get_string("columns") == "80";
    korean_switch_ = sync.get_string("language") == "korean";
    fine_switch_ = is_fine(params);
    ipl_ = load_rom(params, kRoms[0]);
    basic_ = load_rom(params, kRoms[1]);
    ram_.resize(kRamSize);
    for (const auto& contact : kStick) {
      stick_buttons_.push_back(controller_.add_button(contact.first, "Joystick"));
    }
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    sound_.set_variant(devices::Ay3891x::Variant::AY_3_8910);
    sound_.set_pan(devices::Ay3891x::Pan::Mono);
    sound_.init(kSoundHz, kClockHz, frame_cycles_);
    sound_.port_a_input = [this] { return read_port_a(); };
    sound_.port_b_input = [this] { return port_b_; };

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    video_domain_.rebind(video_.memory());
    pattern_domain_.rebind(video_.patterns());
    ipl_domain_.rebind(std::span<std::uint8_t>(ipl_));
    basic_domain_.rebind(std::span<std::uint8_t>(basic_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(video_domain_);
    add_domain(pattern_domain_);
    add_domain(ipl_domain_);
    add_domain(basic_domain_);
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
    for (std::size_t contact = 0; contact < kStick.size(); ++contact) {
      if (input.pressed(stick_buttons_[contact])) {
        stick_ = static_cast<std::uint8_t>(stick_ | kStick[contact].second);
      }
    }
    while (frame_cycle_ < frame_cycles_) {
      cpu_.ExecuteOne();
      cpu_phase_ += kCpuTicks;
      advance_clock(cpu_phase_ / kCpuCycles);
      cpu_phase_ %= kCpuCycles;
      video_.run_to(clock_);
      if (video_.take_field()) {
        cpu_.FlagI = true;
      }
    }
    sound_.end_frame(synth_);
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return video_.view(); }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
    tape_sound_.set_volume(static_cast<int>(settings.get_int("tape_volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("spc1500", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync("cpu_phase", cpu_phase_);
      archive.sync("rom_in", rom_in_);
      archive.sync("several_planes", several_planes_);
      archive.sync("port_c", port_c_);
      archive.sync("relay", relay_);
      archive.sync("last_pulse", last_pulse_);
      cpu_.sync_state(archive);
      video_.sync_state(archive);
      ppi_.sync_state(archive);
      sound_.sync_state(archive);
      tape_sound_.sync_state(archive);
      cassette_.sync_state(archive);
      tape_skip_.sync_state(archive);
      printer_.sync_state(archive);
    });
  }

private:
  // ---- power and reset ----
  void power_on() override {
    ram_.assign(kRamSize, 0);
    video_.power_on(clock_);
    last_pulse_ = clock_ - kPulseTicks;
    reset_line();
  }
  void reset_line() override {
    cpu_.ResetLine();
    cpu_.FlagI = false;
    rom_in_ = true;
    several_planes_ = false;
    port_c_ = 0;
    ppi_.reset();
    printer_.strobe(false); // its port is an input until the ROM sets the chip
    sound_.update(synth_, static_cast<int>(sound_time()));
    sound_.reset();
    port_b_ = kIplRom;
    relay_ = false;
    cassette_.motor(relay_);
  }

  // ---- the CPU ----
  void instruction_start(std::uint16_t pc) {
    if (accelerate_ && cassette_.playing()) {
      tape_skip_.at_instruction(cpu_, cassette_.deck(), {clock_, kCpuTicks, kCpuCycles}, pc,
                                [this](std::uint16_t at) { return peek(at); });
    }
  }

  // The switch between ROM and RAM is the IPL ROM's: BASIC turns the RAM on and then finds its own ROM there.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kUpperRam) {
      return ram_[address];
    }
    if ((port_b_ & kIplRom) == 0) {
      return basic_[address];
    }
    return rom_in_ ? ipl_[address] : ram_[address];
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint16_t port) {
    several_planes_ = false;
    if (port >= kPicturePorts) {
      return video_.read(port);
    }
    switch (port >> 8) {
    case 0x14:
    case 0x15:
    case 0x16:
    case 0x17:
      return video_.read_pattern((port >> 8) & 3u);
    case 0x18:
      return 0;
    case 0x19:
      return read_keys(port & 0x0F);
    case 0x1A:
      return static_cast<std::uint8_t>(ppi_.read(port & 3));
    case 0x1B:
      polled_ = polled_ || sound_.selected_register() == kPortA;
      return static_cast<std::uint8_t>(sound_.read());
    default:
      return 0xFF;
    }
  }
  void write_port(std::uint16_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (several_planes_) {
      video_.write_planes(port, value);
      return;
    }
    if (port >= kPicturePorts) {
      video_.write(port, value);
      return;
    }
    switch (port >> 8) {
    case 0x10:
    case 0x11:
    case 0x12:
      video_.write_palette((port >> 8) & 3u, value);
      break;
    case 0x13:
      video_.write_priority(value);
      break;
    case 0x14:
    case 0x15:
    case 0x16:
    case 0x17:
      video_.write_pattern((port >> 8) & 3u, value);
      break;
    case 0x18:
      video_.write_crtc((port & 1) != 0, value);
      break;
    case 0x1A:
      ppi_.write(port & 3, value);
      break;
    case 0x1B:
      sound_.update(synth_, static_cast<int>(sound_time()));
      sound_.write(value);
      if (sound_.selected_register() > kPortA) {
        write_port_b(value);
      }
      break;
    case 0x1C:
      sound_.select_register(value & 0x0F);
      break;
    case 0x1D:
      rom_in_ = true;
      break;
    case 0x1E:
      rom_in_ = false;
      break;
    default:
      break;
    }
  }

  [[nodiscard]] std::uint8_t read_keys(std::size_t line) {
    polled_ = true;
    return line < kKeyLines ? static_cast<std::uint8_t>(keyboard_.line(line)) : 0; // a key pressed reads as one
  }

  // ---- the AY's ports: the joystick with two switches, the ROM and the recorder's motor ----
  [[nodiscard]] std::uint8_t read_port_a() const {
    constexpr std::uint8_t kStickContacts = 0x6F;
    constexpr std::uint8_t kKorean = 0x10;
    constexpr std::uint8_t kFine = 0x80;
    return static_cast<std::uint8_t>((~stick_ & kStickContacts) | (korean_switch_ ? kKorean : 0) |
                                     (fine_switch_ ? kFine : 0));
  }
  // The motor's flip-flop, as on the SPC-1000: with Play up the relay is left on for when it goes down.
  [[nodiscard]] bool motor_runs() const { return relay_ && cassette_.play_down(); }
  void write_port_b(std::uint8_t value) {
    if ((port_b_ & ~value & kMotorPulse) != 0 && clock_ - last_pulse_ >= kPulseTicks) {
      relay_ = !cassette_.play_down() || !relay_;
      last_pulse_ = clock_;
      cassette_.motor(relay_);
    }
    port_b_ = value;
  }

  // ---- the 8255's host ----
  void ppi_port_a_output(int value) { printer_.data(static_cast<std::uint8_t>(value)); }
  [[nodiscard]] int ppi_port_a_input() { return 0xFF; }
  // The motor, the tape, the printer's busy line (low: ready), the switch for 80 columns and the vertical pulse.
  [[nodiscard]] int ppi_port_b_input() {
    constexpr int kMotorStopped = 0x01;
    constexpr int kTapeIn = 0x02;
    constexpr int kEighty = 0x10;
    constexpr int kVerticalPulse = 0x80;
    const bool tape = cassette_.playing() && cassette_.ear();
    tape_skip_.seen(tape);
    return (motor_runs() ? 0 : kMotorStopped) | (tape ? kTapeIn : 0) | (eighty_switch_ ? kEighty : 0) |
           (video_.vsync() ? kVerticalPulse : 0);
  }
  void ppi_port_c_output(int latch, bool /*lower_out*/, bool /*upper_out*/) {
    if ((latch & ~port_c_ & kOnePlane) != 0) {
      several_planes_ = true;
    }
    port_c_ = latch;
    video_.set_narrow((latch & kFortyColumns) == 0);
    const bool level = (latch & kTapeOut) == 0;
    cassette_.output(level);
    tape_sound_.set_level(synth_, sound_time(), level);
    printer_.strobe((latch & kPrinterStrobe) == 0);
  }
  [[nodiscard]] int ppi_port_c_pins() { return 0xFF; }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"spc1000"}; }

  Cpu cpu_;
  Spc1500Video video_;
  devices::Ppi8255<Spc1500> ppi_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  SlotBay bay_;
  ParallelPrinter printer_;
  devices::Ay3891x sound_;
  devices::OneBitBeeper tape_sound_{"tape_out"};

  std::vector<std::uint8_t> ipl_;
  std::vector<std::uint8_t> basic_;
  std::vector<std::uint8_t> ram_;
  std::vector<std::size_t> stick_buttons_;
  int cpu_phase_ = 0; // of a tick, in 1/88ths
  int port_c_ = 0;
  bool rom_in_ = true;
  bool several_planes_ = false;
  std::uint8_t port_b_ = kIplRom;
  std::uint8_t stick_ = 0;
  bool relay_ = false;
  std::int64_t last_pulse_ = 0;
  bool accelerate_ = true;
  bool eighty_switch_ = false;
  bool korean_switch_ = true;
  bool fine_switch_ = false;

  Z80TapeSkip tape_skip_{kPollLoops, kLoaderWindow, true};
  Z80Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain video_domain_{"Video RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain pattern_domain_{"Defined characters", std::span<std::uint8_t>{}};
  ByteSpanDomain ipl_domain_{"IPL ROM", std::span<std::uint8_t>{}, false};
  ByteSpanDomain basic_domain_{"BASIC ROM", std::span<std::uint8_t>{}, false};
};

std::uint8_t Link::FetchMemory(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::ReadMemory(std::uint16_t address) {
  machine_->debug_.ram_access(address, false);
  return machine_->peek(address);
}
void Link::WriteMemory(std::uint16_t address, std::uint8_t value) {
  machine_->debug_.ram_access(address, true);
  machine_->ram_[address] = value;
}
std::uint8_t Link::ReadHardware(std::uint16_t port) { return machine_->read_port(port); }
void Link::WriteHardware(std::uint16_t port, std::uint8_t value) { machine_->write_port(port, value); }
void Link::OnExecFetch(std::uint16_t address) { machine_->instruction_start(address); }
void Link::IRQACKCallback() { machine_->cpu_.FlagI = false; }

} // namespace

std::unique_ptr<Core> make_spc1500(const CoreCreateParams& params) { return std::make_unique<Spc1500>(params); }

// Not required, as the SPC-1000 does without them.
std::span<const FirmwareRequirement> spc1500_firmware() {
  static const std::vector<FirmwareRequirement> kFirmware = [] {
    std::vector<FirmwareRequirement> list;
    for (const Rom& rom : kRoms) {
      list.push_back({rom.id, rom.label, false, {{rom.sha1, rom.size, rom.label}}});
    }
    return list;
  }();
  return kFirmware;
}

} // namespace vitrine::cores::spc1000
