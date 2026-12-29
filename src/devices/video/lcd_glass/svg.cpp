// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "devices/video/lcd_glass/svg.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <utility>

namespace vitrine::devices {
namespace {

[[nodiscard]] bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
[[nodiscard]] bool is_digit(char c) { return c >= '0' && c <= '9'; }

[[nodiscard]] std::string_view trimmed(std::string_view text) {
  while (!text.empty() && is_space(text.front())) {
    text.remove_prefix(1);
  }
  while (!text.empty() && is_space(text.back())) {
    text.remove_suffix(1);
  }
  return text;
}

// Takes numbers off the front of a list with spaces or commas between them, the same with every locale.
class Numbers {
public:
  explicit Numbers(std::string_view text) : text_(text) {}

  [[nodiscard]] bool empty() {
    skip();
    return text_.empty();
  }
  [[nodiscard]] char front() const { return text_.front(); }
  char take() {
    const char c = text_.front();
    text_.remove_prefix(1);
    return c;
  }
  // An arc's flag, which may stand without anything between it and the next number.
  [[nodiscard]] bool flag() { return !empty() && take() == '1'; }

  [[nodiscard]] std::optional<double> next() {
    skip();
    std::size_t at = 0;
    const bool negative = peek(at) == '-';
    at += negative || peek(at) == '+' ? 1u : 0u;
    double value = 0;
    int scale = 0;
    bool any = false;
    for (; is_digit(peek(at)); ++at, any = true) {
      value = value * 10 + (peek(at) - '0');
    }
    if (peek(at) == '.') {
      for (++at; is_digit(peek(at)); ++at, any = true) {
        value = value * 10 + (peek(at) - '0');
        --scale;
      }
    }
    if (!any) {
      return std::nullopt;
    }
    scale += exponent(at);
    double factor = 1;
    for (int count = std::abs(scale); count > 0; --count) {
      factor *= 10;
    }
    value = scale < 0 ? value / factor : value * factor;
    text_.remove_prefix(at);
    return negative ? -value : value;
  }

private:
  void skip() {
    while (!text_.empty() && (is_space(text_.front()) || text_.front() == ',')) {
      text_.remove_prefix(1);
    }
  }
  [[nodiscard]] char peek(std::size_t at) const { return at < text_.size() ? text_[at] : '\0'; }
  // An "e-5" at a place, which it moves on.
  [[nodiscard]] int exponent(std::size_t& at) const {
    constexpr int kMost = 99;
    if (peek(at) != 'e' && peek(at) != 'E') {
      return 0;
    }
    std::size_t digits = at + 1;
    const bool down = peek(digits) == '-';
    digits += down || peek(digits) == '+' ? 1u : 0u;
    if (!is_digit(peek(digits))) {
      return 0;
    }
    int value = 0;
    for (; is_digit(peek(digits)); ++digits) {
      value = std::min(value * 10 + (peek(digits) - '0'), kMost);
    }
    at = digits;
    return down ? -value : value;
  }

  std::string_view text_;
};

[[nodiscard]] double number(std::string_view text, double otherwise) {
  return Numbers(text).next().value_or(otherwise);
}

// ---- transforms ----

struct Matrix {
  double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;

