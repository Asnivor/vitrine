// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/storage/tape/recording/tape_recording.h"

#include "devices/storage/tape/formats/tape_formats.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr int kWavBlock = 4096;
constexpr int kLongestBlock = 65536;

std::uint32_t little_endian(const std::vector<std::uint8_t>& data, std::size_t at, int bytes) {
  std::uint32_t value = 0;
  for (int byte = 0; byte < bytes; ++byte) {
    value |= static_cast<std::uint32_t>(data[at + static_cast<std::size_t>(byte)]) << (8 * byte);
  }
  return value;
}

std::int16_t to_16_bits(std::int32_t sample, int bits) {
  const std::int32_t value = bits >= 16 ? sample >> (bits - 16) : sample << (16 - bits);
  return static_cast<std::int16_t>(value);
}

} // namespace

TapeRecording::TapeRecording(std::vector<std::uint8_t> file) : file_(std::move(file)) {
  if (is_flac(file_)) {
    try {
      flac_.emplace(file_);
    } catch (const std::runtime_error& e) {
      throw TapeFormatError(e.what());
    }
    rate_ = flac_->rate();
    channels_ = flac_->channels();
    length_ = flac_->frames();
    samples_.resize(kLongestBlock);
  } else {
    read_wav_header();
    samples_.resize(kWavBlock);
  }
}

void TapeRecording::read_wav_header() {
  if (!is_wav(file_)) {
    throw TapeFormatError("a tape is a FLAC or WAV recording of both its tracks");
  }
  constexpr std::size_t kChunkHeader = 8;
  constexpr std::size_t kFormatBytes = 16;
  constexpr std::uint32_t kPcm = 1;
  constexpr std::uint32_t kExtensible = 0xFFFE;
  std::size_t at = 12;
  while (at + kChunkHeader <= file_.size()) {
    const std::string_view id(reinterpret_cast<const char*>(file_.data()) + at, 4);
    const std::size_t size = little_endian(file_, at + 4, 4);
    at += kChunkHeader;
    if (id == "fmt " && size >= kFormatBytes && at + kFormatBytes <= file_.size()) {
      const std::uint32_t format = little_endian(file_, at, 2);
      channels_ = static_cast<int>(little_endian(file_, at + 2, 2));
      rate_ = static_cast<int>(little_endian(file_, at + 4, 4));
      bits_ = static_cast<int>(little_endian(file_, at + 14, 2));
      if (format != kPcm && format != kExtensible) {
        throw TapeFormatError("only a WAV of plain samples can be read");
      }
    } else if (id == "data") {
      wav_data_ = at;
      if (channels_ < 1 || rate_ < 1 || (bits_ != 8 && bits_ != 16 && bits_ != 24)) {
        throw TapeFormatError("a WAV of 8, 16 or 24 bits is needed");
      }
      const std::size_t bytes = std::min(size, file_.size() - at);
      length_ = static_cast<std::int64_t>(bytes / static_cast<std::size_t>(channels_ * bits_ / 8));
      return;
    }
    at += size + size % 2;
  }
  throw TapeFormatError("the WAV has no sound");
}

void TapeRecording::load(std::int64_t time) {
  const int second = channels_ > 1 ? 1 : 0;
  if (flac_) {
    block_ = flac_->read(time);
    for (int index = 0; index < block_.length; ++index) {
      samples_[static_cast<std::size_t>(index)] = {to_16_bits(flac_->sample(0, index), flac_->bits()),
                                                   to_16_bits(flac_->sample(second, index), flac_->bits())};
    }
    return;
  }
  block_.first = time - time % kWavBlock;
  block_.length = static_cast<int>(std::min<std::int64_t>(kWavBlock, length_ - block_.first));
  const int bytes = bits_ / 8;
  const auto sample = [&](std::size_t at) {
    // Eight bits have their middle at 128, and the others have a sign.
    const std::uint32_t value = little_endian(file_, at, bytes) << (32 - bits_);
    return static_cast<std::int16_t>(static_cast<std::int32_t>(bits_ == 8 ? value ^ 0x80000000U : value) >> 16);
  };
  for (int index = 0; index < block_.length; ++index) {
    const std::size_t at =
        wav_data_ + static_cast<std::size_t>(block_.first + index) * static_cast<std::size_t>(channels_ * bytes);
    samples_[static_cast<std::size_t>(index)] = {sample(at), sample(at + static_cast<std::size_t>(second * bytes))};
  }
}

} // namespace vitrine::devices
