// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/vdp/{vdp.cpp,renderer/vdp_renderer_sw.cpp},
// include/ymir/hw/vdp/{vdp1_regs.hpp,vdp1_defs.hpp,vdp_state.hpp}
// How long the drawing takes: Mednafen, beetle-saturn-libretro @ 863e8760cc
// mednafen/ss/{vdp1.c,vdp1_common.h,vdp1_poly.c,vdp1_sprite.c}
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "devices/video/saturn_vdp1/vdp1.h"

#include "common/least.h"
#include "common/ordered_worker.h"
#include "devices/video/saturn_vdp1/steppers.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace vitrine::devices {

using namespace saturn_vdp1;

namespace {

constexpr std::uint32_t kNowhere = 0xFFFFFFFF, kCommand = 0x20;
constexpr int kCommandClocks = 16, kShadeTable = 4;
// A list that comes to the same address again so many times runs in a circle.
constexpr std::uint32_t kCircle = 32;

// Bits of a command's drawing mode.
constexpr std::uint16_t kMsbOn = 0x8000, kShrink = 0x1000, kAllDots = 0x0800, kWindow = 0x0400, kOutside = 0x0200;
constexpr std::uint16_t kMesh = 0x0100, kNoEndCodes = 0x0080, kSolid = 0x0040, kShaded = 0x0004;

[[nodiscard]] constexpr std::uint16_t halved(std::uint16_t colour) {
  return static_cast<std::uint16_t>((colour & 0x8000) | (colour >> 1 & 0x3DEF));
}

[[nodiscard]] constexpr std::uint16_t averaged(std::uint16_t one, std::uint16_t other) {
  unsigned mixed = 0;
  for (const unsigned part : {0U, 5U, 10U})
    mixed |= ((one >> part & 31U) + (other >> part & 31U)) / 2 << part;
  return static_cast<std::uint16_t>(mixed);
}

} // namespace

// What a line is drawn with.
struct SaturnVdp1::Brush {
  std::uint16_t mode, colour;
  Shade shade{};
  std::uint16_t shade_from = 0, shade_to = 0;
  // Of a texture's line.
  std::uint32_t characters = 0;
  std::int32_t width = 0, row = 0;
  bool mirrored = false;
};

struct SaturnVdp1::Order {
  enum class Kind : std::uint8_t { Memory, Frame, Register, Command, Reset, BeginBlank, EndPicture, EndBlank };
  std::uint32_t at = 0;    // or the clocks that there are
  std::uint16_t value = 0; // or the screen
  std::uint8_t bytes = 0;  // which ones a write changes: 2 is the upper, 1 the lower
  Kind kind = Kind::Command;

  static constexpr int kWide = 14, kDoubleDensity = 15;
  [[nodiscard]] static std::uint16_t pack(const Screen& screen) {
    return static_cast<std::uint16_t>(screen.lines | (screen.wide ? 1 : 0) << kWide |
                                      (screen.double_density ? 1 : 0) << kDoubleDensity);
  }
  [[nodiscard]] Screen screen() const {
    return {.wide = (value >> kWide & 1) != 0,
            .double_density = (value >> kDoubleDensity & 1) != 0,
            .lines = value & ((1U << kWide) - 1)};
  }
  [[nodiscard]] static std::uint8_t lanes(std::uint16_t mask) {
    return static_cast<std::uint8_t>(((mask & 0xFF00) != 0 ? 2 : 0) | ((mask & 0x00FF) != 0 ? 1 : 0));
  }
  [[nodiscard]] std::uint16_t mask() const {
    return static_cast<std::uint16_t>(((bytes & 2) != 0 ? 0xFF00 : 0) | ((bytes & 1) != 0 ? 0x00FF : 0));
  }
};

// The copy goes through the same commands, so it comes to the same state.
struct SaturnVdp1::Aside {
  static_assert(sizeof(Order) == 8); // one for every write
  struct Draw {
    SaturnVdp1* chip;
    void operator()(const Order& order) const {
      switch (order.kind) {
      case Order::Kind::Memory:
        chip->write_memory(order.at, order.value, order.mask());
        break;
      case Order::Kind::Frame:
        chip->write_frame(order.at, order.value, order.mask());
        break;
      case Order::Kind::Register:
        chip->write(order.at, order.value);
        break;
      case Order::Kind::Command:
        chip->command();
        break;
      case Order::Kind::Reset:
        chip->reset();
        break;
      case Order::Kind::BeginBlank:
        chip->begin_blank();
        break;
      case Order::Kind::EndPicture:
        chip->end_picture(order.screen());
        break;
      case Order::Kind::EndBlank:
        chip->end_blank(order.screen(), static_cast<int>(order.at));
        break;
      }
    }
  };
  static constexpr int kPatience = 10'000, kCommandsTogether = 8;

  explicit Aside(const SaturnVdp1& console) : chip(console), worker(Draw{&chip}, kPatience) {}

  SaturnVdp1 chip;
  int untold = 0;
  OrderedWorker<Order, Draw> worker; // last, so that it ends first
};

