// SPDX-License-Identifier: BSD-3-Clause AND GPL-3.0-or-later
// Copyright 2020 Soji Yamakawa (CaptainYS, http://www.ysflight.com)
// Derived from: Tsugaru @ 778cfd6898
//               src/towns/crtc/crtc.cpp and render/render.cpp (the registers' meanings and the video memory's
// layouts)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors

#include "cores/fmtowns/video.h"

#include "cores/fmtowns/clock.h"

#include <algorithm>
#include <bit>

namespace vitrine::cores::fmtowns {
namespace {

// The CRTC's registers (FM Towns Technical Databook, pages 141 to 153). Horizontal ones count clocks of the oscillator,
// vertical ones half-lines.
enum Crtc {
  kHsw1 = 0x00, // horizontal sync's end
  kHst = 0x04,  // the line's last clock
  kVst1 = 0x05, // vertical sync's start
  kVst2 = 0x06, // and its end
  kVst = 0x08,  // the field's last half-line
  kHds0 = 0x09, // a layer's left and right
  kHde0 = 0x0A,
  kVds0 = 0x0D, // its top and bottom
  kVde0 = 0x0E,
  kFa0 = 0x11,  // where its picture starts in memory
  kHaj0 = 0x12, // where the clock of its dots starts
  kFo0 = 0x13,  // the second field's distance from the first
  kLo0 = 0x14,  // a line's length
  kZoom = 0x1B,
  kCr0 = 0x1C,
  kCr1 = 0x1D,
  kFr = 0x1E
};

constexpr std::array<std::uint16_t, 32> kCrtcReset{
    0x0040, 0x0320, 0x0000, 0x0000, 0x035F, 0x0000, 0x0010, 0x0000, 0x036F, 0x009C, 0x031C,
    0x009C, 0x031C, 0x0040, 0x0360, 0x0040, 0x0360, 0x0000, 0x009C, 0x0000, 0x0050, 0x0000,
    0x009C, 0x0000, 0x0050, 0x004A, 0x0001, 0x0000, 0x003F, 0x0003, 0x0000, 0x0150};

constexpr std::array<std::int64_t, 4> kOscillators{28'636'300, 24'545'400, 25'175'000, 21'052'500};

constexpr int kBorder = 32;
constexpr std::uint32_t kBlack = 0xFF000000;

// The window on the line for each range of line rates: where the standard mode of that range starts and how long its
// 640 dots are, in clocks of its oscillator, and the half-line its first raster is on.
struct Window {
  std::int64_t oscillator;
  int start;
  int length;
  int top;
};
constexpr Window kWindow31{25'175'000, 138, 640, 70};
constexpr Window kWindow24{21'052'500, 156, 640, 64};
constexpr Window kWindow15{24'545'400, 231, 1280, 42};

constexpr const Window& window_for(std::int64_t line_rate) {
  return line_rate > 2'800'000 ? kWindow31 : line_rate > 2'000'000 ? kWindow24 : kWindow15;
}

constexpr std::uint32_t spread5(int value) { return static_cast<std::uint32_t>(value << 3 | value >> 2); }

// GGGGGRRRRRBBBBB.
constexpr std::uint32_t true_colour(int value) {
  return kBlack | spread5(value >> 5 & 31) << 16 | spread5(value >> 10 & 31) << 8 | spread5(value & 31);
}

} // namespace

Video::Video(int sprite_ns)
    : memory_(kMemoryBytes), sprite_memory_(Sprites::kMemoryBytes),
      sprites_(std::span(memory_).subspan(kLayerBytes), sprite_memory_, sprite_ns),
      picture_(static_cast<std::size_t>(kWidth) * kHeight, kBlack) {
  reset();
}

void Video::reset() {
  crtc_ = kCrtcReset;
  output_ = {0x15, 0x08, 0, 0};
  crtc_address_ = 0;
  output_address_ = 0;
  palette_code_ = 0;
  for (std::size_t i = 0; i < digital_palette_.size(); ++i) {
    digital_palette_[i] = static_cast<std::uint8_t>(i);
  }
  // The FM-R's eight colours, dim and bright.
  for (int code = 0; code < 16; ++code) {
    const std::uint32_t level = code >= 8 ? 0xFF : 0x77;
    const std::uint32_t colour =
        kBlack | ((code & 2) != 0 ? level << 16 : 0) | ((code & 4) != 0 ? level << 8 : 0) | ((code & 1) != 0 ? level : 0);
    palette16_[0][static_cast<std::size_t>(code)] = colour;
    palette16_[1][static_cast<std::size_t>(code)] = colour;
  }
  palette256_.fill(kBlack);
  digital_changed_ = false;
  layers_shown_ = {true, true};
  write_mask_.fill(0xFF);
  mask_address_ = 0;
  plane_mask_ = 0x0F;
  planes_shown_ = 0x0F;
  plane_page_ = 0;
  plane_display_ = 0;
  sprites_.reset();
}

std::int64_t Video::oscillator() const { return kOscillators[crtc_[kCr1] & 3]; }

int Video::line_clocks() const { return std::max((crtc_[kHst] & 0x7FF) + 1, 256); }

int Video::half_lines() const { return std::max((crtc_[kVst] & 0x7FF) + 1, 200); }

std::int64_t Video::line_rate() const { return oscillator() * 100 / line_clocks(); }

int Video::clock_at(std::int64_t time) const {
  return static_cast<int>(std::max<std::int64_t>(time - line_time_, 0) * oscillator() / kTicksPerSecond);
}

// ---- time ----

std::int64_t Video::next_event() const { return std::min(line_end_, sprites_.next_event()); }

void Video::run_to(std::int64_t time) {
  while (next_event() <= time) {
    if (sprites_.next_event() <= line_end_) {
      sprites_.run_to(sprites_.next_event());
      continue;
    }
    draw_to(kWidth);
    advance_layers();
    half_ += 2;
    start_line();
  }
}

void Video::start_line() {
  line_time_ = line_end_;
  const std::int64_t length = static_cast<std::int64_t>(line_clocks()) * kTicksPerSecond + line_fraction_;
  line_end_ = line_time_ + length / oscillator();
  line_fraction_ = length % oscillator();
  drawn_ = 0;
  if (half_ >= half_lines()) {
    // The second field of an interlaced picture starts half-way along a line.
    half_ = (half_ - half_lines()) & 1;
    started_.fill(false);
    ++fields_;
  }
  const int sync_start = crtc_[kVst1] & 0x7FF;
  const int sync_end = std::max(crtc_[kVst2] & 0x7FF, sync_start + 2);
  const bool sync = half_ >= sync_start && half_ < sync_end;
  if (sync && !in_sync_) {
    sync_began_ = true;
    sprites_.vertical_sync(line_time_);
  }
  in_sync_ = sync;
  for (std::size_t layer = 0; layer < 2; ++layer) {
    if (!started_[layer] && half_ >= crtc_[kVds0 + layer * 2]) {
      started_[layer] = true;
      start_[layer] = crtc_[kFa0 + layer * 4];
      line_offset_[layer] = 0;
      zoom_line_[layer] = 0;
    }
  }
}

void Video::advance_layers() {
  for (std::size_t layer = 0; layer < 2; ++layer) {
    if (!layer_on_line(static_cast<int>(layer))) {
      continue;
    }
    const int zoom = (crtc_[kZoom] >> (layer * 8 + 4) & 15) + 1;
    if (++zoom_line_[layer] >= zoom) {
      zoom_line_[layer] = 0;
      line_offset_[layer] += crtc_[kLo0 + layer * 4];
    }
  }
}

// ---- drawing ----

bool Video::layer_shown(int index) const {
  if (one_layer()) {
    return index == 0 && (output_[0] & 0x08) != 0 && layers_shown_[0];
  }
  return (output_[0] & (index == 0 ? 0x01 : 0x04)) != 0 && layers_shown_[static_cast<std::size_t>(index)];
}

bool Video::layer_on_line(int index) const {
  const auto at = static_cast<std::size_t>(index);
  return started_[at] && half_ < crtc_[kVde0 + at * 2];
}

Video::Layer Video::layer_place(int index) const {
  const auto at = static_cast<std::size_t>(index);
  Layer layer;
  const int start = crtc_[kHds0 + at * 2] & 0x7FF;
  const int dots = crtc_[kHaj0 + at * 4] & 0x7FF;
  layer.left = std::max(start, dots); // Emerald Dragon has its dots start late
  layer.right = std::min(crtc_[kHde0 + at * 2] & 0x7FF, line_clocks());
  layer.zoom = (crtc_[kZoom] >> (at * 8) & 15) + 1;
  layer.skip = std::max(start - dots, 0) / layer.zoom;
  const int colours = crtc_[kCr0] >> (at * 2) & 3; // CL
  if (one_layer()) {
    layer.bits = colours == 2 ? 16 : colours == 3 ? 8 : 4;
  } else {
    layer.bits = colours == 1 ? 16 : 4;
  }
  return layer;
}

// The layer's dots on this line, from memory: colours, with nothing in the top byte where the front layer is clear.
void Video::draw_layer(int index, const Layer& place, bool front) {
  const auto at = static_cast<std::size_t>(index);
  const bool interleave = one_layer();
  const int count = std::clamp((place.right - place.left + place.zoom - 1) / place.zoom, 0, kMaxDots);
  const std::uint32_t unit = interleave ? 8 : 4;
  const std::uint32_t pitch = crtc_[kLo0 + at * 4] * unit;
  // A line whose length is a power of two wraps round within itself.
  const std::uint32_t across = std::has_single_bit(pitch) ? pitch - 1 : 0xFFFFFFFF;
  const std::uint32_t whole = interleave ? kMemoryBytes - 1 : kLayerBytes - 1;
  const std::uint32_t base = index == 0 ? 0 : kLayerBytes;
  const bool second_field = (half_ & 1) != 0 && crtc_[kFo0 + at * 4] != crtc_[kLo0 + at * 4];
  const std::uint32_t start = start_[at] * unit + (index == 0 ? plane_display_ : sprites_.display_offset());
  const std::uint32_t line = line_offset_[at] * unit + (second_field ? crtc_[kFo0 + at * 4] * unit : 0) + (start & ~across);
  const std::uint32_t in_line = (start & across) + static_cast<std::uint32_t>(place.skip * place.bits / 8);
  const auto address = [&](std::uint32_t offset) {
    const std::uint32_t linear = (line + ((in_line + offset) & across)) & whole;
    return interleave ? interleaved(linear) : base + linear;
  };
  // The line's bytes: mostly in one piece of the memory, otherwise put together here.
  std::array<std::uint8_t, std::size_t{kMaxDots} * 2> gathered;
  const std::uint32_t bytes = (static_cast<std::uint32_t>(count * place.bits) + 7) / 8;
  const std::uint32_t first_place = in_line & across;
  const std::uint8_t* source = gathered.data();
  if (!interleave && first_place + bytes <= std::uint64_t{across} + 1 && ((line + first_place) & whole) + bytes <= whole + 1) {
    source = &memory_[base + ((line + first_place) & whole)];
  } else if (place.bits == 16) {
    for (std::uint32_t offset = 0; offset < bytes; offset += 2) {
      const std::uint32_t from = address(offset);
      gathered[offset] = memory_[from];
      gathered[offset + 1] = memory_[from + 1];
    }
  } else {
    for (std::uint32_t offset = 0; offset < bytes; ++offset) {
      gathered[offset] = memory_[address(offset)];
    }
  }
  std::uint32_t* const dots = dots_[at].data();
  if (place.bits == 16) {
    for (int dot = 0; dot < count; ++dot) {
      const int value = source[dot * 2] | source[dot * 2 + 1] << 8;
      dots[dot] = front && (value & 0x8000) != 0 ? 0 : true_colour(value);
    }
  } else if (place.bits == 8) {
    for (int dot = 0; dot < count; ++dot) {
      dots[dot] = palette256_[source[dot]];
    }
  } else {
    const int planes = index == 0 ? planes_shown_ : 15;
    std::array<std::uint32_t, 16> inks;
    for (int code = 0; code < 16; ++code) {
      inks[static_cast<std::size_t>(code)] = front && (code & planes) == 0 ? 0 : colour16(index, code & planes);
    }
    for (int dot = 0; dot + 1 < count; dot += 2) {
      const std::uint8_t pair = source[dot / 2];
      dots[dot] = inks[pair & 15];
      dots[dot + 1] = inks[pair >> 4];
    }
    if ((count & 1) != 0) {
      dots[count - 1] = inks[source[count / 2] & 15];
    }
  }
}

void Video::map_window() {
  if (window_oscillator_ == oscillator() && window_clocks_ == line_clocks()) {
    return;
  }
  window_oscillator_ = oscillator();
  window_clocks_ = line_clocks();
  const Window& window = window_for(line_rate());
  const std::int64_t divisor = window.oscillator * 1280 * 2;
  for (int column = 0; column < kWidth; ++column) {
    // The clock at the column's middle.
    const std::int64_t standard = static_cast<std::int64_t>(window.start) * 1280 * 2 +
                                  static_cast<std::int64_t>((column - kBorder) * 2 + 1) * window.length;
    window_[static_cast<std::size_t>(column)] = static_cast<std::int16_t>(standard * window_oscillator_ / divisor);
  }
  mapped_ = {Layer{-1, -1}, Layer{-1, -1}};
}

int Video::row() const {
  const std::int64_t rate = line_rate();
  const Window& window = window_for(rate);
  if (&window == &kWindow15) {
    return half_ - window.top + kBorder; // two rows a raster, which the two fields share
  }
  // 400 lines in the middle of 480.
  return (half_ - window.top) / 2 + kBorder + (&window == &kWindow24 ? 40 : 0);
}

void Video::draw_to(int column) {
  if (column <= drawn_) {
    return;
  }
  const int from = drawn_;
  drawn_ = column;
  const int row = this->row();
  if (row < 0 || row >= kHeight) {
    return;
  }
  map_window();
  std::uint32_t* line = picture_.data() + static_cast<std::size_t>(row) * kWidth;
  const int priority = one_layer() ? 0 : output_[1] & 1;
  std::array<bool, 2> shown{};
  for (int index = 0; index < 2; ++index) {
    const auto at = static_cast<std::size_t>(index);
    shown[at] = layer_shown(index) && layer_on_line(index);
    if (!shown[at]) {
      continue;
    }
    const Layer place = layer_place(index);
    if (!(place == mapped_[at])) {
      mapped_[at] = place;
      for (std::size_t i = 0; i < kWidth; ++i) {
        const int clock = window_[i];
        const int dot = (clock - place.left) / place.zoom;
        dot_at_[at][i] = static_cast<std::int16_t>(clock >= place.left && clock < place.right && dot < kMaxDots ? dot : kMaxDots);
      }
    }
    draw_layer(index, place, !one_layer() && index == priority);
  }
  const auto front = static_cast<std::size_t>(priority);
  const std::size_t back = front ^ 1;
  dots_[front][kMaxDots] = 0;
  dots_[back][kMaxDots] = kBlack;
  const std::uint32_t* const front_dots = dots_[front].data();
  const std::uint32_t* const back_dots = dots_[back].data();
  const std::int16_t* const front_at = dot_at_[front].data();
  const std::int16_t* const back_at = dot_at_[back].data();
  if (shown[front] && shown[back]) {
    for (int i = from; i < column; ++i) {
      const std::uint32_t colour = front_dots[front_at[i]];
      line[i] = colour != 0 ? colour : back_dots[back_at[i]];
    }
  } else if (shown[front]) {
    for (int i = from; i < column; ++i) {
      const std::uint32_t colour = front_dots[front_at[i]];
      line[i] = colour != 0 ? colour : kBlack;
    }
  } else if (shown[back]) {
    for (int i = from; i < column; ++i) {
      line[i] = back_dots[back_at[i]];
    }
  } else {
    std::fill(line + from, line + column, kBlack);
  }
  // A picture of one field fills both rows of each raster; in an interlaced one the other field has its own.
  if (&window_for(line_rate()) == &kWindow15 && (half_lines() & 1) == 0 && row + 1 < kHeight) {
    std::copy(line + from, line + column, line + kWidth + from);
  }
}

void Video::draw_partial(std::int64_t time) {
  const int row = this->row();
  if (row < 0 || row >= kHeight) {
    return;
  }
  map_window();
  const int clock = clock_at(time);
  const auto passed = std::upper_bound(window_.begin(), window_.end(), clock) - window_.begin();
  draw_to(static_cast<int>(passed));
}

// ---- ports ----

void Video::write_crtc(std::uint16_t value, std::uint16_t mask, std::int64_t time) {
  std::uint16_t& target = crtc_[crtc_address_];
  const auto changed = static_cast<std::uint16_t>((target & ~mask) | (value & mask));
  if (changed == target) {
    return;
  }
  draw_partial(time);
  target = changed;
}

std::uint16_t Video::read_crtc(std::int64_t time) const {
  if (crtc_address_ != kFr) {
    return crtc_[crtc_address_];
  }
  const int clock = clock_at(time);
  int status = (horizontal_sync(time) ? 0x02 : 0) | (vertical_sync() ? 0x04 : 0) | ((half_ & 1) != 0 ? 0x08 : 0);
  for (std::size_t layer = 0; layer < 2; ++layer) {
    if (clock >= crtc_[kHds0 + layer * 2] && clock < crtc_[kHde0 + layer * 2]) {
      status |= 0x10 << layer; // DSPTH
    }
    if (layer_on_line(static_cast<int>(layer))) {
      status |= 0x40 << layer; // DSPTV
    }
  }
  return static_cast<std::uint16_t>(status << 8 | (crtc_[kFr] & 0xFF));
}

void Video::write_output(std::uint8_t value, std::int64_t time) {
  if (output_[output_address_] != value) {
    draw_partial(time);
    output_[output_address_] = value;
  }
}

std::uint8_t Video::read_status() {
  const auto status = static_cast<std::uint8_t>((digital_changed_ ? 0x80 : 0) | (sprites_.busy() ? 2 : 0) | sprites_.page());
  digital_changed_ = false;
  return status;
}

void Video::write_palette(int gun, std::uint8_t value, std::int64_t time) {
  const int shift = gun * 8; // blue, red and green at bits 0, 16 and 8
  const int choice = output_[1] >> 4 & 3;
  std::uint32_t* entry = nullptr;
  if ((choice & 1) != 0) {
    entry = &palette256_[palette_code_];
  } else {
    entry = &palette16_[static_cast<std::size_t>(choice >> 1)][palette_code_ & 15];
    value = static_cast<std::uint8_t>((value & 0xF0) | value >> 4);
  }
  const std::uint32_t colour = (*entry & ~(0xFFU << shift)) | static_cast<std::uint32_t>(value) << shift;
  if (colour != *entry) {
    draw_partial(time);
    *entry = colour;
  }
}

std::uint8_t Video::read_palette(int gun) const {
  const int choice = output_[1] >> 4 & 3;
  const std::uint32_t colour = (choice & 1) != 0 ? palette256_[palette_code_]
                                                 : palette16_[static_cast<std::size_t>(choice >> 1)][palette_code_ & 15];
  return static_cast<std::uint8_t>(colour >> (gun * 8));
}

void Video::write_digital_palette(int index, std::uint8_t value) {
  // The FM-R's palette is only a note to the system software, which sets the real one to match.
  digital_palette_[static_cast<std::size_t>(index)] = value & 15;
  digital_changed_ = true;
}

void Video::write_layers_shown(std::uint8_t value, std::int64_t time) {
  const std::array<bool, 2> shown{(value & 0x0C) != 0, (value & 0x03) != 0};
  if (shown != layers_shown_) {
    draw_partial(time);
    layers_shown_ = shown;
  }
}

void Video::write_plane_display(std::uint8_t value, std::int64_t time) {
  draw_partial(time);
  planes_shown_ = static_cast<std::uint8_t>((value >> 2 & 8) | (value & 7));
  plane_display_ = (value & 0x10) != 0 ? 0x20000 : 0;
}

// The status bit stays up for longer than the pulse itself: programs wait for it once the interrupt that the pulse raised
// has been dealt with (Branmarker), and Tsugaru has it up for the whole of the blanking. Here it is up from the pulse to
// the first line with a picture.
bool Video::vertical_sync() const {
  return in_sync_ || (half_ >= (crtc_[kVst1] & 0x7FF) && half_ < std::min(crtc_[kVds0], crtc_[kVds0 + 2]));
}

bool Video::horizontal_sync(std::int64_t time) const { return clock_at(time) < (crtc_[kHsw1] & 0x7FF); }

// A byte is eight dots of one plane, the left one in its top bit; in memory they are four bytes of two dots each.
std::uint8_t Video::read_plane(std::uint32_t offset) const {
  const std::uint32_t address = plane_page_ + offset * 4;
  const int bit = 1 << (plane_mask_ >> 6);
  int value = 0;
  for (std::uint32_t byte = 0; byte < 4; ++byte) {
    const int pair = memory_[address + byte];
    value = value << 2 | ((pair & bit) != 0 ? 2 : 0) | ((pair >> 4 & bit) != 0 ? 1 : 0);
  }
  return static_cast<std::uint8_t>(value);
}

void Video::write_plane(std::uint32_t offset, std::uint8_t value) {
  const std::uint32_t address = plane_page_ + offset * 4;
  const int planes = plane_mask_ & 15;
  for (std::uint32_t byte = 0; byte < 4; ++byte) {
    const int pair = value >> (6 - byte * 2);
    const int set = ((pair & 2) != 0 ? planes : 0) | ((pair & 1) != 0 ? planes << 4 : 0);
    std::uint8_t& cell = memory_[address + byte];
    cell = static_cast<std::uint8_t>((cell & ~(planes | planes << 4)) | set);
  }
}

void Video::sync_state(emu::StateArchive& archive) {
  archive.section("video", 1, [&] {
    archive.sync_array("memory", std::span(memory_));
    archive.sync_array("sprite_memory", std::span(sprite_memory_));
    archive.sync_array("crtc", std::span(crtc_));
    archive.sync_array("output", std::span(output_));
    archive.sync("crtc_address", crtc_address_);
    archive.sync("output_address", output_address_);
    archive.sync_array("palette16_0", std::span(palette16_[0]));
    archive.sync_array("palette16_1", std::span(palette16_[1]));
    archive.sync_array("palette256", std::span(palette256_));
    archive.sync("palette_code", palette_code_);
    archive.sync_array("digital_palette", std::span(digital_palette_));
    archive.sync("digital_changed", digital_changed_);
    archive.sync_array("layers_shown", std::span(layers_shown_));
    archive.sync_array("write_mask", std::span(write_mask_));
    archive.sync("mask_address", mask_address_);
    archive.sync("plane_mask", plane_mask_);
    archive.sync("planes_shown", planes_shown_);
    archive.sync("plane_page", plane_page_);
    archive.sync("plane_display", plane_display_);
    archive.sync("line_time", line_time_);
    archive.sync("line_end", line_end_);
    archive.sync("line_fraction", line_fraction_);
    archive.sync("half", half_);
    archive.sync("in_sync", in_sync_);
    archive.sync("sync_began", sync_began_);
    archive.sync("fields", fields_);
    archive.sync_array("start", std::span(start_));
    archive.sync_array("line_offset", std::span(line_offset_));
    archive.sync_array("zoom_line", std::span(zoom_line_));
    archive.sync_array("started", std::span(started_));
    archive.sync("drawn", drawn_);
    archive.sync_array("picture", std::span(picture_));
    sprites_.sync_state(archive);
  });
}

} // namespace vitrine::cores::fmtowns
