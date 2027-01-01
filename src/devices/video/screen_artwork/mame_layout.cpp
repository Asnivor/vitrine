// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/screen_artwork/mame_layout.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <map>
#include <stdexcept>
#include <utility>

namespace vitrine::devices {
namespace {

constexpr std::int64_t kUnit = 1024;
constexpr std::int64_t kFurthest = 1'000'000; // units; more is a broken file
constexpr int kDeepest = 32;

struct Node {
  std::string tag;
  std::map<std::string, std::string, std::less<>> attributes;
  std::vector<Node> children;

  [[nodiscard]] std::string_view get(std::string_view name) const {
    const auto found = attributes.find(name);
    return found != attributes.end() ? std::string_view(found->second) : std::string_view{};
  }
  [[nodiscard]] bool has(std::string_view name) const { return attributes.contains(name); }
  [[nodiscard]] const Node* child(std::string_view name) const {
    const auto found = std::ranges::find(children, name, &Node::tag);
    return found != children.end() ? &*found : nullptr;
  }
};

[[nodiscard]] bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
[[nodiscard]] char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

// As much of XML as layouts use.
class Parser {
public:
  explicit Parser(std::string_view text) : text_(text) {}

  [[nodiscard]] Node read() {
    Node document;
    read_children(document, 0);
    return document;
  }

private:
  [[noreturn]] static void refuse() { throw std::runtime_error("a layout file that can't be read"); }

  // Goes past the next `mark`.
  void skip_past(std::string_view mark) {
    const auto found = text_.find(mark, at_);
    at_ = found == std::string_view::npos ? text_.size() : found + mark.size();
  }
  void skip_spaces() {
    while (at_ < text_.size() && is_space(text_[at_])) {
      ++at_;
    }
  }
  [[nodiscard]] char peek() const { return at_ < text_.size() ? text_[at_] : '\0'; }
  [[nodiscard]] std::string word() {
    const std::size_t from = at_;
    while (at_ < text_.size() && !is_space(text_[at_]) && text_[at_] != '=' && text_[at_] != '>' && text_[at_] != '/') {
      ++at_;
    }
    std::string result(text_.substr(from, at_ - from));
    std::ranges::transform(result, result.begin(), lower);
    return result;
  }

