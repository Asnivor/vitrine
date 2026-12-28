// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the behaviour (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/video.ino, vdu.h, vdu_sys.h, vdu_stream_processor.h, agon_screen.h and
//               agon_ps2.h

#include "cores/agon/vdp.h"

#include "cores/agon/vdp_shapes.h"

#include <algorithm>
#include <string_view>
#include <utility>

namespace vitrine::agon {

namespace {

constexpr std::string_view kBootText = "Agon Platform VDP Version 2.16.0 Bistromathics\n\r";

struct Timing {
  int width;
  int height;
  int kilohertz; // the pixel clock
  int line;      // pixels, with the blanking
  int lines;
  int scans; // of each line
};
constexpr Timing k640x480{640, 480, 25'175, 800, 525, 1};
constexpr Timing k640x240{640, 240, 25'175, 800, 262, 2};
constexpr Timing k320x240{320, 240, 12'600, 400, 262, 2};
constexpr Timing k320x200{320, 200, 12'587, 400, 224, 2};
constexpr Timing k320x200Fast{320, 200, 12'930, 408, 229, 2};
constexpr Timing k512x384{512, 384, 32'500, 672, 403, 2};
constexpr Timing k800x600{800, 600, 40'000, 1056, 628, 1};
constexpr Timing k1024x768{1024, 768, 65'000, 1344, 806, 1};
constexpr Timing k640x512{640, 512, 54'000, 844, 533, 2};
constexpr Timing k640x256{640, 256, 54'000, 844, 267, 4};

struct Mode {
  std::uint8_t number;
  int colours;
  const Timing* timing;
};
// From 128 on with two buffers
constexpr std::uint8_t kTwoBuffers = 128;
constexpr std::uint8_t kTeletextMode = 7;
constexpr Mode kModes[] = {
    {0, 16, &k640x480},   {1, 4, &k640x480},    {2, 2, &k640x480},    {3, 64, &k640x240},   {4, 16, &k640x240},
    {5, 4, &k640x240},    {6, 2, &k640x240},    {7, 16, &k640x480},   {8, 64, &k320x240},   {9, 16, &k320x240},
    {10, 4, &k320x240},   {11, 2, &k320x240},   {12, 64, &k320x200},  {13, 16, &k320x200},  {14, 4, &k320x200},
    {15, 2, &k320x200},   {16, 4, &k800x600},   {17, 2, &k800x600},   {18, 2, &k1024x768},  {19, 4, &k1024x768},
    {20, 64, &k512x384},  {21, 16, &k512x384},  {22, 4, &k512x384},   {23, 2, &k512x384},   {24, 16, &k640x512},
    {25, 4, &k640x512},   {26, 2, &k640x512},   {27, 64, &k640x256},  {28, 16, &k640x256},  {29, 4, &k640x256},
    {30, 2, &k640x256},   {129, 4, &k640x480},  {130, 2, &k640x480},  {132, 16, &k640x240}, {133, 4, &k640x240},
    {134, 2, &k640x240},  {136, 64, &k320x240}, {137, 16, &k320x240}, {138, 4, &k320x240},  {139, 2, &k320x240},
    {140, 64, &k320x200}, {141, 16, &k320x200}, {142, 4, &k320x200},  {143, 2, &k320x200},  {145, 2, &k800x600},
    {146, 2, &k1024x768}, {149, 16, &k512x384}, {150, 4, &k512x384},  {151, 2, &k512x384},  {153, 4, &k640x512},
    {154, 2, &k640x512},  {156, 16, &k640x256}, {157, 4, &k640x256},  {158, 2, &k640x256},
};
// What the first four were before version 1.04
constexpr Mode kOldModes[] = {
    {0, 2, &k1024x768},
    {1, 16, &k512x384},
    {2, 64, &k320x200Fast},
    {3, 16, &k640x480},
};

int square_root(int value) {
  int root = 0;
  while ((root + 1) * (root + 1) <= value) {
    ++root;
  }
  return root;
}

// Each component is one of 0, 0x55, 0xAA and 0xFF.
constexpr int component(Colour colour, int shift) { return (colour >> shift & 3) * 0x55; }

} // namespace

Vdp::Vdp() {
  audio.reset();
  keyboard.reset();
  contexts_[0].emplace_back();
  change_mode(0);
  reset_characters();
  reset_context();
  for (const char character : kBootText) {
    command(static_cast<std::uint8_t>(character));
  }
  busy_until_ = 0;
  compose_frame();
}

void Vdp::reset_characters() {
  system_font_ = std::make_shared<Font>();
  system_font_->glyphs = std::make_shared<Block>();
  const auto characters = system_characters();
  system_font_->glyphs->bytes.assign(characters.begin(), characters.end());
}

// Time

void Vdp::run(std::uint32_t cycles) {
  const std::uint64_t end = now_ + cycles;
  while (true) {
    while (busy_until_ <= now_ && !wait_sync_) {
      busy_until_ = now_;
      if (!step()) {
        break;
      }
      spend(kCommandCycles);
    }
    if (now_ >= end) {
      return;
    }
    std::uint64_t to = std::min<std::uint64_t>(end, now_ + (kMillisecond - since_millisecond_));
    to = std::min<std::uint64_t>(to, now_ + (frame_cycles_ - std::min(since_sync_, frame_cycles_ - 1)));
    if (busy_until_ > now_) {
      to = std::min(to, busy_until_);
    }
    const auto passed = static_cast<std::uint32_t>(to - now_);
    now_ = to;
    since_millisecond_ += passed;
    if (since_millisecond_ >= kMillisecond) {
      since_millisecond_ -= kMillisecond;
      ++milliseconds_;
      keyboard.run(1);
    }
    since_sync_ += passed;
    if (since_sync_ >= frame_cycles_) {
      since_sync_ -= frame_cycles_;
      vertical_sync();
    }
  }
}

void Vdp::vertical_sync() {
  if (drawn_) {
    drawn_ = false;
    refresh_sprites();
  }
  compose_frame();
  ++frames_;
  ++frame_counter_;
  sync_due_ = true;
  wait_sync_ = false;
  if (swap_) {
    swap_ = false;
    canvas_.swap_buffers();
  }
}

void Vdp::wait_for_sync() { wait_sync_ = true; }

// What goes to the monitor: the picture, with what lies over it
void Vdp::compose_frame() {
  static const std::vector<std::uint8_t> kSolid(std::size_t{32} * 256, 0xFF);
  const auto shown = canvas_.shown();
  frame_.assign(shown.begin(), shown.end());
  frame_width_ = canvas_.width();
  frame_height_ = canvas_.height();
  draw_sprites(frame_, shown_sprites_, false);
  if (const Context::Shape& shape = context().shape; shape.width != 0 && shape.visible) {
    canvas_.draw_bitmap_on(frame_, shape.x, shape.y,
                           {shape.width, shape.height, BitmapFormat::Mask, shape.colour, kSolid}, {PaintMode::Xor});
  }
  draw_sprites(frame_, std::span(sprites_).first(active_sprites_), true);
  draw_pointer(frame_);
  for (std::uint8_t& pixel : frame_) {
    pixel = canvas_.colour_of(pixel);
  }
}

// The streams

// One command, or a look at everything else: whether there was anything to do
bool Vdp::step() {
  if (!programs_.empty()) {
    run_program();
    return true;
  }
  if (starved_) { // half a command has come, and nothing else is done until the rest has
    const std::uint64_t waited = now_ - waiting_since_;
    if (pending_.size() < need_) {
      if (waited < (peeking_ ? kPeekTimeout : kTimeout)) {
        return false;
      }
      peek_expired_ = peeking_;
      timed_out_ = !peeking_;
    }
    run_live();
    return true;
  }
  if (path_open_) {
    if (pending_.empty() && now_ - waiting_since_ < kPeekTimeout) {
      return false;
    }
    path_open_ = false;
    if (pending_.empty() || pending_.front() != 25) {
      finish_path(context().last_plot & 3);
    }
  }
  const bool pending = !pending_.empty();
  if (!initialised_) {
    if (!pending) {
      return false;
    }
    if (pending_.front() != 23) {
      pending_.erase(pending_.begin());
      return true;
    }
    run_live();
    return true;
  }
  if (pending) {
    context().idle_frames = 0;
  }
  if (sync_due_) {
    sync_due_ = false;
    Context& c = context();
    if (!pending && c.pause == Pause::None && c.idle_frames <= 3 && ++c.idle_frames == 3) {
      count_page_rows();
      show_cursor();
    }
    if (c.pause == Pause::Frames && --c.wait_frames == 0) {
      set_pause(Pause::None);
    }
    run_callbacks(CallbackSync);
    if (!pending) {
      if (context().paged == PagedMode::OffForNow || context().paged == PagedMode::OnForNow) {
        context().paged = context().paged == PagedMode::OnForNow ? PagedMode::On : PagedMode::Off;
      }
      output_to_ = output_original_;
    }
    if (!programs_.empty()) {
      return true;
    }
  }
  send_events();
  handle_input();
  flash_cursor();
  if (!programs_.empty()) {
    return true;
  }
  bool busy = false;
  switch (context().pause) {
  case Pause::None:
    if (pending) {
      flush_echo();
      hide_cursor();
      run_live();
      busy = true;
    }
    break;
  case Pause::Frames:
    break;
  case Pause::Page:
    if (keyboard.shift_down()) {
      set_pause(Pause::None);
    }
    show_cursor();
    break;
  case Pause::ControlShift:
    if (!keyboard.shift_down() || !keyboard.control_down()) {
      set_pause(Pause::None);
    }
    show_cursor();
    break;
  }
  if (!starved_) {
    send_events();
  }
  return busy;
}

// A command from the line. When its end hasn't come yet, it is as if it had never begun.
void Vdp::run_live() {
  if (!starved_) {
    waiting_since_ = now_;
  }
  const std::uint64_t busy = busy_until_;
  position_ = 0;
  need_ = 1;
  starved_ = false;
  peeking_ = false;
  echoing_ = echo_;
  const bool was_initialised = initialised_;
  command(static_cast<std::uint8_t>(read()));
  if (initialised_ && !was_initialised) {
    send_mode();
  }
  if (starved_) {
    echo_bytes_.clear();
    busy_until_ = busy;
    position_ = 0;
    return;
  }
  peek_expired_ = false;
  if (timed_out_) {
    timed_out_ = false;
    pending_.clear();
  } else {
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(position_));
  }
  position_ = 0;
  need_ = 1;
}

// One command of the program that is running
void Vdp::run_program() {
  if (!available()) {
    finish_program();
    return;
  }
  command(static_cast<std::uint8_t>(read()));
  if (path_open_) {
    path_open_ = false;
    if (peek(false) != 25) {
      finish_path(context().last_plot & 3);
    }
  }
}

bool Vdp::available() {
  if (programs_.empty()) {
    return position_ < pending_.size();
  }
  Program& program = programs_.back();
  program.at = seek(program.blocks, program.at);
  return program.at.block < program.blocks.size();
}

int Vdp::peek(bool wait) {
  if (available()) {
    if (programs_.empty()) {
      return pending_[position_];
    }
    const Program& program = programs_.back();
    return program.blocks[program.at.block]->bytes[program.at.byte];
  }
  if (wait && programs_.empty() && !peek_expired_) {
    starved_ = true;
    peeking_ = true;
    need_ = position_ + 1;
  }
  return -1;
}

int Vdp::read() {
  const int value = peek(false);
  if (value >= 0) {
    if (programs_.empty()) {
      ++position_;
    } else {
      ++programs_.back().at.byte;
    }
    push_echo(static_cast<std::uint8_t>(value));
  } else if (programs_.empty() && !timed_out_) {
    starved_ = true;
    need_ = std::max(need_, position_ + 1);
  }
  return value;
}

int Vdp::read16() {
  const int low = read();
  const int high = low < 0 ? -1 : read();
  return high < 0 ? -1 : low | high << 8;
}

int Vdp::read24() {
  const int low = read16();
  const int high = low < 0 ? -1 : read();
  return high < 0 ? -1 : low | high << 16;
}

bool Vdp::read_bytes(std::uint8_t* target, std::size_t count) {
  if (programs_.empty()) {
    if (position_ + count > pending_.size()) {
      if (!timed_out_) {
        starved_ = true;
        need_ = std::max(need_, position_ + count);
      }
      return false;
    }
    std::copy_n(pending_.begin() + static_cast<std::ptrdiff_t>(position_), count, target);
    position_ += count;
  } else {
    for (std::size_t got = 0; got < count;) {
      if (!available()) {
        return false;
      }
      Program& program = programs_.back();
      const auto bytes = std::span(program.blocks[program.at.block]->bytes).subspan(program.at.byte);
      const std::size_t some = std::min(bytes.size(), count - got);
      std::copy_n(bytes.begin(), some, target + got);
      program.at.byte += static_cast<std::uint32_t>(some);
      got += some;
    }
  }
  if (echoing_) {
    echo_bytes_.insert(echo_bytes_.end(), target, target + count);
  }
  return true;
}

// Packets

std::uint8_t Vdp::take_output() {
  const std::uint8_t value = output_[sent_++];
  if (sent_ == output_.size()) {
    output_.clear();
    sent_ = 0;
  }
  return value;
}

void Vdp::write(std::uint8_t value) {
  if (output_to_.line) {
    output_.push_back(value);
  } else if (Block* const block = output_to_.block.get(); block != nullptr && block->written < block->bytes.size()) {
    block->bytes[block->written++] = value;
  }
}

void Vdp::send(Packet code, std::span<const std::uint8_t> data) {
  if (has_variable(variable::kSkipPacket)) {
    clear_variable(variable::kSkipPacket);
    return;
  }
  write(static_cast<std::uint8_t>(0x80 + code));
  write(static_cast<std::uint8_t>(data.size()));
  for (const std::uint8_t value : data) {
    write(value);
  }
  run_callbacks(static_cast<std::uint16_t>(CallbackSent | code));
}

void Vdp::send(Packet code, std::initializer_list<int> data) {
  std::array<std::uint8_t, 16> bytes{};
  std::ranges::transform(data, bytes.begin(), [](int value) { return static_cast<std::uint8_t>(value); });
  send(code, std::span<const std::uint8_t>(bytes).first(data.size()));
}

void Vdp::queue_event(Packet code) {
  if (std::ranges::find(events_, code) == events_.end()) {
    events_.push_back(code);
  }
}

// An event stays in the queue while it is sent, so that a callback that changes it doesn't start another.
void Vdp::send_events() {
  while (!events_.empty()) {
    const Packet code = events_.front();
    run_callbacks(static_cast<std::uint16_t>(CallbackSending | code));
    if (code == PacketKey) {
      send(PacketKey, {variable(variable::kKeyCode), variable(variable::kKeyModifiers), variable(variable::kKeyVirtual),
                       variable(variable::kKeyDown)});
    } else {
      const int x = variable(variable::kMouseProgramX);
      const int y = variable(variable::kMouseProgramY);
      const int dx = variable(variable::kMouseProgramDeltaX);
      const int dy = variable(variable::kMouseProgramDeltaY);
      send(PacketMouse, {x, x >> 8, y, y >> 8, variable(variable::kMouseButtons), variable(variable::kMouseWheel), dx,
                         dx >> 8, dy, dy >> 8});
    }
    if (!events_.empty()) {
      events_.erase(events_.begin());
    }
  }
}

void Vdp::send_mode() {
  run_callbacks(CallbackSending | PacketMode);
  const int width = canvas_.width();
  const int height = canvas_.height();
  send(PacketMode,
       {width, width >> 8, height, height >> 8, view_columns(), view_rows(), canvas_.colours(), int{mode_}});
}

void Vdp::send_character(std::uint8_t character) {
  set_variable(variable::kLastCharacter, character);
  run_callbacks(CallbackSending | PacketCharacter);
  send(PacketCharacter, {variable(variable::kLastCharacter)});
}

void Vdp::send_pixel() {
  run_callbacks(CallbackSending | PacketPixel);
  send(PacketPixel, {variable(variable::kLastRed), variable(variable::kLastGreen), variable(variable::kLastBlue),
                     variable(variable::kLastNumber)});
}

void Vdp::set_colour_variables(Colour colour, int number, int x, int y) {
  set_variable(variable::kLastRed, static_cast<std::uint16_t>(component(colour, 4)));
  set_variable(variable::kLastGreen, static_cast<std::uint16_t>(component(colour, 2)));
  set_variable(variable::kLastBlue, static_cast<std::uint16_t>(component(colour, 0)));
  set_variable(variable::kLastNumber, static_cast<std::uint16_t>(number));
  set_variable(variable::kLastColour, colour);
  set_variable(variable::kLastX, static_cast<std::uint16_t>(x));
  set_variable(variable::kLastY, static_cast<std::uint16_t>(y));
}

void Vdp::read_pixel(int x, int y) {
  const Point at = to_screen(x, y);
  const Colour colour = canvas_.pixel(at.x, at.y);
  set_colour_variables(colour, number_of(colour), x, y);
  run_callbacks(CallbackPixel);
  send_pixel();
}

constexpr int kNoPlace = 0x8000;

// The palette's, or from 128 on what the text and the graphics are drawn with
void Vdp::read_colour(std::uint8_t number) {
  const Context& c = context();
  Colour colour = 0;
  int index = number;
  if (number < 64) {
    colour = colour_number(number);
  } else {
    switch (number) {
    case 128:
      colour = c.text_colour;
      break;
    case 129:
      colour = c.text_back;
      break;
    case 130:
      colour = c.graphics_colour;
      break;
    case 131:
      colour = c.graphics_back;
      break;
    default:
      return;
    }
    index = number_of(colour);
  }
  set_colour_variables(colour, index, kNoPlace, kNoPlace);
  send_pixel();
}

void Vdp::tell_palette(std::uint8_t number, Colour colour) {
  set_colour_variables(colour, number, kNoPlace, kNoPlace);
  run_callbacks(CallbackPalette);
}

// The echo of what comes over the line, for programs that must know how far it has been done

void Vdp::set_echo(bool on) {
  flush_echo();
  echo_ = on;
  if (!on) {
    run_callbacks(CallbackSending | PacketEchoEnd);
    if (const std::uint16_t handle = variable(variable::kEcho); handle != 0) {
      send(PacketEchoEnd, {handle});
    }
  }
}

void Vdp::clear_echo() {
  echoing_ = false;
  echo_bytes_.clear();
}

void Vdp::flush_echo() {
  if (!echo_ || echo_bytes_.empty()) {
    return;
  }
  const std::vector<std::uint8_t> bytes = std::exchange(echo_bytes_, {});
  const std::size_t most = variable(variable::kEchoSize) == 0 ? 16 : variable(variable::kEchoSize);
  for (std::size_t at = 0; at < bytes.size(); at += most) {
    run_callbacks(CallbackSending | PacketEcho);
    send(PacketEcho, std::span(bytes).subspan(at, std::min(most, bytes.size() - at)));
  }
}

// The keyboard and the mouse

void Vdp::move_mouse(int dx, int dy, int wheel, std::uint8_t buttons) {
  mouse_buttons_ = buttons;
  if (mouse_enabled_) {
    mouse_dx_ += dx;
    mouse_dy_ += dy;
    mouse_wheel_ += wheel;
  }
}

void Vdp::handle_input() {
  Keyboard::Event event;
  while (keyboard.take(event)) {
    if (event.down) {
      switch (event.key) {
      case vk::Left:
        key_code_ = 0x08;
        break;
      case vk::Tab:
        key_code_ = 0x09;
        break;
      case vk::Right:
        key_code_ = 0x15;
        break;
      case vk::Down:
        key_code_ = 0x0A;
        break;
      case vk::Up:
        key_code_ = 0x0B;
        break;
      case vk::Backspace:
        key_code_ = 0x7F;
        break;
      default:
        key_code_ = event.character;
        break;
      }
    }
    set_variable(variable::kKeyCode, static_cast<std::uint16_t>(key_code_ | event.character << 8));
    set_variable(variable::kKeyVirtual, event.key);
    set_variable(variable::kKeyDown, event.down ? 1 : 0);
    set_variable(variable::kKeyModifiers, event.modifiers);
    run_callbacks(CallbackKey);
    if (variable(variable::kKeyDown) != 0) {
      const int character = variable(variable::kKeyCode) >> 8;
      if (control_keys_ && (character == 2 || character == 3 || character == 6 || character == 7 || character == 12 ||
                            character == 14 || character == 15)) {
        command(static_cast<std::uint8_t>(character));
      }
      if (character == 27 && context().pause == Pause::Page) {
        set_pause(Pause::None);
        show_cursor();
      }
    }
    send_events();
  }

  if (!mouse_enabled_ || now_ - mouse_told_at_ < kClock / mouse_rate_ ||
      (mouse_dx_ == 0 && mouse_dy_ == 0 && mouse_wheel_ == 0 && mouse_buttons_ == mouse_buttons_told_)) {
    return;
  }
  // One packet of the mouse holds no more than this; the rest comes with the next.
  const int dx = std::clamp(mouse_dx_, -255, 255);
  const int dy = std::clamp(mouse_dy_, -255, 255);
  const int wheel = std::clamp(mouse_wheel_, -7, 7);
  mouse_dx_ -= dx;
  mouse_dy_ -= dy;
  mouse_wheel_ -= wheel;
  const std::uint64_t microseconds = (now_ - mouse_told_at_) * 1'000'000 / kClock;
  mouse_told_at_ = now_;
  mouse_buttons_told_ = mouse_buttons_;
  const auto faster = [&](int distance, std::uint32_t acceleration) {
    if (distance == 0 || microseconds >= 500'000) {
      return distance;
    }
    const auto time = static_cast<double>(microseconds);
    const double speed = distance / time;
    return static_cast<int>((speed + acceleration * speed * speed) * time);
  };
  const int distance = std::max(square_root(dx * dx + dy * dy), 1);
  const int longer = dx == 0 && dy == 0 ? 0 : faster(distance, mouse_acceleration_);
  place_pointer(mouse_x_ + dx * longer / distance, mouse_y_ + dy * longer / distance);
  const int turns = faster(std::abs(wheel), wheel_acceleration_);
  mouse_wheel_told_ = wheel < 0 ? -turns : turns;
  set_mouse_variables(dx, -dy); // the mouse's own numbers go upwards
  run_callbacks(CallbackMouse);
  send_events();
}

void Vdp::mouse_command() {
  enum Command : std::uint8_t {
    Enable,
    Disable,
    Reset,
    SetPointer,
    SetPosition,
    SetArea,
    SetRate,
    SetResolution,
    SetScaling,
    SetAcceleration,
    SetWheelAcceleration,
  };
  bool done = false;
  switch (read()) {
  case Enable:
    set_mouse_enabled(true);
    done = true;
    break;
  case Disable:
    set_mouse_enabled(false);
    done = true;
    break;
  case Reset:
    set_mouse_rate(0);
    set_mouse_resolution(-1);
    set_mouse_scaling(0);
    mouse_acceleration_ = variable::kUsualAcceleration;
    wheel_acceleration_ = variable::kUsualWheelAcceleration;
    show_pointer();
    done = true;
    break;
  case SetPointer:
    if (const int number = read16(); number >= 0) {
      if (mouse_enabled_) {
        set_pointer(static_cast<std::uint16_t>(number));
      }
      done = true;
    }
    break;
  case SetPosition: {
    const int x = read16();
    if (const int y = read16(); y >= 0) {
      set_variable(variable::kMouseProgramX, static_cast<std::uint16_t>(x));
      set_variable(variable::kMouseProgramY, static_cast<std::uint16_t>(y));
      done = true;
    }
    break;
  }
  case SetArea: // nothing comes of it in this version
    for (int i = 0; i < 4; ++i) {
      read16();
    }
    break;
  case SetRate:
    if (const int rate = read(); rate >= 0) {
      done = set_mouse_rate(rate);
    }
    break;
  case SetResolution:
    if (const int resolution = read(); resolution >= 0) {
      done = set_mouse_resolution(static_cast<std::int8_t>(resolution));
    }
    break;
  case SetScaling:
    if (const int scaling = read(); scaling >= 0) {
      done = set_mouse_scaling(scaling);
    }
    break;
  case SetAcceleration:
    if (const int value = read16(); value >= 0) {
      mouse_acceleration_ = value == 0 ? variable::kUsualAcceleration : static_cast<std::uint16_t>(value);
    }
    break;
  case SetWheelAcceleration:
    if (const int value = read24(); value >= 0) {
      wheel_acceleration_ = value == 0 ? variable::kUsualWheelAcceleration : static_cast<std::uint32_t>(value);
    }
    break;
  default:
    break;
  }
  if (done && !starved_) {
    clear_mouse_deltas();
  }
}

// Modes

bool Vdp::change_mode(std::uint8_t number) {
  const std::span<const Mode> modes =
      legacy_modes_ && number < std::size(kOldModes) ? std::span<const Mode>(kOldModes) : std::span<const Mode>(kModes);
  const auto found = std::ranges::find(modes, number, &Mode::number);
  if (found == modes.end()) {
    return false;
  }
  const Timing& timing = *found->timing;
  const bool same_size = timing.width == canvas_.width() && timing.height == canvas_.height();
  canvas_.set_mode(timing.width, timing.height, found->colours, number >= kTwoBuffers);
  frame_cycles_ = static_cast<std::uint32_t>(std::uint64_t{kClock / 1000} * static_cast<unsigned>(timing.line) *
                                             static_cast<unsigned>(timing.lines * timing.scans) /
                                             static_cast<unsigned>(timing.kilohertz));
  since_sync_ = std::min(since_sync_, frame_cycles_ - 1);
  mode_ = number;
  swap_ = false;
  if (number == kTeletextMode) {
    teletext_.start();
    teletext_mode_ = true;
  }
  restore_palette();
  if (!same_size) {
    place_pointer(timing.width / 2, timing.height / 2);
  }
  return true;
}

void Vdp::reset_contexts() {
  select_context(0);
  std::vector<Context> stack;
  stack.push_back(std::move(contexts_[0].back()));
  contexts_.clear();
  contexts_[0] = std::move(stack);
  reset_context();
}

void Vdp::set_mode(std::uint8_t number) {
  cls();
  teletext_mode_ = false;
  remove_callback(kNone, CallbackSync);
  if (!change_mode(number) && !change_mode(mode_)) {
    change_mode(1);
  }
  reset_contexts();
  if (canvas_.double_buffered()) {
    canvas_.swap_buffers();
    cls();
  }
  if (pointer_visible_) {
    show_pointer();
    set_mouse_variables(0, 0);
  }
  wait_for_sync();
  run_callbacks(CallbackMode);
  send_mode();
}

// The VDU codes, which began as the BBC Micro's

void Vdp::command(std::uint8_t code) {
  if (!commands_on_) {
    if (code == 1) {
      read();
    } else if (code == 6) {
      commands_on_ = true;
    }
    return;
  }
  if (code >= 32 || code == 12 || code == 16 || code == 25) {
    drawn_ = true;
  }
  const auto word = [this] { return static_cast<int>(static_cast<std::int16_t>(read16())); };
  switch (code) {
  case 1: // for the printer, which isn't there
    read();
    break;
  case 4:
  case 5:
    set_active_cursor(code == 4);
    send_mode();
    break;
  case 7:
    audio.play(0, 100, 750, 125);
    break;
  case 8:
    if (!context().text_active && peek(true) == ' ') {
      backspace();
    } else if (!starved_) {
      cursor_left();
    }
    break;
  case 9:
    auto_newline();
    cursor_right();
    if (auto_newline()) {
      check_paged();
    }
    break;
  case 10:
    check_paged();
    cursor_down();
    break;
  case 11:
    cursor_up();
    break;
  case 12:
    cls();
    break;
  case 13:
    cursor_start(cursor(), active_view());
    place_shape();
    break;
  case 14:
  case 15:
    set_paged(code == 14 ? PagedMode::On : PagedMode::Off);
    break;
  case 16:
    clg();
    break;
  case 17:
    if (const int colour = read(); colour >= 0) {
      set_text_colour(static_cast<std::uint8_t>(colour));
    }
    break;
  case 18: {
    const int mode = read();
    if (const int colour = read(); colour >= 0) {
      set_graphics_colour(static_cast<std::uint8_t>(mode), static_cast<std::uint8_t>(colour));
    }
    break;
  }
  case 19:
    palette_command();
    break;
  case 20:
    restore_palette();
    reset_painting();
    for (int i = canvas_.colours() - 1; i >= 0; --i) {
      update_colours(static_cast<std::uint8_t>(i), palette_[static_cast<std::size_t>(i)]);
    }
    set_colour_variables(0, 255, kNoPlace, kNoPlace);
    set_variable(variable::kLastColour, 255);
    run_callbacks(CallbackPalette);
    break;
  case 21:
    commands_on_ = false;
    break;
  case 22:
    if (const int mode = read(); mode >= 0) {
      set_mode(static_cast<std::uint8_t>(mode));
    }
    break;
  case 23:
    system_command();
    break;
  case 24: {
    const int x1 = word();
    const int y2 = word();
    const int x2 = word();
    const int y1 = word();
    if (!starved_) {
      set_graphics_view(to_screen(x1, y1), to_screen(x2, y2));
      send_mode();
    }
    break;
  }
  case 25: {
    const int plot_code = read();
    const int x = read16();
    if (const int y = read16(); y >= 0 && !teletext_mode_) {
      if (plot(static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), static_cast<std::uint8_t>(plot_code))) {
        path_open_ = true;
      }
    }
    break;
  }
  case 26:
    if (teletext_mode_) {
      teletext_.set_window({0, 0, Teletext::kColumns - 1, Teletext::kRows - 1});
    }
    reset_views();
    cursor_home(cursor(), active_view());
    set_origin(0, 0);
    push_program_point(0, 0);
    send_mode();
    break;
  case 27:
    if (const int character = read(); character >= 0) {
      print(static_cast<std::uint8_t>(character));
    }
    break;
  case 28: {
    const int x1 = read();
    int y2 = read();
    int x2 = read();
    const int y1 = read();
    if (y1 < 0) {
      break;
    }
    if (teletext_mode_) {
      x2 = std::min(x2, Teletext::kColumns - 1);
      y2 = std::min(y2, Teletext::kRows - 1);
      if (x2 >= x1 && y2 >= y1) {
        teletext_.set_window({x1, y1, x2, y2});
      }
    }
    set_text_view(x1, y1, x2, y2);
    send_mode();
    break;
  }
  case 29: {
    const int x = read16();
    if (const int y = read16(); y >= 0) {
      set_origin(static_cast<std::int16_t>(x), static_cast<std::int16_t>(y));
    }
    break;
  }
  case 30:
    cursor_home(cursor(), active_view());
    place_shape();
    break;
  case 31: {
    const int x = read();
    if (const int y = read(); y >= 0) {
      cursor_tab(x, y);
      count_page_rows();
    }
    break;
  }
  case 127:
    backspace();
    break;
  default:
    if (code >= 32) {
      print(code);
    }
    break;
  }
}

void Vdp::system_command() {
  const int what = read();
  if (what < 0) {
    return;
  }
  if (what >= 32) {
    udg(static_cast<std::uint8_t>(what));
    return;
  }
  switch (what) {
  case 0:
    video_command();
    break;
  case 1:
    if (const int how = read(); how >= 0) {
      enable_cursor(static_cast<std::uint8_t>(how));
    }
    break;
  case 6: {
    std::array<std::uint8_t, 8> pattern{};
    if (read_bytes(pattern.data(), pattern.size())) {
      set_line_pattern(pattern);
    }
    break;
  }
  case 7: {
    const int extent = read();
    const int direction = read();
    const int distance = read();
    if (distance >= 0) {
      scroll(extent <= static_cast<int>(View::Active) ? view(static_cast<View>(extent)) : active_view(), direction,
             distance);
      drawn_ = true;
    }
    break;
  }
  case 16: {
    const int setting = read();
    const int mask = read();
    if (mask >= 0) {
      context().behaviour = static_cast<std::uint8_t>((context().behaviour & mask) ^ setting);
      send_mode();
    }
    break;
  }
  case 23:
    if (const int thickness = read(); thickness >= 0) {
      context().line_thickness = static_cast<std::uint8_t>(thickness);
      canvas_.pen_width = thickness;
    }
    break;
  case 27:
    clear_echo();
    drawn_ = true;
    sprite_command();
    break;
  default: // 28 takes files over the line, for a computer at its other end
    break;
  }
}

void Vdp::udg(std::uint8_t character) {
  std::array<std::uint8_t, 8> rows{};
  if (read_bytes(rows.data(), rows.size()) && context().font == nullptr) {
    std::ranges::copy(rows, system_font_->glyphs->bytes.begin() + character * 8);
  }
}

void Vdp::clock_command() {
  const int what = read();
  if (what == 0) {
    run_callbacks(CallbackSending | PacketClock);
    const int month = clock_part(variable::kMonth);
    const int day = clock_part(variable::kDay);
    const int weekday = clock_part(variable::kDayOfWeek);
    const int of_year = clock_part(variable::kDayOfYear);
    const int hour = clock_part(variable::kHour);
    const int minute = clock_part(variable::kMinute);
    const std::uint32_t packed =
        static_cast<std::uint32_t>(month | day << 4 | weekday << 9 | of_year << 12 | hour << 21) |
        static_cast<std::uint32_t>(minute) << 26;
    send(PacketClock,
         {static_cast<int>(packed & 0xFF), static_cast<int>(packed >> 8 & 0xFF), static_cast<int>(packed >> 16 & 0xFF),
          static_cast<int>(packed >> 24), clock_part(variable::kSecond), clock_part(variable::kYear) - 1980});
  } else if (what == 1) {
    std::array<std::uint8_t, 6> parts{};
    if (!read_bytes(parts.data(), parts.size())) {
      return;
    }
    if (const int year = 1980 + static_cast<std::int8_t>(parts[0]); year >= 1970) {
      set_clock(year, parts[1], parts[2], parts[3], parts[4], parts[5]);
    }
  }
}

// VDU 23, 0
void Vdp::video_command() {
  enum Command : std::uint8_t {
    CursorTop = 0x0A,
    CursorBottom = 0x0B,
    Poll = 0x80,
    KeyboardLayout = 0x81,
    ReadCursor = 0x82,
    ReadCharacter = 0x83,
    ReadPixel = 0x84,
    Audio = 0x85,
    ReadMode = 0x86,
    Clock = 0x87,
    KeyboardState = 0x88,
    Mouse = 0x89,
    CursorLeft = 0x8A,
    CursorRight = 0x8B,
    MoveCursor = 0x8C,
    DefineCharacter = 0x90,
    ResetCharacters = 0x91,
    MapCharacter = 0x92,
    ReadCharacterAt = 0x93,
    ReadColour = 0x94,
    Fonts = 0x95,
    SetTransform = 0x96,
    ControlKeys = 0x98,
    CheckKey = 0x99,
    PagedForNow = 0x9A,
    PrintBuffer = 0x9B,
    TextView = 0x9C,
    GraphicsView = 0x9D,
    Origin = 0x9E,
    ShiftOrigin = 0x9F,
    Buffers = 0xA0,
    Logical = 0xC0,
    OldModes = 0xC1,
    SwapBuffers = 0xC3,
    Contexts = 0xC8,
    PatternLength = 0xF2,
    SetVariable = 0xF8,
    ClearVariable = 0xF9,
    Console = 0xFE,
  };
  const int what = read();
  if (what < 0) {
    return;
  }
  clear_echo();
  Context& c = context();
  switch (what) {
  case CursorTop:
    if (const int value = read(); value >= 0) {
      c.cursor_top = value & 0x1F;
      update_shape();
      set_cursor_appearance(value >> 5 & 3);
    }
    break;
  case CursorBottom:
  case CursorLeft:
  case CursorRight:
    if (const int value = read(); value >= 0) {
      (what == CursorBottom ? c.cursor_bottom
       : what == CursorLeft ? c.cursor_left
                            : c.cursor_right) = static_cast<std::uint8_t>(value);
      update_shape();
    }
    break;
  case Poll:
    if (const int value = read(); value >= 0) {
      set_variable(variable::kPollByte, static_cast<std::uint16_t>(value));
      run_callbacks(CallbackSending | PacketPoll);
      send(PacketPoll, {variable(variable::kPollByte)});
      initialised_ = true;
    }
    break;
  case KeyboardLayout:
    if (const int region = read(); region >= 0) {
      keyboard.set_layout(static_cast<std::uint8_t>(region));
    }
    break;
  case ReadCursor: {
    run_callbacks(CallbackSending | PacketCursor);
    const Point at = cursor_cell();
    send(PacketCursor, {at.x, at.y});
    break;
  }
  case ReadCharacter: {
    const int x = read16();
    if (const int y = read16(); y >= 0) {
      const int width = font().width == 0 ? 8 : font().width;
      send_character(character_at({(x & 0xFF) * width, (y & 0xFF) * font().height}));
    }
    break;
  }
  case ReadPixel: {
    const int x = read16();
    if (const int y = read16(); y >= 0) {
      read_pixel(x, y);
    }
    break;
  }
  case Audio:
    audio_command();
    break;
  case ReadMode:
    send_mode();
    break;
  case Clock:
    clock_command();
    break;
  case KeyboardState: {
    const int delay = read16();
    const int rate = read16();
    const int leds = read();
    if (leds >= 0) {
      set_keyboard_state(delay, rate, leds);
      run_callbacks(CallbackSending | PacketKeyState);
      const int now_delay = keyboard.repeat_delay();
      const int now_rate = keyboard.repeat_rate();
      send(PacketKeyState, {now_delay, now_delay >> 8, now_rate, now_rate >> 8, keyboard.leds()});
    }
    break;
  }
  case Mouse:
    mouse_command();
    break;
  case MoveCursor: {
    const int x = read();
    if (const int y = read(); y >= 0) {
      cursor_move(static_cast<std::int8_t>(x), static_cast<std::int8_t>(y));
    }
    break;
  }
  case DefineCharacter:
    if (const int character = read(); character >= 0) {
      udg(static_cast<std::uint8_t>(character));
    }
    break;
  case ResetCharacters: {
    const auto characters = system_characters();
    std::ranges::copy(characters, system_font_->glyphs->bytes.begin());
    break;
  }
  case MapCharacter: {
    const int character = read();
    if (const int id = read16(); id >= 0) {
      const auto number = static_cast<std::uint16_t>(id);
      c.characters[static_cast<std::size_t>(character)] = bitmap(number) != nullptr ? number : kNone;
    }
    break;
  }
  case ReadCharacterAt: {
    const int x = read16();
    if (const int y = read16(); y >= 0) {
      send_character(character_at(to_screen(x, y)));
    }
    break;
  }
  case ReadColour:
    if (const int number = read(); number >= 0) {
      read_colour(static_cast<std::uint8_t>(number));
    }
    break;
  case Fonts:
    font_command();
    break;
  case SetTransform:
    if (has_variable(variable::kAffineTransforms)) {
      const int flags = read();
      if (const int id = read16(); id >= 0 && (flags & 1) != 0) {
        c.transform = static_cast<std::uint16_t>(id);
      }
    }
    break;
  case ControlKeys:
    if (const int on = read(); on >= 0) {
      control_keys_ = on != 0;
    }
    break;
  case CheckKey:
    if (const int key = read(); key >= 0) {
      keyboard.inject(static_cast<std::uint16_t>(key), keyboard.is_down(static_cast<std::uint16_t>(key)));
    }
    break;
  case PagedForNow:
    if (c.paged == PagedMode::Off) {
      c.paged = PagedMode::OffForNow;
    } else if (c.paged == PagedMode::On) {
      c.paged = PagedMode::OnForNow;
    }
    break;
  case PrintBuffer:
    if (const int id = read16(); id >= 0) {
      drawn_ = true;
      print_buffer(static_cast<std::uint16_t>(id));
    }
    break;
  case TextView:
    if (!teletext_mode_) {
      set_text_view(graphics_rect());
      send_mode();
    }
    break;
  case GraphicsView:
    if (const Rect rect = graphics_rect(); rect.x2 > rect.x1 && rect.y2 > rect.y1) {
      c.graphics_view = rect;
      c.plotting_text = false;
    }
    break;
  case Origin:
    c.origin = c.p1;
    c.program_origin = c.program;
    c.program = {};
    break;
  case ShiftOrigin:
    shift_origin();
    break;
  case Buffers:
    drawn_ = true;
    buffer_command();
    break;
  case Logical:
    if (const int on = read(); on >= 0) {
      set_logical(on != 0);
    }
    break;
  case OldModes:
    if (const int on = read(); on >= 0) {
      legacy_modes_ = on != 0;
    }
    break;
  case SwapBuffers:
    swap_ = canvas_.double_buffered();
    wait_for_sync();
    break;
  case Contexts:
    context_command();
    break;
  case PatternLength:
    if (const int length = read(); length >= 0) {
      set_line_pattern_length(static_cast<std::uint8_t>(length));
    }
    break;
  case SetVariable: {
    const int number = read16();
    if (const int value = read16(); value >= 0) {
      set_variable(static_cast<std::uint16_t>(number), static_cast<std::uint16_t>(value));
    }
    break;
  }
  case ClearVariable:
    if (const int number = read16(); number >= 0) {
      clear_variable(static_cast<std::uint16_t>(number));
    }
    break;
  case Console: // a copy of everything on the other serial line
    read();
    break;
  default:
    break;
  }
}

// The state

namespace {

template <class T>
void sync_count(emu::StateArchive& ar, std::vector<T>& things, std::uint32_t most) {
  auto count = static_cast<std::uint32_t>(things.size());
  ar.sync("count", count);
  if (ar.is_reading()) {
    things.clear();
    things.resize(std::min(count, most));
  }
}

template <class Map, class Body>
void sync_map(emu::StateArchive& ar, Map& map, Body body) {
  auto count = static_cast<std::uint32_t>(map.size());
  ar.sync("count", count);
  if (ar.is_reading()) {
    map.clear();
    for (std::uint32_t i = 0; i < std::min<std::uint32_t>(count, 0x10000); ++i) {
      typename Map::key_type key{};
      ar.sync("key", key);
      body(map[key]);
    }
    return;
  }
  for (auto& [key, value] : map) {
    typename Map::key_type copy = key;
    ar.sync("key", copy);
    body(value);
  }
}

void sync_buffer(emu::StateArchive& ar, SharedState& shared, Buffer& buffer) {
  sync_count(ar, buffer, 0x100000);
  for (BlockPtr& block : buffer) {
    shared.block(ar, block);
  }
}

} // namespace

void Vdp::sync_output(emu::StateArchive& ar, SharedState& shared, Output& output) {
  ar.sync("line", output.line);
  shared.block(ar, output.block);
}

void Vdp::sync_state(emu::StateArchive& ar) {
  SharedState shared;
  keyboard.sync_state(ar);
  audio.sync_state(ar, shared);
  canvas_.sync_state(ar);
  teletext_.sync_state(ar);
  ar.sync("teletext_mode", teletext_mode_);
  ar.sync_array("palette", std::span(palette_));
  ar.sync("mode", mode_);
  ar.sync("legacy_modes", legacy_modes_);
  ar.sync_vector("frame", frame_);
  ar.sync("frame_width", frame_width_);
  ar.sync("frame_height", frame_height_);

  ar.sync("now", now_);
  ar.sync("busy_until", busy_until_);
  ar.sync("waiting_since", waiting_since_);
  ar.sync("frame_cycles", frame_cycles_);
  ar.sync("since_sync", since_sync_);
  ar.sync("since_millisecond", since_millisecond_);
  ar.sync("milliseconds", milliseconds_);
  ar.sync("frames", frames_);
  ar.sync("frame_counter", frame_counter_);
  ar.sync("wait_sync", wait_sync_);
  ar.sync("swap", swap_);
  ar.sync("sync_due", sync_due_);
  ar.sync("clock", clock_);

  ar.sync_vector("pending", pending_);
  auto need = static_cast<std::uint64_t>(need_);
  ar.sync("need", need);
  need_ = static_cast<std::size_t>(need);
  ar.sync("starved", starved_);
  ar.sync("peeking", peeking_);
  if (ar.section_version() >= 2) {
    ar.sync("peek_expired", peek_expired_);
  }
  ar.sync("path_open", path_open_);
  sync_count(ar, programs_, kDeepest);
  for (Program& program : programs_) {
    ar.sync("id", program.id);
    sync_buffer(ar, shared, program.blocks);
    ar.sync("byte", program.at.byte);
    ar.sync("block", program.at.block);
    sync_output(ar, shared, program.output);
    sync_output(ar, shared, program.original);
  }
  sync_output(ar, shared, output_to_);
  sync_output(ar, shared, output_original_);
  if (!ar.is_reading()) {
    output_.erase(output_.begin(), output_.begin() + static_cast<std::ptrdiff_t>(sent_));
  }
  sent_ = 0;
  ar.sync_vector("output", output_);
  ar.sync("full_duplex", full_duplex_);
  ar.sync("initialised", initialised_);
  ar.sync("commands_on", commands_on_);
  ar.sync("control_keys", control_keys_);
  ar.sync("echo", echo_);
  ar.sync_vector("echo_bytes", echo_bytes_);
  sync_count(ar, events_, 16);
  for (Packet& event : events_) {
    ar.sync("event", event);
  }

  sync_map(ar, contexts_, [&](std::vector<Context>& stack) {
    sync_count(ar, stack, 0x10000);
    for (Context& each : stack) {
      each.sync_state(ar, shared);
    }
  });
  ar.sync("context_id", context_id_);
  sync_map(ar, variables_, [&](std::uint16_t& value) { ar.sync("value", value); });
  sync_map(ar, buffers_, [&](Buffer& each) { sync_buffer(ar, shared, each); });
  sync_map(ar, matrices_, [&](MatrixSize& size) {
    ar.sync("rows", size.rows);
    ar.sync("columns", size.columns);
  });
  sync_map(ar, fonts_, [&](FontPtr& each) { shared.font(ar, each); });
  sync_map(ar, bitmaps_, [&](Bitmap& each) {
    ar.sync("width", each.width);
    ar.sync("height", each.height);
    ar.sync("format", each.format);
    ar.sync("foreground", each.foreground);
    shared.block(ar, each.pixels);
  });
  sync_map(ar, callbacks_, [&](std::set<std::uint16_t>& ids) {
    std::vector<std::uint16_t> list(ids.begin(), ids.end());
    sync_count(ar, list, 0x10000);
    for (std::uint16_t& id : list) {
      ar.sync("id", id);
    }
    ids = std::set<std::uint16_t>(list.begin(), list.end());
  });
  shared.font(ar, system_font_);

  for (Sprite& sprite : sprites_) {
    sprite.sync_state(ar);
  }
  ar.sync("sprite", sprite_);
  ar.sync("active_sprites", active_sprites_);
  sync_count(ar, shown_sprites_, 256);
  for (Sprite& sprite : shown_sprites_) {
    sprite.sync_state(ar);
  }
  ar.sync("drawn", drawn_);
  sync_map(ar, pointers_, [&](Pointer& each) {
    ar.sync("bitmap", each.bitmap);
    ar.sync("hot_x", each.hot_x);
    ar.sync("hot_y", each.hot_y);
  });
  ar.sync("pointer", pointer_);
  ar.sync("pointer_visible", pointer_visible_);
  ar.sync("mouse_enabled", mouse_enabled_);
  ar.sync("mouse_x", mouse_x_);
  ar.sync("mouse_y", mouse_y_);
  ar.sync("mouse_dx", mouse_dx_);
  ar.sync("mouse_dy", mouse_dy_);
  ar.sync("mouse_wheel", mouse_wheel_);
  ar.sync("mouse_buttons", mouse_buttons_);
  ar.sync("mouse_buttons_told", mouse_buttons_told_);
  ar.sync("mouse_wheel_told", mouse_wheel_told_);
  ar.sync("mouse_told_at", mouse_told_at_);
  ar.sync("mouse_rate", mouse_rate_);
  ar.sync("mouse_resolution", mouse_resolution_);
  ar.sync("mouse_scaling", mouse_scaling_);
  ar.sync("mouse_acceleration", mouse_acceleration_);
  ar.sync("wheel_acceleration", wheel_acceleration_);
  ar.sync("key_code", key_code_);
  if (ar.is_reading()) {
    memory_used_ = kMemory; // so that it is counted
  }
}

} // namespace vitrine::agon