SaturnVdp1::SaturnVdp1()
    : memory_(kMemory), own_frames_(kFrame * 2), frames_{own_frames_.data(), own_frames_.data() + kFrame} {
  power_on();
}
SaturnVdp1::SaturnVdp1(const SaturnVdp1& console)
    : State(console), memory_(console.memory_), frames_(console.frames_) {}
SaturnVdp1::~SaturnVdp1() = default;

void SaturnVdp1::draw_aside(bool aside, bool whatever_computer) {
  constexpr unsigned kLeastProcessors = 6;
  aside = aside && (whatever_computer || OrderedWorker<Order, Aside::Draw>::worthwhile(kLeastProcessors));
  if (aside == quiet_)
    return;
  settle();
  aside_ = aside ? std::make_unique<Aside>(*this) : nullptr;
  quiet_ = aside;
}

void SaturnVdp1::settle() {
  if (aside_ != nullptr) {
    aside_->worker.settle();
    aside_->untold = 0;
  }
}

void SaturnVdp1::tell(const Order& order) {
  if (aside_ != nullptr)
    aside_->worker.push(order);
}

void SaturnVdp1::take_memory() {
  if (aside_ == nullptr)
    return;
  settle();
  if (memory_ != aside_->chip.memory_)
    aside_->chip.memory_ = memory_;
}

void SaturnVdp1::power_on() {
  settle();
  // Memory comes up in a pattern of 5555h and AAAAh. A list of commands there ends at once.
  for (std::size_t at = 0; at < kMemory; ++at) {
    const std::size_t place = at % kCommand;
    memory_[at] = place == 0 ? 0x80 : place == 1 ? 0x00 : (at & 2) != 0 ? 0x55 : 0xAA;
  }
  std::fill(own_frames_.begin(), own_frames_.end(), std::uint8_t{0});
  drawn_ = 0;
  current_ = last_ = address_ = 0;
  fill_ = fill_from_ = fill_to_ = 0;
  held_fill_ = held_from_ = held_to_ = 0;
  screen_x_ = window_x1_ = 512;
  screen_y_ = window_y1_ = 256;
  window_x0_ = window_y0_ = 0;
  local_ = {0, 0};
  reset();
  if (aside_ != nullptr) {
    settle();
    static_cast<State&>(aside_->chip) = *this;
    aside_->chip.memory_ = memory_;
  }
}

void SaturnVdp1::reset() {
  tell({.kind = Order::Kind::Reset});
  mode_ = change_ = trigger_ = 0;
  change_written_ = blank_erase_ = picture_erase_ = false;
  ended_ = ended_before_ = false;
  return_ = jumped_to_ = kNowhere;
  jumps_ = 0;
  drawing_ = end_ = idle_ = false;
  part_clock_ = 0;
  spent_ = 0;
}

void SaturnVdp1::write_memory(std::uint32_t offset, std::uint16_t value, std::uint16_t mask) {
  offset &= kMemory - 2;
  tell({.at = offset, .value = value, .bytes = Order::lanes(mask), .kind = Order::Kind::Memory});
  if ((mask & 0xFF00) != 0)
    memory_[offset] = static_cast<std::uint8_t>(value >> 8);
  if ((mask & 0x00FF) != 0)
    memory_[offset + 1] = static_cast<std::uint8_t>(value);
  idle_ = false;
}

void SaturnVdp1::write_frame(std::uint32_t offset, std::uint16_t value, std::uint16_t mask) {
  offset &= kFrame - 2;
  if (quiet_) {
    tell({.at = offset, .value = value, .bytes = Order::lanes(mask), .kind = Order::Kind::Frame});
    return;
  }
  if ((mask & 0xFF00) != 0)
    frames_[drawn_][offset] = static_cast<std::uint8_t>(value >> 8);
  if ((mask & 0x00FF) != 0)
    frames_[drawn_][offset + 1] = static_cast<std::uint8_t>(value);
}

std::uint16_t SaturnVdp1::read(std::uint32_t offset) const {
  switch (offset & 0x1E) {
  case 0x10:
    return static_cast<std::uint16_t>((ended_ ? 2 : 0) | (ended_before_ ? 1 : 0));
  case 0x12:
    return static_cast<std::uint16_t>(last_ >> 3);
  case 0x14:
    return static_cast<std::uint16_t>(current_ >> 3);
  case 0x16: // the chip's version and what was written elsewhere
    return static_cast<std::uint16_t>(0x1000 | (trigger_ & 2) << 7 | (change_ & 0x1E) << 3 | (mode_ & 15));
  default:
    return 0;
  }
}

void SaturnVdp1::write(std::uint32_t offset, std::uint16_t value) {
  tell({.at = offset, .value = value, .kind = Order::Kind::Register});
  switch (offset & 0x1E) {
  case 0x00:
    mode_ = value & 15;
    break;
  case 0x02:
    change_ = value & 31;
    change_written_ = true;
    break;
  case 0x04:
    trigger_ = value & 3;
    if (trigger_ == 1)
      begin();
    break;
  case 0x06:
    fill_ = value;
    break;
  case 0x08:
    fill_from_ = value & 0x7FFF;
    break;
  case 0x0A:
    fill_to_ = value;
    break;
  case 0x0C:
    drawing_ = false;
    break;
  default:
    break;
  }
}

