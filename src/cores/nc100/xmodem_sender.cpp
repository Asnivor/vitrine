// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/nc100/xmodem_sender.h"

#include <cstddef>

namespace vitrine::cores::nc100 {
namespace {

constexpr std::uint8_t kStartOfHeader = 0x01;
constexpr std::uint8_t kEndOfTransmission = 0x04;
constexpr std::uint8_t kAcknowledge = 0x06;
constexpr std::uint8_t kNotAcknowledge = 0x15;
constexpr std::uint8_t kCancel = 0x18;
constexpr std::uint8_t kPadding = 0x1A;
constexpr std::uint8_t kCrcPlease = 'C';
constexpr std::size_t kPacketRoom = 3 + 128 + 2;

} // namespace

void XmodemSender::insert(std::span<const std::uint8_t> file) {
  file_.assign(file.begin(), file.end());
  packet_.reserve(kPacketRoom);
  rewind();
}

void XmodemSender::rewind() {
  block_ = 0;
  started_ = false;
  packet_.clear();
  position_ = 0;
}

void XmodemSender::heard(std::uint8_t value) {
  if (file_.empty() || position_ < packet_.size()) {
    return;
  }
  if (value == kCancel) {
    rewind();
  } else if (value == kNotAcknowledge || value == kCrcPlease) {
    if (!started_) {
      started_ = true;
      crc_ = value == kCrcPlease;
    }
    send_block(); // the first, or the last one again
  } else if (value == kAcknowledge && started_) {
    if (static_cast<std::size_t>(block_) * kBlock >= file_.size()) {
      rewind(); // it has had the end
      return;
    }
    ++block_;
    send_block();
  }
}

std::optional<std::uint8_t> XmodemSender::next() {
  if (position_ >= packet_.size()) {
    return std::nullopt;
  }
  return packet_[position_++];
}

void XmodemSender::send_block() {
  packet_.clear();
  position_ = 0;
  const std::size_t start = static_cast<std::size_t>(block_) * kBlock;
  if (start >= file_.size()) {
    packet_.push_back(kEndOfTransmission);
    return;
  }
  const auto number = static_cast<std::uint8_t>(block_ + 1);
  packet_.push_back(kStartOfHeader);
  packet_.push_back(number);
  packet_.push_back(static_cast<std::uint8_t>(~number));
  std::uint8_t sum = 0;
  std::uint16_t crc = 0;
  for (std::size_t index = 0; index < kBlock; ++index) {
    const std::uint8_t byte = start + index < file_.size() ? file_[start + index] : kPadding;
    packet_.push_back(byte);
    sum = static_cast<std::uint8_t>(sum + byte);
    crc = static_cast<std::uint16_t>(crc ^ (byte << 8));
    for (int bit = 0; bit < 8; ++bit) {
      crc = static_cast<std::uint16_t>((crc & 0x8000) != 0 ? (crc << 1) ^ 0x1021 : crc << 1);
    }
  }
  if (crc_) {
    packet_.push_back(static_cast<std::uint8_t>(crc >> 8));
    packet_.push_back(static_cast<std::uint8_t>(crc & 0xFF));
  } else {
    packet_.push_back(sum);
  }
}

void XmodemSender::sync_state(emu::StateArchive& archive) {
  archive.section("xmodem", 1, [&] {
    archive.sync("block", block_);
    archive.sync("started", started_);
    archive.sync("crc", crc_);
    archive.sync_vector("packet", packet_);
    archive.sync("position", position_);
  });
}

} // namespace vitrine::cores::nc100
