// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/screen_artwork/screen_artwork.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr LayoutRect kWhole{0, 0, 1024, 1024};

[[nodiscard]] char plain(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c == '\\' ? '/' : c; }
[[nodiscard]] bool same_name(std::string_view one, std::string_view other) {
  return std::ranges::equal(one, other, {}, plain, plain);
}
[[nodiscard]] std::string lowered(std::string_view text) {
  std::string result(text);
  std::ranges::transform(result, result.begin(), plain);
  return result;
}

// Which pixels of a picture lie under each pixel of the screen, along one axis, and how much of each, in 1/256.
struct Share {
  std::size_t pixel = 0;
  std::uint32_t part = 0;
};
struct Shares {
  std::vector<std::vector<Share>> of; // by the screen's pixel
  std::uint64_t whole = 1;            // what a screen's pixel comes to where the picture is all under it
};
[[nodiscard]] Shares shares_of(int screen_pixels, std::int64_t screen_at, std::int64_t screen_size, int picture_pixels,
                               std::int64_t picture_at, std::int64_t picture_size) {
  constexpr std::int64_t kPart = 256;
  Shares result;
  result.of.resize(static_cast<std::size_t>(screen_pixels));
  const std::int64_t end = picture_pixels * kPart;
  // Where the edge before a pixel of the screen is in the picture
  const auto edge = [&](std::int64_t pixel) {
    const std::int64_t numerator = (screen_at - picture_at) * screen_pixels + screen_size * pixel;
    const std::int64_t divisor = picture_size * screen_pixels;
    // in two steps, so that no product is too long
    const std::int64_t whole = numerator / divisor;
    return whole * end + (numerator - whole * divisor) * end / divisor;
  };
  result.whole = static_cast<std::uint64_t>(std::max<std::int64_t>(1, edge(1) - edge(0)));
  for (int pixel = 0; pixel < screen_pixels; ++pixel) {
    std::int64_t from = std::max<std::int64_t>(0, edge(pixel));
    const std::int64_t to = std::min(end, edge(pixel + 1));
    while (from < to) {
      const std::int64_t next = std::min(to, (from / kPart + 1) * kPart);
      result.of[static_cast<std::size_t>(pixel)].push_back(
          {static_cast<std::size_t>(from / kPart), static_cast<std::uint32_t>(next - from)});
      from = next;
    }
  }
  return result;
}

[[nodiscard]] std::uint32_t part_of(std::uint32_t colour, int part) { return (colour >> (16 - 8 * part)) & 0xFF; }

// One pixel over another, both with an alpha, 255 being all.
[[nodiscard]] std::uint32_t laid(std::uint32_t under, std::uint32_t over, LayoutItem::Blend blend) {
  const std::uint32_t alpha = over >> 24;
  const std::uint32_t under_alpha = under >> 24;
  if (alpha == 0) {
    return under;
  }
  if (under_alpha == 0) {
    return over;
  }
  const std::uint32_t both = alpha * 255 + under_alpha * (255 - alpha); // in 1/255
  std::uint32_t result = (both + 127) / 255;
  for (int part = 0; part < 3; ++part) {
    const std::uint32_t below = part_of(under, part);
    std::uint32_t above = part_of(over, part);
    if (blend == LayoutItem::Blend::Multiply) {
      above = above * below / 255;
    } else if (blend == LayoutItem::Blend::Add) {
      above = std::min<std::uint32_t>(255, above + below);
    }
    result = result << 8 | (above * alpha * 255 + below * under_alpha * (255 - alpha) + both / 2) / both;
  }
  return result;
}

} // namespace

