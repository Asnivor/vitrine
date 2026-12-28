// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/disk/scsi_disk.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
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

class TestMedium final : public ScsiMedium {
public:
  TestMedium() : bytes_(100 * kBlock) {
    for (std::size_t i = 0; i < bytes_.size(); ++i) {
      bytes_[i] = static_cast<std::uint8_t>((i / kBlock + i % 256) & 0xFF);
    }
  }

  [[nodiscard]] std::uint32_t blocks() const override { return 100; }
  void read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) override {
    const std::size_t first = static_cast<std::size_t>(block) * kBlock;
    std::ranges::copy(bytes_.begin() + static_cast<std::ptrdiff_t>(first),
                      bytes_.begin() + static_cast<std::ptrdiff_t>(first + kBlock), data.begin());
  }
  void write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) override {
    const std::size_t first = static_cast<std::size_t>(block) * kBlock;
    std::ranges::copy(data, bytes_.begin() + static_cast<std::ptrdiff_t>(first));
  }

  std::uint8_t at(std::uint32_t block, std::size_t offset) const {
    return bytes_[static_cast<std::size_t>(block) * kBlock + offset];
  }

private:
  std::vector<std::uint8_t> bytes_;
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

TEST_CASE("A SCSI disk stays idle until selection with an installed medium", "[devices][scsi]") {
  ScsiDisk disk(0, 1, 1);
  EmptyMedium medium;
  disk.reset();

  CHECK_FALSE(disk.busy());
  CHECK_FALSE(disk.select(0x02, false, 0, &medium)); // ID 1 is needed, but the selection has ID 0 only
  CHECK_FALSE(disk.select(0x01, false, 0, nullptr)); // a selected target must have a medium
  CHECK(disk.select(0x01, false, 0, &medium));
  CHECK(disk.busy());
  CHECK_FALSE(disk.select(0x01, false, 1, &medium)); // the target remains busy
  CHECK(disk.phase() == ScsiDisk::kCommand);
  CHECK_FALSE(disk.request());
  CHECK(disk.next_event() == 4);
  disk.run_to(3);
  CHECK_FALSE(disk.request());
  disk.run_to(4);
  CHECK(disk.request());
}

TEST_CASE("A SCSI disk reports good status for TEST UNIT READY and REZERO UNIT", "[devices][scsi]") {
  ScsiDisk disk(0, 1, 1);
  EmptyMedium medium;
  disk.reset();

  for (const std::uint8_t code : {std::uint8_t{0x00}, std::uint8_t{0x01}}) {
    const auto answer = ask(disk, medium, {code, 0, 0, 0, 0, 0});
    CHECK(answer.status == 0);
  }
}

TEST_CASE("A SCSI six-byte zero transfer count means two hundred fifty-six blocks", "[devices][scsi]") {
  ScsiDisk disk(0, 1, 1);
  EmptyMedium medium;
  disk.reset();

  // Block 0 and zero in the 6-byte count field select 256 blocks.
  const auto answer = ask(disk, medium, {0x08, 0, 0, 0, 0, 0});
  CHECK(answer.status == 2);
  CHECK(answer.data.empty()); // the count exceeds the 100 available blocks
}

TEST_CASE("A SCSI disk writes data and rejects a range past the medium", "[devices][scsi]") {
  ScsiDisk disk(0, 1, 1);
  TestMedium medium;
  disk.reset();

  std::vector<std::uint8_t> command = {0x0A, 0, 0, 5, 1, 0};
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
      value = command[sent++];
    } else if (disk.phase() == ScsiDisk::kDataOut) {
      value = 0xA5;
    }
    disk.acknowledge(value);
    disk.release_acknowledge(clock, &medium);
  }
  CHECK_FALSE(disk.busy());
  for (std::size_t i = 0; i < ScsiMedium::kBlock; ++i) {
    REQUIRE(medium.at(5, i) == 0xA5);
  }

  const auto bad = ask(disk, medium, {0x08, 0, 0, 99, 2, 0});
  CHECK(bad.status == 2);
  const auto sense = ask(disk, medium, {0x03, 0, 0, 0, 18, 0});
  REQUIRE(sense.data.size() >= 13);
  CHECK(sense.data[2] == 0x05);  // ILLEGAL REQUEST
  CHECK(sense.data[12] == 0x21); // LOGICAL BLOCK ADDRESS OUT OF RANGE
}

TEST_CASE("A SCSI disk reports READ CAPACITY, INQUIRY and MODE SENSE values", "[devices][scsi]") {
  ScsiDisk disk(0, 1, 1);
  EmptyMedium medium;
  disk.reset();

  const auto capacity = ask(disk, medium, {0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0});
  REQUIRE(capacity.data.size() == 8);
  CHECK(capacity.data[0] == 0);
  CHECK(capacity.data[1] == 0);
  CHECK(capacity.data[2] == 0);
  CHECK(capacity.data[3] == 99); // blocks 0 to 99, so the last logical block is 99
  CHECK(capacity.data[4] == 0);
  CHECK(capacity.data[5] == 0);
  CHECK(capacity.data[6] == 2);
  CHECK(capacity.data[7] == 0); // 512-byte blocks

  const auto inquiry = ask(disk, medium, {0x12, 0, 0, 0, 36, 0, 0, 0, 0, 0});
  REQUIRE(inquiry.data.size() == 36);
  CHECK(inquiry.data[0] == 0);  // direct-access peripheral
  CHECK(inquiry.data[2] == 1);  // ANSI X3.131-1986 SCSI-1
  CHECK(inquiry.data[3] == 1);  // response-data format
  CHECK(inquiry.data[4] == 31); // 31 bytes of additional data

  const auto geometry = ask(disk, medium, {0x1A, 0, 0x3F, 0, 255, 0, 0, 0, 0, 0});
  REQUIRE(geometry.data.size() >= 4);
  CHECK(geometry.status == 0);
  CHECK(geometry.data[3] == 8); // one 8-byte block descriptor
  CHECK(geometry.data[4] == 0);
  CHECK(geometry.data[5] == 0);
  CHECK(geometry.data[6] == 0);
  CHECK(geometry.data[7] == 100); // 100 blocks in the capacity descriptor
  CHECK(geometry.data[8] == 0);
  CHECK(geometry.data[9] == 0);
  CHECK(geometry.data[10] == 2);
  CHECK(geometry.data[11] == 0); // 512-byte blocks
}