  [[nodiscard]] SvgPoint apply(const SvgPoint& p) const { return {a * p.x + c * p.y + e, b * p.x + d * p.y + f}; }
  // This one after `inner`.
  [[nodiscard]] Matrix with(const Matrix& inner) const {
    return {a * inner.a + c * inner.b, b * inner.a + d * inner.b,     a * inner.c + c * inner.d,
            b * inner.c + d * inner.d, a * inner.e + c * inner.f + e, b * inner.e + d * inner.f + f};
  }
  [[nodiscard]] double scale() const { return std::sqrt(std::abs(a * d - b * c)); }
};

[[nodiscard]] double radians(double degrees) { return degrees * std::numbers::pi / 180; }

[[nodiscard]] Matrix one_transform(std::string_view name, const std::vector<double>& v) {
  const auto at = [&](std::size_t index, double otherwise) { return index < v.size() ? v[index] : otherwise; };
  if (name == "matrix" && v.size() >= 6) {
    return {v[0], v[1], v[2], v[3], v[4], v[5]};
  }
  if (name == "translate") {
    return {1, 0, 0, 1, at(0, 0), at(1, 0)};
  }
  if (name == "scale") {
    return {at(0, 1), 0, 0, at(1, at(0, 1)), 0, 0};
  }
  if (name == "rotate") {
    const double angle = radians(at(0, 0));
    const Matrix turn{std::cos(angle), std::sin(angle), -std::sin(angle), std::cos(angle), 0, 0};
    const double x = at(1, 0);
    const double y = at(2, 0);
    return Matrix{1, 0, 0, 1, x, y}.with(turn).with({1, 0, 0, 1, -x, -y});
  }
  if (name == "skewX") {
    return {1, 0, std::tan(radians(at(0, 0))), 1, 0, 0};
  }
  if (name == "skewY") {
    return {1, std::tan(radians(at(0, 0))), 0, 1, 0, 0};
  }
  return {};
}

[[nodiscard]] Matrix read_transform(std::string_view text) {
  Matrix result;
  while (true) {
    const auto open = text.find('(');
    const auto close = text.find(')');
    if (open == std::string_view::npos || close == std::string_view::npos || close < open) {
      return result;
    }
    auto name = trimmed(text.substr(0, open));
    if (name.starts_with(',')) {
      name = trimmed(name.substr(1));
    }
    std::vector<double> values;
    Numbers numbers(text.substr(open + 1, close - open - 1));
    while (const auto value = numbers.next()) {
      values.push_back(*value);
    }
    result = result.with(one_transform(name, values));
    text.remove_prefix(close + 1);
  }
}

// ---- outlines ----

using Outline = std::vector<SvgPoint>;

struct Path {
  std::vector<Outline> outlines;
  std::vector<bool> closed; // which a stroke must know
};

[[nodiscard]] double distance(const SvgPoint& a, const SvgPoint& b) {
  return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
}

// Draws lines and curves into a Path, in the drawing's units. `step` is how long a curve's straight pieces may be.
class Pen {
public:
  explicit Pen(double step) : step_(step) {}

  void move(const SvgPoint& to) {
    start_ = at_ = to;
    path_.outlines.push_back({to});
    path_.closed.push_back(false);
    open_ = true;
  }
  void line(const SvgPoint& to) {
    if (!open_) { // after a Z, drawing goes on from where the last outline began
      move(at_);
    }
    path_.outlines.back().push_back(to);
    at_ = to;
  }
  void cubic(const SvgPoint& one, const SvgPoint& two, const SvgPoint& to) {
    const SvgPoint from = at_;
    const int pieces = pieces_for(distance(from, one) + distance(one, two) + distance(two, to));
    for (int piece = 1; piece <= pieces; ++piece) {
      const double t = static_cast<double>(piece) / pieces;
      const double u = 1 - t;
      const double w0 = u * u * u;
      const double w1 = 3 * u * u * t;
      const double w2 = 3 * u * t * t;
      const double w3 = t * t * t;
      line({w0 * from.x + w1 * one.x + w2 * two.x + w3 * to.x, w0 * from.y + w1 * one.y + w2 * two.y + w3 * to.y});
    }
  }
  void quadratic(const SvgPoint& one, const SvgPoint& to) {
    const SvgPoint from = at_;
    cubic({from.x + (one.x - from.x) * 2 / 3, from.y + (one.y - from.y) * 2 / 3},
          {to.x + (one.x - to.x) * 2 / 3, to.y + (one.y - to.y) * 2 / 3}, to);
  }
  // SVG's arc: part of an ellipse with its axes turned by `angle` degrees, from here to `to`. The sums are those of
  // the standard's notes on it.
  void arc(double rx, double ry, double angle, bool large, bool sweep, const SvgPoint& to) {
    rx = std::abs(rx);
    ry = std::abs(ry);
    const SvgPoint from = at_;
    if (rx < 1e-9 || ry < 1e-9 || distance(from, to) < 1e-12) {
      line(to);
      return;
    }
    const double cosine = std::cos(radians(angle));
    const double sine = std::sin(radians(angle));
    const double dx = (from.x - to.x) / 2;
    const double dy = (from.y - to.y) / 2;
    const double x = cosine * dx + sine * dy;
    const double y = cosine * dy - sine * dx;
    const double reach = x * x / (rx * rx) + y * y / (ry * ry);
    if (reach > 1) { // too small to reach: as large as it must be
      rx *= std::sqrt(reach);
      ry *= std::sqrt(reach);
    }
    const double under = rx * rx * y * y + ry * ry * x * x;
    const double over = std::max(0.0, rx * rx * ry * ry - under);
    const double side = std::sqrt(over / under) * (large == sweep ? -1 : 1);
    const double cx = side * rx * y / ry;
    const double cy = -side * ry * x / rx;
    const SvgPoint centre{cosine * cx - sine * cy + (from.x + to.x) / 2, sine * cx + cosine * cy + (from.y + to.y) / 2};
    const double first = std::atan2((y - cy) / ry, (x - cx) / rx);
    double turn = std::atan2((-y - cy) / ry, (-x - cx) / rx) - first;
    if (sweep && turn < 0) {
      turn += 2 * std::numbers::pi;
    } else if (!sweep && turn > 0) {
      turn -= 2 * std::numbers::pi;
    }
    const int pieces = std::max(4, pieces_for(std::abs(turn) * std::max(rx, ry)));
    for (int piece = 1; piece < pieces; ++piece) {
      const double t = first + turn * piece / pieces;
      const double ex = rx * std::cos(t);
      const double ey = ry * std::sin(t);
      line({centre.x + cosine * ex - sine * ey, centre.y + sine * ex + cosine * ey});
    }
    line(to);
  }
  void close() {
    if (open_) {
      path_.closed.back() = true;
      at_ = start_;
      open_ = false;
    }
  }

