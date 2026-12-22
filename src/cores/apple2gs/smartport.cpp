// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/apple2gs/smartport.h"

#include <algorithm>
#include <string_view>

namespace vitrine::cores::apple2gs {

namespace {

// The phase lines, and what they mean on this bus.
constexpr std::uint8_t kRequest = 0x01, kEnable = 0x0A, kReset = 0x05;

// A packet: the mark, seven header bytes, the body in groups of seven with their top bits first, a checksum in two
// halves, and the end. Every byte has its top bit set.
constexpr std::uint8_t kPacketBegin = 0xC3, kPacketEnd = 0xC8;
constexpr std::size_t kHeader = 7; // destination, source, type, auxiliary type, status, odd count, groups of seven
constexpr std::uint8_t kTypeCommand = 0x80, kTypeStatus = 0x81, kTypeData = 0x82;
constexpr std::uint8_t kHost = 0x80;

constexpr std::uint8_t kOk = 0x00, kBadCommand = 0x01, kIoError = 0x27, kNoDrive = 0x28, kProtected = 0x2B,
                       kBadStatusCode = 0x21, kBadBlock = 0x2D;

constexpr std::uint64_t kBusyTime = 14'318'182 / 10;

constexpr std::size_t body_length(std::size_t odd, std::size_t groups) { return (odd != 0 ? odd + 1 : 0) + groups * 8; }

} // namespace

void SmartPortDisks::reset() {
  state_ = State::Idle;
  in_packet_ = false;
  shift_ = 0;
  for (auto& unit : units_) {
    unit.address = 0;
  }
}

SmartPortDisks::Unit* SmartPortDisks::addressed(std::uint8_t address) {
  for (auto& unit : units_) {
    if (unit.disk != nullptr && unit.address == address) {
      return &unit;
    }
  }
  return nullptr;
}

void SmartPortDisks::set_phases(std::uint8_t phases, std::uint64_t time) {
  if ((phases & 0x0F) == kReset) {
    reset();
  }
  enabled_ = (phases & kEnable) == kEnable;
  const bool request = enabled_ && (phases & kRequest) != 0;
  if (request == request_) {
    return;
  }
  request_ = request;
  if (!request) {
    request_ended(time);
    return;
  }
  if (state_ == State::Idle || state_ == State::AwaitData) {
    in_packet_ = false;
    shift_ = 0;
    if (state_ == State::Idle) {
      command_address_ = 0;
    }
    state_ = State::Receiving;
  } else if (state_ == State::Reply) {
    state_ = State::Sending;
    sending_since_ = time;
  }
}

void SmartPortDisks::request_ended(std::uint64_t time) {
  switch (state_) {
  case State::Received:
    if (command_address_ != 0) {
      run_data(time);
    } else {
      run_command(time);
    }
    break;
  case State::Receiving: // the host gave up
  case State::Sending:
    state_ = State::Idle;
    break;
  default:
    break;
  }
}

bool SmartPortDisks::acknowledge(std::uint64_t time) const {
  if (state_ == State::Received) {
    return false;
  }
  return state_ != State::Sending || time < sending_since_ + std::uint64_t{output_length_} * 8 * cell_;
}

// ---- from the host ----

void SmartPortDisks::receive_bit(bool one) {
  if (state_ != State::Receiving) {
    return;
  }
  shift_ = static_cast<std::uint8_t>((shift_ << 1) | (one ? 1 : 0));
  if (shift_ >= 0x80) {
    take_byte(shift_);
    shift_ = 0;
  }
}

void SmartPortDisks::take_byte(std::uint8_t value) {
  if (!in_packet_) {
    if (value == kPacketBegin) {
      in_packet_ = true;
      received_ = 0;
      expected_ = kHeader;
    }
    return;
  }
  packet_[received_++] = value;
  if (received_ == kHeader) {
    expected_ = static_cast<std::uint32_t>(kHeader + body_length(packet_[5] & 0x7F, packet_[6] & 0x7F) + 3);
    if (expected_ > kMaxPacket) {
      in_packet_ = false;
    }
  } else if (received_ == expected_) {
    in_packet_ = false;
    packet_received();
  }
}

void SmartPortDisks::packet_received() {
  const std::size_t odd = packet_[5] & 0x7F;
  const std::size_t groups = packet_[6] & 0x7F;
  std::uint8_t sum = 0;
  for (std::size_t i = 0; i < kHeader; ++i) {
    sum ^= packet_[i];
  }
  data_length_ = 0;
  std::size_t at = kHeader;
  const auto take = [&](std::size_t count) {
    const std::uint8_t tops = packet_[at++];
    for (std::size_t i = 0; i < count; ++i) {
      const auto byte = static_cast<std::uint8_t>((packet_[at++] & 0x7F) | ((tops << (i + 1)) & 0x80));
      sum ^= byte;
      if (data_length_ < kMaxData) {
        data_[data_length_++] = byte;
      }
    }
  };
  if (odd != 0) {
    take(odd);
  }
  for (std::size_t group = 0; group < groups; ++group) {
    take(7);
  }
  good_ = packet_[at] == (sum | 0xAA) && packet_[at + 1] == ((sum >> 1) | 0xAA) && packet_[at + 2] == kPacketEnd;

  // A packet for nobody here is another device's: the bus has none, so nothing acknowledges it. INIT's address is new.
  const bool for_us = command_address_ != 0 || addressed(packet_[0]) != nullptr || (data_[0] & 0x3F) == 5;
  if (for_us && good_) {
    state_ = State::Received;
  }
}

void SmartPortDisks::run_command(std::uint64_t time) {
  const std::uint8_t address = packet_[0];
  const std::uint8_t command = data_[0];
  if ((command & 0x3F) == 5) {
    initialise(address);
    return;
  }
  Unit* unit = addressed(address);
  if (unit == nullptr) {
    state_ = State::Idle;
    return;
  }
  // The parameters follow the command and their count, without the unit number. The extended calls (bit 6) have long
  // pointers and block numbers.
  const bool extended = (command & 0x40) != 0;
  const std::size_t at = extended ? 6 : 4;
  const std::uint32_t block = data_[at] | data_[at + 1] << 8 | static_cast<std::uint32_t>(data_[at + 2]) << 16;
  switch (command & 0x3F) {
  case 0:
    send_status(*unit, data_[at]);
    break;
  case 1:
    busy_until_ = time + kBusyTime;
    if (block >= unit->disk->blocks()) {
      reply(kTypeStatus, kBadBlock, {});
    } else {
      reply(kTypeData, kOk, unit->disk->block(block));
    }
    break;
  case 2: // write a block
  case 4: // control
    std::copy_n(data_.begin(), command_.size(), command_.begin());
    command_address_ = address;
    state_ = State::AwaitData;
    break;
  case 3: // format: the image has no format of its own to lay down
    reply(kTypeStatus, unit->disk->write_protected() ? kProtected : kOk, {});
    break;
  default:
    reply(kTypeStatus, kBadCommand, {});
    break;
  }
}

void SmartPortDisks::run_data(std::uint64_t time) {
  Unit* unit = addressed(command_address_);
  const std::uint8_t command = command_[0];
  command_address_ = 0;
  if (unit == nullptr) {
    state_ = State::Idle;
    return;
  }
  if ((command & 0x3F) == 4) {
    reply(kTypeStatus, kOk, {});
    return;
  }
  const std::size_t at = (command & 0x40) != 0 ? 6 : 4;
  const std::uint32_t block = command_[at] | command_[at + 1] << 8 | static_cast<std::uint32_t>(command_[at + 2]) << 16;
  std::uint8_t status = kOk;
  busy_until_ = time + kBusyTime;
  if (block >= unit->disk->blocks()) {
    status = kBadBlock;
  } else if (unit->disk->write_protected()) {
    status = kProtected;
  } else if (data_length_ != BlockDisk::kBlock) {
    status = kIoError;
  } else {
    unit->disk->write(block, std::span(data_).first(BlockDisk::kBlock));
  }
  reply(kTypeStatus, status, {});
}

// INIT goes down the chain: the first device without an address takes it, and says whether it is the last.
void SmartPortDisks::initialise(std::uint8_t address) {
  Unit* taker = nullptr;
  bool more = false;
  for (auto& unit : units_) {
    if (unit.disk == nullptr || unit.address != 0) {
      continue;
    }
    if (taker == nullptr) {
      taker = &unit;
    } else {
      more = true;
    }
  }
  if (taker == nullptr) {
    state_ = State::Idle;
    return;
  }
  taker->address = address;
  command_address_ = 0;
  reply(kTypeCommand, more ? 0x00 : 0x7F, {});
}

void SmartPortDisks::send_status(Unit& unit, std::uint8_t code) {
  const std::uint32_t blocks = unit.disk->blocks();
  // A block device that can be written, read and formatted, and has its disk in.
  const auto general = static_cast<std::uint8_t>(0xF8 | (unit.disk->write_protected() ? 0x04 : 0));
  std::array<std::uint8_t, 25> list{};
  list[0] = general;
  list[1] = static_cast<std::uint8_t>(blocks);
  list[2] = static_cast<std::uint8_t>(blocks >> 8);
  list[3] = static_cast<std::uint8_t>(blocks >> 16);
  if (code == 0) {
    reply(kTypeData, kOk, std::span(list).first(4));
    return;
  }
  if (code != 3) {
    reply(kTypeStatus, kBadStatusCode, {});
    return;
  }
  // The device information block: a name of sixteen characters, the kind of device and its version.
  constexpr std::string_view kName = "HARD DISK       ";
  list[4] = 9;
  std::copy(kName.begin(), kName.end(), list.begin() + 5);
  list[21] = 0x02; // a hard disk
  list[22] = 0x20; // not removable, without the extended calls
  list[23] = 0x00;
  list[24] = 0x01;
  reply(kTypeData, kOk, list);
}

// ---- to the host ----

void SmartPortDisks::reply(std::uint8_t type, std::uint8_t status, std::span<const std::uint8_t> data) {
  std::size_t at = 0;
  std::uint8_t sum = 0;
  const auto put = [&](unsigned value) { output_[at++] = static_cast<std::uint8_t>(value); };
  for (const unsigned sync : {0x3Fu, 0xCFu, 0xF3u, 0xFCu, 0xFFu}) { // five self-synchronising bytes, as their bits lie
    put(sync);
  }
  put(kPacketBegin);
  const std::size_t odd = data.size() % 7;
  const std::size_t groups = data.size() / 7;
  const std::array<unsigned, kHeader> header = {kHost,
                                                packet_[0],
                                                type,
                                                0x80u,
                                                0x80u | status,
                                                0x80u | static_cast<unsigned>(odd),
                                                0x80u | static_cast<unsigned>(groups)};
  for (const unsigned value : header) {
    put(value);
    sum = static_cast<std::uint8_t>(sum ^ value);
  }
  const auto put_group = [&](std::span<const std::uint8_t> bytes) {
    unsigned tops = 0x80;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      tops |= static_cast<unsigned>(bytes[i] & 0x80) >> (i + 1);
      sum ^= bytes[i];
    }
    put(tops);
    for (const auto byte : bytes) {
      put(byte | 0x80u);
    }
  };
  if (odd != 0) {
    put_group(data.first(odd));
  }
  for (std::size_t group = 0; group < groups; ++group) {
    put_group(data.subspan(odd + group * 7, 7));
  }
  put(sum | 0xAAu);
  put((sum >> 1) | 0xAAu);
  put(kPacketEnd);
  output_length_ = static_cast<std::uint32_t>(at);
  state_ = State::Reply;
}

