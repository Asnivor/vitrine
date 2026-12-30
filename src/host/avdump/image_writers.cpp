// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.EmuHawk/AVOut/ImageSequenceWriter.cs, SynclessRecorder.cs,
// SynclessRecordingTools.cs Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/avdump/wav_file.h"
#include "host/avdump/writers.h"
#include "host/state/codec.h"

#include <miniz.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <turbojpeg.h>

namespace vitrine::host {

namespace {

void write_file(const std::filesystem::path& path, const void* data, std::size_t size) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
  if (!out) {
    throw std::runtime_error("could not write " + path.string());
  }
}

emu::VideoView view_of(std::span<const std::uint32_t> pixels, const AvFormat& format) {
  return {pixels.data(), format.width, format.height, format.width, format.width, format.height};
}

void write_png(const std::filesystem::path& path, const emu::VideoView& picture) {
  const auto png = encode_png(picture);
  write_file(path, png.data(), png.size());
}

void write_jpeg(const std::filesystem::path& path, const emu::VideoView& picture) {
  constexpr int kQuality = 75; // .NET's default, which BizHawk uses
  const auto compressor = std::unique_ptr<void, int (*)(tjhandle)>(tjInitCompress(), tjDestroy);
  unsigned char* data = nullptr;
  unsigned long size = 0;
  const int status =
      tjCompress2(compressor.get(), reinterpret_cast<const unsigned char*>(picture.pixels), picture.width,
                  picture.pitch * 4, picture.height, TJPF_BGRX, &data, &size, TJSAMP_420, kQuality, 0);
  const auto owner = std::unique_ptr<unsigned char, void (*)(unsigned char*)>(data, tjFree);
  if (status != 0) {
    throw std::runtime_error("could not encode " + path.string());
  }
  write_file(path, data, size);
}

// name_0.png, name_1.png...: PNG or JPG by the extension. No sound.
class ImageSequenceWriter final : public AvWriter {
public:
  explicit ImageSequenceWriter(std::filesystem::path path) : path_(std::move(path)) {
    auto extension = path_.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    jpeg_ = extension == ".jpg";
    if (!jpeg_ && extension != ".png") {
      throw std::runtime_error("an image sequence is .png or .jpg files");
    }
  }
  void begin(const AvFormat& format) override { format_ = format; }
  [[nodiscard]] bool takes_sizes() const override { return true; }
  void resize(const AvFormat& format) override { format_ = format; }
  void frame(std::span<const std::uint32_t> pixels) override {
    auto file = path_;
    file.replace_filename(std::format("{}_{}{}", path_.stem().string(), index_++, path_.extension().string()));
    (jpeg_ ? write_jpeg : write_png)(file, view_of(pixels, format_));
  }
  void audio(std::span<const std::int16_t>) override {}
  void finish() override {}

private:
  std::filesystem::path path_;
  bool jpeg_ = false;
  AvFormat format_;
  std::uint64_t index_ = 0;
};

// The recording's name without ".syncless.txt".
std::string syncless_name(const std::filesystem::path& project) {
  auto name = project.filename().string();
  constexpr std::string_view kExtension = ".syncless.txt";
  return name.ends_with(kExtension) ? name.substr(0, name.size() - kExtension.size()) : project.stem().string();
}

// A PNG and a WAV for each frame, named by its number, in a folder beside a small text file that names the folder.
class SynclessWriter final : public AvWriter {
public:
  explicit SynclessWriter(std::filesystem::path path) : project_(std::move(path)) {}

  void begin(const AvFormat& format) override {
    format_ = format;
    const auto folder = syncless_name(project_) + "_frames";
    frames_ = project_.parent_path() / folder;
    std::filesystem::create_directories(frames_);
    // The frame rate is Vitrine's addition: BizHawk exports at 60 whatever the machine, and skips the line.
    const auto text = std::format("version=1\nframesdir={}\nfps={}/{}\nsize={}x{}\n", folder, format.fps.num,
                                  format.fps.den, format.virtual_width, format.virtual_height);
    write_file(project_, text.data(), text.size());
  }
  [[nodiscard]] bool takes_sizes() const override { return true; }
  void resize(const AvFormat& format) override { format_ = format; }
  void set_frame(std::uint64_t number) override { number_ = number; }
  void frame(std::span<const std::uint32_t> pixels) override {
    write_png(frames_ / (std::to_string(number_) + ".png"), view_of(pixels, format_));
  }
  void audio(std::span<const std::int16_t> samples) override {
    WavFile wav;
    wav.open(frames_ / (std::to_string(number_) + ".wav"), format_.sample_rate);
    wav.write(samples);
    wav.close();
  }
  void finish() override {}

private:
  std::filesystem::path project_, frames_;
  AvFormat format_;
  std::uint64_t number_ = 0;
};

using Bytes = std::vector<std::uint8_t>;

Bytes read_file(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("could not open " + path.string());
  }
  return Bytes(std::istreambuf_iterator<char>(in), {});
}

