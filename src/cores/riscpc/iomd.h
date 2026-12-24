// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/riscpc/time.h"
#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>

namespace vitrine::cores::riscpc {

// A serial keyboard or mouse port: bytes to and from a PS/2 device, with the time that their bits take.
class SerialPort {
public:
  std::uint8_t read_data();
  void write_data(std::uint8_t value, std::int64_t time);
  [[nodiscard]] std::uint8_t status() const;
  void write_control(std::uint8_t value);
  void reset() { *this = {}; }

  // The device's side: a byte for the computer, which it takes when it has room, and the computer's for it.
  [[nodiscard]] bool can_receive() const { return !receiving_ && !full_ && enabled(); }
  void receive(std::uint8_t value, std::int64_t time);
  std::optional<std::uint8_t> take_sent();

  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const { return arrival_ < departure_ ? arrival_ : departure_; }
  [[nodiscard]] bool receive_interrupt() const { return full_; }
  [[nodiscard]] bool transmit_interrupt() const { return departure_ == kNever && enabled(); }
  void sync_state(emu::StateArchive& archive);

private:
  static constexpr std::int64_t kByteTime = 900 * kTicksPerMicrosecond; // eleven bits at about 12 kHz

  [[nodiscard]] bool enabled() const { return (control_ & 0x08) != 0; }

  std::uint8_t control_ = 0;
  std::uint8_t received_ = 0;
  std::uint8_t arriving_ = 0;
  std::uint8_t sending_ = 0;
  bool receiving_ = false;
  bool full_ = false;
  bool sent_ = false;
  std::int64_t arrival_ = kNever;
  std::int64_t departure_ = kNever;
};

// The Risc PC's memory and I/O controller, and the same part of the ARM7500 and ARM7500FE: interrupts, timers, the
// keyboard port and the DMA addresses of the video, the cursor and the sound. Written from Acorn's IOMD Functional
// Specification (0297,030) and the ARM7500FE data sheet, chapter 16. The board maps memory with what it says here.
class Iomd {
public:
  enum class Kind : std::uint8_t { kIomd, kArm7500, kArm7500fe };

  // Interrupt sources, by register and bit.
  static constexpr std::uint8_t kPrinter = 0x01; // request A
  static constexpr std::uint8_t kFloppyIndex = 0x04;
  static constexpr std::uint8_t kFlyback = 0x08;
  static constexpr std::uint8_t kPowerOn = 0x10;
  static constexpr std::uint8_t kTimer0 = 0x20;
  static constexpr std::uint8_t kTimer1 = 0x40;
  static constexpr std::uint8_t kAlways = 0x80;
  static constexpr std::uint8_t kHardDisk = 0x02; // request B
  static constexpr std::uint8_t kSerial = 0x04;
  static constexpr std::uint8_t kFloppy = 0x10;
  static constexpr std::uint8_t kPodule = 0x20;
  static constexpr std::uint8_t kKeyboardSent = 0x40;
  static constexpr std::uint8_t kKeyboardReceived = 0x80;
  static constexpr std::uint8_t kFloppyData = 0x01; // the fast interrupt

  explicit Iomd(Kind kind) : kind_(kind) { reset(0); }

  void reset(std::int64_t time);
  std::uint32_t read(std::uint32_t offset, std::int64_t time);
  void write(std::uint32_t offset, std::uint32_t value, std::int64_t time);
  void run_to(std::int64_t time);
  [[nodiscard]] std::int64_t next_event() const;

  // The lines into it. Those of request A are remembered from their edges, and the others are followed.
  void trigger_a(std::uint8_t bits) { status_a_ |= bits; }
  void set_level_b(std::uint8_t bit, bool on) { status_b_ = static_cast<std::uint8_t>(on ? status_b_ | bit : status_b_ & ~bit); }
  void set_level_fiq(std::uint8_t bit, bool on) {
    status_fiq_ = static_cast<std::uint8_t>(on ? status_fiq_ | bit : status_fiq_ & ~bit);
  }
  void set_flyback(bool on);
  void set_index(bool on) { index_ = on; } // the floppy drive's hole is passing
  void set_i2c_data(bool high) { i2c_data_ = high; }
  void move_mouse(int x, int y) {
    mouse_x_ = static_cast<std::uint16_t>(mouse_x_ + x);
    mouse_y_ = static_cast<std::uint16_t>(mouse_y_ + y);
  }

