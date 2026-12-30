// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Client.EmuHawk/AVOut/NutWriter.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#include "host/avdump/nut_muxer.h"
#include "host/avdump/writers.h"

#include <format>
#include <fstream>
#include <stdexcept>

namespace vitrine::host {

namespace {

// Uncompressed .nut files, "name_0000.nut" and on: a new one at each change of picture size.
class NutWriter final : public AvWriter {
public:
  explicit NutWriter(std::filesystem::path path) : path_(std::move(path)) {}

  void begin(const AvFormat& format) override { start(format); }
  [[nodiscard]] bool takes_sizes() const override { return true; }
  void resize(const AvFormat& format) override {
    end();
    ++segment_;
    start(format);
  }
  void frame(std::span<const std::uint32_t> pixels) override { muxer_->video(pixels); }
  void audio(std::span<const std::int16_t> samples) override { muxer_->audio(samples); }
  void finish() override { end(); }

private:
  void start(const AvFormat& format) {
    auto file = path_;
    file.replace_filename(std::format("{}_{:04}.nut", path_.stem().string(), segment_));
    out_.open(file, std::ios::binary | std::ios::trunc);
    if (!out_) {
      throw std::runtime_error("could not create " + file.string());
    }
    muxer_ = std::make_unique<NutMuxer>(format, [this](std::span<const std::uint8_t> bytes) {
      out_.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    });
  }
  void end() {
    muxer_->finish();
    muxer_.reset();
    out_.close();
    if (!out_) {
      throw std::runtime_error("could not write all of " + path_.string());
    }
  }

  std::filesystem::path path_;
  std::ofstream out_;
  std::unique_ptr<NutMuxer> muxer_;
  int segment_ = 0;
};

} // namespace

std::unique_ptr<AvWriter> make_nut_writer(const std::filesystem::path& path) {
  return std::make_unique<NutWriter>(path);
}

} // namespace vitrine::host
