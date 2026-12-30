// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (c) R. Belmont, Olivier Galibert
// Derived from: MAME @ db241df3f0 src/devices/bus/adb/adbhle.cpp, adbhlekeyboard.cpp, adbhlemouse.cpp; adbhlepippin.cpp
// @ 0e74339f6b Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace vitrine::devices {

// A device on the Apple Desktop Bus, by its behaviour on the wire: one open-collector line on which the host sends
// attention, sync and a command byte, and the addressed device answers in 100 us cells (35 us low for a one, 65 for a
// zero). Any other device with something to say holds the command's stop bit low, the service request.
//
// Time is in microseconds. The bus calls line_changed() at each edge and run_to() when next_event() comes round.
class AdbGsDevice {
public:
  static constexpr std::uint64_t kNever = ~std::uint64_t{0};

  virtual ~AdbGsDevice() = default;

  void power_on(std::uint64_t time);
  // The line as every device sees it.
  void line_changed(bool high, std::uint64_t time);
  void run_to(std::uint64_t time);
  [[nodiscard]] std::uint64_t next_event() const;
  // True while this device holds the line low.
  [[nodiscard]] bool drives_low() const { return talking_low_ || request_ends_ != kNever; }
  [[nodiscard]] std::uint8_t address() const { return address_; }

  void sync_state(emu::StateArchive& archive);

protected:
  using Register = std::array<std::uint8_t, 2>;

  AdbGsDevice(std::uint8_t address, std::uint8_t handler)
      : default_address_(address), default_handler_(handler), address_(address), handler_(handler) {}

  // Talk: true with the register's two bytes, in the order they are sent; false if there is nothing to send.
  virtual bool talk(int reg, Register& data) = 0;
  // The same for a register that may be longer: how many bytes it put there, or 0 to leave it to talk().
  virtual std::size_t talk_long(int /*reg*/, std::span<std::uint8_t> /*data*/) { return 0; }
  virtual void talk_done(int reg, bool success) = 0;
  virtual void listen(int /*reg*/, const Register& /*data*/) {}
  virtual void flush() = 0;
  virtual void bus_reset() = 0;
  // Register 3's number for what a device does, which a program may change to one that the device has.
  [[nodiscard]] std::uint8_t handler() const { return handler_; }
  [[nodiscard]] virtual bool accepts_handler(std::uint8_t /*handler*/) const { return false; }
  virtual void handler_changed() {}
  // True if it has something to report.
  [[nodiscard]] virtual bool wants_service() const = 0;
  virtual void sync_device(emu::StateArchive& archive) = 0;

private:
  enum class Phase : std::uint8_t {
    Idle,
    Sync,
    Command,
    CommandStop,
    ListenWait,
    ListenStart,
    ListenData,
    ListenStop,
    TalkWait,
    Transmit,
    ResetHold
  };
  enum class Action : std::uint8_t { None, Reset, Flush, Listen, Talk };

  void fell(std::uint64_t time);
  void rose(std::uint64_t low, std::uint64_t time);
  void command_received(std::uint64_t time);
  void command_finished(std::uint64_t time);
  void begin_cell(std::uint64_t time);
  void end_talk(bool success);
  void go_idle();
  void reset_protocol();
  void listen_address();
  [[nodiscard]] bool cell_is_one() const;
  [[nodiscard]] unsigned stop_cell() const { return 1 + 8 * sending_bytes_; } // after the start bit and the bytes

  std::uint8_t default_address_, default_handler_;
  std::uint8_t address_, handler_;
  Phase phase_ = Phase::Idle;
  Action action_ = Action::None;
  bool line_high_ = true;
  bool requests_enabled_ = true;
  bool collision_ = false;
  bool talking_low_ = false; // this device's own low part of a cell
  std::uint8_t command_ = 0;
  std::uint8_t bits_ = 0; // of the command or the data received so far
  std::uint8_t cell_ = 0; // of a transmission
  std::uint8_t random_ = 1;
  static constexpr std::size_t kLongest = 8;
  Register received_{};
  std::array<std::uint8_t, kLongest> sending_{};
  std::uint8_t sending_bytes_ = 2;
  std::uint64_t edge_ = 0;       // the last edge
  std::uint64_t last_low_ = 0;   // the length of the last bit's low part
  std::uint64_t last_bit_ = 0;   // when the command's last bit began
  std::uint64_t timer_ = kNever; // the phase's timeout, or its next step
  std::uint64_t reset_at_ = kNever;
  std::uint64_t request_ends_ = kNever;
};