ScreenArtwork::ScreenArtwork(std::span<const std::uint8_t> file) {
  const auto bytes = std::as_bytes(file);
  if (file.size() < 4 || file[0] != 'P' || file[1] != 'K') {
    alone_ = read_png(bytes);
    return;
  }
  zip_ = std::make_unique<ZipReader>(bytes);
  names_ = zip_->names();
  for (const std::string& name : names_) {
    if (lowered(name).ends_with(".lay")) {
      layouts_.push_back(name);
    }
  }
  std::ranges::stable_sort(layouts_, {}, [](const std::string& name) { return lowered(name) != "default.lay"; });
  for (const std::string& name : layouts_) {
    const auto text = zip_->read(name);
    auto views = text ? read_mame_layout({reinterpret_cast<const char*>(text->data()), text->size()})
                      : std::vector<LayoutView>{};
    std::ranges::move(views, std::back_inserter(views_));
  }
  if (views_.empty()) { // a picture that someone has put into a zip archive
    for (const std::string& name : names_) {
      if (lowered(name).ends_with(".png")) {
        alone_ = read_png(zip_->read(name).value());
        return;
      }
    }
    throw std::runtime_error("artwork without a layout file or a picture");
  }
}

std::optional<std::string> ScreenArtwork::find(std::string_view file) const {
  const auto found = std::ranges::find_if(names_, [&](const std::string& name) { return same_name(name, file); });
  return found != names_.end() ? std::optional(*found) : std::nullopt;
}

const Picture* ScreenArtwork::picture(std::string_view file) const {
  if (const auto known = read_.find(file); known != read_.end()) {
    return &known->second;
  }
  const auto name = find(file);
  const auto bytes = name ? zip_->read(*name) : std::nullopt;
  return bytes ? &read_.emplace(file, read_png(*bytes)).first->second : nullptr;
}

// Behind a screen is what is drawn before it, or what it is multiplied with afterwards.
bool ScreenArtwork::is_behind(const LayoutView& view, std::size_t screen, std::size_t item) {
  const LayoutItem& it = view.items[item];
  const LayoutRect& place = view.items[screen].place;
  const bool meets = it.place.x < place.x + place.width && place.x < it.place.x + it.place.width &&
                     it.place.y < place.y + place.height && place.y < it.place.y + it.place.height;
  return it.screen < 0 && meets && (item < screen || it.blend == LayoutItem::Blend::Multiply);
}

std::optional<ScreenArtwork::Chosen> ScreenArtwork::choose(int screen) const {
  std::optional<Chosen> best;
  std::pair<bool, std::size_t> best_rank;
  for (const LayoutView& view : views_) {
    const auto at = std::ranges::find(view.items, screen, &LayoutItem::screen);
    if (at == view.items.end()) {
      continue;
    }
    const auto index = static_cast<std::size_t>(at - view.items.begin());
    bool any = false;
    for (std::size_t item = 0; item < view.items.size(); ++item) {
      any = any || (is_behind(view, index, item) && find(view.items[item].file));
    }
    const std::string name = lowered(view.name);
    const bool named = name.find("background") != std::string::npos && name.find("only") != std::string::npos;
    const std::pair rank(!named, view.items.size());
    if (any && (!best || rank < best_rank)) {
      best = {&view, index};
      best_rank = rank;
    }
  }
  return best;
}

// Draws the part of a picture that is under the screen.
void ScreenArtwork::lay(Picture& onto, const LayoutRect& screen, const LayoutItem& item) const {
  const Picture* from = alone_ ? &*alone_ : picture(item.file);
  if (from == nullptr) {
    return;
  }
  const Shares across = shares_of(onto.width, screen.x, screen.width, from->width, item.place.x, item.place.width);
  const Shares down = shares_of(onto.height, screen.y, screen.height, from->height, item.place.y, item.place.height);
  const std::uint64_t whole = across.whole * down.whole;
  auto pixel = onto.pixels.begin();
  for (const auto& rows : down.of) {
    for (const auto& columns : across.of) {
      std::uint64_t alpha = 0;
      std::array<std::uint64_t, 3> colour{};
      for (const Share& row : rows) {
        const std::uint32_t* line = from->pixels.data() + row.pixel * static_cast<std::size_t>(from->width);
        for (const Share& column : columns) {
          const std::uint32_t source = line[column.pixel];
          const std::uint64_t weight = std::uint64_t{row.part} * column.part * (source >> 24);
          alpha += weight;
          for (int part = 0; part < 3; ++part) {
            colour[static_cast<std::size_t>(part)] += weight * part_of(source, part);
          }
        }
      }
      if (alpha != 0) {
        std::uint32_t over = static_cast<std::uint32_t>(std::min<std::uint64_t>(255, (alpha + whole / 2) / whole) *
                                                        static_cast<std::uint64_t>(item.alpha) / 256);
        for (const std::uint64_t sum : colour) {
          over = over << 8 | static_cast<std::uint32_t>((sum + alpha / 2) / alpha);
        }
        *pixel = laid(*pixel, over, item.blend);
      }
      ++pixel;
    }
  }
}