  [[nodiscard]] const SvgPoint& at() const { return at_; }
  [[nodiscard]] Path take() { return std::move(path_); }

private:
  [[nodiscard]] int pieces_for(double length) const {
    constexpr double kMost = 200;
    return static_cast<int>(std::clamp(std::ceil(length / step_), 1.0, kMost));
  }

  double step_;
  Path path_;
  SvgPoint start_;
  SvgPoint at_;
  bool open_ = false;
};

// Carries out the commands of a path's `d`, up to the first fault, as the standard asks.
class PathReader {
public:
  PathReader(std::string_view text, double step) : in_(text), pen_(step) {}

  [[nodiscard]] Path read() {
    while (!in_.empty() && next_command() && draw()) {
    }
    return pen_.take();
  }

private:
  [[nodiscard]] bool next_command() {
    const char c = in_.front();
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
      relative_ = c >= 'a';
      command_ = static_cast<char>(relative_ ? c - 'a' + 'A' : c);
      in_.take();
      return true;
    }
    command_ = command_ == 'M' ? 'L' : command_; // more points after a move are lines
    return command_ != '\0' && command_ != 'Z';
  }
  [[nodiscard]] double value() {
    const auto read = in_.next();
    complete_ = complete_ && read.has_value();
    return read.value_or(0);
  }
  [[nodiscard]] SvgPoint point() {
    const SvgPoint origin = relative_ ? pen_.at() : SvgPoint{};
    const double x = value();
    const double y = value();
    return {origin.x + x, origin.y + y};
  }
  // A smooth curve's first control point: the last one's of the same kind, on the other side.
  [[nodiscard]] SvgPoint mirrored(char curve, char smooth) const {
    const SvgPoint at = pen_.at();
    return before_ == curve || before_ == smooth ? SvgPoint{2 * at.x - control_.x, 2 * at.y - control_.y} : at;
  }

