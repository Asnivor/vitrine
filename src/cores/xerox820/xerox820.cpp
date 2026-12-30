// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0
//               src/mame/xerox/xerox820.cpp, xerox820.h (BSD-3-Clause, copyright-holders Curt Coder)

// The Xerox 820 and 820-II, office computers for CP/M, and the Ferguson Big Board, the kit whose design Xerox bought
// for them. docs/xerox820.md has the details.
//
// One board holds the Z80, 64K, a screen of text and the Zilog chips. The ROM and the screen's memory lie over the
// start of the RAM while a port says so. As on the Kaypro, which was made after it, a halted CPU takes the disk
// controller's requests as NMIs.

#include "cores/xerox820/xerox820.h"

#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/daisy_chain.h"
#include "cores/cpm/floppy_board.h"
#include "cores/cpm/mono_screen.h"
#include "cores/cpm/raster_clock.h"
#include "cores/cpm/serial_clock.h"
#include "cores/shared/terminal_keyboard.h"
#include "cores/xerox820/keyboard.h"
#include "cores/xerox820/models.h"
#include "devices/io/z80ctc/z80ctc.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/io/z80pio/z80pio.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/terminal/ascii_terminal/ascii_terminal.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;
using xerox820::Board;

constexpr std::size_t kRamSize = 0x10000;
constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kVideoSize = 0x1000;
constexpr std::size_t kFontHalf = 0x800; // a character ROM
constexpr std::uint16_t kVideoStart = 0x3000;
constexpr std::uint16_t kVideoEnd = 0x4000;

// The picture: 80 characters by 24, each of 7 dots by 10 lines.
constexpr std::int64_t kDotHz = 10'694'250;
constexpr int kLineDots = 700;
constexpr int kFrameLines = 260;
constexpr int kColumns = 80;
constexpr int kRows = 24;
constexpr int kCellWidth = 7;
constexpr int kCellHeight = 10;
constexpr int kWidth = kColumns * kCellWidth;
constexpr int kHeight = kRows * kCellHeight;
constexpr int kGlyphRows = 8;
constexpr std::size_t kRowBytes = 128;
constexpr std::uint32_t kBlinkFrames = 8;

// More cells than this on a turn, and a disk is an 8-inch one.
constexpr int kEightInchCells = 150'000;
// Shugart's SA400 and its successors, and the SA800.
constexpr devices::FloppyDriveProfile kFiveInch{40, 2, 300, 400, 6, 15};
constexpr devices::FloppyDriveProfile kEightInch{77, 2, 360, 400, 3, 8};

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("model", "Model", "The machine.", "820",
               {{"820", "Xerox 820"}, {"820ii", "Xerox 820-II"}, {"bigboard", "Big Board"}});
    s.add_bool("printer", "Printer",
               "A printer on the second serial port. What it prints is kept in a file.", true);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    cpm::add_phosphor_setting(s, "White");
    s.add_int("speaker_volume", "Beeper", "The volume of the Big Board's and the 820-II's beeper.", 50, 0, 100);
    return s;
  }();
  return schema;
}

std::vector<std::uint8_t> required_rom(const CoreCreateParams& params, const std::string& id, std::size_t size) {
  auto rom = params.firmware ? params.firmware(id) : std::nullopt;
  if (!rom || rom->size() != size) {
    throw std::runtime_error("This Xerox needs its ROM \"" + id + "\": see the firmware manager");
  }
  return std::vector<std::uint8_t>(rom->begin(), rom->end());
}

class Xerox820 final : public cpm::CpmMachine<Xerox820>, private xerox820::Keyboard::Listener {
  using Base = cpm::CpmMachine<Xerox820>;

public:
  explicit Xerox820(const CoreCreateParams& params)
      : Xerox820(params, xerox820::find_model(params.sync_settings.get_string("model"))) {}

