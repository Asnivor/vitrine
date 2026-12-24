// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/disk/scsi_disk.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace {

using vitrine::devices::ScsiDisk;
using vitrine::devices::ScsiMedium;

class EmptyMedium final : public ScsiMedium {
public:
  [[nodiscard]] std::uint32_t blocks() const override { return 100; }
  void read_block(std::uint32_t, std::span<std::uint8_t, kBlock> data) override {
    std::ranges::fill(data, std::uint8_t{0});
  }
  void write_block(std::uint32_t, std::span<const std::uint8_t, kBlock>) override {}
};

struct Answer {
  std::vector<std::uint8_t> data;
  int status = -1;
};

Answer ask(ScsiDisk& disk, ScsiMedium& medium, const std::vector<std::uint8_t>& command) {
  Answer answer;
  std::int64_t clock = 0;
  REQUIRE(disk.select(0x01, false, clock, &medium));
  std::size_t sent = 0;
  for (int step = 0; step < 1000 && disk.busy(); ++step) {
    ++clock;
    disk.run_to(clock);
    if (!disk.request()) {
      continue;
    }
    std::uint8_t value = 0;
    if (disk.phase() == ScsiDisk::kCommand) {
      REQUIRE(sent < command.size());
      value = command[sent++];
    } else if (disk.phase() == ScsiDisk::kDataIn) {
      answer.data.push_back(disk.data());
    } else if (disk.phase() == ScsiDisk::kStatus) {
      answer.status = disk.data();
    }
    disk.acknowledge(value);
    disk.release_acknowledge(clock, &medium);
  }
  CHECK_FALSE(disk.busy());
  return answer;
}

} // namespace

TEST_CASE("A SCSI disk has an empty list of defects", "[devices][scsi]") {
  ScsiDisk disk(0, 1, 1);
  EmptyMedium medium;
  disk.reset();
  // the maker's list, as bytes from the index; room for more than there is
  const auto whole = ask(disk, medium, {0x37, 0, 0x14, 0, 0, 0, 0, 1, 0, 0});
  CHECK(whole.data == std::vector<std::uint8_t>{0, 0x14, 0, 0});
  CHECK(whole.status == 0);
  const auto nothing = ask(disk, medium, {0x37, 0, 0x14, 0, 0, 0, 0, 0, 0, 0});
  CHECK(nothing.data.empty());
  CHECK(nothing.status == 0);
}
