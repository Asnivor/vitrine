// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/amiga/sdmac.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace vitrine::cores::amiga {

namespace {

constexpr std::size_t kBlock = devices::ScsiMedium::kBlock;

// ---- the rigid disk block (Commodore's devices/hardblocks.h) ----

void put_long(std::span<std::uint8_t> block, std::size_t index, std::uint32_t value) {
  for (std::size_t byte = 0; byte < 4; ++byte) {
    block[index * 4 + byte] = static_cast<std::uint8_t>(value >> (24 - 8 * byte));
  }
}

std::uint32_t get_long(std::span<const std::uint8_t> block, std::size_t index) {
  std::uint32_t value = 0;
  for (std::size_t byte = 0; byte < 4; ++byte) {
    value = value << 8 | block[index * 4 + byte];
  }
  return value;
}

void put_text(std::span<std::uint8_t> block, std::size_t offset, std::string_view text) {
  std::ranges::copy(text, block.begin() + static_cast<std::ptrdiff_t>(offset));
}

// The longwords of a block's structure sum to zero; its checksum is longword 2.
void put_checksum(std::span<std::uint8_t> block, std::size_t longs) {
  std::uint32_t sum = 0;
  for (std::size_t index = 0; index < longs; ++index) {
    sum += get_long(block, index);
  }
  put_long(block, 2, 0u - sum);
}

constexpr std::uint32_t kRigidDisk = 0x5244534B; // "RDSK"
constexpr std::uint32_t kPartition = 0x50415254; // "PART"
constexpr std::uint32_t kNoBlock = 0xFFFFFFFF;   // the end of a list
constexpr std::size_t kBlockLongs = 64;          // both structures' size
constexpr std::uint32_t kPartitionBlock = 1;
constexpr int kRigidDiskSearch = 16; // it is in one of the first 16 blocks (RDB_LOCATION_LIMIT)

// ---- the Super DMAC's registers, by longword ----

enum Register : std::uint32_t {
  kWordCount = 0x04,
  kControl = 0x08,
  kAddress = 0x0C,
  kStartDma = 0x10,
  kFlush = 0x14,
  kClearInterrupts = 0x18,
  kInterruptStatus = 0x1C,
  kStopDma = 0x3C,
  kControllerAddress = 0x40, // SASR on byte 1, SCMD on byte 3
  kController = 0x44,        // the same chip again: SCMD on byte 3
  kControllerAddress2 = 0x48,
};

// CONTR
constexpr std::uint8_t kCountEnable = 0x20;     // TCEN
constexpr std::uint8_t kPeripheralReset = 0x10; // PREST
constexpr std::uint8_t kInterruptEnable = 0x04; // INTENA
constexpr std::uint8_t kToScsi = 0x02;          // DMADIR

constexpr int kBusCycle = 5; // processor clocks for each longword the DMAC takes the bus for (Ramsey's cycle)

constexpr std::int64_t kAccessClocks = Sdmac::kClockHz / 250; // 4 ms to a block, with the drive's cache
constexpr std::int64_t kByteClocks = 7;                       // some 2 MB/s, asynchronous

} // namespace

// ---- the disks ----

ScsiHardDisk::ScsiHardDisk(devices::ImageStore image, int number) : image_(std::move(image)) {
  std::array<std::uint8_t, kBlock> block{};
  for (int index = 0; index < kRigidDiskSearch; ++index) {
    image_.read(static_cast<std::uint64_t>(index) * kBlock, block);
    if (get_long(block, 0) == kRigidDisk) {
      return;
    }
  }
  describe_partition(number);
}

std::vector<std::uint8_t> ScsiHardDisk::whole(std::vector<std::uint8_t> image) {
  constexpr std::uint64_t kMostAdded = 512u << 20;
  for (std::size_t offset = 0; offset < kRigidDiskSearch * kBlock && offset + kBlock <= image.size();
       offset += kBlock) {
    const auto block = std::span<const std::uint8_t>(image).subspan(offset, kBlock);
    if (get_long(block, 0) != kRigidDisk) {
      continue;
    }
    // cylinders, blocks in a track, heads; a damaged block's sizes are not to be believed
    const std::uint64_t track = std::uint64_t{get_long(block, 17)} * std::min(get_long(block, 18), 256u);
    const std::uint64_t cylinders = get_long(block, 16);
    if (track <= 65536 && cylinders <= 0xFFFFFF) {
      const std::uint64_t size = track * cylinders * kBlock;
      if (size > image.size() && size - image.size() <= kMostAdded) {
        image.resize(static_cast<std::size_t>(size));
      }
    }
    break;
  }
  return image;
}

