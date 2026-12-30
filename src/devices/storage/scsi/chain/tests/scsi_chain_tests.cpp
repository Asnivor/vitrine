// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/chain/scsi_chain.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <climits>
#include <cstddef>
#include <span>
#include <vector>

using vitrine::devices::ScsiChain;
using vitrine::devices::ScsiMedium;

namespace {

struct Medium final : ScsiMedium {
  std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(2 * kBlock);
  [[nodiscard]] std::uint32_t blocks() const override { return 2; }
  void read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) override {
    std::ranges::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(block * kBlock), kBlock, data.begin());
  }
  void write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) override {
    std::ranges::copy_n(data.begin(), kBlock, bytes.begin() + static_cast<std::ptrdiff_t>(block * kBlock));
  }
};

} // namespace

// [chain]
TEST_CASE("SCSI chain: disk selection routes to the selected target", "[chain][scsi]") {
  Medium medium;
  ScsiChain chain{1000, 7, 14'187'580};
  chain.set_disk(2, &medium);

  CHECK(chain.phase() == ScsiChain::Phase::kDataOut);
  CHECK_FALSE(chain.busy());
  CHECK_FALSE(chain.request());
  CHECK(chain.select(2, false, 0));
  CHECK(chain.busy());
  CHECK(chain.phase() == ScsiChain::Phase::kCommand);
  CHECK(chain.next_event() == 28);

  chain.run_to(28);
  CHECK(chain.request());
  chain.acknowledge(0x12);
  chain.release_acknowledge(28);
  CHECK(chain.next_event() == 35);
  CHECK_FALSE(chain.request());
}

TEST_CASE("SCSI chain: absent disks and CD-ROM selection", "[chain][scsi]") {
  ScsiChain chain{1000, 7, 14'187'580};

  CHECK_FALSE(chain.select(3, false, 0));
  chain.set_cdrom(4);
  CHECK(chain.has_cdrom());
  CHECK(chain.select(4, false, 0));
  CHECK(chain.busy());
  CHECK(chain.cdrom().id() == 4);

  chain.set_cdrom(std::nullopt);
  CHECK_FALSE(chain.has_cdrom());
  CHECK_FALSE(chain.select(4, false, 0));
}

TEST_CASE("SCSI chain: reset and state round-trip preserve the active target", "[chain][scsi]") {
  Medium medium;
  ScsiChain chain{1000, 7, 14'187'580};
  chain.set_disk(1, &medium);
  REQUIRE(chain.select(1, false, 10));
  chain.run_to(38);

  std::vector<std::byte> bytes;
  auto writer = vitrine::emu::StateArchive::writer(bytes);
  chain.sync_state(writer);

  chain.reset();
  CHECK_FALSE(chain.busy());
  auto reader = vitrine::emu::StateArchive::reader(bytes);
  chain.sync_state(reader);
  CHECK(chain.busy());
  CHECK(chain.phase() == ScsiChain::Phase::kCommand);
  CHECK(chain.request());
  CHECK(chain.next_event() == INT64_MAX);
}
