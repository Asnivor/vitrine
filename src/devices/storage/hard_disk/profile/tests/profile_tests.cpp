// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/hard_disk/profile/profile_drive.h"
#include "emu/state_archive.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using vitrine::devices::ProfileDrive;
using vitrine::devices::ProfileFormat;
using vitrine::devices::ProfileImage;

constexpr std::uint32_t kClock = 5'000'000;

// A host that talks to the drive as the Lisa's boot ROM does.
struct Host {
  Host() {
    drive.attach(image);
    drive.reset(0);
    wait_ready();
  }
  void wait_ready() {
    while (!drive.ready(now)) {
      const auto next = drive.next_change(now);
      REQUIRE(next != ProfileDrive::kNever);
      now = next;
    }
  }
  // The byte the drive answers with.
  std::uint8_t exchange(std::uint8_t reply) {
    drive.set_command(true, 0xff, now);
    now = drive.next_change(now);
    CHECK_FALSE(drive.ready(now));
    const std::uint8_t answer = drive.data();
    now += 20;
    drive.set_command(false, reply, now);
    wait_ready();
    return answer;
  }
  void send(std::span<const std::uint8_t> bytes) {
    for (const std::uint8_t byte : bytes) {
      drive.strobe(true, byte, now);
      now += 20;
    }
  }
  void command(std::uint8_t code, std::uint32_t block) {
    const std::array<std::uint8_t, 6> bytes = {code,
                                               static_cast<std::uint8_t>(block >> 16),
                                               static_cast<std::uint8_t>(block >> 8),
                                               static_cast<std::uint8_t>(block),
                                               10,
                                               3};
    send(bytes);
  }
  std::uint8_t take() {
    const std::uint8_t value = drive.data();
    drive.strobe(false, 0, now);
    now += 20;
    return value;
  }
  std::uint32_t status() {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
      value = (value << 8) | take();
    }
    return value;
  }
  ProfileImage::Block block() {
    ProfileImage::Block bytes{};
    for (auto& byte : bytes) {
      byte = take();
    }
    return bytes;
  }

  std::shared_ptr<ProfileImage> image =
      std::make_shared<ProfileImage>(ProfileImage::blank(ProfileImage::kBlocks5Mb));
  ProfileDrive drive{kClock};
  std::uint64_t now = 0;
};

ProfileImage::Block pattern(std::uint8_t seed) {
  ProfileImage::Block block{};
  for (std::size_t i = 0; i < block.size(); ++i) {
    block[i] = static_cast<std::uint8_t>(i * 7 + seed);
  }
  return block;
}

} // namespace

TEST_CASE("ProFile: a block written is read back", "[profile]") {
  Host host;
  const auto written = pattern(3);
  CHECK(host.exchange(0x55) == 1);
  host.command(1, 1234);
  CHECK(host.exchange(0x55) == 3);
  host.send(written);
  CHECK(host.exchange(0x55) == 6);
  CHECK(host.status() == 0x00008000);  // it has been reset
  CHECK(host.image->has_writes());

  CHECK(host.exchange(0x55) == 1);
  host.command(0, 1234);
  CHECK(host.exchange(0x55) == 2);
  CHECK(host.status() == 0);
  CHECK(host.block() == written);
}

TEST_CASE("ProFile: an answer other than 55 is refused", "[profile]") {
  Host host;
  CHECK(host.exchange(0x55) == 1);
  host.command(0, 0);
  CHECK(host.exchange(0x00) == 2);
  CHECK(host.exchange(0x55) == 1);
}

TEST_CASE("ProFile: a block past the end fails", "[profile]") {
  Host host;
  CHECK(host.exchange(0x55) == 1);
  host.command(0, ProfileImage::kBlocks5Mb);
  CHECK(host.exchange(0x55) == 2);
  CHECK(host.status() == 0x0100c000);
}

TEST_CASE("ProFile: block FFFFFF says what the drive is", "[profile]") {
  Host host;
  CHECK(host.exchange(0x55) == 1);
  host.command(0, 0xffffff);
  CHECK(host.exchange(0x55) == 2);
  host.status();
  const auto block = host.block();
  CHECK(std::string(block.begin(), block.begin() + 7) == "PROFILE");
  CHECK(block[18] == 0x00);
  CHECK(block[19] == 0x26);
  CHECK(block[20] == 0x00);
}

TEST_CASE("ProFile: a new cylinder takes a seek", "[profile]") {
  Host host;
  const auto read = [&](std::uint32_t block) {
    host.exchange(0x55);
    host.command(0, block);
    const auto start = host.now;
    host.exchange(0x55);
    return host.now - start;
  };
  read(0);
  CHECK(read(1) < kClock / 1000 * 20);
  CHECK(read(64 * 100) > kClock / 1000 * 24);
}