  [[nodiscard]] bool irq() const;
  [[nodiscard]] bool fiq() const { return (status_fiq_ & mask_fiq_) != 0; }
  // The I2C bus as the computer drives it: data in bit 0 and the clock in bit 1.
  [[nodiscard]] unsigned i2c_pins() const { return port_ & 3; }
  [[nodiscard]] bool polled() const { return polled_; }
  void clear_polled() { polled_ = false; }

  [[nodiscard]] SerialPort& keyboard() { return keyboard_; }
  [[nodiscard]] SerialPort& mouse() { return mouse_; }

  // The speeds that the program has set.
  // The video memory is taken for 64 bits wide, which it is when both its banks are fitted.
  [[nodiscard]] bool wide_video_ram() const { return (refresh_ & 0x40) != 0; }
  [[nodiscard]] std::uint8_t rom_control(int bank) const { return rom_control_[static_cast<std::size_t>(bank)]; }
  [[nodiscard]] std::uint8_t clock_control() const { return clock_control_; }

  // Video DMA.
  [[nodiscard]] bool video_on() const { return (video_control_ & 0x20) != 0; }
  [[nodiscard]] bool video_from_dram() const { return kind_ != Kind::kIomd || (video_control_ & 0x40) != 0; }
  [[nodiscard]] std::uint32_t video_address() const { return video_current_; }
  void video_advance(std::uint32_t bytes);
  // How many bytes are left before the buffer's end.
  [[nodiscard]] std::uint32_t video_run() const;
  [[nodiscard]] std::uint32_t cursor_address() const { return cursor_current_; }
  void cursor_advance() { cursor_current_ += 16; }

  // Sound DMA: where the next 16 bytes are, or nothing if there are none.
  std::optional<std::uint32_t> sound_fetch();

  void sync_state(emu::StateArchive& archive);

private:
  Iomd() = default;

  static constexpr std::uint32_t kPhysical = 0x1FFFFFF0;
  static constexpr std::int64_t kTimerTick = kTicksPerSecond / 2'000'000;

  struct Timer {
    std::uint16_t reload = 0xFFFF; // as written to the two input latches
    std::uint16_t period = 0xFFFF; // as loaded into the counter
    std::uint16_t latched = 0;
    std::int64_t zero = kNever; // when it next runs out
  };
  struct Buffer {
    std::uint32_t current = 0;
    std::uint32_t end = 0; // the last transfer's offset in the page
    bool stop = false;
  };

  std::uint32_t read_timer(const Timer& timer, std::uint32_t reg) const;
  void write_timer(Timer& timer, std::uint32_t reg, std::uint8_t value, std::int64_t time);
  void write_sound(std::uint32_t offset, std::uint32_t value);
  void update_serial();

  Kind kind_ = Kind::kIomd;
  std::uint8_t port_ = 0xFF;
  std::uint8_t lines_ = 0xFF; // the ARM7500's other port
  std::uint8_t status_a_ = 0;
  std::uint8_t mask_a_ = 0;
  std::uint8_t status_b_ = 0;
  std::uint8_t mask_b_ = 0;
  std::uint8_t status_fiq_ = 0;
  std::uint8_t mask_fiq_ = 0;
  std::uint8_t mask_c_ = 0;
  std::uint8_t status_d_ = 0;
  std::uint8_t mask_d_ = 0;
  std::uint8_t dma_mask_ = 0;
  std::array<Timer, 2> timers_{};
  SerialPort keyboard_;
  SerialPort mouse_;
  bool flyback_ = false;
  bool index_ = false;
  bool i2c_data_ = true;
  bool polled_ = false; // the program has looked at the keyboard or the mouse
  std::uint16_t mouse_x_ = 0;
  std::uint16_t mouse_y_ = 0;

  std::array<std::uint8_t, 2> rom_control_{};
  std::uint8_t dram_control_ = 0;
  std::uint8_t refresh_ = 0;
  std::uint8_t clock_control_ = 0;
  std::array<std::uint8_t, 128> others_{}; // registers that only keep what is written

  std::uint32_t cursor_init_ = 0;
  std::uint32_t cursor_current_ = 0;
  std::uint32_t video_current_ = 0;
  std::uint32_t video_end_ = 0;
  std::uint32_t video_start_ = 0;
  std::uint32_t video_current_low_ = 0; // the low four bits, which only the ROM's self-test looks at
  std::uint32_t video_start_low_ = 0;
  std::uint32_t video_init_ = 0;
  std::uint8_t video_control_ = 0;

  std::array<Buffer, 2> sound_{};
  std::uint8_t sound_control_ = 0;
  std::uint8_t sound_status_ = 6; // overrun, interrupt, and which buffer
};

} // namespace vitrine::cores::riscpc
