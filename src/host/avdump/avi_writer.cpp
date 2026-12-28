// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.EmuHawk/AVOut/AviWriter.cs,
// src/BizHawk.Common/Win32/AVIWriterImports.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/avdump/avi_codec.h"
#include "host/avdump/wav_file.h"
#include "host/avdump/writers.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
// clang-format off: vfw.h needs windows.h before it
#include <windows.h>
#include <vfw.h>
// clang-format on

namespace vitrine::host {

namespace {

constexpr std::int64_t kSplitBytes = 2'000'000'000;
constexpr std::size_t kSoundBlock = 44100 * 2; // samples written at a time, both channels

void check(HRESULT result, const char* what) {
  if (FAILED(result)) {
    throw std::runtime_error(std::string("Windows could not ") + what);
  }
}

// A codec and its settings, as Video for Windows gives them. As text it is BizHawk's AviCodecToken: base64 of nine
// 32-bit numbers, then the codec's format and its parameters.
struct Codec {
  AVICOMPRESSOPTIONS options{};
  std::vector<std::uint8_t> format, parameters;

  // The options pointing at this codec's own data. BizHawk's rule holds: never free what the system puts there.
  AVICOMPRESSOPTIONS with_data() {
    auto result = options;
    result.lpFormat = format.empty() ? nullptr : format.data();
    result.cbFormat = static_cast<DWORD>(format.size());
    result.lpParms = parameters.empty() ? nullptr : parameters.data();
    result.cbParms = static_cast<DWORD>(parameters.size());
    return result;
  }
};

constexpr std::string_view kBase64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string to_base64(const std::vector<std::uint8_t>& data) {
  std::string text;
  for (std::size_t i = 0; i < data.size(); i += 3) {
    std::uint32_t bits = 0;
    for (std::size_t j = 0; j < 3; ++j) {
      bits = bits << 8 | (i + j < data.size() ? data[i + j] : 0u);
    }
    for (std::size_t j = 0; j < 4; ++j) {
      text += i + j > data.size() ? '=' : kBase64[bits >> (18 - 6 * j) & 63];
    }
  }
  return text;
}

std::vector<std::uint8_t> from_base64(std::string_view text) {
  std::vector<std::uint8_t> data;
  std::uint32_t bits = 0;
  int count = 0;
  for (const char c : text) {
    const auto digit = kBase64.find(c);
    if (digit == std::string_view::npos) {
      break;
    }
    bits = bits << 6 | static_cast<std::uint32_t>(digit);
    count += 6;
    if (count >= 8) {
      count -= 8;
      data.push_back(static_cast<std::uint8_t>(bits >> count));
    }
  }
  return data;
}

std::string codec_text(const Codec& codec) {
  const auto& o = codec.options;
  const DWORD numbers[] = {o.fccType,
                           o.fccHandler,
                           o.dwKeyFrameEvery,
                           o.dwQuality,
                           o.dwBytesPerSecond,
                           o.dwFlags,
                           static_cast<DWORD>(codec.format.size()),
                           static_cast<DWORD>(codec.parameters.size()),
                           o.dwInterleaveEvery};
  std::vector<std::uint8_t> data(sizeof numbers);
  std::memcpy(data.data(), numbers, sizeof numbers);
  data.insert(data.end(), codec.format.begin(), codec.format.end());
  data.insert(data.end(), codec.parameters.begin(), codec.parameters.end());
  return to_base64(data);
}

Codec parse_codec(const std::string& text) {
  Codec codec;
  codec.options.fccType = streamtypeVIDEO;
  codec.options.fccHandler = mmioFOURCC('D', 'I', 'B', ' '); // uncompressed
  if (text.empty()) {
    return codec;
  }
  if (text.size() <= 4) {
    const auto name = text + std::string(4 - text.size(), ' ');
    codec.options.fccHandler = mmioFOURCC(name[0], name[1], name[2], name[3]);
    codec.options.dwQuality = static_cast<DWORD>(ICQUALITY_DEFAULT);
    return codec;
  }
  const auto data = from_base64(text);
  DWORD numbers[9];
  if (data.size() < sizeof numbers) {
    throw std::runtime_error("the AVI codec setting can't be read: choose the codec again");
  }
  std::memcpy(numbers, data.data(), sizeof numbers);
  if (static_cast<std::uint64_t>(numbers[6]) + numbers[7] != data.size() - sizeof numbers) {
    throw std::runtime_error("the AVI codec setting can't be read: choose the codec again");
  }
  auto& o = codec.options;
  o.fccType = numbers[0];
  o.fccHandler = numbers[1];
  o.dwKeyFrameEvery = numbers[2];
  o.dwQuality = numbers[3];
  o.dwBytesPerSecond = numbers[4];
  o.dwFlags = numbers[5];
  o.dwInterleaveEvery = numbers[8];
  const auto format = data.begin() + sizeof numbers;
  codec.format.assign(format, format + numbers[6]);
  codec.parameters.assign(format + numbers[6], data.end());
  return codec;
}

BITMAPINFOHEADER bitmap_header(int width, int height, int bits) {
  BITMAPINFOHEADER header{};
  header.biSize = sizeof header;
  header.biWidth = width;
  header.biHeight = height;
  header.biPlanes = 1;
  header.biBitCount = static_cast<WORD>(bits);
  header.biSizeImage = static_cast<DWORD>((width * bits / 8 + 3) / 4 * 4 * height);
  return header;
}

// One .avi file: its raw video and sound streams, and the compressed video stream made from the first.
class AviFile {
public:
  AviFile(const std::filesystem::path& path, const AvFormat& format) : format_(format) {
    AVIFileInit();
    try {
      std::error_code error;
      std::filesystem::remove(path, error);
      check(AVIFileOpenW(&file_, path.c_str(), OF_CREATE | OF_WRITE, nullptr), "create the .avi file");

      const auto bitmap = bitmap_header(format.width, format.height, 24);
      AVISTREAMINFOW video{};
      video.fccType = streamtypeVIDEO;
      video.dwRate = static_cast<DWORD>(format.fps.num);
      video.dwScale = static_cast<DWORD>(format.fps.den);
      video.dwSuggestedBufferSize = bitmap.biSizeImage;
      check(AVIFileCreateStreamW(file_, &raw_video_, &video), "add the video to the .avi file");

      wave_.wFormatTag = WAVE_FORMAT_PCM;
      wave_.nChannels = emu::kAudioChannels;
      wave_.wBitsPerSample = 16;
      wave_.nBlockAlign = 2 * emu::kAudioChannels;
      wave_.nSamplesPerSec = format.sample_rate;
      wave_.nAvgBytesPerSec = format.sample_rate * wave_.nBlockAlign;
      AVISTREAMINFOW sound{};
      sound.fccType = streamtypeAUDIO;
      sound.dwQuality = static_cast<DWORD>(-1);
      sound.dwScale = wave_.nBlockAlign;
      sound.dwRate = wave_.nAvgBytesPerSec;
      sound.dwSampleSize = wave_.nBlockAlign;
      sound.dwInitialFrames = 1;
      check(AVIFileCreateStreamW(file_, &sound_, &sound), "add the sound to the .avi file");
    } catch (...) {
      release();
      throw;
    }
  }
  AviFile(const AviFile&) = delete;
  AviFile& operator=(const AviFile&) = delete;
  ~AviFile() { release(); }

