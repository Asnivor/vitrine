// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "host/media/desk/file_view.h"

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>
#include <turbojpeg.h>
#include <utility>

namespace vitrine::host {
namespace {

constexpr std::size_t kAllLines = 200'000;

media::Picture jpeg(std::span<const std::uint8_t> d) {
  const auto reader = std::unique_ptr<void, int (*)(tjhandle)>(tjInitDecompress(), tjDestroy);
  int width = 0, height = 0, sampling = 0, space = 0;
  const auto size = static_cast<unsigned long>(d.size());
  if (reader == nullptr || tjDecompressHeader3(reader.get(), d.data(), size, &width, &height, &sampling, &space) != 0 ||
      width <= 0 || height <= 0 || static_cast<std::int64_t>(width) * height > 40'000'000) {
    throw std::runtime_error("the JPEG is damaged");
  }
  media::Picture p{width, height, 1,
                   std::vector<std::uint32_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height))};
  // what it says of a damaged one is let be: the part that could be read is there
  if (tjDecompress2(reader.get(), d.data(), size, reinterpret_cast<unsigned char*>(p.rgba.data()), width, 0, height,
                    TJPF_RGBA, 0) != 0 &&
      tjGetErrorCode(reader.get()) != TJERR_WARNING) {
    throw std::runtime_error("the JPEG is damaged");
  }
  return p;
}

} // namespace

FileView::FileView(std::vector<std::uint8_t> bytes, media::FileAbout about)
    : bytes_(std::move(bytes)), about_(std::move(about)) {
  pictures_ = media::pictures(bytes_, about_);
  if (bytes_.size() > 100 && bytes_[0] == 0xFF && bytes_[1] == 0xD8 && bytes_[2] == 0xFF) {
    pictures_.insert(pictures_.begin(), {"JPEG picture", true, [this] { return jpeg(bytes_); }});
  }
  listing_ = media::list_basic(bytes_, about_);
  sample_ = media::read_sample(bytes_);
  const bool text = media::is_text(bytes_, media::characters_of(about_));
  const auto add = [&](std::string name, Kind kind, std::size_t picture = 0) {
    ways_.push_back({std::move(name), kind});
    picture_of_.push_back(picture);
  };
  std::ranges::stable_partition(pictures_, &media::PictureKind::sure);
  const bool picture = !pictures_.empty() && pictures_[0].sure;
  const auto add_pictures = [&] {
    for (std::size_t i = 0; i < pictures_.size(); ++i) {
      add(pictures_[i].name, Kind::Picture, i);
    }
  };
  if (picture) {
    add_pictures();
  }
  if (listing_) {
    add("Listing", Kind::Listing);
  }
  if (sample_) {
    add("Sound", Kind::Sound);
  }
  if (text) {
    add("Text", Kind::Text);
  }
  if (!picture) { // what may be one by its size comes after what it is for certain
    add_pictures();
  }
  if (!text) {
    add("Text", Kind::Text);
  }
  known_ = picture || listing_ || sample_ || text;
}

std::shared_ptr<const media::Picture> FileView::picture(std::size_t way) const {
  return std::make_shared<media::Picture>(pictures_.at(picture_of_.at(way)).draw());
}

std::vector<std::string> FileView::lines(std::size_t way, std::size_t most) const {
  if (ways_.at(way).kind == Kind::Listing) {
    const auto& all = listing_->lines;
    return {all.begin(), all.begin() + static_cast<std::ptrdiff_t>(std::min(most, all.size()))};
  }
  return ways_[way].kind == Kind::Text ? media::text_lines(bytes_, media::characters_of(about_), most)
                                       : std::vector<std::string>{};
}

std::string FileView::about(std::size_t way) const {
  switch (ways_.at(way).kind) {
  case Kind::Listing:
    return std::format("{}, {}{} lines{}{}", listing_->language, listing_->lines.size(),
                       listing_->more ? " or more" : "", listing_->problem.empty() ? "" : "  ·  ", listing_->problem);
  case Kind::Sound:
    return std::format("{}, {:.1f} seconds, {} samples a second", sample_->name, sample_->seconds(), sample_->rate);
  case Kind::Text:
    return std::format("Text in {} characters", media::name_of(media::characters_of(about_)));
  case Kind::Picture:
    break;
  }
  return ways_[way].name;
}

FileView::Saved FileView::saved(std::size_t way) const {
  switch (ways_.at(way).kind) {
  case Kind::Picture:
    return {"PNG picture", "png", media::png_file(*picture(way))};
  case Kind::Sound:
    return {"WAV sound", "wav", media::wav_file(sample_->samples, sample_->rate)};
  case Kind::Listing:
  case Kind::Text:
    break;
  }
  const auto all =
      ways_[way].kind == Kind::Listing ? media::list_basic(bytes_, about_, kAllLines)->lines : lines(way, kAllLines);
  Saved out{"Text", "txt", {}};
  for (const auto& line : all) {
    out.bytes.insert(out.bytes.end(), line.begin(), line.end());
    out.bytes.push_back('\n');
  }
  return out;
}

bool is_tune(const std::string& name) {
  const auto dot = name.rfind('.');
  auto extension = dot == std::string::npos ? std::string{} : name.substr(dot + 1);
  std::ranges::transform(extension, extension.begin(),
                         [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  static constexpr std::array<std::string_view, 9> kTunes = {"ay",  "sid", "vgm", "vgz", "pt3",
                                                             "pt2", "stc", "etc", "cop"};
  return std::ranges::find(kTunes, extension) != kTunes.end();
}

} // namespace vitrine::host