TEST_CASE("ProFile images: raw, DiskCopy and BLU", "[profile]") {
  constexpr std::size_t kBlocks = ProfileImage::kBlocks5Mb;
  const auto wanted = pattern(9);
  const auto tag = std::span(wanted).first(ProfileImage::kTagBytes);
  const auto data = std::span(wanted).subspan(ProfileImage::kTagBytes);
  std::vector<std::uint8_t> file;
  ProfileFormat format{};
  std::uint32_t block = 0;
  const auto place = [&](std::size_t tag_at, std::size_t data_at) {
    std::ranges::copy(tag, file.begin() + static_cast<std::ptrdiff_t>(tag_at));
    std::ranges::copy(data, file.begin() + static_cast<std::ptrdiff_t>(data_at));
  };
  SECTION("raw") {
    format = ProfileFormat::kRaw;
    block = 700;
    file = ProfileImage::blank(kBlocks);
    file[4] = file[5] = 0xaa;
    place(block * 532, block * 532 + 20);
  }
  SECTION("raw, tags last") {
    format = ProfileFormat::kRaw;
    block = 700;
    file = ProfileImage::blank(kBlocks);
    file[516] = file[517] = 0xaa;
    place(block * 532 + 512, block * 532);
  }
  SECTION("DiskCopy") {
    format = ProfileFormat::kDiskCopy;
    block = 33;  // the 14th place of its 32
    file.assign(84 + kBlocks * 532, 0);
    file[65] = 0x4c;  // 9,728 times 512
    file[69] = 0x02;  // and times 20
    file[70] = 0xf8;
    file[82] = 1;
    constexpr std::size_t kPlace = 32 + 13;
    place(84 + kBlocks * 512 + kPlace * 20, 84 + kPlace * 512);
  }
  SECTION("BLU") {
    format = ProfileFormat::kBlu;
    block = 32 + 5;  // the software's block 1 of that run
    file.assign((kBlocks + 1) * 532 + 100, 0);
    std::ranges::copy(std::string_view("Lisa HD Img BLUV0.10"), file.begin() + 512);
    constexpr std::size_t kPlace = 1 + 32 + 1;
    place(kPlace * 532 + 512, kPlace * 532);
  }
  REQUIRE(ProfileImage::recognise(file, file.size()));
  ProfileImage image(file);
  CHECK(image.format() == format);
  CHECK(image.blocks() == kBlocks);
  ProfileImage::Block read{};
  image.read(block, read);
  CHECK(read == wanted);

  const auto changed = pattern(77);
  image.write(5, changed);
  ProfileImage again(image.contents());
  again.read(5, read);
  CHECK(read == changed);
  again.read(block, read);
  CHECK(read == wanted);
}

TEST_CASE("ProFile images: anything else is refused", "[profile]") {
  CHECK_FALSE(ProfileImage::recognise(std::vector<std::uint8_t>(1024), 819200));
  CHECK_FALSE(ProfileImage::fits(std::vector<std::uint8_t>(1024), 819200));
  // a blank one has only its size, which another machine's file may have as well
  const auto blank = ProfileImage::blank(ProfileImage::kBlocks5Mb);
  CHECK(ProfileImage::fits(blank, blank.size()));
  CHECK_FALSE(ProfileImage::recognise(blank, blank.size()));
  CHECK_THROWS_AS(ProfileImage(std::vector<std::uint8_t>(5 * 1024 * 1024)), vitrine::devices::ProfileImageError);
}

TEST_CASE("ProFile: reset and readiness have 100 microsecond boundaries", "[profile]") {
  ProfileDrive drive{kClock};
  drive.attach(std::make_shared<ProfileImage>(ProfileImage::blank(ProfileImage::kBlocks5Mb)));
  drive.reset(0);

  CHECK_FALSE(drive.ready(499));
  CHECK(drive.ready(500)); // 100 us after power on at 5 MHz
  CHECK(drive.data() == 0xff);

  drive.set_command(true, 0xff, 500);
  CHECK(drive.next_change(500) == 750); // 50 us after CMD: answer_time
  CHECK_FALSE(drive.ready(750));
  CHECK(drive.data() == 1);

  drive.set_command(false, 0x55, 750);
  CHECK(drive.ready(1250)); // a command exchange takes 100 us
  CHECK(drive.ready(1300));
}

TEST_CASE("ProFile: writing past the end returns failed and bad block", "[profile]") {
  Host host;
  const auto written = pattern(23);
  CHECK(host.exchange(0x55) == 1);
  host.command(1, ProfileImage::kBlocks5Mb);
  CHECK(host.exchange(0x55) == 3);
  host.send(written);
  CHECK(host.exchange(0x55) == 6);

  // 0x01 failed, 0x00, 0xC0 reset and bad-block, 0x00.
  CHECK(host.status() == 0x0100c000);
}

TEST_CASE("ProFile: verify mode takes one extra revolution", "[profile]") {
  Host host;
  CHECK(host.exchange(0x55) == 1);
  host.command(2, 0);
  CHECK(host.exchange(0x55) == 4);
  host.send(pattern(31));
  const std::uint64_t start = host.now;
  CHECK(host.exchange(0x55) == 6);
  host.wait_ready();

  // Verify adds 16,667 us, so the round trip is longer than a single 16,667 us revolution.
  CHECK(host.now - start > kClock / 1000 * 16);
  CHECK(host.status() == 0x00008000);
}

