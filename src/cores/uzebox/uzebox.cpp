// SPDX-License-Identifier: MIT
// Copyright (c) 2008-2016 David Etherton, Eric Anderton, Alec Bourque (Uze), Filipe Rinaldi,
// Sandor Zsuga (Jubatian), Matt Pandina (Artcfox)
// Derived from: uzem tools/uzem/avr8.cpp
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/uzebox/uzebox.h"

#include "cores/shared/image_file_slot.h"
#include "cores/shared/machine_base.h"
#include "cores/uzebox/sd.h"
#include "devices/cpu/avr8/avr8.h"
#include "devices/storage/program/intel_hex/intel_hex.h"

#include <format>

namespace vitrine::cores {
namespace {
using namespace emu;
constexpr int kClock = 28'636'360, kLine = 1820, kFrame = kLine * 262;
constexpr int kWidth = 1440, kHeight = 240, kPorch = 168;
constexpr std::array kButtons = {"B", "Y", "Select", "Start", "Up", "Down", "Left", "Right", "A", "X", "L", "R"};
constexpr std::array kKeys = {"Z", "A", "Right Shift", "Return", "Up", "Down", "Left", "Right", "X", "S", "Q", "W"};
constexpr std::array kPad = {"A", "X", "Back", "Start", "Up", "Down", "Left", "Right", "B", "Y", "LB", "RB"};

using Flash = std::array<std::uint8_t, 65536>;
Flash game(std::span<const std::uint8_t> image, const std::string& name) {
  Flash flash;
  flash.fill(255);
  constexpr std::size_t kHeader = 512;
  bool packaged = image.size() >= 6 && std::equal(image.begin(), image.begin() + 6, "UZEBOX");
  if (packaged || name.ends_with(".uze") || name.ends_with(".UZE")) {
    if (!packaged || image.size() < kHeader || image[6] != 1 || image[7] != 0) {
      throw std::runtime_error("Expected a UZEBOX game for the ATmega644.");
    }
    std::size_t length = image[8] + 256u * image[9] + 65536u * image[10] + 16777216u * image[11];
    if (length > image.size() - kHeader) {
      throw std::runtime_error("Truncated Uzebox game.");
    }
    image = image.subspan(kHeader, length);
  } else if (name.ends_with(".hex") || name.ends_with(".HEX")) {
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
  explicit Uzebox(const CoreCreateParams& params) : MachineBase("Uzebox", kClock, kFrame) {
    for (int i = 1; i <= 2; ++i) {
      for (auto name : kButtons) {
        controller_.add_button(std::format("P{} {}", i, name), std::format("Pad {}", i));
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
    cpu_.flash_.fill(255);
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
    buttons_.fill(65535);
    for (std::size_t i = 0; i < 24; ++i) {
      if (input.pressed(i)) {
        buttons_[i / 12] &= static_cast<std::uint16_t>(~(1 << (i % 12)));
      }
    }
    if (reset_held_) {
      advance_clock(kFrame - frame_cycle_);
    } else {
      frame_start_ = cpu_.time_ - frame_cycle_;
      while (frame_cycle_ < kFrame) {
        if (observe_ && cpu_.fetching()) {
          before_step();
        }
        advance_clock(cpu_.step());
      }
      cpu_.timers();
    }
    return end_frame(flags);
  }
  VideoView video() const override { return {picture_.data(), kWidth, kHeight, kWidth, 640, 480, 1}; }
  void put_settings(const SettingsValues& settings) override {
    gain_ = static_cast<int>(settings.get_int("volume")) * 2;
  }
  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("uzebox", 1, [&] {
      game_slot_.sync_state(archive);
      card_slot_.sync_state(archive);
      card_.sync_state(archive);
      cpu_.sync_state(archive);
      archive.sync_array("shift", std::span(shift_));
      archive.sync_array("picture", std::span(picture_));
      archive.sync_array("raster", std::span(raster_));
      archive.sync("line", line_);
      archive.sync("edge", edge_);
      archive.sync("dot", dot_);
      archive.sync("sample", sample_);
    });
  }
  std::uint8_t spi(std::uint8_t value) { return card_.exchange(value); }
  void ram(int address, bool write) {
    if (access_) {
      access_(address, write);
    }
  }
  int pins(int address) {
    if (address == Cpu::kPinA) {
      polled_ = true;
      return 0xfc | (shift_[0] & 1) | ((shift_[1] & 1) << 1);
    }
    return 255;
  }
  void output(int address, int old, int value, std::int64_t time) {
    if (port_) {
      port_(address, static_cast<std::uint8_t>(value));
    }
    int falling = old & ~value;
    switch (address) {
    case Cpu::kPortA:
      if ((falling & 4) != 0) {
        shift_ = buttons_;
      } else if ((old & 8) == 0 && (value & 8) != 0 && (value & 4) == 0) {
        // The kernel samples with clock low. Advance on the trailing rising edge.
        for (auto& pad : shift_) {
          pad >>= 1;
        }
      }
      break;
    case Cpu::kPortB:
      if ((old & 1) == 0 && (value & 1) != 0) {
        sync(time);
      }
      break;
    case Cpu::kPortC - 1: // DDRC, undriven DAC inputs are black
    case Cpu::kPortC:
      paint(time, cpu_.data_[Cpu::kPortC]);
      break;
    case Cpu::kPortD:
      if (((old ^ value) & 64) != 0) {
        card_.select((value & 64) == 0);
      }
      break;
    case Cpu::kOcr2a:
      if (cpu_.data_[Cpu::kTccr2b] != 0) {
        int delta = (value - sample_) * gain_;
        synth_.add_delta(static_cast<std::uint32_t>(time - frame_start_), delta, delta);
        sample_ = value;
      }
      break;
    default:
      break;
    }
  }

private:
  static constexpr auto kPalette = [] {
    std::array<std::uint32_t, 256> result{};
    for (std::uint32_t i = 0; i < 256; ++i) {
      result[i] = 0xff000000u | ((i & 7) * 255 / 7 << 16) | ((i >> 3 & 7) * 255 / 7 << 8) | (i >> 6) * 85;
    }
    return result;
  }();
  void paint(std::int64_t time, int colour) {
    if (line_ < 0 || line_ >= kHeight) {
      return;
    }
    int end = static_cast<int>(std::clamp<std::int64_t>(time - edge_ - kPorch, 0, kWidth));
    if (end > dot_) {
      std::fill_n(raster_.data() + line_ * kWidth + dot_, end - dot_, kPalette[colour & cpu_.data_[Cpu::kPortC - 1]]);
      dot_ = end;
    }
  }
  void sync(std::int64_t time) {
    paint(time, cpu_.data_[Cpu::kPortC]);
    // Equalising pulses are half a line apart. Lock once per field, not on
    // every half-line. uzem starts 38 pulses before its 224 visible rows.
    auto period = time - edge_;
    if (line_ >= kHeight && period >= 900 && period <= 920) {
      line_ = -30;
    } else if (line_ < kHeight && ++line_ == kHeight) {
      picture_.swap(raster_);
    }
    dot_ = 0;
    edge_ = time;
  }
  void power_on() override {
    cpu_.data_.fill(0);
    std::ranges::fill(picture_, kPalette[0]);
    std::ranges::fill(raster_, kPalette[0]);
    reset_line();
  }
  void reset_line() override {
    cpu_.reset();
    card_.select(false);
    shift_.fill(65535);
    line_ = kHeight;
    dot_ = 0;
    edge_ = 0;
    synth_.clear();
    sample_ = 128;
  }
  std::vector<RegisterValue> registers() const override {
    std::vector<RegisterValue> values = {{"PC", cpu_.pc_ * 2u, 16},
                                         {"SP", static_cast<unsigned>(cpu_.pair(Cpu::kSp)), 16},
                                         {"SREG", cpu_.data_[Cpu::kSreg]}};
    for (int i = 0; i < 32; ++i) {
      values.push_back({"R" + std::to_string(i), cpu_.data_[i]});
    }
    return values;
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "PC") {
      cpu_.pc_ = static_cast<std::uint16_t>((value >> 1) & 32767);
      return true;
    }
    if (name == "SP") {
      cpu_.set_pair(Cpu::kSp, static_cast<int>(value & 65535));
      return true;
    }
    if (name == "SREG") {
      cpu_.data_[Cpu::kSreg] = static_cast<std::uint8_t>(value);
      return true;
    }
    for (int i = 0; i < 32; ++i) {
      if (name == "R" + std::to_string(i)) {
        cpu_.data_[i] = static_cast<std::uint8_t>(value);
        return true;
      }
    }
    return false;
  }
  std::uint64_t total_cycles() const override { return static_cast<std::uint64_t>(clock_); }
  std::string cpu_name() const override { return "ATmega644"; }
  std::string pc_register() const override { return "PC"; }
  Disassembly disassemble(std::uint64_t address) const override {
    int word = static_cast<int>((address >> 1) & 32767);
    return devices::disassemble_avr8(static_cast<std::uint16_t>(address), cpu_.word(word), cpu_.word(word + 1));
  }
  std::string trace_header() const override { return "PC    instruction    SP SREG"; }
  void set_trace_sink(std::function<void(const TraceLine&)> sink) override {
    trace_ = std::move(sink);
    watch();
  }
  void set_exec_hook(std::function<void(std::uint64_t)> hook) override {
    exec_ = std::move(hook);
    watch();
  }
  bool set_step_hook(std::function<void(const Step&)> hook) override {
    step_ = std::move(hook);
    watch();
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
  void watch() { observe_ = exec_ || step_ || trace_; }
  void before_step() {
    const auto pc = cpu_.pc_ * 2u;
    if (exec_) {
      exec_(pc);
    }
    if (step_) {
      step_({pc, static_cast<unsigned>(cpu_.pair(Cpu::kSp)), cpu_.entered_});
    }
    if (trace_) {
      if (cpu_.entered_) {
        trace_({"====IRQ====", {}});
      }
      trace_({std::format("{:04X}  {}", pc, disassemble(pc).text),
              std::format("{:04X} {:02X}", cpu_.pair(Cpu::kSp), cpu_.data_[Cpu::kSreg])});
    }
  }
  std::function<void(const TraceLine&)> trace_;
  std::function<void(const Step&)> step_;
  std::function<void(std::uint64_t)> exec_;
  std::function<void(std::uint64_t, std::uint8_t)> port_;
  std::function<void(std::uint64_t, bool)> access_;
  bool observe_ = false;
  Cpu cpu_{*this};
  int gain_ = 0, sample_ = 128, line_ = kHeight, dot_ = 0;
  std::int64_t edge_ = 0, frame_start_ = 0;
  std::array<std::uint16_t, 2> buttons_{}, shift_{};
  std::vector<std::uint32_t> picture_ = std::vector<std::uint32_t>(kWidth * kHeight), raster_ = picture_;
  uzebox::Card card_;
  SlotBay bay_;
  ImageSlot game_slot_{{"game", "Game", {"uze", "hex", "bin"}, false},
                       [](auto image, const auto& name) { (void)game(image, name); },
                       [this](auto image, const auto& name, bool restored) {
                         if (!restored) {
                           cpu_.flash_.fill(255);
                           if (!image.empty()) {
                             cpu_.flash_ = game(image, name);
                           }
                           cpu_.eeprom_.fill(255);
                           power_on();
                         }
                       }};
  ImageFileSlot card_slot_{{"sd", "SD card", {"img"}, false},
                           [this](auto image, bool) { card_.insert(std::move(image)); }};
  ByteSpanDomain ram_{"RAM", std::span(cpu_.data_).subspan(256)};
  ByteSpanDomain flash_{"Flash", std::span(cpu_.flash_), false};
  ByteSpanDomain eeprom_{"EEPROM", std::span(cpu_.eeprom_)};
  ByteSpanDomain io_{"I/O registers", std::span(cpu_.data_).subspan(32, 224), false};
  // The debugger fetches instruction bytes on the program bus.
  ByteSpanDomain bus_{"System Bus", std::span(cpu_.flash_), false};
  ByteSpanDomain data_{"Data Bus", std::span(cpu_.data_), false};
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
    for (std::size_t i = 0; i < kButtons.size(); ++i) {
      result[std::string("P1 ") + kButtons[i]] = std::format("{}, Pad1 {}", kKeys[i], kPad[i]);
      result[std::string("P2 ") + kButtons[i]] = std::format("Pad2 {}", kPad[i]);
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
