// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Derived from: MAME @ db241df3f0 src/mame/bondwell/bw12.cpp (BSD-3-Clause, copyright-holders Curt Coder)

// The Bondwell 12 and 14, portable computers for CP/M with an amber screen and two disk drives. docs/bondwell.md has
// the details.
//
// One board: the Z80, a 6845 that shows characters from 2K of its own at the top of the address space, a uPD765 whose
// bytes the program fetches itself, a Z80 SIO for two serial ports, a 6821 for the printer and the keyboard, a timer
// and a converter for sound. Eight latches choose what lies in the lower half of the memory, turn the motors and end a
// disk's transfer.

#include "cores/bondwell/bondwell14.h"

#include "cores/bondwell/keyboard14.h"
#include "cores/bondwell/roms.h"
#include "cores/cpm/cpm_machine.h"
#include "cores/cpm/daisy_chain.h"
#include "cores/cpm/mono_screen.h"
#include "devices/io/i8253/i8253.h"
#include "devices/io/mc6821/pia6821.h"
#include "devices/io/z80dart/z80dart.h"
#include "devices/sound/dac/dac8.h"
#include "devices/storage/floppy/controllers/upd765/upd765.h"
#include "devices/storage/floppy/formats/cpm/cpm_disks.h"
#include "devices/video/crtc6845/crtc6845.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::bondwell {

namespace {

using namespace vitrine::emu;

constexpr std::int64_t kCpuHz = 4'000'000;
constexpr std::int64_t kTimerHz = 1'843'200;
constexpr std::size_t kBank = 0x8000;
constexpr std::size_t kRomSize = 0x1000;
constexpr std::uint16_t kScreen = 0xF800;
constexpr std::size_t kScreenSize = 0x800;

// The picture as the BIOS sets it: 80 characters by 25 of nine lines, in 113 by 271 lines. A character lasts two of the
// CPU's cycles.
constexpr int kCellWidth = 8;
constexpr int kWidth = 80 * kCellWidth;
constexpr int kHeight = 25 * 9;
constexpr std::int64_t kCharacterCycles = 2;
constexpr std::int64_t kFrameCycles = std::int64_t{113} * 271 * kCharacterCycles;

class Bondwell14 final : public cpm::CpmMachine<Bondwell14> {
  using Base = cpm::CpmMachine<Bondwell14>;
  using Crtc = devices::Crtc6845<Bondwell14>;
  friend Crtc;

public:
  explicit Bondwell14(const CoreCreateParams& params)
      : Bondwell14(params, params.sync_settings.get_string("model") == "bw14") {}

private:
  Bondwell14(const CoreCreateParams& params, bool larger)
      : Base(larger ? "Bondwell 14 Controller" : "Bondwell 12 Controller", static_cast<double>(kCpuHz),
             {40, larger ? 2 : 1, 300, 400, 6, 15}),
        larger_(larger), rom_(required_rom(params, "bondwell.14.rom")),
        font_(required_rom(params, params.sync_settings.get_string("characters") == "german" ? "bondwell.14.font.german"
                                                                                             : "bondwell.14.font")),
        ram_(larger ? 4 * kBank : 2 * kBank), keyboard_(controller_def_), crtc_(Crtc::Type::Type2, *this) {
    add_power_buttons();
    add_floppy_slots(2, {"imd", "cqm", "td0", "dsk", "img", "hfe", "scp", "mfi", "com"});
    has_printer_ = params.sync_settings.get_string("printer") == "parallel";
    // Drive A is the controller's second unit, and its READY is wired so that every drive always is.
    fdc_.drives = {nullptr, &drives_[0], &drives_[1], nullptr};
    fdc_.ready_tied = true;
    fdc_.configure_timing(kCpuHz);
    put_settings(params.settings);
    power_on();
  }

public:
  // ---- Core ----
  [[nodiscard]] VideoView video() const override { return screen_.view(); }
  [[nodiscard]] Rational refresh_rate() const override {
    return Rational{static_cast<std::uint64_t>(kCpuHz), static_cast<std::uint64_t>(kFrameCycles)};
  }
  void put_settings(const SettingsValues& settings) override {
    screen_.set_phosphor(settings.get_string("phosphor"));
    dac_.set_volume(static_cast<int>(settings.get_int("sound_volume")));
  }
  void sync_state(StateArchive& ar) override {
    ar.section("bondwell14", 1, [&] {
      sync_common(ar);
      ar.section("machine", 1, [&] {
        ar.sync_array("latches", std::span(latches_));
        ar.sync("motors_until", motors_until_);
        ar.sync("strobe", strobe_);
        ar.sync("shift_clock", shift_clock_);
        ar.sync("acknowledge_until", acknowledge_until_);
        ar.sync("fdc_at", fdc_at_);
        ar.sync("timer_at", timer_at_);
        ar.sync("timer_phase", timer_phase_);
        ar.sync("character_at", character_at_);
        ar.sync("frame_at", frame_at_);
        ar.sync("x", x_);
        ar.sync("y", y_);
        ar.sync("vsync", vsync_);
        ar.sync("last_opcode", reti_.last());
        ar.sync_array("ram", std::span(ram_));
        ar.sync_array("screen", std::span(characters_));
      });
      keyboard_.sync_state(ar);
      crtc_.sync_state(ar);
      timer_.sync_state(ar);
      serial_.sync_state(ar);
      pia_.sync_state(ar);
      dac_.sync_state(ar);
      fdc_.sync_state(ar);
      sync_disks(ar);
    });
  }

