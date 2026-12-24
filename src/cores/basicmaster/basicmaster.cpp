// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Hitachi Basic Master Jr (MB-6885, 1982), the last of the line that began in 1978 with Japan's first home
// computer: an HD46800 at 0.75 MHz, a screen of 32x24 characters or 256x192 dots, a five-bit converter for sound and,
// in ROM, a BASIC and a machine code monitor. RAM lies under the ROMs, and a program can switch to it.
//
//   0000  RAM; the screen's characters at 0100 and its dots wherever EFE0 says
//   B000  BASIC
//   E000  the printer's ROM
//   E890  the colour adapter (MP-1710)
//   EE00  the devices: the cassette, the sound, the keyboard, the timer and the memory's switches
//   F000  the monitor
//
// Written from Enri's notes and circuit diagrams (cmpslv3.stars.ne.jp), from what the ROMs do and from facts in MAME's
// driver (src/mame/hitachi/bmjr.cpp, BSD-3-Clause). See docs/basicmaster.md.

#include "cores/basicmaster/basicmaster.h"

#include "cores/basicmaster/keyboard.h"
#include "cores/basicmaster/tape_input.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/cassette.h"
#include "cores/shared/m6800_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/m6801/m6801.h"
#include "devices/sound/dac/dac8.h"
#include "devices/storage/tape/formats/bmjr_tape/bmjr_tape.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// A character of the picture takes one cycle of the processor's.
constexpr int kCyclesPerLine = 48;
constexpr int kLines = 262;
constexpr int kFrameCycles = kCyclesPerLine * kLines;
constexpr int kClockHz = kFrameCycles * 60;

constexpr int kColumns = 32;
constexpr int kRows = 24;
constexpr int kCharacterSize = 8;
constexpr int kPictureLines = kRows * kCharacterSize;
constexpr int kSideBorder = 32;
constexpr int kTopBorder = 24;
constexpr int kVisibleDots = 320;
constexpr int kVisibleLines = 240;
constexpr int kTimerLine = kTopBorder + kPictureLines; // the interrupt comes 60 times a second, as the picture ends

constexpr std::size_t kSmallRam = 0x4000;
constexpr std::size_t kLargeRam = 0x10000;
constexpr std::uint16_t kScreen = 0x0100;
constexpr std::size_t kScreenSize = 0x300; // the characters', and the colour adapter's memory beside it
constexpr std::uint16_t kGraphics = 0x0900;
constexpr std::uint16_t kGraphicsStep = 0x0200;

constexpr std::uint16_t kBasicBase = 0xB000;
constexpr std::uint16_t kPrinterRomBase = 0xE000;
constexpr std::uint16_t kPrinterRomEnd = 0xE800;
constexpr std::uint16_t kDeviceBase = 0xEE00;
constexpr std::uint16_t kMonitorBase = 0xF000;
constexpr std::size_t kFontSize = 0x800;

// The colour adapter's registers.
constexpr std::uint16_t kColourLatch = 0xE890; // the text's colour in bits 0-2, the paper's in bits 4-6
constexpr std::uint16_t kBorderColour = 0xE891;
constexpr std::uint16_t kColourOn = 0xE892;

// The devices.
constexpr std::uint16_t kMotorOff = 0xEE00; // for either, reading does as well as writing
constexpr std::uint16_t kMotorOn = 0xEE20;
constexpr std::uint16_t kReverse = 0xEE40;
constexpr std::uint16_t kTapeAndSound = 0xEE80;
constexpr std::uint16_t kKeyboard = 0xEEC0;
constexpr std::uint16_t kTimer = 0xEF00;
constexpr std::uint16_t kTrace = 0xEF40;
constexpr std::uint16_t kBreak = 0xEF80;
constexpr std::uint16_t kBanks = 0xEFD0;
constexpr std::uint16_t kScreenMode = 0xEFE0;