namespace {

[[nodiscard]] LayoutRect both(const LayoutRect& a, const LayoutRect& b) {
  const auto x = std::min(a.x, b.x);
  const auto y = std::min(a.y, b.y);
  return {x, y, std::max(a.x + a.width, b.x + b.width) - x, std::max(a.y + a.height, b.y + b.height) - y};
}

// The part of a picture of the glass that `scene` covers. A print much smaller than the glass is meant to be so: all of
// it.
[[nodiscard]] ScreenArtwork::Part part_covered(const Picture& picture, const LayoutRect& glass,
                                               const LayoutRect& scene) {
  constexpr int kWidestRim = 5; // a part of the glass
  const auto inside = [](std::int64_t from, std::int64_t length, std::int64_t glass_from, std::int64_t glass_length,
                         int size) {
    int first =
        static_cast<int>((std::max<std::int64_t>(from - glass_from, 0) * size + glass_length - 1) / glass_length);
    int end = static_cast<int>(std::min<std::int64_t>(from + length - glass_from, glass_length) * size / glass_length);
    first = first > size / kWidestRim ? 0 : first;
    end = end < size - size / kWidestRim ? size : end;
    return std::pair{first, end - first};
  };
  if (glass.width <= 0 || glass.height <= 0) {
    return {0, 0, picture.width, picture.height};
  }
  const auto [x, width] = inside(scene.x, scene.width, glass.x, glass.width, picture.width);
  const auto [y, height] = inside(scene.y, scene.height, glass.y, glass.height, picture.height);
  return {x, y, width, height};
}

// Round the part with the print, the print again as in a mirror: a segment may lie a little outside it.
void mirror_round(Picture& picture, const ScreenArtwork::Part& part) {
  const auto turned = [](int at, int from, int length) {
    const int inside = at < from ? 2 * from - at : at >= from + length ? 2 * (from + length - 1) - at : at;
    return std::clamp(inside, from, from + length - 1);
  };
  const auto index = [&](int x, int y) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(x);
  };
  if (part.width <= 0 || part.height <= 0) {
    return;
  }
  for (int y = 0; y < picture.height; ++y) {
    for (int x = 0; x < picture.width; ++x) {
      const int from_x = turned(x, part.x, part.width);
      const int from_y = turned(y, part.y, part.height);
      if (from_x != x || from_y != y) {
        picture.pixels[index(x, y)] = picture.pixels[index(from_x, from_y)];
      }
    }
  }
}

} // namespace

std::optional<ScreenArtwork::Scene> ScreenArtwork::behind(int screen, int width, int height,
                                                          std::uint32_t paper) const {
  Picture result{width, height, {}};
  result.pixels.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), paper | 0xFF000000u);
  const Part all{0, 0, width, height};
  if (alone_) {
    if (screen != 0) {
      return std::nullopt;
    }
    lay(result, kWhole, {.element = {}, .file = {}, .place = kWhole});
    return Scene{std::move(result), all};
  }
  const auto chosen = choose(screen);
  if (!chosen) {
    return std::nullopt;
  }
  const auto& items = chosen->view->items;
  const LayoutRect& glass = items[chosen->screen].place;
  std::optional<LayoutRect> scene; // what the layers cover together
  for (std::size_t item = 0; item < items.size(); ++item) {
    if (is_behind(*chosen->view, chosen->screen, item)) {
      LayoutItem layer = items[item];
      layer.blend = item > chosen->screen ? LayoutItem::Blend::Over : layer.blend; // it is the screen that multiplies
      lay(result, glass, layer);
      scene = scene ? both(*scene, layer.place) : layer.place;
    }
  }
  const Part covered = scene ? part_covered(result, glass, *scene) : all;
  mirror_round(result, covered);
  return Scene{std::move(result), covered};
}