  // The system's own dialog. False if it was cancelled.
  bool choose_codec(HWND window, Codec& codec) {
    auto options = codec.with_data();
    auto* list = &options;
    if (!AVISaveOptions(window, 0, 1, &raw_video_, &list)) {
      return false;
    }
    codec.options = options;
    const auto* format = static_cast<const std::uint8_t*>(options.lpFormat);
    const auto* parameters = static_cast<const std::uint8_t*>(options.lpParms);
    codec.format = format != nullptr ? std::vector(format, format + options.cbFormat) : std::vector<std::uint8_t>{};
    codec.parameters =
        parameters != nullptr ? std::vector(parameters, parameters + options.cbParms) : std::vector<std::uint8_t>{};
    return true;
  }

  void start(Codec& codec) {
    // A codec that won't take 24-bit pixels is asked again with 32-bit ones.
    for (const int bits : {24, 32}) {
      auto options = codec.with_data();
      check(AVIMakeCompressedStream(&video_, raw_video_, &options, nullptr), "start that codec");
      auto bitmap = bitmap_header(format_.width, format_.height, bits);
      if (SUCCEEDED(AVIStreamSetFormat(video_, 0, &bitmap, sizeof bitmap))) {
        bits_ = bits;
        break;
      }
      AVIStreamRelease(video_);
      video_ = nullptr;
    }
    if (video_ == nullptr) {
      throw std::runtime_error("that codec doesn't take pictures of this size");
    }
    check(AVIStreamSetFormat(sound_, 0, &wave_, sizeof wave_), "set the sound's format");
  }