  // ---- Core ----
  [[nodiscard]] VideoView video() const override { return screen_.view(); }
  [[nodiscard]] Rational refresh_rate() const override { return raster_.refresh_rate(); }
  void put_settings(const SettingsValues& settings) override {
    screen_.set_phosphor(settings.get_string("phosphor"));
    const auto volume = static_cast<int>(settings.get_int("speaker_volume"));
    speaker_.set_volume(volume);
    beeper_.set_volume(volume);
  }
  void sync_state(StateArchive& ar) override {
    ar.section("xerox820", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("frames", frames_);
        ar.sync("system_port", system_port_);
        ar.sync("last_fetch", reti_.last());
        ar.sync("scroll", scroll_);
        ar.sync("attribute", attribute_);
        ar.sync("double_density", double_density_);
        ar.sync("board_key", board_key_);
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("video", std::span(video_));
      });
      raster_.sync_state(ar);
      serial_clock_.sync_state(ar);
      if (keyboard_) {
        keyboard_->sync_state(ar);
      } else {
        board_keyboard_->sync_state(ar);
      }
      speaker_.sync_state(ar);
      beeper_.sync_state(ar);
      sio_.sync_state(ar);
      system_pio_.sync_state(ar);
      general_pio_.sync_state(ar);
      ctc_.sync_state(ar);
      floppy_.sync_state(ar);
      sync_disks(ar);
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    const auto value = read(address);
    if (reti_.fetched(value)) {
      cpm::daisy_reti(sio_, system_pio_, general_pio_, ctc_);
      next_sync_ = now();
    }
    return value;
  }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) {
    if (!banked(address)) {
      ram_[address] = value;
    } else if (address >= kVideoStart && address < kVideoEnd) {
      video_[address - kVideoStart] = value;
    }
  }
  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    next_sync_ = time;
    switch ((port & 0xFF) >> 2) {
    case 0x04 >> 2: return sio_.read(port & 1, (port & 2) != 0);
    case 0x08 >> 2: return general_pio_.read_alt(port & 3);
    case 0x10 >> 2: return floppy_.read(port & 3, time);
    case 0x18 >> 2: return ctc_.read(port & 3, time);
    case 0x1C >> 2: return system_pio_.read_alt(port & 3);
    default: return 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    next_sync_ = time;
    switch ((port & 0xFF) >> 2) {
    case 0x00 >> 2: serial_clock_.select(0, value); break;
    case 0x04 >> 2: sio_.write(port & 1, (port & 2) != 0, value); break;
    case 0x08 >> 2: general_pio_.write_alt(port & 3, value); break;
    case 0x0C >> 2: serial_clock_.select(1, value); break;
    case 0x10 >> 2: floppy_.write(port & 3, value, time); break;
    case 0x14 >> 2: scroll_ = static_cast<std::uint8_t>(port >> 8 & 0x1F); break; // the latch is on the address bus
    case 0x18 >> 2: ctc_.write(port & 3, value, time); break;
    case 0x1C >> 2: system_pio_.write_alt(port & 3, value); break;
    default:
      if (model_.board == Board::k820II) {
        write_second_board(port & 0xFF, time);
      }
      break;
    }
  }
  std::uint8_t acknowledge() {
    next_sync_ = now();
    return cpm::daisy_acknowledge(sio_, system_pio_, general_pio_, ctc_).value_or(0xFF);
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (!banked(address)) {
      return ram_[address];
    }
    if (address < kRomSize) {
      return rom_[address];
    }
    return address >= kVideoStart && address < kVideoEnd ? video_[address - kVideoStart] : 0xFF;
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  void catch_up_disks() { floppy_.catch_up(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    while (time >= raster_.next_at()) {
      const int line = raster_.next_line();
      if (line < kHeight) {
        draw_line(line);
      } else if (line == kHeight) {
        ++frames_;
        frame_done_ = true;
      }
    }
    if (keyboard_) {
      keyboard_->run_to(time);
    }
    polled_ = true; // the keyboard looks at its keys all the time, whatever the program does
    beeper_.run_to(time, frame_base_, synth_);
    ctc_.run_to(time);
    serial_clock_.run_to(time, sio_);
    cpm::FloppyBoard::Halted disk;
    if (cpu_.halted) {
      disk = floppy_.halted(time);
    }
    cpu_.SetNonMaskableInterrupt(disk.request);
    cpu_.FlagI = cpm::daisy_request(sio_, system_pio_, general_pio_, ctc_);
    next_sync_ = disk.waiting ? time + kHaltCycles
                              : std::max(time + 1, std::min(raster_.next_at(), ctc_.next_event()));
  }

private:
  // The system port, the first half of a PIO.
  static constexpr std::uint8_t kDrives = 0x03;    // one bit for each; the Big Board's: a number
  static constexpr std::uint8_t kSide = 0x04;      // the Big Board's: motors off
  static constexpr std::uint8_t kKeyReady = 0x08;  // read
  static constexpr std::uint8_t kEightInchDrive = 0x10; // read
  static constexpr std::uint8_t kTwoSides = 0x20;  // read; the Big Board's: written, the beeper
  static constexpr std::uint8_t kAttributes = 0x40;
  static constexpr std::uint8_t kRomIn = 0x80;
  static constexpr std::uint8_t kFloppyBoard = 0x01; // read from the 820-II's disk board: it is for floppy disks
  static constexpr std::uint8_t kFloppyFirst = 0x02; // and A is one of them

  static constexpr std::int64_t kHaltCycles = 4; // of the NOPs that a halted CPU runs
  static constexpr int kBeeperHertz = 950;       // the user's to choose; an estimate
  static constexpr int kBeepMilliseconds = 40;

  // What the characters with bit 7 look like on an 820-II, by the last of the ports 34 to 36 that was written.
  enum Attribute : std::uint8_t { kBlink = 0, kInverseOrGraphics = 1, kLow = 2 };

  Xerox820(const CoreCreateParams& params, const xerox820::Model& model)
      : Base(std::string(model.name) + " Controller", static_cast<double>(model.cpu_hz), kFiveInch), model_(model),
        raster_({model.cpu_hz, kDotHz, kLineDots, kFrameLines}), serial_clock_(model.cpu_hz),
        floppy_(drives_, model.cpu_hz,
                {model.board == Board::k820II ? cpm::FloppyBoard::Chip::kWd1793 : cpm::FloppyBoard::Chip::kFd1771,
                 true}),
        beeper_(model.cpu_hz, kBeeperHertz, kBeepMilliseconds) {
    load_roms(params);
    if (model_.board == Board::kBigBoard) {
      board_keyboard_.emplace(controller_def_);
    } else {
      keyboard_.emplace(controller_def_, required_rom(params, "xerox820.keyboard", xerox820::Keyboard::kRomSize),
                        model_.cpu_hz, model_.board == Board::k820II,
                        static_cast<xerox820::Keyboard::Listener&>(*this)); // the optional can't see a private base
    }
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "dsk", "img", "hfe", "scp", "mfi", "com"});
    has_printer_ = params.sync_settings.get_bool("printer");

    system_pio_.in_pa = [this] { return read_system_port(); };
    system_pio_.out_pa = [this](std::uint8_t value) { write_system_port(value); };
    system_pio_.in_pb = [this] { return static_cast<std::uint8_t>(~(keyboard_ ? keyboard_->data() : board_key_)); };
    general_pio_.in_pa = general_pio_.in_pb = [] { return std::uint8_t{0xFF}; };
    ctc_.set_zero_count_listener(&Xerox820::timer_ran_out, this);
    sio_.set_receive_fifo(true);
    sio_.set_transmit_listener(&Xerox820::serial_sent, this);

    for (std::size_t drive = 0; drive < drives_.size(); ++drive) {
      disk_changed(drive);
    }
    floppy_.set_eight_inch(eight_inch_[0], 0);
    put_settings(params.settings);
    raster_.set_line(kHeight); // a frame ends as the picture does
    power_on();
  }

  void load_roms(const CoreCreateParams& params) {
    rom_.fill(0xFF);
    const auto put = [&](const char* id, auto& memory, std::size_t place) {
      std::ranges::copy(required_rom(params, id, kFontHalf), memory.begin() + static_cast<std::ptrdiff_t>(place));
    };
    switch (model_.board) {
    case Board::kBigBoard:
      put("xerox820.bigboard", rom_, 0);
      put("xerox820.bigboard_font", font_, 0);
      break;
    case Board::k820:
      put("xerox820.u64", rom_, 0);
      put("xerox820.u63", rom_, 0x800);
      put("xerox820.u92", font_, 0);
      break;
    case Board::k820II:
      put("xerox820.u33", rom_, 0);
      put("xerox820.u34", rom_, 0x800);
      put("xerox820.u35", rom_, 0x1000);
      put("xerox820.u57", font_, 0);
      put("xerox820.u58", font_, kFontHalf);
      break;
    }
  }

  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    video_.fill(0x20);
    scroll_ = 0;
    if (keyboard_) {
      keyboard_->power_on(now());
    } else {
      board_keyboard_->reset();
    }
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    system_port_ = kRomIn;
    attribute_ = kInverseOrGraphics;
    double_density_ = false;
    reti_.last() = 0;
    sio_.reset();
    system_pio_.reset();
    general_pio_.reset();
    ctc_.reset();
    floppy_.reset(now());
    choose_drive();
    cpu_.Reset();
    next_sync_ = now();
  }

  // The machine's memory from here is the ROM's and the screen's.
  [[nodiscard]] bool banked(std::uint16_t address) const {
    return (system_port_ & kRomIn) != 0 && address < (model_.board == Board::k820II ? 0xC000 : kVideoEnd);
  }

  // ---- the system port ----
  std::uint8_t read_system_port() {
    std::uint8_t value = system_pio_.rdy_b() ? kKeyReady : 0;
    const int drive = selected_drive();
    const auto index = static_cast<std::size_t>(std::max(drive, 0));
    if (eight_inch_[index]) {
      value |= kEightInchDrive;
    }
    if (drives_[index].disk != nullptr && drives_[index].disk->sides() == 2) {
      value |= kTwoSides;
    }
    if (model_.board == Board::k820II) {
      value |= kFloppyBoard | kFloppyFirst;
    }
    return value;
  }
  void write_system_port(std::uint8_t value) {
    const auto rising = static_cast<std::uint8_t>(value & ~system_port_);
    system_port_ = value;
    if (model_.board == Board::kBigBoard && (rising & kTwoSides) != 0) {
      beeper_.ring(now());
    }
    choose_drive();
  }
  // The output port's bits; the bits that are inputs read as ones there, and none of these is one.
  [[nodiscard]] int selected_drive() const {
    if (model_.board == Board::kBigBoard) {
      const int number = system_port_ & kDrives;
      return (system_port_ & kSide) == 0 && number < 2 ? number : -1;
    }
    return (system_port_ & 0x01) != 0 ? 0 : (system_port_ & 0x02) != 0 ? 1 : -1;
  }
  void choose_drive() {
    const auto time = now();
    const int drive = selected_drive();
    const bool motors = model_.board == Board::kBigBoard ? (system_port_ & kSide) == 0 : drive >= 0;
    const int side = model_.board != Board::kBigBoard && (system_port_ & kSide) != 0 ? 1 : 0;
    floppy_.select(drive, side, double_density_, time);
    if (drive >= 0) {
      floppy_.set_eight_inch(eight_inch_[static_cast<std::size_t>(drive)], time);
    }
    for (int d = 0; d < 2; ++d) {
      // an 8-inch drive's motor runs from the mains, except where the Big Board's relay is in its way
      const bool always = eight_inch_[static_cast<std::size_t>(d)] && model_.board != Board::kBigBoard;
      floppy_.set_motor(d, motors || always, time);
    }
  }
  // Each drive is of the size of the disk that is put in it.
  void disk_changed(std::size_t drive) override {
    const auto* disk = drives_[drive].disk.get();
    const auto track = disk != nullptr ? disk->track(0, 0) : nullptr;
    const bool large = track != nullptr ? track->cell_count() > kEightInchCells : model_.eight_inch;
    const auto& profile = large ? kEightInch : kFiveInch;
    if (large != eight_inch_[drive] || drives_[drive].profile().rpm != profile.rpm) {
      eight_inch_[drive] = large;
      drives_[drive].set_profile(profile);
    }
    choose_drive();
  }

  // ---- the ports that only the 820-II has ----
  void write_second_board(int port, std::int64_t time) {
    switch (port) {
    case 0x28:
    case 0x29: speaker_.set_level(synth_, audio_time(), port == 0x29); break;
    case 0x30:
    case 0x31:
      double_density_ = port == 0x31;
      floppy_.catch_up(time);
      choose_drive();
      break;
    case 0x34: attribute_ = kBlink; break;
    case 0x35: attribute_ = kInverseOrGraphics; break;
    case 0x36: attribute_ = kLow; break;
    default: break;
    }
  }

  // ---- the chips' listeners ----
  static void timer_ran_out(void* context, int channel, std::int64_t cycle) {
    if (channel == 0 || channel == 2) { // each counts the next one
      static_cast<Xerox820*>(context)->ctc_.pulse_trigger(channel + 1, cycle);
    }
  }
  static void serial_sent(void* context, int channel, std::uint8_t character) {
    auto& machine = *static_cast<Xerox820*>(context);
    if (channel == 1 && machine.has_printer_) {
      machine.print(character);
    }
  }
  void keyboard_strobe(bool level) override { system_pio_.strobe_b(level); }

  void read_controls(const InputFrame& input) override {
    if (keyboard_) {
      keyboard_->sample(input);
      return;
    }
    if (const auto key = board_keyboard_->sample(input)) {
      board_key_ = arrow_code(*key);
      system_pio_.strobe_b(false);
      system_pio_.strobe_b(true);
      next_sync_ = now();
    }
  }
  // The arrows send what the monitor's own screen takes for them.
  [[nodiscard]] static std::uint8_t arrow_code(std::uint8_t key) {
    switch (key) {
    case TerminalKeyboard::kUp: return 0x0B;
    case TerminalKeyboard::kDown: return 0x0A;
    case TerminalKeyboard::kRight: return 0x0C;
    case TerminalKeyboard::kLeft: return 0x08;
    default: return key;
    }
  }
  void before_audio(std::uint32_t /*cycles*/) override { beeper_.run_to(now(), frame_base_, synth_); }

  // ---- the picture ----
  void draw_line(int y) {
    const int top = scroll_ + 1 < kRows ? scroll_ + 1 : 0;
    const int row = (top + y / kCellHeight) % kRows;
    const int glyph_row = y % kCellHeight;
    const std::uint8_t* codes = &video_[static_cast<std::size_t>(row) * kRowBytes];
    std::uint32_t* out = screen_.line(y);
    for (int column = 0; column < kColumns; ++column, out += kCellWidth) {
      const auto shown = glyph(codes[column], glyph_row);
      const auto ink = screen_.ink(shown.dim ? cpm::MonoScreen::kDim : cpm::MonoScreen::kBright);
      for (int dot = 0; dot < kCellWidth; ++dot) {
        out[dot] = (shown.dots << dot & 0x40) != 0 ? ink : screen_.ink(cpm::MonoScreen::kDark);
      }
    }
  }
  struct Glyph {
    std::uint8_t dots = 0; // the leftmost in bit 6
    bool dim = false;
  };
  // A character ROM's dots are lit where its bits are 0. Its second half has the plain characters; its first what a
  // character with bit 7 changes to: nothing at all, which makes it blink, or another look.
  [[nodiscard]] Glyph glyph(std::uint8_t code, int row) const {
    const bool marked = (code & 0x80) != 0 && ((system_port_ & kAttributes) != 0 || model_.board == Board::k820II);
    const bool blinked_out = (frames_ & kBlinkFrames) != 0;
    const auto character = static_cast<std::size_t>(code & 0x7F);
    const auto dots = [&](std::size_t half) {
      if (row >= kGlyphRows) {
        return std::uint8_t{0};
      }
      return static_cast<std::uint8_t>(~font_[half * 0x400 + character * kGlyphRows + static_cast<std::size_t>(row)] &
                                       0x7F);
    };
    constexpr std::size_t kPlain = 1;
    if (model_.board != Board::k820II) { // five dots, between two that are always dark
      const auto five = dots(marked && blinked_out ? 0 : kPlain) & 0x1F;
      return {static_cast<std::uint8_t>(five << 1), false};
    }
    if (!marked) {
      return {dots(kPlain), false};
    }
    const bool chosen = (system_port_ & kAttributes) != 0;
    switch (attribute_) {
    case kLow: return {dots(kPlain), true};
    case kBlink: return {blinked_out ? std::uint8_t{0} : dots(kPlain), false};
    default: break;
    }
    if (chosen) { // inverse, on the two lines below the ROM's as well
      return {row < kGlyphRows ? dots(0) : std::uint8_t{0x7F}, false};
    }
    // graphics, whose last line goes on to the next character
    constexpr std::size_t kGraphics = 2;
    return {static_cast<std::uint8_t>(~font_[kGraphics * 0x400 + character * kGlyphRows +
                                             static_cast<std::size_t>(std::min(row, kGlyphRows - 1))] &
                                      0x7F),
            false};
  }

  // ---- what the host sees ----
  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, "xerox820",
                                  model_.board == Board::kBigBoard ? "ibm-3740" : "xerox-820");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "xerox820", "img");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }
  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"System port", system_port_, 8});
    out.push_back({"Scroll", scroll_, 8});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    out.insert(out.end(), {&ram_domain_, &video_domain_, &rom_domain_, &font_domain_});
  }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override {
    return keyboard_ ? keyboard_->layout() : board_keyboard_->layout();
  }
  [[nodiscard]] KeyboardStyle keyboard_style() const override {
    return {model_.board == Board::kBigBoard ? "terminal" : "xerox820"};
  }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return keyboard_ && keyboard_->locked() ? std::vector<std::string>{"Key Lock"} : std::vector<std::string>{};
  }

  const xerox820::Model& model_;
  cpm::RasterClock raster_;
  cpm::SerialClock serial_clock_;
  cpm::FloppyBoard floppy_;
  cpm::MonoScreen screen_{kWidth, kHeight, 16, 8};
  std::optional<xerox820::Keyboard> keyboard_;      // Xerox's
  std::optional<TerminalKeyboard> board_keyboard_;  // or any that sends ASCII, for the Big Board
  devices::Z80Dart sio_;        // A a modem, B a printer
  devices::Z80Pio system_pio_;  // the system port and the keyboard
  devices::Z80Pio general_pio_; // the user's
  devices::Z80Ctc ctc_;
  devices::OneBitBeeper speaker_{"speaker"}; // the 820-II's, which the program moves
  devices::TerminalBell beeper_;             // the Big Board's, which sounds by itself

  std::array<std::uint8_t, kRamSize> ram_{};
  std::array<std::uint8_t, kVideoSize> video_{};
  std::array<std::uint8_t, kRomSize> rom_{};
  std::array<std::uint8_t, 2 * kFontHalf> font_{};

  std::uint8_t system_port_ = kRomIn;
  std::uint8_t scroll_ = 0;
  std::uint8_t attribute_ = kInverseOrGraphics;
  std::uint8_t board_key_ = 0;
  bool double_density_ = false;
  std::array<bool, 2> eight_inch_{};
  cpm::RetiWatch reti_;
  std::uint32_t frames_ = 0;

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain video_domain_{"Video RAM", video_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain font_domain_{"Character ROM", font_, false};
};

