// SPDX-License-Identifier: GPL-3.0-only AND GPL-3.0-or-later
// Copyright (C) jsgroth and contributors (the files name no authors)
// Derived from: jgenesis @ 0c8b052428 backend/s32x-core/src/{bus,registers,vdp,pwm,api}.rs (the maps, the accesses'
// times, the picture's times, the FIFOs, the interrupts, the pulses)
// Modifications: Copyright (C) 2026 Vitrine contributors

#include "cores/megadrive/mega_32x.h"

#include "common/least.h"
#include "devices/cpu/sh2/sh7604.h"
#include "devices/cpu/sh2/sh7604_recompiler.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace vitrine::cores::megadrive {
namespace {

constexpr std::int64_t kNever = devices::kSh2Never;
constexpr std::uint16_t kNothing = 0xFFFF;

void put_lanes(std::uint16_t& word, std::uint16_t value, int lanes) {
  const unsigned mask = ((lanes & 2) != 0 ? 0xFF00U : 0U) | ((lanes & 1) != 0 ? 0x00FFU : 0U);
  word = static_cast<std::uint16_t>((word & ~mask) | (value & mask));
}
std::uint16_t with_lanes(std::uint16_t word, std::uint16_t value, int lanes) {
  put_lanes(word, value, lanes);
  return word;
}

// Eight words that go from the 68000 to the SH-2s in two halves: one is filled while the other is emptied.
class Queue {
public:
  void clear() { *this = {}; }
  void push(std::uint16_t value) {
    words_[put_ & 7] = value;
    if ((++put_ & 3) == 0) {
      ready_[((put_ - 1U) & 7) >> 2] = true;
    }
  }
  std::uint16_t pop() {
    const std::uint16_t value = words_[taken_ & 7];
    if ((++taken_ & 3) == 0) {
      ready_[((taken_ - 1U) & 7) >> 2] = false;
    }
    return value;
  }
  [[nodiscard]] bool empty() const { return !ready_[(taken_ & 7) >> 2]; }
  [[nodiscard]] bool full() const { return ready_[(put_ & 7) >> 2]; }
  void sync_state(emu::StateArchive& archive) {
    archive.sync_array("words", std::span(words_));
    archive.sync_array("ready", std::span(ready_));
    archive.sync("put", put_);
    archive.sync("taken", taken_);
  }

private:
  std::array<std::uint16_t, 8> words_{};
  std::array<bool, 2> ready_{};
  std::uint8_t put_ = 0;
  std::uint8_t taken_ = 0;
};

// Three widths that wait for their pulses.
class Widths {
public:
  static constexpr std::uint8_t kSize = 3;
  void clear() { *this = {}; }
  void push(std::uint16_t value) {
    if (count_ == kSize) { // the oldest is lost
      std::shift_left(values_.begin(), values_.end(), 1);
      --count_;
    }
    values_[count_++] = value;
  }
  // The last one again if there is no other.
  std::uint16_t next() {
    if (count_ != 0) {
      last_ = values_[0];
      std::shift_left(values_.begin(), values_.end(), 1);
      --count_;
    }
    return last_;
  }
  [[nodiscard]] bool empty() const { return count_ == 0; }
  [[nodiscard]] bool full() const { return count_ == kSize; }
  void sync_state(emu::StateArchive& archive) {
    archive.sync_array("values", std::span(values_));
    archive.sync("count", count_);
    archive.sync("last", last_);
  }

private:
  std::array<std::uint16_t, kSize> values_{};
  std::uint8_t count_ = 0;
  std::uint16_t last_ = 0;
};

struct Interrupts {
  bool reset = false;
  bool blank = false;
  bool line = false;
  bool command = false;
  bool pulses = false;
  std::uint8_t enabled = 0; // 8 the blank's, 4 the lines', 2 the command's, 1 the pulses'

  [[nodiscard]] int level() const {
    return reset                           ? 14
           : blank && (enabled & 8) != 0   ? 12
           : line                          ? 10
           : command && (enabled & 2) != 0 ? 8
           : pulses                        ? 6
                                           : 0;
  }
  void sync_state(emu::StateArchive& archive) {
    archive.sync("reset", reset);
    archive.sync("blank", blank);
    archive.sync("line", line);
    archive.sync("command", command);
    archive.sync("pulses", pulses);
    archive.sync("enabled", enabled);
  }
};

} // namespace

class Mega32x::Unit final {
public:
  using Cpu = devices::Sh7604<Unit>;

  Unit(const Roms& roms, Cartridge& cartridge, bool pal, devices::StereoSynth& synth)
      : cartridge_(cartridge), pal_(pal), synth_(synth), vectors_(roms.vectors.begin(), roms.vectors.end()) {
    boot_[0].assign(roms.master.begin(), roms.master.end());
    boot_[1].assign(roms.slave.begin(), roms.slave.end());
    vectors_.resize(kVectorBytes, 0xFF);
    boot_[0].resize(kMasterBytes, 0xFF);
    boot_[1].resize(kSlaveBytes, 0xFF);
    master_.look_for_waiting(true);
    slave_.look_for_waiting(true);
  }

  // ---- times: the crystal's clocks outside, the SH-2s' inside ----
  [[nodiscard]] static std::int64_t own_time(std::int64_t crystal) { return crystal / 7 * 3 + crystal % 7 * 3 / 7; }

  void power_on(std::int64_t crystal) {
    const std::int64_t now = own_time(crystal);
    std::ranges::fill(memory_, std::uint16_t{0});
    std::ranges::fill(buffers_, std::uint16_t{0});
    colours_.fill(0);
    std::ranges::fill(lines_, std::uint16_t{0});
    blank_picture_ = shown_blank_ = true;
    reached_ = now;
    enabled_ = false;
    held_ = false;
    own_picture_ = false;
    bank_ = 0;
    ports_.fill(0);
    television_ = 0;
    interrupts_ = {};
    line_vector_ = {}; // whatever the ROM has there (testpico, on the console)
    rom_to_console_ = request_bit_ = passing_ = false;
    source_ = target_ = 0;
    length_ = kNothing;
    taken_words_ = 0;
    queue_.clear();
    stalled_ = false;
    bus_free_ = now;
    refresh_ = now;
    video_ = {};
    latched_ = {};
    raster_ = {};
    pulses_ = {};
    make_sound(now, 0, 0);
    master_.power_on(now);
    slave_.power_on(now);
    set_levels();
    set_requests();
  }

