// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"

#include <algorithm>
#include <array>
#include <span>
#include <string_view>

namespace vitrine::devices {
namespace {

enum Opcode : std::uint8_t {
  kTestUnitReady = 0x00,
  kRezero = 0x01,
  kRequestSense = 0x03,
  kFormatUnit = 0x04,
  kReassignBlocks = 0x07,
  kRead6 = 0x08,
  kWrite6 = 0x0a,
  kSeek6 = 0x0b,
  kInquiry = 0x12,
  kModeSelect = 0x15,
  kReserve = 0x16,
  kRelease = 0x17,
  kModeSense = 0x1a,
  kStartStop = 0x1b,
  kReadCapacity = 0x25,
  kRead10 = 0x28,
  kWrite10 = 0x2a,
  kSeek10 = 0x2b,
  kVerify10 = 0x2f
};

constexpr std::uint8_t kMediumError = 0x03;
constexpr std::uint8_t kDataProtect = 0x07;
constexpr std::uint8_t kWriteFault = 0x03;
constexpr std::uint8_t kWriteProtected = 0x27;

constexpr std::uint32_t kSectorBytes = AtaImage::kSectorSize;

// What the drive calls itself: a Seagate ST225N, the mechanism of Apple's Hard Disk 20SC, which Apple's disk setup
// program knows.
constexpr std::string_view kVendor = "SEAGATE ";
constexpr std::string_view kProduct = "          ST225N";
constexpr std::string_view kRevision = "1.00";
// The page with which Apple's own drives say they are Apple's (as MAME nscsi/hd.cpp has it).
constexpr std::string_view kApplePage = "APPLE COMPUTER, INC   ";

} // namespace

void ScsiBusDisk::attach(AtaImage* image) {
  image_ = image;
  set_attached(image != nullptr);
}

// The head's movement and the turn of the disk, roughly: a sector that follows on is there in a couple of
// milliseconds, one nearby in ten, any other in thirty.
std::uint64_t ScsiBusDisk::seek_time(std::uint32_t lba) const {
  constexpr std::uint32_t kNear = 1024;
  constexpr std::uint32_t kThousand = 1000;
  const std::uint32_t distance = lba > head() ? lba - head() : head() - lba;
  const std::uint32_t milliseconds = distance == 0 ? 2 : (distance < kNear ? 10 : 30);
  return std::uint64_t{clock()} * milliseconds / kThousand;
}

void ScsiBusDisk::read_block(std::uint32_t lba) {
  image_->read(lba, std::span(buffer_).first<AtaImage::kSectorSize>());
}

void ScsiBusDisk::write_block(std::uint32_t lba) {
  if (!image_->write(lba, std::span(buffer_).first<AtaImage::kSectorSize>())) {
    set_sense(kMediumError, kWriteFault);
  }
}

void ScsiBusDisk::start_transfer(bool write, std::uint32_t lba, std::uint32_t blocks, std::uint64_t now) {
  if (lba >= image_->sectors() || blocks > image_->sectors() - lba) {
    fail(kIllegalRequest, kBadAddress, now);
    return;
  }
  if (write && write_protected_) {
    fail(kDataProtect, kWriteProtected, now);
    return;
  }
  if (write) {
    take_blocks(lba, blocks, now, seek_time(lba));
  } else {
    send_blocks(lba, blocks, now, seek_time(lba));
  }
}

void ScsiBusDisk::inquiry(std::uint64_t now) {
  std::array<std::uint8_t, 36> data{};
  data[2] = 1; // SCSI-1
  data[3] = 1; // the common command set's reply
  data[4] = static_cast<std::uint8_t>(data.size() - 5);
  std::ranges::copy(kVendor, data.begin() + 8);
  std::ranges::copy(kProduct, data.begin() + 16);
  std::ranges::copy(kRevision, data.begin() + 32);
  if ((command()[1] >> 5) != 0) {
    data[0] = 0x7f; // no such unit
  }
  reply(data, command()[4], now);
}

void ScsiBusDisk::mode_sense(std::uint64_t now) {
  std::array<std::uint8_t, 128> data{};
  std::size_t size = 4;
  const auto put = [&](std::uint32_t value, int bytes) {
    for (int i = bytes - 1; i >= 0; --i) {
      data[size] = static_cast<std::uint8_t>(value >> (i * 8));
      ++size;
    }
  };
  data[2] = write_protected_ ? 0x80 : 0;
  data[3] = 8; // one block descriptor
  put(image_->sectors(), 4);
  put(kSectorBytes, 4);

  constexpr int kEveryPage = 0x3f;
  constexpr int kErrorRecovery = 0x01;
  constexpr int kDisconnect = 0x02;
  constexpr int kFormatPage = 0x03;
  constexpr int kGeometry = 0x04;
  constexpr int kApple = 0x30; // the maker's own page: Apple's drives name Apple in it, and its disk setup asks
  const int page = command()[2] & 0x3f;
  const auto wanted = [&](int number) { return page == number || page == kEveryPage; };
  if (wanted(kErrorRecovery)) {
    put(0x0106, 2);
    put(0, 6);
  }
  if (wanted(kDisconnect)) {
    put(0x020a, 2);
    put(0, 10);
  }
  if (wanted(kFormatPage)) {
    put(0x0316, 2);
    put(image_->heads(), 2);
    put(0, 6);
    put(image_->sectors_per_track(), 2);
    put(kSectorBytes, 2);
    put(1, 2); // the interleave
    put(0, 8);
  }
  if (wanted(kGeometry)) {
    put(0x0412, 2);
    put(image_->cylinders(), 3);
    put(image_->heads(), 1);
    put(0, 14);
  }
  if (wanted(kApple)) {
    put((kApple << 8) | static_cast<std::uint32_t>(kApplePage.size()), 2);
    std::ranges::copy(kApplePage, data.begin() + static_cast<std::ptrdiff_t>(size));
    size += kApplePage.size();
  }
  if (size == 12 && page != 0) {
    fail(kIllegalRequest, kBadField, now);
    return;
  }
  data[0] = static_cast<std::uint8_t>(size - 1);
  reply(std::span(data).first(size), command()[4], now);
}

void ScsiBusDisk::run_command(std::uint64_t now) {
  const std::uint8_t opcode = command()[0];
  if (opcode == kRequestSense) {
    request_sense(now);
    return;
  }
  set_sense(0, 0);
  if (opcode == kInquiry) {
    inquiry(now);
    return;
  }
  if ((command()[1] >> 5) != 0) {
    fail(kIllegalRequest, kNoSuchUnit, now);
    return;
  }
  switch (opcode) {
  case kTestUnitReady:
  case kRezero:
  case kFormatUnit:
  case kReassignBlocks:
  case kReserve:
  case kRelease:
  case kStartStop:
  case kSeek6:
  case kSeek10:
  case kVerify10:
    finish(now);
    break;
  case kRead6:
    start_transfer(false, lba6(), blocks6(), now);
    break;
  case kWrite6:
    start_transfer(true, lba6(), blocks6(), now);
    break;
  case kRead10:
    start_transfer(false, lba10(), blocks10(), now);
    break;
  case kWrite10:
    start_transfer(true, lba10(), blocks10(), now);
    break;
  case kModeSense:
    mode_sense(now);
    break;
  case kModeSelect:
    // the parameters are taken, and change nothing
    receive(command()[4], now);
    break;
  case kReadCapacity: {
    const std::uint32_t last = image_->sectors() - 1;
    const std::array<std::uint8_t, 8> data = {static_cast<std::uint8_t>(last >> 24),
                                              static_cast<std::uint8_t>(last >> 16),
                                              static_cast<std::uint8_t>(last >> 8),
                                              static_cast<std::uint8_t>(last),
                                              0,
                                              0,
                                              kSectorBytes >> 8,
                                              0};
    reply(data, data.size(), now);
    break;
  }
  default:
    fail(kIllegalRequest, kBadOpcode, now);
    break;
  }
}

void ScsiBusDisk::sync_state(emu::StateArchive& archive) {
  archive.section("ScsiBusDisk", 2, [&] { sync_target(archive); });
}

} // namespace vitrine::devices
