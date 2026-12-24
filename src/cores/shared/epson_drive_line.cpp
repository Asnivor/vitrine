// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/shared/epson_drive_line.h"

#include <numeric>

namespace vitrine::cores {
namespace {

constexpr std::uint8_t kStartOfHeader = 0x01;
constexpr std::uint8_t kStartOfText = 0x02;
constexpr std::uint8_t kEndOfText = 0x03;
constexpr std::uint8_t kEndOfTransmission = 0x04;
constexpr std::uint8_t kEnquiry = 0x05;
constexpr std::uint8_t kAcknowledge = 0x06;
constexpr std::uint8_t kRefuse = 0x15;

constexpr std::size_t kCall = 5;   // EOT, P1, to, from, ENQ
constexpr std::size_t kHeader = 7; // with its sum
constexpr std::size_t kRoom = 300; // more than any block has

std::uint8_t sum_of(const std::vector<std::uint8_t>& block) {
  return static_cast<std::uint8_t>(std::accumulate(block.begin(), block.end(), 0));
}

} // namespace

EpsonDriveLine::EpsonDriveLine(EpsonDrives& drives) : drives_(drives) {
  in_.reserve(kRoom);
  out_.reserve(kRoom);
  text_.reserve(kRoom);
}

void EpsonDriveLine::reset() {
  start(State::Idle);
  out_.clear();
  sent_ = 0;
  ready_ = 0;
}

void EpsonDriveLine::start(State state) {
  state_ = state;
  in_.clear();
}

void EpsonDriveLine::heard(std::uint8_t byte, std::int64_t now) {
  if (state_ != State::Text && byte == kEndOfTransmission && (state_ != State::Header || in_.empty())) {
    if (state_ == State::Turn) { // the message is whole: do it
      const auto reply = drives_.execute(function_, text_, now);
      text_.assign(reply.begin(), reply.end());
      ready_ = drives_.reply_time();
      start(State::SentHeader);
      send_header();
      return;
    }
    start(State::Idle);
  }
  switch (state_) {
    case State::Idle:
      in_.push_back(byte);
      if (byte == kEnquiry && in_.size() == kCall) {
        caller_ = in_[3];
        const bool called = in_[2] == EpsonDrives::kDevice;
        start(called ? State::Header : State::Idle);
        if (called) {
          send(kAcknowledge);
        }
      } else if (in_.size() >= kCall) {
        in_.clear();
      }
      break;
    case State::Header:
      in_.push_back(byte);
      if (in_.front() != kStartOfHeader) {
        in_.clear();
      } else if (in_.size() == kHeader) {
        take_header();
      }
      break;
    case State::Text:
      in_.push_back(byte);
      if (in_.front() != kStartOfText) {
        in_.clear();
      } else if (in_.size() == length_ + std::size_t{4}) { // its first byte and the last two, and a length less 1
        take_text();
      }
      break;
    case State::Turn: break;
    case State::SentHeader:
      if (byte == kAcknowledge) {
        start(State::SentText);
        send_text();
      } else if (byte == kRefuse) {
        send_header();
      }
      break;
    case State::SentText:
      if (byte == kAcknowledge) {
        start(State::Idle);
        send(kEndOfTransmission);
      } else if (byte == kRefuse) {
        send_text();
      }
      break;
  }
}

void EpsonDriveLine::take_header() {
  const bool good = sum_of(in_) == 0;
  if (good) {
    caller_ = in_[3];
    function_ = in_[4];
    length_ = in_[5];
  }
  start(good ? State::Text : State::Header);
  send(good ? kAcknowledge : kRefuse);
}

void EpsonDriveLine::take_text() {
  const bool good = sum_of(in_) == 0 && in_[in_.size() - 2] == kEndOfText;
  if (good) {
    text_.assign(in_.begin() + 1, in_.end() - 2);
  }
  start(good ? State::Turn : State::Text);
  send(good ? kAcknowledge : kRefuse);
}

// A block's sum makes all of it come to 0.
void EpsonDriveLine::send_summed(const std::vector<std::uint8_t>& block) {
  out_.insert(out_.end(), block.begin(), block.end());
  out_.push_back(static_cast<std::uint8_t>(-sum_of(block)));
}

void EpsonDriveLine::send_header() {
  in_ = {kStartOfHeader, 0x01, caller_, EpsonDrives::kDevice, function_, static_cast<std::uint8_t>(text_.size() - 1)};
  send_summed(in_);
  in_.clear();
}

void EpsonDriveLine::send_text() {
  in_ = {kStartOfText};
  in_.insert(in_.end(), text_.begin(), text_.end());
  in_.push_back(kEndOfText);
  send_summed(in_);
  in_.clear();
}

std::optional<std::uint8_t> EpsonDriveLine::next(std::int64_t now) {
  if (now < ready_ || sent_ >= out_.size()) {
    return std::nullopt;
  }
  const std::uint8_t byte = out_[sent_++];
  if (sent_ == out_.size()) {
    out_.clear();
    sent_ = 0;
  }
  return byte;
}

void EpsonDriveLine::sync_state(emu::StateArchive& archive) {
  archive.section("epson_drive_line", 1, [&] {
    auto state = static_cast<std::uint8_t>(state_);
    archive.sync("state", state);
    state_ = static_cast<State>(state);
    archive.sync_vector("in", in_);
    archive.sync_vector("out", out_);
    archive.sync_vector("text", text_);
    archive.sync("sent", sent_);
    archive.sync("caller", caller_);
    archive.sync("function", function_);
    archive.sync("length", length_);
    archive.sync("ready", ready_);
  });
}

} // namespace vitrine::cores