constexpr std::uint8_t kTopBit = 0x80;
constexpr std::uint8_t kBasicIsRam = 0x01; // of the memory's switches
constexpr std::uint8_t kDevicesAreRam = 0x02;
constexpr std::uint8_t kMonitorIsRam = 0x04;
constexpr std::uint8_t kBreakInterrupts = 0x80; // of what is written to the keyboard
constexpr std::size_t kKeyLines = 13;

// The monitor's G steps one instruction of the program it starts, through this interrupt, to put a breakpoint on the
// instruction it starts at: it reads the trace register and returns, and is back after one instruction.
constexpr int kTraceInstructions = 3; // the reading, the return and the program's

// The monitor's routine that reads a byte from the cassette, and how it begins: PSHB / CLI / BSR F794 / BCS F763 /
// SEI / LDAB #6 / JSR F580 / BSR F794 / BCS F763.
constexpr std::uint16_t kByteReader = 0xF762;
constexpr std::array<std::uint8_t, 16> kByteReaderCode = {0x37, 0x0E, 0x8D, 0x2E, 0x25, 0xFB, 0x0F, 0xC6,
                                                          0x06, 0xBD, 0xF5, 0x80, 0x8D, 0x24, 0x25, 0xF1};
constexpr std::uint16_t kTapeSum = 0x5B;
constexpr int kAcceleratedByteCycles = 100; // what a byte costs the machine when the tape is hurried

// Green, red and blue are bits 2, 1 and 0.
constexpr std::array<std::uint32_t, 8> kColours = {0xFF000000, 0xFF0000FF, 0xFFFF0000, 0xFFFF00FF,
                                                   0xFF00FF00, 0xFF00FFFF, 0xFFFFFF00, 0xFFFFFFFF};
constexpr std::uint8_t kPlainColours = 0x07; // white on black

struct RomPart {
  const char* firmware;
  const char* label;
  std::size_t size;
  std::uint16_t address;
  const char* sha1;
};
constexpr std::array<RomPart, 3> kRoms = {{
    {"basicmaster.basic", "Basic Master Jr BASIC", 0x3000, kBasicBase, "cdb3535663090f5bcaba20b1dbf1f34724ef6a5f"},
    {"basicmaster.printer", "Basic Master Jr printer ROM", 0x800, kPrinterRomBase,
     "b8dd5348790d76961b6bdef41cfea371fdbcd93d"},
    {"basicmaster.monitor", "Basic Master Jr monitor", 0x1000, kMonitorBase,
     "be747bc40fdca66b040e0f792b05fcd43a1565ce"},
}};
constexpr RomPart kFont{"basicmaster.font", "Basic Master Jr characters", kFontSize, 0,
                        "d7c7dd57d6fc3b3d44f14c32182717a48e24587f"};

std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name) {
  if (devices::is_s_record_program(image)) {
    const std::string_view title = name.substr(0, name.rfind('.'));
    return devices::read_bmjr_tape(devices::bmjr_tape_of(devices::read_s_record_program(image), title));
  }
  return devices::read_bmjr_tape(image);
}

// The machine. Its one clock is the processor's, which the picture shares.
class BasicMaster final : public MachineBase, private OnScreenKeyboard {
  using Cpu = devices::M6800<BasicMaster>;
  friend Cpu;

public:
  explicit BasicMaster(const CoreCreateParams& params)
      : MachineBase("Hitachi Basic Master Jr", kClockHz, kFrameCycles), cpu_(*this),
        keyboard_(controller_, basicmaster::keyboard_rows()), cassette_({"bin", "s"}, read_tape, clock_, kClockHz),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    for (const RomPart& part : kRoms) {
      const auto data = load_rom(params, part);
      std::copy(data.begin(), data.end(), rom_.begin() + part.address);
    }
    font_ = load_rom(params, kFont);
    ram_.resize(params.sync_settings.get_string("ram") == "16" ? kSmallRam : kLargeRam);
    colour_fitted_ = params.sync_settings.get_bool("colour");
    accelerate_ = params.sync_settings.get_bool("accelerate");
    monitor_is_known_ =
        std::equal(kByteReaderCode.begin(), kByteReaderCode.end(), rom_.begin() + kByteReader);