  [[nodiscard]] bool draw() {
    const SvgPoint at = pen_.at();
    complete_ = true;
    switch (command_) {
    case 'M':
      if (const auto to = point(); complete_) {
        pen_.move(to);
      }
      break;
    case 'L':
      if (const auto to = point(); complete_) {
        pen_.line(to);
      }
      break;
    case 'H':
      if (const double x = value(); complete_) {
        pen_.line({(relative_ ? at.x : 0) + x, at.y});
      }
      break;
    case 'V':
      if (const double y = value(); complete_) {
        pen_.line({at.x, (relative_ ? at.y : 0) + y});
      }
      break;
    case 'C':
    case 'S': {
      const SvgPoint one = command_ == 'C' ? point() : mirrored('C', 'S');
      control_ = point();
      if (const auto to = point(); complete_) {
        pen_.cubic(one, control_, to);
      }
      break;
    }
    case 'Q':
    case 'T':
      control_ = command_ == 'Q' ? point() : mirrored('Q', 'T');
      if (const auto to = point(); complete_) {
        pen_.quadratic(control_, to);
      }
      break;
    case 'A': {
      const double rx = value();
      const double ry = value();
      const double angle = value();
      const bool large = in_.flag();
      const bool sweep = in_.flag();
      if (const auto to = point(); complete_) {
        pen_.arc(rx, ry, angle, large, sweep, to);
      }
      break;
    }
    case 'Z':
      pen_.close();
      break;
    default:
      return false;
    }
    before_ = command_;
    return complete_;
  }

  Numbers in_;
  Pen pen_;
  char command_ = '\0'; // as a capital
  bool relative_ = false;
  char before_ = '\0';
  SvgPoint control_; // the last curve's second control point
  bool complete_ = true;
};

// ---- styles ----

using Colour = std::array<std::uint8_t, 3>;

struct Paint {
  bool on = false;
  Colour colour{};
  double opacity = 1;
};

struct Style {
  Paint fill{true, {}, 1};
  Paint stroke;
  double stroke_width = 1;
  double opacity = 1;
  bool even_odd = false;
  bool visible = true;
  Matrix matrix;
};

[[nodiscard]] int hex_digit(char c) {
  if (is_digit(c)) {
    return c - '0';
  }
  const char lower = static_cast<char>(c | 0x20);
  return lower >= 'a' && lower <= 'f' ? lower - 'a' + 10 : 0;
}

[[nodiscard]] std::optional<Colour> read_colour(std::string_view text) {
  if (text == "white") {
    return Colour{255, 255, 255};
  }
  if (text == "black") {
    return Colour{};
  }
  if (!text.starts_with('#') || (text.size() != 4 && text.size() != 7)) {
    return std::nullopt;
  }
  const bool full = text.size() == 7;
  Colour colour{};
  for (std::size_t part = 0; part < colour.size(); ++part) {
    const char high = text[1 + part * (full ? 2 : 1)];
    const char low = full ? text[2 + part * 2] : high;
    colour[part] = static_cast<std::uint8_t>(hex_digit(high) * 16 + hex_digit(low));
  }
  return colour;
}

void set_paint(Paint& paint, std::string_view text) {
  if (const auto colour = read_colour(text)) {
    paint.colour = *colour;
    paint.on = true;
  } else if (text == "none") {
    paint.on = false;
  }
}

void set_property(Style& style, std::string_view name, std::string_view value) {
  if (name == "fill") {
    set_paint(style.fill, value);
  } else if (name == "stroke") {
    set_paint(style.stroke, value);
  } else if (name == "fill-opacity") {
    style.fill.opacity = number(value, 1);
  } else if (name == "stroke-opacity") {
    style.stroke.opacity = number(value, 1);
  } else if (name == "opacity") {
    style.opacity *= number(value, 1); // a group's counts for all in it
  } else if (name == "stroke-width") {
    style.stroke_width = number(value, 1);
  } else if (name == "fill-rule") {
    style.even_odd = value == "evenodd";
  } else if (name == "display") {
    style.visible = style.visible && value != "none";
  }
}

// Goes through "name: value; name: value".
void set_declarations(Style& style, std::string_view text) {
  while (!text.empty()) {
    const auto end = std::min(text.find(';'), text.size());
    const auto one = text.substr(0, end);
    if (const auto colon = one.find(':'); colon != std::string_view::npos) {
      set_property(style, trimmed(one.substr(0, colon)), trimmed(one.substr(colon + 1)));
    }
    text.remove_prefix(std::min(end + 1, text.size()));
  }
}

// ---- the file ----

struct Tag {
  std::string_view name; // without a namespace's prefix
  std::vector<std::pair<std::string_view, std::string_view>> attributes;
  bool opens = false;
  bool closes = false;   // </name>, or <name/>
  std::string_view text; // what follows, up to the next tag