bool SaturnVdp1::take_end() { return std::exchange(end_, false); }

void SaturnVdp1::begin() {
  return_ = jumped_to_ = kNowhere;
  jumps_ = 0;
  address_ = 0;
  ended_ = idle_ = false;
  drawing_ = true;
  spent_ = 0;
}

void SaturnVdp1::run(int clocks) {
  if (!drawing_)
    return;
  spent_ -= clocks;
  while (drawing_ && spent_ < 0) {
    if (idle_) {
      spent_ += std::max(-spent_, kCommandClocks);
      continue;
    }
    tell({.kind = Order::Kind::Command});
    spent_ += command();
    if (aside_ != nullptr && (++aside_->untold == Aside::kCommandsTogether || !drawing_)) {
      aside_->untold = 0;
      aside_->worker.publish();
    }
  }
}

void SaturnVdp1::begin_blank() {
  tell({.kind = Order::Kind::BeginBlank});
  blank_erase_ = (mode_ & 8) != 0;
}

void SaturnVdp1::end_picture(const Screen& screen) {
  tell({.value = Order::pack(screen), .kind = Order::Kind::EndPicture});
  if (std::exchange(picture_erase_, false))
    erase(screen, false, 0);
}

void SaturnVdp1::end_blank(const Screen& screen, int clocks) {
  tell({.at = static_cast<std::uint32_t>(clocks), .value = Order::pack(screen), .kind = Order::Kind::EndBlank});
  settle(); // what is drawn so far is shown from here on
  const bool written = std::exchange(change_written_, false);
  const bool by_hand = (change_ & 2) != 0, swap = !by_hand || (written && (change_ & 1) != 0);
  if (blank_erase_)
    erase(screen, true, clocks);
  if (!by_hand || (written && (change_ & 1) == 0))
    picture_erase_ = true;
  if (!swap)
    return;
  last_ = current_;
  ended_before_ = std::exchange(ended_, false);
  held_fill_ = fill_;
  held_from_ = fill_from_;
  held_to_ = fill_to_;
  drawn_ ^= 1;
  if ((trigger_ & 2) != 0)
    begin();
}

// In the blank lines it only gets as far as the time goes, of which each line of the frame buffer takes eight clocks more
// than it has words. "Mr. Bones" covers all from line 190 on, which its clearing may not reach.
void SaturnVdp1::erase(const Screen& screen, bool counted, int clocks) {
  if (quiet_)
    return;
  const unsigned twice = screen.double_density ? 1 : 0, last_x = screen.wide ? 428 : 400,
                 last_y = screen.lines >> twice;
  const unsigned x1 = std::min((held_from_ >> 9 & 0x3FU) * 8, last_x),
                 x3 = std::min((held_to_ >> 9 & 0x7FU) * 8, last_x);
  const unsigned y1 = std::min(held_from_ & 0x1FFU, last_y) << twice, y3 = std::min(held_to_ & 0x1FFU, last_y) << twice;
  // A turned picture of bytes has lines half as long.
  const unsigned line = (mode_ & 1) != 0 && (mode_ & 6) != 0 ? 512 : 1024;
  std::uint8_t* const frame = frames_[drawn_ ^ 1U];
  for (unsigned y = y1; y <= y3; ++y) {
    clocks -= 8;
    for (unsigned x = x1; x < x3; ++x) {
      const std::size_t at = (y * line + x * 2) & (kFrame - 2);
      frame[at] = static_cast<std::uint8_t>(held_fill_ >> 8);
      frame[at + 1] = static_cast<std::uint8_t>(held_fill_);
      if (counted && --clocks <= 0)
        return;
    }
  }
}

int SaturnVdp1::command() {
  const std::uint32_t at = address_;
  const std::uint16_t control = read_memory(at);
  current_ = at;
  if ((control & 0x8000) != 0) {
    drawing_ = false;
    ended_ = end_ = true;
    return kCommandClocks;
  }
  int clocks = kCommandClocks;
  if ((control & 0x4000) == 0) {
    if ((control & 15) > 11) { // none such: it stays here
      idle_ = true;
      return clocks;
    }
    clocks += execute(at, control);
  }
  const std::uint32_t link = (read_memory(at + 2) & 0xFFFCU) << 3;
  std::uint32_t next = at + kCommand;
  switch (control >> 12 & 3) {
  case 1:
    next = link;
    jumps_ = next == jumped_to_ ? jumps_ + 1 : 0;
    jumped_to_ = next;
    if (next == at || jumps_ >= kCircle) {
      idle_ = true;
      jumps_ = 0;
    }
    break;
  case 2:
    if (return_ == kNowhere)
      return_ = next;
    next = link;
    break;
  case 3:
    if (return_ != kNowhere)
      next = std::exchange(return_, kNowhere);
    break;
  default:
    break;
  }
  address_ = next & (kMemory - 1);
  return clocks;
}

std::int32_t SaturnVdp1::coordinate(std::uint32_t address) const { return signed13(read_memory(address)); }

SaturnVdp1::Point SaturnVdp1::corner(std::uint32_t address) const {
  return {coordinate(address) + local_.x, coordinate(address + 2) + local_.y};
}

