// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/video/vector_screen/light_filter.h"
#include "common/png_reader.h"
#include "common/zip_reader.h"
#include "devices/video/screen_artwork/mame_layout.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::devices {

// What a game had printed behind its display, or on a sheet before its tube: a zip archive as MAME has them, with a
// layout file and the pictures, or a picture alone, which is stretched to the screen.
class ScreenArtwork {
public:
  // Throws std::runtime_error for a file that is neither.
  explicit ScreenArtwork(std::span<const std::uint8_t> file);

  struct Part {
    int x = 0, y = 0, width = 0, height = 0;
  };
  struct Scene {
    Picture picture;
    Part covered; // the part with the print; round it is its reflection, which a case hides
  };
  // What lies behind a screen of the game, as large as the screen is here and with nothing of it to see through:
  // where the artwork has holes, `paper` shows. Nullopt if it has nothing for that screen.
  [[nodiscard]] std::optional<Scene> behind(int screen, int width, int height, std::uint32_t paper) const;

  // The picture that the layout calls `element`, as it lies on the first screen. Without a layout it is the picture.
  // Outside it, and where the sheet is cut out, the alpha is 0.
  [[nodiscard]] std::optional<Picture> sheet(std::string_view element, int width, int height) const;

  // The names, as the archive has them, of the layouts and of every picture that the two above may take.
  [[nodiscard]] std::vector<std::string> files_used() const;

private:
  // The view that shows a screen with the least besides its background, and where that screen is in it.
  struct Chosen {
    const LayoutView* view = nullptr;
    std::size_t screen = 0;
  };
  [[nodiscard]] std::optional<Chosen> choose(int screen) const;
  [[nodiscard]] static bool is_behind(const LayoutView& view, std::size_t screen, std::size_t item);
  [[nodiscard]] std::optional<std::string> find(std::string_view file) const;
  [[nodiscard]] const Picture* picture(std::string_view file) const;
  void lay(Picture& onto, const LayoutRect& screen, const LayoutItem& item) const;

  std::unique_ptr<ZipReader> zip_;
  std::vector<std::string> names_;
  std::vector<std::string> layouts_;
  std::vector<LayoutView> views_;
  std::optional<Picture> alone_;
  mutable std::map<std::string, Picture, std::less<>> read_;
};

// A coloured sheet before a dark tube: its colours take their part out of the tube's light, and what is printed on it
// stands before it.
class ColourSheet {
public:
  // In the light of the room, `ink` per cent of the colour of what is printed on the sheet is seen, and `tint` per cent
  // of that of what the tube is seen through.
  ColourSheet(const Picture& sheet, int ink, int tint);

  [[nodiscard]] bool fits(int width, int height) const { return width_ == width && height_ == height; }
  [[nodiscard]] std::span<const LightFilter> filters() const { return filters_; }

private:
  int width_;
  int height_;
  std::vector<LightFilter> filters_;
};

} // namespace vitrine::devices