  [[nodiscard]] std::string_view operator[](std::string_view wanted) const {
    const auto found = std::ranges::find(attributes, wanted, &std::pair<std::string_view, std::string_view>::first);
    return found == attributes.end() ? std::string_view{} : found->second;
  }
};

// Goes through the tags of an XML file. Comments and declarations are passed over.
class Tags {
public:
  explicit Tags(std::string_view text) : text_(text) {}

  [[nodiscard]] std::optional<Tag> next() {
    while (true) {
      const auto open = text_.find('<', at_);
      if (open == std::string_view::npos) {
        return std::nullopt;
      }
      const auto rest = text_.substr(open);
      if (rest.starts_with("<!--")) {
        at_ = after("-->", open);
      } else if (rest.starts_with("<![CDATA[")) {
        at_ = after("]]>", open);
      } else if (rest.starts_with("<!") || rest.starts_with("<?")) {
        at_ = after_declaration(open);
      } else {
        return read(open + 1);
      }
    }
  }

private:
  [[nodiscard]] std::size_t after(std::string_view mark, std::size_t from) const {
    const auto found = text_.find(mark, from);
    return found == std::string_view::npos ? text_.size() : found + mark.size();
  }
  // A DOCTYPE may have declarations of its own in square brackets.
  [[nodiscard]] std::size_t after_declaration(std::size_t from) const {
    int depth = 0;
    for (std::size_t at = from; at < text_.size(); ++at) {
      depth += text_[at] == '[' ? 1 : text_[at] == ']' ? -1 : 0;
      if (text_[at] == '>' && depth <= 0) {
        return at + 1;
      }
    }
    return text_.size();
  }
  [[nodiscard]] static std::string_view without_prefix(std::string_view name) {
    const auto colon = name.find(':');
    return colon == std::string_view::npos ? name : name.substr(colon + 1);
  }

  [[nodiscard]] std::optional<Tag> read(std::size_t from) {
    Tag tag;
    std::size_t at = from;
    tag.closes = at < text_.size() && text_[at] == '/';
    tag.opens = !tag.closes;
    at += tag.closes ? 1u : 0u;
    const auto word = [&](std::string_view stops) {
      const std::size_t start = at;
      while (at < text_.size() && !is_space(text_[at]) && stops.find(text_[at]) == std::string_view::npos) {
        ++at;
      }
      return text_.substr(start, at - start);
    };
    tag.name = without_prefix(word("/>"));
    while (at < text_.size() && text_[at] != '>') {
      if (text_[at] == '/') {
        tag.closes = true;
        ++at;
        continue;
      }
      if (is_space(text_[at])) {
        ++at;
        continue;
      }
      const auto name = word("=/>");
      const auto quote = text_.find_first_of("\"'", at);
      const auto end = quote == std::string_view::npos ? quote : text_.find(text_[quote], quote + 1);
      if (end == std::string_view::npos) {
        return std::nullopt; // the file is cut off
      }
      tag.attributes.emplace_back(without_prefix(name), text_.substr(quote + 1, end - quote - 1));
      at = end + 1;
    }
    at_ = std::min(at + 1, text_.size());
    // A style sheet may stand in a CDATA section.
    const auto end = tag.name == "style" ? text_.find("</", at_) : text_.find('<', at_);
    tag.text = text_.substr(at_, std::min(end, text_.size()) - at_);
    return tag;
  }

  std::string_view text_;
  std::size_t at_ = 0;
};

// What scales the drawing's viewBox, or its width and height, to the size wanted.
[[nodiscard]] Matrix window_of(const Tag& svg, double width, double height) {
  Numbers box(svg["viewBox"]);
  double x = box.next().value_or(0);
  double y = box.next().value_or(0);
  double across = box.next().value_or(0);
  double down = box.next().value_or(0);
  if (across <= 0 || down <= 0) {
    x = y = 0;
    across = number(svg["width"], 0);
    down = number(svg["height"], 0);
  }
  if (across <= 0 || down <= 0) {
    throw std::runtime_error("This SVG drawing doesn't say how large it is.");
  }
  return {width / across, 0, 0, height / down, -x * width / across, -y * height / down};
}

class Reader {
public:
  [[nodiscard]] std::vector<SvgShape> read(std::string_view text, double width, double height) {
    Tags tags(text);
    bool found = false;
    while (const auto tag = tags.next()) {
      if (!found && tag->name == "svg" && tag->opens) {
        found = true;
        current_.matrix = window_of(*tag, width, height);
      }
      if (found) {
        read(*tag);
      }
    }
    if (!found) {
      throw std::runtime_error("This isn't an SVG drawing.");
    }
    return std::move(shapes_);
  }

private:
  struct Level {
    std::string_view name;
    Style outside;         // as it was before the element
    std::size_t first = 0; // the first shape in it
    std::string_view title;
  };