int SaturnVdp1::execute(std::uint32_t address, std::uint16_t control) {
  const auto unsigned13 = [&](std::uint32_t offset) { return read_memory(address + offset) & 0x1FFF; };
  switch (control & 15) {
  case 0:
  case 1:
    return sprite(address, control);
  case 2:
  case 3:
    return textured(address, control,
                    {corner(address + 0x0C), corner(address + 0x10), corner(address + 0x14), corner(address + 0x18)});
  case 4:
    return polygon(address);
  case 5:
  case 7:
    return outline(address, 4);
  case 6:
    return outline(address, 1);
  case 8:
  case 11:
    window_x0_ = unsigned13(0x0C);
    window_y0_ = unsigned13(0x0E);
    window_x1_ = unsigned13(0x14);
    window_y1_ = unsigned13(0x16);
    return 0;
  case 9:
    screen_x_ = unsigned13(0x14);
    screen_y_ = unsigned13(0x16);
    return 0;
  case 10:
    local_ = {coordinate(address + 0x0C), coordinate(address + 0x0E)};
    return 0;
  default:
    return 0;
  }
}

int SaturnVdp1::sprite(std::uint32_t address, std::uint16_t control) {
  const std::uint16_t size = read_memory(address + 0x0A);
  const Point at{coordinate(address + 0x0C), coordinate(address + 0x0E)};
  // From one edge to the other in one direction: the point given is the first edge, the middle or the last.
  const auto span = [](std::int32_t from, unsigned anchor, std::int32_t length, std::int32_t end) {
    switch (anchor) {
    case 0:
      return std::pair{from, end};
    case 1:
      return std::pair{from, from + length};
    case 2:
      return std::pair{from - (length >> 1), from + ((length + 1) >> 1)};
    default:
      return std::pair{from - length, from};
    }
  };
  std::pair<std::int32_t, std::int32_t> x, y;
  if ((control & 15) == 0) {
    x = {at.x, at.x + std::max((size >> 8 & 63) * 8, 1) - 1};
    y = {at.y, at.y + std::max(size & 255, 1) - 1};
  } else {
    x = span(at.x, control >> 8 & 3U, coordinate(address + 0x10), coordinate(address + 0x14));
    y = span(at.y, control >> 10 & 3U, coordinate(address + 0x12), coordinate(address + 0x16));
  }
  const std::int32_t left = x.first + local_.x, right = x.second + local_.x;
  const std::int32_t top = y.first + local_.y, bottom = y.second + local_.y;
  return textured(address, control, {Point{left, top}, {right, top}, {right, bottom}, {left, bottom}});
}

bool SaturnVdp1::outside(std::span<const Point> points) const {
  const auto all = [&](auto&& test) { return std::all_of(points.begin(), points.end(), test); };
  return all([](Point at) { return at.x < 0; }) || all([](Point at) { return at.y < 0; }) ||
         all([&](Point at) { return at.x > screen_x_; }) || all([&](Point at) { return at.y > screen_y_; });
}

bool SaturnVdp1::clipped(Point at, std::uint16_t mode) const {
  if (!in_screen(at))
    return true;
  if ((mode & kWindow) == 0)
    return false;
  const bool out = at.x < window_x0_ || at.x > window_x1_ || at.y < window_y0_ || at.y > window_y1_;
  return out != ((mode & kOutside) != 0);
}

// False if the dot lies where nothing is drawn.
bool SaturnVdp1::plot(Point at, const Brush& brush) {
  const std::uint16_t mode = brush.mode;
  if (clipped(at, mode))
    return false;
  if ((mode & kMesh) != 0 && ((at.x ^ at.y) & 1) != 0)
    return true;
  if ((change_ & 8) != 0) { // every second line, for the two fields of a picture
    if ((at.y & 1) != (change_ >> 2 & 1))
      return true;
    at.y >>= 1;
  }
  std::uint8_t* const frame = frames_[drawn_];
  const auto place =
      static_cast<std::uint32_t>(at.y) * ((mode_ & 7) == 1 ? 1024U : 512U) + static_cast<std::uint32_t>(at.x);
  const std::uint32_t address = ((mode_ & 1) != 0 ? place : place * 2) & (kFrame - 1);
  if ((mode & kMsbOn) != 0) {
    frame[address & ~1U] |= 0x80;
    return true;
  }
  if ((mode_ & 1) != 0) {
    frame[address] = static_cast<std::uint8_t>(brush.colour);
    return true;
  }
  const std::uint16_t colour = (mode & kShaded) != 0 ? brush.shade.blend(brush.colour) : brush.colour;
  std::uint16_t result = colour;
  if ((mode & 3) != 0) {
    const std::uint16_t there = word({frame, kFrame}, address);
    const bool marked = (there & 0x8000) != 0;
    switch (mode & 3) {
    case 1:
      result = marked ? halved(there) : there;
      break;
    case 2:
      result = halved(colour);
      break;
    default:
      if (marked)
        result = static_cast<std::uint16_t>(0x8000 | averaged(colour, there));
      break;
    }
  }
  frame[address] = static_cast<std::uint8_t>(result >> 8);
  frame[address + 1] = static_cast<std::uint8_t>(result);
  return true;
}

