// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Gigatron TTL microcomputer (2018), Marcel van Kervinck's and Walter Belgers' kit: a computer with no
// microprocessor in it. Its processor is a board of 7400-series chips at 6.25 MHz (devices/cpu/gigatron); everything
// else is its ROM's doing, which makes the VGA picture and four voices of sound in software, an instruction a dot, and
// runs the programs on an interpreted 16-bit processor of its own (vCPU) in the time that is left.
//
//   OUT   bits 0-5 the dot's colour (two bits each of red, green and blue), bit 6 the line's sync, bit 7 the field's
//   XOUT  takes the accumulator as the line's sync rises: bits 0-3 four lamps, bits 4-7 the sound
//   IN    the game controller's buttons, a low bit for each one down; a keyboard's adapter puts ASCII there
//
// A line is 200 clocks, of which 160 are dots, and there are 521 lines: a VGA picture of 640 by 480 with each dot four
// wide. The picture here is those 160 dots by the 480 lines.
//
// A program file (.gt1) is put into memory as the ROM's own Loader would put it, once the menu is up.
//
// See docs/gigatron.md.

#include "cores/gigatron/gigatron.h"

#include "cores/shared/ascii_keyboard.h"
#include "cores/shared/gigatron_debug.h"
#include "cores/shared/machine_base.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/slot_bay.h"
#include "devices/cpu/gigatron/gigatron.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr int kClockHz = 6'250'000;
constexpr int kLineClocks = 200;
constexpr int kLines = 521;
constexpr int kFrameCycles = kLineClocks * kLines;
constexpr std::size_t kRomSize = 2 * devices::GigatronCpu::kRomWords;

constexpr std::uint8_t kColour = 0x3F, kLineSync = 0x40, kFieldSync = 0x80;
constexpr int kWidth = 160;
constexpr int kHeight = 480;
constexpr int kBackPorch = 12;  // clocks from the line's sync to the first dot
constexpr int kFirstLine = -36; // the line that the field's sync begins, counted from the first shown
constexpr int kLampCount = 4;

// The controller's buttons, as bits of IN (low when down).
constexpr int kButtonLine = 0;
constexpr int kAsciiLine = 1;
constexpr int kKeyFrames = 3; // how long the keyboard's adapter holds a character

// vCPU's registers in page zero, and where a program is started.
constexpr std::uint16_t kVpc = 0x16, kVlr = 0x1A, kVsp = 0x1C;
constexpr int kMenuFrames = 240; // from a power-on until the menu's program is running

MatrixKey button(const char* control, const char* label, int bit, const char* host) {
  MatrixKey made;
  made.control = control;
  made.label = label;
  made.line = kButtonLine;
  made.bit = bit;
  made.host = host;
  made.look = MatrixKey::kModifier;
  return made;
}

std::vector<MatrixRow> keyboard_rows() {
  std::vector<MatrixRow> rows = AsciiKeyboard::rows(kAsciiLine);
  rows.push_back({{button("P1 Left", "←", 1, "Left"), button("P1 Up", "↑", 3, "Up"), button("P1 Down", "↓", 2, "Down"),
                   button("P1 Right", "→", 0, "Right"), button("P1 Select", "Select", 5, "Right Shift"),
                   button("P1 Start", "Start", 4, "Right Ctrl"), button("P1 B", "B", 6, "Left Alt"),
                   button("P1 A", "A", 7, "Right Alt")},
                  0.0f});
  return rows;
}

// A .gt1 file's segments: page, offset, length (0 for 256) and bytes; a page of 0 after the first ends them, and the
// address to start at follows.
struct Program {
  struct Segment {
    std::uint16_t address = 0;
    std::vector<std::uint8_t> bytes;
  };
  std::vector<Segment> segments;
  std::uint16_t start = 0;
};

Program read_gt1(std::span<const std::uint8_t> image) {
  Program program;
  std::size_t at = 0;
  const auto need = [&](std::size_t count) {
    if (at + count > image.size()) {
      throw std::runtime_error("This isn't a whole Gigatron program (.gt1).");
    }
  };
  while (true) {
    need(3);
    if (image[at] == 0 && !program.segments.empty()) {
      break;
    }
    Program::Segment segment;
    segment.address = static_cast<std::uint16_t>(image[at] << 8 | image[at + 1]);
    const std::size_t length = image[at + 2] == 0 ? 256 : image[at + 2];
    at += 3;
    need(length);
    segment.bytes.assign(image.begin() + static_cast<std::ptrdiff_t>(at),
                         image.begin() + static_cast<std::ptrdiff_t>(at + length));
    at += length;
    program.segments.push_back(std::move(segment));
  }
  program.start = static_cast<std::uint16_t>(image[at + 1] << 8 | image[at + 2]);
  return program;
}