  void reset(std::int64_t crystal) {
    run_to(crystal);
    enabled_ = false;
    for (Interrupts& each : interrupts_) {
      each.reset = true;
    }
    set_levels();
  }

  void begin_frame(std::int64_t crystal) { frame_start_ = own_time(crystal); }
  void set_level(int level) { gain_ = level; }
  void use_recompiler(bool on) {
    for (const auto& [code, cpu] : {std::pair{&master_code_, &master_}, std::pair{&slave_code_, &slave_}}) {
      if (!on) {
        code->reset();
      } else if (*code == nullptr) {
        if (auto made = std::make_unique<Recompiler>(*cpu, *this); made->available()) {
          *code = std::move(made);
        }
      }
    }
  }

  void run_to(std::int64_t crystal) {
    const std::int64_t end = own_time(crystal);
    while (reached_ < end) {
      const std::int64_t next = least(end, raster_.blank, raster_.latch, raster_.draw, pulses_.next);
      if (next > reached_) {
        run_processors(next);
        reached_ = next;
      }
      run_events();
    }
  }

  // ---- the picture's times ----
  void end_line(int next, std::int64_t crystal) {
    // The gap is as long as with 320 dots, whatever the console draws.
    constexpr int kToBlank = 22 * 8;
    constexpr int kToLatch = 76 * 8;
    constexpr int kToDraw = 860;
    run_to(crystal);
    const std::int64_t now = std::max(reached_, own_time(crystal));
    raster_.next = next;
    raster_.gap = now;
    raster_.blank = now + own_time(kToBlank);
    raster_.latch = now + own_time(kToLatch);
    raster_.draw = now + own_time(kToDraw);
    raster_.in_gap = true;
    if (next == kLastLine) { // the first interrupt comes before the first line
      raster_.lines_ask = true;
    }
    if ((raster_.lines_ask && (next == 0 || next <= lines(latched_))) || video_.blank_lines_ask) {
      if (raster_.count == 0) {
        raster_.count = video_.interval;
        for (Interrupts& each : interrupts_) {
          each.line = each.line || (each.enabled & 4) != 0;
        }
        set_levels();
      } else {
        --raster_.count;
      }
    }
  }

  // ---- the console's side ----
  std::uint16_t read(std::uint32_t address, std::uint16_t open, std::int64_t crystal) {
    if (!enabled_) {
      return address < 0x800000 ? cartridge_.read(address, open) : open;
    }
    if (address < kVectorBytes) {
      return address >= 0x70 && address < 0x74
                 ? static_cast<std::uint16_t>(line_vector_[address & 2] << 8 | line_vector_[(address & 2) + 1])
                 : static_cast<std::uint16_t>(vectors_[address] << 8 | vectors_[address + 1]);
    }
    if (address < 0x800000) {
      return rom_to_console_ ? cartridge_.read(address, open) : open;
    }
    if (address >= 0x840000 && address < 0x880000) {
      run_to(crystal);
      return own_picture_ ? kNothing : hidden_buffer()[address >> 1 & 0xFFFF];
    }
    if (address >= 0x880000 && !rom_to_console_) {
      return cartridge_.read(cartridge_place(address), open);
    }
    return open;
  }
  void write(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t crystal) {
    if (!enabled_) {
      if (address < 0x800000) {
        cartridge_.write(address, value, lanes);
      }
    } else if (address < kVectorBytes) {
      if (address >= 0x70 && address < 0x74) {
        if ((lanes & 2) != 0) {
          line_vector_[address & 2] = static_cast<std::uint8_t>(value >> 8);
        }
        if ((lanes & 1) != 0) {
          line_vector_[(address & 2) + 1] = static_cast<std::uint8_t>(value);
        }
      }
    } else if (address < 0x800000) {
      if (rom_to_console_) {
        run_to(crystal);
        cartridge_.write(address, value, lanes);
      }
    } else if (address >= 0x840000 && address < 0x880000) {
      run_to(crystal);
      if (!own_picture_) {
        write_buffer(address, value, lanes);
      }
    } else if (address >= 0x880000 && !rom_to_console_) {
      run_to(crystal);
      cartridge_.write(cartridge_place(address), value, lanes);
    }
  }

  std::uint16_t read_register(std::uint32_t address, std::uint16_t open, std::int64_t crystal) {
    if (address >= 0xA130EC && address < 0xA130F0) {
      return address == 0xA130EC ? 0x4D41 : 0x5253; // MARS
    }
    run_to(crystal);
    const std::uint32_t offset = address & 0x3FE;
    if (offset < 0x100) {
      return open;
    }
    if (offset < 0x130) {
      return read_console_register(offset & 0x3F);
    }
    if (offset < 0x140) {
      return read_pulses(offset & 0xF);
    }
    if (offset >= 0x180 && offset < 0x190) {
      return own_picture_ ? kNothing : read_video(offset & 0xF);
    }
    if (offset >= 0x200) {
      return own_picture_ ? kNothing : colours_[offset >> 1 & 0xFF];
    }
    return open;
  }
  void write_register(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t crystal) {
    if (address < 0xA15100) {
      return;
    }
    run_to(crystal);
    const std::uint32_t offset = address & 0x3FE;
    if (offset < 0x130) {
      write_console_register(offset & 0x3F, value, lanes);
    } else if (offset < 0x140) {
      write_pulses(offset & 0xF, value, lanes, true);
    } else if (own_picture_) {
      return;
    } else if (offset >= 0x180 && offset < 0x190) {
      write_video(offset & 0xF, value, lanes);
    } else if (offset >= 0x200) {
      put_lanes(colours_[offset >> 1 & 0xFF], value, lanes);
    }
  }

