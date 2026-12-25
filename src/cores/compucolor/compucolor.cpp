// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Compucolor II of Intelligent Systems Corporation, of Norcross, Georgia: an 8080 at 2 MHz in the case of a colour
// television, with BASIC and a disk system in 16K of ROM and one 5.25-inch drive in the television's side.
//
//   &0000  ROM, 16K
//   &4000  a place for more ROM
//   &6000  the screen, 4K, and again at &7000: 32 rows of 64 characters, each a code and its colours
//   &8000  RAM, 8K to 32K
//
// One TMS5501 does everything but the picture: it scans the keyboard, steps the drives, times, and sends and receives
// the disks' bytes through its serial port, at eight times the fastest rate in its data sheet.
//
// The wiring is documented by MAME's driver (src/mame/isc/compucolor.cpp, BSD-3-Clause, Curt Coder). See
// docs/compucolor.md.

#include "cores/compucolor/compucolor.h"

#include "cores/compucolor/disks.h"
#include "cores/compucolor/keyboard.h"
#include "cores/shared/bus_domain.h"
#include "cores/shared/i8080_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/i8080/i8080.h"
#include "devices/io/tms5501/tms5501.h"
#include "devices/video/crt5027/crt5027.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores {
namespace {

using namespace vitrine::emu;

// A 17.9712 MHz crystal: the CPU takes a ninth of it and the dots a half. A line is 93 characters of six dots, which is
// 124 of the CPU's clocks, and a frame 268 lines, as the ROM sets the CRT 5027.
constexpr int kClockHz = 1'996'800;
constexpr int kLineClocks = 124;
constexpr int kLines = 268;
constexpr int kFrameClocks = kLineClocks * kLines;
constexpr int kSyncLine = 256;

constexpr int kColumns = 64;
constexpr int kRows = 32;
constexpr int kCellDots = 6;
constexpr int kCellLines = 8;
constexpr int kPictureLines = kRows * kCellLines;
constexpr int kBorderDots = 12;
constexpr int kBorderLines = 6;
constexpr int kVisibleDots = kColumns * kCellDots + 2 * kBorderDots;
constexpr int kVisibleLines = kPictureLines + 2 * kBorderLines;
constexpr int kVirtualWidth = kVisibleLines * 4 / 3; // it fills the tube

constexpr std::size_t kRomSize = 0x4000;
constexpr std::size_t kCharacterRomSize = 0x400;
constexpr std::size_t kTimingPromSize = 0x20;
constexpr std::uint16_t kScreenBase = 0x6000;
constexpr std::uint16_t kRamBase = 0x8000;
constexpr std::size_t kScreenSize = 0x1000;

// A character's second byte.
constexpr std::uint8_t kPlot = 0x80;
constexpr std::uint8_t kBlink = 0x40;
constexpr std::uint8_t kTall = 0x80; // in the code: a character two rows high

// The TMS5501's outputs.
constexpr std::uint8_t kKeyRow = 0x0F;
constexpr std::uint8_t kWindings = 0x07;
constexpr std::uint8_t kWrite = 0x08;
constexpr int kDeviceShift = 4; // 0: the keyboard and the modem, 1 and 2: a drive
constexpr std::uint8_t kModifiers = 0x80;

constexpr std::uint8_t kBlinkOff = 0x10; // in the count of frames, which also drives the chip's sensor input

constexpr std::string_view kFirstVersion = "v678";
constexpr const char* kLastVersion = "v879";

class Compucolor;

struct Link {
  Compucolor* machine_;
  std::uint8_t fetch(std::uint16_t address);
  std::uint8_t read(std::uint16_t address);
  void write(std::uint16_t address, std::uint8_t value);
  std::uint8_t input(std::uint8_t port);
  void output(std::uint8_t port, std::uint8_t value);
  void instruction_start(std::uint16_t pc, bool interrupt);
};
using Cpu = devices::I8080<Link>;

class Compucolor final : public MachineBase, private OnScreenKeyboard {
  friend struct Link;

public:
  explicit Compucolor(const CoreCreateParams& params)
      : MachineBase("Compucolor II", kClockHz, kFrameClocks), link_{this}, cpu_(link_), chip_(lines_, kClockHz),
        keyboard_(controller_), drives_(params.sync_settings.get_string("model") != kFirstVersion),
        debug_(cpu_, [this](std::uint16_t address) { return peek(address); }),
        bus_([this](std::uint16_t address) { return peek(address); },
             [this](std::uint16_t address, std::uint8_t value) { poke(address, value); }) {
    load_firmware(params);
    ram_.assign(static_cast<std::size_t>(std::stoi(params.sync_settings.get_string("ram"))) * 1024, 0);
    add_power_buttons();
    drives_.attach(bay_);
    ram_domain_.rebind(std::span<std::uint8_t>(ram_));

    add_domain(ram_domain_);
    add_domain(bus_);
    add_domain(screen_domain_);
    add_domain(rom_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer<DriveActivity>(drives_);
    offer<DriveLight>(drives_);
    offer_debugger(debug_);
    framebuffer_.fill(kBlack);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    const bool held = reset_held_ || keyboard_.reset_pressed();
    if (held) {
      cpu_.reset();
    }
    next_line_ = 0;
    while (frame_cycle_ < kFrameClocks) {
      advance_clock(held ? 4 : run_instruction());
      catch_up();
      draw_lines();
    }
    draw_lines();
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), kVisibleDots, kVisibleLines, kVisibleDots, kVirtualWidth, kVisibleLines, 1};
  }

