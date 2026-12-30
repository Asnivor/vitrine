// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// The Netronics ELF II (1977), the best known kit after the COSMAC ELF of Popular Electronics: a CDP1802, a CDP1861,
// 256 bytes of RAM, sixteen keys, two hexadecimal digits and three switches. There is no ROM: a program is keyed in a
// byte at a time through the CPU's own LOAD mode.
//
//   0000-      RAM: 256 bytes, repeated, or boards of up to 60K from address 0
//   F000-F0FF  the monitor of the Giant Board, if it is plugged in
//
//   INP 1  display on               EF1  the CDP1861's EFX
//   OUT 1  display off              EF2  cassette in (Giant Board)
//   INP 4  the byte keyed in        EF3  a key of the hexadecimal pad is down, or the ASCII keyboard has one
//   OUT 4  the two digits           EF4  the IN key
//   INP 7  the ASCII keyboard       Q    its LED, a loudspeaker, cassette out
//
// The switches: RUN down holds the CPU in reset; with LOAD up as well, each press of IN stores the byte keyed in at the
// next address, by DMA; M/P up protects the memory, so that IN only shows it.
//
// The wiring is documented by Netronics' manuals and by MAME's driver (src/mame/netronics/elf.cpp, BSD-3-Clause, Curt
// Coder). See docs/elf2.md.

#include "cores/elf2/elf2.h"

#include "cores/elf2/full_basic.h"
#include "cores/shared/ascii_keyboard.h"
#include "cores/shared/cosmac_machine.h"
#include "cores/shared/cosmac_programs.h"
#include "cores/shared/matrix_keyboard.h"
#include "cores/shared/pixie_screen.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <array>
#include <bit>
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

constexpr int kClockHz = 1'789'773; // half of a television's 3.579545 MHz crystal
constexpr int kFrameClocks = 262 * 14 * 8;

constexpr std::size_t kKilobyte = 1024;
constexpr std::size_t kMonitorSize = 256;
constexpr std::uint16_t kMonitorBase = 0xF000;

constexpr int kPadLine = 0;
constexpr int kAsciiLine = 1;
constexpr int kDotScale = 4; // the picture is drawn wider so that the digits below it can be read

MatrixKey pad_key(const char* control, const char* label, int code, const char* host) {
  MatrixKey key;
  key.control = control;
  key.label = label;
  key.line = kPadLine;
  key.bit = code;
  key.host = host;
  return key;
}
// A switch or the IN key, which are not on the pad's encoder.
MatrixKey panel_key(const char* control, const char* label, const char* host, std::uint8_t look) {
  return {control, label, "", "", -1, 0, host, 1.5f, look};
}
MatrixKey gap(float width) { return {"", "", "", "", -1, 0, "", width}; }

std::vector<MatrixRow> keyboard_rows(bool ascii) {
  constexpr auto kModifier = MatrixKey::kModifier;
  constexpr auto kAccent = MatrixKey::kAccent;
  std::vector<MatrixRow> rows = {
      {{pad_key("Pad C", "C", 0xC, "1, Left Alt+C"), pad_key("Pad D", "D", 0xD, "2, Left Alt+D"),
        pad_key("Pad E", "E", 0xE, "3, Left Alt+E"), pad_key("Pad F", "F", 0xF, "4, Left Alt+F"), gap(0.5f),
        panel_key("Run", "RUN", "Home", kModifier)},
       0.0f},
      {{pad_key("Pad 8", "8", 0x8, "Q, Keypad 8"), pad_key("Pad 9", "9", 0x9, "W, Keypad 9"),
        pad_key("Pad A", "A", 0xA, "E, Left Alt+A"), pad_key("Pad B", "B", 0xB, "R, Left Alt+B"), gap(0.5f),
        panel_key("Load", "LOAD", "PageUp", kModifier)},
       0.0f},
      {{pad_key("Pad 4", "4", 0x4, "A, Keypad 4"), pad_key("Pad 5", "5", 0x5, "S, Keypad 5"),
        pad_key("Pad 6", "6", 0x6, "D, Keypad 6"), pad_key("Pad 7", "7", 0x7, "F, Keypad 7"), gap(0.5f),
        panel_key("Memory Protect", "M/P", "PageDown", kModifier)},
       0.0f},
      {{pad_key("Pad 0", "0", 0x0, "Z, Keypad 0"), pad_key("Pad 1", "1", 0x1, "X, Keypad 1"),
        pad_key("Pad 2", "2", 0x2, "C, Keypad 2"), pad_key("Pad 3", "3", 0x3, "V, Keypad 3"), gap(0.5f),
        panel_key("Input", "IN", "Keypad Enter, Insert", kAccent)},
       0.0f},
  };
  if (ascii) {
    constexpr float kPadIndent = 4.5f; // the board, drawn above the keyboard's middle
    for (MatrixRow& row : rows) {
      row.indent = kPadIndent;
    }
    const std::vector<MatrixRow> keys = AsciiKeyboard::rows(kAsciiLine);
    rows.insert(rows.end(), keys.begin(), keys.end());
  }
  return rows;
}

