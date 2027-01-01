// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/vdp/{vdp.cpp,renderer/vdp_renderer_sw.cpp},
// include/ymir/hw/vdp/{vdp1_regs.hpp,vdp1_defs.hpp,vdp_state.hpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices {

namespace saturn_vdp1 {

struct Point {
  std::int32_t x, y;
};

// All that the chip remembers beside its memories
struct State {
  std::uint8_t drawn_;

  // The registers.
  std::uint8_t mode_, change_, trigger_;
  std::uint16_t fill_, fill_from_, fill_to_;
  // As they were at the last change of the buffers.
  std::uint16_t held_fill_, held_from_, held_to_;
  bool change_written_, blank_erase_, picture_erase_;
  bool ended_, ended_before_;
  std::uint32_t address_, current_, last_, return_;

  bool drawing_, end_;
  // A list that only jumps in a circle.
  bool idle_;
  std::uint32_t jumped_to_, jumps_;
  std::int32_t spent_;
  std::uint8_t part_clock_; // of the time that every dot takes beside its own clock, in 256ths

  std::int32_t screen_x_, screen_y_;
  std::int32_t window_x0_, window_y0_, window_x1_, window_y1_;
  Point local_;
};

} // namespace saturn_vdp1

// The Saturn's VDP1: it draws sprites, polygons and lines from a list of commands in its own 512K into one of two
// frame buffers of 256K, while the VDP2 shows the other.
class SaturnVdp1 : saturn_vdp1::State {
public:
  static constexpr std::size_t kMemory = 0x80000, kFrame = 0x40000;

  // What the picture that the VDP2 makes means for clearing and changing the frame buffers.
  struct Screen {
    bool wide;           // 352 or 704 dots
    bool double_density; // both fields of an interlaced picture hold their own lines
    unsigned lines;      // of the picture
  };

  SaturnVdp1();
  ~SaturnVdp1();
  SaturnVdp1& operator=(const SaturnVdp1&) = delete;

  // Whether the dots are drawn by a thread of its own, if this computer has the processors for it. What can be seen of
  // the chip is the same: how long the drawing takes is worked out here, and who wants the dots waits for them.
  void draw_aside(bool aside, bool whatever_computer = false);
  // Between two pictures: the host may have written to memory().
  void take_memory();
  void power_on();
  void reset();

  // Its three parts of the bus: `mask` names the bits that a write changes.
  [[nodiscard]] std::uint16_t read_memory(std::uint32_t offset) const { return word(memory_, offset & (kMemory - 2)); }
  void write_memory(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] std::uint16_t read_frame(std::uint32_t offset) {
    settle();
    return word({frames_[drawn_], kFrame}, offset & (kFrame - 2));
  }
  void write_frame(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] std::uint16_t read(std::uint32_t offset) const;
  void write(std::uint32_t offset, std::uint16_t value);

  // Draws for as many clocks of the console.
  void run(int clocks);
  [[nodiscard]] bool drawing() const { return drawing_; }
  // Someone else has the memory for that long, and the drawing waits.
  void hold(int clocks) { spent_ += drawing_ ? clocks : 0; }
  // Whether it has come to the end of its list since the last call.
  [[nodiscard]] bool take_end();

  // The picture's end: from here on the frame buffer may be cleared, in the time of the blank lines or, asked for in
  // the frame before, line by line as it was shown.
  void begin_blank();
  void end_picture(const Screen& screen);
  // The end of the blank lines, which took `clocks`: the buffers change places if they are to.
  void end_blank(const Screen& screen, int clocks);

  // For the VDP2.
  [[nodiscard]] std::span<const std::uint8_t> shown() const { return frame(drawn_ ^ 1U); }
  [[nodiscard]] unsigned shown_frame() const { return drawn_ ^ 1U; }
  [[nodiscard]] std::span<const std::uint8_t> frame(unsigned index) const { return {frames_[index], kFrame}; }
  [[nodiscard]] bool bytes() const { return (mode_ & 1) != 0; }
  [[nodiscard]] bool rotated() const { return (mode_ & 2) != 0; }
  [[nodiscard]] bool hdtv() const { return (mode_ & 4) != 0; }

  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  void sync_state(emu::StateArchive& archive);

private:
  using Point = saturn_vdp1::Point;
  struct Brush;
  // The copy of the chip that draws, on a thread of its own, and how it is told what to do
  struct Aside;
  struct Order;
  explicit SaturnVdp1(const SaturnVdp1& console);

  [[nodiscard]] static std::uint16_t word(std::span<const std::uint8_t> bytes, std::uint32_t offset) {
    return static_cast<std::uint16_t>(bytes[offset] << 8 | bytes[offset + 1]);
  }
  [[nodiscard]] std::uint8_t texel(std::uint32_t address) const { return memory_[address & (kMemory - 1)]; }
  [[nodiscard]] std::int32_t coordinate(std::uint32_t address) const;
  [[nodiscard]] Point corner(std::uint32_t address) const;

  void settle();
  void tell(const Order& order);
  void begin();
  int command();
  int execute(std::uint32_t address, std::uint16_t control);
  int sprite(std::uint32_t address, std::uint16_t control);
  int textured(std::uint32_t address, std::uint16_t control, const std::array<Point, 4>& corners);
  int textured_line(Point from, Point to, Brush& brush, bool& plotted);
  // `kEasy`: all of it lies in the part that is drawn in, and its dots replace what is there.
  template <unsigned kFormat, bool kEasy>
  int textured_dots(Point from, Point to, Brush& brush, bool& plotted);
  int polygon(std::uint32_t address);
  int outline(std::uint32_t address, unsigned lines);
  int line(Point from, Point to, Brush& brush, bool smooth, bool& plotted);
  template <bool kEasy>
  int plain_dots(Point from, Point to, Brush& brush, bool smooth, bool& plotted);
  [[nodiscard]] bool easy(Point from, Point to, std::uint16_t mode) const;
  [[nodiscard]] bool outside(std::span<const Point> points) const;
  [[nodiscard]] bool missed(const std::array<Point, 2>& ends, std::uint16_t mode) const;
  [[nodiscard]] static int line_start(std::uint16_t mode);
  int missed_line(const std::array<Point, 2>& ends, std::uint16_t mode);
  // What drawing a line comes to, without its dots. `stops`: two codes in the texture may end it.
  int time_line(Point from, Point to, const Brush& brush, bool smooth, bool stops, bool& plotted);
  [[nodiscard]] bool may_stop(const Brush& brush) const;
  [[nodiscard]] bool is_end_code(const Brush& brush, unsigned format, std::uint32_t place) const;
  int dots_clocks(int dots, std::uint16_t mode);
  [[nodiscard]] bool in_screen(Point at) const {
    return at.x >= 0 && at.x <= screen_x_ && at.y >= 0 && at.y <= screen_y_;
  }
  [[nodiscard]] bool clipped(Point at, std::uint16_t mode) const;
  bool plot(Point at, const Brush& brush);
  void plot_easily(Point at, const Brush& brush);
  template <bool kEasy>
  bool put(Point at, const Brush& brush) {
    if constexpr (kEasy) {
      plot_easily(at, brush);
      return true;
    } else {
      return plot(at, brush);
    }
  }
  void erase(const Screen& screen, bool counted, int clocks);

  std::vector<std::uint8_t> memory_;
  std::vector<std::uint8_t> own_frames_; // both; a copy that draws has none, and uses the console's
  std::array<std::uint8_t*, 2> frames_;
  // While another thread draws, this one only says how long it takes.
  bool quiet_ = false;
  std::unique_ptr<Aside> aside_;
};

} // namespace vitrine::devices