  void read_children(Node& parent, int depth) {
    if (depth > kDeepest) {
      refuse();
    }
    for (;;) {
      at_ = std::min(text_.find('<', at_), text_.size());
      if (at_ == text_.size()) {
        return;
      }
      const auto rest = text_.substr(at_);
      if (rest.starts_with("<!--")) {
        skip_past("-->");
      } else if (rest.starts_with("<?") || rest.starts_with("<!")) {
        skip_past(">");
      } else if (rest.starts_with("</")) {
        skip_past(">");
        return;
      } else {
        ++at_;
        read_tag(parent, depth);
      }
    }
  }
  void read_tag(Node& parent, int depth) {
    Node node;
    node.tag = word();
    for (;;) {
      skip_spaces();
      const char next = peek();
      if (next == '>') {
        ++at_;
        read_children(node, depth + 1);
        break;
      }
      if (next == '/') {
        skip_past(">");
        break;
      }
      std::string name = word();
      skip_spaces();
      if (name.empty() || peek() != '=') {
        refuse();
      }
      ++at_;
      skip_spaces();
      const char quote = peek();
      const auto end = quote == '"' || quote == '\'' ? text_.find(quote, at_ + 1) : std::string_view::npos;
      if (end == std::string_view::npos) {
        refuse();
      }
      node.attributes[std::move(name)] = plain(text_.substr(at_ + 1, end - at_ - 1));
      at_ = end + 1;
    }
    parent.children.push_back(std::move(node));
  }
  [[nodiscard]] static std::string plain(std::string_view text) {
    constexpr std::pair<std::string_view, char> kNames[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
    std::string result;
    while (!text.empty()) {
      const auto found = std::ranges::find_if(kNames, [&](const auto& name) { return text.starts_with(name.first); });
      result.push_back(found != std::end(kNames) ? found->second : text.front());
      text.remove_prefix(found != std::end(kNames) ? found->first.size() : 1);
    }
    return result;
  }

  std::string_view text_;
  std::size_t at_ = 0;
};

// A number in 1/1024. "~scr0width~" is the width of a screen in its own pixels, which only matters in proportion to
// that screen's: any number does.
[[nodiscard]] std::optional<std::int64_t> number(std::string_view text) {
  while (!text.empty() && is_space(text.front())) {
    text.remove_prefix(1);
  }
  const bool negative = text.starts_with('-');
  text.remove_prefix(negative || text.starts_with('+') ? 1 : 0);
  std::int64_t value = 0;
  if (text.starts_with("~scr") && (text.find("width~") != std::string_view::npos ||
                                   text.find("height~") != std::string_view::npos)) {
    value = 1000 * kUnit;
  } else {
    bool any = false;
    std::int64_t scale = 0; // what the next digit after the point counts
    for (const char c : text) {
      if (c == '.' && scale == 0) {
        scale = kUnit * kUnit / 10;
      } else if (c >= '0' && c <= '9') {
        any = true;
        if (scale != 0) {
          value += (c - '0') * scale;
          scale = std::max<std::int64_t>(scale / 10, 1);
        } else {
          value = value * 10 + std::int64_t{c - '0'} * kUnit * kUnit;
        }
        if (value > kFurthest * kUnit * kUnit) {
          return std::nullopt;
        }
      } else if (!is_space(c)) {
        return std::nullopt;
      }
    }
    if (!any) {
      return std::nullopt;
    }
    value /= kUnit;
  }
  return negative ? -value : value;
}

[[nodiscard]] std::optional<LayoutRect> bounds_of(const Node& node) {
  const Node* bounds = node.child("bounds");
  if (bounds == nullptr) {
    return std::nullopt;
  }
  const auto get = [&](std::string_view name) { return number(bounds->get(name)); };
  LayoutRect rect;
  if (bounds->has("left")) {
    const auto left = get("left");
    const auto right = get("right");
    const auto top = get("top");
    const auto bottom = get("bottom");
    if (!left || !right || !top || !bottom) {
      return std::nullopt;
    }
    rect = {*left, *top, *right - *left, *bottom - *top};
  } else {
    const auto width = get("width");
    const auto height = get("height");
    if (!width || !height) {
      return std::nullopt;
    }
    const auto side = [&](std::string_view from, std::string_view middle, std::int64_t size) {
      return bounds->has(middle) ? get(middle).value_or(0) - size / 2 : get(from).value_or(0);
    };
    rect = {side("x", "xc", *width), side("y", "yc", *height), *width, *height};
  }
  return rect.width > 0 && rect.height > 0 ? std::optional(rect) : std::nullopt;
}

[[nodiscard]] LayoutItem::Blend blend_of(const Node& node) {
  const auto blend = node.get("blend");
  return blend == "multiply" ? LayoutItem::Blend::Multiply
         : blend == "add"    ? LayoutItem::Blend::Add
                             : LayoutItem::Blend::Over;
}

// The elements that are one picture and nothing else, by name.
using Pictures = std::map<std::string, std::string, std::less<>>;
[[nodiscard]] Pictures pictures_of(const Node& layout) {
  Pictures result;
  for (const Node& element : layout.children) {
    if (element.tag != "element" || element.children.size() != 1) {
      continue;
    }
    const Node& image = element.children.front();
    if (image.tag == "image" && !image.has("state") && image.has("file")) {
      result.emplace(element.get("name"), image.get("file"));
    }
  }
  return result;
}

void add_items(const Node& parent, const Pictures& pictures, LayoutView& view) {
  for (const Node& node : parent.children) {
    if (node.tag == "collection") {
      add_items(node, pictures, view);
      continue;
    }
    LayoutItem item;
    item.blend = blend_of(node);
    if (node.tag == "screen") {
      const auto index = number(node.get("index"));
      item.screen = static_cast<int>(index.value_or(0) / kUnit);
    } else {
      // The older layouts name what an element is for; the newer ones have "element" alone
      const bool old = node.tag == "overlay" || node.tag == "backdrop" || node.tag == "bezel";
      if (!old && node.tag != "element") {
        continue;
      }
      item.element = node.has("ref") ? node.get("ref") : node.get("element");
      const auto picture = pictures.find(item.element);
      if (picture == pictures.end() || node.has("inputtag") || node.has("name")) {
        continue;
      }
      item.file = picture->second;
      if (node.tag == "overlay") {
        item.blend = LayoutItem::Blend::Multiply;
      }
      if (const Node* colour = node.child("color"); colour != nullptr && colour->has("alpha")) {
        item.alpha = static_cast<int>(
            std::clamp<std::int64_t>(number(colour->get("alpha")).value_or(kUnit), 0, kUnit) * 256 / kUnit);
      }
    }
    const auto place = bounds_of(node);
    if (!place) {
      continue;
    }
    item.place = *place;
    if (node.tag == "backdrop") { // it stands behind, wherever the file has it
      view.items.insert(view.items.begin(), std::move(item));
    } else {
      view.items.push_back(std::move(item));
    }
  }
}

} // namespace

std::vector<LayoutView> read_mame_layout(std::string_view text) {
  const Node document = Parser(text).read();
  const Node* layout = document.child("mamelayout");
  if (layout == nullptr) {
    throw std::runtime_error("a layout file that isn't MAME's");
  }
  const Pictures pictures = pictures_of(*layout);
  std::vector<LayoutView> views;
  for (const Node& node : layout->children) {
    if (node.tag == "view") {
      LayoutView view{std::string(node.get("name")), {}};
      add_items(node, pictures, view);
      views.push_back(std::move(view));
    }
  }
  return views;
}

bool layout_mentions(std::string_view text, std::string_view name) {
  const auto is_word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_'; };
  for (std::size_t at = 0; (at = text.find("<!--", at)) != std::string_view::npos;) {
    const auto end = std::min(text.find("-->", at), text.size());
    const auto comment = text.substr(at, end - at);
    for (std::size_t from = 0; from < comment.size();) {
      std::size_t to = from;
      while (to < comment.size() && is_word(comment[to])) {
        ++to;
      }
      if (to > from && std::ranges::equal(comment.substr(from, to - from), name, {}, lower, lower)) {
        return true;
      }
      from = to + 1;
    }
    at = end;
  }
  return false;
}

} // namespace vitrine::devices