  // ---- the SH-2s' side ----
  [[nodiscard]] std::int64_t sh2_limit(const Cpu& /*cpu*/) const { return stalled_ ? 0 : turn_end_; }
  std::uint32_t sh2_read(Cpu& cpu, std::uint32_t address, int bytes, std::int64_t& time) {
    if (address >= 0x06000000 && address < 0x08000000) {
      time = take_bus(time, kMemoryRead); // whatever the size
      if (address >= 0x06040000) {
        return 0;
      }
      const std::size_t at = address >> 1 & (kMemoryWords - 1);
      return bytes == 4   ? std::uint32_t{memory_[at]} << 16 | memory_[at + 1]
             : bytes == 2 ? memory_[at]
                          : byte_of(memory_[at], address);
    }
    if (bytes == 4) {
      const std::uint32_t high = read_word(cpu, address, 3, time);
      return high << 16 | read_word(cpu, address + 2, 3, time);
    }
    const std::uint16_t word = read_word(cpu, address & ~1U, bytes == 2 ? 3 : (address & 1) != 0 ? 1 : 2, time);
    return bytes == 2 ? word : byte_of(word, address);
  }
  void sh2_lock(Cpu& /*cpu*/) { asks_lock_ = true; }
  void sh2_read_line(Cpu& cpu, std::uint32_t address, std::span<std::uint32_t, 4> line, std::int64_t& time) {
    if (address >= 0x06000000 && address < 0x06040000) {
      time = take_bus(time, kMemoryRead);
      const std::size_t at = address >> 1 & (kMemoryWords - 1);
      for (std::size_t index = 0; index < line.size(); ++index) {
        line[index] = std::uint32_t{memory_[at + index * 2]} << 16 | memory_[at + index * 2 + 1];
      }
      return;
    }
    for (std::uint32_t& word : line) {
      word = sh2_read(cpu, address, 4, time);
      address += 4;
    }
  }
  void sh2_write(Cpu& cpu, std::uint32_t address, std::uint32_t value, int bytes, std::int64_t& time) {
    const auto low = static_cast<std::uint16_t>(value);
    if (address >= 0x06000000 && address < 0x08000000) {
      time = take_bus(time, kMemoryWrite);
      if (address >= 0x06040000) {
        return;
      }
      std::uint16_t* const at = &memory_[address >> 1 & (kMemoryWords - 1)];
      if (bytes == 4) {
        at[0] = static_cast<std::uint16_t>(value >> 16);
        at[1] = low;
      } else {
        put_lanes(*at, bytes == 2 ? low : twice(value), bytes == 2 ? 3 : (address & 1) != 0 ? 1 : 2);
      }
      return;
    }
    if (bytes == 4) {
      write_word(cpu, address, static_cast<std::uint16_t>(value >> 16), 3, time);
      write_word(cpu, address + 2, low, 3, time);
    } else if (bytes == 2) {
      write_word(cpu, address, low, 3, time);
    } else {
      write_word(cpu, address & ~1U, twice(value), (address & 1) != 0 ? 1 : 2, time);
    }
  }
  std::uint8_t sh2_vector(Cpu& /*cpu*/, int level) {
    return static_cast<std::uint8_t>(64 + level / 2); // the 32X drives no vector: a program that asks is wrong
  }
  void sh2_transferred(Cpu& /*cpu*/, int channel) {
    if (channel == 1) {
      pulses_.request = false;
      set_requests();
    }
  }
  void sh2_sent(Cpu& cpu, std::uint8_t value) { (cpu.slave() ? master_ : slave_).receive(value); }

  // ---- the picture ----
  [[nodiscard]] std::span<const std::uint16_t> line(int index) const {
    if (shown_blank_ || index < 0 || index >= kMostLines) {
      return {};
    }
    return std::span(lines_).subspan(static_cast<std::size_t>(index) * kWidth, kWidth);
  }

  // ---- for the tools ----
  std::span<std::uint16_t> memory() { return memory_; }
  std::span<std::uint16_t> frame_buffers() { return buffers_; }
  std::span<std::uint16_t> colours() { return colours_; }
  [[nodiscard]] std::uint16_t peek(std::uint32_t address) {
    if (enabled_ && address >= 0x840000 && address < 0x880000) {
      return hidden_buffer()[address >> 1 & 0xFFFF];
    }
    return read(address, kNothing, 0);
  }

  void sync_state(emu::StateArchive& archive);

private:
  using Recompiler = devices::Sh7604Recompiler<Unit>;

  // Clocks of the SH-2s; a long word is two accesses save in the memory, whose reads are always of eight words.
  static constexpr int kPlain = 1;
  static constexpr int kCartridge = 8;
  static constexpr int kPicture = 5;
  static constexpr int kPictureWrite = 3;
  static constexpr int kMemoryRead = 10;
  static constexpr int kMemoryWrite = 2;
  static constexpr std::size_t kMemoryWords = 0x20000;
  static constexpr std::size_t kBufferWords = 0x10000;
  static constexpr int kLastLine = 0x1FF; // by the console's counter

  struct Video {
    std::uint8_t mode = 0; // 1 by palette, 2 by colour, 3 by runs
    bool tall = false;
    bool over = false;  // what has bit 15 set is under the console's picture, and not over it
    bool shift = false; // a dot to the left
    std::uint8_t fill_length = 0;
    std::uint16_t fill_place = 0;
    std::uint8_t chosen = 0; // the buffer to show
    std::uint8_t interval = 0;
    bool interval_written = false;
    bool blank_lines_ask = false;
    // Not registers
    std::uint8_t shown = 0;
    std::int64_t filled = 0; // when the last filling ends
    std::array<std::int64_t, 4> queued{};
  };
  struct Raster {
    int next = 0; // the line after the gap
    std::int64_t gap = 0;
    std::int64_t blank = kNever;
    std::int64_t latch = kNever;
    std::int64_t draw = kNever;
    bool in_gap = false;
    bool in_blank = false;
    bool lines_ask = true;
    std::uint8_t count = 0;
  };
  struct Pulses {
    std::uint8_t control = 0; // two bits each for the left and the right, 80h asks for DMA
    std::uint8_t interval = 0;
    std::uint16_t period = 0;
    Widths left;
    Widths right;
    std::uint8_t count = 16;
    bool request = false;
    std::int64_t next = kNever;
  };

  static constexpr int lines(const Video& video) { return video.tall ? 240 : 224; }
  static std::uint32_t byte_of(std::uint16_t word, std::uint32_t address) {
    return (address & 1) != 0 ? word & 0xFFU : word >> 8;
  }
  static std::uint16_t twice(std::uint32_t value) {
    return static_cast<std::uint16_t>((value & 0xFF) << 8 | (value & 0xFF));
  }

