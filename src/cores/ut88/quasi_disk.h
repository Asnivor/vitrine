// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/slot_bay.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::cores::ut88 {

// The quasi-disk ("электронный квазидиск"), a second memory of 64K banks behind the machine's own. The CPU's status
// byte says when it uses the stack, and only those accesses reach the bank the port has chosen: a program copies
// sectors with PUSH and POP. Its author suggested a battery to keep its contents, so an image of them can be put in
// here and taken out again.
struct QuasiDiskContents {
  std::vector<std::uint8_t> bytes;
  bool modified = false;
};
class QuasiDisk final : public QueuedSlot<std::shared_ptr<QuasiDiskContents>> {
public:
  static constexpr std::size_t kBankSize = 0x10000;

  explicit QuasiDisk(std::size_t banks);

  [[nodiscard]] bool fitted() const { return !own_.bytes.empty(); }
  // Whether the stack is in a bank now, and that bank's byte.
  [[nodiscard]] bool selected() const { return bank_ != nullptr; }
  [[nodiscard]] std::uint8_t read(std::uint16_t address) const { return bank_[address]; }
  void write(std::uint16_t address, std::uint8_t value);

  // The port: the lowest zero bit chooses the bank, and with none the stack is in the machine's memory again.
  void write_port(std::uint8_t value);
  void power_on();
  void reset() { write_port(0xFF); }

  void sync_state(emu::StateArchive& archive);

  // ---- SlotDevice ----
  std::size_t add(std::vector<std::uint8_t> image, std::string name) override;
  [[nodiscard]] std::optional<emu::MediaBay::Written> written(std::size_t index) const override;

private:
  void changed(bool restored) override;

  std::size_t banks_;
  QuasiDiskContents own_;       // the memory with no image in: cleared while there is one
  QuasiDiskContents* memory_;   // it, or the image that is in
  std::uint8_t* bank_ = nullptr;
  std::uint8_t port_ = 0xFF;
};

} // namespace vitrine::cores::ut88
