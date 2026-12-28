// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.EmuHawk/AVOut/NutMuxer.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/avdump/nut_muxer.h"

#include <array>
#include <numeric>
#include <string_view>

namespace vitrine::host {

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::uint64_t kMainStart = 0x4E4D7A561F5F04AD;
constexpr std::uint64_t kStreamStart = 0x4E5311405BF2F9DB;
constexpr std::uint64_t kSyncpointStart = 0x4E4BE4ADEECA4569;

void put_variable(Bytes& out, std::uint64_t value) {
  std::array<std::uint8_t, 10> digits{};
  std::size_t count = 0;
  do {
    digits[count] = static_cast<std::uint8_t>((value & 127) | (count > 0 ? 128 : 0));
    ++count;
    value >>= 7;
  } while (value > 0);
  while (count > 0) {
    out.push_back(digits[--count]);
  }
}

void put_big_endian(Bytes& out, std::uint64_t value, int size) {
  for (int shift = 8 * (size - 1); shift >= 0; shift -= 8) {
    out.push_back(static_cast<std::uint8_t>(value >> shift));
  }
}

void put_string(Bytes& out, std::string_view text) {
  put_variable(out, text.size());
  out.insert(out.end(), text.begin(), text.end());
}

// NUT's CRC-32: polynomial 0x04C11DB7, most significant bit first, from 0, not inverted.
std::uint32_t checksum(std::span<const std::uint8_t> bytes) {
  static constexpr std::array<std::uint32_t, 16> kTable = {
      0x00000000, 0x04C11DB7, 0x09823B6E, 0x0D4326D9, 0x130476DC, 0x17C56B6B, 0x1A864DB2, 0x1E475005,
      0x2608EDB8, 0x22C9F00F, 0x2F8AD6D6, 0x2B4BCB61, 0x350C9B64, 0x31CD86D3, 0x3C8EA00A, 0x384FBDBD,
  };
  std::uint32_t crc = 0;
  for (const auto byte : bytes) {
    crc ^= static_cast<std::uint32_t>(byte) << 24;
    crc = (crc << 4) ^ kTable[crc >> 28];
    crc = (crc << 4) ^ kTable[crc >> 28];
  }
  return crc;
}

// A header packet: start code, length, the data and its checksum.
void put_header(Bytes& out, std::uint64_t start_code, const Bytes& data) {
  Bytes header;
  put_big_endian(header, start_code, 8);
  put_variable(header, data.size() + 4);
  if (data.size() > 4092) {
    put_big_endian(header, checksum(header), 4);
  }
  out.insert(out.end(), header.begin(), header.end());
  out.insert(out.end(), data.begin(), data.end());
  put_big_endian(out, checksum(data), 4);
}

} // namespace

NutMuxer::NutMuxer(const AvFormat& format, Sink sink) : sink_(std::move(sink)), sample_rate_(format.sample_rate) {
  const auto divisor = std::gcd(format.fps.num, format.fps.den); // NUT's time bases must be in lowest terms
  fps_ = Rational(format.fps.num / divisor, format.fps.den / divisor);
  write_headers(format);
}

void NutMuxer::write_headers(const AvFormat& format) {
  constexpr std::string_view kFileId{"nut/multimedia container\0", 25};
  Bytes out(kFileId.begin(), kFileId.end());

  Bytes main;
  put_variable(main, 3);     // version
  put_variable(main, 2);     // streams
  put_variable(main, 65536); // max_distance
  put_variable(main, 2);     // time bases: a frame, a sample
  put_variable(main, static_cast<std::uint64_t>(fps_.den));
  put_variable(main, static_cast<std::uint64_t>(fps_.num));
  put_variable(main, 1);
  put_variable(main, sample_rate_);
  for (int code = 0; code < 255; ++code) { // every frame code "coded": the flags are with each frame ('N' is skipped)
    put_variable(main, 1 << 12);
    put_variable(main, 0);
  }
  put_variable(main, 0); // header_count_minus1
  put_variable(main, 0); // main_flags
  put_header(out, kMainStart, main);

  Bytes video;
  put_variable(video, 0); // stream_id
  put_variable(video, 0); // video
  put_string(video, "BGRA");
  put_variable(video, 0); // time base
  put_variable(video, 8); // msb_pts_shift
  put_variable(video, 1); // max_pts_distance
  put_variable(video, 0); // decode_delay
  put_variable(video, 1); // fixed frame rate
  put_string(video, {});  // codec_specific_data
  put_variable(video, static_cast<std::uint64_t>(format.width));
  put_variable(video, static_cast<std::uint64_t>(format.height));
  // The pixels' shape, which BizHawk leaves at 1:1: with it the video plays at the machine's own aspect.
  auto across = static_cast<std::uint64_t>(format.virtual_width) * static_cast<std::uint64_t>(format.height);
  auto down = static_cast<std::uint64_t>(format.virtual_height) * static_cast<std::uint64_t>(format.width);
  if (across == 0 || down == 0) {
    across = down = 1;
  }
  const auto shape = std::gcd(across, down);
  put_variable(video, across / shape);
  put_variable(video, down / shape);
  put_variable(video, 18); // full-range Rec. 709
  put_header(out, kStreamStart, video);

  Bytes audio;
  put_variable(audio, 1);                                     // stream_id
  put_variable(audio, 1);                                     // audio
  put_string(audio, std::string_view{"\x01\x00\x00\x00", 4}); // PCM
  put_variable(audio, 1);
  put_variable(audio, 8);
  put_variable(audio, sample_rate_);
  put_variable(audio, 0);
  put_variable(audio, 0);
  put_string(audio, {});
  put_variable(audio, sample_rate_);
  put_variable(audio, 1);
  put_variable(audio, emu::kAudioChannels);
  put_header(out, kStreamStart, audio);
  sink_(out);
}