// A switch worked by a button: each press moves it.
class Toggle {
public:
  void set(bool on) { on_ = on; }
  [[nodiscard]] bool on() const { return on_; }
  // True when this moved it.
  bool sample(bool button) {
    const bool moved = button && !held_;
    held_ = button;
    on_ = on_ != moved;
    return moved;
  }
  void sync_state(StateArchive& archive, const char* name) {
    archive.section(name, 1, [&] {
      archive.sync("on", on_);
      archive.sync("held", held_);
    });
  }

private:
  bool on_ = false;
  bool held_ = false;
};

// The terminal's screen as characters: 24 rows of 80.
class TerminalDomain final : public MemoryDomain {
public:
  explicit TerminalDomain(const std::unique_ptr<FullBasic>& board) : board_(board) {}
  [[nodiscard]] std::string_view name() const override { return "Terminal"; }
  [[nodiscard]] std::uint64_t size() const override {
    return static_cast<std::uint64_t>(devices::AsciiTerminal::kRows * devices::AsciiTerminal::kColumns);
  }
  [[nodiscard]] std::uint8_t peek(std::uint64_t address) const override {
    const auto at = static_cast<int>(address % size());
    return static_cast<std::uint8_t>(
        board_->terminal().character(at / devices::AsciiTerminal::kColumns, at % devices::AsciiTerminal::kColumns));
  }
  void poke(std::uint64_t /*address*/, std::uint8_t /*value*/) override {}
  [[nodiscard]] bool writable() const override { return false; }

private:
  const std::unique_ptr<FullBasic>& board_;
};

class Elf2 final : public CosmacMachine<Elf2>, private OnScreenKeyboard {
public:
  explicit Elf2(const CoreCreateParams& params)
      : CosmacMachine(*this, "ELF II", kClockHz, kFrameClocks, {}, no_other_tapes),
        basic_fitted_(params.sync_settings.get_bool("full_basic")), ram_(ram_size(params.sync_settings)),
        giant_board_(basic_fitted_ || params.sync_settings.get_bool("giant_board")),
        ascii_fitted_(!basic_fitted_ && params.sync_settings.get_bool("ascii_keyboard")),
        keyboard_(controller_, keyboard_rows(ascii_fitted_)), run_key_(keyboard_.key_index("Run")),
        load_key_(keyboard_.key_index("Load")), protect_key_(keyboard_.key_index("Memory Protect")),
        input_key_(keyboard_.key_index("Input")) {
    accelerate_ = params.sync_settings.get_bool("accelerate");
    if (ascii_fitted_) {
      ascii_ = std::make_unique<AsciiKeyboard>(keyboard_, kAsciiLine);
    }
    load_firmware(params);
    cassette_.add_buttons(controller_);
    add_power_buttons();
    cassette_.set_slot_number(bay_.attach(cassette_));
    bay_.attach(program_slot_);

    ram_domain_.rebind(ram_);
    if (basic_) {
      basic_domain_.rebind(basic_->rom_bytes());
    }
    add_domain(ram_domain_);
    add_domain(bus_);
    if (giant_board_) {
      add_domain(rom_domain_);
    }
    if (basic_) {
      add_domain(basic_domain_);
      add_domain(terminal_domain_);
    }
    offer_common();
    offer<OnScreenKeyboard>(*this);
    put_settings(params.settings);
    power_on();
  }