std::vector<std::uint8_t> load_rom(const CoreCreateParams& params) {
  auto rom = params.firmware ? params.firmware("gigatron.rom") : std::nullopt;
  if (!rom || rom->size() != kRomSize) {
    throw std::runtime_error("The Gigatron needs its ROM (gigatron.rom): see the firmware manager.");
  }
  return {rom->begin(), rom->end()};
}

} // namespace

class Gigatron final : public MachineBase, private OnScreenKeyboard {
public:
  explicit Gigatron(const CoreCreateParams& params)
      : MachineBase("Gigatron", kClockHz, kFrameCycles), rom_(load_rom(params)), cpu_(rom_, ram_), debug_(cpu_, rom_),
        keyboard_(controller_, keyboard_rows()), ascii_(keyboard_, kAsciiLine) {
    add_power_buttons();
    bay_.attach(program_slot_);
    add_domain(ram_domain_);
    add_domain(rom_domain_);
    add_domain(lamps_domain_);
    offer<MediaBay>(bay_);
    offer<OnScreenKeyboard>(*this);
    offer_debugger(debug_);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    begin_frame(input);
    keyboard_.sample(input);
    ascii_.sample();
    if (ascii_.ready()) {
      const std::uint8_t code = ascii_.read();
      key_ = code == 0x0D ? std::uint8_t{0x0A} : code == 0x08 ? std::uint8_t{0x7F} : code;
      key_frames_ = kKeyFrames;
    }
    const auto buttons = static_cast<std::uint8_t>(~keyboard_.line(kButtonLine));
    const std::uint8_t in = key_frames_ > 0 ? key_ : buttons;
    key_frames_ -= key_frames_ > 0 ? 1 : 0;
    if (menu_wait_ > 0 && --menu_wait_ == 0) {
      start_program();
    }

    while (frame_cycle_ < kFrameCycles) {
      const std::uint8_t before = cpu_.out();
      if (!reset_held_) {
        debug_.instruction(cpu_.pc(), false);
        if (const auto access = cpu_.next_access()) {
          debug_.ram_access(access->address, access->write);
        }
        cpu_.step(in);
        debug_.add_cycles(1);
      }
      const std::uint8_t out = cpu_.out();
      advance_clock(1);
      if ((before & kFieldSync) != 0 && (out & kFieldSync) == 0) {
        line_ = kFirstLine;
        polled_ = true; // the ROM reads the controller once a field
      }
      if (flags.render_video && line_ >= 0 && line_ < kHeight && dot_ >= kBackPorch && dot_ < kBackPorch + kWidth) {
        framebuffer_[static_cast<std::size_t>(line_) * kWidth + static_cast<std::size_t>(dot_ - kBackPorch)] =
            kPalette[out & kColour];
      }
      ++dot_;
      if ((before & kLineSync) == 0 && (out & kLineSync) != 0) { // the line's sync rises
        dot_ = 0;
        ++line_;
        const std::uint8_t latched = cpu_.ac();
        if ((latched ^ xout_) >> 4 != 0) {
          const int delta = ((latched >> 4) - (xout_ >> 4)) * amplitude_;
          synth_.add_delta(sound_time(), delta, delta);
        }
        xout_ = latched;
        lamps_[0] = static_cast<std::uint8_t>(xout_ & ((1 << kLampCount) - 1));
      }
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return {framebuffer_.data(), kWidth, kHeight, kWidth, 640, 480, 1}; }

  void put_settings(const SettingsValues& settings) override {
    constexpr int kFullScale = 32767 / 3 / 15; // a step of the four-bit sound, at a volume of 100
    amplitude_ = static_cast<int>(settings.get_int("volume")) * kFullScale / 100;
  }

  void sync_state(StateArchive& archive) override {
    sync_base(archive);
    archive.section("gigatron", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      cpu_.sync_state(archive);
      ascii_.sync_state(archive);
      program_slot_.sync_state(archive);
      archive.sync("line", line_);
      archive.sync("dot", dot_);
      archive.sync("xout", xout_);
      archive.sync("key", key_);
      archive.sync("key_frames", key_frames_);
      archive.sync("menu_wait", menu_wait_);
    });
  }

private:
  // Two bits a colour: red the lowest.
  static constexpr std::array<std::uint32_t, 64> kPalette = [] {
    std::array<std::uint32_t, 64> colours{};
    for (std::uint32_t index = 0; index < colours.size(); ++index) {
      const std::uint32_t red = (index & 3) * 85, green = (index >> 2 & 3) * 85, blue = (index >> 4 & 3) * 85;
      colours[index] = 0xFF000000u | red << 16 | green << 8 | blue;
    }
    return colours;
  }();