  // ---- time ----
  // Both share one bus. What one does in its cache is nobody else's business, so it goes on by itself; but before it
  // uses the bus the other gets as far, so that each sees what the other wrote at its time and waits for its turn.
  void run_processors(std::int64_t end) {
    if (held_) {
      master_.set_time(end);
      slave_.set_time(end);
      return;
    }
    while (!stalled_ && std::min(master_.time(), slave_.time()) < end) {
      second_ = slave_.time() < master_.time();
      leads_ = true;
      run_processor(second_, end);
      leads_ = false;
    }
    if (stalled_) {
      master_.set_time(end);
      slave_.set_time(end);
    }
  }
  void run_processor(bool second, std::int64_t end) {
    Cpu& cpu = second ? slave_ : master_;
    Recompiler* const code = (second ? slave_code_ : master_code_).get();
    turn_end_ = end;
    while (cpu.time() < end && !stalled_) {
      if (cpu.waits() && cpu.wait_until(end)) {
        break;
      }
      if (code != nullptr) {
        code->run();
      } else {
        cpu.step();
      }
    }
  }
  // For an access at `time`. The other one's next may come at the end of an instruction that began before it: then this
  // one has its place on the bus already.
  void bring_up_other(std::int64_t time, int clocks) {
    leads_ = false;
    wants_ = {.time = time, .clocks = clocks};
    const std::int64_t end = turn_end_;
    run_processor(!second_, time);
    turn_end_ = end;
    leads_ = true;
  }
  void run_events() {
    if (raster_.blank <= reached_) {
      raster_.blank = kNever;
      change_blank();
    }
    if (raster_.latch <= reached_) {
      raster_.latch = kNever;
      latched_ = video_;
      if (video_.mode == 0) {
        video_.shown = video_.chosen;
      }
    }
    if (raster_.draw <= reached_) {
      raster_.draw = kNever;
      raster_.in_gap = false;
      if (video_.interval_written && (video_.blank_lines_ask || raster_.next <= lines(latched_))) {
        raster_.count = video_.interval;
        video_.interval_written = false;
      }
      if (raster_.next < lines(latched_)) {
        draw_line(raster_.next);
      }
    }
    if (pulses_.next <= reached_) {
      next_pulse();
    }
  }
  std::int64_t take_bus(std::int64_t time, int clocks) {
    const bool locks = std::exchange(asks_lock_, false);
    if (std::exchange(locked_, false)) { // nobody comes between
      bus_free_ = std::max(time, bus_free_) + clocks;
      return bus_free_;
    }
    time = wait_for_bus(time, clocks);
    locked_ = locks;
    return time;
  }
  // The memory's refresh takes the bus from everybody. The boot program sets it up: MCR 0AB8h, RTCSR 8, RTCOR 59h. By
  // the SH7604's manual (figure 7.25) that is every 4 * 89 clocks, one for the precharge, one for the command, and 3
  // + 2.
  void refresh(std::int64_t time) {
    constexpr int kEvery = 4 * 89;
    constexpr int kTakes = 1 + 1 + 3 + 2;
    if (time >= refresh_) {
      const std::int64_t last = refresh_ + (time - refresh_) / kEvery * kEvery;
      bus_free_ = std::max(bus_free_, last) + kTakes;
      refresh_ = last + kEvery;
    }
  }
  std::int64_t wait_for_bus(std::int64_t time, int clocks) {
    refresh(time);
    if (leads_ && (second_ ? master_ : slave_).time() < time) {
      bring_up_other(time, clocks);
      if (wants_.time == kNever) {
        return wants_.end;
      }
      wants_.time = kNever;
    } else if (time >= wants_.time) {
      wants_.end = bus_free_ = std::max(wants_.time, bus_free_) + wants_.clocks;
      wants_.time = kNever;
    }
    bus_free_ = std::max(time, bus_free_) + clocks;
    return bus_free_;
  }

  void change_blank() {
    // The console's counter jumps in the blank; with 240 lines at 60 pictures it never gets that far.
    const bool begins = raster_.next == lines(latched_) || (raster_.next > 0x180 && raster_.next < kLastLine);
    if (begins && !raster_.in_blank) {
      raster_.in_blank = true;
      raster_.lines_ask = false;
      video_.shown = video_.chosen;
      shown_blank_ = blank_picture_;
      for (Interrupts& each : interrupts_) {
        each.blank = true;
      }
      set_levels();
    } else if (raster_.next == 0) {
      raster_.in_blank = false;
      raster_.lines_ask = true;
      blank_picture_ = true;
      for (Interrupts& each : interrupts_) {
        each.blank = false;
      }
      set_levels();
    }
  }

  void set_levels() {
    master_.set_interrupt(interrupts_[0].level());
    slave_.set_interrupt(interrupts_[1].level());
  }
  void set_requests() {
    for (Cpu* cpu : {&master_, &slave_}) {
      cpu->set_request(0, !queue_.empty());
      cpu->set_request(1, pulses_.request);
    }
  }

  // ---- the registers that both sides have ----
  std::uint16_t read_console_register(std::uint32_t offset) {
    switch (offset) {
    case 0x00:
      return static_cast<std::uint16_t>((own_picture_ ? 0x8000 : 0) | 0x80 | (held_ ? 0 : 2) | (enabled_ ? 1 : 0));
    case 0x02:
      return static_cast<std::uint16_t>((interrupts_[1].command ? 2 : 0) | (interrupts_[0].command ? 1 : 0));
    case 0x04:
      return bank_;
    case 0x06:
      return static_cast<std::uint16_t>((queue_.full() ? 0x80 : 0) | request_bits());
    case 0x1A:
      return television_;
    default:
      return read_shared(offset);
    }
  }
  [[nodiscard]] unsigned request_bits() const {
    return (passing_ ? 4U : 0U) | (request_bit_ ? 2U : 0U) | (rom_to_console_ ? 1U : 0U);
  }
  [[nodiscard]] std::uint16_t read_shared(std::uint32_t offset) const {
    switch (offset) {
    case 0x08:
      return static_cast<std::uint16_t>(source_ >> 16);
    case 0x0A:
      return static_cast<std::uint16_t>(source_);
    case 0x0C:
      return static_cast<std::uint16_t>(target_ >> 16);
    case 0x0E:
      return static_cast<std::uint16_t>(target_);
    case 0x10:
      return length_;
    default:
      return offset >= 0x20 && offset < 0x30 ? ports_[offset >> 1 & 7] : std::uint16_t{0};
    }
  }

