// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vitrine::devices {

// The Intel 28F008SA: 1M of flash in sixteen 64K blocks (README.md). A byte written is a command to the chip's write
// state machine, which programs and erases by itself while the host polls the status register: ready in bit 7, and what
// went wrong in bits 3 to 5. Programming only clears bits. Both need 12 V on the Vpp pin; without it they fail and say
// so. Times are the datasheet's typical ones, in the host's cycles.
class I28f008sa {
public:
  static constexpr std::uint32_t kSize = 1024 * 1024;
  static constexpr std::uint32_t kBlockSize = 64 * 1024;
  static constexpr std::uint8_t kManufacturer = 0x89; // Intel
  static constexpr std::uint8_t kDevice = 0xA2;

  static constexpr std::uint8_t kReady = 0x80;
  static constexpr std::uint8_t kSuspended = 0x40;
  static constexpr std::uint8_t kEraseError = 0x20;
  static constexpr std::uint8_t kProgramError = 0x10;
  static constexpr std::uint8_t kVppLow = 0x08;

  // `cycles_per_second`: of the clock advance() counts in.
  explicit I28f008sa(std::uint32_t cycles_per_second);

  // Fills the array, erased (FF) but for `image` at `at`.
  void load(std::span<const std::uint8_t> image, std::uint32_t at = 0);
  [[nodiscard]] const std::uint8_t* data() const { return array_.data(); }

  // Reads give the array, not the status or the identifier.
  [[nodiscard]] bool reads_array() const { return mode_ == Mode::Array; }
  [[nodiscard]] std::uint8_t read(std::uint32_t address) const;
  void write(std::uint32_t address, std::uint8_t value);
  void set_vpp(bool on) { vpp_ = on; }
  void advance(std::uint64_t cycles);
  // The chip as at power on, reading its array; the contents stay.
  void power_on();

  [[nodiscard]] bool written() const;
  void sync_state(emu::StateArchive& archive, const std::string& name);

private:
  enum class Mode : std::uint8_t { Array, Status, Identifier };
  enum class Setup : std::uint8_t { None, Program, Erase };
  enum class Task : std::uint8_t { None, Program, Erase };

  static constexpr std::size_t kPageSize = 8 * 1024;
  static constexpr std::size_t kPages = kSize / kPageSize;

  void finish();
  void start_program(std::uint32_t address, std::uint8_t value);
  void start_erase(std::uint32_t address);
  void mark_written(std::uint32_t address) { written_[address / kPageSize] = true; }

  std::uint32_t program_cycles_;
  std::uint32_t erase_cycles_;
  std::vector<std::uint8_t> array_;
  std::vector<std::uint8_t> loaded_;
  std::array<bool, kPages> written_{};

  Mode mode_ = Mode::Array;
  Setup setup_ = Setup::None;
  Task task_ = Task::None;
  std::uint8_t status_ = kReady;
  bool vpp_ = false;
  bool erase_suspended_ = false;
  std::uint32_t countdown_ = 0;
  std::uint32_t erase_left_ = 0; // of a suspended erase
  std::uint32_t address_ = 0;    // the byte being programmed
  std::uint8_t value_ = 0;
  std::uint32_t erase_block_ = 0;
};

} // namespace vitrine::devices