  [[nodiscard]] static bool is_hidden(std::string_view name) {
    return name == "defs" || name == "clipPath" || name == "mask" || name == "symbol" || name == "metadata" ||
           name == "pattern" || name == "marker";
  }

  void read(const Tag& tag) {
    if (tag.opens) {
      if (tag.name == "title" && !levels_.empty()) {
        levels_.back().title = trimmed(tag.text);
      } else if (tag.name == "style") {
        read_classes(tag.text);
      }
      levels_.push_back({tag.name, current_, shapes_.size(), {}});
      hidden_ += is_hidden(tag.name) ? 1 : 0;
      apply(tag);
      if (hidden_ == 0 && current_.visible) {
        draw(tag);
      }
    }
    if (tag.closes && std::ranges::find(levels_, tag.name, &Level::name) != levels_.end()) {
      while (levels_.back().name != tag.name) { // an end that was left out
        close();
      }
      close();
    }
  }
  void close() {
    const Level& level = levels_.back();
    for (std::size_t index = level.first; index < shapes_.size() && !level.title.empty(); ++index) {
      if (shapes_[index].title.empty()) {
        shapes_[index].title = std::string(level.title);
      }
    }
    hidden_ -= is_hidden(level.name) ? 1 : 0;
    current_ = level.outside;
    levels_.pop_back();
  }

  // The classes of a style sheet: ".name { fill: black }".
  void read_classes(std::string_view sheet) {
    while (true) {
      const auto dot = sheet.find('.');
      const auto open = sheet.find('{', std::min(dot, sheet.size()));
      const auto close = sheet.find('}', std::min(open, sheet.size()));
      if (close == std::string_view::npos) {
        return;
      }
      classes_.emplace(trimmed(sheet.substr(dot + 1, open - dot - 1)), sheet.substr(open + 1, close - open - 1));
      sheet.remove_prefix(close + 1);
    }
  }

  void apply(const Tag& tag) {
    for (const auto& [name, value] : tag.attributes) {
      if (name == "transform") {
        current_.matrix = current_.matrix.with(read_transform(value));
      } else {
        set_property(current_, name, trimmed(value));
      }
    }
    if (const auto found = classes_.find(trimmed(tag["class"])); found != classes_.end()) {
      set_declarations(current_, found->second);
    }
    set_declarations(current_, tag["style"]);
  }

  void draw(const Tag& tag) {
    constexpr double kPiece = 1.5; // of a curve, in pixels
    const double step = kPiece / std::max(current_.matrix.scale(), 1e-9);
    const auto value = [&](std::string_view name, double otherwise = 0) { return number(tag[name], otherwise); };
    if (tag.name == "path") {
      add(PathReader(tag["d"], step).read());
    } else if (tag.name == "rect") {
      add(rectangle(value("x"), value("y"), value("width"), value("height"), value("rx", -1), value("ry", -1), step));
    } else if (tag.name == "circle") {
      add(ellipse(value("cx"), value("cy"), value("r"), value("r"), step));
    } else if (tag.name == "ellipse") {
      add(ellipse(value("cx"), value("cy"), value("rx"), value("ry"), step));
    } else if (tag.name == "polygon") {
      Pen pen(step);
      Numbers numbers(tag["points"]);
      bool first = true;
      while (const auto x = numbers.next()) {
        const SvgPoint corner{*x, numbers.next().value_or(0)};
        if (first) {
          pen.move(corner);
        } else {
          pen.line(corner);
        }
        first = false;
      }
      pen.close();
      add(pen.take());
    }
  }
  [[nodiscard]] static Path ellipse(double x, double y, double rx, double ry, double step) {
    Pen pen(step);
    if (rx > 0 && ry > 0) {
      pen.move({x - rx, y});
      pen.arc(rx, ry, 0, false, true, {x + rx, y});
      pen.arc(rx, ry, 0, false, true, {x - rx, y});
      pen.close();
    }
    return pen.take();
  }
  [[nodiscard]] static Path rectangle(double x, double y, double width, double height, double rx, double ry,
                                      double step) {
    Pen pen(step);
    if (width <= 0 || height <= 0) {
      return pen.take();
    }
    rx = std::min(rx < 0 ? std::max(ry, 0.0) : rx, width / 2); // one that isn't given is as the other
    ry = std::min(ry < 0 ? rx : ry, height / 2);
    pen.move({x + rx, y});
    pen.line({x + width - rx, y});
    pen.arc(rx, ry, 0, false, true, {x + width, y + ry});
    pen.line({x + width, y + height - ry});
    pen.arc(rx, ry, 0, false, true, {x + width - rx, y + height});
    pen.line({x + rx, y + height});
    pen.arc(rx, ry, 0, false, true, {x, y + height - ry});
    pen.line({x, y + ry});
    pen.arc(rx, ry, 0, false, true, {x + rx, y});
    pen.close();
    return pen.take();
  }

