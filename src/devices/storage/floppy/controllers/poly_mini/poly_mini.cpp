// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/floppy/controllers/poly_mini/poly_mini.h"

#include "devices/storage/floppy/formats/disk_formats.h"

#include <algorithm>

namespace vitrine::devices {

namespace {

constexpr std::int64_t kHolesASecond = 50; // 300 turns a minute, ten sectors
constexpr std::int64_t kBytesASecond = PolyMiniDisk::kRawBytes * kHolesASecond;

// Port B
constexpr std::uint8_t kTrackZero = 0x10, kProtected = 0x20;
// Port C; its bits 0 and 1 are the strobe's
constexpr std::uint8_t kStrobeInterrupt = 0x01, kStrobeFull = 0x02, kStrobeBits = 0x03;
constexpr std::uint8_t kWrite = 0x10, kRead = 0x20, kInwards = 0x40, kStep = 0x80;
constexpr std::uint8_t kModeSet = 0x80; // of the 8255's control port: otherwise one bit of port C

// The 6852's control register 1, whose top two bits say what the data port writes
constexpr std::uint8_t kReceiverReset = 0x01, kSenderReset = 0x02;
constexpr int kControl2 = 0, kSyncCode = 2, kSendData = 3;
constexpr std::uint8_t kOneByte = 0x04; // of control register 2: ready for one byte and not two
constexpr std::uint8_t kDataThere = 0x01, kRoomToSend = 0x02;
constexpr int kFifo = 3;

// A sector on the disk: what the ROM writes. The numbers are the bytes of each part.
constexpr int kLeadZeros = 10, kSyncBytes = 2, kHeaderBytes = 2;
constexpr std::uint8_t kSyncByte = 0xE6, kSectorMark = 0x80;

} // namespace

void PolyMiniDisk::reset(std::int64_t now) {
  port_a_ = 0;
  port_b_ = 0;
  port_c_ = 0;
  strobed_ = false;
  control_ = kReceiverReset | kSenderReset;
  control2_ = 0;
  sync_ = 0;
  reading_ = false;
  writing_ = false;
  read_at_ = -1;
  last_hole_ = now;
  next_hole_ = now + clock_hz_ / kHolesASecond;
}

PolyMiniDisk::Drive* PolyMiniDisk::chosen() {
  return port_a_ >= 1 && port_a_ <= kDrives ? &drives_[port_a_ - std::size_t{1}] : nullptr;
}
PolyMiniDisk::Drive* PolyMiniDisk::turning() {
  Drive* drive = chosen();
  return drive != nullptr && drive->disk != nullptr && motors_on() ? drive : nullptr;
}

int PolyMiniDisk::byte_at(std::int64_t now) const {
  return static_cast<int>(std::min((now - last_hole_) * kBytesASecond / clock_hz_, std::int64_t{kRawBytes}));
}

void PolyMiniDisk::pass_hole() {
  last_hole_ = next_hole_;
  next_hole_ += clock_hz_ / kHolesASecond;
  sector_ = (sector_ + 1) % kSectors;
  const Drive* drive = turning();
  reading_ = drive != nullptr && (port_c_ & kRead) != 0;
  writing_ = drive != nullptr && (port_c_ & kWrite) != 0 && !drive->disk->write_protected;
  write_at_ = 0;
  searched_ = 0;
  read_at_ = -1;
  if (drive != nullptr) {
    port_b_ = static_cast<std::uint8_t>(sector_ | (drive->cylinder == 0 ? kTrackZero : 0) |
                                        (drive->disk->write_protected ? kProtected : 0));
    strobed_ = true;
  }
}

// ---- the 8255 ----
std::uint8_t PolyMiniDisk::read_port(int port) {
  switch (port) {
  case 0:
    return port_a_;
  case 1:
    strobed_ = false;
    return port_b_;
  case 2:
    return static_cast<std::uint8_t>((port_c_ & ~kStrobeBits) | (strobed_ ? kStrobeFull : 0) |
                                     (interrupt() ? kStrobeInterrupt : 0));
  default:
    return 0xFF;
  }
}
void PolyMiniDisk::write_port(int port, std::uint8_t value) {
  if (port == 0) {
    port_a_ = value;
  } else if (port == 2) {
    // port C's low half belongs to the strobe, but for the motors' line
    set_port_c(static_cast<std::uint8_t>((value & ~(kStrobeBits | kInterruptOn)) | (port_c_ & kInterruptOn)));
  } else if (port == 3 && (value & kModeSet) != 0) {
    port_a_ = 0;
    strobed_ = false;
    set_port_c(0);
  } else if (port == 3) {
    const auto bit = static_cast<std::uint8_t>(1u << (value >> 1 & 7));
    set_port_c(static_cast<std::uint8_t>((value & 1) != 0 ? port_c_ | bit : port_c_ & ~bit));
  }
}
void PolyMiniDisk::set_port_c(std::uint8_t value) {
  const bool stepped = (value & ~port_c_ & kStep) != 0;
  port_c_ = value;
  Drive* drive = chosen();
  if (stepped && drive != nullptr) {
    const int to = std::clamp(drive->cylinder + ((value & kInwards) != 0 ? 1 : -1), 0, kTracks - 1);
    drive->steps += to != drive->cylinder ? 1 : 0;
    drive->cylinder = to;
  }
}

// ---- the 6852 ----
void PolyMiniDisk::find_sync(int passed) {
  const Drive* drive = turning();
  if (drive == nullptr) {
    return;
  }
  const auto sector = drive->disk->sector(drive->cylinder, 0, sector_);
  for (; searched_ + kSyncBytes <= passed && read_at_ < 0; ++searched_) {
    const auto at = static_cast<std::size_t>(searched_);
    if (sector[at] == sync_ && sector[at + 1] == sync_) {
      read_at_ = searched_ + kSyncBytes;
    }
  }
}

std::uint8_t PolyMiniDisk::read_serial(bool data, std::int64_t now) {
  const int passed = byte_at(now);
  if (reading_ && (control_ & kReceiverReset) == 0) {
    if (read_at_ < 0) {
      find_sync(passed);
    } else if (passed - read_at_ > kFifo) { // the oldest are lost
      read_at_ = passed - kFifo;
    }
  }
  const int waiting = read_at_ >= 0 ? passed - read_at_ : 0;
  const int wanted = (control2_ & kOneByte) != 0 ? 1 : 2;
  if (!data) {
    const bool room = writing_ && (control_ & kSenderReset) == 0 && write_at_ - passed <= kFifo - wanted;
    return static_cast<std::uint8_t>((waiting >= wanted ? kDataThere : 0) | (room ? kRoomToSend : 0));
  }
  const Drive* drive = turning();
  if (waiting <= 0 || drive == nullptr) {
    return 0;
  }
  return drive->disk->sector(drive->cylinder, 0, sector_)[static_cast<std::size_t>(read_at_++)];
}

void PolyMiniDisk::write_serial(bool data, std::uint8_t value, std::int64_t now) {
  if (!data) {
    if ((value & kReceiverReset) != 0) {
      searched_ = byte_at(now);
      read_at_ = -1;
    }
    control_ = value;
    return;
  }
  switch (control_ >> 6) {
  case kControl2:
    control2_ = value;
    break;
  case kSyncCode:
    sync_ = value;
    break;
  case kSendData:
    if (Drive* drive = turning(); drive != nullptr && writing_ && (control_ & kSenderReset) == 0) {
      write_at_ = std::max(write_at_, byte_at(now));
      if (write_at_ < kRawBytes) {
        drive->disk->write_byte(drive->cylinder, 0, sector_, write_at_++, value);
      }
    }
    break;
  default: // control register 3: two sync bytes, found by the chip itself
    break;
  }
}

void PolyMiniDisk::sync_state(emu::StateArchive& archive) {
  archive.section("poly_mini", 1, [&] {
    for (Drive& drive : drives_) {
      archive.sync("cylinder", drive.cylinder);
      archive.sync("steps", drive.steps);
      if (drive.cylinder < 0 || drive.cylinder >= kTracks) {
        drive.cylinder = 0;
      }
    }
    archive.sync("port_a", port_a_);
    archive.sync("port_b", port_b_);
    archive.sync("port_c", port_c_);
    archive.sync("strobed", strobed_);
    archive.sync("last_hole", last_hole_);
    archive.sync("next_hole", next_hole_);
    archive.sync("sector", sector_);
    archive.sync("control", control_);
    archive.sync("control2", control2_);
    archive.sync("sync", sync_);
    archive.sync("reading", reading_);
    archive.sync("writing", writing_);
    archive.sync("write_at", write_at_);
    archive.sync("searched", searched_);
    archive.sync("read_at", read_at_);
    // whatever a damaged state says, these stay within a sector
    sector_ = std::clamp(sector_, 0, kSectors - 1);
    write_at_ = std::clamp(write_at_, 0, kRawBytes);
    searched_ = std::clamp(searched_, 0, kRawBytes);
    read_at_ = std::clamp(read_at_, -1, kRawBytes);
  });
}

// ---- .pm images ----
HardSectorDisk read_pm(std::span<const std::uint8_t> image) {
  constexpr std::size_t kSize = std::size_t{PolyMiniDisk::kTracks} * PolyMiniDisk::kSectors * PolyMiniDisk::kDataBytes;
  if (image.empty() || image.size() % PolyMiniDisk::kDataBytes != 0) {
    throw DiskFormatError("A PolyMorphic disk image is whole sectors of 256 bytes.");
  }
  if (image.size() > kSize) {
    throw DiskFormatError("This image has more than the 350 sectors of a Poly-8813's disk: it is for Bob Bybee's "
                          "emulator, whose drives are larger than the real ones.");
  }
  HardSectorDisk disk({PolyMiniDisk::kTracks, 1, PolyMiniDisk::kSectors, PolyMiniDisk::kRawBytes});
  for (int cylinder = 0; cylinder < PolyMiniDisk::kTracks; ++cylinder) {
    for (int sector = 0; sector < PolyMiniDisk::kSectors; ++sector) {
      const auto to = disk.sector_to_fill(cylinder, 0, sector);
      auto out = std::fill_n(to.begin(), kLeadZeros, std::uint8_t{0});
      out = std::fill_n(out, kSyncBytes, kSyncByte);
      *out++ = static_cast<std::uint8_t>(kSectorMark | sector);
      *out++ = static_cast<std::uint8_t>(cylinder);
      const auto from =
          static_cast<std::size_t>(cylinder * PolyMiniDisk::kSectors + sector) * PolyMiniDisk::kDataBytes;
      unsigned sum = 0;
      for (std::size_t at = 0; at < PolyMiniDisk::kDataBytes; ++at) {
        const std::uint8_t byte = from + at < image.size() ? image[from + at] : std::uint8_t{0};
        sum += at % 2 == 0 ? byte : byte * 0x100u;
        *out++ = byte;
      }
      *out++ = static_cast<std::uint8_t>(~sum);
      *out++ = static_cast<std::uint8_t>(~sum >> 8);
    }
  }
  disk.finish_loading();
  return disk;
}

std::vector<std::uint8_t> write_pm(const HardSectorDisk& disk) {
  std::vector<std::uint8_t> image;
  for (int cylinder = 0; cylinder < PolyMiniDisk::kTracks; ++cylinder) {
    for (int sector = 0; sector < PolyMiniDisk::kSectors; ++sector) {
      const auto raw = disk.sector(cylinder, 0, sector);
      constexpr std::array<std::uint8_t, kSyncBytes> kSyncs{kSyncByte, kSyncByte};
      const auto found = std::ranges::search(raw, kSyncs);
      const auto start = (found.empty() ? raw.size() : static_cast<std::size_t>(found.end() - raw.begin())) +
                         static_cast<std::size_t>(kHeaderBytes);
      for (std::size_t at = start; at < start + PolyMiniDisk::kDataBytes; ++at) {
        image.push_back(at < raw.size() ? raw[at] : std::uint8_t{0});
      }
    }
  }
  return image;
}

bool looks_like_pm(std::span<const std::uint8_t> bytes, std::uint64_t size) {
  // the disk's name, how many files, where the directory ends in memory (2800 to 2BFF) and the next free sector
  constexpr std::size_t kFiles = 9, kEnd = 11, kNextFree = 13, kHead = 16, kNameSize = 8;
  constexpr std::uint8_t kFirstPage = 0x28, kLastPage = 0x2B;
  constexpr int kDirectorySectors = 4;
  if (bytes.size() < kHead || size == 0 || size % PolyMiniDisk::kDataBytes != 0) {
    return false;
  }
  const bool name = std::ranges::all_of(bytes.subspan(1, kNameSize),
                                        [](std::uint8_t c) { return c == 0 || (c >= ' ' && c < 0x7F); });
  const int next = bytes[kNextFree] | bytes[kNextFree + 1] << 8;
  return name && bytes[1] != 0 && bytes[kFiles] != 0 && bytes[kEnd + 1] >= kFirstPage &&
         bytes[kEnd + 1] <= kLastPage && next >= kDirectorySectors &&
         static_cast<std::uint64_t>(next) * PolyMiniDisk::kDataBytes <= size;
}

} // namespace vitrine::devices