std::optional<Picture> ScreenArtwork::sheet(std::string_view element, int width, int height) const {
  Picture result{width, height, {}};
  result.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
  if (alone_) {
    lay(result, kWhole, {.element = {}, .file = {}, .place = kWhole});
    return result;
  }
  for (const LayoutView& view : views_) {
    const auto screen = std::ranges::find(view.items, 0, &LayoutItem::screen);
    const auto item = std::ranges::find_if(
        view.items, [&](const LayoutItem& one) { return one.screen < 0 && same_name(one.element, element); });
    if (screen != view.items.end() && item != view.items.end() && find(item->file)) {
      LayoutItem layer = *item;
      layer.blend = LayoutItem::Blend::Over;
      lay(result, screen->place, layer);
      return result;
    }
  }
  return std::nullopt;
}

std::vector<std::string> ScreenArtwork::files_used() const {
  std::vector<std::string> result = layouts_;
  const auto add = [&](std::string_view file) {
    if (const auto name = find(file); name && std::ranges::find(result, *name) == result.end()) {
      result.push_back(*name);
    }
  };
  for (int screen = 0; const auto chosen = choose(screen); ++screen) {
    for (std::size_t item = 0; item < chosen->view->items.size(); ++item) {
      if (is_behind(*chosen->view, chosen->screen, item)) {
        add(chosen->view->items[item].file);
      }
    }
  }
  // Sheets: each view has its own, multiplied with the screen
  for (const LayoutView& view : views_) {
    const auto screen = std::ranges::find(view.items, 0, &LayoutItem::screen);
    for (auto item = screen; item != view.items.end(); ++item) {
      if (item->screen < 0 && item->blend == LayoutItem::Blend::Multiply) {
        add(item->file);
      }
    }
  }
  return layouts_.empty() ? names_ : result;
}

ColourSheet::ColourSheet(const Picture& sheet, int ink, int tint) : width_(sheet.width), height_(sheet.height) {
  filters_.reserve(sheet.pixels.size());
  for (const std::uint32_t dot : sheet.pixels) {
    LightFilter& filter = filters_.emplace_back();
    const int alpha = static_cast<int>(dot >> 24);
    if (alpha == 0) {
      continue;
    }
    // A sheet that is half seen through or more is stained through and through; what is less so is ink, which keeps
    // the light back. The edge of a stain is soft.
    const int stain = std::min(255, alpha * 8);
    const int inked = alpha < 128 ? 0 : std::min(255, (alpha - 128) * 2 + 1);
    const int seen = (tint * (255 - inked) + ink * inked) / 255;
    for (int part = 0; part < 3; ++part) {
      const int colour = static_cast<int>(part_of(dot, part));
      // The room's light goes through the stain twice and the tube's once: the share of light that passes is the root
      // of what the colour says. As a picture's numbers are about the roots of light, that is the number itself. A
      // little of every colour passes through the palest and the darkest stain.
      constexpr int kAlways = 20;
      const int passes = kAlways + colour * (256 - kAlways) / 255;
      const int kept = 256 - stain * (256 - passes) / 255;
      filter.through[static_cast<std::size_t>(part)] = static_cast<std::uint16_t>(kept * (255 - inked) / 255);
      filter.own[static_cast<std::size_t>(part)] =
          static_cast<std::uint8_t>(std::min(255, colour * stain / 255 * seen / 100));
    }
  }
}

} // namespace vitrine::devices