  // ---- emu::Core ----
  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    keyboard_.sample(input);
    begin_frame(input);
    cassette_.sample(input);
    if (ascii_) {
      ascii_->sample();
    }
    if (basic_) {
      basic_->sample(input);
      start_basic();
    }
    sample_panel();
    run_cpu();
    if (basic_) {
      basic_->end_frame(clock_, clock_ - frame_cycle_, synth_);
    }
    if (show_panel_) {
      draw_panel();
    }
    return end_frame(flags);
  }

  [[nodiscard]] VideoView video() const override { return basic_ ? basic_->view(show_panel_) : screen_.view(); }

  void put_settings(const SettingsValues& settings) override {
    speaker_.set_volume(static_cast<int>(settings.get_int("volume")));
    show_panel_ = settings.get_bool("panel");
    if (basic_) {
      basic_->set_volume(static_cast<int>(settings.get_int("volume")));
    }
  }

  void sync_state(StateArchive& archive) override {
    sync_common(archive);
    archive.section("elf2", 1, [&] {
      archive.sync_array("ram", std::span(ram_));
      run_.sync_state(archive, "run");
      load_.sync_state(archive, "load");
      protect_.sync_state(archive, "protect");
      archive.sync("pad_held", pad_held_);
      archive.sync("input_held", input_held_);
      archive.sync("keyed", keyed_);
      archive.sync("digits", digits_);
      archive.sync("load_byte", load_byte_);
      screen_.chip().sync_state(archive);
      speaker_.sync_state(archive);
      if (ascii_) {
        ascii_->sync_state(archive);
      }
      program_slot_.sync_state(archive);
      if (basic_) {
        basic_->sync_state(archive);
        archive.sync("start_frame", start_frame_);
      }
    });
  }

  // ---- what CosmacMachine calls ----
  static constexpr int kTapeFlag = 1;

  void bus_cycle(devices::Cdp1802State state) {
    if (state == devices::Cdp1802State::Dma || state == devices::Cdp1802State::Interrupt) {
      load_byte_ = false; // SC1 clears the request
    }
    screen_.machine_cycle(state);
  }

  [[nodiscard]] std::uint8_t peek(std::uint16_t address) const {
    if (giant_board_ && address >= kMonitorBase) {
      return address < kMonitorBase + kMonitorSize ? rom_[address - kMonitorBase] : 0xFF;
    }
    if (basic_ && address < FullBasic::kRamBase) {
      return basic_->rom(address);
    }
    const std::size_t at = ram_address(address);
    return at < ram_.size() ? ram_[at] : 0xFF;
  }
  void poke(std::uint16_t address, std::uint8_t value) {
    if ((giant_board_ && address >= kMonitorBase) || (basic_ && address < FullBasic::kRamBase)) {
      return;
    }
    const std::size_t at = ram_address(address);
    if (at < ram_.size()) {
      ram_[at] = value;
    }
  }
  [[nodiscard]] std::uint8_t read_memory(std::uint16_t address) const { return peek(address); }
  void write_memory(std::uint16_t address, std::uint8_t value) {
    if (!protect_.on()) {
      poke(address, value);
    }
    if (load_.on()) {
      digits_ = peek(address);
    }
  }

  std::uint8_t read_port(int port) {
    switch (port) {
    case 1:
      screen_.chip().display_on();
      return 0xFF;
    case 2:
      return basic_ ? basic_->read(clock_) : 0xFF;
    case 4:
      polled_ = true;
      return keyed_;
    case 7:
      return ascii_ ? ascii_->read() : 0xFF;
    default:
      return 0xFF;
    }
  }
  void write_port(int port, std::uint8_t value) {
    if (port == 1) {
      screen_.chip().display_off();
    } else if (port == 4) {
      digits_ = value;
    } else if (port == 5 && basic_) {
      basic_->write(value, clock_);
    }
  }

  [[nodiscard]] std::uint8_t dma_in() const { return keyed_; }
  void dma_out(std::uint8_t value) { screen_.chip().dma(value); }
  [[nodiscard]] bool dma_in_request() const { return load_byte_; }
  [[nodiscard]] bool dma_out_request() { return screen_.chip().dma_request(); }
  [[nodiscard]] bool interrupt_request() { return screen_.chip().interrupt_request(); }

  [[nodiscard]] bool read_flag(int line) {
    switch (line) {
    case 0:
      return screen_.chip().efx();
    case kTapeFlag:
      return tape_low() || (basic_ && basic_->flag(clock_));
    case 2:
      if (basic_) {
        return false; // the parallel port, which has nothing on it
      }
      polled_ = true;
      return ascii_ ? ascii_->ready() : keyboard_.line(kPadLine) != 0;
    default:
      polled_ = true;
      return input_held_ || (basic_ && basic_->serial_flag(clock_));
    }
  }

  void q_changed(bool level) {
    cassette_.output(level);
    if (basic_) {
      basic_->q_changed(level, clock_); // the serial line, which would buzz on a loudspeaker
    } else {
      speaker_.set_level(synth_, sound_time(), level);
    }
  }

