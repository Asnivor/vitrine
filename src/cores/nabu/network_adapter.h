// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace vitrine::cores::nabu {

// The programs a cable company sent round and round (a "cycle"): numbered files, of which the machine asks for number 1
// when it starts. One comes from a medium: a program alone (.nabu), the same cut into packets already (.pak), or a zip
// archive of either, named by their numbers (.npz).
class Cycle {
public:
  static constexpr std::size_t kPayload = 991;

  // Throws std::runtime_error for something else.
  [[nodiscard]] static Cycle read(std::span<const std::uint8_t> image, const std::string& name);

  [[nodiscard]] bool empty() const { return programs_.empty(); }
  // Puts one of a program's packets in `packet` as it goes down the line: a header of 16 bytes, up to 991 of the
  // program, and a checksum. Leaves it empty when there is no such packet.
  void read_packet(std::uint32_t program, int number, std::vector<std::uint8_t>& packet) const;

private:
  struct Program {
    std::vector<std::uint8_t> data;
    bool cut = false; // into packets, each after two bytes for its length
  };

  void add(std::uint32_t number, std::vector<std::uint8_t> data, bool cut);

  std::map<std::uint32_t, Program> programs_;
};

// The NABU's network adapter, the box between the cable and the computer. It hears a cycle go by and keeps what the
// computer asks for. This one has its cycle from a file. Characters go both ways at the speed of the line; time is the
// machine's clock.
//
// The commands are those of the adapter's own firmware as MAME (src/devices/bus/nabupc/adapter.cpp) and nabud
// (Jason Thorpe) answer them.
class NetworkAdapter {
public:
  NetworkAdapter();
  static constexpr int kClockHz = 3'579'545;

  void reset();
  void set_cycle(Cycle cycle) { cycle_ = std::move(cycle); }

  // A character from the computer.
  void receive(std::uint8_t value, std::int64_t now);
  // The character that reaches the computer by now, if one does.
  [[nodiscard]] std::optional<std::uint8_t> send(std::int64_t now);

  void sync_state(emu::StateArchive& archive);

private:
  enum class State : std::uint8_t { kIdle, kTwoBytes, kChannel, kStatus, kRequest, kAcknowledge };

  void put(std::initializer_list<std::uint8_t> values);
  void prepare_packet(std::int64_t now);

  Cycle cycle_;
  State state_ = State::kIdle;
  std::array<std::uint8_t, 4> request_{};
  int received_ = 0; // of what the state waits for
  bool packet_ready_ = false;
  std::vector<std::uint8_t> packet_; // to go once the computer has acknowledged that there is one
  std::vector<std::uint8_t> outgoing_;
  std::int32_t sent_ = 0;
  std::int64_t next_at_ = 0;
};

} // namespace vitrine::cores::nabu