  // ---- the bus ----
  std::uint8_t fetch(std::uint16_t address) {
    const auto opcode = peek_bus(address);
    if (reti_.fetched(opcode)) {
      serial_.reti();
      next_sync_ = now();
    }
    return opcode;
  }
  std::uint8_t read(std::uint16_t address) { return peek_bus(address); }
  void write(std::uint16_t address, std::uint8_t value) {
    if (address >= kScreen) {
      characters_[address - kScreen] = value;
    } else if (address >= kBank) {
      ram_[address] = value;
    } else if (const auto offset = bank_offset()) {
      ram_[*offset + address] = value;
    }
  }
  [[nodiscard]] std::uint8_t peek_bus(std::uint16_t address) const {
    if (address >= kScreen) {
      return characters_[address - kScreen];
    }
    if (address >= kBank) {
      return ram_[address];
    }
    if (bank() == 0) {
      return rom_[address % kRomSize];
    }
    const auto offset = bank_offset();
    return offset ? ram_[*offset + address] : 0xFF;
  }
  void poke_bus(std::uint16_t address, std::uint8_t value) { write(address, value); }

  std::uint8_t in(std::uint16_t port) {
    next_sync_ = now();
    switch ((port & 0xFF) >> 4) {
    case 0x0:
      set_latch(port >> 1 & 7, (port & 1) != 0); // reading sets a latch too
      return 0;
    case 0x1:
      return (port & 1) != 0 ? static_cast<std::uint8_t>(crtc_.read_data()) : 0xFF;
    case 0x2:
      catch_up_disks();
      return (port & 1) != 0 ? fdc_.read_data() : fdc_.read_status();
    case 0x3:
      run_pia_inputs();
      return pia_.read(port & 3, now());
    case 0x4:
      return serial_.read(port >> 1 & 1, (port & 1) != 0);
    case 0x6:
      catch_up_timer();
      return timer_.read(port & 3);
    default:
      return 0xFF;
    }
  }
  void out(std::uint16_t port, std::uint8_t value) {
    next_sync_ = now();
    switch ((port & 0xFF) >> 4) {
    case 0x0:
      set_latch(port >> 1 & 7, (port & 1) != 0);
      break;
    case 0x1:
      catch_up_picture();
      if ((port & 1) != 0) {
        crtc_.write_data(value);
      } else {
        crtc_.write_index(value);
      }
      break;
    case 0x2:
      catch_up_disks();
      if ((port & 1) != 0) {
        fdc_.write_data(value);
      }
      break;
    case 0x3:
      pia_.write(port & 3, value, now());
      pia_written();
      break;
    case 0x4:
      serial_.write(port >> 1 & 1, (port & 1) != 0, value);
      break;
    case 0x5:
      dac_.set_both(synth_, audio_time(), value);
      break;
    case 0x6:
      catch_up_timer();
      timer_.write(port & 3, value);
      break;
    default:
      break;
    }
  }
  std::uint8_t acknowledge() {
    next_sync_ = now();
    return cpm::daisy_acknowledge(serial_).value_or(0xFF);
  }