// The keyboard: address 2. Keys are named by their transition codes (row * 16 + column); the Reset key sends 7F 7F as
// it goes down and FF FF as it comes up.
class AdbGsKeyboard final : public AdbGsDevice {
public:
  static constexpr int kKeys = 128;
  static constexpr std::uint8_t kResetKey = 0x5D; // here only: it has no code of its own on the bus

  AdbGsKeyboard() : AdbGsDevice(2, 1) {}

  void set_key(std::uint8_t code, bool down);

protected:
  bool talk(int reg, Register& data) override;
  void talk_done(int reg, bool success) override;
  void flush() override { count_ = 0; }
  void bus_reset() override;
  [[nodiscard]] bool wants_service() const override { return count_ != 0; }
  void sync_device(emu::StateArchive& archive) override;

private:
  static constexpr std::size_t kQueue = 16;

  void push(std::uint8_t code);

  std::array<bool, kKeys> down_{};
  std::array<std::uint8_t, kQueue> queue_{};
  std::uint8_t start_ = 0, count_ = 0, sending_count_ = 0;
  std::uint8_t modifiers_ = 0xFF; // as register 2 shows them: low while down
};

// The one-button mouse: address 3.
class AdbGsMouse final : public AdbGsDevice {
public:
  AdbGsMouse() : AdbGsDevice(3, 1) {}

  void move(int dx, int dy) {
    dx_ += dx;
    dy_ += dy;
  }
  void set_button(bool down) { button_ = down; }

protected:
  bool talk(int reg, Register& data) override;
  void talk_done(int reg, bool success) override;
  void flush() override;
  void bus_reset() override { flush(); }
  [[nodiscard]] bool wants_service() const override { return dx_ != 0 || dy_ != 0 || button_ != sent_button_; }
  void sync_device(emu::StateArchive& archive) override;

private:
  std::int32_t dx_ = 0, dy_ = 0; // moved and not yet reported
  std::int32_t sending_dx_ = 0, sending_dy_ = 0;
  bool button_ = false, sent_button_ = false, sending_button_ = false;
};

// The Pippin's pad (Apple's "AppleJack"), which is a mouse to a program that doesn't know it: a trackball, two buttons
// on its shoulders, and as handler 46h all the others with them.
class AdbPippinPad final : public AdbGsDevice {
public:
  enum Button : std::uint16_t {
    kLeftShoulder = 0x0001,
    kRightShoulder = 0x0002,
    // register 0's third byte
    kBlue = 0x0100,
    kYellow = 0x0200,
    kUp = 0x0400,
    kLeft = 0x0800,
    kRight = 0x1000,
    kDown = 0x2000,
    kRed = 0x4000,
    kGreen = 0x8000,
    // and its fourth
    kSquare = 0x0010,
    kCircle = 0x0020,
    kDiamond = 0x0040
  };

  AdbPippinPad() : AdbGsDevice(3, 1) {}

  void move(int dx, int dy) {
    dx_ += dx;
    dy_ += dy;
  }
  // Those that are down.
  void set_buttons(std::uint16_t buttons) { buttons_ = buttons; }

protected:
  bool talk(int reg, Register& data) override;
  std::size_t talk_long(int reg, std::span<std::uint8_t> data) override;
  void talk_done(int reg, bool success) override;
  void flush() override;
  void bus_reset() override { flush(); }
  [[nodiscard]] bool accepts_handler(std::uint8_t handler) const override;
  void handler_changed() override { report_ = true; }
  [[nodiscard]] bool wants_service() const override {
    return report_ || dx_ != 0 || dy_ != 0 || buttons_ != sent_buttons_;
  }
  void sync_device(emu::StateArchive& archive) override;

private:
  static constexpr std::uint8_t kAllButtons = 0x46; // the handler that sends them

  std::int32_t dx_ = 0, dy_ = 0; // moved and not yet reported
  std::int32_t sending_dx_ = 0, sending_dy_ = 0;
  std::uint16_t buttons_ = 0, sent_buttons_ = 0, sending_buttons_ = 0;
  bool report_ = false; // whether or not anything has moved
};

} // namespace vitrine::devices