NutMuxer::Packet NutMuxer::make_packet(std::span<const std::uint8_t> payload, std::uint64_t pts, int stream) {
  Packet packet;
  packet.pts = pts;
  auto& out = packet.bytes;
  out.reserve(payload.size() + 64);
  Bytes sync;
  put_variable(sync, pts * 2 + static_cast<std::uint64_t>(stream)); // global_key_pts
  put_variable(sync, 1);                                            // back_ptr_div16 (nominal, as BizHawk's)
  put_header(out, kSyncpointStart, sync);

  constexpr int kKey = 1 << 0, kEnd = 1 << 1, kCodedPts = 1 << 3, kStreamId = 1 << 4, kSize = 1 << 5,
                kChecksum = 1 << 6;
  Bytes header{0}; // the frame code
  put_variable(header, static_cast<std::uint64_t>(kKey | kCodedPts | kStreamId | kSize | kChecksum |
                                                  (payload.empty() ? kEnd : 0)));
  put_variable(header, static_cast<std::uint64_t>(stream));
  put_variable(header, pts + 256); // a full timestamp: 1 << msb_pts_shift added
  put_variable(header, payload.size());
  out.insert(out.end(), header.begin(), header.end());
  put_big_endian(out, checksum(header), 4);
  out.insert(out.end(), payload.begin(), payload.end());
  return packet;
}

bool NutMuxer::video_first(const Packet& video, const Packet& audio) const {
  // video.pts x den / num <= audio.pts / rate, without the division: whole seconds first, so it can't overflow
  const auto num = static_cast<std::uint64_t>(fps_.num);
  const auto den = static_cast<std::uint64_t>(fps_.den);
  const auto left_whole = video.pts / num * den + video.pts % num * den / num;
  const auto left_part = video.pts % num * den % num;
  const auto right_whole = audio.pts / sample_rate_;
  const auto right_part = audio.pts % sample_rate_;
  return left_whole != right_whole ? left_whole < right_whole : left_part * sample_rate_ <= right_part * num;
}

void NutMuxer::queue_video(std::span<const std::uint8_t> payload) {
  video_.push_back(make_packet(payload, video_pts_++, 0));
  while (!audio_.empty() && !video_first(video_.back(), audio_.front())) {
    sink_(audio_.front().bytes);
    audio_.pop_front();
  }
}

void NutMuxer::queue_audio(std::span<const std::uint8_t> payload, std::size_t frames) {
  audio_.push_back(make_packet(payload, audio_pts_, 1));
  audio_pts_ += frames;
  while (!video_.empty() && video_first(video_.front(), audio_.back())) {
    sink_(video_.front().bytes);
    video_.pop_front();
  }
}

void NutMuxer::video(std::span<const std::uint32_t> pixels) {
  if (!pixels.empty()) { // an empty packet ends the track
    queue_video({reinterpret_cast<const std::uint8_t*>(pixels.data()), pixels.size_bytes()});
  }
}

void NutMuxer::audio(std::span<const std::int16_t> samples) {
  if (!samples.empty()) {
    queue_audio({reinterpret_cast<const std::uint8_t*>(samples.data()), samples.size_bytes()},
                samples.size() / emu::kAudioChannels);
  }
}

void NutMuxer::finish() {
  queue_video({});
  queue_audio({}, 0);
  while (!video_.empty() || !audio_.empty()) {
    const bool video = !video_.empty() && (audio_.empty() || video_first(video_.front(), audio_.front()));
    auto& queue = video ? video_ : audio_;
    sink_(queue.front().bytes);
    queue.pop_front();
  }
}

} // namespace vitrine::host