  void catch_up_disks() {
    if (now() > fdc_at_) {
      fdc_.clock(static_cast<int>(now() - fdc_at_));
      fdc_at_ = now();
    }
  }

  // Everything beside the CPU up to now.
  void sync() {
    const auto time = now();
    catch_up_picture();
    catch_up_disks();
    if (time >= motors_until_) {
      motors_until_ = cpm::kNever;
      set_motors(false);
    }
    if (time >= acknowledge_until_) {
      acknowledge_until_ = cpm::kNever;
      pia_.set_cx1(pia_.a, true, time);
    }
    if (time >= timer_at_ + kTimerCycles) {
      catch_up_timer();
    }
    if (time >= pia_.next_event()) {
      pia_.run_events(time);
      pia_written();
    }
    cpu_.FlagI = pia_.irqa() || pia_.irqb() || cpm::daisy_request(serial_);
    next_sync_ = time + kSliceCycles;
  }

private:
  enum Latch : std::size_t { kBank0, kBank1, kUnused, kPrinterReset, kCapsLamp, kMotor0, kMotor1, kTerminalCount };

  // The PIA's port A.
  static constexpr std::uint8_t kPrinterReady = 0x01; // the BIOS waits until this is high
  static constexpr std::uint8_t kPrinterGood = 0x02;  // no fault
  static constexpr std::uint8_t kNoPaper = 0x04;
  static constexpr std::uint8_t kMotorsOn = 0x08;
  static constexpr std::uint8_t kTimerOut = 0x10;
  static constexpr std::uint8_t kKeyFound = 0x20;
  static constexpr std::uint8_t kKeyData = 0x40;
  static constexpr std::uint8_t kDiskInterrupt = 0x80;

  static constexpr std::int64_t kSliceCycles = 16;
  static constexpr std::int64_t kTimerCycles = 64;
  static constexpr std::int64_t kMotorOffCycles = kCpuHz * 170 / 1000;
  static constexpr std::int64_t kAcknowledgeCycles = 20;

  void power_on() override {
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = (i & 0x80) == 0 ? 0x00 : 0xFF;
    }
    characters_.fill(0);
    timer_.reset();
    for (int channel = 0; channel < 3; ++channel) {
      timer_.gate(channel, true);
    }
    crtc_.hard_reset();
    keyboard_.reset();
    reset_machine();
  }
  void reset_button(bool down) override {
    if (down) {
      reset_machine();
    }
  }
  void reset_machine() {
    latches_.fill(0);
    motors_until_ = acknowledge_until_ = cpm::kNever;
    set_motors(false);
    crtc_.reset();
    serial_.reset();
    pia_.reset();
    pia_.set_cx1(pia_.a, true, now());
    pia_.set_cx1(pia_.b, false, now());
    strobe_ = pia_.ca2();
    shift_clock_ = pia_.cb2();
    fdc_.reset();
    cpu_.Reset();
    next_sync_ = now();
  }