  void put_settings(const SettingsValues& /*settings*/) override {}

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("compucolor", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      archive.sync_array("screen", std::span(screen_));
      archive.sync("outputs", outputs_);
      archive.sync("frame_count", frame_count_);
      cpu_.sync_state(archive);
      chip_.sync_state(archive);
      crt_.sync_state(archive);
      keyboard_.sync_state(archive);
      drives_.sync_state(archive);
    });
  }

private:
  static constexpr std::uint32_t kBlack = 0xFF000000u;

  // The TMS5501's pins.
  struct Lines {
    Compucolor& machine;
    void serial_output(bool level, std::int64_t now) {
      if (auto* drive = machine.drives_.selected(); drive != nullptr) {
        drive->set_level(level, now);
      }
    }
    std::uint8_t external_inputs() { return machine.read_inputs(); }
    void external_outputs(std::uint8_t value) { machine.write_outputs(value); }
  };

  void load_firmware(const CoreCreateParams& params) {
    const auto load = [&](const std::string& id, std::span<std::uint8_t> into) {
      const auto data = params.firmware ? params.firmware(id) : std::nullopt;
      if (!data || data->size() != into.size()) {
        throw std::runtime_error("The Compucolor II needs its firmware (" + id + "): see the firmware manager.");
      }
      std::copy(data->begin(), data->end(), into.begin());
    };
    const std::string model = params.sync_settings.get_string("model");
    load("compucolor." + model, rom_);
    load(params.sync_settings.get_string("characters") == "lower" ? "compucolor.characters_lower"
                                                                  : "compucolor.characters",
         characters_);
    if (model == kFirstVersion) {
      load("compucolor.timing", timing_prom_);
    }
  }

  // ---- power and reset ----
  void power_on() override {
    std::ranges::fill(ram_, std::uint8_t{0});
    screen_.fill(0);
    frame_count_ = 0;
    crt_.reset();
    keyboard_.power_on();
    chip_.power_on(clock_);
    cpu_.reset();
  }
  void reset_line() override { cpu_.reset(); }

  int run_instruction() {
    cpu_.set_interrupt(chip_.interrupt(), chip_.vector());
    const bool asked = cpu_.interrupt_pending();
    const int clocks = static_cast<int>(cpu_.step());
    if (asked && !cpu_.interrupt_pending()) {
      chip_.acknowledge(); // the instruction it gave has been taken
    }
    return clocks;
  }

  // Brings the serial port and the drive it talks to up to the clock: what is read comes from the disk to the chip, and
  // what is written goes the other way.
  void catch_up() {
    auto* drive = drives_.selected();
    if (drive != nullptr && !drive->writing()) {
      drive->run_to(clock_, [this](bool level, std::int64_t at) { chip_.serial_input(level, at); });
    }
    chip_.run_to(clock_);
    if (drive != nullptr && drive->writing()) {
      drive->run_to(clock_, [](bool, std::int64_t) {});
    }
  }

  // ---- memory ----
  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (address >= kRamBase) {
      const std::size_t at = address - kRamBase;
      return at < ram_.size() ? ram_[at] : std::uint8_t{0xFF};
    }
    if (address >= kScreenBase) {
      return screen_[address % kScreenSize];
    }
    return address < kRomSize ? rom_[address] : std::uint8_t{0xFF};
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if (address >= kRamBase) {
      const std::size_t at = address - kRamBase;
      if (at < ram_.size()) {
        ram_[at] = value;
      }
    } else if (address >= kScreenBase) {
      screen_[address % kScreenSize] = value;
    }
  }

  // ---- ports ----
  [[nodiscard]] std::uint8_t read_port(std::uint8_t port) {
    if (port < 0x20) {
      return chip_.read(port & 0x0F, clock_);
    }
    if (port >= 0x80) {
      return timing_prom_[port % kTimingPromSize];
    }
    return port; // nothing drives the bus, which still holds the instruction's second byte
  }
  void write_port(std::uint8_t port, std::uint8_t value) {
    debug_.port_write(port, value);
    if (port < 0x20) {
      chip_.write(port & 0x0F, value, clock_);
    } else if (port >= 0x60 && port < 0x80) {
      crt_.write(port & 0x0F, value);
    }
  }

  [[nodiscard]] int device() const { return (outputs_ >> kDeviceShift) & 3; }
  [[nodiscard]] std::uint8_t read_inputs() {
    if (device() != 0) {
      return 0;
    }
    polled_ = true;
    const std::uint8_t keys = keyboard_.row(outputs_ & kKeyRow);
    return (outputs_ & kModifiers) != 0 ? static_cast<std::uint8_t>(keyboard_.modifiers() | (keys & 0x0F)) : keys;
  }
  void write_outputs(std::uint8_t value) {
    outputs_ = value;
    for (std::size_t index = 0; index < compucolor::Drives::kDrives; ++index) {
      compucolor::Drive& drive = drives_[index];
      drive.run_to(clock_, [](bool, std::int64_t) {});
      drive.select(device() == static_cast<int>(index) + 1, (value & kWrite) != 0, value & kWindings, clock_);
    }
    // the receiver hears the head; the modem's socket is empty, and its line at rest
    const auto* drive = drives_.selected();
    chip_.serial_input(drive == nullptr || drive->writing() || drive->head_level(), clock_);
  }

  // ---- the picture ----
  // Draws each line that has ended.
  void draw_lines() {
    while (next_line_ < kLines && (next_line_ + 1) * kLineClocks <= frame_cycle_) {
      if (next_line_ < kPictureLines) {
        draw_line(next_line_);
      }
      if (next_line_ == kSyncLine) {
        ++frame_count_;
        chip_.set_sense((frame_count_ & kBlinkOff) != 0);
      }
      ++next_line_;
    }
  }

  void draw_line(int line) {
    std::uint32_t* out =
        framebuffer_.data() + static_cast<std::ptrdiff_t>(line + kBorderLines) * kVisibleDots + kBorderDots;
    if (!crt_.running()) {
      std::fill_n(out, kColumns * kCellDots, kBlack);
      return;
    }
    const int row = (line / kCellLines + crt_.top_row()) % kRows;
    const int cell_line = line % kCellLines;
    const bool blink_off = (frame_count_ & kBlinkOff) != 0;
    // the cursor is a line above the character and one below it
    const bool cursor =
        !blink_off && row == crt_.cursor_row() && (cell_line == 0 || cell_line == kCellLines - 1);
    const std::uint8_t* cell = screen_.data() + static_cast<std::ptrdiff_t>(row) * kColumns * 2;
    for (int column = 0; column < kColumns; ++column, cell += 2) {
      const std::uint8_t code = cell[0];
      const std::uint8_t look = cell[1];
      std::uint8_t dots = 0;
      if ((look & kPlot) != 0) {
        // two blocks across and four down: the left column in the low half of the code
        const int block = cell_line / 2;
        dots = static_cast<std::uint8_t>((((code >> block) & 1) != 0 ? 0xE0 : 0) |
                                         (((code >> (block + 4)) & 1) != 0 ? 0x1C : 0));
      } else {
        const int dot_line = (code & kTall) != 0 ? (row & 1) * 4 + cell_line / 2 : cell_line;
        dots = characters_[static_cast<std::size_t>((code & 0x7F) * kCellLines + dot_line)];
      }
      std::uint32_t ink = colour(look);
      const std::uint32_t paper = colour(look >> 3);
      if ((look & kBlink) != 0 && blink_off) {
        ink = paper;
      }
      if (cursor && column == crt_.cursor_column()) {
        ink = colour(7);
        dots = 0xFF;
      }
      for (int dot = 0; dot < kCellDots; ++dot) {
        *out++ = ((dots << dot) & 0x80) != 0 ? ink : paper;
      }
    }
  }
  [[nodiscard]] static std::uint32_t colour(int bits) {
    return kBlack | ((bits & 1) != 0 ? 0xFF0000u : 0) | ((bits & 2) != 0 ? 0x00FF00u : 0) |
           ((bits & 4) != 0 ? 0x0000FFu : 0);
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"compucolor"}; }

  Link link_;
  Cpu cpu_;
  Lines lines_{*this};
  devices::Tms5501<Lines> chip_;
  devices::Crt5027 crt_;
  compucolor::Keyboard keyboard_;
  compucolor::Drives drives_;
  SlotBay bay_;

  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kScreenSize> screen_{};
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, kCharacterRomSize> characters_{};
  std::array<std::uint8_t, kTimingPromSize> timing_prom_ = [] {
    std::array<std::uint8_t, kTimingPromSize> empty{};
    empty.fill(0xFF);
    return empty;
  }();
  std::array<std::uint32_t, static_cast<std::size_t>(kVisibleDots) * kVisibleLines> framebuffer_{};

  std::uint8_t outputs_ = 0;
  std::uint8_t frame_count_ = 0;
  int next_line_ = 0; // the next to draw in this frame

  I8080Debug<Cpu> debug_;
  BusDomain bus_;
  ByteSpanDomain ram_domain_{"RAM", std::span<std::uint8_t>{}};
  ByteSpanDomain screen_domain_{"Screen", std::span(screen_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
};

std::uint8_t Link::fetch(std::uint16_t address) { return machine_->peek(address); }
std::uint8_t Link::read(std::uint16_t address) {
  if (address >= kRamBase) {
    machine_->debug_.ram_access(address, false);
  }
  return machine_->peek(address);
}
void Link::write(std::uint16_t address, std::uint8_t value) {
  if (address >= kRamBase) {
    machine_->debug_.ram_access(address, true);
  }
  machine_->poke(address, value);
}
std::uint8_t Link::input(std::uint8_t port) { return machine_->read_port(port); }
void Link::output(std::uint8_t port, std::uint8_t value) { machine_->write_port(port, value); }
void Link::instruction_start(std::uint16_t pc, bool interrupt) { machine_->debug_.instruction(pc, interrupt); }

class CompucolorFactory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    return model_presets(sync_schema(), "model", "");
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"compucolor",
                                "",
                                "Compucolor II",
                                "Compucolor II",
                                "Vitrine contributors",
                                "Intelligent Systems' Compucolor II: an 8080 with colour graphics, BASIC and a disk "
                                "drive in the case of a television.",
                                "Intelligent Systems Corp.",
                                1977};
    return kInfo;
  }

  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"", "Intel 8080A, 2 MHz", "SMC CRT 5027 and discrete logic, 64x32 characters and 128x128 blocks in 8 colours",
         "none", "8K to 32K, and 4K for the screen", "5.25-inch disks, one built in"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model",
                      "The version of the ROM. The last one's drive has a stepper of four windings, the first one's of "
                      "three.",
                      kLastVersion, {{"v879", "Compucolor II (V8.79)"}, {"v678", "Compucolor II (V6.78)"}});
      schema.add_enum("ram", "RAM", "The Model 3 had 8K, the Model 4 16K and the Model 5 32K.", "32",
                      {{"8", "8K"}, {"16", "16K"}, {"32", "32K"}});
      schema.add_enum("characters", "Characters",
                      "The codes above the capitals: the standard ROM's graphics, or the lower case of the other one "
                      "that was sold.",
                      "graphics", {{"graphics", "Graphics"}, {"lower", "Lower case"}});
      return schema;
    }();
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings;
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"compucolor.v879",
         "Compucolor II ROM V8.79",
         true,
         {{"e5c55da3ac893b8a5a99c8795af3ca72b1645f3f", kRomSize, "V8.79"}}},
        {"compucolor.v678",
         "Compucolor II ROM V6.78",
         false,
         {{"fe308774aae1294c852fe24017e58d892d880cd3", kRomSize, "V6.78"}}},
        {"compucolor.characters",
         "Compucolor II characters, with graphics",
         true,
         {{"be488ef32f54c6e5f551fb84ab12b881aef72dd9", kCharacterRomSize, "UF6"}}},
        {"compucolor.characters_lower",
         "Compucolor II characters, with lower case",
         false,
         {{"808e0fc6f2332b4297de190eafcf84668703e2f4", kCharacterRomSize, "UF7"}}},
        {"compucolor.timing",
         "Compucolor II picture timing PROM, which V6.78 reads",
         false,
         {{"ccb056fbc1ec2132f2602217af64d77237494afb", kTimingPromSize, "UA1"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override { return compucolor::Keyboard::bindings(); }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Compucolor>(params);
  }
};

} // namespace

const emu::CoreFactory& compucolor_factory() {
  static const CompucolorFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
