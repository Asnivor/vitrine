// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/scsi/bus_disk/scsi_bus_disk.h"

#include <algorithm>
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

constexpr std::uint8_t kGood = 0x00;
constexpr std::uint8_t kCheckCondition = 0x02;

constexpr std::uint8_t kMediumError = 0x03;
constexpr std::uint8_t kIllegalRequest = 0x05;
constexpr std::uint8_t kDataProtect = 0x07;
constexpr std::uint8_t kWriteFault = 0x03;
constexpr std::uint8_t kBadOpcode = 0x20;
constexpr std::uint8_t kBadAddress = 0x21;
constexpr std::uint8_t kBadField = 0x24;
constexpr std::uint8_t kWriteProtected = 0x27;

constexpr std::uint32_t kSectorBytes = AtaImage::kSectorSize;

// What the drive calls itself: a Seagate ST225N, the mechanism of Apple's Hard Disk 20SC, which Apple's disk setup
// program knows.
constexpr std::string_view kVendor = "SEAGATE ";
constexpr std::string_view kProduct = "          ST225N";
constexpr std::string_view kRevision = "1.00";
// The page with which Apple's own drives say they are Apple's (as MAME nscsi/hd.cpp has it).
constexpr std::string_view kApplePage = "APPLE COMPUTER, INC   ";

std::uint32_t command_length(std::uint8_t opcode) { return opcode < 0x20 ? 6 : 10; }

} // namespace

void ScsiBusDisk::attach(AtaImage* image) {
  image_ = image;
  state_ = State::kFree;
  lines_ = {};
  head_ = 0;
}

// The head's movement and the turn of the disk, roughly: a sector that follows on is there in a couple of
// milliseconds, one nearby in ten, any other in thirty.
std::uint64_t ScsiBusDisk::seek_time(std::uint32_t lba) const {
  constexpr std::uint32_t kNear = 1024;
  constexpr std::uint32_t kThousand = 1000;
  const std::uint32_t distance = lba > head_ ? lba - head_ : head_ - lba;
  const std::uint32_t milliseconds = distance == 0 ? 2 : (distance < kNear ? 10 : 30);
  return std::uint64_t{clock_} * milliseconds / kThousand;
}

void ScsiBusDisk::enter(State state, std::uint64_t now, std::uint64_t delay) {
  state_ = state;
  position_ = 0;
  ready_time_ = now + delay;
  lines_ = {};
  lines_.busy = state != State::kFree;
  lines_.message = state == State::kMessageOut || state == State::kMessageIn;
  lines_.command = lines_.message || state == State::kCommand || state == State::kStatus;
  lines_.input = state == State::kDataIn || state == State::kStatus || state == State::kMessageIn;
}

// The byte for the initiator, with REQ or before it.
void ScsiBusDisk::present() {
  switch (state_) {
  case State::kDataIn: {
    const std::uint32_t offset = position_ % kSectorBytes;
    if (sectors_ && offset == 0) {
      image_->read(lba_ + position_ / kSectorBytes, buffer_);
      ++accesses_;
    }
    lines_.data = buffer_[offset];
    break;
  }
  case State::kStatus:
    lines_.data = status_;
    break;
  default:
    lines_.data = 0; // (a message in is always "command complete")
    break;
  }
}

void ScsiBusDisk::update(const ScsiInitiatorLines& bus, std::uint64_t now) {
  if (image_ == nullptr) {
    return;
  }
  if (bus.reset) {
    enter(State::kFree, now);
    acknowledged_ = false;
    return;
  }
  if (state_ == State::kFree) {
    if (bus.select && !bus.busy && ((bus.data >> id_) & 1) != 0) {
      enter(State::kSelected, now);
      acknowledged_ = false;
    }
    return;
  }
  if (state_ == State::kSelected) {
    if (!bus.select) {
      enter(bus.attention ? State::kMessageOut : State::kCommand, now);
      length_ = kSectorBytes;
    }
  }
  if (state_ == State::kSelected) {
    return;
  }

  if (bus.acknowledge != acknowledged_) {
    acknowledged_ = bus.acknowledge;
    if (acknowledged_ && lines_.request) {
      lines_.request = false;
      if (lines_.input) {
        byte_taken(now);
      } else {
        byte_given(bus.data, now);
      }
    }
  }
  if (!lines_.request && !acknowledged_ && now >= ready_time_ && state_ != State::kFree) {
    // the phase under way is over once its last byte has been acknowledged and ACK has gone again
    if (position_ == length_) {
      switch (state_) {
      case State::kMessageOut:
        enter(State::kCommand, now);
        length_ = kSectorBytes;
        break;
      case State::kCommand:
        run_command(now);
        break;
      case State::kDataIn:
        finish(now);
        break;
      case State::kDataOut:
        data_received(now);
        break;
      case State::kStatus:
        enter(State::kMessageIn, now);
        length_ = 1;
        break;
      default:
        enter(State::kFree, now);
        break;
      }
      if (state_ == State::kFree || now < ready_time_) {
        return;
      }
    }
    present();
    lines_.request = true;
  }
}

void ScsiBusDisk::byte_taken(std::uint64_t /*now*/) { ++position_; }

