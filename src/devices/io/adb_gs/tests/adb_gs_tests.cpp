// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/io/adb_gs/adb_gs_device.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <vector>

using namespace vitrine::devices;

namespace {

// The bus with a host that makes each bit by hand, a microsecond at a time.
class Bus {
public:
  explicit Bus(std::vector<AdbGsDevice*> devices) : devices_(std::move(devices)) {
    for (auto* device : devices_) {
      device->power_on(0);
    }
  }

  void hold(bool low, int microseconds) {
    host_low_ = low;
    settle();
    for (int i = 0; i < microseconds; ++i) {
      ++time_;
      for (auto* device : devices_) {
        device->run_to(time_);
      }
      settle();
    }
  }
  void bit(bool one) {
    hold(true, one ? 35 : 65);
    hold(false, one ? 65 : 35);
  }
  // Returns true if a device held the stop bit: a service request.
  bool command(std::uint8_t value) {
    hold(true, 800);
    hold(false, 70);
    for (int i = 7; i >= 0; --i) {
      bit(((value >> i) & 1) != 0);
    }
    hold(true, 65);
    host_low_ = false;
    settle();
    const bool request = low_;
    hold(false, request ? 235 : 35);
    return request;
  }
  std::optional<std::vector<std::uint8_t>> talk(std::uint8_t value, std::size_t length = 2) {
    command(value);
    if (!wait_for(true, 260)) {
      return std::nullopt;
    }
    std::vector<bool> bits;
    while (low_) {
      const auto start = time_;
      wait_for(false, 100);
      bits.push_back(time_ - start < 50);
      if (!wait_for(true, 100)) {
        break;
      }
    }
    REQUIRE(bits.size() == length * 8 + 2); // a start bit, the bytes, and a stop bit
    CHECK(bits.front());
    CHECK_FALSE(bits.back());
    std::vector<std::uint8_t> bytes(length);
    for (std::size_t i = 0; i < length * 8; ++i) {
      bytes[i / 8] = static_cast<std::uint8_t>((bytes[i / 8] << 1) | (bits[i + 1] ? 1 : 0));
    }
    hold(false, 300);
    return bytes;
  }
  void listen(std::uint8_t value, std::uint8_t first, std::uint8_t second) {
    command(value);
    hold(false, 165);
    bit(true);
    for (int i = 15; i >= 0; --i) {
      bit((((first << 8 | second) >> i) & 1) != 0);
    }
    bit(false);
    hold(false, 300);
  }

private:
  void settle() {
    for (;;) {
      const bool low = host_low_ || std::ranges::any_of(devices_, [](const auto* d) { return d->drives_low(); });
      if (low == low_) {
        return;
      }
      low_ = low;
      for (auto* device : devices_) {
        device->line_changed(!low, time_);
      }
    }
  }
  bool wait_for(bool low, int limit) {
    for (int i = 0; i < limit && low_ != low; ++i) {
      hold(false, 1);
    }
    return low_ == low;
  }

  std::vector<AdbGsDevice*> devices_;
  std::uint64_t time_ = 0;
  bool host_low_ = false, low_ = false;
};

} // namespace

TEST_CASE("An ADB keyboard reports its keys two at a time and Reset alone", "[adb_gs]") {
  AdbGsKeyboard keyboard;
  Bus bus({&keyboard});
  CHECK_FALSE(bus.talk(0x2C)); // nothing pressed: no answer
  keyboard.set_key(0x00, true);
  keyboard.set_key(0x01, true);
  keyboard.set_key(0x00, false);
  CHECK(bus.talk(0x2C) == std::vector<std::uint8_t>{0x00, 0x01});
  CHECK(bus.talk(0x2C) == std::vector<std::uint8_t>{0x80, 0xFF});
  CHECK_FALSE(bus.talk(0x2C));
  keyboard.set_key(0x36, true);
  keyboard.set_key(AdbGsKeyboard::kResetKey, true);
  CHECK(bus.talk(0x2C) == std::vector<std::uint8_t>{0x36, 0xFF});
  CHECK(bus.talk(0x2C) == std::vector<std::uint8_t>{0x7F, 0x7F});
}

TEST_CASE("An ADB mouse reports movement and its button, the rest at the next poll", "[adb_gs]") {
  AdbGsMouse mouse;
  Bus bus({&mouse});
  mouse.move(-5, 70);
  CHECK(bus.talk(0x3C) == std::vector<std::uint8_t>{0x80 | 63, 0x80 | 0x7B});
  mouse.set_button(true);
  CHECK(bus.talk(0x3C) == std::vector<std::uint8_t>{7, 0x80});
  CHECK_FALSE(bus.talk(0x3C));
}