  // ---- the latches ----
  [[nodiscard]] int bank() const { return latches_[kBank0] | latches_[kBank1] << 1; }
  // Where the lower half's RAM is. The first 32K are its bank 1, the upper half follows, and then banks 2 and 3.
  [[nodiscard]] std::optional<std::size_t> bank_offset() const {
    switch (bank()) {
    case 1:
      return 0;
    case 2:
      return larger_ ? std::optional(2 * kBank) : std::nullopt;
    case 3:
      return larger_ ? std::optional(3 * kBank) : std::nullopt;
    default:
      return std::nullopt;
    }
  }
  void set_latch(int number, bool on) {
    auto& latch = latches_[static_cast<std::size_t>(number)];
    const bool was = latch != 0;
    latch = on ? 1 : 0;
    if (number == kMotor0 || number == kMotor1) {
      if (latches_[kMotor0] != 0 || latches_[kMotor1] != 0) {
        motors_until_ = cpm::kNever;
        set_motors(true);
      } else if (was) {
        motors_until_ = now() + kMotorOffCycles;
      }
    } else if (number == kTerminalCount && on && !was) {
      catch_up_disks();
      fdc_.terminal_count();
    }
  }
  void set_motors(bool on) {
    catch_up_disks();
    for (auto& drive : drives_) {
      drive.motor_on = on;
    }
  }

  // ---- the timer, whose first two channels clock the serial ports ----
  void catch_up_timer() {
    timer_phase_ += (now() - timer_at_) * kTimerHz;
    timer_at_ = now();
    const auto clocks = static_cast<int>(timer_phase_ / kCpuHz);
    timer_phase_ %= kCpuHz;
    for (int channel = 0; channel < 3; ++channel) {
      const int pulses = timer_.clock(channel, clocks);
      for (int pulse = 0; channel < 2 && pulse < pulses && serial_.tx_busy(channel); ++pulse) {
        serial_.clock(channel);
      }
    }
  }

  // ---- the PIA: the printer and the keyboard ----
  void run_pia_inputs() {
    catch_up_timer();
    int lines = kPrinterGood | (has_printer_ ? kPrinterReady : kNoPaper);
    lines |= drives_[0].motor_on ? kMotorsOn : 0;
    lines |= timer_.output(2) ? kTimerOut : 0;
    lines |= pia_.b.cx1 ? kKeyFound : 0;
    lines |= keyboard_.line() ? kKeyData : 0;
    catch_up_disks();
    lines |= fdc_.int_line() ? kDiskInterrupt : 0;
    pia_.a.in_sink = static_cast<std::uint8_t>(lines);
  }
  void pia_written() {
    const bool strobe = pia_.ca2();
    if (strobe_ && !strobe && has_printer_) {
      print(pia_.value_b());
      pia_.set_cx1(pia_.a, false, now());
      acknowledge_until_ = now() + kAcknowledgeCycles;
    }
    strobe_ = strobe;
    const bool shift = pia_.cb2();
    if (shift && !shift_clock_) {
      keyboard_.next_bit();
    }
    shift_clock_ = shift;
  }
  void read_controls(const InputFrame& input) override {
    // what the program does then isn't seen: the encoder tells the PIA of a key by itself
    polled_ = true;
    pia_.set_cx1(pia_.b, false, now());
    if (keyboard_.sample(input)) {
      pia_.set_cx1(pia_.b, true, now());
    }
  }

  // ---- the picture ----
  void crtc_hsync_on() {}
  void crtc_hsync_off() {}
  void crtc_vsync_on() {}
  void crtc_vsync_off() {}
  void crtc_hsync_final_character() {}
  [[nodiscard]] int crtc_split_address(int /*row*/, int /*raster*/) const { return -1; }
  [[nodiscard]] bool crtc_has_split() const { return false; }

  void catch_up_picture() {
    while (character_at_ + kCharacterCycles <= now()) {
      character_at_ += kCharacterCycles;
      next_character();
    }
  }
  void next_character() {
    crtc_.clock();
    if (crtc_.disptmg()) {
      draw_character();
      ++x_;
    } else if (x_ != 0) {
      x_ = 0;
      ++y_;
    }
    const bool vsync = crtc_.vsync();
    const bool ends = vsync && !vsync_ && character_at_ >= frame_at_ + kFrameCycles / 2;
    // a frame ends as the picture does, except while the 6845 isn't set up
    if (ends || character_at_ >= frame_at_ + kFrameCycles * 5 / 4) {
      for (; y_ < kHeight; ++y_) {
        screen_.clear_line(y_);
      }
      frame_at_ = character_at_;
      frame_done_ = true;
      x_ = y_ = 0;
    }
    vsync_ = vsync;
  }
  void draw_character() {
    if (x_ >= kWidth / kCellWidth || y_ >= kHeight) {
      return;
    }
    const std::size_t character = characters_[static_cast<std::size_t>(crtc_.vma()) % kScreenSize];
    const int dots = crtc_.cudisp() ? 0xFF : font_[character << 4 | static_cast<std::size_t>(crtc_.ra() & 15)];
    const auto lit = screen_.ink(cpm::MonoScreen::kBright);
    const auto dark = screen_.ink(cpm::MonoScreen::kDark);
    std::uint32_t* const out = screen_.line(y_) + x_ * kCellWidth;
    for (int dot = 0; dot < kCellWidth; ++dot) {
      out[dot] = (dots << dot & 0x80) != 0 ? lit : dark;
    }
  }

