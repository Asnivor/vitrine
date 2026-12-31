// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem @ ec485800f8 tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

// Alec Bourque's Uzebox. The ATmega644 runs the game and its linked kernel.
// Each I/O write carries its oscillator clock. The board turns PORTC and PB0
// into a complete field and feeds changes to OCR2A to the stereo synthesiser.
// Timing follows uzem avr8.cpp, with the full 1,440 clocks of each visible line.

#include "cores/uzebox/uzebox.h"

#include "common/crc32.h"
#include "cores/shared/image_file_slot.h"
#include "cores/shared/machine_base.h"
#include "cores/uzebox/sd.h"
#include "devices/cpu/avr8/avr8.h"
#include "devices/storage/program/intel_hex/intel_hex.h"

#include <format>

namespace vitrine::cores {

namespace {

using namespace emu;
namespace chip = devices::avr8;

// uzem HSYNC_PERIOD and VIDEO_LEFT_EDGE. Equalising pulses are half a
// line apart, with the ten-clock tolerance from write_io_x.
constexpr int kClock = 28'636'360;
constexpr int kLineClocks = 1820;
constexpr int kFieldLines = 262;
constexpr int kFrame = kLineClocks * kFieldLines;
constexpr int kHalfLine = kLineClocks / 2;
constexpr int kSyncTolerance = 10;
constexpr int kWidth = 1440;
constexpr int kHeight = 240;
constexpr int kPorch = 168;
constexpr int kFirstLine = -30; // uzem's -38 with eight extra lines at the top
constexpr int kDisplayWidth = 640;
constexpr int kDisplayHeight = 480;

// Controller wiring from the Uzebox schematic. PA0 and PA1 carry the
// two active-low data bits, PA2 latches and PA3 clocks both pads.
constexpr int kPadCount = 2;
constexpr int kPadReleased = 0xffff;
constexpr int kPad1Data = 0x01;
constexpr int kPad2Data = 0x02;
constexpr int kPullUps = chip::kByteMask & ~(kPad1Data | kPad2Data);
constexpr int kPadLatch = 0x04;
constexpr int kPadClock = 0x08;
constexpr int kSyncPin = 0x01;    // PB0
constexpr int kCardSelect = 0x40; // PD6, active low
constexpr int kPwmCentre = 128;
constexpr int kVolumeScale = 2;

// Button order is the order on the wire. The host pad follows the physical positions.
constexpr std::array kButtons = {"B", "Y", "Select", "Start", "Up", "Down", "Left", "Right", "A", "X", "L", "R"};
constexpr std::array kKeyboardBindings = {"Z",    "A",     "Right Shift", "Return", "Up", "Down",
                                          "Left", "Right", "X",           "S",      "Q",  "W"};
constexpr std::array kPadBindings = {"A", "X", "Back", "Start", "Up", "Down", "Left", "Right", "B", "Y", "LB", "RB"};

// The AD725 sees three red, three green and two blue bits on the DAC.
// Expand each component to the full output range before the first frame.
constexpr auto make_palette() {
  constexpr std::uint32_t kRed = 0x07;
  constexpr std::uint32_t kGreen = 0x38;
  constexpr std::uint32_t kBlue = 0xc0;
  constexpr std::uint32_t kOpaque = 0xff000000u;
  constexpr std::uint32_t kFullScale = 255;
  std::array<std::uint32_t, 256> colours{};
  for (std::uint32_t code = 0; code < colours.size(); ++code) {
    const auto red = (code & kRed) * kFullScale / kRed;
    const auto green = (code & kGreen) * kFullScale / kGreen;
    const auto blue = (code & kBlue) * kFullScale / kBlue;
    colours[code] = kOpaque | (red << 16) | (green << 8) | blue;
  }
  return colours;
}

constexpr auto kPalette = make_palette();

using Flash = devices::AvrChip::Flash;

// uzem uzerom.h: the version and target follow the six-byte magic,
// then the length of the flash payload as a little-endian 32-bit integer.
Flash game(std::span<const std::uint8_t> image, const std::string& name, const emu::MessageSink& message) {
  constexpr std::size_t kHeader = 512;
  constexpr std::size_t kVersionOffset = 6;
  constexpr std::size_t kTargetOffset = 7;
  constexpr std::size_t kSizeOffset = 8;
  constexpr std::size_t kCrcOffset = 334; // after the year, the name, the author and the icon
  constexpr int kFormatVersion = 1;
  constexpr int kAtmega644 = 0;
  constexpr std::string_view kSignature = "UZEBOX";

  Flash flash{};
  flash.fill(chip::kErased);
  const bool packaged =
      image.size() >= kSignature.size() && std::equal(kSignature.begin(), kSignature.end(), image.begin());
  if (packaged || name.ends_with(".uze") || name.ends_with(".UZE")) {
    if (!packaged || image.size() < kHeader || image[kVersionOffset] != kFormatVersion ||
        image[kTargetOffset] != kAtmega644) {
      throw std::runtime_error("Expected a UZEBOX game for the ATmega644.");
    }
    const std::size_t length = image[kSizeOffset] | (static_cast<std::size_t>(image[kSizeOffset + 1]) << 8) |
                               (static_cast<std::size_t>(image[kSizeOffset + 2]) << 16) |
                               (static_cast<std::size_t>(image[kSizeOffset + 3]) << 24);
    if (length > image.size() - kHeader) {
      throw std::runtime_error("Truncated Uzebox game.");
    }
    auto program = image.subspan(kHeader, length);
    const std::uint32_t crc = static_cast<std::uint32_t>(image[kCrcOffset]) |
                              (static_cast<std::uint32_t>(image[kCrcOffset + 1]) << 8) |
                              (static_cast<std::uint32_t>(image[kCrcOffset + 2]) << 16) |
                              (static_cast<std::uint32_t>(image[kCrcOffset + 3]) << 24);
    // some files have none
    if (crc != 0 && crc != crc32(program) && message) {
      message("This .uze file is damaged: its program doesn't match its checksum");
    }
    image = program;
  } else if (name.ends_with(".hex") || name.ends_with(".HEX")) {

    // Intel HEX may leave erased gaps between addressed records.
    auto code = devices::read_intel_hex(image);
    if (!code) {
      throw std::runtime_error("Invalid Intel HEX game.");
    }
    for (const auto& part : code->parts) {
      if (part.address + part.bytes.size() > flash.size()) {
        throw std::runtime_error("HEX data outside flash.");
      }
      std::copy(part.bytes.begin(), part.bytes.end(), flash.begin() + part.address);
    }
    return flash;
  }

  if (image.empty() || image.size() > flash.size()) {
    throw std::runtime_error("Expected up to 64K of Uzebox flash.");
  }

  std::copy(image.begin(), image.end(), flash.begin());
  return flash;
}

// The Uzebox board. The AVR calls output at the clock when a port changes. Between
// two writes the DAC holds its last level for every clock, including interrupt entry.
class Uzebox final : public MachineBase, public Debuggable, public Disassembler, public Tracer, public ExecHooks {
  using Cpu = devices::Avr8<Uzebox>;

public:
  explicit Uzebox(const CoreCreateParams& params) : MachineBase("Uzebox", kClock, kFrame), message_(params.message) {
    for (int player = 1; player <= kPadCount; ++player) {
      for (auto name : kButtons) {
        controller_.add_button(std::format("P{} {}", player, name), std::format("Pad {}", player));
      }
    }
    add_power_buttons();

    bay_.attach(game_slot_);
    bay_.attach(card_slot_);
    offer<MediaBay>(bay_);
    offer_debugger(*this);

    add_domain(ram_);
    add_domain(flash_);
    add_domain(eeprom_);
    add_domain(io_);
    add_domain(bus_);
    add_domain(data_);

    put_settings(params.settings);
    cpu_.erase_flash();
    power_on();

    // The test-rom harness supplies images by provider key only. No system firmware.
    if (params.firmware) {
      if (auto rom = params.firmware("uzebox.test")) {
        game_slot_.add(std::move(*rom), "uzebox.bin");
      }
    }
  }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    buttons_.fill(kPadReleased);
    for (std::size_t button = 0; button < kPadCount * kButtons.size(); ++button) {
      if (input.pressed(button)) {
        buttons_[button / kButtons.size()] &= static_cast<std::uint16_t>(~(1 << (button % kButtons.size())));
      }
    }