TEST_CASE("ADB (IIGS) devices ask for service in another's command and can be moved", "[adb_gs]") {
  AdbGsKeyboard keyboard;
  AdbGsMouse mouse;
  Bus bus({&keyboard, &mouse});
  CHECK_FALSE(bus.command(0x2C));
  bus.hold(false, 500);
  mouse.move(1, 0);
  CHECK(bus.command(0x2C)); // the keyboard's poll, with the mouse holding the stop bit
  bus.hold(false, 500);
  bus.listen(0x3B, 0x28, 0x00); // to address 8
  CHECK(mouse.address() == 8);
  CHECK(bus.talk(0x8C) == std::vector<std::uint8_t>{0x80, 0x81});
  bus.hold(true, 3500); // a bus reset
  bus.hold(false, 500);
  CHECK(mouse.address() == 3);
}

TEST_CASE("ADB keyboard ignores repeated key-down transitions", "[adb_gs]") {
  AdbGsKeyboard keyboard;
  Bus bus({&keyboard});
  keyboard.set_key(0x10, true);
  keyboard.set_key(0x10, true);
  CHECK(bus.talk(0x2C) == std::vector<std::uint8_t>{0x10, 0xFF});
  CHECK_FALSE(bus.talk(0x2C));
}

TEST_CASE("ADB keyboard drops transitions beyond its sixteen-entry queue", "[adb_gs]") {
  AdbGsKeyboard keyboard;
  Bus bus({&keyboard});
  for (int code = 0; code < 17; ++code) {
    keyboard.set_key(static_cast<std::uint8_t>(code), true);
  }
  for (int code = 0; code < 16; code += 2) {
    CHECK(bus.talk(0x2C) ==
          std::vector<std::uint8_t>{static_cast<std::uint8_t>(code), static_cast<std::uint8_t>(code + 1)});
  }
  CHECK_FALSE(bus.talk(0x2C));
}

TEST_CASE("ADB keyboard requeues held keys after a bus reset", "[adb_gs]") {
  AdbGsKeyboard keyboard;
  Bus bus({&keyboard});
  keyboard.set_key(0x00, true);
  keyboard.set_key(0x36, true);

  bus.hold(true, 3500);
  bus.hold(false, 500);
  CHECK(bus.talk(0x2C) == std::vector<std::uint8_t>{0x00, 0x36});
  CHECK_FALSE(bus.talk(0x2C));
}

TEST_CASE("ADB keyboard flush discards queued transitions", "[adb_gs]") {
  AdbGsKeyboard keyboard;
  Bus bus({&keyboard});
  keyboard.set_key(0x20, true);
  CHECK_FALSE(bus.command(0x21));
  CHECK_FALSE(bus.talk(0x2C));
}

TEST_CASE("ADB address listen can disable service requests", "[adb_gs]") {
  AdbGsMouse mouse;
  Bus bus({&mouse});
  bus.listen(0x3B, 0x08, 0x00); // Address 8, and bit 0x20 is clear so service is disabled.
  CHECK(mouse.address() == 8);
  mouse.move(1, 0);
  CHECK_FALSE(bus.command(0x2C));
  CHECK(bus.talk(0x8C) == std::vector<std::uint8_t>{0x80, 0x81});
}

TEST_CASE("ADB keyboard state resumes queued transitions after restore", "[adb_gs]") {
  AdbGsKeyboard keyboard;
  Bus bus({&keyboard});
  keyboard.set_key(0x10, true);
  keyboard.set_key(0x11, true);
  keyboard.set_key(0x12, true);

  std::vector<std::byte> state;
  auto writer = vitrine::emu::StateArchive::writer(state);
  keyboard.sync_state(writer);
  AdbGsKeyboard restored;
  auto reader = vitrine::emu::StateArchive::reader(state);
  restored.sync_state(reader);
  Bus restored_bus({&restored});

  CHECK(bus.talk(0x2C) == std::vector<std::uint8_t>{0x10, 0x11});
  CHECK(restored_bus.talk(0x2C) == std::vector<std::uint8_t>{0x10, 0x11});
  CHECK(bus.talk(0x2C) == std::vector<std::uint8_t>{0x12, 0xFF});
  CHECK(restored_bus.talk(0x2C) == std::vector<std::uint8_t>{0x12, 0xFF});
}

TEST_CASE("The Pippin's pad is a mouse of two buttons, until a program asks for all of them", "[adb_gs]") {
  AdbPippinPad pad;
  Bus bus({&pad});
  pad.move(5, -3);
  pad.set_buttons(AdbPippinPad::kLeftShoulder | AdbPippinPad::kRed);
  CHECK(bus.talk(0x3C) == std::vector<std::uint8_t>{0x7D, 0x85});
  CHECK_FALSE(bus.talk(0x3C)); // nothing new
  bus.listen(0x3B, 0x63, 0x46);
  pad.set_buttons(AdbPippinPad::kRed);
  CHECK(bus.talk(0x3C, 4) == std::vector<std::uint8_t>{0x80, 0x80, 0xBF, 0xFF});
  pad.set_buttons(AdbPippinPad::kGreen | AdbPippinPad::kCircle);
  const auto both = bus.talk(0x3C, 4);
  REQUIRE(both);
  CHECK((*both)[2] == 0x7F);
}
