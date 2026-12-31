// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/osborne/osbexec.cpp (BSD-3-Clause, copyright-holders Wilbert Pol)

// The Osborne Executive (1983): the Osborne 1's successor, for CP/M Plus. A Z80A at 3.99 MHz with 128K, a 7-inch screen
// of 80 columns whose characters are in RAM, and two half-height drives. docs/osborne.md has the details.
//
// Its devices are on I/O ports, and port A of its first 6821 banks the memory: bit 7 puts the ROM at &0000 with 8K of
// RAM of its own after it, bit 6 the screen at &C000, and bit 0 the second 64K. The last 4K are the first bank's
// always.

#include "cores/osborne/executive.h"

#include "common/least.h"
#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/floppy_board.h"
#include "cores/osborne/keyboard.h"
#include "cores/osborne/phosphor.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/sound/beeper/one_bit_beeper.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace vitrine::cores::osborne {

namespace {

using namespace vitrine::emu;

// One crystal of 23.9616 MHz: a sixth for the CPU, half for the dots.
constexpr std::int64_t kCpuHz = 23'961'600 / 6;
constexpr int kLineCycles = 256; // 768 dots
constexpr int kLines = 260;
constexpr int kPictureLines = 240;
constexpr int kRowLines = 10; // a character's
constexpr int kColumns = 80;
constexpr std::size_t kRowBytes = 128; // a row of the screen's memory

// The picture shown: 640 dots by 240, with some of the black round it.
constexpr int kBorderX = 24;
constexpr int kBorderY = 8;
constexpr int kPictureWidth = kColumns * 8;
constexpr int kViewWidth = kPictureWidth + 2 * kBorderX;
constexpr int kViewHeight = kPictureLines + 2 * kBorderY;

constexpr std::size_t kBankSize = 0x10000;
constexpr std::size_t kRomSize = 0x2000;
constexpr std::size_t kRomRamSize = 0x2000;
constexpr std::size_t kVideoSize = 0x2000;
constexpr std::size_t kAttributes = 0x1000; // in the screen's memory: the characters come first
constexpr std::size_t kFontSize = 0x1000;
constexpr std::size_t kSecondFont = 0x800;

constexpr std::uint16_t kRomRamStart = 0x2000;
constexpr std::uint16_t kRomRamEnd = 0x4000;
constexpr std::uint16_t kVideoStart = 0xC000;
constexpr std::uint16_t kVideoEnd = 0xE000;
constexpr std::uint16_t kCommonStart = 0xF000;

// The first 6821's port A.
constexpr std::uint8_t kSecondBank = 0x01;
constexpr std::uint8_t kVideoIn = 0x40;
constexpr std::uint8_t kRomIn = 0x80;

// Its port B.
constexpr std::uint8_t kSingleDensity = 0x01;
constexpr std::uint8_t kSelectB = 0x02;
constexpr std::uint8_t kSelectA = 0x04;
constexpr std::uint8_t kSpeakerOff = 0x08;

// The second 6821's port B, when it drives a Centronics printer: the bits that are outputs then, and the strobe.
constexpr std::uint8_t kPrinterOutputs = 0xA0;
constexpr std::uint8_t kPrinterStrobe = 0x20;

// An attribute.
constexpr std::uint8_t kOtherFont = 0x10;
constexpr std::uint8_t kBlinking = 0x20;
constexpr std::uint8_t kUnderlined = 0x40;
constexpr std::uint8_t kBright = 0x80;

class Executive final : public cpm::CpmMachine<Executive> {
  using Base = cpm::CpmMachine<Executive>;

public:
  explicit Executive(const CoreCreateParams& params)
      // half-height drives: one side, 40 tracks
      : Base("Osborne Executive Controller", static_cast<double>(kCpuHz), {40, 1, 300, 400, 6, 15}),
        floppy_(drives_, kCpuHz) {
    const auto rom = params.firmware ? params.firmware("osborne.executive") : std::nullopt;
    if (!rom || rom->size() != rom_.size()) {
      throw std::runtime_error("The Osborne Executive needs its ROM \"osborne.executive\": see the firmware manager");
    }
    std::ranges::copy(*rom, rom_.begin());
    pixels_.assign(static_cast<std::size_t>(kViewWidth) * kViewHeight, kBlack);

    keyboard_.add_buttons(controller_def_);
    add_power_buttons();
    add_floppy_slots(2, {"imd", "td0", "dsk", "cpm", "img", "hfe", "scp", "mfi", "com"});
    has_printer_ = true;

    // The PIAs' interrupts reach the CPU at once: nothing here is timed against them.
    system_pia_.irq_delay = 1;
    parallel_pia_.irq_delay = 1;
    sio_.set_transmit_listener(&Executive::serial_sent, this);
    put_settings(params.settings);
    power_on();
    next_line_at_ = kLineCycles;
    next_sync_ = 0;
  }

