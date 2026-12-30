// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.EmuHawk/AVOut/GifWriter.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/avdump/writers.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <numeric>
#include <stdexcept>
#include <unordered_map>

namespace vitrine::host {

namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kColors = 256;

struct IndexedPicture {
  std::array<std::uint32_t, kColors> palette{};
  Bytes pixels;
};

// The picture in at most 256 colours: its own where it has no more (most machines), otherwise by median cut: the
// colours are split at the middle of the widest channel until there are 256 groups, each shown as its average.
IndexedPicture index_picture(std::span<const std::uint32_t> pixels) {
  struct Color {
    std::uint32_t rgb = 0;
    std::uint32_t count = 0;
  };
  std::unordered_map<std::uint32_t, std::uint32_t> places;
  std::vector<Color> colors;
  std::vector<std::uint32_t> color_of(pixels.size());
  std::uint32_t last_rgb = ~0u;
  std::uint32_t last_place = 0;
  for (std::size_t i = 0; i < pixels.size(); ++i) {
    const auto rgb = pixels[i] & 0xFFFFFF;
    if (rgb != last_rgb) {
      const auto [it, added] = places.try_emplace(rgb, static_cast<std::uint32_t>(colors.size()));
      if (added) {
        colors.push_back({rgb, 0});
      }
      last_rgb = rgb;
      last_place = it->second;
    }
    ++colors[last_place].count;
    color_of[i] = last_place;
  }

  std::vector<std::uint32_t> order(colors.size());
  std::iota(order.begin(), order.end(), 0u);
  struct Box {
    std::size_t begin = 0, end = 0;
    int shift = 0; // of the widest channel
    std::uint32_t spread = 0;
  };
  const auto measure = [&](std::size_t begin, std::size_t end) {
    Box box{begin, end, 0, 0};
    for (const int shift : {0, 8, 16}) {
      std::uint32_t low = 255;
      std::uint32_t high = 0;
      for (auto i = begin; i < end; ++i) {
        const auto level = colors[order[i]].rgb >> shift & 0xFF;
        low = std::min(low, level);
        high = std::max(high, level);
      }
      if (high - low > box.spread) {
        box.spread = high - low;
        box.shift = shift;
      }
    }
    return box;
  };
  std::vector<Box> boxes{measure(0, order.size())};
  while (boxes.size() < std::min(kColors, colors.size())) {
    // the widest group with more than one colour
    const auto widest =
        std::max_element(boxes.begin(), boxes.end(), [](const Box& a, const Box& b) { return a.spread < b.spread; });
    const Box box = *widest;
    std::sort(order.begin() + static_cast<std::ptrdiff_t>(box.begin),
              order.begin() + static_cast<std::ptrdiff_t>(box.end), [&](std::uint32_t a, std::uint32_t b) {
                const auto left = colors[a].rgb >> box.shift & 0xFF;
                const auto right = colors[b].rgb >> box.shift & 0xFF;
                return left != right ? left < right : colors[a].rgb < colors[b].rgb;
              });
    std::uint64_t total = 0;
    for (auto i = box.begin; i < box.end; ++i) {
      total += colors[order[i]].count;
    }
    std::uint64_t before = 0;
    auto middle = box.begin;
    do {
      before += colors[order[middle++]].count;
    } while (middle < box.end - 1 && before * 2 < total);
    *widest = measure(box.begin, middle);
    boxes.push_back(measure(middle, box.end));
  }

  IndexedPicture result;
  std::vector<std::uint8_t> index_of(colors.size());
  for (std::size_t b = 0; b < boxes.size(); ++b) {
    std::uint64_t red = 0;
    std::uint64_t green = 0;
    std::uint64_t blue = 0;
    std::uint64_t count = 0;
    for (auto i = boxes[b].begin; i < boxes[b].end; ++i) {
      const auto& color = colors[order[i]];
      red += static_cast<std::uint64_t>(color.rgb >> 16 & 0xFF) * color.count;
      green += static_cast<std::uint64_t>(color.rgb >> 8 & 0xFF) * color.count;
      blue += static_cast<std::uint64_t>(color.rgb & 0xFF) * color.count;
      count += color.count;
      index_of[order[i]] = static_cast<std::uint8_t>(b);
    }
    if (count > 0) {
      result.palette[b] = static_cast<std::uint32_t>((red + count / 2) / count << 16 |
                                                     (green + count / 2) / count << 8 | (blue + count / 2) / count);
    }
  }
  result.pixels.resize(pixels.size());
  std::transform(color_of.begin(), color_of.end(), result.pixels.begin(),
                 [&](std::uint32_t place) { return index_of[place]; });
  return result;
}

void put_little_endian(Bytes& out, int value) {
  out.push_back(static_cast<std::uint8_t>(value));
  out.push_back(static_cast<std::uint8_t>(value >> 8));
}

// GIF's LZW with 8-bit pixels: codes of 9 to 12 bits, lowest bit first, in blocks of up to 255 bytes.
void put_compressed(Bytes& out, const Bytes& pixels) {
  constexpr int kClear = 256;
  constexpr int kEnd = 257;
  constexpr int kMaxCode = 4095;
  Bytes packed;
  std::uint32_t bits = 0;
  int bit_count = 0;
  int code_size = 9;
  const auto put_code = [&](int code) {
    bits |= static_cast<std::uint32_t>(code) << bit_count;
    for (bit_count += code_size; bit_count >= 8; bit_count -= 8) {
      packed.push_back(static_cast<std::uint8_t>(bits));
      bits >>= 8;
    }
  };
  std::vector<std::int16_t> next((kMaxCode + 1) * 256, -1); // [code][pixel]: the code for that string and that pixel
  int last_code = kEnd;
  put_code(kClear);
  int prefix = pixels.front();
  for (std::size_t i = 1; i < pixels.size(); ++i) {
    const auto pixel = pixels[i];
    auto& entry = next[static_cast<std::size_t>(prefix) * 256 + pixel];
    if (entry >= 0) {
      prefix = entry;
      continue;
    }
    put_code(prefix);
    if (last_code == kMaxCode) {
      put_code(kClear);
      std::fill(next.begin(), next.end(), std::int16_t{-1});
      last_code = kEnd;
      code_size = 9;
    } else {
      entry = static_cast<std::int16_t>(++last_code);
      if (last_code == 1 << code_size) { // the decoder is one code behind
        ++code_size;
      }
    }
    prefix = pixel;
  }
  put_code(prefix);
  if (last_code < kMaxCode && last_code + 1 == 1 << code_size) { // the decoder makes one more code from that
    ++code_size;
  }
  put_code(kEnd);
  if (bit_count > 0) {
    packed.push_back(static_cast<std::uint8_t>(bits));
  }
  out.push_back(8); // the smallest code's bits, less one
  for (std::size_t at = 0; at < packed.size(); at += 255) {
    const auto size = std::min<std::size_t>(255, packed.size() - at);
    out.push_back(static_cast<std::uint8_t>(size));
    out.insert(out.end(), packed.begin() + static_cast<std::ptrdiff_t>(at),
               packed.begin() + static_cast<std::ptrdiff_t>(at + size));
  }
  out.push_back(0);
}

// An animated GIF that loops, each frame with its own 256 colours. No sound.
class GifWriter final : public AvWriter {
public:
  GifWriter(std::filesystem::path path, int frameskip, int delay)
      : path_(std::move(path)), frameskip_(std::clamp(frameskip, 0, 999)), delay_(std::clamp(delay, -1, 100)),
        skipped_(frameskip_) {}