class Xerox820Factory final : public CoreFactory {
public:
  [[nodiscard]] std::vector<MachinePreset> presets() const override {
    const auto preset = [](const char* id, const char* name, const char* description) {
      return MachinePreset{id, name, description, {{"model", SettingValue(std::string(id))}}};
    };
    return {preset("820", "Xerox 820", "Xerox's first small computer (1981): a Big Board in the back of a monitor."),
            preset("820ii", "Xerox 820-II", "The faster 820 of 1982, with double density and marked characters."),
            preset("bigboard", "Big Board",
                   "The Ferguson Big Board (1980), a kit for a CP/M computer on one board, with 8-inch drives.")};
  }
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"xerox820",
                                "Xerox 820",
                                "Xerox 820",
                                "Xerox 820",
                                "Vitrine contributors",
                                "The Xerox 820 and 820-II, office computers for CP/M with an 80-column screen, and the "
                                "Ferguson Big Board, the single-board kit they were made from.",
                                "Xerox",
                                1981};
    return kInfo;
  }
  [[nodiscard]] std::span<const ModelParts> parts() const override {
    static constexpr ModelParts kParts[] = {
        {"820", "Zilog Z80, 2.5 MHz", "80 columns by 24 (discrete logic)", "None", "64K",
         "Two 5.25-inch or 8-inch disk drives (FD1771)"},
        {"820ii", "Zilog Z80A, 4 MHz", "80 columns by 24 (discrete logic)", "One-bit speaker", "64K",
         "Two 5.25-inch or 8-inch disk drives (FD1797)"},
        {"bigboard", "Zilog Z80, 2.5 MHz", "80 columns by 24 (discrete logic)", "Beeper", "64K",
         "Two 8-inch disk drives (FD1771)"},
    };
    return kParts;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::span<const FirmwareRequirement> firmware() const override {
    using S = KnownDump::Status;
    static const std::vector<FirmwareRequirement> kFirmware = {
        {"xerox820.u64",
         "Xerox 820 monitor 2.0, first half (U64)",
         true,
         {{"b4ea0ae23d281a687956e8a514cb364a1372678e", 2048, "x820v20.u64", S::Ideal}}},
        {"xerox820.u63",
         "Xerox 820 monitor 2.0, second half (U63)",
         true,
         {{"4fd2b209a6e6ff9b0c41800eb5228c34a0d7f7ef", 2048, "x820v20.u63", S::Ideal}}},
        {"xerox820.u92",
         "Xerox 820 character ROM (U92)",
         true,
         {{"ad0ea346aa257a53ad5701f4201896a2b3a0f928", 2048, "x820.u92", S::Ideal}}},
        {"xerox820.keyboard",
         "Xerox 820 and 820-II keyboard ROM (8748)",
         true,
         {{"3f05959f54a558b273567b1b4f0c7cdf46d8d9bf", 1024, "820iikey.bin", S::Ideal}}},
        {"xerox820.u33",
         "Xerox 820-II monitor 4.01, first part (U33)",
         false,
         {{"194162b3d063b2d1bcad03d0bee51dabce2d1985", 2048, "v401.u33", S::Ideal}}},
        {"xerox820.u34",
         "Xerox 820-II monitor 4.01, second part (U34)",
         false,
         {{"d1de4e11f29799b2024af0412415a07984e58f3a", 2048, "v401.u34", S::Ideal}}},
        {"xerox820.u35",
         "Xerox 820-II monitor 4.01, third part (U35)",
         false,
         {{"136f6b1cf2cd93f0b908688394675ef69883f47b", 2048, "v401.u35", S::Ideal}}},
        {"xerox820.u57",
         "Xerox 820-II character ROM (U57)",
         false,
         {{"df4470c80611c14fa7ea8591f741fbbecdfe4fd9", 2048, "x820ii.u57", S::Ideal}}},
        {"xerox820.u58",
         "Xerox 820-II character ROM (U58)",
         false,
         {{"77f41470b0151945b8d3c3a935fc66409e9157b3", 2048, "x820ii.u58", S::Ideal}}},
        {"xerox820.bigboard",
         "Big Board monitor (U67)",
         false,
         {{"d51a2cbd0aae80315bda9530275aabfe8305364e", 2048, "bigboard.u67", S::Ideal}}},
        {"xerox820.bigboard_font",
         "Big Board character ROM (U73)",
         false,
         {{"7ec73670a4d9d6421a5d6a4c4edc8b7c87923f6c", 2048, "bigboard.u73", S::Ideal}}},
    };
    return kFirmware;
  }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<Xerox820>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    auto bindings = MatrixKeyboard::bindings(xerox820::Keyboard::rows());
    bindings.merge(TerminalKeyboard::bindings()); // the Big Board's keys that Xerox's keyboard doesn't have
    return bindings;
  }
};

} // namespace

const CoreFactory& xerox820_factory() {
  static const Xerox820Factory factory;
  return factory;
}

} // namespace vitrine::cores