  void write_console_register(std::uint32_t offset, std::uint16_t value, int lanes) {
    const bool low = (lanes & 1) != 0;
    switch (offset) {
    case 0x00:
      if ((lanes & 2) != 0) {
        own_picture_ = (value & 0x8000) != 0;
      }
      if (low) {
        enabled_ = (value & 1) != 0;
        hold((value & 2) == 0);
      }
      break;
    case 0x02:
      if (low) {
        interrupts_[0].command = (value & 1) != 0;
        interrupts_[1].command = (value & 2) != 0;
        set_levels();
      }
      break;
    case 0x04:
      if (low) {
        bank_ = value & 3;
      }
      break;
    case 0x06:
      if (low) {
        write_request_control(value);
      }
      break;
    case 0x08:
      if (low) {
        source_ = (source_ & 0xFFFF) | (value & 0xFFU) << 16;
      }
      break;
    case 0x0A:
      source_ = (source_ & 0xFF0000) | (with_lanes(static_cast<std::uint16_t>(source_), value, lanes) & 0xFFFEU);
      break;
    case 0x0C:
      if (low) {
        target_ = (target_ & 0xFFFF) | (value & 0xFFU) << 16;
      }
      break;
    case 0x0E:
      target_ = (target_ & 0xFF0000) | with_lanes(static_cast<std::uint16_t>(target_), value, lanes);
      break;
    case 0x10:
      length_ = with_lanes(length_, value, lanes) & 0xFFFC;
      taken_words_ = 0;
      break;
    case 0x12:
      // Virtua Racing sends a word more than it said: it must not arrive.
      if (passing_ && (length_ == 0 || taken_words_ < length_)) {
        ++taken_words_;
        queue_.push(value);
        set_requests();
      }
      break;
    case 0x1A:
      television_ = with_lanes(television_, value, lanes) & 0x0101;
      break;
    default:
      if (offset >= 0x20) {
        put_lanes(ports_[offset >> 1 & 7], value, lanes);
      }
      break;
    }
  }
  void write_request_control(std::uint16_t value) {
    const bool passes = (value & 4) != 0;
    rom_to_console_ = (value & 1) != 0;
    request_bit_ = (value & 2) != 0;
    if (!rom_to_console_ && stalled_) {
      stalled_ = false;
    }
    if (!passes || !passing_) {
      queue_.clear();
      taken_words_ = 0;
      set_requests();
    }
    passing_ = passes;
  }
  void hold(bool on) {
    if (held_ && !on) {
      master_.reset(reached_);
      slave_.reset(reached_);
      refresh_ = reached_;
      set_levels();
      set_requests();
    }
    held_ = on;
  }

  std::uint16_t read_own_register(Cpu& cpu, std::uint32_t offset) {
    switch (offset) {
    case 0x00:
      return static_cast<std::uint16_t>((own_picture_ ? 0x8000 : 0) | (enabled_ ? 0x200 : 0) |
                                        (cartridge_.present() ? 0 : 0x100) | (video_.blank_lines_ask ? 0x80 : 0) |
                                        interrupts_[index_of(cpu)].enabled);
    case 0x04:
      return video_.interval;
    case 0x06:
      return static_cast<std::uint16_t>((queue_.full() ? 0x8000U : 0U) | (queue_.empty() ? 0x4000U : 0U) |
                                        request_bits());
    case 0x12: {
      const std::uint16_t value = queue_.pop();
      --length_;
      --taken_words_;
      if (length_ == 0) {
        passing_ = false;
      }
      set_requests();
      return value;
    }
    default:
      return read_shared(offset);
    }
  }
  void write_own_register(Cpu& cpu, std::uint32_t offset, std::uint16_t value, int lanes) {
    Interrupts& own = interrupts_[index_of(cpu)];
    switch (offset) {
    case 0x00:
      if ((lanes & 2) != 0) {
        own_picture_ = (value & 0x8000) != 0;
      }
      if ((lanes & 1) != 0) {
        own.enabled = value & 0xF;
        video_.blank_lines_ask = (value & 0x80) != 0;
      }
      break;
    case 0x04:
      if ((lanes & 1) != 0) {
        video_.interval = static_cast<std::uint8_t>(value);
        video_.interval_written = true;
      }
      break;
    case 0x14:
      own.reset = false;
      break;
    case 0x16: // measured: it stays while it isn't let through
      own.blank = own.blank && (own.enabled & 8) == 0;
      break;
    case 0x18:
      own.line = false;
      break;
    case 0x1A:
      own.command = false;
      break;
    case 0x1C:
      own.pulses = false;
      break;
    default:
      if (offset >= 0x20 && offset < 0x30) {
        put_lanes(ports_[offset >> 1 & 7], value, lanes);
      }
      return;
    }
    set_levels();
  }
  static std::size_t index_of(const Cpu& cpu) { return cpu.slave() ? 1 : 0; }