struct Picture {
  int width = 0, height = 0;
  std::vector<std::uint32_t> pixels;
};

// Reads an 8-bit RGB or RGBA PNG that isn't interlaced: what Vitrine's and BizHawk's syncless recordings hold.
Picture read_png(const std::filesystem::path& path) {
  const auto file = read_file(path);
  const auto bad = [&] { return std::runtime_error("could not read " + path.string()); };
  const auto big_endian = [&](std::size_t at) {
    return static_cast<std::uint32_t>(file[at]) << 24 | static_cast<std::uint32_t>(file[at + 1]) << 16 |
           static_cast<std::uint32_t>(file[at + 2]) << 8 | file[at + 3];
  };
  constexpr std::array<std::uint8_t, 8> kSignature{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  if (file.size() < 33 || !std::equal(kSignature.begin(), kSignature.end(), file.begin())) {
    throw bad();
  }
  Picture picture;
  std::size_t channels = 0;
  Bytes packed;
  for (std::size_t at = 8; at + 12 <= file.size();) {
    const std::size_t size = big_endian(at);
    if (size > file.size() - at - 12) {
      throw bad();
    }
    const auto* data = file.data() + at + 8;
    if (std::memcmp(file.data() + at + 4, "IHDR", 4) == 0 && size == 13) {
      const auto width = big_endian(at + 8);
      const auto height = big_endian(at + 12);
      channels = data[9] == 2 ? 3 : data[9] == 6 ? 4 : 0;
      if (width == 0 || height == 0 || width > 16384 || height > 16384 || data[8] != 8 || channels == 0 ||
          data[12] != 0) {
        throw bad();
      }
      picture.width = static_cast<int>(width);
      picture.height = static_cast<int>(height);
    } else if (std::memcmp(file.data() + at + 4, "IDAT", 4) == 0) {
      packed.insert(packed.end(), data, data + size);
    }
    at += size + 12;
  }
  if (channels == 0) {
    throw bad();
  }
  const auto stride = static_cast<std::size_t>(picture.width) * channels;
  Bytes raw((stride + 1) * static_cast<std::size_t>(picture.height));
  auto raw_size = static_cast<mz_ulong>(raw.size());
  if (mz_uncompress(raw.data(), &raw_size, packed.data(), static_cast<mz_ulong>(packed.size())) != MZ_OK ||
      raw_size != raw.size()) {
    throw bad();
  }
  picture.pixels.reserve(static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height));
  Bytes above(stride);
  Bytes row(stride);
  for (std::size_t y = 0; y < static_cast<std::size_t>(picture.height); ++y) {
    const auto* line = raw.data() + y * (stride + 1);
    for (std::size_t i = 0; i < stride; ++i) {
      const int left = i >= channels ? row[i - channels] : 0;
      const int up = above[i];
      const int corner = i >= channels ? above[i - channels] : 0;
      int guess = 0;
      switch (line[0]) {
      case 0:
        break;
      case 1:
        guess = left;
        break;
      case 2:
        guess = up;
        break;
      case 3:
        guess = (left + up) / 2;
        break;
      case 4: {
        const int from_left = std::abs(up - corner);
        const int from_up = std::abs(left - corner);
        const int from_corner = std::abs(left + up - 2 * corner);
        guess = from_left <= from_up && from_left <= from_corner ? left : from_up <= from_corner ? up : corner;
        break;
      }
      default:
        throw bad();
      }
      row[i] = static_cast<std::uint8_t>(line[i + 1] + guess);
    }
    for (std::size_t i = 0; i < stride; i += channels) {
      picture.pixels.push_back(0xFF000000u | static_cast<std::uint32_t>(row[i]) << 16 |
                               static_cast<std::uint32_t>(row[i + 1]) << 8 | row[i + 2]);
    }
    std::swap(above, row);
  }
  return picture;
}