    alphabet_ = keyboard_.key_index(basicmaster::kAlphabetKey);
    shift_ = keyboard_.key_index(basicmaster::kShiftKey);
    kana_shift_ = keyboard_.key_index(basicmaster::kKanaShiftKey);
    kana_ = keyboard_.key_index(basicmaster::kKanaKey);
    break_ = keyboard_.key_index(basicmaster::kBreakKey);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));

    ram_domain_.rebind(std::span<std::uint8_t>(ram_));
    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(colour_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<TapeDeckStatus>(cassette_);
    offer<DriveLight>(cassette_);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    cassette_.sample(input);
    if (keyboard_.pressed(break_) && !break_held_) {
      break_pressed_ = true;
      if ((keyboard_line_ & kBreakInterrupts) != 0) {
        interrupt_at_once();
      }
    }
    break_held_ = keyboard_.pressed(break_);
    next_line_ = 0;
    while (frame_cycle_ < frame_cycles_) {
      if (reset_held_) {
        run_devices(1);
      } else {
        step();
      }
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVisibleDots, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    sound_.set_volume(static_cast<int>(settings.get_int("volume")));
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("basicmaster", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("colours", std::span(colours_));
      archive.sync("banks", banks_);
      archive.sync("screen_mode", screen_mode_);
      archive.sync("reversed", reversed_);
      archive.sync("colour_latch", colour_latch_);
      archive.sync("border", border_);
      archive.sync("colour_on", colour_on_);
      archive.sync("keyboard_line", keyboard_line_);
      archive.sync("timer", timer_);
      archive.sync("break_pressed", break_pressed_);
      archive.sync("break_held", break_held_);
      archive.sync("trace", trace_);
      cpu_.sync_state(archive);
      tape_input_.sync_state(archive);
      sound_.sync_state(archive);
      cassette_.sync_state(archive);
    });
  }