  // ---- the SH-2s' bus, a word at a time ----
  std::uint16_t read_word(Cpu& cpu, std::uint32_t address, int /*lanes*/, std::int64_t& time) {
    switch (address >> 25 & 3) {
    case 0:
      if (address < 0x4000) {
        time = take_bus(time, kPlain);
        const std::vector<std::uint8_t>& rom = boot_[index_of(cpu)];
        const std::size_t at = address & (rom.size() - 1);
        return static_cast<std::uint16_t>(rom[at] << 8 | rom[at + 1]);
      }
      if (address >= 0x4400) {
        time = take_bus(time, kPlain);
        return 0;
      }
      if (address >= 0x4100) {
        time = take_bus(time, kPicture);
        if (!own_picture_) {
          return kNothing;
        }
        return address >= 0x4200  ? colours_[address >> 1 & 0xFF]
               : address < 0x4110 ? read_video(address & 0xF)
                                  : std::uint16_t{0};
      }
      time = take_bus(time, kPlain);
      return address < 0x4030   ? read_own_register(cpu, address & 0x3F)
             : address < 0x4040 ? read_pulses(address & 0xF)
                                : std::uint16_t{0};
    case 1:
      time = take_bus(time, kCartridge);
      stalled_ = stalled_ || rom_to_console_;
      return cartridge_.present() ? cartridge_.read(address & 0x3FFFFE, kNothing) : kNothing;
    default:
      time = take_bus(time, kPicture);
      return own_picture_ ? hidden_buffer()[address >> 1 & 0xFFFF] : kNothing;
    }
  }
  void write_word(Cpu& cpu, std::uint32_t address, std::uint16_t value, int lanes, std::int64_t& time) {
    switch (address >> 25 & 3) {
    case 0:
      if (address >= 0x4100 && address < 0x4400) {
        time = take_bus(time, kPicture);
        if (!own_picture_) {
          return;
        }
        if (address >= 0x4200) {
          put_lanes(colours_[address >> 1 & 0xFF], value, lanes);
        } else if (address < 0x4110) {
          write_video(address & 0xF, value, lanes);
        }
        return;
      }
      time = take_bus(time, kPlain);
      if (address >= 0x4000 && address < 0x4030) {
        write_own_register(cpu, address & 0x3F, value, lanes);
      } else if (address >= 0x4030 && address < 0x4040) {
        write_pulses(address & 0xF, value, lanes, false);
      }
      return;
    case 1:
      time = take_bus(time, kCartridge);
      return;
    default:
      if (!own_picture_) {
        time = take_bus(time, kPlain);
        return;
      }
      // Four writes wait in the video chip, each for five clocks.
      time = std::max(time, video_.queued[0]);
      time = take_bus(time, kPictureWrite);
      std::shift_left(video_.queued.begin(), video_.queued.end(), 1);
      video_.queued[3] = std::max(video_.queued[2], time) + kPicture;
      write_buffer(address, value, lanes);
      return;
    }
  }

  [[nodiscard]] std::uint32_t cartridge_place(std::uint32_t address) const {
    return address < 0x900000 ? address & 0x7FFFF : std::uint32_t{bank_} << 20 | (address & 0xFFFFF);
  }

  // ---- the video chip ----
  std::span<std::uint16_t> buffer(std::size_t index) {
    return std::span(buffers_).subspan(index * kBufferWords, kBufferWords);
  }
  std::span<std::uint16_t> hidden_buffer() { return buffer(video_.shown ^ 1U); }
  // A byte of nought isn't written, nor either of a word in the second image.
  void write_buffer(std::uint32_t address, std::uint16_t value, int lanes) {
    if ((address & 0x20000) != 0 || lanes != 3) {
      lanes &= ((value & 0xFF00) != 0 ? 2 : 0) | ((value & 0x00FF) != 0 ? 1 : 0);
    }
    put_lanes(hidden_buffer()[address >> 1 & 0xFFFF], value, lanes);
  }
  std::uint16_t read_video(std::uint32_t offset) {
    switch (offset) {
    case 0x0:
      return static_cast<std::uint16_t>((pal_ ? 0 : 0x8000) | (video_.over ? 0x80 : 0) | (video_.tall ? 0x40 : 0) |
                                        video_.mode);
    case 0x2:
      return video_.shift ? 1 : 0;
    case 0x4:
      return video_.fill_length;
    case 0x6:
      return video_.fill_place;
    case 0xA: {
      constexpr int kRefresh = 40;
      const std::int64_t now = std::max(reached_, bus_free_);
      const bool busy = now < video_.filled || (raster_.in_gap && now < raster_.gap + kRefresh);
      return static_cast<std::uint16_t>((raster_.in_blank ? 0x8000 : 0) | (raster_.in_gap ? 0x4000 : 0) |
                                        (raster_.in_blank || raster_.in_gap ? 0x2000 : 0) | (busy ? 2 : 0) |
                                        video_.shown);
    }
    default:
      return 0;
    }
  }
  void write_video(std::uint32_t offset, std::uint16_t value, int lanes) {
    const bool low = (lanes & 1) != 0;
    switch (offset) {
    case 0x0:
      if (low) {
        video_.mode = value & 3;
        video_.tall = (value & 0x40) != 0;
        video_.over = (value & 0x80) != 0;
      }
      break;
    case 0x2:
      if (low) {
        video_.shift = (value & 1) != 0;
      }
      break;
    case 0x4:
      if (low) {
        video_.fill_length = static_cast<std::uint8_t>(value);
      }
      break;
    case 0x6:
      put_lanes(video_.fill_place, value, lanes);
      break;
    case 0x8:
      fill(value);
      break;
    case 0xA:
      if (low) {
        video_.chosen = value & 1;
        if (raster_.in_blank || latched_.mode == 0) {
          video_.shown = video_.chosen;
        }
      }
      break;
    default:
      break;
    }
  }
  // Mortal Kombat II needs it to take its time.
  void fill(std::uint16_t value) {
    const int words = video_.fill_length + 1;
    const std::span<std::uint16_t> to = hidden_buffer();
    for (int count = 0; count < words; ++count) {
      to[video_.fill_place] = value;
      video_.fill_place = static_cast<std::uint16_t>((video_.fill_place & 0xFF00) | ((video_.fill_place + 1) & 0xFF));
    }
    video_.filled = std::max(reached_, bus_free_) + 7 + 3 * words;
  }

  void draw_line(int index) {
    const std::span<std::uint16_t> out = std::span(lines_).subspan(static_cast<std::size_t>(index) * kWidth, kWidth);
    if (index == 0) {
      blank_picture_ = true;
    }
    if (latched_.mode == 0) {
      std::ranges::fill(out, std::uint16_t{0});
      return;
    }
    blank_picture_ = false;
    const std::span<const std::uint16_t> from = buffer(video_.shown);
    std::uint16_t place = from[static_cast<std::size_t>(index)];
    const std::uint16_t turn = latched_.over ? 0x8000 : 0;
    // The shift doesn't work with an address that ends in FFh.
    const int shift = latched_.shift && (place & 0xFF) != 0xFF ? 1 : 0;
    if (latched_.mode == 1) {
      for (int x = 0; x < kWidth; ++x) {
        const int dot = x + shift;
        const std::uint16_t word = from[(place + static_cast<unsigned>(dot >> 1)) & 0xFFFF];
        out[static_cast<std::size_t>(x)] = colours_[(dot & 1) != 0 ? word & 0xFF : word >> 8] ^ turn;
      }
    } else if (latched_.mode == 2) {
      for (std::size_t x = 0; x < out.size(); ++x) {
        out[x] = from[(place + x + static_cast<unsigned>(shift)) & 0xFFFF] ^ turn;
      }
    } else {
      int x = -shift;
      while (x < kWidth) {
        const std::uint16_t word = from[place++];
        const std::uint16_t colour = colours_[word & 0xFF] ^ turn;
        const int end = std::min(kWidth, x + (word >> 8) + 1);
        for (x = std::max(x, 0); x < end; ++x) {
          out[static_cast<std::size_t>(x)] = colour;
        }
        x = end;
      }
    }
  }