private:
  static std::vector<devices::TapeBlock> no_other_tapes(std::span<const std::uint8_t> /*image*/,
                                                        std::string_view /*name*/) {
    throw devices::TapeFormatError("The ELF II takes tapes as WAV or CSW recordings.");
  }
  static std::size_t ram_size(const SettingsValues& sync) {
    const std::string size = std::string(sync.get_string("ram"));
    if (size == "256" && sync.get_bool("full_basic")) {
      return 4 * kKilobyte; // it needs some of its own
    }
    return size == "256" ? 256 : (size == "4" ? 4 : size == "60" ? 60 : 16) * kKilobyte;
  }

  void load_firmware(const CoreCreateParams& params) {
    const auto load = [&](const char* id) { return params.firmware ? params.firmware(id) : std::nullopt; };
    if (giant_board_) {
      const auto rom = load("giantboard");
      const auto blocks = rom ? devices::read_cosmac_hex(*rom) : std::vector<devices::CosmacBlock>{};
      if (blocks.size() != 1 || blocks[0].address != kMonitorBase || blocks[0].data.size() != rom_.size()) {
        throw std::runtime_error("The Giant Board needs its firmware (giantboard): see the firmware manager.");
      }
      std::copy(blocks[0].data.begin(), blocks[0].data.end(), rom_.begin());
    }
    if (basic_fitted_) {
      const auto rom = load("elf_full_basic");
      if (!rom || rom->size() != FullBasic::kRomSize) {
        throw std::runtime_error("Full BASIC needs its firmware (elf_full_basic): see the firmware manager.");
      }
      basic_ = std::make_unique<FullBasic>(kClockHz, *rom, controller_);
    }
    if (const auto chip8 = load("elf_chip8")) {
      programs_.set_interpreter(devices::CosmacProgramKind::Chip8, devices::read_cosmac_hex(*chip8));
    }
  }

  // ---- power and reset ----
  void power_on() override {
    std::fill(ram_.begin(), ram_.end(), std::uint8_t{0});
    if (basic_) {
      basic_->power_on(clock_);
      start_frame_ = 0;
    } else if (giant_board_) {
      // The jump to the monitor, which the board's manual has its owner key in first after each power-on.
      constexpr std::array<std::uint8_t, 3> kStartMonitor = {0xC0, 0xF0, 0x00};
      std::copy(kStartMonitor.begin(), kStartMonitor.end(), ram_.begin());
    }
    run_.set(true);
    load_.set(false);
    protect_.set(false);
    keyed_ = 0;
    digits_ = 0;
    cpu_.power_on();
    if (!basic_) {
      programs_.write_to(ram_);
    }
    reset_line();
  }
  void reset_line() override {
    load_byte_ = false;
    screen_.chip().reset();
    if (ascii_) {
      ascii_->reset();
    }
    cpu_.set_mode(devices::Cdp1802Mode::Reset);
  }

  void insert_program(std::span<const std::uint8_t> image, const std::string& name, bool restored) {
    programs_.insert(image, name);
    if (!restored && programs_.loaded()) {
      programs_.write_to(ram_);
      run_.set(true);
      load_.set(false);
      protect_.set(false);
      reset_line();
    }
  }

  // The bare board decodes eight lines, so its 256 bytes are everywhere.
  [[nodiscard]] std::size_t ram_address(std::uint16_t address) const {
    return ram_.size() == kMonitorSize ? address & 0xFFu : address - (basic_ ? FullBasic::kRamBase : 0u);
  }

  // After a power-on, what Full BASIC's manual has its owner do: in the Giant Board's monitor, the digits that start
  // the program at address 3, and then RETURN on the terminal, by which BASIC measures its speed.
  void start_basic() {
    constexpr std::array<std::uint8_t, 3> kDigits = {0x00, 0x00, 0x03};
    constexpr int kFirstFrame = 20;
    constexpr int kFramesEach = 20;
    constexpr int kReturnFrame = kFirstFrame + static_cast<int>(kDigits.size()) * kFramesEach + 30;
    constexpr std::uint8_t kReturn = 0x0D;
    if (start_frame_ > kReturnFrame) {
      return;
    }
    const int step = start_frame_ - kFirstFrame;
    auto_input_ = false;
    if (step >= 0 && step < static_cast<int>(kDigits.size()) * kFramesEach) {
      keyed_ = kDigits[static_cast<std::size_t>(step / kFramesEach)];
      // down for the middle of the time: the monitor takes the digits as IN is let go
      const int at = step % kFramesEach;
      auto_input_ = at >= kFramesEach / 4 && at < kFramesEach / 2;
    } else if (start_frame_ == kReturnFrame) {
      basic_->send(kReturn);
    }
    ++start_frame_;
  }

  // ---- the panel ----
  void sample_panel() {
    if (run_.sample(keyboard_.pressed(run_key_)) && !run_.on()) {
      screen_.chip().reset();
    }
    load_.sample(keyboard_.pressed(load_key_));
    protect_.sample(keyboard_.pressed(protect_key_));

    // The encoder shifts a digit in as a key goes down.
    const std::uint32_t pad = keyboard_.line(kPadLine);
    const std::uint32_t pressed = pad & ~pad_held_;
    pad_held_ = pad;
    if (pressed != 0) {
      keyed_ = static_cast<std::uint8_t>((keyed_ << 4) | std::countr_zero(pressed));
      if (load_.on()) {
        digits_ = keyed_;
      }
    }
    const bool input = keyboard_.pressed(input_key_) || auto_input_;
    if (input && !input_held_ && load_.on()) {
      load_byte_ = true;
    } else if (!load_.on()) {
      load_byte_ = false;
    }
    input_held_ = input;

    using Mode = devices::Cdp1802Mode;
    const bool run = run_.on() && !reset_held_;
    if (load_.on()) {
      cpu_.set_mode(run ? Mode::Pause : Mode::Load);
    } else {
      cpu_.set_mode(run ? Mode::Run : Mode::Reset);
    }
  }

  // The board's two digits and the LED on Q, in the blank lines below the picture.
  void draw_panel() {
    const int top = basic_ ? FullBasic::kTerminalHeight : 202;
    constexpr int kFirstDigit = 312;
    constexpr int kDigitPitch = 28;
    draw_digit(kFirstDigit, top, digits_ >> 4);
    draw_digit(kFirstDigit + kDigitPitch, top, digits_ & 0x0F);
    constexpr int kLedX = 284;
    constexpr int kLedSize = 8;
    fill(kLedX, top + 10, kLedSize, kLedSize, cpu_.Q ? kLit : kUnlit);
  }
  void draw_digit(int left, int top, int value) {
    // segments a to g from bit 0, as the 9368 decoder shows the sixteen digits
    constexpr std::array<std::uint8_t, 16> kSegments = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07,
                                                        0x7F, 0x6F, 0x77, 0x7C, 0x39, 0x5E, 0x79, 0x71};
    struct Bar {
      int x, y, width, height;
    };
    constexpr std::array<Bar, 7> kBars = {{{3, 0, 12, 3},
                                           {15, 2, 3, 12},
                                           {15, 15, 3, 12},
                                           {3, 26, 12, 3},
                                           {0, 15, 3, 12},
                                           {0, 2, 3, 12},
                                           {3, 13, 12, 3}}};
    const int segments = kSegments[static_cast<std::size_t>(value)];
    for (std::size_t bar = 0; bar < kBars.size(); ++bar) {
      const bool lit = ((segments >> bar) & 1) != 0;
      fill(left + kBars[bar].x, top + kBars[bar].y, kBars[bar].width, kBars[bar].height, lit ? kLit : kUnlit);
    }
  }
  void fill(int left, int top, int width, int height, std::uint32_t colour) {
    std::uint32_t* pixels = basic_ ? basic_->pixels() : screen_.pixels();
    const int pitch = basic_ ? FullBasic::kWidth : screen_.width();
    for (int y = top; y < top + height; ++y) {
      std::fill_n(pixels + static_cast<std::ptrdiff_t>(y) * pitch + left, width, colour);
    }
  }

  // ---- emu::OnScreenKeyboard ----
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    std::vector<KeyboardRow> rows = keyboard_.layout();
    if (basic_) {
      constexpr float kPadIndent = 4.5f; // the board, drawn above the keyboard's middle
      for (KeyboardRow& row : rows) {
        row.indent = kPadIndent;
      }
      const auto keys = basic_->keyboard().layout();
      rows.insert(rows.end(), keys.begin(), keys.end());
    }
    return rows;
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"elf2"}; }

  static constexpr std::uint32_t kLit = 0xFFFF3020u;
  static constexpr std::uint32_t kUnlit = 0xFF280806u;

  const bool basic_fitted_;
  std::unique_ptr<FullBasic> basic_;
  std::int32_t start_frame_ = 0;
  bool auto_input_ = false; // of the start: IN is down
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kMonitorSize> rom_{};
  const bool giant_board_;
  const bool ascii_fitted_;

  MatrixKeyboard keyboard_;
  const std::size_t run_key_;
  const std::size_t load_key_;
  const std::size_t protect_key_;
  const std::size_t input_key_;
  std::unique_ptr<AsciiKeyboard> ascii_;
  PixieScreen screen_{devices::kCdp1861Timing, PixieScreen::kNtsc, kDotScale};
  devices::OneBitBeeper speaker_{"speaker"};

  Toggle run_;
  Toggle load_;
  Toggle protect_;
  std::uint32_t pad_held_ = 0;
  bool input_held_ = false;
  std::uint8_t keyed_ = 0;  // the last two digits keyed in
  std::uint8_t digits_ = 0; // what the display shows
  bool load_byte_ = false;  // IN has asked for a DMA cycle
  bool show_panel_ = true;

  CosmacPrograms programs_;
  ImageSlot program_slot_{{"program", "Program", {"hex", "bin", "ram", "cos", "ch8", "c8"}, false},
                          [this](std::span<const std::uint8_t> image, const std::string& name) {
                            if (basic_) {
                              throw std::runtime_error("Programs go to address 0, where Full BASIC's ROM is: take the "
                                                       "Full BASIC board out first.");
                            }
                            programs_.check(image, name, ram_.size());
                          },
                          [this](std::span<const std::uint8_t> image, const std::string& name, bool restored) {
                            insert_program(image, name, restored);
                          }};
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_domain_{"ROM", std::span(rom_), false};
  ByteSpanDomain basic_domain_{"Full BASIC ROM", {}, false};
  TerminalDomain terminal_domain_{basic_};
};