void ScsiBusDisk::byte_given(std::uint8_t value, std::uint64_t /*now*/) {
  switch (state_) {
  case State::kMessageOut:
    // an IDENTIFY or an ABORT: one byte, which nothing here depends on
    ++position_;
    length_ = position_;
    break;
  case State::kCommand:
    if (position_ == 0) {
      length_ = command_length(value);
    }
    if (position_ < command_.size()) {
      command_[position_] = value;
    }
    ++position_;
    break;
  case State::kDataOut: {
    const std::uint32_t offset = position_ % kSectorBytes;
    buffer_[offset] = value;
    ++position_;
    if (sectors_ && offset == kSectorBytes - 1) {
      ++accesses_;
      if (!image_->write(lba_ + position_ / kSectorBytes - 1, buffer_)) {
        sense_key_ = kMediumError;
        sense_code_ = kWriteFault;
      }
    }
    break;
  }
  default:
    break;
  }
}

void ScsiBusDisk::finish(std::uint64_t now) {
  if (sectors_) {
    head_ = lba_ + length_ / kSectorBytes;
  }
  status_ = kGood;
  enter(State::kStatus, now);
  length_ = 1;
}

void ScsiBusDisk::fail(std::uint8_t key, std::uint8_t code, std::uint64_t now) {
  sense_key_ = key;
  sense_code_ = code;
  status_ = kCheckCondition;
  enter(State::kStatus, now);
  length_ = 1;
}

void ScsiBusDisk::data_received(std::uint64_t now) {
  if (sectors_ && sense_key_ != 0) {
    fail(sense_key_, sense_code_, now);
  } else {
    finish(now);
  }
}

void ScsiBusDisk::reply(std::span<const std::uint8_t> bytes, std::size_t limit, std::uint64_t now) {
  const std::size_t count = std::min({bytes.size(), limit, buffer_.size()});
  sectors_ = false;
  if (count == 0) {
    finish(now);
    return;
  }
  std::copy_n(bytes.begin(), count, buffer_.begin());
  enter(State::kDataIn, now);
  length_ = static_cast<std::uint32_t>(count);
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
  sectors_ = true;
  lba_ = lba;
  if (blocks == 0) {
    finish(now);
    return;
  }
  const std::uint64_t delay = seek_time(lba);
  enter(write ? State::kDataOut : State::kDataIn, now, delay);
  length_ = blocks * kSectorBytes;
}

void ScsiBusDisk::inquiry(std::uint64_t now) {
  std::array<std::uint8_t, 36> data{};
  data[2] = 1; // SCSI-1
  data[3] = 1; // the common command set's reply
  data[4] = static_cast<std::uint8_t>(data.size() - 5);
  std::ranges::copy(kVendor, data.begin() + 8);
  std::ranges::copy(kProduct, data.begin() + 16);
  std::ranges::copy(kRevision, data.begin() + 32);
  if ((command_[1] >> 5) != 0) {
    data[0] = 0x7f; // no such unit
  }
  reply(data, command_[4], now);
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
  const int page = command_[2] & 0x3f;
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
  reply(std::span(data).first(size), command_[4], now);
}

void ScsiBusDisk::run_command(std::uint64_t now) {
  const std::uint8_t opcode = command_[0];
  const std::uint32_t lba6 =
      ((command_[1] & 0x1fu) << 16) | (static_cast<std::uint32_t>(command_[2]) << 8) | command_[3];
  const std::uint32_t lba10 = (static_cast<std::uint32_t>(command_[2]) << 24) |
                              (static_cast<std::uint32_t>(command_[3]) << 16) |
                              (static_cast<std::uint32_t>(command_[4]) << 8) | command_[5];
  const std::uint32_t blocks6 = command_[4] == 0 ? 256u : command_[4];
  const std::uint32_t blocks10 = (static_cast<std::uint32_t>(command_[7]) << 8) | command_[8];

  if (opcode == kRequestSense) {
    std::array<std::uint8_t, 18> data{};
    data[0] = 0x70;
    data[2] = sense_key_;
    data[7] = static_cast<std::uint8_t>(data.size() - 8);
    data[12] = sense_code_;
    sense_key_ = sense_code_ = 0;
    reply(data, command_[4] == 0 ? 4u : command_[4], now);
    return;
  }
  sense_key_ = sense_code_ = 0;
  sectors_ = false;
  if (opcode == kInquiry) {
    inquiry(now);
    return;
  }
  if ((command_[1] >> 5) != 0) {
    constexpr std::uint8_t kNoSuchUnit = 0x25;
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
    start_transfer(false, lba6, blocks6, now);
    break;
  case kWrite6:
    start_transfer(true, lba6, blocks6, now);
    break;
  case kRead10:
    start_transfer(false, lba10, blocks10, now);
    break;
  case kWrite10:
    start_transfer(true, lba10, blocks10, now);
    break;
  case kModeSense:
    mode_sense(now);
    break;
  case kModeSelect:
    // the parameters are taken, and change nothing
    if (command_[4] == 0) {
      finish(now);
    } else {
      enter(State::kDataOut, now);
      length_ = command_[4];
    }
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
  archive.section("ScsiBusDisk", 1, [&] {
    archive.sync("State", state_);
    archive.sync("Busy", lines_.busy);
    archive.sync("Request", lines_.request);
    archive.sync("Message", lines_.message);
    archive.sync("Command", lines_.command);
    archive.sync("Input", lines_.input);
    archive.sync("Data", lines_.data);
    archive.sync("Acknowledged", acknowledged_);
    archive.sync("ReadyTime", ready_time_);
    archive.sync_array("CommandBlock", std::span(command_));
    archive.sync_array("Buffer", std::span(buffer_));
    archive.sync("Position", position_);
    archive.sync("Length", length_);
    archive.sync("Sectors", sectors_);
    archive.sync("Lba", lba_);
    archive.sync("Head", head_);
    archive.sync("Status", status_);
    archive.sync("SenseKey", sense_key_);
    archive.sync("SenseCode", sense_code_);
  });
}

} // namespace vitrine::devices