    // A multi-clock instruction can straddle the frame boundary. MachineBase
    // carries those clocks into the next frame and audio uses the same origin.
    if (reset_held_) {
      advance_clock(kFrame - frame_cycle_);
    } else {
      frame_start_ = cpu_.clocks() - frame_cycle_;
      while (frame_cycle_ < kFrame) {
        if (observe_instructions_ && cpu_.fetching()) {
          observe_instruction();
        }
        advance_clock(cpu_.step());
      }
      cpu_.update_timers();
    }
    return end_frame(flags);
  }

  VideoView video() const override {
    return {picture_.data(), kWidth, kHeight, kWidth, kDisplayWidth, kDisplayHeight, 1};
  }

  void put_settings(const SettingsValues& settings) override {
    gain_ = static_cast<int>(settings.get_int("volume")) * kVolumeScale;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("uzebox", 1, [&] { sync_board(archive); });
  }

  // AVR bus callbacks. Only a PINA read counts as polling the controllers.
  std::uint8_t spi(std::uint8_t value) { return card_.exchange(value); }

  void ram(int address, bool write) {
    if (access_) {
      access_(address, write);
    }
  }

  int pins(int address) {
    if (address == chip::kPinA) {
      polled_ = true;
      return kPullUps | (shift_[0] & kPad1Data) | ((shift_[1] << 1) & kPad2Data);
    }
    return chip::kByteMask;
  }

