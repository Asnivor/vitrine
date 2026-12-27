// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
// Copyright (c) 2023-2025 the Agon VDP's authors, for the behaviour (MIT, licenses/MIT-agon-vdp.txt)
//
// Derived from: agon-vdp v2.16.0 video/vdp_variables.h, video/context.h and video/agon_ps2.h

#include "cores/agon/vdp_variables.h"

#include "cores/agon/vdp.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <utility>

namespace vitrine::agon {

using namespace variable;

namespace {

constexpr std::uint16_t kContextMask = 0x0FFF;
constexpr std::int64_t kDaySeconds = 86'400;

bool in_context(std::uint16_t number) { return number >= kContextFirst && number <= kContextLast; }
bool in_keymap(std::uint16_t number) { return number >= kKeymap && number < kKeymap + vk::Last; }
bool in_range(std::uint16_t number, std::uint16_t first, std::uint16_t last) {
  return number >= first && number <= last;
}

} // namespace

// The settings that are always there; the others are only what a program or an event has put in them.
bool Vdp::has_variable(std::uint16_t number) {
  if (in_context(number)) {
    return context_variable(number & kContextMask) >= 0;
  }
  return in_range(number, kYear, kDayOfYear) || in_range(number, kFreeMemoryLow, kBuffersUsed) ||
         in_range(number, kKeyboardLayout, kLedScroll) || number == kContextId || number == kPointer ||
         number == kMouseEnabled || in_range(number, kMouseRate, kPointerVisible) || in_keymap(number) ||
         variables_.contains(number);
}

std::uint16_t Vdp::variable(std::uint16_t number) {
  if (in_context(number)) {
    return static_cast<std::uint16_t>(std::max(context_variable(number & kContextMask), 0));
  }
  if (const auto found = variables_.find(number); found != variables_.end()) {
    return found->second;
  }
  if (in_range(number, kYear, kDayOfYear)) {
    return static_cast<std::uint16_t>(clock_part(number));
  }
  if (in_keymap(number)) {
    const auto key = static_cast<std::uint16_t>(number - kKeymap);
    const int character = Keyboard::character_of(key, 0);
    return static_cast<std::uint16_t>((keyboard.is_down(key) ? 1 : 0) | (character >= 0 ? character << 8 : 0));
  }
  switch (number) {
  case kFreeMemoryLow:
    return static_cast<std::uint16_t>(kMemory - count_memory());
  case kFreeMemoryHigh:
    return static_cast<std::uint16_t>((kMemory - count_memory()) >> 16);
  case kBuffersUsed:
    return static_cast<std::uint16_t>(buffers_.size());
  case kKeyboardLayout:
    return keyboard.layout();
  case kControlKeys:
    return control_keys_ ? 1 : 0;
  case kRepeatDelay:
    return keyboard.repeat_delay();
  case kRepeatRate:
    return keyboard.repeat_rate();
  case kLeds:
    return keyboard.leds();
  case kLedNum:
    return keyboard.leds() >> 2 & 1;
  case kLedCaps:
    return keyboard.leds() >> 1 & 1;
  case kLedScroll:
    return keyboard.leds() & 1;
  case kContextId:
    return context_id_;
  case kPointer:
    return pointer_;
  case kMouseEnabled:
    return mouse_enabled_ ? 1 : 0;
  case kMouseRate:
    return mouse_rate_;
  case kMouseResolution:
    return mouse_resolution_;
  case kMouseScaling:
    return mouse_scaling_;
  case kMouseAcceleration:
    return mouse_acceleration_;
  case kWheelAcceleration:
    return static_cast<std::uint16_t>(wheel_acceleration_);
  case kPointerVisible:
    return pointer_visible_ ? 1 : 0;
  default:
    return 0;
  }
}

void Vdp::set_variable(std::uint16_t number, std::uint16_t value) {
  if (in_context(number)) {
    set_context_variable(number & kContextMask, value);
    return;
  }
  if (in_keymap(number)) {
    return;
  }
  const auto led = [&](int bit) {
    keyboard.set_leds(static_cast<std::uint8_t>((keyboard.leds() & ~bit) | ((value & 1) != 0 ? bit : 0)));
  };
  const auto word = [](int coordinate) { return static_cast<std::uint16_t>(coordinate); };
  switch (number) {
  // The month counts from 0 when it is read and from 1 when it is set, so that setting anything else takes the clock
  // back a month. The video processor's own program does that.
  case kYear:
    set_clock(value, clock_part(kMonth), clock_part(kDay), clock_part(kHour), clock_part(kMinute), clock_part(kSecond));
    return;
  case kMonth:
    set_clock(clock_part(kYear), value, clock_part(kDay), clock_part(kHour), clock_part(kMinute), clock_part(kSecond));
    return;
  case kDay:
    set_clock(clock_part(kYear), clock_part(kMonth), value, clock_part(kHour), clock_part(kMinute),
              clock_part(kSecond));
    return;
  case kHour:
    set_clock(clock_part(kYear), clock_part(kMonth), clock_part(kDay), value, clock_part(kMinute), clock_part(kSecond));
    return;
  case kMinute:
    set_clock(clock_part(kYear), clock_part(kMonth), clock_part(kDay), clock_part(kHour), value, clock_part(kSecond));
    return;
  case kSecond:
    set_clock(clock_part(kYear), clock_part(kMonth), clock_part(kDay), clock_part(kHour), clock_part(kMinute), value);
    return;
  case kMilliseconds:
  case kDayOfWeek:
  case kDayOfYear:
  case kFreeMemoryLow:
  case kFreeMemoryHigh:
  case kBuffersUsed:
    return;
  case kKeyboardLayout:
    keyboard.set_layout(static_cast<std::uint8_t>(value));
    return;
  case kControlKeys:
    control_keys_ = value != 0;
    return;
  case kRepeatDelay:
    keyboard.set_repeat(value, keyboard.repeat_rate());
    return;
  case kRepeatRate:
    keyboard.set_repeat(keyboard.repeat_delay(), value);
    return;
  case kLeds:
    keyboard.set_leds(static_cast<std::uint8_t>(value));
    return;
  case kLedNum:
    led(4);
    return;
  case kLedCaps:
    led(2);
    return;
  case kLedScroll:
    led(1);
    return;
  case kContextId:
    select_context(static_cast<std::uint8_t>(value));
    send_mode();
    return;
  case kPointer:
    set_pointer(value);
    return;
  case kMouseEnabled:
    set_mouse_enabled(value != 0);
    if (value != 0) {
      queue_event(PacketMouse);
    }
    return;
  case kMouseX:
    place_pointer(value, variable(kMouseY));
    value = word(mouse_x_);
    variables_[kMouseProgramX] = word(to_program(mouse_x_, mouse_y_).x);
    queue_event(PacketMouse);
    break;
  case kMouseY:
    place_pointer(variable(kMouseX), value);
    value = word(mouse_y_);
    variables_[kMouseProgramY] = word(to_program(mouse_x_, mouse_y_).y);
    queue_event(PacketMouse);
    break;
  case kMouseButtons:
  case kMouseWheel:
    queue_event(PacketMouse);
    break;
  case kMouseRate:
    set_mouse_rate(value & 0xFF);
    return;
  case kMouseResolution:
    set_mouse_resolution(static_cast<std::int8_t>(value));
    return;
  case kMouseScaling:
    set_mouse_scaling(value & 0xFF);
    return;
  case kMouseAcceleration:
    mouse_acceleration_ = value == 0 ? kUsualAcceleration : value;
    return;
  case kWheelAcceleration:
    wheel_acceleration_ = value == 0 ? kUsualWheelAcceleration : value;
    return;
  case kPointerVisible:
    if (value != 0) {
      show_pointer();
    } else {
      pointer_visible_ = false;
    }
    return;
  case kMouseProgramX: {
    const Point wanted = to_screen(value, variable(kMouseProgramY));
    place_pointer(word(wanted.x), word(wanted.y));
    variables_[kMouseX] = word(mouse_x_);
    if (wanted.x != mouse_x_) {
      value = word(to_program(mouse_x_, mouse_y_).x);
    }
    queue_event(PacketMouse);
    break;
  }
  case kMouseProgramY: {
    const Point wanted = to_screen(variable(kMouseProgramX), value);
    place_pointer(word(wanted.x), word(wanted.y));
    variables_[kMouseY] = word(mouse_y_);
    if (wanted.y != mouse_y_) {
      value = word(to_program(mouse_x_, mouse_y_).y);
    }
    queue_event(PacketMouse);
    break;
  }
  case kMouseDeltaX:
    variables_[kMouseProgramDeltaX] = word(to_program(value, variable(kMouseDeltaY)).x);
    queue_event(PacketMouse);
    break;
  case kMouseDeltaY:
    variables_[kMouseProgramDeltaY] = word(to_program(variable(kMouseDeltaX), value).y);
    queue_event(PacketMouse);
    break;
  case kMouseProgramDeltaX:
    variables_[kMouseDeltaX] = word(to_screen(value, variable(kMouseProgramDeltaY)).x);
    queue_event(PacketMouse);
    break;
  case kMouseProgramDeltaY:
    variables_[kMouseDeltaY] = word(to_screen(variable(kMouseProgramDeltaX), value).y);
    queue_event(PacketMouse);
    break;
  case kKeyModifiers:
    for (int bit = 0; bit < 8; ++bit) {
      variables_[static_cast<std::uint16_t>(kKeyControl + bit)] = value >> bit & 1;
    }
    break;
  case kKeyVirtual:
  case kKeyDown:
    queue_event(PacketKey);
    break;
  case kFullDuplex:
    full_duplex_ = value != 0;
    break;
  case kEcho:
    set_echo(value != 0);
    break;
  default:
    if (in_range(number, kKeyControl, kKeyGui)) {
      const auto bit = static_cast<std::uint16_t>(1U << (number - kKeyControl));
      std::uint16_t& modifiers = variables_[kKeyModifiers];
      modifiers = static_cast<std::uint16_t>(value != 0 ? modifiers | bit : modifiers & ~bit);
      queue_event(PacketKey);
    }
    break;
  }
  variables_[number] = value;
}

void Vdp::clear_variable(std::uint16_t number) {
  if (in_range(number, kKeyModifiers, kKeyGui)) {
    set_variable(number, 0);
    return;
  }
  switch (number) {
  case kFullDuplex:
    full_duplex_ = false;
    break;
  case kEcho:
    set_echo(false);
    break;
  case kPointer:
    set_pointer(0);
    pointer_visible_ = false;
    return;
  case kMouseEnabled:
    set_mouse_enabled(false);
    return;
  case kPointerVisible:
    pointer_visible_ = false;
    return;
  default:
    break;
  }
  variables_.erase(number);
}

// The clock

int Vdp::clock_part(std::uint16_t number) const {
  const std::int64_t seconds = clock_ + static_cast<std::int64_t>(now_ / kClock);
  const std::int64_t days = (seconds >= 0 ? seconds : seconds - kDaySeconds + 1) / kDaySeconds;
  const auto of_day = static_cast<int>(seconds - days * kDaySeconds);
  const std::chrono::sys_days day{std::chrono::days{days}};
  const std::chrono::year_month_day date{day};
  switch (number) {
  case kYear:
    return static_cast<int>(date.year());
  case kMonth:
    return static_cast<int>(static_cast<unsigned>(date.month())) - 1;
  case kDay:
    return static_cast<int>(static_cast<unsigned>(date.day()));
  case kHour:
    return of_day / 3600;
  case kMinute:
    return of_day / 60 % 60;
  case kSecond:
    return of_day % 60;
  case kMilliseconds:
    return static_cast<int>(now_ % kClock * 1000 / kClock);
  case kDayOfWeek:
    return static_cast<int>(std::chrono::weekday{day}.c_encoding());
  case kDayOfYear:
    return static_cast<int>((day - std::chrono::sys_days{date.year() / 1 / 1}).count());
  default:
    return 0;
  }
}

// Anything out of its range goes over into the next, as the C library does it.
void Vdp::set_clock(int year, int month, int day, int hour, int minute, int second) {
  const int months = year * 12 + month - 1;
  const int whole_years = months >= 0 ? months / 12 : (months - 11) / 12;
  const std::chrono::sys_days first{std::chrono::year{whole_years} /
                                    std::chrono::month{static_cast<unsigned>(months - whole_years * 12 + 1)} / 1};
  const std::int64_t days = first.time_since_epoch().count() + day - 1;
  clock_ = days * kDaySeconds + std::int64_t{hour} * 3600 + std::int64_t{minute} * 60 + second -
           static_cast<std::int64_t>(now_ / kClock);
}

// The keyboard and the mouse

void Vdp::set_keyboard_state(int delay, int rate, int leds) {
  keyboard.set_repeat(static_cast<std::uint16_t>(delay), static_cast<std::uint16_t>(rate));
  if (leds != 255) {
    keyboard.set_leds(static_cast<std::uint8_t>(leds));
  }
}

void Vdp::set_mouse_enabled(bool on) {
  if (!on) {
    pointer_visible_ = false;
  } else if (!mouse_enabled_ || !pointer_visible_) {
    show_pointer();
  }
  if (on != mouse_enabled_) {
    mouse_enabled_ = on;
    mouse_dx_ = 0;
    mouse_dy_ = 0;
    mouse_wheel_ = 0;
  }
}

bool Vdp::set_mouse_rate(int rate) {
  constexpr std::array kRates{10, 20, 40, 60, 80, 100, 200};
  if (rate == 0) {
    rate = kUsualMouseRate;
  }
  if (std::ranges::find(kRates, rate) == kRates.end()) {
    return false;
  }
  mouse_rate_ = static_cast<std::uint8_t>(rate);
  return true;
}

bool Vdp::set_mouse_resolution(int resolution) {
  if (resolution > 3) {
    return false;
  }
  mouse_resolution_ = static_cast<std::uint8_t>(resolution == -1 ? kUsualMouseResolution : resolution);
  return true;
}

bool Vdp::set_mouse_scaling(int scaling) {
  if (scaling > 2) {
    return false;
  }
  mouse_scaling_ = static_cast<std::uint8_t>(scaling == 0 ? kUsualMouseScaling : scaling);
  return true;
}

void Vdp::set_mouse_variables(int dx, int dy) {
  set_variable(kMouseX, static_cast<std::uint16_t>(mouse_x_));
  set_variable(kMouseY, static_cast<std::uint16_t>(mouse_y_));
  set_variable(kMouseButtons, mouse_buttons_told_);
  set_variable(kMouseWheel, static_cast<std::uint16_t>(mouse_wheel_told_));
  set_variable(kMouseDeltaX, static_cast<std::uint16_t>(dx));
  set_variable(kMouseDeltaY, static_cast<std::uint16_t>(dy));
}

void Vdp::clear_mouse_deltas() {
  set_variable(kMouseDeltaX, 0);
  set_variable(kMouseDeltaY, 0);
}

// The context's: the numbers of the BBC Micro's and of RISC OS's own VDU variables, and more

int Vdp::context_variable(std::uint16_t number) {
  const Context& c = context();
  const auto word = [](int value) { return static_cast<int>(static_cast<std::uint16_t>(value)); };
  const auto font_size = [](const FontPtr& f, bool height) { return f == nullptr ? 8 : height ? f->height : f->width; };
  const int width = std::max<int>(font().width, 1);
  const int height = std::max<int>(font().height, 1);
  if (in_range(number, kContextPalette, kContextPalette + 63)) {
    return palette_[static_cast<std::size_t>((number - kContextPalette) & (canvas_.colours() - 1))];
  }
  if (in_range(number, kContextCharacters, kContextCharacters + 255)) {
    const std::uint16_t id = c.characters[static_cast<std::size_t>(number - kContextCharacters)];
    return id == kNone ? -1 : id;
  }
  if (in_range(number, kContextMouse, kContextMouse + 10)) {
    const auto global = static_cast<std::uint16_t>(number - kContextMouse + kPointer);
    return has_variable(global) ? variable(global) : -1;
  }
  switch (number) {
  case 0x01:
    return canvas_.width() / width - 1;
  case 0x02:
    return canvas_.height() / height - 1;
  case 0x03:
    return canvas_.colours() - 1;
  case 0x0B:
    return canvas_.width() - 1;
  case 0x0C:
    return canvas_.height() - 1;
  case 0x0D:
    return canvas_.double_buffered() ? 2 : 1;
  case 0x17:
    return c.line_thickness;
  case 0x18:
    return word(c.text_cursor.x / width);
  case 0x19:
    return word(c.text_cursor.y / height);
  case 0x20:
    return word(static_cast<int>(frame_counter_ & 0xFFFF));
  case 0x21:
    return static_cast<int>(frame_counter_ >> 16);
  case 0x22:
    return c.control_pause_frames;
  case 0x23:
    return c.wait_frames;
  case 0x55:
    return mode_;
  case 0x56:
    return legacy_modes_ ? 1 : 0;
  case 0x57:
    return c.logical ? 1 : 0;
  case 0x58:
    return static_cast<int>(c.paged);
  case 0x59:
    return c.page_context;
  case 0x66:
    return c.behaviour;
  case 0x67:
    return c.cursor_enabled ? 1 : 0;
  case 0x68:
    return c.cursor_left;
  case 0x69:
    return c.cursor_right;
  case 0x6A:
    return c.cursor_top;
  case 0x6B:
    return c.cursor_bottom;
  case 0x70:
    return c.text_active ? 0 : 1;
  case 0x80:
    return word(c.graphics_view.x1);
  case 0x81:
    return word(c.graphics_view.y2);
  case 0x82:
    return word(c.graphics_view.x2);
  case 0x83:
    return word(c.graphics_view.y1);
  case 0x84:
    return word(c.text_view.x1 / width);
  case 0x85:
    return word(c.text_view.y2 / height);
  case 0x86:
    return word(c.text_view.x2 / width);
  case 0x87:
    return word(c.text_view.y1 / height);
  case 0x88:
    return word(c.program_origin.x);
  case 0x89:
    return word(c.program_origin.y);
  case 0x8A:
    return word(c.program.x);
  case 0x8B:
    return word(c.program.y);
  case 0x8C:
    return word(c.p3.x);
  case 0x8D:
    return word(c.p3.y);
  case 0x8E:
    return word(c.p2.x);
  case 0x8F:
    return word(c.p2.y);
  case 0x90:
  case 0x92:
    return word(c.p1.x);
  case 0x91:
  case 0x93:
    return word(c.p1.y);
  case 0x97:
    return static_cast<int>(c.graphics_paint.mode);
  case 0x98:
    return static_cast<int>(c.graphics_back_paint.mode);
  case 0x99:
    return c.graphics_number;
  case 0x9A:
    return c.graphics_back_number;
  case 0x9B:
    return c.text_number;
  case 0x9C:
    return c.text_back_number;
  case 0xA1:
    return 23;
  case 0xA2:
  case 0xA4:
    return font_size(c.graphics_font, false);
  case 0xA3:
  case 0xA5:
    return font_size(c.graphics_font, true);
  case 0xA7:
  case 0xA9:
    return font_size(c.text_font, false);
  case 0xA8:
  case 0xAA:
    return font_size(c.text_font, true);
  case 0xF2:
    return c.pattern_length;
  case 0xF3:
  case 0xF4:
  case 0xF5:
  case 0xF6: {
    const std::size_t at = static_cast<std::size_t>(number - 0xF3) * 2;
    return c.pattern[at] | c.pattern[at + 1] << 8;
  }
  case 0x100:
    return view_columns();
  case 0x101:
    return word(view_rows() - 1);
  case 0x118:
    return cursor_cell().x & 0xFF;
  case 0x119:
    return cursor_cell().y & 0xFF;
  case 0x11A:
    return word(c.text_cursor.x);
  case 0x11B:
    return word(c.text_cursor.y);
  case 0x400:
    return c.bitmap;
  case 0x401:
    return word(static_cast<int>(bitmaps_.size()));
  case 0x402:
    return c.transform;
  case 0x410:
    return sprite_;
  case 0x411:
    return active_sprites_;
  default:
    return -1;
  }
}

void Vdp::set_context_variable(std::uint16_t number, std::uint16_t value) {
  Context& c = context();
  const auto byte = static_cast<std::uint8_t>(value);
  const auto part = [&](std::uint16_t which) {
    return which == number ? static_cast<int>(value) : context_variable(which);
  };
  if (in_range(number, kContextPalette, kContextPalette + 63)) {
    if (value < 64) {
      const auto index = static_cast<std::uint8_t>((number - kContextPalette) & (canvas_.colours() - 1));
      set_palette(index, byte);
      update_colours(index, byte);
    }
    return;
  }
  if (in_range(number, kContextCharacters, kContextCharacters + 255)) {
    c.characters[static_cast<std::size_t>(number - kContextCharacters)] = bitmap(value) != nullptr ? value : kNone;
    return;
  }
  if (in_range(number, kContextMouse, kContextMouse + 10)) {
    set_variable(static_cast<std::uint16_t>(number - kContextMouse + kPointer), value);
    return;
  }
  switch (number) {
  case 0x17:
    c.line_thickness = byte;
    canvas_.pen_width = byte;
    break;
  case 0x18:
    c.text_cursor.x = value * font().width;
    keep_cursor_in(c.text_view);
    break;
  case 0x19:
    c.text_cursor.y = value * font().height;
    keep_cursor_in(c.text_view);
    break;
  case 0x20:
    frame_counter_ = (frame_counter_ & 0xFFFF0000) | value;
    break;
  case 0x21:
    frame_counter_ = (frame_counter_ & 0xFFFF) | std::uint32_t{value} << 16;
    break;
  case 0x22:
    c.control_pause_frames = byte;
    break;
  case 0x23:
    wait_frames(byte);
    break;
  case 0x56:
    legacy_modes_ = value != 0;
    break;
  case 0x57:
    set_logical(value != 0);
    break;
  case 0x58:
    set_paged(static_cast<PagedMode>(byte));
    break;
  case 0x59:
    c.page_context = byte;
    break;
  case 0x66:
    c.behaviour = byte;
    break;
  case 0x67:
    enable_cursor(byte);
    break;
  case 0x68:
    c.cursor_left = byte;
    update_shape();
    break;
  case 0x69:
    c.cursor_right = byte;
    update_shape();
    break;
  case 0x6A:
    c.cursor_top = byte & 0x1F;
    update_shape();
    break;
  case 0x6B:
    c.cursor_bottom = byte;
    update_shape();
    break;
  case 0x6C:
    set_cursor_appearance(value & 3);
    break;
  case 0x80:
  case 0x81:
  case 0x82:
  case 0x83:
    set_graphics_view({part(0x80), part(0x81)}, {part(0x82), part(0x83)});
    break;
  case 0x84:
  case 0x85:
  case 0x86:
  case 0x87:
    set_text_view(part(0x84) & 0xFF, part(0x87) & 0xFF, part(0x86) & 0xFF, part(0x85) & 0xFF);
    break;
  case 0x88:
    set_origin(value, c.program_origin.y);
    break;
  case 0x89:
    set_origin(c.program_origin.x, value);
    break;
  case 0x8A:
    c.program.x = static_cast<std::int16_t>(value);
    c.p1 = to_screen(c.program.x, c.program.y);
    break;
  case 0x8B:
    c.program.y = static_cast<std::int16_t>(value);
    c.p1 = to_screen(c.program.x, c.program.y);
    break;
  case 0x8C:
    c.p3.x = static_cast<std::int16_t>(value);
    break;
  case 0x8D:
    c.p3.y = static_cast<std::int16_t>(value);
    break;
  case 0x8E:
    c.p2.x = static_cast<std::int16_t>(value);
    break;
  case 0x8F:
    c.p2.y = static_cast<std::int16_t>(value);
    break;
  case 0x90:
  case 0x92:
    c.p1.x = static_cast<std::int16_t>(value);
    c.program.x = to_program(c.p1.x, c.p1.y).x;
    break;
  case 0x91:
  case 0x93:
    c.p1.y = static_cast<std::int16_t>(value);
    c.program.y = to_program(c.p1.x, c.p1.y).y;
    break;
  case 0x97:
    if (value <= 7) {
      c.graphics_paint.mode = static_cast<PaintMode>(value);
    }
    break;
  case 0x98:
    if (value <= 7) {
      c.graphics_back_paint.mode = static_cast<PaintMode>(value);
    }
    break;
  case 0x99:
    set_graphics_colour(static_cast<std::uint8_t>(c.graphics_paint.mode), value & 63);
    break;
  case 0x9A:
    set_graphics_colour(static_cast<std::uint8_t>(c.graphics_back_paint.mode),
                        static_cast<std::uint8_t>((value & 63) + 128));
    break;
  case 0x9B:
    set_text_colour(value & 63);
    break;
  case 0x9C:
    set_text_colour(static_cast<std::uint8_t>((value & 63) + 128));
    break;
  case 0xF2:
    set_line_pattern_length(byte);
    break;
  case 0xF3:
  case 0xF4:
  case 0xF5:
  case 0xF6: {
    std::array<std::uint8_t, 8> pattern = c.pattern;
    const std::size_t at = static_cast<std::size_t>(number - 0xF3) * 2;
    pattern[at] = byte;
    pattern[at + 1] = static_cast<std::uint8_t>(value >> 8);
    set_line_pattern(pattern);
    break;
  }
  case 0x118:
    cursor_tab(byte, cursor_cell().y);
    break;
  case 0x119:
    cursor_tab(cursor_cell().x, byte);
    break;
  case 0x11A:
    c.text_cursor.x = static_cast<std::int16_t>(value);
    keep_cursor_in(c.text_view);
    break;
  case 0x11B:
    c.text_cursor.y = static_cast<std::int16_t>(value);
    keep_cursor_in(c.text_view);
    break;
  case 0x400:
    c.bitmap = value;
    break;
  case 0x402:
    if (has_variable(kAffineTransforms)) {
      c.transform = value;
    }
    break;
  case 0x410:
    sprite_ = byte;
    break;
  default:
    break;
  }
}

} // namespace vitrine::agon