// What `plot` does for a line that is `easy`.
inline void SaturnVdp1::plot_easily(Point at, const Brush& brush) {
  if ((change_ & 8) != 0) {
    if ((at.y & 1) != (change_ >> 2 & 1))
      return;
    at.y >>= 1;
  }
  if (bytes()) {
    const std::uint32_t width = (mode_ & 7) == 1 ? 1024 : 512;
    frames_[drawn_][(static_cast<std::uint32_t>(at.y) * width + static_cast<std::uint32_t>(at.x)) & (kFrame - 1)] =
        static_cast<std::uint8_t>(brush.colour);
    return;
  }
  const std::uint16_t colour = (brush.mode & kShaded) != 0 ? brush.shade.blend(brush.colour) : brush.colour;
  const std::uint32_t address =
      ((static_cast<std::uint32_t>(at.y) * 512U + static_cast<std::uint32_t>(at.x)) * 2) & (kFrame - 1);
  std::uint8_t* const dot = frames_[drawn_] + address;
  dot[0] = static_cast<std::uint8_t>(colour >> 8);
  dot[1] = static_cast<std::uint8_t>(colour);
}

bool SaturnVdp1::easy(Point from, Point to, std::uint16_t mode) const {
  const auto drawn_in = [&](Point at) {
    const bool in_window = at.x >= window_x0_ && at.x <= window_x1_ && at.y >= window_y0_ && at.y <= window_y1_;
    return in_screen(at) && ((mode & kWindow) == 0 || (in_window && (mode & kOutside) == 0));
  };
  const bool replaces = (mode & (kMesh | kMsbOn)) == 0 && (bytes() || (mode & 3) == 0);
  return replaces && drawn_in(from) && drawn_in(to);
}

// Whether the chip sees before it draws a line that nothing of it can show.
bool SaturnVdp1::missed(const std::array<Point, 2>& ends, std::uint16_t mode) const {
  if (outside(ends))
    return true;
  if ((mode & (kAllDots | kWindow | kOutside)) != kWindow)
    return false;
  const auto [from, to] = ends;
  return std::max(from.x, to.x) < window_x0_ || std::min(from.x, to.x) > window_x1_ ||
         std::max(from.y, to.y) < window_y0_ || std::min(from.y, to.y) > window_y1_;
}

int SaturnVdp1::line_start(std::uint16_t mode) { return (mode & kAllDots) != 0 ? 8 : 12; }

// Such a line is still drawn as one dot, or as a whole if the command puts the look before it off.
int SaturnVdp1::missed_line(const std::array<Point, 2>& ends, std::uint16_t mode) {
  const auto [from, to] = ends;
  const int dots = (mode & kAllDots) == 0 ? 1 : std::max(std::abs(to.x - from.x), std::abs(to.y - from.y)) + 1;
  return line_start(mode) + dots_clocks(dots, mode);
}

// A dot takes a clock, and five more where what lies under it is read first. About a fifth comes on top of that, half
// as much for dots of a byte.
int SaturnVdp1::dots_clocks(int dots, std::uint16_t mode) {
  const int clocks = dots * ((mode & (kMsbOn | 1)) != 0 ? 6 : 1);
  const int parts = part_clock_ + clocks * (bytes() ? 24 : 48);
  part_clock_ = static_cast<std::uint8_t>(parts & 0xFF);
  return clocks + (parts >> 8);
}

// Both kinds of line stop once they have left the part of the screen that is drawn in, but for a window whose outside
// is drawn. They answer with their time.
int SaturnVdp1::line(Point from, Point to, Brush& brush, bool smooth, bool& plotted) {
  plotted = false;
  if (missed({from, to}, brush.mode))
    return missed_line({from, to}, brush.mode);
  if (quiet_)
    return time_line(from, to, brush, smooth, false, plotted);
  return easy(from, to, brush.mode) ? plain_dots<true>(from, to, brush, smooth, plotted)
                                    : plain_dots<false>(from, to, brush, smooth, plotted);
}

// Whether a line of the texture has two codes that end it. They don't count where it is shrunk by leaving texels out,
// which is decided with the line's length.
bool SaturnVdp1::may_stop(const Brush& brush) const {
  const unsigned format = brush.mode >> 3 & 7;
  if ((brush.mode & kNoEndCodes) != 0)
    return false;
  const std::int32_t width = std::max(brush.width, 1);
  const auto place = static_cast<std::uint32_t>(brush.row * width);
  unsigned ends = 0;
  for (std::uint32_t at = 0; at < static_cast<std::uint32_t>(width) && ends < 2; ++at) {
    ends += is_end_code(brush, format, place + at) ? 1 : 0; // a texture without lines begins before its place
  }
  return ends >= 2;
}

inline bool SaturnVdp1::is_end_code(const Brush& brush, unsigned format, std::uint32_t place) const {
  if (format < 2)
    return (texel(brush.characters + (place >> 1)) >> ((place & 1) != 0 ? 0 : 4) & 15) == 15;
  if (format == 5)
    return read_memory((brush.characters & ~15U) + place * 2) == 0x7FFF;
  return texel(brush.characters + place) == 0xFF;
}