void ScsiHardDisk::describe_partition(int number) {
  std::array<std::uint8_t, kBlock> first{};
  image_.read(0, first);
  const auto partition_blocks = static_cast<std::uint32_t>(image_.size() / kBlock);
  // Cylinders of a whole track of 32 blocks if the partition is made of them; else of a block each, so that none of it
  // is lost (the file system finds its root block from the partition's length).
  const std::uint32_t sectors = partition_blocks % kHeaderBlocks == 0 ? kHeaderBlocks : 1;
  const std::uint32_t low_cylinder = kHeaderBlocks / sectors;
  const std::uint32_t cylinders = low_cylinder + partition_blocks / sectors;

  header_.assign(kHeaderBlocks * kBlock, 0);
  const auto rigid = std::span(header_).first(kBlock);
  put_long(rigid, 0, kRigidDisk);
  put_long(rigid, 1, kBlockLongs);
  put_long(rigid, 3, 7);        // the host's SCSI ID
  put_long(rigid, 4, kBlock);   // bytes in a block
  put_long(rigid, 5, 0);        // flags: others may follow this disk
  put_long(rigid, 6, kNoBlock); // no bad blocks
  put_long(rigid, 7, kPartitionBlock);
  put_long(rigid, 8, kNoBlock); // no file systems: Kickstart's own
  put_long(rigid, 9, kNoBlock); // no drive initialisation
  for (std::size_t index = 10; index < 16; ++index) {
    put_long(rigid, index, kNoBlock); // reserved
  }
  put_long(rigid, 16, cylinders);
  put_long(rigid, 17, sectors);
  put_long(rigid, 18, 1);         // heads
  put_long(rigid, 19, 1);         // interleave
  put_long(rigid, 20, cylinders); // the parking cylinder
  put_long(rigid, 24, cylinders); // write precompensation: none
  put_long(rigid, 25, cylinders); // reduced write current: none
  put_long(rigid, 26, 3);         // step rate
  put_long(rigid, 32, 0);         // the rigid disk blocks, first
  put_long(rigid, 33, kHeaderBlocks - 1);
  put_long(rigid, 34, low_cylinder); // the partitionable cylinders
  put_long(rigid, 35, cylinders - 1);
  put_long(rigid, 36, sectors);         // blocks in a cylinder
  put_long(rigid, 37, 0);               // no automatic parking
  put_long(rigid, 38, kPartitionBlock); // the highest block used
  put_text(rigid, 160, "VITRINE ");
  put_text(rigid, 168, "HARDFILE        ");
  put_text(rigid, 184, "1.0 ");
  put_checksum(rigid, kBlockLongs);

  const auto partition = std::span(header_).subspan(kPartitionBlock * kBlock, kBlock);
  put_long(partition, 0, kPartition);
  put_long(partition, 1, kBlockLongs);
  put_long(partition, 3, 7);
  put_long(partition, 4, kNoBlock); // no more partitions
  put_long(partition, 5, 1);        // bootable
  partition[36] = 3;                // the name, a BCPL string
  put_text(partition, 37, "DH");
  partition[39] = static_cast<std::uint8_t>('0' + number);
  constexpr std::size_t kEnvironment = 32;           // the DosEnvec
  put_long(partition, kEnvironment + 0, 16);         // entries after this one
  put_long(partition, kEnvironment + 1, kBlock / 4); // longwords in a block
  put_long(partition, kEnvironment + 3, 1);          // surfaces
  put_long(partition, kEnvironment + 4, 1);          // sectors in a block
  put_long(partition, kEnvironment + 5, sectors);    // blocks in a track
  put_long(partition, kEnvironment + 6, 2);          // reserved blocks
  put_long(partition, kEnvironment + 9, low_cylinder);
  put_long(partition, kEnvironment + 10, cylinders - 1);
  put_long(partition, kEnvironment + 11, 30);                                  // buffers
  put_long(partition, kEnvironment + 12, 0);                                   // any memory
  put_long(partition, kEnvironment + 13, 0x00FFFFFF);                          // the longest transfer
  put_long(partition, kEnvironment + 14, 0x7FFFFFFE);                          // address mask
  put_long(partition, kEnvironment + 15, static_cast<std::uint32_t>(-number)); // the first drive boots first
  const std::uint32_t dos_type = get_long(first, 0);
  constexpr std::uint32_t kDos = 0x444F5300; // "DOS\0"; an unformatted partition gets the fast file system
  put_long(partition, kEnvironment + 16, dos_type == 0 ? kDos | 1 : dos_type);
  put_checksum(partition, kBlockLongs);
}

std::uint32_t ScsiHardDisk::blocks() const {
  return static_cast<std::uint32_t>(std::min<std::uint64_t>((header_.size() + image_.size()) / kBlock, UINT32_MAX));
}