  void output(int address, int previous, int value, std::int64_t time) {
    if (port_) {
      port_(address, static_cast<std::uint8_t>(value));
    }
    const int falling = previous & ~value;
    const int rising = value & ~previous;

    switch (address) {
    case chip::kPortA:
      if ((falling & kPadLatch) != 0) {
        shift_ = buttons_;
      } else if ((rising & kPadClock) != 0 && (value & kPadLatch) == 0) {
        // The kernel samples with clock low. Advance on the trailing rising edge.
        for (auto& pad : shift_) {
          pad >>= 1;
        }
      }
      break;
    case chip::kPortB:
      if ((rising & kSyncPin) != 0) {
        sync(time);
      }
      break;
    case chip::kDdrC: // DDRC, undriven DAC inputs are black
    case chip::kPortC:
      sample_colour(time, cpu_.peek(chip::kPortC));
      break;
    case chip::kPortD:
      if (((previous ^ value) & kCardSelect) != 0) {
        card_.select((value & kCardSelect) == 0);
      }
      break;
    case chip::kOcr2a:
      // uzem write_io_x treats the fast PWM duty cycle as the sample.
      // Preserve the exact write clock even between horizontal pulses.
      if (cpu_.peek(chip::kTccr2b) != 0) {
        int delta = (value - pwm_sample_) * gain_;
        synth_.add_delta(static_cast<std::uint32_t>(time - frame_start_), delta, delta);
        pwm_sample_ = value;
      }
      break;
    default:
      break;
    }
  }

private:
  void sync_board(StateArchive& archive) {
    game_slot_.sync_state(archive);
    card_slot_.sync_state(archive);
    card_.sync_state(archive);
    cpu_.sync_state(archive);
    archive.sync_array("shift", std::span(shift_));
    archive.sync_array("picture", std::span(picture_));
    archive.sync_array("raster", std::span(raster_));
    archive.sync("line", line_);
    archive.sync("edge", sync_clock_);
    archive.sync("dot", next_sample_);
    archive.sync("sample", pwm_sample_);
  }

