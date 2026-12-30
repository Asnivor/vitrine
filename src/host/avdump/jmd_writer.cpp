// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.EmuHawk/AVOut/JMDWriter.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/avdump/writers.h"

#include <miniz.h>

#include <algorithm>
#include <deque>
#include <fstream>
#include <future>
#include <stdexcept>
#include <variant>

namespace vitrine::host {

namespace {

using Bytes = std::vector<std::uint8_t>;

void put_big_endian(Bytes& out, std::uint64_t value, int size) {
  for (int shift = 8 * (size - 1); shift >= 0; shift -= 8) {
    out.push_back(static_cast<std::uint8_t>(value >> shift));
  }
}

// A length: seven bits a byte, the highest first, bit 7 set on all but the last. (BizHawk sets it on the last alone,
// which nothing can read.)
void put_length(Bytes& out, std::uint64_t value) {
  std::uint8_t digits[10];
  int count = 0;
  do {
    digits[count] = static_cast<std::uint8_t>((value & 127) | (count > 0 ? 128 : 0));
    ++count;
    value >>= 7;
  } while (value > 0);
  while (count > 0) {
    out.push_back(digits[--count]);
  }
}

// A frame as JMD keeps it: its size, then its pixels as R, G, B, 0, gzipped.
Bytes pack_frame(const std::vector<std::uint32_t>& pixels, int width, int height, int level) {
  Bytes raw(pixels.size() * 4);
  for (std::size_t i = 0; i < pixels.size(); ++i) {
    raw[i * 4] = static_cast<std::uint8_t>(pixels[i] >> 16);
    raw[i * 4 + 1] = static_cast<std::uint8_t>(pixels[i] >> 8);
    raw[i * 4 + 2] = static_cast<std::uint8_t>(pixels[i]);
  }
  Bytes out;
  put_big_endian(out, static_cast<std::uint64_t>(width), 2);
  put_big_endian(out, static_cast<std::uint64_t>(height), 2);
  out.insert(out.end(), {0x1F, 0x8B, 8, 0, 0, 0, 0, 0, 0, 0xFF}); // the gzip header
  const auto at = out.size();

  // Of the levels 0 to 9, 0 stores and 9 compresses hardest; those between are all the fastest (BizHawk's).
  mz_stream stream{};
  if (mz_deflateInit2(&stream,
                      level == 0   ? MZ_NO_COMPRESSION
                      : level == 9 ? MZ_DEFAULT_LEVEL
                                   : MZ_BEST_SPEED,
                      MZ_DEFLATED, -MZ_DEFAULT_WINDOW_BITS, 9, MZ_DEFAULT_STRATEGY) != MZ_OK) {
    throw std::runtime_error("could not compress a frame");
  }
  out.resize(at + mz_deflateBound(&stream, static_cast<mz_ulong>(raw.size())));
  stream.next_in = raw.data();
  stream.avail_in = static_cast<unsigned int>(raw.size());
  stream.next_out = out.data() + at;
  stream.avail_out = static_cast<unsigned int>(out.size() - at);
  const int status = mz_deflate(&stream, MZ_FINISH);
  const auto packed = stream.total_out;
  mz_deflateEnd(&stream);
  if (status != MZ_STREAM_END) {
    throw std::runtime_error("could not compress a frame");
  }
  out.resize(at + packed);
  const auto crc = static_cast<std::uint32_t>(mz_crc32(MZ_CRC32_INIT, raw.data(), raw.size()));
  const auto size = static_cast<std::uint32_t>(raw.size());
  for (const auto value : {crc, size}) {
    for (int shift = 0; shift < 32; shift += 8) {
      out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
  }
  return out;
}

// JPC-rr's multidump: one file of any length, each frame with its own size, each stereo sample its own packet.
class JmdWriter final : public AvWriter {
public:
  JmdWriter(std::filesystem::path path, int compression, int threads, std::optional<DumpMovie> movie)
      : path_(std::move(path)), compression_(std::clamp(compression, 0, 9)),
        threads_(static_cast<std::size_t>(std::clamp(threads, 1, 6))), movie_(std::move(movie)) {
    if (path_.extension() != ".jmd") {
      path_ += ".jmd";
    }
  }

  void begin(const AvFormat& format) override {
    format_ = format;
    out_.open(path_, std::ios::binary | std::ios::trunc);
    if (!out_) {
      throw std::runtime_error("could not create " + path_.string());
    }
    Bytes header{0xFF, 0xFF};
    for (const char c : std::string_view("JPCRRMULTIDUMP")) {
      header.push_back(static_cast<std::uint8_t>(c));
    }
    put_big_endian(header, 3, 2); // streams, each: channel, kind, the length of its name
    for (const auto [channel, kind] : {std::pair{0, 0}, {1, 1}, {2, 5}}) { // video, PCM audio, metadata
      put_big_endian(header, static_cast<std::uint64_t>(channel), 2);
      put_big_endian(header, static_cast<std::uint64_t>(kind), 2);
      put_big_endian(header, 0, 2);
    }
    write(header);
    if (movie_) {
      write_text('G', movie_->game);
      write_text('A', movie_->authors);
      write_number('L', movie_->length_ms * 1'000'000);
      write_number('R', movie_->rerecords);
    }
  }
  [[nodiscard]] bool takes_sizes() const override { return true; }
  void resize(const AvFormat& format) override { format_ = format; }

  void frame(std::span<const std::uint32_t> pixels) override {
    waiting_.emplace_back(std::async(std::launch::async, pack_frame, std::vector(pixels.begin(), pixels.end()),
                                     format_.width, format_.height, compression_));
    ++packing_;
    while (packing_ > threads_) {
      take_next();
    }
  }
  void audio(std::span<const std::int16_t> samples) override {
    waiting_.emplace_back(std::vector(samples.begin(), samples.end()));
  }
  void finish() override {
    while (!waiting_.empty()) {
      take_next();
    }
    while (!video_.empty() || !audio_.empty()) {
      const bool sound = !audio_.empty() && (video_.empty() || audio_.front().time <= video_.front().time);
      write_front(sound ? audio_ : video_);
    }
    out_.close();
    if (!out_) {
      throw std::runtime_error("could not write all of " + path_.string());
    }
  }

private:
  struct Packet {
    std::uint8_t stream = 0;
    std::uint64_t time = 0; // nanoseconds
    Bytes data;
  };

  // The oldest frame or run of samples handed in, put in time order with the other stream.
  void take_next() {
    auto item = std::move(waiting_.front());
    waiting_.pop_front();
    if (auto* frame = std::get_if<std::future<Bytes>>(&item)) {
      --packing_;
      const auto time = nanoseconds(frames_++, format_.fps.den, format_.fps.num);
      add({0, time, frame->get()}, video_, audio_);
      return;
    }
    const auto& samples = std::get<std::vector<std::int16_t>>(item);
    for (std::size_t i = 0; i + 1 < samples.size(); i += 2) {
      Bytes data;
      put_big_endian(data, static_cast<std::uint16_t>(samples[i]), 2);
      put_big_endian(data, static_cast<std::uint16_t>(samples[i + 1]), 2);
      add({1, nanoseconds(samples_++, 1, format_.sample_rate), std::move(data)}, audio_, video_);
    }
  }
  void add(Packet packet, std::deque<Packet>& own, std::deque<Packet>& other) {
    while (!other.empty() && other.front().time <= packet.time) {
      write_front(other);
    }
    own.push_back(std::move(packet));
  }

  // count x den / num seconds, rounded down. The whole seconds are taken out first so that it can't overflow.
  static std::uint64_t nanoseconds(std::uint64_t count, std::uint64_t den, std::uint64_t num) {
    std::uint64_t whole = count / num * den;
    std::uint64_t part = count % num * den;
    whole += part / num;
    part %= num;
    std::uint64_t result = 0;
    for (int digit = 0; digit < 9; ++digit) {
      part *= 10;
      result = result * 10 + part / num;
      part %= num;
    }
    return whole * 1'000'000'000 + result;
  }

  void write_front(std::deque<Packet>& queue) {
    const auto packet = std::move(queue.front());
    queue.pop_front();
    Bytes out;
    auto gap = packet.time - time_;
    for (; gap > 0xFFFFFFFF; gap -= 0xFFFFFFFF) {
      out.insert(out.end(), 6, 0xFF); // a skip of the longest gap a packet can have
    }
    time_ = packet.time;
    put_big_endian(out, packet.stream, 2);
    put_big_endian(out, gap, 4);
    out.push_back(1); // video: compressed; audio: PCM
    put_length(out, packet.data.size());
    out.insert(out.end(), packet.data.begin(), packet.data.end());
    write(out);
  }
  void write_metadata(char kind, const Bytes& data) {
    Bytes out;
    put_big_endian(out, 2, 2);
    put_big_endian(out, 0, 4);
    out.push_back(static_cast<std::uint8_t>(kind));
    put_length(out, data.size());
    out.insert(out.end(), data.begin(), data.end());
    write(out);
  }
  void write_text(char kind, const std::string& text) { write_metadata(kind, Bytes(text.begin(), text.end())); }
  void write_number(char kind, std::uint64_t value) {
    Bytes data;
    put_big_endian(data, value, 8);
    write_metadata(kind, data);
  }
  void write(const Bytes& bytes) {
    out_.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }

  std::filesystem::path path_;
  int compression_;
  std::size_t threads_;
  std::optional<DumpMovie> movie_;
  AvFormat format_;
  std::ofstream out_;
  std::deque<std::variant<std::future<Bytes>, std::vector<std::int16_t>>> waiting_; // in the order handed in
  std::size_t packing_ = 0;                                                         // frames among them
  std::deque<Packet> video_, audio_;
  std::uint64_t frames_ = 0, samples_ = 0;
  std::uint64_t time_ = 0; // the last packet written's
};

} // namespace

std::unique_ptr<AvWriter> make_jmd_writer(const std::filesystem::path& path, int compression, int threads,
                                          const std::optional<DumpMovie>& movie) {
  return std::make_unique<JmdWriter>(path, compression, threads, movie);
}

} // namespace vitrine::host