private:
  [[nodiscard]] static std::vector<std::uint8_t> load_rom(const CoreCreateParams& params, const RomPart& part) {
    auto data = params.firmware ? params.firmware(part.firmware) : std::nullopt;
    if (!data || data->size() != part.size) {
      throw std::runtime_error(std::string("The Basic Master Jr needs its firmware (") + part.label +
                               "): see the firmware manager.");
    }
    return {data->begin(), data->end()};
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    colours_.fill(kPlainColours);
    reset_line();
    cpu_.power_on();
  }
  void reset_line() override {
    banks_ = 0;
    screen_mode_ = 0;
    reversed_ = false;
    colour_latch_ = kPlainColours;
    border_ = 0;
    colour_on_ = false;
    keyboard_line_ = 0;
    timer_ = false;
    break_pressed_ = false;
    trace_ = 0;
    cassette_.motor(false);
    tape_input_.reset();
    cpu_.reset();
  }

  // ---- time ----
  void step() {
    if (accelerate_ && cpu_.PC == kByteReader && cassette_.playing() && hurry_tape()) {
      return;
    }
    cpu_.set_irq(timer_);
    run_devices(cpu_.step());
    if (trace_ > 0) {
      --trace_;
      if (trace_ == 0) {
        interrupt_at_once();
      }
    }
  }
  void interrupt_at_once() {
    cpu_.set_nmi(true);
    cpu_.set_nmi(false);
  }
  void run_devices(int cycles) {
    advance_clock(cycles);
    if (cassette_.playing()) {
      tape_input_.run(cassette_.ear(), clock_);
    }
    while (next_line_ < kLines && frame_cycle_ >= next_line_ * kCyclesPerLine) {
      if (next_line_ == kTimerLine) {
        timer_ = true;
      }
      draw_line(next_line_);
      ++next_line_;
    }
  }

  // Where the monitor is about to read a byte, takes it off the tape at once and returns to the monitor's caller.
  [[nodiscard]] bool hurry_tape() {
    if (!monitor_is_known_ || (banks_ & kMonitorIsRam) != 0) {
      return false;
    }
    const auto value = tape_input_.take_byte(cassette_.deck(), clock_);
    if (!value) {
      return false;
    }
    cpu_.A = *value;
    ram_[kTapeSum] = static_cast<std::uint8_t>(ram_[kTapeSum] + *value);
    cpu_.CC = static_cast<std::uint8_t>(cpu_.CC & ~Cpu::CC_I);
    const auto high = static_cast<std::uint16_t>(cpu_.S + 1);
    const auto low = static_cast<std::uint16_t>(cpu_.S + 2);
    cpu_.PC = static_cast<std::uint16_t>((peek(high) << 8) | peek(low));
    cpu_.S = low;
    run_devices(kAcceleratedByteCycles);
    return true;
  }

  // ---- memory ----
  [[nodiscard]] bool is_rom(std::uint16_t address) const {
    if (address >= kMonitorBase) {
      return (banks_ & kMonitorIsRam) == 0;
    }
    if (address >= kPrinterRomBase) {
      return address < kPrinterRomEnd && (banks_ & kDevicesAreRam) == 0;
    }
    return address >= kBasicBase && (banks_ & kBasicIsRam) == 0;
  }
  // Between the printer's ROM and the devices there is only the colour adapter, which can't be read.
  [[nodiscard]] bool is_gap(std::uint16_t address) const {
    return address >= kPrinterRomEnd && address < kDeviceBase && (banks_ & kDevicesAreRam) == 0;
  }
  [[nodiscard]] static bool is_device(std::uint16_t address) {
    return address >= kDeviceBase && address < kMonitorBase;
  }

  // Without the effects that reading has.
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (is_device(address)) {
      return address == kBanks ? banks_ : std::uint8_t{0xFF};
    }
    if (is_rom(address)) {
      return rom_[address];
    }
    return is_gap(address) || address >= ram_.size() ? std::uint8_t{0xFF} : ram_[address];
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (is_device(address) || address >= ram_.size()) {
      return;
    }
    ram_[address] = value;
    if (address >= kScreen && address < kScreen + kScreenSize) {
      colours_[address - kScreen] = colour_latch_;
    }
  }

  // ---- the processor's bus ----
  [[nodiscard]] std::uint8_t read(std::uint16_t address) {
    if (is_device(address)) {
      return read_device(address);
    }
    if (!cpu_.opcode_fetch()) {
      debug_.ram_access(address, false);
    }
    return peek(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (is_device(address)) {
      debug_.port_write(address, value);
      write_device(address, value);
      return;
    }
    if (colour_fitted_ && address >= kColourLatch && address <= kColourOn) {
      debug_.port_write(address, value);
      write_colour(address, value);
      return;
    }
    debug_.ram_access(address, true);
    poke(address, value);
  }
  void instruction_start(std::uint16_t address) { debug_.instruction(address); }
  void interrupt_taken(std::uint16_t) { debug_.interrupt(); }

  [[nodiscard]] std::uint8_t read_device(std::uint16_t address) {
    switch (address) {
    case kMotorOff:
    case kMotorOn:
      cassette_.motor(address == kMotorOn);
      return 0xFF;
    case kTapeAndSound:
      return tape_input_.one() ? kTopBit : std::uint8_t{0};
    case kKeyboard:
      polled_ = true;
      return read_keyboard();
    case kTimer: {
      const std::uint8_t value = timer_ ? kTopBit : std::uint8_t{0};
      timer_ = false;
      return value;
    }
    case kTrace:
      trace_ = kTraceInstructions;
      return 0xFF;
    case kBreak: {
      const std::uint8_t value = break_pressed_ ? kTopBit : std::uint8_t{0};
      break_pressed_ = false;
      return value;
    }
    case kBanks:
      return banks_;
    default:
      return 0xFF;
    }
  }
  [[nodiscard]] std::uint8_t read_keyboard() const {
    const std::size_t line = keyboard_line_ & 0x0F;
    std::uint32_t down = line < kKeyLines ? keyboard_.line(line) & 0x0F : 0;
    down |= keyboard_.pressed(alphabet_) ? 0x10 : 0;
    down |= keyboard_.pressed(shift_) ? 0x20 : 0;
    down |= keyboard_.pressed(kana_shift_) ? 0x40 : 0;
    down |= keyboard_.pressed(kana_) ? 0x80 : 0;
    return static_cast<std::uint8_t>(~down & 0xFF);
  }

  void write_device(std::uint16_t address, std::uint8_t value) {
    switch (address) {
    case kMotorOff:
    case kMotorOn:
      cassette_.motor(address == kMotorOn);
      break;
    case kReverse:
      reversed_ = (value & kTopBit) != 0;
      break;
    case kTapeAndSound:
      cassette_.output((value & 1) != 0);
      play((value >> 1) & 0x1F);
      break;
    case kKeyboard:
      keyboard_line_ = value;
      break;
    case kBanks:
      banks_ = value;
      break;
    case kScreenMode:
      screen_mode_ = value;
      break;
    default:
      break;
    }
  }
  void write_colour(std::uint16_t address, std::uint8_t value) {
    if (address == kColourLatch) {
      colour_latch_ = value;
    } else if (address == kBorderColour) {
      border_ = value;
    } else {
      colour_on_ = (value & 1) != 0;
    }
  }

  // The converter's five bits, whose silence is zero: the loudest is half of what the synthesizer takes.
  void play(int level) {
    const int cycle = frame_cycle_ + cpu_.instruction_cycles() - 1;
    const auto time = static_cast<std::uint32_t>(std::clamp(cycle, 0, frame_cycles_ - 1));
    constexpr int kMiddle = 0x80;
    sound_.set_both(synth_, time, static_cast<std::uint8_t>(kMiddle + level * 4));
  }

  // ---- the picture ----
  void draw_line(int line) {
    if (line >= kVisibleLines) {
      return;
    }
    std::uint32_t* out = framebuffer_.data() + static_cast<std::ptrdiff_t>(line) * kVisibleDots;
    std::fill_n(out, kVisibleDots, kColours[colour_on_ ? border_ & 7 : 0]);
    const int picture_line = line - kTopBorder;
    if (picture_line < 0 || picture_line >= kPictureLines) {
      return;
    }
    out += kSideBorder;
    const int first_cell = picture_line / kCharacterSize * kColumns;
    const std::size_t graphics = static_cast<std::size_t>(kGraphics) +
                                 static_cast<std::size_t>(screen_mode_ & 0x0F) * kGraphicsStep +
                                 static_cast<std::size_t>(picture_line) * kColumns;
    for (int column = 0; column < kColumns; ++column) {
      const auto cell = static_cast<std::size_t>(first_cell + column);
      int bits = 0;
      if ((screen_mode_ & kTopBit) != 0) {
        const std::size_t address = graphics + static_cast<std::size_t>(column);
        bits = address < ram_.size() ? ram_[address] : 0xFF;
      } else {
        bits = font_[static_cast<std::size_t>(ram_[kScreen + cell] * kCharacterSize + picture_line % kCharacterSize)];
      }
      if (reversed_) {
        bits = ~bits;
      }
      const int colours = colour_on_ ? colours_[cell] : kPlainColours;
      const std::uint32_t text = kColours[static_cast<std::size_t>(colours & 7)];
      const std::uint32_t paper = kColours[static_cast<std::size_t>((colours >> 4) & 7)];
      for (int dot = 0; dot < kCharacterSize; ++dot) {
        *out = ((bits << dot) & 0x80) != 0 ? text : paper;
        ++out;
      }
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"basicmaster"}; }

  Cpu cpu_;
  MatrixKeyboard keyboard_;
  Cassette cassette_;
  basicmaster::TapeInput tape_input_{kClockHz};
  SlotBay bay_;
  devices::Dac8 sound_{"sound"};

  std::vector<std::uint8_t> ram_;
  std::vector<std::uint8_t> rom_ = std::vector<std::uint8_t>(0x10000, std::uint8_t{0xFF});
  std::vector<std::uint8_t> font_;
  std::array<std::uint8_t, kScreenSize> colours_{};
  std::vector<std::uint32_t> framebuffer_ =
      std::vector<std::uint32_t>(static_cast<std::size_t>(kVisibleDots) * kVisibleLines, kColours[0]);

  bool colour_fitted_ = true;
  bool accelerate_ = true;
  bool monitor_is_known_ = false;
  std::size_t alphabet_ = 0;
  std::size_t shift_ = 0;
  std::size_t kana_shift_ = 0;
  std::size_t kana_ = 0;
  std::size_t break_ = 0;

  std::uint8_t banks_ = 0;
  std::uint8_t screen_mode_ = 0;
  bool reversed_ = false;
  std::uint8_t colour_latch_ = kPlainColours;
  std::uint8_t border_ = 0;
  bool colour_on_ = false;
  std::uint8_t keyboard_line_ = 0;
  bool timer_ = false; // the interrupt, until it is read
  bool break_pressed_ = false;
  bool break_held_ = false;
  int trace_ = 0;     // instructions until the trace interrupt
  int next_line_ = 0; // of the picture to draw, in this frame

  M6800Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain colour_domain_{"Colour RAM", std::span<std::uint8_t>(colours_)};
  ByteSpanDomain rom_domain_{"ROM", std::span<std::uint8_t>(rom_), false};
};

class BasicMasterFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"basicmaster",
                                "",
                                "Hitachi Basic Master",
                                "Hitachi Basic Master",
                                "Vitrine contributors",
                                "The Basic Master Jr, last of the line that began in 1978 with Japan's first home "
                                "computer: 256x192 dots, a machine code monitor, and colour from an adapter.",
                                "Hitachi",
                                1982};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "Hitachi HD46800 (Motorola 6800), 0.75 MHz", "discrete logic, 256x192; MP-1710 colour adapter",
         "5-bit DAC", "64K", "cassette"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "The MB-6885. The ROMs of the models before it have not been preserved.",
                      "mb6885", {{"mb6885", "Basic Master Jr (MB-6885)"}});
      schema.add_enum("ram", "RAM",
                      "16K inside; with the memory expansion, 64K, some of it under the ROMs. Most programs need it.",
                      "64", {{"16", "16K"}, {"64", "64K"}});
      schema.add_bool("colour", "Colour adapter", "The MP-1710, which gives each character two of eight colours.",
                      true);
      schema.add_bool("accelerate", "Accelerate cassette loading",
                      "The monitor takes each byte off a playing tape at once; the memory loaded is identical. Off, a "
                      "tape loads in real time, at 300 baud.",
                      true);
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The converter's music, and the cassette's signal, which it plays too.",
                     75, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = [] {
      std::vector<FirmwareRequirement> list;
      const auto add = [&list](const RomPart& part) {
        list.push_back({part.firmware, part.label, true, {{part.sha1, part.size, part.label}}});
      };
      for (const RomPart& part : kRoms) {
        add(part);
      }
      add(kFont);
      return list;
    }();
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(basicmaster::keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<BasicMaster>(params);
  }
};

} // namespace

const emu::CoreFactory& basicmaster_factory() {
  static const BasicMasterFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