template <typename Number>
bool parse_pair(std::string_view text, char separator, Number& first, Number& second) {
  const auto at = text.find(separator);
  if (at == std::string_view::npos) {
    return false;
  }
  const auto parse = [](std::string_view part, Number& number) {
    const auto [end, error] = std::from_chars(part.data(), part.data() + part.size(), number);
    return error == std::errc{} && end == part.data() + part.size() && number > 0;
  };
  return parse(text.substr(0, at), first) && parse(text.substr(at + 1), second);
}

} // namespace

std::unique_ptr<AvWriter> make_image_sequence_writer(const std::filesystem::path& path) {
  return std::make_unique<ImageSequenceWriter>(path);
}

std::unique_ptr<AvWriter> make_syncless_writer(const std::filesystem::path& path) {
  return std::make_unique<SynclessWriter>(path);
}

std::uint64_t export_syncless(const std::filesystem::path& project, const DumpSettings& settings,
                              const std::filesystem::path& path, const std::string& ffmpeg) {
  std::ifstream in(project);
  if (!in) {
    throw std::runtime_error("could not open " + project.string());
  }
  std::string folder;
  std::uint64_t fps_num = 60; // a BizHawk recording doesn't say: its tool takes 60 frames a second
  std::uint64_t fps_den = 1;
  int shown_width = 0;
  int shown_height = 0;
  for (std::string line; std::getline(in, line);) {
    if (line.ends_with('\r')) {
      line.pop_back();
    }
    const std::string_view text = line;
    if (text.starts_with("framesdir=")) {
      folder = text.substr(10);
    } else if (text.starts_with("fps=")) {
      if (!parse_pair(text.substr(4), '/', fps_num, fps_den)) {
        throw std::runtime_error("the frame rate in " + project.string() + " is not a fraction");
      }
    } else if (text.starts_with("size=")) {
      parse_pair(text.substr(5), 'x', shown_width, shown_height);
    }
  }
  const auto frames = project.parent_path() / folder;
  const auto file = [&](std::uint64_t number, const char* extension) {
    return frames / (std::to_string(number) + extension);
  };
  // The first frame recorded: BizHawk's tool starts at 1, and a recording can start anywhere.
  std::optional<std::uint64_t> number;
  std::error_code error;
  for (const auto& entry : std::filesystem::directory_iterator(frames, error)) {
    const auto name = entry.path().stem().string();
    std::uint64_t n = 0;
    const auto [end, bad] = std::from_chars(name.data(), name.data() + name.size(), n);
    if (entry.path().extension() == ".png" && bad == std::errc{} && end == name.data() + name.size() &&
        std::filesystem::exists(file(n, ".wav"))) {
      number = std::min(n, number.value_or(n));
    }
  }
  if (!number) {
    throw std::runtime_error("there are no frames in " + frames.string());
  }

  AvDumper dumper(make_dump_writer(settings, path, ffmpeg), settings.dumper_options());
  for (; std::filesystem::exists(file(*number, ".png")) && std::filesystem::exists(file(*number, ".wav")); ++*number) {
    const auto picture = read_png(file(*number, ".png"));
    const auto wav = read_file(file(*number, ".wav"));
    constexpr std::size_t kHeader = 44;
    std::vector<std::int16_t> samples(wav.size() > kHeader ? (wav.size() - kHeader) / 2 : 0);
    if (!samples.empty()) {
      std::memcpy(samples.data(), wav.data() + kHeader, samples.size() * 2);
    }
    const auto rate = wav.size() >= 28 ? static_cast<std::uint32_t>(wav[24] | wav[25] << 8 | wav[26] << 16) : 0u;
    const bool sized = shown_width > 0 && shown_height > 0;
    dumper.add({picture.pixels.data(), picture.width, picture.height, picture.width,
                sized ? shown_width : picture.width, sized ? shown_height : picture.height},
               emu::AudioView{samples}, Rational{fps_num, fps_den}, *number, rate != 0 ? rate : emu::kAudioSampleRate);
  }
  dumper.finish();
  return dumper.frames_written();
}

} // namespace vitrine::host
