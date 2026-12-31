// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2025 StrikerX3 and Ymir contributors
// Derived from: Ymir @ d82da4045e libs/ymir-core/src/ymir/hw/vdp/{vdp.cpp,renderer/vdp_renderer_sw.cpp},
// include/ymir/hw/vdp/{vdp2_regs.hpp,vdp2_defs.hpp,vdp_state.hpp}
// Modifications: Copyright (C) 2026 Vitrine contributors

#pragma once

#include "common/ordered_worker.h"
#include "devices/video/saturn_vdp1/vdp1.h"
#include "devices/video/saturn_vdp2/vdp2_picture.h"
#include "emu/state_archive.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vitrine::devices {

// The Saturn's VDP2: four scrolled planes and two turned ones, from its own 512K, over each other and the VDP1's
// picture, with 4K of colours. It also makes the picture's timing, and tells the VDP1 and the console of it.
class SaturnVdp2 {
public:
  static constexpr std::size_t kMemory = SaturnVdp2Picture::kMemory, kColours = SaturnVdp2Picture::kColours;
  static constexpr int kMostDots = SaturnVdp2Picture::kMostDots, kMostLines = SaturnVdp2Picture::kMostLines;

  // What the console does as the picture goes on.
  class Console {
  public:
    virtual void hblank(bool in_vblank, std::int64_t now) = 0;
    virtual void vblank(bool begins, std::int64_t now) = 0;
    // About a millisecond before the picture's end, when the pads are read.
    virtual void before_vblank(std::int64_t now) = 0;

  protected:
    ~Console() = default;
  };

  SaturnVdp2(Console& console, SaturnVdp1& sprites, bool pal);
  void power_on(std::int64_t now);
  void reset(std::int64_t now);

  [[nodiscard]] std::uint16_t read_memory(std::uint32_t offset) const { return word(offset); }
  void write_memory(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] std::uint16_t read_colour(std::uint32_t offset) const;
  void write_colour(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);
  [[nodiscard]] std::uint16_t read(std::uint32_t offset, std::int64_t now);
  void write(std::uint32_t offset, std::uint16_t value, std::uint16_t mask);
  // A light gun saw the beam there, in dots and lines of the picture.
  void latch(unsigned x, unsigned y);

  // In clocks of the processors, whose rate goes with the picture's width.
  void run_to(std::int64_t now) {
    while (next_ <= now)
      step();
  }
  [[nodiscard]] std::int64_t next_event() const { return next_; }
  // The line's clocks were counted at another rate until now.
  void move_time(std::int64_t change) { next_ += change; }

  // Has the picture drawn by a thread of its own, or not. It is the same either way: the thread is only told what
  // happens, in order, and nothing that it does comes back but the dots. Between pictures only.
  void draw_aside(bool aside);
  [[nodiscard]] bool draws_aside() const { return aside_ != nullptr; }
  // Until everything so far is drawn. Needed before `pixels`, before a state is taken, and before anybody else changes
  // the frame buffer that is shown.
  void settle() {
    if (aside_ != nullptr)
      aside_->settle();
  }

  // The picture so far, in ARGB. `finished` counts the pictures.
  [[nodiscard]] std::span<const std::uint32_t> pixels() const { return picture_.pixels(); }
  [[nodiscard]] int dots() const { return dots_; }
  [[nodiscard]] int lines() const { return lines_; }
  [[nodiscard]] unsigned finished() const { return finished_; }
  [[nodiscard]] bool interlaced() const { return (registers_[0] & 0xC0) != 0; }
  [[nodiscard]] int line() const { return line_; }
  [[nodiscard]] bool in_hblank() const { return hblank_; }
  [[nodiscard]] bool in_vblank() const { return vblank_; }

  // For looking at. Who changes them there calls `changed`; the pokes do it themselves.
  [[nodiscard]] std::span<std::uint8_t> memory() { return memory_; }
  [[nodiscard]] std::span<std::uint8_t> colours() { return colours_; }
  void changed() {
    settle();
    picture_.take_all();
  }
  void poke_memory(std::uint32_t at, std::uint8_t value);
  void poke_colour(std::uint32_t at, std::uint8_t value);
  void sync_state(emu::StateArchive& archive);

private:
  enum class Part : std::uint8_t { Picture, RightBorder, LeftBorder };
  enum class Phase : std::uint8_t { Picture, BottomBorder, Blank, Skip, TopBorder, LastLine };

  using Order = SaturnVdp2Picture::Order;
  [[nodiscard]] std::uint16_t reg(unsigned offset) const { return registers_[offset / 2]; }
  [[nodiscard]] unsigned bits(unsigned offset, unsigned from, unsigned count) const {
    return static_cast<unsigned>(reg(offset)) >> from & ((1U << count) - 1);
  }
  [[nodiscard]] bool bit(unsigned offset, unsigned at) const { return (reg(offset) >> at & 1) != 0; }
  [[nodiscard]] std::uint16_t word(std::uint32_t offset) const {
    offset &= kMemory - 2;
    return static_cast<std::uint16_t>(memory_[offset] << 8 | memory_[offset + 1]);
  }
  [[nodiscard]] bool double_density() const { return bits(0x00, 6, 2) == 3; }
  [[nodiscard]] unsigned colour_mode() const { return bits(0x0E, 12, 2); }
  [[nodiscard]] std::size_t colour_place(std::uint32_t offset) const;
  [[nodiscard]] SaturnVdp1::Screen screen() const;
  void tell(const Order& order) {
    if (aside_ != nullptr) {
      aside_->push(order);
    } else {
      picture_.execute(order);
    }
  }
  void tell_colour(std::size_t place);
  void order_line();

  // Timing.
  void step();
  void next_line();
  void begin_phase();
  void set_mode();

  Console& console_;
  SaturnVdp1& sprites_;
  const bool pal_;

  std::vector<std::uint8_t> memory_ = std::vector<std::uint8_t>(kMemory);
  std::array<std::uint8_t, kColours> colours_{};
  std::array<std::uint16_t, SaturnVdp2Picture::kRegisters> registers_{};

  // The beam.
  std::int64_t next_ = 0;
  Part part_ = Part::Picture;
  Phase phase_ = Phase::Picture;
  int line_ = 0;
  bool odd_ = true, second_field_ = false, hblank_ = false, vblank_ = false, latched_ = false;
  bool shown_ = false, back_border_ = false; // as they were at the picture's top
  std::uint8_t mode_ = 0; // the bits of the first register that the timing goes by, as they are taken
  std::uint16_t beam_x_ = 0, beam_y_ = 0x3FF, line_skip_ = 0;
  int dots_ = 320, lines_ = 224;
  unsigned finished_ = 0;

  struct Draw {
    SaturnVdp2Picture& picture;
    void operator()(const Order& order) const { picture.execute(order); }
  };
  SaturnVdp2Picture picture_;
  std::unique_ptr<OrderedWorker<Order, Draw>> aside_; // after the picture, so that it ends first
};

} // namespace vitrine::devices