  // ---- Core ----
  [[nodiscard]] VideoView video() const override {
    // 640 by 240 dots fill a 4:3 screen
    return VideoView{pixels_.data(), kViewWidth, kViewHeight, kViewWidth, kViewWidth, kViewHeight * 2};
  }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCpuHz), static_cast<std::uint64_t>(kLineCycles) * kLines};
  }
  void put_settings(const SettingsValues& settings) override {
    ink_ = inks(settings.get_string("phosphor"), kAmberPhosphor);
    beeper_.set_volume(static_cast<int>(settings.get_int("beeper_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("executive", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync("next_line_at", next_line_at_);
        ar.sync("line", line_);
        ar.sync("banks", banks_);
        ar.sync("attribute_latch", attribute_latch_);
        ar.sync("frame_counter", frame_counter_);
        ar.sync("last_fetch", last_fetch_);
        ar.sync("selected_drive", selected_drive_);
        ar.sync("single_density", single_density_);
        ar.sync("strobe", strobe_);
        ar.sync("timer_time", timer_time_);
        ar.sync("timer_phase", timer_phase_);
        ar.sync("spindle_phase", spindle_phase_);
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("rom_ram", std::span(rom_ram_));
        ar.sync_array("video", std::span(video_));
        ar.sync_array("font", std::span(font_));
      });
      keyboard_.sync_state(ar);
      ar.section("system_pia", 1, [&] { system_pia_.sync_state(ar); });
      ar.section("parallel_pia", 1, [&] { parallel_pia_.sync_state(ar); });
      timer_.sync_state(ar);
      sio_.sync_state(ar);
      beeper_.sync_state(ar);
      floppy_.sync_state(ar);
      sync_disks(ar);
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    const auto value = read(address);
    if (value == 0x4D && last_fetch_ == 0xED) { // RETI, which the SIO watches for
      sio_.reti();
      next_sync_ = now();
    }
    last_fetch_ = value;
    return value;
  }
  std::uint8_t read(std::uint16_t address) {
    if (is_character(address)) { // which takes the character's attribute along
      attribute_latch_ = video_[address - kVideoStart + kAttributes];
    }
    return peek_bus(address);
  }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address < kRomSize && (banks_ & kRomIn) != 0) {
      if (address < kFontSize) {
        font_[address] = value; // the characters are written through the ROM
      }
      return;
    }
    place(*this, address) = value;
    if (is_character(address)) {
      video_[address - kVideoStart + kAttributes] = attribute_latch_;
    }
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (address < kRomSize && (banks_ & kRomIn) != 0) {
      return rom_[address];
    }
    return place(*this, address);
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) {
    if (address >= kRomSize || (banks_ & kRomIn) == 0) {
      place(*this, address) = value;
    }
  }

  std::uint8_t in(std::uint16_t port) {
    const auto time = now();
    const int reg = port & 3;
    next_sync_ = time;
    switch ((port >> 2) & 0x3F) {
    case 0: return system_pia_.read(reg, time);
    case 1:
      run_timer(time);
      return timer_.read(reg);
    case 2: return floppy_.read(reg, time);
    case 3: return sio_.read(reg >> 1, (reg & 1) != 0);
    case 4: return parallel_pia_.read(reg, time);
    case 5:
      polled_ = true;
      return keyboard_.read(port >> 8);
    case 6: return frame_counter_;
    default: return 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    const auto time = now();
    const int reg = port & 3;
    next_sync_ = time;
    switch ((port >> 2) & 0x3F) {
    case 0:
      system_pia_.write(reg, value, time);
      system_latches();
      break;
    case 1:
      run_timer(time);
      timer_.write(reg, value);
      break;
    case 2: floppy_.write(reg, value, time); break;
    case 3:
      run_timer(time);
      sio_.write(reg >> 1, (reg & 1) != 0, value);
      break;
    case 4:
      parallel_pia_.write(reg, value, time);
      printer_strobe();
      break;
    default: break;
    }
  }

  // The SIO gives its own vector. For the PIAs, gates pull the lowest bit of an idle bus down.
  std::uint8_t acknowledge() {
    next_sync_ = now();
    return sio_.interrupt_request() ? sio_.acknowledge() : 0xFE;
  }

  void catch_up_disks() { floppy_.catch_up(now()); }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    while (time >= next_line_at_) {
      line_ = line_ + 1 == kLines ? 0 : line_ + 1;
      start_line();
      next_line_at_ += kLineCycles;
    }
    run_timer(time);
    floppy_.catch_up(time);
    parallel_pia_.set_cx1(parallel_pia_.b, floppy_.intrq(), time);
    system_pia_.run_events(time);
    parallel_pia_.run_events(time);
    cpu_.FlagI = system_pia_.irqa() || system_pia_.irqb() || parallel_pia_.irqa() || parallel_pia_.irqb() ||
                 sio_.interrupt_request();
    next_sync_ = std::max(time + 1, least(next_line_at_, system_pia_.next_event(), parallel_pia_.next_event()));
  }