  // The DAC holds its previous value until the end of the instruction.
  // A span fill keeps one sample per clock without a callback every clock.
  void sample_colour(std::int64_t time, int colour) {
    if (line_ < 0 || line_ >= kHeight) {
      return;
    }
    int end = static_cast<int>(std::clamp<std::int64_t>(time - sync_clock_ - kPorch, 0, kWidth));
    if (end > next_sample_) {
      std::fill_n(raster_.data() + line_ * kWidth + next_sample_, end - next_sample_,
                  kPalette[colour & cpu_.peek(chip::kDdrC)]);
      next_sample_ = end;
    }
  }

  void sync(std::int64_t time) {
    sample_colour(time, cpu_.peek(chip::kPortC));
    // Equalising pulses are half a line apart. Lock once per field, not on
    // every half-line. uzem starts 38 pulses before its 224 visible rows.
    auto period = time - sync_clock_;
    if (line_ >= kHeight && period >= kHalfLine - kSyncTolerance && period <= kHalfLine + kSyncTolerance) {
      line_ = kFirstLine;
    } else if (line_ < kHeight && ++line_ == kHeight) {
      picture_.swap(raster_);
    }
    next_sample_ = 0;
    sync_clock_ = time;
  }

  // Slot restore is followed by the archived flash and EEPROM. Reset
  // and erase only when the user actually changes the game.
  void change_game(std::span<const std::uint8_t> image, const std::string& name, bool restored) {
    if (restored) {
      return;
    }
    cpu_.erase_flash();
    if (!image.empty()) {
      cpu_.set_flash(game(image, name, message_));
    }
    cpu_.erase_eeprom();
    power_on();
  }

  void power_on() override {
    cpu_.clear_data();
    std::ranges::fill(picture_, kPalette[0]);
    std::ranges::fill(raster_, kPalette[0]);
    reset_line();
  }

  void reset_line() override {
    cpu_.reset();
    card_.select(false);
    shift_.fill(kPadReleased);
    line_ = kHeight;
    next_sample_ = 0;
    sync_clock_ = 0;
    synth_.clear();
    pwm_sample_ = kPwmCentre;
  }