bool SmartPortDisks::next_flux(std::uint64_t from, std::uint64_t to, std::uint64_t cell, std::uint64_t& at) const {
  cell_ = cell;
  if (state_ != State::Sending || to <= sending_since_) {
    return false;
  }
  const std::uint64_t bits = std::uint64_t{output_length_} * 8;
  // Bit n's transition is in the middle of its cell.
  std::uint64_t bit = from < sending_since_ + cell / 2 ? 0 : (from - sending_since_ - cell / 2) / cell + 1;
  for (; bit < bits; ++bit) {
    const std::uint64_t time = sending_since_ + bit * cell + cell / 2;
    if (time > to) {
      return false;
    }
    if (((output_[bit / 8] >> (7 - bit % 8)) & 1) != 0) {
      at = time;
      return true;
    }
  }
  return false;
}

void SmartPortDisks::sync_state(emu::StateArchive& archive) {
  archive.section("SmartPort", 1, [&] {
    for (auto& unit : units_) {
      archive.sync("Address", unit.address);
    }
    archive.sync("Enabled", enabled_);
    archive.sync("Request", request_);
    archive.sync("State", state_);
    archive.sync("Shift", shift_);
    archive.sync("InPacket", in_packet_);
    archive.sync_array("Packet", std::span(packet_));
    archive.sync("Received", received_);
    archive.sync("Expected", expected_);
    archive.sync("Good", good_);
    archive.sync_array("Data", std::span(data_));
    archive.sync("DataLength", data_length_);
    archive.sync_array("Command", std::span(command_));
    archive.sync("CommandAddress", command_address_);
    archive.sync_array("Output", std::span(output_));
    archive.sync("OutputLength", output_length_);
    archive.sync("SendingSince", sending_since_);
    archive.sync("BusyUntil", busy_until_);
    archive.sync("Cell", cell_);
    if (archive.is_reading() && (received_ >= kMaxPacket || expected_ > kMaxPacket || data_length_ > kMaxData ||
                                 output_length_ > kMaxPacket || cell_ == 0)) {
      throw emu::StateError("SmartPort state out of range");
    }
  });
}

} // namespace vitrine::cores::apple2gs