private:
  // ---- the memory ----
  [[nodiscard]] bool is_character(std::uint16_t address) const {
    return (banks_ & kVideoIn) != 0 && address >= kVideoStart && address < kVideoStart + kAttributes;
  }
  // What an address reaches, leaving out the ROM. Machine is const or not.
  template <class Machine>
  [[nodiscard]] static std::conditional_t<std::is_const_v<Machine>, const std::uint8_t&, std::uint8_t&> place(Machine& m, std::uint16_t address) {
    if (address >= kCommonStart) {
      return m.ram_[address];
    }
    if ((m.banks_ & kRomIn) != 0 && address >= kRomRamStart && address < kRomRamEnd) {
      return m.rom_ram_[address - kRomRamStart];
    }
    if ((m.banks_ & kVideoIn) != 0 && address >= kVideoStart && address < kVideoEnd) {
      return m.video_[address - kVideoStart];
    }
    return m.ram_[address + ((m.banks_ & kSecondBank) != 0 ? kBankSize : 0)];
  }

  // ---- the devices ----
  void system_latches() {
    const auto time = now();
    banks_ = system_pia_.value_a();
    const auto port_b = system_pia_.value_b();
    const auto chosen = static_cast<std::uint8_t>(port_b & (kSelectA | kSelectB));
    const int drive = chosen == kSelectA ? 0 : chosen == kSelectB ? 1 : -1;
    const bool single = (port_b & kSingleDensity) != 0;
    if (drive != selected_drive_ || single != single_density_) {
      selected_drive_ = drive;
      single_density_ = single;
      floppy_.select(drive, 0, !single, time);
      // the ROM waits half a second after it selects a drive, and lets go of it after a while: the motor runs with it
      floppy_.set_motor(0, drive == 0, time);
      floppy_.set_motor(1, drive == 1, time);
    }
    beeper_.set_level(synth_, audio_time(), (port_b & kSpeakerOff) == 0);
  }

  // The second 6821 is the IEEE-488 or a Centronics port, as software sets it up. A printer that is always ready takes
  // the (inverted) data as the strobe rises.
  void printer_strobe() {
    const bool printer = (parallel_pia_.b.direction & kPrinterOutputs) == kPrinterOutputs;
    const bool strobe = printer && (parallel_pia_.value_b() & kPrinterStrobe) != 0;
    if (strobe && !strobe_) {
      print(static_cast<std::uint8_t>(~parallel_pia_.value_a()));
    }
    strobe_ = strobe;
  }

  // The 8253: counters 0 and 1 (a thirteenth of the crystal) clock the SIO's channels, counter 2 (a twelfth) the
  // drives' motors, whose speed is fixed here.
  void run_timer(std::int64_t time) {
    constexpr std::int64_t kSerialDivider = 13;
    constexpr std::int64_t kCrystalPerCycle = 6;
    const auto elapsed = time - timer_time_;
    timer_time_ = time;
    timer_phase_ += elapsed * kCrystalPerCycle;
    const auto serial_clocks = static_cast<int>(timer_phase_ / kSerialDivider);
    timer_phase_ %= kSerialDivider;
    for (int channel = 0; channel < 2; ++channel) {
      const int pulses = timer_.clock(channel, serial_clocks);
      for (int pulse = 0; pulse < pulses && sio_.tx_busy(channel); ++pulse) {
        sio_.clock(channel);
      }
    }
    spindle_phase_ += elapsed;
    timer_.clock(2, static_cast<int>(spindle_phase_ / 2));
    spindle_phase_ %= 2;
  }
  // Channel A is the modem's, with nothing on it; channel B the serial printer's.
  static void serial_sent(void* context, int channel, std::uint8_t character) {
    if (channel == 1) {
      static_cast<Executive*>(context)->print(character);
    }
  }

  // ---- the picture ----
  void start_line() {
    if (line_ == 0) {
      system_pia_.set_cx1(system_pia_.b, false, next_line_at_);
    }
    if (line_ < kPictureLines) {
      draw_line(line_);
    } else if (line_ == kPictureLines) {
      ++frame_counter_; // a 74LS393 counts the frames: the machine's only clock, and what makes characters blink
      system_pia_.set_cx1(system_pia_.b, true, next_line_at_);
      frame_done_ = true;
    }
  }
  void draw_line(int line) {
    const int row_line = line % kRowLines;
    const auto row = static_cast<std::size_t>(line / kRowLines) * kRowBytes;
    const bool blink = (frame_counter_ & 0x10) != 0;
    auto* out = pixels_.data() + static_cast<std::ptrdiff_t>(line + kBorderY) * kViewWidth + kBorderX;
    for (std::size_t column = 0; column < kColumns; ++column) {
      const auto character = video_[row + column];
      const auto attribute = video_[row + column + kAttributes];
      const auto ink = ink_[(attribute & kBright) != 0 ? 2 : 1];
      const bool other_font = (attribute & kOtherFont) != 0;
      const auto glyph = static_cast<std::size_t>(character & 0x7F) * 16 + (other_font ? kSecondFont : 0);
      std::uint8_t dots = font_[glyph + static_cast<std::size_t>(row_line)];
      if ((attribute & kUnderlined) != 0 && row_line == kRowLines - 1) {
        dots = 0xFF;
      }
      if ((attribute & kBlinking) != 0 && blink) {
        dots = 0;
      }
      if ((character & 0x80) != 0 && !other_font) {
        dots = static_cast<std::uint8_t>(~dots);
      }
      for (int mask = 0x80; mask != 0; mask >>= 1) {
        *out++ = (dots & mask) != 0 ? ink : ink_[0];
      }
    }
  }

  // ---- CpmMachine's ----
  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    rom_ram_.fill(0);
    video_.fill(0);
    font_.fill(0);
    attribute_latch_ = 0;
    frame_counter_ = 0;
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    const auto cycles = cpu_.TotalExecutedCycles;
    cpu_.Reset();
    cpu_.TotalExecutedCycles = cycles;
    system_pia_.reset();
    system_pia_.b.in_source = 0xFF; // the ports' lines are pulled up, and nothing is on them
    parallel_pia_.reset();
    parallel_pia_.b.in_source = 0xFF;
    timer_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timer_.gate(channel, true);
    }
    timer_time_ = now();
    timer_phase_ = 0;
    spindle_phase_ = 0;
    sio_.reset();
    sio_.set_cts(1, true); // the printer is ready
    sio_.set_dcd(1, true);
    floppy_.reset(now());
    last_fetch_ = 0;
    strobe_ = false;
    system_latches();
    next_sync_ = now();
  }
  void read_controls(const InputFrame& input) override { keyboard_.press(input); }

  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, "osborne", "osborne-dd");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "osborne", "img cpm");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }

  void more_registers(std::vector<RegisterValue>& out) const override { out.push_back({"Banks", banks_, 8}); }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    ram_domain_.rebind(ram_);
    rom_ram_domain_.rebind(rom_ram_);
    video_domain_.rebind(video_);
    font_domain_.rebind(font_);
    rom_domain_.rebind(rom_);
    out.insert(out.end(), {&ram_domain_, &rom_ram_domain_, &video_domain_, &font_domain_, &rom_domain_});
  }

  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_rows(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"osborne"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override { return keyboard_.lit(); }

  cpm::FloppyBoard floppy_;
  devices::Pia6821 system_pia_;   // the banks, the drives, the speaker
  devices::Pia6821 parallel_pia_; // the IEEE-488 or Centronics port
  devices::I8253 timer_;
  devices::Z80Dart sio_; // used asynchronously only
  devices::OneBitBeeper beeper_{"speaker"};
  Keyboard keyboard_;

  std::array<std::uint8_t, 2 * kBankSize> ram_{};
  std::array<std::uint8_t, kRomRamSize> rom_ram_{};
  std::array<std::uint8_t, kVideoSize> video_{};
  std::array<std::uint8_t, kFontSize> font_{};
  std::array<std::uint8_t, kRomSize> rom_{};

  std::uint8_t banks_ = 0xFF;
  std::uint8_t attribute_latch_ = 0;
  std::uint8_t frame_counter_ = 0;
  std::uint8_t last_fetch_ = 0;

  std::int64_t next_line_at_ = 0;
  int line_ = kPictureLines; // a frame ends as the picture does
  std::int64_t timer_time_ = 0;
  std::int64_t timer_phase_ = 0;
  std::int64_t spindle_phase_ = 0;
  int selected_drive_ = -1;
  bool single_density_ = false;
  bool strobe_ = false;

  std::vector<std::uint32_t> pixels_;
  std::array<std::uint32_t, 3> ink_{};

  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain rom_ram_domain_{"ROM's RAM", {}};
  ByteSpanDomain video_domain_{"Video", {}};
  ByteSpanDomain font_domain_{"Characters", {}};
  ByteSpanDomain rom_domain_{"ROM", {}, false};
};

} // namespace

std::unique_ptr<Core> make_executive(const CoreCreateParams& params) { return std::make_unique<Executive>(params); }

} // namespace vitrine::cores::osborne
