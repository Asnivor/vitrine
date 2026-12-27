// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/psion3/keyboard.h"
#include "cores/psion3/serial_bus.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::psion3 {

// The chips' timers run from one clock.
constexpr int kBeatHz = 512'000;

// The processor's megabyte in pages of 64K, as a chip set has mapped it.
struct Pages {
  static constexpr std::size_t kCount = 16;
  static constexpr std::size_t kSize = 0x10000;

  std::array<const std::uint8_t*, kCount> read{};
  std::array<std::uint8_t*, kCount> write{}; // null: writes are lost
};

// What the chip sets work with: the machine's memory, and what is around them.
struct Surroundings {
  std::vector<std::uint8_t>& ram;
  const std::vector<std::uint8_t>& rom;
  const Keyboard& keyboard;
  SerialBus& bus;
};

// The serial bus's controller, the same in both chip sets but for where its registers are.
class SerialPort {
public:
  // `busy`: how many of the processor's clocks a frame takes.
  SerialPort(SerialBus& bus, int busy) : bus_(bus), frame_clocks_(busy) {}

  void reset() {
    channels_ = 0;
    control_ = 0;
    data_ = 0;
    busy_ = 0;
  }

  // One clock of the processor.
  void clock() {
    if (busy_ > 0) {
      --busy_;
    }
  }
  [[nodiscard]] bool busy() const { return busy_ > 0; }

  void select(unsigned channels) { channels_ = static_cast<std::uint8_t>(channels); }
  void send_null() { send(Frame::Null, 0); }
  void write_control(std::uint8_t value) {
    control_ = value;
    send(Frame::Control, value);
    if ((value & kReading) != 0) {
      receive();
    }
  }
  void write_data(std::uint8_t value) {
    constexpr std::uint8_t kDirection = 0xC0;
    constexpr std::uint8_t kWriting = 0x80;
    if ((control_ & kDirection) == kWriting) {
      send(Frame::Data, value);
    }
  }
  [[nodiscard]] std::uint8_t read_data() {
    constexpr std::uint8_t kMany = 0x10; // the next one follows by itself
    const std::uint8_t value = data_;
    if ((control_ & kMany) != 0) {
      receive();
    }
    return value;
  }

  void sync_state(emu::StateArchive& archive) {
    archive.section("serial", 1, [&] {
      archive.sync("channels", channels_);
      archive.sync("control", control_);
      archive.sync("data", data_);
      archive.sync("busy", busy_);
    });
  }

private:
  static constexpr std::uint8_t kReading = 0x40;

  void send(Frame frame, std::uint8_t value) {
    busy_ = frame_clocks_;
    bus_.send(channels_, frame, value);
  }
  void receive() {
    busy_ = frame_clocks_;
    data_ = bus_.receive(channels_);
  }

  SerialBus& bus_;
  int frame_clocks_;
  int busy_ = 0;
  std::uint8_t channels_ = 0;
  std::uint8_t control_ = 0;
  std::uint8_t data_ = 0;
};

// A 16-bit counter that counts down, and either starts again from what was written or goes on round.
class DownCounter {
public:
  void reset() { *this = {}; }
  void set(std::uint16_t value) {
    start_ = value;
    count_ = value;
  }
  [[nodiscard]] std::uint16_t count() const { return count_; }
  // One count; true when it reaches zero.
  bool tick(bool again) {
    --count_;
    if (count_ == 0xFFFF && again) {
      count_ = start_;
    }
    return count_ == 0;
  }

  void sync_state(emu::StateArchive& archive, const char* name) {
    archive.section(name, 1, [&] {
      archive.sync("start", start_);
      archive.sync("count", count_);
    });
  }

private:
  std::uint16_t start_ = 0;
  std::uint16_t count_ = 0;
};

// The guard that keeps a program from writing outside its own memory, in paragraphs of 16 bytes.
struct Guard {
  bool on = false;
  std::uint16_t lower = 0;
  std::uint16_t upper = 0;

  [[nodiscard]] bool refuses(std::uint32_t address) const {
    const std::uint32_t paragraph = address >> 4;
    return on && (paragraph < lower || paragraph > upper);
  }
  void sync_state(emu::StateArchive& archive) {
    archive.section("guard", 1, [&] {
      archive.sync("on", on);
      archive.sync("lower", lower);
      archive.sync("upper", upper);
    });
  }
};

// The interrupts' vectors: eight from 78h, the lowest line first.
[[nodiscard]] inline std::uint8_t first_vector(std::uint8_t waiting) {
  constexpr int kFirst = 0x78;
  int line = 0;
  while (line < 7 && ((waiting >> line) & 1) == 0) {
    ++line;
  }
  return static_cast<std::uint8_t>(kFirst + line);
}

} // namespace vitrine::cores::psion3