  void begin(const AvFormat& format) override {
    format_ = format;
    if (delay_ < 0) {
      const auto wait = format.fps.den * 100 * static_cast<std::uint64_t>(frameskip_ + 1);
      delay_ = static_cast<int>((wait + format.fps.num / 2) / format.fps.num);
    }
    out_.open(path_, std::ios::binary | std::ios::trunc);
    if (!out_) {
      throw std::runtime_error("could not create " + path_.string());
    }
    Bytes header{'G', 'I', 'F', '8', '9', 'a'};
    put_little_endian(header, format.width);
    put_little_endian(header, format.height);
    header.insert(header.end(), {0x70, 0, 0});     // no colours shared by the frames
    header.insert(header.end(), {0x21, 0xFF, 11}); // loop for ever
    for (const char c : std::string_view("NETSCAPE2.0")) {
      header.push_back(static_cast<std::uint8_t>(c));
    }
    header.insert(header.end(), {3, 1, 0, 0, 0});
    write(header);
  }
  [[nodiscard]] bool takes_sizes() const override { return true; }
  void resize(const AvFormat& format) override { format_ = format; }

  void frame(std::span<const std::uint32_t> pixels) override {
    if (skipped_ < frameskip_) {
      ++skipped_;
      return;
    }
    skipped_ = 0;
    const auto picture = index_picture(pixels);
    Bytes out{0x21, 0xF9, 4, 0};
    put_little_endian(out, delay_);
    out.insert(out.end(), {0, 0, 0x2C, 0, 0, 0, 0});
    put_little_endian(out, format_.width);
    put_little_endian(out, format_.height);
    out.push_back(0x87); // 256 colours of its own
    for (const auto rgb : picture.palette) {
      out.insert(out.end(), {static_cast<std::uint8_t>(rgb >> 16), static_cast<std::uint8_t>(rgb >> 8),
                             static_cast<std::uint8_t>(rgb)});
    }
    put_compressed(out, picture.pixels);
    write(out);
  }
  void audio(std::span<const std::int16_t>) override {}
  void finish() override {
    out_.put(0x3B);
    out_.close();
    if (!out_) {
      throw std::runtime_error("could not write all of " + path_.string());
    }
  }

private:
  void write(const Bytes& bytes) {
    out_.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }

  std::filesystem::path path_;
  int frameskip_;
  int delay_; // hundredths of a second
  int skipped_;
  AvFormat format_;
  std::ofstream out_;
};

} // namespace

std::unique_ptr<AvWriter> make_gif_writer(const std::filesystem::path& path, int frameskip, int delay) {
  return std::make_unique<GifWriter>(path, frameskip, delay);
}

} // namespace vitrine::host