void ScsiHardDisk::read_block(std::uint32_t block, std::span<std::uint8_t, kBlock> data) {
  const std::uint64_t offset = std::uint64_t{block} * kBlock;
  if (offset < header_.size()) {
    std::ranges::copy(std::span(header_).subspan(static_cast<std::size_t>(offset), kBlock), data.begin());
    return;
  }
  image_.read(offset - header_.size(), data);
}

void ScsiHardDisk::write_block(std::uint32_t block, std::span<const std::uint8_t, kBlock> data) {
  const std::uint64_t offset = std::uint64_t{block} * kBlock;
  if (offset < header_.size()) {
    return; // the made-up header isn't in the image
  }
  if (offset - header_.size() + kBlock <= image_.size()) {
    image_.write(offset - header_.size(), data);
  }
}

// ---- the chip ----

Sdmac::Sdmac(Bus bus, bool cdrom) : bus_(bus), chain_(kAccessClocks, kByteClocks, kClockHz), controller_(chain_) {
  if (cdrom) {
    chain_.set_cdrom(kCdromId);
  }
}

void Sdmac::reset(std::int64_t clock) {
  controller_.reset(clock);
  control_ = 0;
  word_count_ = 0;
  address_ = 0;
  dma_ = false;
  end_of_count_ = false;
  odd_byte_ = false;
  stolen_bytes_ = 0;
}

std::uint8_t Sdmac::interrupt_status() const {
  std::uint8_t status = 0x01; // FE_FLG: bytes go straight to memory here, so the FIFO is always empty
  if (controller_.irq()) {
    status |= 0x40; // INTS
  }
  if (end_of_count_) {
    status |= 0x20; // E_INT
  }
  if ((status & 0x60) != 0) {
    status |= 0x80; // INT_F
    if ((control_ & kInterruptEnable) != 0) {
      status |= 0x10; // INT_P
    }
  }
  return status;
}

void Sdmac::strobe(std::uint32_t reg, std::int64_t clock) {
  switch (reg) {
  case kStartDma:
    dma_ = true;
    dma_start_ = clock;
    run_to(clock);
    break;
  case kStopDma:
    dma_ = false;
    break;
  case kClearInterrupts:
    end_of_count_ = false;
    break;
  default:
    break; // FLUSH: nothing waits in the FIFO
  }
}

void Sdmac::write_control(std::uint8_t value, std::int64_t clock) {
  if ((value & kPeripheralReset) != 0 && (control_ & kPeripheralReset) == 0) {
    controller_.reset(clock); // and the SCSI bus with it
    dma_ = false;
  }
  control_ = value;
}

std::uint8_t Sdmac::read8(std::uint32_t address, std::int64_t clock) {
  run_to(clock);
  const std::uint32_t reg = address & 0xFC;
  const std::uint32_t lane = address & 3;
  const auto byte_of = [&](std::uint32_t value) { return static_cast<std::uint8_t>(value >> (24 - 8 * lane)); };
  switch (reg) {
  case kWordCount:
    return byte_of(word_count_);
  case kControl:
    return byte_of(control_ | (dma_ ? 0x100u : 0u)); // DMAENA
  case kAddress:
    return byte_of(address_);
  case kInterruptStatus:
    return byte_of(interrupt_status());
  case kStartDma:
  case kFlush:
  case kClearInterrupts:
  case kStopDma:
    strobe(reg, clock);
    return 0;
  case kControllerAddress:
  case kController:
  case kControllerAddress2:
    if (lane == 3) {
      return reg == kControllerAddress2 ? controller_.auxiliary_status() : controller_.read(clock);
    }
    return lane == 1 ? controller_.auxiliary_status() : 0;
  default:
    return 0;
  }
}

void Sdmac::write8(std::uint32_t address, std::uint8_t value, std::int64_t clock) {
  run_to(clock);
  const std::uint32_t reg = address & 0xFC;
  const std::uint32_t lane = address & 3;
  const auto put = [&](std::uint32_t& target) {
    const int shift = static_cast<int>(24 - 8 * lane);
    target = (target & ~(0xFFu << shift)) | static_cast<std::uint32_t>(value) << shift;
  };
  switch (reg) {
  case kWordCount:
    put(word_count_);
    break;
  case kControl:
    if (lane == 3) {
      write_control(value, clock);
    }
    break;
  case kAddress:
    put(address_);
    address_ &= ~1u; // an even word
    break;
  case kStartDma:
  case kFlush:
  case kClearInterrupts:
  case kStopDma:
    strobe(reg, clock);
    break;
  case kControllerAddress:
  case kController:
  case kControllerAddress2:
    if (lane == 3 && reg != kControllerAddress2) {
      controller_.write(value, clock);
    } else if (lane == 1 || lane == 3) {
      controller_.write_address(value);
    }
    break;
  default:
    break;
  }
  run_to(clock);
}

