// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright (C) R. Belmont, Olivier Galibert
// Derived from: MAME @ db241df3f0
//               src/devices/bus/adb/adbhle.cpp and adbhlemouse.cpp (register 3 and the reports), BSD-3-Clause
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>

namespace vitrine::devices {

// A device on the Apple Desktop Bus, a transaction at a time: what it answers to Talk and takes from Listen, and
// whether it asks for service. The bus's own signals are not here. See README.md.
class AdbDevice {
public:
  using Reply = std::array<std::uint8_t, 2>;

  AdbDevice(std::uint8_t address, std::uint8_t handler)
      : first_address_(address), first_handler_(handler), address_(address), handler_(handler) {}
  virtual ~AdbDevice() = default;

  // The bus's reset pulse, and the SendReset command.
  void reset();
  [[nodiscard]] std::uint8_t address() const { return address_; }
  [[nodiscard]] std::uint8_t handler() const { return handler_; }

  // Talk: nothing if the device has nothing to say (it then leaves the bus alone).
  [[nodiscard]] std::optional<Reply> talk(int reg);
  void listen(int reg, Reply data);
  void flush() { clear(); }
  // Whether it pulls the stop bit of a command to another device long, to be asked next.
  [[nodiscard]] bool service_request() const { return requests_ && has_report(); }

  void sync_state(emu::StateArchive& archive);

protected:
  [[nodiscard]] virtual bool has_report() const = 0;
  virtual std::optional<Reply> talk_register(int reg) = 0;
  virtual void listen_register(int /*reg*/, Reply /*data*/) {}
  virtual bool accepts_handler(std::uint8_t handler) const { return handler == first_handler_; }
  virtual void clear() = 0;
  virtual void restart() {} // what a reset does besides
  virtual void sync_report(emu::StateArchive& archive) = 0;

private:
  std::uint8_t first_address_;
  std::uint8_t first_handler_;
  std::uint8_t address_;
  std::uint8_t handler_;
  bool requests_ = true;
};

// The one-button mouse (A9M0331), at address 3.
class AdbMouse final : public AdbDevice {
public:
  AdbMouse() : AdbDevice(3, 1) {}
  void move(int x, int y);
  void set_button(bool down);

private:
  bool has_report() const override { return x_ != 0 || y_ != 0 || button_ != reported_button_; }
  std::optional<Reply> talk_register(int reg) override;
  void clear() override;
  void sync_report(emu::StateArchive& archive) override;

  int x_ = 0;
  int y_ = 0;
  bool button_ = false;
  bool reported_button_ = false;
};

// The Apple Keyboard (M0116), at address 2. Its keys are told by their codes, 0 to 127.
class AdbKeyboard final : public AdbDevice {
public:
  using Keys = std::array<bool, 128>;
  static constexpr std::uint8_t kControl = 0x36;
  static constexpr std::uint8_t kCommand = 0x37;
  static constexpr std::uint8_t kShift = 0x38;
  static constexpr std::uint8_t kCapsLock = 0x39;
  static constexpr std::uint8_t kOption = 0x3a;
  static constexpr std::uint8_t kDelete = 0x33;

  AdbKeyboard() : AdbDevice(2, 1) {}
  void set_keys(const Keys& keys);

private:
  static constexpr std::size_t kQueue = 64;

  bool has_report() const override { return count_ != 0; }
  std::optional<Reply> talk_register(int reg) override;
  void listen_register(int reg, Reply data) override;
  void clear() override;
  void restart() override;
  void sync_report(emu::StateArchive& archive) override;
  void note(std::size_t code, bool down);
  std::uint8_t take();

  Keys keys_{};
  std::array<std::uint8_t, kQueue> queue_{};
  std::uint32_t first_ = 0;
  std::uint32_t count_ = 0;
  std::uint8_t lights_ = 7;
};

} // namespace vitrine::devices