  void add(Path path) {
    for (auto& outline : path.outlines) {
      for (auto& point : outline) {
        point = current_.matrix.apply(point);
      }
    }
    std::vector<Outline> lines;
    if (current_.stroke.on) {
      lines = stroked(path, current_.stroke_width * current_.matrix.scale() / 2);
    }
    if (current_.fill.on) {
      put(current_.fill, current_.even_odd, std::move(path.outlines));
    }
    put(current_.stroke, false, std::move(lines));
  }
  void put(const Paint& paint, bool even_odd, std::vector<Outline> outlines) {
    std::erase_if(outlines, [](const Outline& outline) { return outline.size() < 3; });
    const double alpha = std::clamp(paint.opacity * current_.opacity, 0.0, 1.0) * 255 + 0.5;
    if (outlines.empty() || alpha < 1) {
      return;
    }
    SvgShape shape;
    shape.colour = paint.colour;
    shape.alpha = static_cast<std::uint8_t>(alpha);
    shape.even_odd = even_odd;
    shape.outlines = std::move(outlines);
    shapes_.push_back(std::move(shape));
  }

  // A line's width as areas: a box along each piece and a disc at each corner, all in one direction, so that together
  // they cover what any of them does.
  [[nodiscard]] static std::vector<Outline> stroked(const Path& path, double half) {
    std::vector<Outline> areas;
    for (std::size_t index = 0; index < path.outlines.size() && half > 0; ++index) {
      const Outline& outline = path.outlines[index];
      const bool closed = path.closed[index];
      const std::size_t pieces = closed ? outline.size() : outline.size() - 1;
      for (std::size_t at = 0; at < pieces; ++at) {
        const SvgPoint& a = outline[at];
        const SvgPoint& b = outline[(at + 1) % outline.size()];
        const double length = distance(a, b);
        if (length > 1e-9) {
          const double x = (b.x - a.x) / length * half;
          const double y = (b.y - a.y) / length * half;
          areas.push_back({{a.x + y, a.y - x}, {b.x + y, b.y - x}, {b.x - y, b.y + x}, {a.x - y, a.y + x}});
        }
        if (closed || at > 0) {
          areas.push_back(disc(a, half));
        }
      }
    }
    return areas;
  }
  [[nodiscard]] static Outline disc(const SvgPoint& centre, double radius) {
    constexpr int kCorners = 12;
    Outline outline;
    for (int corner = 0; corner < kCorners; ++corner) {
      const double angle = 2 * std::numbers::pi * corner / kCorners;
      outline.push_back({centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)});
    }
    return outline;
  }

  std::map<std::string, std::string_view, std::less<>> classes_;
  Style current_;
  std::vector<Level> levels_;
  int hidden_ = 0;
  std::vector<SvgShape> shapes_;
};

} // namespace

std::vector<SvgShape> read_svg(std::string_view text, double width, double height) {
  return Reader().read(text, width, height);
}

} // namespace vitrine::devices