std::uint16_t Sdmac::read16(std::uint32_t address, std::int64_t clock) {
  const std::uint8_t high = read8(address, clock);
  return static_cast<std::uint16_t>(high << 8 | read8(address + 1, clock));
}

void Sdmac::write16(std::uint32_t address, std::uint16_t value, std::int64_t clock) {
  write8(address, static_cast<std::uint8_t>(value >> 8), clock);
  write8(address + 1, static_cast<std::uint8_t>(value), clock);
}

void Sdmac::run_to(std::int64_t clock) {
  controller_.run_to(clock);
  // Each byte moves when the controller offers it, or when the DMA started if that was later; the controller then goes
  // on from there.
  while (dma_ && controller_.data_request() && controller_.data_in() == ((control_ & kToScsi) == 0)) {
    move_byte(std::max(controller_.request_clock(), dma_start_));
    controller_.run_to(clock);
  }
}

void Sdmac::move_byte(std::int64_t clock) {
  if (controller_.data_in()) {
    bus_.write8(bus_.context, address_, controller_.dma_read(clock));
  } else {
    controller_.dma_write(bus_.read8(bus_.context, address_), clock);
  }
  ++address_;
  if (++stolen_bytes_ == 4) {
    stolen_bytes_ = 0;
    bus_.stall(bus_.context, kBusCycle);
  }
  odd_byte_ = !odd_byte_;
  if (!odd_byte_ && (control_ & kCountEnable) != 0 && word_count_ != 0 && --word_count_ == 0) {
    end_of_count_ = true;
    dma_ = false;
  }
}

// ---- the drives ----

void Sdmac::attach(int unit, devices::ImageStore image) {
  auto& disk = disks_[static_cast<std::size_t>(unit)];
  disk = std::make_unique<ScsiHardDisk>(std::move(image), unit);
  chain_.set_disk(kDiskIds[static_cast<std::size_t>(unit)], disk.get());
}

void Sdmac::detach(int unit) {
  chain_.set_disk(kDiskIds[static_cast<std::size_t>(unit)], nullptr);
  disks_[static_cast<std::size_t>(unit)].reset();
}

void Sdmac::insert_cd(std::shared_ptr<const devices::optical::CdImage> disc) {
  disc_ = std::move(disc);
  chain_.cdrom().drive().set_disc(disc_.get());
}

void Sdmac::mix_audio(std::span<std::int16_t> out) {
  if (!chain_.has_cdrom()) {
    return;
  }
  constexpr std::uint32_t kDiscRate = 44'100;
  constexpr std::uint32_t kOutputRate = 48'000;
  for (std::size_t index = 0; index + 1 < out.size(); index += 2) {
    audio_phase_ += kDiscRate;
    if (audio_phase_ >= kOutputRate) {
      audio_phase_ -= kOutputRate;
      previous_ = next_;
      next_ = chain_.cdrom().drive().next_sample();
    }
    for (std::size_t channel = 0; channel < 2; ++channel) {
      const auto place = static_cast<std::int64_t>(audio_phase_);
      const std::int64_t value = (previous_[channel] * (kOutputRate - place) + next_[channel] * place) / kOutputRate;
      // half scale, beside Paula's channels, as the CDTV's and the CD32's CD audio is
      const std::int64_t mixed = out[index + channel] + value / 2;
      out[index + channel] = static_cast<std::int16_t>(std::clamp<std::int64_t>(mixed, INT16_MIN, INT16_MAX));
    }
  }
}

void Sdmac::sync_state(emu::StateArchive& archive) {
  archive.section("sdmac", 1, [&] {
    archive.sync("control", control_);
    archive.sync("word_count", word_count_);
    archive.sync("address", address_);
    archive.sync("dma", dma_);
    archive.sync("dma_start", dma_start_);
    archive.sync("end_of_count", end_of_count_);
    archive.sync("odd_byte", odd_byte_);
    archive.sync("stolen_bytes", stolen_bytes_);
    archive.sync_array("cd_previous", std::span(previous_));
    archive.sync_array("cd_next", std::span(next_));
    archive.sync("cd_phase", audio_phase_);
    controller_.sync_state(archive);
    chain_.sync_state(archive);
    // What the machine has written to each disk; the image itself is the media queue's.
    for (auto& disk : disks_) {
      if (disk) {
        disk->image().sync_writes(archive);
      }
    }
  });
}

} // namespace vitrine::cores::amiga