TEST_CASE("ProFile: the reset status clears after the status transfer", "[profile]") {
  Host host;
  CHECK(host.exchange(0x55) == 1);
  host.command(1, 7);
  CHECK(host.exchange(0x55) == 3);
  host.send(pattern(47));
  CHECK(host.exchange(0x55) == 6);
  CHECK(host.status() == 0x00008000);

  CHECK(host.exchange(0x55) == 1);
  host.command(0, 7);
  CHECK(host.exchange(0x55) == 2);
  CHECK(host.status() == 0);
}

TEST_CASE("ProFile savestate continues a block transfer alike", "[profile]") {
  Host first;
  const auto written = pattern(81);
  CHECK(first.exchange(0x55) == 1);
  first.command(1, 1234);
  CHECK(first.exchange(0x55) == 3);
  first.send(std::span(written).first(266));

  std::vector<std::byte> saved;
  auto writer = vitrine::emu::StateArchive::writer(saved);
  first.drive.sync_state(writer);
  writer.finish();

  ProfileDrive second{kClock};
  second.attach(first.image);
  second.reset(0);
  auto reader = vitrine::emu::StateArchive::reader(saved);
  second.sync_state(reader);
  reader.finish();

  for (std::uint8_t byte : std::span(written).subspan(266)) {
    first.drive.strobe(true, byte, first.now);
    second.strobe(true, byte, first.now);
    first.now += 20;
  }

  first.drive.set_command(true, 0xff, first.now);
  second.set_command(true, 0xff, first.now);
  first.now = first.drive.next_change(first.now);
  second.next_change(first.now);
  first.drive.set_command(false, 0x55, first.now);
  second.set_command(false, 0x55, first.now);
  first.wait_ready();
  while (!second.ready(first.now)) {
    const std::uint64_t next = second.next_change(first.now);
    REQUIRE(next != ProfileDrive::kNever);
    first.now = next;
  }

  CHECK(first.drive.accesses() == second.accesses());

  std::uint32_t first_status = 0;
  std::uint32_t second_status = 0;
  for (int at = 0; at < 4; ++at) {
    first_status = (first_status << 8) | first.take();
    const std::uint8_t value = second.data();
    second.strobe(false, 0, first.now);
    first.now += 20;
    second_status = (second_status << 8) | value;
  }
  CHECK(first_status == second_status);
  CHECK(first_status == 0x00008000);
}

TEST_CASE("ProFile damage: cut raw files are refused safely", "[profile][damage]") {
  const auto valid = ProfileImage::blank(ProfileImage::kBlocks5Mb);
  for (std::size_t length = 0; length <= 300; ++length) {
    std::vector<std::uint8_t> cut(valid.begin(), valid.begin() + static_cast<std::ptrdiff_t>(length));
    CHECK_FALSE(ProfileImage::recognise(cut, cut.size()));
    CHECK_FALSE(ProfileImage::fits(cut, cut.size()));
    CHECK_THROWS_AS(ProfileImage(std::move(cut)), vitrine::devices::ProfileImageError);
  }
}

TEST_CASE("ProFile damage: hostile DiskCopy header lengths are rejected", "[profile][damage]") {
  for (const std::uint32_t data_length : {0u, 1u, 0xffffffffu}) {
    std::vector<std::uint8_t> file(84, 0);
    file[82] = 1;
    file[83] = 0;
    file[64] = static_cast<std::uint8_t>(data_length >> 24);
    file[65] = static_cast<std::uint8_t>(data_length >> 16);
    file[66] = static_cast<std::uint8_t>(data_length >> 8);
    file[67] = static_cast<std::uint8_t>(data_length);
    file[68] = 0;
    file[69] = 0;
    file[70] = 0;
    file[71] = 0;
    CHECK_FALSE(ProfileImage::recognise(file, file.size()));
    CHECK_FALSE(ProfileImage::fits(file, file.size()));
  }
}

TEST_CASE("ProFile damage: writes at past-end block numbers add no data", "[profile][damage]") {
  ProfileImage image(ProfileImage::blank(ProfileImage::kBlocks5Mb));
  const ProfileImage::Block bytes = pattern(201);
  REQUIRE_NOTHROW(image.write(0, bytes));
  REQUIRE_NOTHROW(image.write(ProfileImage::kBlocks5Mb - 1, bytes));

  try {
    image.write(ProfileImage::kBlocks5Mb, bytes);
  } catch (const std::exception&) {
    FAIL("A past-end ProFile write threw instead of remaining unused");
  }
  try {
    (void)image.contents();
  } catch (const std::out_of_range&) {
    FAIL("A past-end ProFile write made contents throw out_of_range");
  } catch (const std::bad_alloc&) {
    FAIL("A past-end ProFile write asked for unreasonable memory");
  } catch (const std::length_error&) {
    FAIL("A past-end ProFile write threw length_error");
  }
  CHECK(image.has_writes());
}