  // ---- what the host sees ----
  [[nodiscard]] devices::FluxDisk load_floppy(std::span<const std::uint8_t> image,
                                              const std::string& name) const override {
    return devices::load_cpm_disk(image, name, "bondwell", larger_ ? "bondwell-14" : "bondwell-12");
  }
  [[nodiscard]] std::optional<Written> write_floppy(const devices::FluxDisk& disk,
                                                    const std::string& name) const override {
    auto file = devices::write_cpm_disk(disk, name, "bondwell", "img");
    if (!file) {
      return std::nullopt;
    }
    return Written{std::move(file->image), std::move(file->extension), file->converted, std::move(file->note)};
  }
  void more_registers(std::vector<RegisterValue>& out) const override {
    out.push_back({"Bank", static_cast<std::uint64_t>(bank()), 2});
  }
  void list_domains(std::vector<MemoryDomain*>& out) override {
    out.insert(out.end(), {&ram_domain_, &screen_domain_, &rom_domain_, &font_domain_});
  }
  [[nodiscard]] std::vector<KeyboardRow> keyboard_layout() const override { return keyboard_.layout(); }
  [[nodiscard]] KeyboardStyle keyboard_style() const override { return {"bondwell"}; }
  [[nodiscard]] std::vector<std::string> lit_keys() const override {
    return latches_[kCapsLamp] != 0 ? std::vector<std::string>{"Key Caps Lock"} : std::vector<std::string>{};
  }

  bool larger_; // the 14: another 64K, and drives with two sides
  std::vector<std::uint8_t> rom_;
  std::vector<std::uint8_t> font_;
  std::vector<std::uint8_t> ram_;
  std::array<std::uint8_t, kScreenSize> characters_{};
  Keyboard14 keyboard_;
  Crtc crtc_;
  devices::I8253 timer_;
  devices::Z80Dart serial_;
  devices::Pia6821 pia_;
  devices::Dac8 dac_{"dac"};
  devices::Upd765 fdc_;
  cpm::MonoScreen screen_{kWidth, kHeight, 16, 8};
  cpm::RetiWatch reti_;

  std::array<std::uint8_t, 8> latches_{};
  std::int64_t motors_until_ = cpm::kNever;
  std::int64_t acknowledge_until_ = cpm::kNever; // the printer's answer to a character
  std::int64_t fdc_at_ = 0;
  std::int64_t timer_at_ = 0;
  std::int64_t timer_phase_ = 0;
  std::int64_t character_at_ = 0;
  std::int64_t frame_at_ = 0;
  std::int32_t x_ = 0; // of the next character, and its line of dots
  std::int32_t y_ = 0;
  bool vsync_ = false;
  bool strobe_ = true;
  bool shift_clock_ = true;

  ByteSpanDomain ram_domain_{"RAM", ram_};
  ByteSpanDomain screen_domain_{"Screen", characters_};
  ByteSpanDomain rom_domain_{"ROM", rom_, false};
  ByteSpanDomain font_domain_{"Character ROM", font_, false};
};

} // namespace

std::unique_ptr<Core> make_bondwell_14(const CoreCreateParams& params) { return std::make_unique<Bondwell14>(params); }

} // namespace vitrine::cores::bondwell