class Elf2Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    auto list = model_presets(sync_schema(), "model", "Netronics ");
    list.push_back({"elf2-bare",
                    "Netronics ELF II as first built",
                    "256 bytes and no ROM: key a program in with LOAD and IN.",
                    {{"ram", std::string("256")}, {"giant_board", false}}});
    list.push_back({"elf2-full-basic",
                    "Netronics ELF II with Full BASIC",
                    "BASIC in ROM with a calculator chip for its arithmetic, on a terminal.",
                    {{"full_basic", true}}});
    list.push_back({"elf2-ascii",
                    "Netronics ELF II with the ASCII keyboard",
                    "For Tiny BASIC, which goes in as a program.",
                    {{"ascii_keyboard", true}}});
    return list;
  }

  const CoreInfo& info() const override {
    static const CoreInfo kInfo{"elf2",
                                "",
                                "ELF II",
                                "ELF II",
                                "Vitrine contributors",
                                "A CDP1802 kit with a hexadecimal pad, two digits and a picture: the ELF of Popular "
                                "Electronics as Netronics sold it.",
                                "Netronics",
                                1977};
    return kInfo;
  }

  [[nodiscard]] std::span<const emu::ModelParts> parts() const override {
    static constexpr emu::ModelParts kParts[] = {
        {"", "RCA CDP1802, 1.79 MHz", "RCA CDP1861, 64x128", "Q", "256 bytes, up to 60K", "cassette (Giant Board)"},
    };
    return kParts;
  }

  const SettingsSchema& sync_schema() const override {
    static const SettingsSchema kSync = [] {
      SettingsSchema schema;
      schema.add_enum("model", "Model", "", "elf2", {{"elf2", "ELF II"}});
      schema.add_enum("ram", "Memory", "The kit's 256 bytes, or memory boards.", "16",
                      {{"256", "256 bytes"}, {"4", "4K"}, {"16", "16K"}, {"60", "60K"}});
      schema.add_bool("giant_board", "Giant Board",
                      "Netronics' first expansion: a monitor in ROM and the cassette interface.", true);
      schema.add_bool(
          "ascii_keyboard", "ASCII keyboard",
          "Netronics' typewriter keyboard, for Tiny BASIC. It takes the flag line on which games written in "
          "CHIP-8 read the hexadecimal pad.",
          false);
      schema.add_bool("full_basic", "Full BASIC and Math board",
                      "Netronics' BASIC in ROM, with a calculator chip that does its arithmetic, on a 300 baud "
                      "terminal. It comes with the Giant Board, and its memory starts at 2000 (hexadecimal).",
                      false);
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
      schema.add_int("volume", "Sound volume", "A loudspeaker on Q, as its owners added.", 50, 0, 100);
      schema.add_bool("panel", "Show the board's displays",
                      "The two hexadecimal digits and Q's LED, drawn below the picture.", true);
      return schema;
    }();
    return kSettings;
  }

  std::span<const FirmwareRequirement> firmware() const override {
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"giantboard",
         "Giant Board monitor, as Intel HEX",
         true,
         {{"6f6e2bb58a84493a34b3f2e8a9d10859c0c10123", 733, "Giant Board monitor"}}},
        {"elf_chip8",
         "CHIP-8 interpreter for the ELF II, for .ch8 programs",
         false,
         {{"4e1f5b6068e8fe2dba4270b756dba5e3627ad84f", 1728, "ELF II CHIP-8 interpreter"}}},
        {"elf_full_basic",
         "Full BASIC, for the Full BASIC and Math board",
         false,
         {{"ae25417dafc32cc5720e35e5e8a6c26b9fd09e76", 6144, "Netronics Full BASIC"}}},
    };
    return kFirmware;
  }

  std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(keyboard_rows(true));
    bindings.merge(MatrixKeyboard::bindings(keyboard_rows(false)));
    bindings.merge(TerminalKeyboard::bindings());
    return bindings;
  }

  std::unique_ptr<Core> create(const CoreCreateParams& params) const override { return std::make_unique<Elf2>(params); }
};

} // namespace

const emu::CoreFactory& elf2_factory() {
  static const Elf2Factory kFactory;
  return kFactory;
}

} // namespace vitrine::cores
