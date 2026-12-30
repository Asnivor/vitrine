// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/boards/drawing.h"

#include <array>

namespace vitrine::cores::boards {
namespace {

// The lettering: each character as lines through points of a grid five wide and seven high, two digits (x, y) a point
// and a space where the pen is lifted.
struct Glyph {
  char character;
  const char* strokes;
};
constexpr std::array kGlyphs = std::to_array<Glyph>({
    {'A', "0602204246 0444"},
    {'B', "06003041423303 3344453606"},
    {'C', "4130100105163645"},
    {'D', "06003041453606"},
    {'E', "40000646 0333"},
    {'F', "400006 0333"},
    {'G', "41301001051636454323"},
    {'H', "0006 4046 0343"},
    {'I', "2026 1030 1636"},
    {'J', "4045361605"},
    {'K', "0006 4004 1346"},
    {'L', "000646"},
    {'M', "0600234046"},
    {'N', "06004640"},
    {'O', "100105163645413010"},
    {'P', "06003041423303"},
    {'Q', "100105163645413010 2446"},
    {'R', "06003041423303 2346"},
    {'S', "413010010213334445361605"},
    {'T', "0040 2026"},
    {'U', "000516364540"},
    {'V', "002640"},
    {'W', "0016233640"},
    {'X', "0046 4006"},
    {'Y', "002340 2326"},
    {'Z', "00400646"},
    {'0', "100105163645413010"},
    {'1', "112026 1636"},
    {'2', "01103041420646"},
    {'3', "01103041423313 334445361605"},
    {'4', "36300444"},
    {'5', "400002324345361605"},
    {'6', "413010010516364544331304"},
    {'7', "004016"},
    {'8', "100102133342413010 1304051636454433"},
    {'9', "051636454130100102133342"},
    {'+', "2125 0343"},
    {'-', "0343"},
    {'=', "0242 0444"},
    {'/', "0640"},
    {'*', "1135 3115 0343"},
    {'.', "2626"},
    {',', "2516"},
    {':', "2222 2525"},
    {'<', "410345"},
    {'>', "014305"},
    {'~', "0343 214325"},
    {'`', "0343 210325"},
    {'^', "2026 022042"},
    {'_', "0646"},
    {'(', "30212536"},
    {')', "10212516"},
    {'#', "1016 3036 0242 0444"},
    {'\'', "2022"},
    {'"', "1012 3032"},
    {'!', "2024 2626"},
    {'?', "01103041422324 2626"},
    {';', "2222 2516"},
    {'&', "46121120311305162644"},
    {'%', "0640 0101 4545"},
    {'$', "413010010213334445361605 2026"},
    {'@', "3323223342413010010516 36"},
    {'[', "30101636"},
    {']', "10303616"},
});

constexpr double kGridHeight = 6;
constexpr double kGridWidth = 4;
constexpr double kAdvance = kGridWidth + 2.2;

const char* strokes_of(char character) {
  const char capital = character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character;
  const auto it = std::ranges::find(kGlyphs, capital, &Glyph::character);
  return it == kGlyphs.end() ? "" : it->strokes;
}

double length(double x, double y) { return std::sqrt(x * x + y * y); }

constexpr Colour kChip{30, 30, 34};
constexpr Colour kChipEdge{58, 58, 64};
constexpr Colour kPrint{198, 200, 202};
constexpr Colour kMetal{190, 194, 196};
constexpr Colour kGold{206, 170, 84};
constexpr Colour kSolder{172, 178, 178};

} // namespace

Colour mix(const Colour& a, const Colour& b, double amount) {
  return {a.r + (b.r - a.r) * amount, a.g + (b.g - a.g) * amount, a.b + (b.b - a.b) * amount};
}

std::uint32_t pack(const Colour& colour) {
  const auto channel = [](double value) { return static_cast<std::uint32_t>(std::clamp(value + 0.5, 0.0, 255.0)); };
  return 0xFF000000u | (channel(colour.r) << 16) | (channel(colour.g) << 8) | channel(colour.b);
}

Colour unpack(std::uint32_t pixel) {
  return {static_cast<double>((pixel >> 16) & 0xFF), static_cast<double>((pixel >> 8) & 0xFF),
          static_cast<double>(pixel & 0xFF)};
}

double line_distance(Point point, Point from, Point to) {
  const double dx = to.x - from.x;
  const double dy = to.y - from.y;
  const double squared = dx * dx + dy * dy;
  const double along =
      squared > 0 ? std::clamp(((point.x - from.x) * dx + (point.y - from.y) * dy) / squared, 0.0, 1.0) : 0.0;
  return length(point.x - from.x - along * dx, point.y - from.y - along * dy);
}

double box_distance(Point point, Point centre, double half_width, double half_height, double radius) {
  const double x = std::abs(point.x - centre.x) - half_width + radius;
  const double y = std::abs(point.y - centre.y) - half_height + radius;
  return length(std::max(x, 0.0), std::max(y, 0.0)) + std::min(std::max(x, y), 0.0) - radius;
}

Drawing::Drawing(int width, int height, const Colour& colour)
    : width_(width), height_(height),
      pixels_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), pack(colour)) {}

void Drawing::box(double x, double y, double width, double height, double radius, const Colour& colour) {
  shaded_box(x, y, width, height, radius, colour, colour);
}

void Drawing::shaded_box(double x, double y, double width, double height, double radius, const Colour& top,
                         const Colour& bottom) {
  const Point centre{x + width / 2, y + height / 2};
  fill(
      {x, y}, {x + width, y + height},
      [&](Point point) { return box_distance(point, centre, width / 2, height / 2, radius); },
      [&](Point point) { return mix(top, bottom, std::clamp((point.y - y) / height, 0.0, 1.0)); });
}