int SaturnVdp1::time_line(Point from, Point to, const Brush& brush, bool smooth, bool stops, bool& plotted) {
  const std::uint16_t mode = brush.mode;
  LineStepper step(from.x, from.y, to.x, to.y, smooth);
  const std::int32_t width = std::max(brush.width, 1);
  const bool shrink = (mode & kShrink) != 0 && step.dots() < width;
  stops = stops && !shrink;
  const auto inside = [&](Point at) { return !clipped(at, mode); };
  // With both ends where it is drawn in, all of it is, unless the outside of the window is.
  if (!stops && (mode & (kWindow | kOutside)) != (kWindow | kOutside) && inside(from) && inside(to)) {
    plotted = true;
    return line_start(mode) + dots_clocks(smooth ? step.dots() + step.corners() : step.dots(), mode);
  }
  TextureStepper across(step.dots(), brush.mirrored ? width - 1 : 0, brush.mirrored ? 0 : width - 1);
  const unsigned format = mode >> 3 & 7;
  unsigned ends = 0;
  const auto take = [&] {
    ends += is_end_code(brush, format, static_cast<std::uint32_t>(across.value() + brush.row * width)) ? 1 : 0;
  };
  const auto reaches = [&](bool corner) {
    return inside({step.x(), step.y()}) || (smooth && corner && inside({step.extra_x(), step.extra_y()}));
  };
  if (stops)
    take();
  int dots = 0;
  bool corner = false;
  for (step.next(); step.on(); corner = step.next()) {
    if (stops) {
      while (across.due() && ends < 2) {
        across.next_texel();
        take();
      }
      if (ends >= 2)
        break;
      across.next_dot();
    }
    if (reaches(corner))
      plotted = true;
    else if (plotted && (mode & kOutside) == 0)
      break;
    dots += smooth && corner ? 2 : 1;
  }
  if (ends >= 2 && !plotted && (mode & kOutside) == 0)
    for (; step.on() && !plotted; corner = step.next())
      plotted = reaches(corner);
  return line_start(mode) + dots_clocks(dots, mode);
}

template <bool kEasy>
int SaturnVdp1::plain_dots(Point from, Point to, Brush& brush, bool smooth, bool& plotted) {
  LineStepper step(from.x, from.y, to.x, to.y, smooth);
  const bool shaded = (brush.mode & kShaded) != 0;
  if (shaded)
    brush.shade.set(step.dots(), brush.shade_from, brush.shade_to);
  int dots = 0;
  bool corner = false;
  for (step.next(); step.on(); corner = step.next()) {
    bool drew = put<kEasy>({step.x(), step.y()}, brush);
    if (smooth && corner)
      drew |= put<kEasy>({step.extra_x(), step.extra_y()}, brush);
    if (drew)
      plotted = true;
    else if (plotted && (brush.mode & kOutside) == 0)
      break;
    dots += smooth && corner ? 2 : 1;
    if (shaded)
      brush.shade.next();
  }
  return line_start(brush.mode) + dots_clocks(dots, brush.mode);
}

int SaturnVdp1::textured_line(Point from, Point to, Brush& brush, bool& plotted) {
  plotted = false;
  const std::uint16_t mode = brush.mode;
  if (missed({from, to}, mode))
    return missed_line({from, to}, mode);
  if (quiet_)
    return time_line(from, to, brush, true, may_stop(brush), plotted);
  const bool easily = easy(from, to, mode);
  const auto draw = [&]<unsigned kFormat>() {
    return easily ? textured_dots<kFormat, true>(from, to, brush, plotted)
                  : textured_dots<kFormat, false>(from, to, brush, plotted);
  };
  switch (mode >> 3 & 7) {
  case 0:
    return draw.template operator()<0>();
  case 1:
    return draw.template operator()<1>();
  case 2:
    return draw.template operator()<2>();
  case 3:
    return draw.template operator()<3>();
  case 4:
    return draw.template operator()<4>();
  case 5:
    return draw.template operator()<5>();
  default:
    return draw.template operator()<6>();
  }
}