  // ---- power and reset ----
  void power_on() override {
    // The RAM comes up as it likes, and the ROM counts on nothing of it: a fixed pattern here.
    for (std::size_t index = 0; index < ram_.size(); ++index) {
      ram_[index] = static_cast<std::uint8_t>(index * 31 >> 3 ^ index);
    }
    std::fill(framebuffer_.begin(), framebuffer_.end(), kPalette[0]);
    ascii_.reset();
    xout_ = 0;
    lamps_[0] = 0;
    line_ = 0;
    dot_ = 0;
    key_frames_ = 0;
    reset_line();
  }
  void reset_line() override {
    cpu_.reset();
    menu_wait_ = program_.segments.empty() ? 0 : kMenuFrames;
  }

  // ---- a program put into memory ----
  void set_program(std::span<const std::uint8_t> image, bool restored) {
    program_ = image.empty() ? Program{} : read_gt1(image);
    if (!restored && !program_.segments.empty()) {
      power_on(); // it starts from the menu, as a program sent to the Loader does
    }
  }
  void start_program() {
    // The Loader's screen is empty where the menu's is full: the picture's 120 rows of 160 dots, from page 8, are
    // cleared to the colour of their first dot before the program goes in.
    constexpr std::size_t kFirstPage = 8, kRows = 120, kRowDots = 160;
    const std::uint8_t ground = ram_[kFirstPage << 8];
    for (std::size_t row = 0; row < kRows; ++row) {
      std::fill_n(ram_.begin() + static_cast<std::ptrdiff_t>((kFirstPage + row) << 8), kRowDots, ground);
    }
    for (const Program::Segment& segment : program_.segments) {
      for (std::size_t index = 0; index < segment.bytes.size(); ++index) {
        ram_[(segment.address + index) & (ram_.size() - 1)] = segment.bytes[index];
      }
    }
    // vCPU adds two to its program counter's low byte before it fetches
    ram_[kVpc] = static_cast<std::uint8_t>((program_.start & 0xFF) - 2);
    ram_[kVpc + 1] = static_cast<std::uint8_t>(program_.start >> 8);
    ram_[kVlr] = static_cast<std::uint8_t>(program_.start & 0xFF);
    ram_[kVlr + 1] = static_cast<std::uint8_t>(program_.start >> 8);
    ram_[kVsp] = 0;
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  // the 380Z's look serves: black keys in a black case
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"rm380z"}; }

  std::vector<std::uint8_t> rom_;
  std::array<std::uint8_t, devices::GigatronCpu::kRamSize> ram_{};
  devices::GigatronCpu cpu_;
  GigatronDebug<devices::GigatronCpu> debug_;
  MatrixKeyboard keyboard_;
  AsciiKeyboard ascii_;
  SlotBay bay_;
  std::vector<std::uint32_t> framebuffer_ = std::vector<std::uint32_t>(static_cast<std::size_t>(kWidth) * kHeight);

  int line_ = 0;
  int dot_ = 0;
  std::uint8_t xout_ = 0;
  std::array<std::uint8_t, 1> lamps_{};
  std::uint8_t key_ = 0xFF;
  int key_frames_ = 0;
  int amplitude_ = 0;
  Program program_;
  int menu_wait_ = 0;

  ImageSlot program_slot_{
      {"program", "Program", {"gt1"}, false},
      [](std::span<const std::uint8_t> image, const std::string&) { static_cast<void>(read_gt1(image)); },
      [this](std::span<const std::uint8_t> image, const std::string&, bool restored) { set_program(image, restored); }};
  ByteSpanDomain ram_domain_{"RAM", std::span(ram_)};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
  ByteSpanDomain lamps_domain_{"Lamps", std::span(lamps_), false};
};

namespace {

class GigatronFactory final : public CoreFactory {
public:
  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"gigatron",
                                "",
                                "Gigatron TTL",
                                "Gigatron",
                                "Marcel van Kervinck, Vitrine contributors",
                                "A kit computer of 2018 with no microprocessor: 7400-series chips, and a ROM that "
                                "does the rest, with games and a BASIC in it.",
                                "Marcel van Kervinck and Walter Belgers",
                                2018};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "TTL chips (no microprocessor), 6.25 MHz", "by the ROM, in software: 160x120 in 64 colours on VGA",
         "by the ROM: four voices through a 4-bit converter", "32K", "programs in ROM; .gt1 files"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync;
    return kSync;
  }

  const SettingsSchema& settings_schema() const override {
    static const SettingsSchema kSettings = [] {
      SettingsSchema schema;
      schema.add_int("volume", "Sound volume", "The four-bit sound.", 50, 0, 100);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"gigatron.rom", "ROM", true, {{"f82059ba0227ff48e4c687b90c8445da30213ee2", kRomSize, "ROM v5a"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    return MatrixKeyboard::bindings(keyboard_rows());
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Gigatron>(params);
  }
};

} // namespace

const emu::CoreFactory& gigatron_factory() {
  static const GigatronFactory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
