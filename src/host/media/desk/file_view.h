// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/preview/basic_listing.h"
#include "media/preview/picture.h"
#include "media/sound/sample.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vitrine::host {

// A file from a disk or a tape as what it is: a picture, a BASIC program, text, a sound. A file may be several.
class FileView {
public:
  enum class Kind : std::uint8_t { Picture, Listing, Text, Sound };
  struct Way {
    std::string name;
    Kind kind;
  };

  FileView(std::vector<std::uint8_t> bytes, media::FileAbout about);
  FileView(const FileView&) = delete; // the ways to see it look into its bytes
  FileView& operator=(const FileView&) = delete;

  [[nodiscard]] const std::string& name() const { return about_.name; }
  // The likeliest first; none if it is only bytes. Text is always there for one who asks.
  [[nodiscard]] const std::vector<Way>& ways() const { return ways_; }
  [[nodiscard]] bool known() const { return known_; } // the first way is what it is, not only what it may be

  // Of the way with that number. picture() throws std::runtime_error for one that is damaged.
  [[nodiscard]] std::shared_ptr<const media::Picture> picture(std::size_t way) const;
  [[nodiscard]] std::vector<std::string> lines(std::size_t way, std::size_t most) const;
  [[nodiscard]] const media::Sample* sound() const { return sample_ ? &*sample_ : nullptr; }
  [[nodiscard]] std::string about(std::size_t way) const; // "BBC BASIC, 120 lines"

  // As a file of this computer's: a PNG picture, text or a WAV sound.
  struct Saved {
    std::string kind, extension;
    std::vector<std::uint8_t> bytes;
  };
  [[nodiscard]] Saved saved(std::size_t way) const;

private:
  std::vector<std::uint8_t> bytes_;
  media::FileAbout about_;
  std::vector<media::PictureKind> pictures_; // the ways that are pictures, in the same order
  std::vector<std::size_t> picture_of_;      // for each way
  std::optional<media::Listing> listing_;
  std::optional<media::Sample> sample_;
  std::vector<Way> ways_;
  bool known_ = false;
};

// Whether the jukebox plays such a file, by its name.
[[nodiscard]] bool is_tune(const std::string& name);

} // namespace vitrine::host