template <unsigned kFormat, bool kEasy>
int SaturnVdp1::textured_dots(Point from, Point to, Brush& brush, bool& plotted) {
  const std::uint16_t mode = brush.mode;
  const std::uint16_t bank = brush.colour;
  LineStepper step(from.x, from.y, to.x, to.y, true);
  const bool shaded = (mode & kShaded) != 0, solid = (mode & kSolid) != 0, codes = (mode & kNoEndCodes) == 0;
  if (shaded)
    brush.shade.set(step.dots(), brush.shade_from, brush.shade_to);

  const std::int32_t width = std::max(brush.width, 1);
  const bool shrink = (mode & kShrink) != 0 && step.dots() < width;
  TextureStepper across(step.dots(), brush.mirrored ? width - 1 : 0, brush.mirrored ? 0 : width - 1, shrink,
                        (change_ & 16) != 0);
  bool clear = true, end_code = false;
  unsigned ends = 0;
  const auto take = [&] {
    const auto place = static_cast<std::uint32_t>(across.value() + brush.row * width);
    unsigned dot = 0, end = 0xFF;
    switch (kFormat) {
    case 0:
    case 1:
      dot = texel(brush.characters + (place >> 1)) >> ((place & 1) != 0 ? 0 : 4) & 15;
      end = 15;
      break;
    case 5:
      dot = read_memory((brush.characters & ~15U) + place * 2);
      end = 0x7FFF;
      break;
    default:
      dot = texel(brush.characters + place);
      break;
    }
    end_code = codes && dot == end;
    if (end_code)
      ++ends;
    clear = kFormat == 5 ? (dot & 0x8000) == 0 : dot == 0;
    switch (kFormat) {
    case 0:
      brush.colour = static_cast<std::uint16_t>((bank & 0xFFF0) | dot);
      break;
    case 1:
      brush.colour = read_memory(bank * 8U + dot * 2);
      break;
    case 2:
      brush.colour = static_cast<std::uint16_t>((bank & 0xFFC0) | (dot & 0x3F));
      break;
    case 3:
      brush.colour = static_cast<std::uint16_t>((bank & 0xFF80) | (dot & 0x7F));
      break;
    case 4:
      brush.colour = static_cast<std::uint16_t>((bank & 0xFF00) | dot);
      break;
    default:
      brush.colour = static_cast<std::uint16_t>(dot);
      break;
    }
  };
  const auto stopped = [&] { return !shrink && ends >= 2; };
  const auto reaches = [&](bool corner) {
    return kEasy || !clipped({step.x(), step.y()}, mode) ||
           (corner && !clipped({step.extra_x(), step.extra_y()}, mode));
  };
  take();
  int dots = 0;
  bool corner = false;
  for (step.next(); step.on(); corner = step.next()) {
    while (across.due() && !stopped()) {
      across.next_texel();
      take();
    }
    if (stopped())
      break;
    across.next_dot();
    bool drew = true;
    if (end_code || (clear && !solid)) {
      drew = reaches(corner);
    } else {
      drew = put<kEasy>({step.x(), step.y()}, brush);
      if (corner)
        drew |= put<kEasy>({step.extra_x(), step.extra_y()}, brush);
    }
    if (drew)
      plotted = true;
    else if (plotted && (mode & kOutside) == 0)
      break;
    dots += corner ? 2 : 1;
    if (shaded)
      brush.shade.next();
  }
  // A line that its end codes stopped before it came into the picture counts as drawn if it would have come there.
  if (stopped() && !plotted && (mode & kOutside) == 0)
    for (; step.on() && !plotted; corner = step.next())
      plotted = reaches(corner);
  brush.colour = bank;
  return line_start(mode) + dots_clocks(dots, mode);
}

namespace {

// Whether a shape's edges cross, so that its lines may leave the picture and come back.
[[nodiscard]] bool crossed(const std::array<std::int32_t, 4>& xs, const std::array<std::int32_t, 4>& ys) {
  unsigned negative = 0;
  for (unsigned at = 0; at < 4; ++at) {
    const unsigned next = (at + 1) & 3, after = (at + 2) & 3;
    const std::int64_t turn = std::int64_t{xs[next] - xs[at]} * (ys[after] - ys[next]) -
                              std::int64_t{ys[next] - ys[at]} * (xs[after] - xs[next]);
    if (turn == 0)
      return false;
    if (turn < 0)
      ++negative;
  }
  return (negative & 3) != 0;
}

// Both edges of a shape, and how many lines are drawn between them.
struct Shape {
  template <class Corners>
  explicit Shape(const Corners& at)
      : steps(greatest(std::abs(signed13(at[3].x - at[0].x)), std::abs(signed13(at[3].y - at[0].y)),
                       std::abs(signed13(at[2].x - at[1].x)), std::abs(signed13(at[2].y - at[1].y))) &
              0xFFF),
        left(at[0].x, at[0].y, at[3].x, at[3].y, steps), right(at[1].x, at[1].y, at[2].x, at[2].y, steps),
        parts(crossed({at[0].x, at[1].x, at[2].x, at[3].x}, {at[0].y, at[1].y, at[2].y, at[3].y}) ? 2 : 1) {}

  std::int32_t steps;
  EdgeStepper left, right;
  int parts;
};

} // namespace

int SaturnVdp1::textured(std::uint32_t address, std::uint16_t control, const std::array<Point, 4>& corners) {
  const std::uint16_t size = read_memory(address + 0x0A);
  Brush brush{.mode = read_memory(address + 0x04), .colour = read_memory(address + 0x06)};
  brush.characters = read_memory(address + 0x08) * 8U;
  brush.width = (size >> 8 & 63) * 8;
  brush.mirrored = (control & 0x10) != 0;
  Shape shape(corners);
  if (outside(corners))
    return (shape.steps + 1) * (line_start(brush.mode) + 1);
  const bool shaded = (brush.mode & kShaded) != 0;
  if (shaded) {
    const std::uint32_t table = read_memory(address + 0x1C) * 8U;
    shape.left.set_shade(read_memory(table), read_memory(table + 6));
    shape.right.set_shade(read_memory(table + 2), read_memory(table + 4));
  }
  const std::int32_t last_row = (brush.width == 0 ? 1 : size & 255) - 1;
  const bool upside_down = (control & 0x20) != 0;
  TextureStepper down(shape.steps + 1, upside_down ? last_row : 0, upside_down ? 0 : last_row);

  constexpr int kColourTable = 16;
  int clocks = (shaded ? kShadeTable : 0) + ((brush.mode >> 3 & 7) == 1 ? kColourTable : 0), parts = 0;
  bool drawing = false;
  for (std::int32_t step = 0; step <= shape.steps; ++step) {
    while (down.due())
      down.next_texel();
    down.next_dot();
    brush.row = down.value();
    if (shaded) {
      brush.shade_from = shape.left.shade();
      brush.shade_to = shape.right.shade();
    }
    bool plotted = false;
    clocks += textured_line({shape.left.x(), shape.left.y()}, {shape.right.x(), shape.right.y()}, brush, plotted);
    if (plotted && !drawing)
      ++parts;
    else if (!plotted && parts >= shape.parts) { // the chip goes on, but nothing more shows
      clocks += (shape.steps - step) * (line_start(brush.mode) + 1);
      break;
    }
    drawing = plotted;
    shape.left.next();
    shape.right.next();
  }
  return clocks;
}