  // ---- the sound ----
  [[nodiscard]] bool pulses_run() const {
    const auto runs = [](unsigned way) { return way == 1 || way == 2; };
    return pulses_.period != 1 && (runs(pulses_.control & 3U) || runs(pulses_.control >> 2 & 3U));
  }
  [[nodiscard]] int pulse_period() const { return static_cast<int>((pulses_.period - 1U) & 0xFFF); }
  void set_pulses() {
    if (!pulses_run()) {
      pulses_.next = kNever;
      make_sound(std::max(reached_, frame_start_), 0, 0);
    } else if (pulses_.next == kNever) {
      pulses_.next = reached_ + pulse_period();
    }
  }
  std::uint16_t read_pulses(std::uint32_t offset) const {
    const Pulses& p = pulses_;
    switch (offset) {
    case 0x0:
      return static_cast<std::uint16_t>(p.interval << 8 | p.control);
    case 0x2:
      return p.period;
    case 0x4:
      return static_cast<std::uint16_t>((p.left.full() ? 0x8000 : 0) | (p.left.empty() ? 0x4000 : 0));
    case 0x6:
      return static_cast<std::uint16_t>((p.right.full() ? 0x8000 : 0) | (p.right.empty() ? 0x4000 : 0));
    case 0x8:
      return static_cast<std::uint16_t>((p.left.full() || p.right.full() ? 0x8000 : 0) |
                                        (p.left.empty() && p.right.empty() ? 0x4000 : 0));
    default:
      return 0;
    }
  }
  void write_pulses(std::uint32_t offset, std::uint16_t value, int lanes, bool console) {
    constexpr std::uint16_t kWidthMask = 0xFFF;
    Pulses& p = pulses_;
    switch (offset) {
    case 0x0: // the console can only choose the sides
      if ((lanes & 1) != 0) {
        p.control = static_cast<std::uint8_t>((value & 0x0F) | ((console ? p.control : value) & 0x80));
        if ((p.control & 0x80) == 0) {
          p.request = false;
          set_requests();
        }
      }
      if ((lanes & 2) != 0 && !console) {
        p.interval = value >> 8 & 0xF;
      }
      set_pulses();
      break;
    case 0x2:
      p.period = with_lanes(p.period, value, lanes) & kWidthMask;
      set_pulses();
      break;
    case 0x4:
    case 0x6:
    case 0x8: { // a byte's other half counts as nought
      const auto width = static_cast<std::uint16_t>(with_lanes(0, value, lanes) & kWidthMask);
      if (offset != 0x6) {
        p.left.push(width);
      }
      if (offset != 0x4) {
        p.right.push(width);
      }
      break;
    }
    default:
      break;
    }
  }
  void next_pulse() {
    const std::int64_t now = pulses_.next;
    const int period = pulse_period();
    pulses_.next = now + std::max(period, 1);
    const int left = pulses_.left.next();
    const int right = pulses_.right.next();
    // About its middle: what a loudspeaker doesn't hear is where that lies.
    const auto level = [&](int width) {
      constexpr int kFull = 58'250; // beside the YM2612, whose loudest is 32767 to either side
      return period == 0 ? 0 : std::min(width, period) * kFull / period - kFull / 2;
    };
    const auto side = [&](int way, int own, int other) { return way == 1 ? level(own) : way == 2 ? level(other) : 0; };
    make_sound(now, side(pulses_.control & 3, left, right), side(pulses_.control >> 2 & 3, right, left));
    if (--pulses_.count == 0) {
      pulses_.count = pulses_.interval == 0 ? std::uint8_t{16} : pulses_.interval;
      for (Interrupts& each : interrupts_) {
        each.pulses = each.pulses || (each.enabled & 1) != 0;
      }
      set_levels();
      if ((pulses_.control & 0x80) != 0) {
        pulses_.request = true;
        set_requests();
      }
    }
  }
  void make_sound(std::int64_t now, int left, int right) {
    constexpr int kOwnClocks = 3; // to one of the 68000, by which the sound is made
    constexpr int kGain = 256;
    const auto time = static_cast<std::uint32_t>(std::max<std::int64_t>(now - frame_start_, 0) / kOwnClocks);
    left = left * gain_ / kGain;
    right = right * gain_ / kGain;
    synth_.add_delta(time, left - heard_[0], right - heard_[1]);
    heard_ = {left, right};
  }

  Cartridge& cartridge_;
  const bool pal_;
  devices::StereoSynth& synth_;
  std::vector<std::uint8_t> vectors_;
  std::array<std::vector<std::uint8_t>, 2> boot_;
  Cpu master_{*this, false};
  Cpu slave_{*this, true};
  std::unique_ptr<Recompiler> master_code_, slave_code_;
  std::int64_t turn_end_ = 0; // of the one that runs
  bool second_ = false;       // which one is ahead, while
  bool leads_ = false;        // it runs, and not the other to catch up
  struct Access {
    std::int64_t time = kNever;
    std::int64_t end = 0;
    int clocks = 0;
  } wants_; // of the one ahead, while the other catches up
  bool asks_lock_ = false, locked_ = false; // for TAS, which reads and writes; never from one instruction to the next
  std::vector<std::uint16_t> memory_ = std::vector<std::uint16_t>(kMemoryWords);
  std::vector<std::uint16_t> buffers_ = std::vector<std::uint16_t>(kBufferWords * 2);
  std::array<std::uint16_t, 256> colours_{};
  std::vector<std::uint16_t> lines_ = std::vector<std::uint16_t>(static_cast<std::size_t>(kWidth) * kMostLines);

  std::int64_t reached_ = 0;
  std::int64_t frame_start_ = 0;
  std::int64_t bus_free_ = 0;
  std::int64_t refresh_ = 0; // the next one
  bool stalled_ = false; // an SH-2 wants the cartridge while the console has it