  // AVR uses word addresses for execution. The debugger, disassembler
  // and execution hooks all report byte addresses on the flash bus.
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values = {{"PC", cpu_.pc() * static_cast<unsigned>(chip::kWordBytes), 16},
                                         {"SP", static_cast<unsigned>(cpu_.word_register(chip::kSp)), 16},
                                         {"SREG", cpu_.peek(chip::kSreg)}};
    for (int number = 0; number < chip::kRegisterCount; ++number) {
      values.push_back({"R" + std::to_string(number), cpu_.peek(number)});
    }
    return values;
  }

  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.set_pc(static_cast<std::uint16_t>((value >> 1) & chip::kPcMask));
      return true;
    }
    if (name == "SP") {
      cpu_.set_word_register(chip::kSp, static_cast<int>(value & chip::kWordMask));
      return true;
    }
    if (name == "SREG") {
      cpu_.data_bus()[chip::kSreg] = static_cast<std::uint8_t>(value);
      return true;
    }
    for (int number = 0; number < chip::kRegisterCount; ++number) {
      if (name == "R" + std::to_string(number)) {
        cpu_.data_bus()[number] = static_cast<std::uint8_t>(value);
        return true;
      }
    }
    return false;
  }

  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }

  std::string cpu_name() const override { return "ATmega644"; }

  std::string pc_register() const override { return "PC"; }

  Disassembly disassemble(std::uint64_t address) const override {
    int word = static_cast<int>((address >> 1) & chip::kPcMask);
    return devices::disassemble_avr8(static_cast<std::uint16_t>(address), cpu_.flash_word(word),
                                     cpu_.flash_word(word + 1));
  }

  std::string trace_header() const override { return "PC    instruction    SP SREG"; }

  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_ = std::move(sink);
    update_hook_state();
  }

  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_ = std::move(hook);
    update_hook_state();
  }

  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    update_hook_state();
    return true;
  }

  bool set_port_write_hook(std::function<void(std::uint64_t, std::uint8_t)> hook) override {
    port_ = std::move(hook);
    return true;
  }

  bool set_ram_access_hook(std::function<void(std::uint64_t, bool)> hook) override {
    access_ = std::move(hook);
    return true;
  }

  void update_hook_state() { observe_instructions_ = exec_ || step_ || trace_; }

  void observe_instruction() {
    const auto pc = cpu_.pc() * static_cast<unsigned>(chip::kWordBytes);
    if (exec_) {
      exec_(pc);
    }
    if (step_) {
      step_({pc, static_cast<unsigned>(cpu_.word_register(chip::kSp)), cpu_.entered_interrupt()});
    }
    if (trace_) {
      if (cpu_.entered_interrupt()) {
        trace_({"====IRQ====", {}});
      }
      trace_({std::format("{:04X}  {}", pc, disassemble(pc).text),
              std::format("{:04X} {:02X}", cpu_.word_register(chip::kSp), cpu_.peek(chip::kSreg))});
    }
  }

  std::function<void(const TraceLine&)> trace_{};
  std::function<void(const Step&)> step_{};
  std::function<void(std::uint64_t)> exec_{};
  std::function<void(std::uint64_t, std::uint8_t)> port_{};
  std::function<void(std::uint64_t, bool)> access_{};
  bool observe_instructions_ = false;

  Cpu cpu_{*this};
  int gain_ = 0;
  int pwm_sample_ = kPwmCentre;

  int line_ = kHeight;
  int next_sample_ = 0;
  std::int64_t sync_clock_ = 0;
  std::int64_t frame_start_ = 0;

  std::array<std::uint16_t, kPadCount> buttons_{};
  std::array<std::uint16_t, kPadCount> shift_{};
  std::vector<std::uint32_t> picture_ = std::vector<std::uint32_t>(kWidth * kHeight);
  std::vector<std::uint32_t> raster_ = picture_;

  uzebox::Card card_{};
  SlotBay bay_{};
  emu::MessageSink message_;

  ImageSlot game_slot_{{"game", "Game", {"uze", "hex", "bin"}, false},
                       [](auto image, const auto& name) {
                         static_cast<void>(game(image, name, emu::MessageSink{}));
                       },
                       [this](auto image, const auto& name, bool restored) { change_game(image, name, restored); }};
  ImageFileSlot card_slot_{{"sd", "SD card", {"img"}, false},
                           [this](auto image, bool) { card_.insert(std::move(image)); }};
  ByteSpanDomain ram_{"RAM", cpu_.ram()};
  ByteSpanDomain flash_{"Flash", cpu_.flash(), false};
  ByteSpanDomain eeprom_{"EEPROM", cpu_.eeprom()};
  ByteSpanDomain io_{"I/O registers", cpu_.io_registers(), false};

  // The debugger fetches instruction bytes on the program bus.
  ByteSpanDomain bus_{"System Bus", cpu_.flash(), false};
  ByteSpanDomain data_{"Data Bus", cpu_.data_bus(), false};
};

class UzeboxFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{
        "uzebox",
        "",
        "Uzebox",
        "Uzebox",
        "uzem authors, Vitrine contributors",
        "An open-source 8-bit console whose games generate NTSC video and sound in software on a single AVR.",
        "Alec Bourque",
        2008};
    return kInfo;
  }

  std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {{"", "Atmel ATmega644 AVR, 28.63636 MHz", "AD725 NTSC, 256 colours",
                                             "8-bit PWM", "4K RAM, 64K flash, 2K EEPROM",
                                             "UZE, Intel HEX, binary, SD card"}};
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "Timer 2 PWM output.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override { return {}; }

  std::map<std::string, std::string> default_bindings() const override {
    std::map<std::string, std::string> result;
    for (std::size_t button = 0; button < kButtons.size(); ++button) {
      result[std::string("P1 ") + kButtons[button]] =
          std::format("{}, Pad1 {}", kKeyboardBindings[button], kPadBindings[button]);
      result[std::string("P2 ") + kButtons[button]] = std::format("Pad2 {}", kPadBindings[button]);
    }
    return result;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Uzebox>(params);
  }
};

} // namespace

const emu::CoreFactory& uzebox_factory() {
  static const UzeboxFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