int SaturnVdp1::polygon(std::uint32_t address) {
  const std::array corners{corner(address + 0x0C), corner(address + 0x10), corner(address + 0x14),
                           corner(address + 0x18)};
  Brush brush{.mode = read_memory(address + 0x04), .colour = read_memory(address + 0x06)};
  Shape shape(corners);
  if (outside(corners))
    return (shape.steps + 1) * (line_start(brush.mode) + 1);
  const bool shaded = (brush.mode & kShaded) != 0;
  if (shaded) {
    const std::uint32_t table = read_memory(address + 0x1C) * 8U;
    shape.left.set_shade(read_memory(table), read_memory(table + 6));
    shape.right.set_shade(read_memory(table + 2), read_memory(table + 4));
  }
  int clocks = shaded ? kShadeTable : 0, parts = 0;
  bool drawing = false;
  for (std::int32_t step = 0; step <= shape.steps; ++step) {
    if (shaded) {
      brush.shade_from = shape.left.shade();
      brush.shade_to = shape.right.shade();
    }
    bool plotted = false;
    clocks += line({shape.left.x(), shape.left.y()}, {shape.right.x(), shape.right.y()}, brush, true, plotted);
    if (plotted && !drawing)
      ++parts;
    else if (!plotted && parts >= shape.parts) { // the chip goes on, but nothing more shows
      clocks += (shape.steps - step) * (line_start(brush.mode) + 1);
      break;
    }
    drawing = plotted;
    shape.left.next();
    shape.right.next();
  }
  return clocks;
}

int SaturnVdp1::outline(std::uint32_t address, unsigned lines) {
  Brush brush{.mode = read_memory(address + 0x04), .colour = read_memory(address + 0x06)};
  const std::uint32_t table = read_memory(address + 0x1C) * 8U;
  int clocks = 0;
  for (unsigned at = 0; at < lines; ++at) {
    const unsigned next = (at + 1) & 3;
    brush.shade_from = read_memory(table + at * 2);
    brush.shade_to = read_memory(table + next * 2);
    bool plotted = false;
    clocks += line(corner(address + 0x0C + at * 4), corner(address + 0x0C + next * 4), brush, false, plotted);
  }
  return clocks;
}

void SaturnVdp1::sync_state(emu::StateArchive& archive) {
  settle();
  archive.section("VDP1", 2, [this, &archive] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("frame 0", std::span(frames_[0], kFrame));
    archive.sync_array("frame 1", std::span(frames_[1], kFrame));
    archive.sync("drawn", drawn_);
    archive.sync("mode", mode_);
    archive.sync("change", change_);
    archive.sync("trigger", trigger_);
    archive.sync("fill", fill_);
    archive.sync("fill from", fill_from_);
    archive.sync("fill to", fill_to_);
    archive.sync("held fill", held_fill_);
    archive.sync("held from", held_from_);
    archive.sync("held to", held_to_);
    archive.sync("change written", change_written_);
    archive.sync("blank erase", blank_erase_);
    archive.sync("picture erase", picture_erase_);
    archive.sync("ended", ended_);
    archive.sync("ended before", ended_before_);
    archive.sync("address", address_);
    archive.sync("current", current_);
    archive.sync("last", last_);
    archive.sync("return", return_);
    archive.sync("drawing", drawing_);
    archive.sync("end", end_);
    archive.sync("idle", idle_);
    archive.sync("jumped to", jumped_to_);
    archive.sync("jumps", jumps_);
    archive.sync("spent", spent_);
    archive.sync("part clock", part_clock_);
    archive.sync("screen x", screen_x_);
    archive.sync("screen y", screen_y_);
    archive.sync("window x0", window_x0_);
    archive.sync("window y0", window_y0_);
    archive.sync("window x1", window_x1_);
    archive.sync("window y1", window_y1_);
    archive.sync("local x", local_.x);
    archive.sync("local y", local_.y);
    if (archive.is_reading()) {
      drawn_ &= 1;
      address_ &= kMemory - kCommand;
      if (aside_ != nullptr) {
        static_cast<State&>(aside_->chip) = *this;
        aside_->chip.memory_ = memory_;
      }
    }
  });
}

} // namespace vitrine::devices