  bool enabled_ = false;
  bool held_ = false;        // the SH-2s are in reset
  bool own_picture_ = false; // the SH-2s have the video chip
  std::uint8_t bank_ = 0;
  std::uint16_t television_ = 0;
  std::array<std::uint8_t, 4> line_vector_{};
  std::array<std::uint16_t, 8> ports_{};
  std::array<Interrupts, 2> interrupts_{};

  // From the 68000 to the SH-2s
  bool rom_to_console_ = false;
  bool request_bit_ = false;
  bool passing_ = false;
  std::uint32_t source_ = 0;
  std::uint32_t target_ = 0;
  std::uint16_t length_ = kNothing;
  std::uint16_t taken_words_ = 0; // that are in the queue
  Queue queue_;

  Video video_{};
  Video latched_{}; // as the line has them
  Raster raster_{};
  bool blank_picture_ = true; // so far
  bool shown_blank_ = true;
  Pulses pulses_{};
  int gain_ = 256;
  std::array<int, 2> heard_{};
};

void Mega32x::Unit::sync_state(emu::StateArchive& archive) {
  const auto sync_video = [&](Video& video) {
    archive.section("video", 1, [&] {
      archive.sync("mode", video.mode);
      archive.sync("tall", video.tall);
      archive.sync("over", video.over);
      archive.sync("shift", video.shift);
      archive.sync("fill_length", video.fill_length);
      archive.sync("fill_place", video.fill_place);
      archive.sync("chosen", video.chosen);
      archive.sync("interval", video.interval);
      archive.sync("interval_written", video.interval_written);
      archive.sync("blank_lines_ask", video.blank_lines_ask);
      archive.sync("shown", video.shown);
      archive.sync("filled", video.filled);
      archive.sync_array("queued", std::span(video.queued));
    });
  };
  archive.section("mega_32x", 1, [&] {
    master_.sync_state(archive);
    slave_.sync_state(archive);
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("buffers", std::span(buffers_));
    archive.sync_array("colours", std::span(colours_));
    archive.sync_array("lines", std::span(lines_));
    archive.sync("reached", reached_);
    archive.sync("frame_start", frame_start_);
    archive.sync("bus_free", bus_free_);
    archive.sync("refresh", refresh_);
    archive.sync("stalled", stalled_);
    archive.sync("enabled", enabled_);
    archive.sync("held", held_);
    archive.sync("own_picture", own_picture_);
    archive.sync("bank", bank_);
    archive.sync("television", television_);
    archive.sync_array("line_vector", std::span(line_vector_));
    archive.sync_array("ports", std::span(ports_));
    for (Interrupts& each : interrupts_) {
      archive.section("interrupts", 1, [&] { each.sync_state(archive); });
    }
    archive.sync("rom_to_console", rom_to_console_);
    archive.sync("request_bit", request_bit_);
    archive.sync("passing", passing_);
    archive.sync("source", source_);
    archive.sync("target", target_);
    archive.sync("length", length_);
    archive.sync("taken_words", taken_words_);
    archive.section("queue", 1, [&] { queue_.sync_state(archive); });
    sync_video(video_);
    sync_video(latched_);
    archive.sync("next", raster_.next);
    archive.sync("gap", raster_.gap);
    archive.sync("blank", raster_.blank);
    archive.sync("latch", raster_.latch);
    archive.sync("draw", raster_.draw);
    archive.sync("in_gap", raster_.in_gap);
    archive.sync("in_blank", raster_.in_blank);
    archive.sync("lines_ask", raster_.lines_ask);
    archive.sync("count", raster_.count);
    archive.sync("blank_picture", blank_picture_);
    archive.sync("shown_blank", shown_blank_);
    archive.sync("pulse_control", pulses_.control);
    archive.sync("pulse_interval", pulses_.interval);
    archive.sync("pulse_period", pulses_.period);
    archive.section("left", 1, [&] { pulses_.left.sync_state(archive); });
    archive.section("right", 1, [&] { pulses_.right.sync_state(archive); });
    archive.sync("pulse_count", pulses_.count);
    archive.sync("pulse_request", pulses_.request);
    archive.sync("pulse_next", pulses_.next);
    archive.sync_array("heard", std::span(heard_));
  });
}

Mega32x::Mega32x(const Roms& roms, Cartridge& cartridge, bool pal, devices::StereoSynth& synth)
    : unit_(std::make_unique<Unit>(roms, cartridge, pal, synth)) {}
Mega32x::~Mega32x() = default;

void Mega32x::power_on(std::int64_t now) { unit_->power_on(now); }
void Mega32x::reset(std::int64_t now) { unit_->reset(now); }
void Mega32x::set_level(int level) { unit_->set_level(level); }
void Mega32x::use_recompiler(bool on) { unit_->use_recompiler(on); }
void Mega32x::begin_frame(std::int64_t frame_start) { unit_->begin_frame(frame_start); }
void Mega32x::run_to(std::int64_t now) { unit_->run_to(now); }
void Mega32x::end_line(int next, std::int64_t now) { unit_->end_line(next, now); }

std::uint16_t Mega32x::read(std::uint32_t address, std::uint16_t open, std::int64_t now) {
  return unit_->read(address, open, now);
}
void Mega32x::write(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now) {
  unit_->write(address, value, lanes, now);
}
bool Mega32x::has_register(std::uint32_t address) {
  return (address >= 0xA130EC && address < 0xA130F0) || (address >= 0xA15100 && address < 0xA15400);
}
std::uint16_t Mega32x::read_register(std::uint32_t address, std::uint16_t open, std::int64_t now) {
  return unit_->read_register(address, open, now);
}
void Mega32x::write_register(std::uint32_t address, std::uint16_t value, int lanes, std::int64_t now) {
  unit_->write_register(address, value, lanes, now);
}

std::span<const std::uint16_t> Mega32x::line(int index) const { return unit_->line(index); }
std::span<std::uint16_t> Mega32x::memory() { return unit_->memory(); }
std::span<std::uint16_t> Mega32x::frame_buffers() { return unit_->frame_buffers(); }
std::span<std::uint16_t> Mega32x::colours() { return unit_->colours(); }
std::uint16_t Mega32x::peek(std::uint32_t address) const { return unit_->peek(address); }

void Mega32x::sync_state(emu::StateArchive& archive) { unit_->sync_state(archive); }

} // namespace vitrine::cores::megadrive