void Drawing::disc(Point centre, double radius, const Colour& colour) {
  fill(
      {centre.x - radius, centre.y - radius}, {centre.x + radius, centre.y + radius},
      [&](Point point) { return length(point.x - centre.x, point.y - centre.y) - radius; },
      [&](Point) { return colour; });
}

void Drawing::line(Point from, Point to, double width, const Colour& colour) {
  const double half = width / 2;
  fill(
      {std::min(from.x, to.x) - half, std::min(from.y, to.y) - half},
      {std::max(from.x, to.x) + half, std::max(from.y, to.y) + half},
      [&](Point point) { return line_distance(point, from, to) - half; }, [&](Point) { return colour; });
}

double Drawing::text_width(std::string_view text, double height) {
  if (text.empty()) {
    return 0;
  }
  return (static_cast<double>(text.size()) * kAdvance - (kAdvance - kGridWidth)) * height / kGridHeight;
}

std::vector<Drawing::Stroke> Drawing::text_strokes(std::string_view text, Point centre, double height) {
  std::vector<Stroke> strokes;
  const double scale = height / kGridHeight;
  double left = centre.x - text_width(text, height) / 2;
  const double top = centre.y - height / 2;
  for (const char character : text) {
    Point pen;
    bool down = false;
    for (const char* stroke = strokes_of(character); *stroke != '\0';) {
      if (*stroke == ' ') {
        down = false;
        ++stroke;
        continue;
      }
      const Point next{left + (stroke[0] - '0') * scale, top + (stroke[1] - '0') * scale};
      strokes.push_back({down ? pen : next, next});
      pen = next;
      down = true;
      stroke += 2;
    }
    left += kAdvance * scale;
  }
  return strokes;
}

void Drawing::text(std::string_view text, Point centre, double height, const Colour& colour, double weight) {
  for (const Stroke& stroke : text_strokes(text, centre, height)) {
    line(stroke.from, stroke.to, height * weight, colour);
  }
}

void Drawing::chip(double x, double y, double width, double height, int pins_a_side, std::string_view name) {
  const bool upright = height > width;
  const double run = upright ? height : width;
  const double pitch = run / pins_a_side;
  const double pin = pitch * 0.42;
  constexpr double kPinLength = 5;
  for (int index = 0; index < pins_a_side; ++index) {
    const double along = (index + 0.5) * pitch - pin / 2;
    if (upright) {
      box(x - kPinLength, y + along, width + 2 * kPinLength, pin, 0.5, kMetal);
    } else {
      box(x + along, y - kPinLength, pin, height + 2 * kPinLength, 0.5, kMetal);
    }
  }
  box(x + 2, y + 3, width, height, 2, {12, 12, 14});
  shaded_box(x, y, width, height, 2, kChipEdge, kChip);
  box(x + 2, y + 2, width - 4, height - 4, 1.5, kChip);
  if (upright) {
    disc({x + width / 2, y}, width * 0.12, kChipEdge);
  } else {
    disc({x, y + height / 2}, height * 0.12, kChipEdge);
    const double size = std::min(height * 0.3, 11.0);
    text(name, {x + width / 2, y + height / 2}, size, kPrint, 0.11);
  }
}

void Drawing::resistor(double x, double y, double length_) {
  line({x, y}, {x + length_, y}, 1.6, kMetal);
  const double body = length_ * 0.56;
  const double left = x + (length_ - body) / 2;
  shaded_box(left, y - 4, body, 8, 3, {214, 186, 142}, {168, 136, 92});
  constexpr std::array<Colour, 3> kBands = {{{120, 60, 24}, {30, 30, 30}, {190, 40, 30}}};
  for (std::size_t band = 0; band < kBands.size(); ++band) {
    box(left + body * (0.22 + 0.2 * static_cast<double>(band)), y - 4, 2.4, 8, 0, kBands[band]);
  }
}

void Drawing::capacitor(Point centre, double radius) {
  disc({centre.x + 2, centre.y + 3}, radius, {14, 20, 18});
  disc(centre, radius, {46, 66, 122});
  disc(centre, radius * 0.78, {172, 178, 188});
  line({centre.x - radius * 0.5, centre.y}, {centre.x + radius * 0.5, centre.y}, 1.4, {120, 126, 134});
}

void Drawing::hole(Point centre, double radius) {
  disc(centre, radius, kSolder);
  disc(centre, radius * 0.6, {24, 26, 26});
}

void Drawing::fingers(double x, double y, int count, double pitch, double length_) {
  for (int finger = 0; finger < count; ++finger) {
    box(x + finger * pitch, y, pitch * 0.62, length_, 1, kGold);
  }
}

void Drawing::tracks(Point from, Point to, int count, double pitch, const Colour& colour) {
  // A run along x with a slanting step in its middle.
  const double step = to.y - from.y;
  const double middle = (from.x + to.x) / 2;
  const double slant = std::abs(step) / 2;
  const double way = to.x > from.x ? 1 : -1;
  for (int track = 0; track < count; ++track) {
    const double offset = track * pitch;
    const Point first{middle - way * slant, from.y + offset};
    const Point second{middle + way * slant, to.y + offset};
    line({from.x, from.y + offset}, first, pitch * 0.4, colour);
    line(first, second, pitch * 0.4, colour);
    line(second, {to.x, to.y + offset}, pitch * 0.4, colour);
  }
}

} // namespace vitrine::cores::boards