  void frame(std::span<const std::uint32_t> pixels) {
    const auto width = static_cast<std::size_t>(format_.width);
    const auto bytes = static_cast<std::size_t>(bits_) / 8;
    const auto pitch = (width * bytes + 3) / 4 * 4;
    picture_.resize(pitch * static_cast<std::size_t>(format_.height));
    for (std::size_t y = 0; y < static_cast<std::size_t>(format_.height); ++y) { // the bottom row first
      const auto* source = pixels.data() + (static_cast<std::size_t>(format_.height) - 1 - y) * width;
      auto* target = picture_.data() + y * pitch;
      for (std::size_t x = 0; x < width; ++x) {
        std::memcpy(target + x * bytes, source + x, bytes);
      }
    }
    LONG written = 0;
    check(AVIStreamWrite(video_, frames_++, 1, picture_.data(), static_cast<LONG>(picture_.size()), AVIIF_KEYFRAME,
                         nullptr, &written),
          "write to the .avi file");
    bytes_ += written;
  }
  void audio(std::span<const std::int16_t> samples) {
    waiting_.insert(waiting_.end(), samples.begin(), samples.end());
    if (waiting_.size() >= kSoundBlock) {
      flush_sound();
    }
  }
  void finish() { flush_sound(); }
  [[nodiscard]] std::int64_t bytes() const { return bytes_; }

private:
  void flush_sound() {
    if (waiting_.empty()) {
      return;
    }
    const auto count = static_cast<LONG>(waiting_.size() / emu::kAudioChannels);
    LONG written = 0;
    check(AVIStreamWrite(sound_, samples_, count, waiting_.data(), static_cast<LONG>(waiting_.size() * 2), 0, nullptr,
                         &written),
          "write to the .avi file");
    samples_ += count;
    bytes_ += written;
    waiting_.clear();
  }
  void release() {
    for (auto** stream : {&video_, &sound_, &raw_video_}) {
      if (*stream != nullptr) {
        AVIStreamRelease(*stream);
        *stream = nullptr;
      }
    }
    if (file_ != nullptr) {
      AVIFileRelease(file_);
      file_ = nullptr;
    }
    AVIFileExit();
  }

  AvFormat format_;
  IAVIFile* file_ = nullptr;
  IAVIStream* raw_video_ = nullptr;
  IAVIStream* video_ = nullptr;
  IAVIStream* sound_ = nullptr;
  WAVEFORMATEX wave_{};
  int bits_ = 24;
  LONG frames_ = 0, samples_ = 0;
  std::int64_t bytes_ = 0;
  std::vector<std::uint8_t> picture_;
  std::vector<std::int16_t> waiting_;
};

// Windows' own AVI files, with any Video for Windows codec. A new file at 2 GB and at each change of picture size.
class AviWriter final : public AvWriter {
public:
  AviWriter(std::filesystem::path path, const std::string& codec)
      : path_(std::move(path)), codec_(parse_codec(codec)) {}

  void begin(const AvFormat& format) override {
    format_ = format;
    start();
  }
  [[nodiscard]] bool takes_sizes() const override { return true; }
  void resize(const AvFormat& format) override {
    format_ = format;
    split();
  }
  void frame(std::span<const std::uint32_t> pixels) override {
    if (file_->bytes() > kSplitBytes) {
      split();
    }
    file_->frame(pixels);
  }
  void audio(std::span<const std::int16_t> samples) override { file_->audio(samples); }
  void finish() override {
    file_->finish();
    file_.reset();
  }

private:
  void start() {
    file_ = std::make_unique<AviFile>(numbered_file(path_, segment_), format_);
    file_->start(codec_);
  }
  void split() {
    finish();
    ++segment_;
    start();
  }

  std::filesystem::path path_;
  Codec codec_;
  AvFormat format_;
  std::unique_ptr<AviFile> file_;
  int segment_ = 0;
};

} // namespace

std::unique_ptr<AvWriter> make_avi_writer(const std::filesystem::path& path, const std::string& codec) {
  return std::make_unique<AviWriter>(path, codec);
}

std::optional<std::string> choose_avi_codec(void* window, const std::string& current) {
  Codec codec;
  try {
    codec = parse_codec(current);
  } catch (const std::runtime_error&) {
    codec = parse_codec({}); // a setting that can't be read: start again from uncompressed
  }
  // The dialog needs a stream to ask about, so a file is made for it and thrown away.
  const auto path =
      std::filesystem::temp_directory_path() / ("vitrine-codec-" + std::to_string(GetCurrentProcessId()) + ".avi");
  bool chosen = false;
  {
    AviFile file(path, {Rational{60, 1}, 256, 256, 256, 256});
    chosen = file.choose_codec(static_cast<HWND>(window), codec);
  }
  std::error_code error;
  std::filesystem::remove(path, error);
  return chosen ? std::optional(codec_text(codec)) : std::nullopt;
}

} // namespace vitrine::host
