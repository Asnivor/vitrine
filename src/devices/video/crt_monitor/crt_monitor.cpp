// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// ACCC n.n: "The Amstrad CPC CRTC Compendium" v1.11 by Longshot / Logon System (facts only). The
// CTM644 figures come from its service manual (the LA7800 sync IC) and Shaker's photographs.

#include "devices/video/crt_monitor/crt_monitor.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "common/least.h"

namespace vitrine::devices {

CrtMonitor::Profile CrtMonitor::Profile::ctm644(bool visible) {
  Profile p;
  if (visible) {
    // What a CTM644 shows (ACCC chapter 23): 4 characters of border either side of the firmware's paper,
    // 39 lines above and 33 below: 768 x 544 here, the 384 x 272 window other emulators use.
    p.trim_left += 15;
    p.trim_top += 15;
    p.trim_right += 33;
    p.trim_bottom += 17;
  }
  return p;
}

CrtMonitor::Profile CrtMonitor::Profile::cub() {
  Profile p;
  // the field oscillator free-runs at the bottom of its pull-in range (45 Hz: 347 lines) and takes a
  // sync up to 65 Hz
  p.v_free_run_extra_lines = 35;
  p.v_pull_in_centihz = 2000;
  // the TDA1180's 7 us gate, its long time constant locked and its short one hunting
  p.coincidence_gate_pixels = 56;
  p.h_fine_pixels = 56;
  p.h_loop_divisor = 16;
  p.h_slew_pixels = 8;
  p.h_capture_divisor = 2;
  p.h_inhibit_in_vsync = true;
  p.interlace_rows = true;
  // other pulses in a line are gated out: no pull
  p.step_late = p.step_early = p.lean_late = p.lean_early = {0, 0, 0, 0};
  // the picture: the 11.8 us flyback and the tube's overscan trimmed (the BBC's standard modes centred)
  p.h_pulse_centre = 32;
  p.trim_left = 106;
  p.trim_right = 102;
  p.trim_top = 40;
  p.trim_bottom = 25;
  return p;
}

namespace {

// Where a Commodore monitor's scan lies. Its size is the broadcast standard's active picture (PAL: 52 us of the
// line and 288 lines; NTSC: 52.6 us and 243) less the tube's overscan; its centring controls, set up for the
// machine, put the signal's own picture in its middle. The line loop puts the sync pulse's centre at phase 0;
// `rows_from_sync` is where the field's rows begin, in lines after the field sync begins (a triggered
// oscillator: when the pulse ends; the divider: its reset half a line in, the rest of that line row 0, so
// whole lines count from the sync).
void commodore_scan(CrtMonitor::Profile& p, const CrtMonitor::Profile::Signal& s, double overscan,
                    double rows_from_sync, int max_field_lines) {
  const double ppu = s.pixel_hz / 1e6;  // pixels a microsecond
  p.pixel_hz = s.pixel_hz;
  p.line_pixels = s.line_pixels;
  p.field_lines = s.field_lines;
  p.display_aspect = 4.0 / 3.0;
  // the loop's reach, scaled from the CTM644's (in microseconds)
  p.h_pulse_centre = 0;
  p.h_min_pulse_pixels = static_cast<int>(0.5 * ppu);
  p.h_hold_pixels = static_cast<int>(7.4 * ppu);
  p.h_fine_pixels = static_cast<int>(3.0 * ppu);
  p.h_slew_pixels = static_cast<int>(0.5 * ppu);
  p.h_inhibit_in_vsync = true;  // the field sync's broad pulses steer nothing; the flywheel coasts
  p.step_late = p.step_early = p.lean_late = p.lean_early = {0, 0, 0, 0};
  // horizontal: the visible span, centred on the signal's picture
  const double visible = (s.pal ? 52.0 : 52.6) * (1.0 - overscan) * ppu;
  const double centre = s.active_start + s.active_width / 2.0;
  const int left = static_cast<int>(std::lround(centre - visible / 2.0)) - s.sync_pixels / 2;
  const int width = static_cast<int>(std::lround(visible));
  p.buffer_width = s.line_pixels + s.line_pixels / 8;  // room for a line run slow out of lock
  p.trim_left = left;
  p.trim_right = p.buffer_width - left - width;
  // vertical: two rows a scanline, centred on the signal's picture
  const double visible_lines = (s.pal ? 288.0 : 243.0) * (1.0 - overscan);
  const double top = s.active_first_line + s.active_lines / 2.0 - visible_lines / 2.0 - rows_from_sync;
  p.buffer_lines = 2 * (max_field_lines + 4);
  p.trim_top = static_cast<int>(std::lround(2.0 * top));
  p.trim_bottom = p.buffer_lines - p.trim_top - static_cast<int>(std::lround(2.0 * visible_lines));
}

// A triggered field oscillator free-running at `free_hz` and pulled in up to `pull_in_hz` above it.
void triggered_field(CrtMonitor::Profile& p, const CrtMonitor::Profile::Signal& s, double free_hz, double pull_in_hz) {
  const double line_hz = static_cast<double>(s.pixel_hz) / s.line_pixels;
  p.v_free_run_extra_lines = static_cast<int>(std::lround(line_hz / free_hz)) - s.field_lines;
  p.v_pull_in_centihz = static_cast<int>(std::lround(100.0 * (free_hz + pull_in_hz - line_hz / (s.field_lines + p.v_free_run_extra_lines))));
}

} // namespace

// The 1701/1702 (service manual 314004-001): the HA11244's line oscillator in an AFC loop, the H-Hold knob on the
// front, and its field oscillator triggered by the separated field sync, with V-Hold. The manual gives no
// ranges, so these are a typical AFC's (estimates): it holds within 800 Hz and catches within 500, its control
// sensitivity 2.5 kHz/us; the field free-runs at 55 Hz (NTSC; 46 Hz PAL) and pulls in 10 Hz (16.5 Hz) above.
// A monitor shows a TV's overscan, about 6%.
CrtMonitor::Profile CrtMonitor::Profile::c1702(const Signal& s) {
  Profile p;
  triggered_field(p, s, s.pal ? 46.0 : 55.0, s.pal ? 16.5 : 10.0);
  commodore_scan(p, s, 0.06, 3.0, s.field_lines + p.v_free_run_extra_lines + 40);
  p.h_free_run_centihz = s.pal ? 1'562'500 : 1'573'426;
  p.h_hold_range_centihz = 80'000;
  p.h_catch_range_centihz = 50'000;
  p.h_hold_step_centihz = 5'000;
  p.h_control_hz_per_us = 2'500;
  return p;
}

// The 1084S-P1 (service manual 314688-01): a TDA2579A. Its line loop (the TDA2579's data sheet): a coincidence
// detector gating the phase detector, holding within 800 Hz, catching within 1100, the normal time constant's
// control sensitivity 5 kHz/us, the phase detector inhibited through the field sync; the oscillator set to
// 15,625 Hz (+-60 Hz). Its field: the counting divider, the search window 488-722 half lines, the narrow ones
// 522-528 and 622-628 after 12 syncs in the window. A computer monitor, set up to show 80 columns: about 3%
// overscan.
CrtMonitor::Profile CrtMonitor::Profile::c1084s(const Signal& s) {
  Profile p;
  commodore_scan(p, s, 0.03, 0.0, 361 + 2);
  p.v_divider = true;
  p.v_free_run_extra_lines = 361 - s.field_lines;
  p.coincidence_gate_pixels = static_cast<int>(3.5 * s.pixel_hz / 1e6);
  p.h_fine_pixels = p.coincidence_gate_pixels;
  p.h_loop_divisor = 8;
  p.h_capture_divisor = 2;
  p.h_free_run_centihz = s.pal ? 1'562'500 : 1'573'426;
  p.h_hold_range_centihz = 80'000;
  p.h_catch_range_centihz = 110'000;
  p.h_control_hz_per_us = 5'000;
  return p;
}

// A TV: an AFC line loop and a triggered field as the 1702's, its hold controls inside, and more overscan
// (about 8%).
CrtMonitor::Profile CrtMonitor::Profile::tv(const Signal& s) {
  Profile p = c1702(s);
  const int extra = p.v_free_run_extra_lines;
  commodore_scan(p, s, 0.08, 3.0, s.field_lines + extra + 40);
  p.h_hold_step_centihz = 0;
  return p;
}

CrtMonitor::CrtMonitor(const Profile& profile) : p_(profile) {
  frame_buffer_.assign(static_cast<std::size_t>(p_.buffer_width) * p_.buffer_lines, 0);
  output_.assign(static_cast<std::size_t>(h_displayable()) * v_displayable(), 0);
  v_escape_pixels_ = (p_.field_lines + p_.v_free_run_extra_lines) * total_pixels();
  set_v_hold(0);
  set_h_hold(0);
  reset();
}

// The H-Hold knob: the line oscillator's own frequency, against the signal's.
void CrtMonitor::set_h_hold(int steps) {
  quiet_ = 0;
  h_hold_ = std::clamp(steps, -20, 20);
  if (p_.h_free_run_centihz == 0) {
    h_locked_ = true;
    h_offset_256_ = 0;
    return;
  }
  const std::int64_t own = p_.h_free_run_centihz + static_cast<std::int64_t>(h_hold_) * p_.h_hold_step_centihz;
  const std::int64_t diff = own - line_rate_centihz();
  h_locked_ = std::abs(diff) <= (h_locked_ ? p_.h_hold_range_centihz : p_.h_catch_range_centihz);
  // the static phase error: diff / sensitivity microseconds, the oscillator running fast drawing the picture later
  h_offset_256_ = h_locked_ ? static_cast<int>(diff * pixel_hz() * 256 / (100LL * p_.h_control_hz_per_us * 1'000'000)) : 0;
  h_free_period_256_ = static_cast<int>(pixel_hz() * 100 * 256 / own);
}

int CrtMonitor::line_period_256() const {
  if (!h_locked_) {
    return h_free_period_256_;
  }
  return (h_lines_unlocked_ >= 2 && h_pulse_rejected_ ? total_pixels() + p_.h_hold_pixels : total_pixels()) * 256;
}

// The divider's window, in half lines since its reset; its end, in pixels, is where it resets itself.
std::int64_t CrtMonitor::divider_window_end() const {
  const int last = v_narrow_ ? p_.v_narrow_last[static_cast<std::size_t>(v_narrow_index_)] : p_.v_wide_last;
  return static_cast<std::int64_t>(last + 1) * total_pixels() / 2;
}

// The TDA2579's anti-top-flutter pulse, inhibiting the line phase detector: in the narrow window from the
// first equalising pulses (three and a half lines before the reset it expects) to the end of the second
// sequence (five and a half lines after it); searching, from the reset.
bool CrtMonitor::anti_top_flutter() const {
  const auto half_lines = static_cast<int>(static_cast<std::int64_t>(time_pos_v_) * 2 / total_pixels());
  return half_lines < 11 || (v_narrow_ && half_lines >= v_period_ - 7);
}

void CrtMonitor::reset_field() {
  gun_pos_v_ = 0;
  time_pos_v_ = 0;
  field_lines_ = 0;
}

// The TDA2579's vertical divider: two counts a line since its reset. A field sync beginning inside the window is
// approved and resets it half a line later; with none, it resets itself at the window's end.
void CrtMonitor::divider_clock(bool c_vsync) {
  const int total = total_pixels();
  if (c_vsync && !prev_vsync_ && v_reset_in_ == 0) {
    const int half_lines = static_cast<int>(static_cast<std::int64_t>(time_pos_v_) * 2 / total);
    const auto inside = [&](std::size_t i) {
      return half_lines >= p_.v_narrow_first[i] && half_lines <= p_.v_narrow_last[i];
    };
    const bool approved = v_narrow_ ? inside(static_cast<std::size_t>(v_narrow_index_))
                                    : half_lines >= p_.v_wide_first && half_lines <= p_.v_wide_last;
    if (approved) {
      v_reset_in_ = total / 2;
      v_period_ = half_lines + 1;  // the reset comes a count later
      if (!v_narrow_ && ++v_count_ >= p_.v_narrow_after) {
        // the narrow window of the standard the count fell in
        for (std::size_t i = 0; i < p_.v_narrow_first.size(); ++i) {
          if (inside(i)) {
            v_narrow_ = true;
            v_narrow_index_ = static_cast<int>(i);
          }
        }
        if (!v_narrow_) {
          v_count_ = p_.v_narrow_after;  // a non-standard count: still searching
        }
      } else if (v_narrow_) {
        v_count_ = std::min(v_count_ + 1, p_.v_narrow_after);
      }
    }
  }
  prev_vsync_ = c_vsync;
  if (v_reset_in_ > 0) {
    if (--v_reset_in_ == 0) {
      reset_field();
    }
  } else if (time_pos_v_ >= divider_window_end()) {
    // no sync in the window: the divider resets itself; in the narrow window that is a miss
    if (v_narrow_ && --v_count_ < 1) {
      v_narrow_ = false;
      v_count_ = 0;
    }
    reset_field();
  }
  // Rows by the lines drawn since the reset (the line oscillator's wraps), not its time: the reset falls in
  // mid-line, and counted by time each line's second half went a row down.
  gun_pos_v_ = std::min(field_lines_ * 2, p_.buffer_lines - 2);
}

// The V-Hold knob: when the oscillator retraces by itself, and so how early a VSYNC it takes.
void CrtMonitor::set_v_hold(int steps) {
  quiet_ = 0;
  v_hold_ = std::clamp(steps, -20, 20);
  const int free_run_lines = p_.field_lines + p_.v_free_run_extra_lines + v_hold_ * 2;
  v_free_run_pixels_ = free_run_lines * total_pixels();
  // the shortest period the pull-in range reaches: 1 / (f0 + pull-in)
  const std::int64_t line_rate = line_rate_centihz();  // 15625 Hz at 64 us
  const std::int64_t fastest = line_rate / free_run_lines + p_.v_pull_in_centihz;
  v_earliest_pixels_ = static_cast<int>(line_rate * total_pixels() / fastest);
}

void CrtMonitor::set_brightness(int v) { brightness_ = std::clamp(v, -100, 100); }
void CrtMonitor::set_contrast(int v) { contrast_ = std::clamp(v, 50, 150); }

void CrtMonitor::aim_light_gun(int x, int y, int max) {
  quiet_ = 0;
  if (x < 0 || y < 0) {
    light_gun_h_ = light_gun_v_ = -1;
    return;
  }
  light_gun_h_ = p_.trim_left + static_cast<int>(static_cast<std::int64_t>(x) * h_displayable() / (max + 1));
  light_gun_v_ = (p_.trim_top + static_cast<int>(static_cast<std::int64_t>(y) * v_displayable() / (max + 1))) & ~1;
}

// Whether the beam is near enough the gun's aim that the pixels must be decoded, drawn frame or not.
bool CrtMonitor::light_gun_near() const {
  return light_gun_v_ >= 0 && gun_pos_v_ >= light_gun_v_ - view_half_rows() && gun_pos_v_ <= light_gun_v_ + view_half_rows() &&
         gun_pos_h_ > light_gun_h_ - 3 * kLightGunHalfWidth && gun_pos_h_ < light_gun_h_ + 3 * kLightGunHalfWidth;
}

namespace {

// A sensor answers any gun at full drive, or a mid grey; not the dim half-level mixes.
bool lit_for_sensor(std::uint32_t colour) {
  const int r = (colour >> 16) & 0xFF, g = (colour >> 8) & 0xFF, b = colour & 0xFF;
  return r >= 0xC0 || g >= 0xC0 || b >= 0xC0 || (r >= 0x60 && g >= 0x60 && b >= 0x60);
}

// The LUM pin: R, G and B summed equally through the resistor network (the weights are unpublished).
std::uint32_t to_luminance(std::uint32_t argb) {
  const std::uint32_t lum = (((argb >> 16) & 0xFF) + ((argb >> 8) & 0xFF) + (argb & 0xFF)) / 3;
  return 0xFF000000u | (lum << 8);
}

} // namespace

void CrtMonitor::video_clock_slow(std::uint32_t colour, bool c_hsync, bool c_vsync, bool render) {
  const int total = total_pixels();
  ++time_pos_v_;

  // ---- horizontal: a phase-locked loop nudged toward each sync pulse it accepts (ACCC 14.4) ----
  h_phase_ += 256;
  const bool beam_hsync = c_hsync;
  if ((p_.h_inhibit_in_vsync && c_vsync) || (p_.v_divider && anti_top_flutter())) {
    c_hsync = false;  // the field sync inhibits the line phase detector
  }
  if (!h_locked_) {
    c_hsync = false;  // out of its hold range the oscillator runs free: no pulse steers it
  }
  if (c_hsync) {
    ++h_pulse_length_;
  }

  if (!c_hsync && prev_hsync_ && h_pulse_length_ < p_.h_min_pulse_pixels) {
    h_pulse_length_ = 0;  // too short for the deflection (ACCC 9.3.1; hsynclen)
  } else if (!c_hsync && prev_hsync_) {
    // the pulse has ended: its centre against where the loop expects it
    const int centre = h_phase_ - h_pulse_length_ * 128;
    int error = centre + p_.h_pulse_centre * 256;
    const int period = total * 256;
    if (error >= period / 2) {
      error -= period;
    } else if (error < -period / 2) {
      error += period;
    }
    if (pulse_count_ < static_cast<int>(pulse_error_.size())) {
      pulse_error_[static_cast<std::size_t>(pulse_count_)] = error;
      pulse_width_[static_cast<std::size_t>(pulse_count_)] = h_pulse_length_;
      ++pulse_count_;
    }
    // a small error is corrected as the pulse ends; the detector sees two lines' errors together
    // (Shaker D7)
    if (error >= -p_.h_fine_pixels * 256 && error <= p_.h_fine_pixels * 256 &&
        (main_fine_ < 0 || std::abs(error) < std::abs(pulse_error_[static_cast<std::size_t>(main_fine_)]))) {
      const int seen = prev_fine_valid_ ? (error + prev_fine_error_) / 2 : error;
      const int fine = std::clamp(seen, -p_.h_slew_pixels * 256, p_.h_slew_pixels * 256);
      if (main_fine_ >= 0) {
        h_phase_ += main_correction_;  // a nearer pulse replaces the earlier correction
      }
      main_correction_ = fine / p_.h_loop_divisor;
      h_phase_ -= main_correction_;
      main_fine_ = pulse_count_ - 1;
    }
    h_pulse_length_ = 0;
  }

  if (!line_weighed_ && h_phase_ >= total * 128) {
    line_weighed_ = true;
    weigh_line();
  }
  prev_hsync_ = c_hsync;

  // hunting for a pulse it keeps turning away, it slips (Shaker AT); with none it free-runs
  const int line_period = line_period_256();
  if (h_phase_ >= line_period) {
    h_phase_ -= line_period;
    ++h_lines_unlocked_;
    line_weighed_ = false;
    ++field_lines_;
  }

  const int beam = (h_phase_ + pull_fast_ + pull_slow_ + h_offset_256_) >> 8;
  gun_pos_h_ = std::min(std::max(beam, 0), p_.buffer_width - 1);

  // ---- the frame's escape: no VSYNC at all (or one that never ends) for longer than any monitor waits ----
  if (c_vsync) {
    since_vsync_ = 0;
    if (++raw_vsync_held_ > v_escape_pixels_) {
      raw_vsync_held_ = 0;
      rolled = true;
    }
  } else {
    raw_vsync_held_ = 0;
    if (++since_vsync_ >= v_escape_pixels_) {
      since_vsync_ = 0;
      rolled = true;
    }
  }

  // ---- vertical: triggered, but only within the pull-in range (ACCC 16.7); or a counting divider ----
  const bool vsync_accepted = c_vsync && (vsync_held_ > 0 || time_pos_v_ >= v_earliest_pixels_);
  if (p_.v_divider) {
    divider_clock(c_vsync);
  } else if (vsync_accepted && vsync_held_ < v_free_run_pixels_) {
    ++vsync_held_;
    gun_pos_v_ = 0;
    time_pos_v_ = 0;
    field_start_ = true;
  } else {
    const int held = vsync_held_;
    vsync_held_ = 0;
    if (time_pos_v_ >= v_free_run_pixels_) {
      gun_pos_v_ = 0;
      time_pos_v_ = 0;
      field_start_ = true;
    } else if (p_.interlace_rows) {
      if (field_start_) {
        // The field timebase triggers on the pulse's leading edge, but the rows are counted from its end.
        // The two fields of an interlaced signal begin half a line apart, and a 6845's mid-line pulse still
        // ends at a line start (it is counted in whole lines), so it is half a line shorter: a pulse of
        // whole lines is the lower field, one of about half a line over is a row higher. (Deciding from the
        // line phase at the end saw both fields alike, and drew each field's rows doubled over the other.)
        field_start_ = false;
        const int over = held % total;
        const int offset = over >= total / 4 && over < total * 3 / 4 ? 0 : 1;
        interlaced_ = offset != field_offset_;
        field_offset_ = offset;
        field_lines_ = 0;
        double_rows_ = !interlaced_;
      }
      gun_pos_v_ = std::min(field_lines_ * 2 + field_offset_, p_.buffer_lines - 2);
    } else {
      field_start_ = false;  // (only interlace_rows needs it; left set, it kept every pixel off the quiet path)
      gun_pos_v_ = std::min(time_pos_v_ / total * 2, p_.buffer_lines - 2);  // two rows a scanline
    }
  }

  // ---- the beam's colour: blanked through the syncs, else what it was given ----
  if (beam_hsync || c_vsync) {
    colour = kBlanked;
  } else if (tube_ == Tube::Green) {
    colour = to_luminance(colour);
  }

  // ---- the light gun's sensor, on every frame ----
  if (light_gun_v_ >= 0) {
    const bool in_view = gun_pos_h_ >= light_gun_h_ - kLightGunHalfWidth && gun_pos_h_ < light_gun_h_ + kLightGunHalfWidth &&
                         gun_pos_v_ >= light_gun_v_ - view_half_rows() && gun_pos_v_ <= light_gun_v_ + view_half_rows();
    const bool lit = in_view && lit_for_sensor(colour);
    const bool on_aim_line = lit && gun_pos_v_ == light_gun_v_;
    if (on_aim_line && !light_gun_lit_) {
      light_gun_strobe = true;
    }
    light_gun_lit_ = on_aim_line;
    if (sensor_shape_ == SensorShape::Pulse) {
      if (lit) {
        sensor_hold_ = kPulseDecay;
      } else if (sensor_hold_ > 0) {
        --sensor_hold_;
      }
    } else {
      // a phototransistor: about a line's delay, then held about 26 lines (openMSX's Gun Stick)
      if (on_aim_line && sensor_delay_ < 0 && sensor_hold_ == 0) {
        sensor_delay_ = total;
      }
      if (sensor_delay_ >= 0) {
        if (sensor_delay_-- == 0) {
          sensor_hold_ = 26 * total;
        }
      } else if (sensor_hold_ > 0) {
        --sensor_hold_;
      }
    }
  }

  quiet_ = quiet_run();
  if (!render) {
    return;
  }
  const auto cur = static_cast<std::size_t>(gun_pos_v_) * static_cast<std::size_t>(p_.buffer_width) + static_cast<std::size_t>(gun_pos_h_);
  frame_buffer_[cur] = colour;
  const auto next = cur + static_cast<std::size_t>(p_.buffer_width);
  if (double_rows_ && next < frame_buffer_.size()) {
    frame_buffer_[next] = colour;
  }
}

// The quiet pixels that can follow (video_clock's fast path): with no sync this pixel or held, the
// green tube's conversion and the light gun aside, each next pixel only moves the beam, until the
// half line is reached (the pulses weighed), the line ends, the frame's escape or free-run comes, or
// the beam moves down to the next scanline. One short of the first of those: that pixel goes slowly.
void CrtMonitor::video_run(const std::uint32_t* colours, int count, bool render) {
  const bool green = tube_ == Tube::Green;
  if (!green && quiet_ >= count && count > 0) { // all of it at once, as nearly always
    const int first = (h_phase_ + 256 + pull_fast_ + pull_slow_ + h_offset_256_) >> 8, width = p_.buffer_width;
    if (first >= 0 && first + count <= width) {
      quiet_ -= count;
      time_pos_v_ += count;
      since_vsync_ += count;
      h_phase_ += 256 * count;
      gun_pos_h_ = first + count - 1;
      if (render) {
        const auto place = static_cast<std::size_t>(gun_pos_v_) * static_cast<std::size_t>(width);
        std::uint32_t* const row = frame_buffer_.data() + place + first;
        std::copy_n(colours, count, row);
        if (double_rows_ && place + static_cast<std::size_t>(width) < frame_buffer_.size()) {
          std::copy_n(colours, count, row + width);
        }
      }
      return;
    }
  }
  std::uint32_t seen = kBlanked, shown = to_luminance(kBlanked); // the last colour and how the green tube shows it
  while (count > 0) {
    const int quiet = green ? calm_run() : quiet_;
    if (quiet <= 0) {
      video_clock_slow(*colours++, false, false, render);
      --count;
      continue;
    }
    const int run = std::min(quiet, count);
    const int first = (h_phase_ + 256 + pull_fast_ + pull_slow_ + h_offset_256_) >> 8, last = first + run - 1;
    const int width = p_.buffer_width;
    if (!green) {
      quiet_ -= run;
    }
    time_pos_v_ += run;
    since_vsync_ += run;
    h_phase_ += 256 * run;
    gun_pos_h_ = std::clamp(last, 0, width - 1);
    if (render) {
      const auto luminance = [&](std::uint32_t colour) {
        if (colour != seen) {
          seen = colour;
          shown = to_luminance(colour);
        }
        return shown;
      };
      const auto draw = [&](std::uint32_t* row) { // what is beyond an end of the row is all drawn at the end
        const int from = std::clamp(-first, 0, run), to = std::clamp(width - first, from, run);
        if (from > 0) {
          row[0] = green ? luminance(colours[from - 1]) : colours[from - 1];
        }
        if (green) {
          std::transform(colours + from, colours + to, row + std::max(first, 0), luminance);
        } else {
          std::copy(colours + from, colours + to, row + std::max(first, 0));
        }
        if (last >= width) {
          row[width - 1] = green ? luminance(colours[run - 1]) : colours[run - 1];
        }
      };
      const auto row = static_cast<std::size_t>(gun_pos_v_) * static_cast<std::size_t>(width);
      const std::size_t next = row + static_cast<std::size_t>(width);
      draw(frame_buffer_.data() + row);
      if (double_rows_ && next < frame_buffer_.size()) {
        draw(frame_buffer_.data() + next);
      }
    }
    colours += run;
    count -= run;
  }
}

void CrtMonitor::video_line(const std::uint32_t* colours, int count, int sync, int sync_end, bool c_vsync, bool render) {
  video_dots(colours, sync, false, c_vsync, render);
  video_dots(colours + sync, sync_end - sync, true, c_vsync, render);
  video_dots(colours + sync_end, count - sync_end, false, c_vsync, render);
}

void CrtMonitor::video_sync(const std::uint32_t* colours, int count, bool c_hsync, bool c_vsync, bool render) {
  while (count > 0) {
    const int run = std::min(steady_run(c_hsync, c_vsync), count);
    if (run <= 0) {
      video_clock_slow(*colours++, c_hsync, c_vsync, render);
      --count;
      continue;
    }
    const int first = (h_phase_ + 256 + pull_fast_ + pull_slow_ + h_offset_256_) >> 8, last = first + run - 1;
    const int width = p_.buffer_width;
    h_phase_ += 256 * run;
    if (prev_hsync_) {
      h_pulse_length_ += run;
    }
    if (c_vsync) {
      raw_vsync_held_ += run;
      vsync_held_ += run;
    } else {
      since_vsync_ += run;
      time_pos_v_ += run;
    }
    gun_pos_h_ = std::clamp(last, 0, width - 1);
    quiet_ = quiet_run();
    if (render) {
      const auto row = static_cast<std::size_t>(gun_pos_v_) * static_cast<std::size_t>(width);
      const std::size_t next = row + static_cast<std::size_t>(width);
      const int from = std::clamp(first, 0, width - 1), blanked = gun_pos_h_ - from + 1;
      std::fill_n(frame_buffer_.data() + row + from, blanked, kBlanked);
      if (double_rows_ && next < frame_buffer_.size()) {
        std::fill_n(frame_buffer_.data() + next + from, blanked, kBlanked);
      }
    }
    colours += run;
    count -= run;
  }
}

int CrtMonitor::steady_run(bool c_hsync, bool c_vsync) const {
  const bool steers = c_hsync && h_locked_ && !(p_.h_inhibit_in_vsync && c_vsync);
  if (p_.v_divider || light_gun_v_ >= 0 || prev_hsync_ != steers || (raw_vsync_held_ != 0) != c_vsync ||
      (vsync_held_ != 0) != c_vsync || (!c_vsync && field_start_)) {
    return 0;
  }
  std::int64_t run = before_mark(line_period_256());
  if (!line_weighed_) {
    run = std::min(run, before_mark(static_cast<std::int64_t>(total_pixels()) * 128));
  }
  if (c_vsync) {
    run = std::min<std::int64_t>(run, v_escape_pixels_ - raw_vsync_held_ - 1);
    run = std::min<std::int64_t>(run, v_free_run_pixels_ - vsync_held_ - 1);
  } else {
    run = std::min(run, before_field_mark());
  }
  return run > 0 ? static_cast<int>(run) : 0;
}

// How many pixels come before h_phase_ reaches a mark; the pixel that reaches it is not among them.
std::int64_t CrtMonitor::before_mark(std::int64_t mark) const {
  const std::int64_t gap = mark - h_phase_;
  return gap <= 0 ? 0 : (gap + 255) / 256 - 1;
}

// How many come before the field's timebase does something, or the beam's row changes.
std::int64_t CrtMonitor::before_field_mark() const {
  const int total = total_pixels();
  return least(v_escape_pixels_ - since_vsync_ - 1, v_free_run_pixels_ - time_pos_v_ - 1,
               total - 1 - time_pos_v_ % total);
}

int CrtMonitor::quiet_run() const { return tube_ == Tube::Green ? 0 : calm_run(); }

int CrtMonitor::calm_run() const {
  if (prev_hsync_ || vsync_held_ != 0 || raw_vsync_held_ != 0 || h_pulse_length_ != 0 || light_gun_v_ >= 0 || field_start_) {
    return 0;
  }
  if (p_.v_divider && (prev_vsync_ || v_reset_in_ > 0)) {
    return 0;
  }
  std::int64_t run = before_mark(line_period_256());
  if (p_.v_divider) {
    run = std::min<std::int64_t>(run, divider_window_end() - time_pos_v_ - 1);
  }
  if (!line_weighed_) {
    run = std::min(run, before_mark(static_cast<std::int64_t>(total_pixels()) * 128));
  }
  run = std::min(run, before_field_mark());
  return run > 0 ? static_cast<int>(run) : 0;
}

// The line's pulses weighed at mid-line: the nearest steers the oscillator; any other pulls the
// picture, a fast step and a slow lean (fitted to Shaker D3 on a CTM; D4 for several).
void CrtMonitor::weigh_line() {
  int main = -1;
  for (int i = 0; i < pulse_count_; ++i) {
    if (main < 0 || std::abs(pulse_error_[static_cast<std::size_t>(i)]) < std::abs(pulse_error_[static_cast<std::size_t>(main)])) {
      main = i;
    }
  }
  if (p_.coincidence_gate_pixels > 0) {
    // the TDA1180: a pulse inside the gate was taken as it ended (the long time constant); out of
    // coincidence the short one swings the oscillator toward the nearest pulse; nothing else pulls
    if (main >= 0) {
      const int error = pulse_error_[static_cast<std::size_t>(main)];
      if (std::abs(error) > p_.coincidence_gate_pixels * 256) {
        h_phase_ -= error / p_.h_capture_divisor;
      }
      h_lines_unlocked_ = 0;
      h_pulse_rejected_ = false;
    }
    prev_fine_valid_ = main_fine_ >= 0;
    prev_fine_error_ = prev_fine_valid_ ? pulse_error_[static_cast<std::size_t>(main_fine_)] : 0;
    pulse_count_ = 0;
    main_fine_ = -1;
    main_correction_ = 0;
    return;
  }
  const int total = total_pixels();
  int pull_fast = 0, pull_slow = 0;
  if (main >= 0) {
    const int error = pulse_error_[static_cast<std::size_t>(main)];
    if (error >= -p_.h_hold_pixels * 256 && error <= p_.h_hold_pixels * 256) {
      if (main != main_fine_) {
        if (main_fine_ >= 0) {
          h_phase_ += main_correction_;
        }
        h_phase_ -= error;  // a large error: a jump
      }
      h_lines_unlocked_ = 0;
      h_pulse_rejected_ = false;
    } else {
      h_pulse_rejected_ = true;
    }
    int seconds = 0;
    for (int i = 0; i < pulse_count_; ++i) {
      if (i == main) {
        continue;
      }
      int d = (pulse_error_[static_cast<std::size_t>(i)] - error) / 256;
      const int width = pulse_width_[static_cast<std::size_t>(i)];
      // within 6 us of the line's own: part of the same sync (ACCC 9.3.1; Shaker D1)
      if (d > -p_.h_sync_complex_pixels && d < p_.h_sync_complex_pixels) {
        continue;
      }
      ++seconds;
      if (asic_calibrated_) {
        d += p_.asic_calibration_pixels;
      }
      if (d > 0 && d < total / 2) {
        pull_fast -= pull(p_.step_late, width, late_step_weight(d));
        pull_slow -= pull(p_.lean_late, width, ramp(d, 320, 480));
      } else {
        const int early = d <= 0 ? -d : total - d;
        pull_fast += pull(p_.step_early, width, ramp(early, 448, 540));
        pull_slow += pull(p_.lean_early, width, ramp(early, 320, 480));
      }
    }
    if (seconds > 1) {
      pull_slow = 0;  // several: the step and no lean (Shaker D4)
    }
  }
  prev_fine_valid_ = main_fine_ >= 0;
  prev_fine_error_ = prev_fine_valid_ ? pulse_error_[static_cast<std::size_t>(main_fine_)] : 0;
  pulse_count_ = 0;
  main_fine_ = -1;
  main_correction_ = 0;
  pull_fast_ += static_cast<int>((pull_fast - static_cast<std::int64_t>(pull_fast_)) * p_.pull_fast_256 / 256);
  pull_slow_ += static_cast<int>((pull_slow - static_cast<std::int64_t>(pull_slow_)) * (pull_slow != 0 ? p_.pull_slow_256 : p_.pull_fast_256) / 256);
}

int CrtMonitor::pull(const std::array<int, 4>& table, int width, int weight) const {
  const auto& w = p_.pull_widths;
  int px256;
  if (width <= w[0]) {
    px256 = table[0] * 256 * std::max(0, width) / w[0];
  } else if (width >= w[3]) {
    px256 = table[3] * 256;
  } else {
    std::size_t i = 1;
    while (width > w[i]) {
      ++i;
    }
    px256 = table[i - 1] * 256 + (table[i] - table[i - 1]) * 256 * (width - w[i - 1]) / (w[i] - w[i - 1]);
  }
  return px256 * weight / 256;
}

int CrtMonitor::late_step_weight(int distance) const {
  const auto& at = p_.late_step_at;
  const auto& weight = p_.late_step_weight;
  if (distance <= at[0]) {
    return weight[0];
  }
  for (std::size_t i = 1; i < at.size(); ++i) {
    if (distance <= at[i]) {
      return weight[i - 1] + (weight[i] - weight[i - 1]) * (distance - at[i - 1]) / (at[i] - at[i - 1]);
    }
  }
  return 0;
}

void CrtMonitor::copy_picture() {
  const int w = h_displayable(), h = v_displayable();
  for (int y = 0; y < h; ++y) {
    std::copy_n(picture_row(y), w, output_.data() + static_cast<std::size_t>(y) * w);
  }
}

// Once an emulated frame: the picture, blended with the last as a phosphor's persistence blends it
// (the CPC's own gigascreen: Pinball Dreams' eagle), then the picture controls.
void CrtMonitor::end_frame() {
  if (!blend_frames_) {
    blend_ready_ = false;
    copy_picture();
    apply_picture_controls();
    return;
  }
  const int w = h_displayable(), h = v_displayable();
  previous_.resize(output_.size());
  if (!blend_ready_) {
    for (int y = 0; y < h; ++y) {
      std::copy_n(picture_row(y), w, previous_.data() + static_cast<std::size_t>(y) * w);
    }
    blend_ready_ = true;
  }
  for (int y = 0; y < h; ++y) {
    const std::uint32_t* const now = picture_row(y);
    std::uint32_t* const before = previous_.data() + static_cast<std::size_t>(y) * w;
    std::uint32_t* const out = output_.data() + static_cast<std::size_t>(y) * w;
    for (int x = 0; x < w; ++x) {
      out[x] = 0xFF000000u | (((now[x] >> 1) & 0x7F7F7F) + ((before[x] >> 1) & 0x7F7F7F));
    }
    std::copy_n(now, w, before);
  }
  apply_picture_controls();
}

// Brightness offsets every channel (both Amstrad monitors have the knob); contrast, a gain, only on the
// green screen.
void CrtMonitor::apply_picture_controls() {
  const int gain = tube_ == Tube::Green ? contrast_ : 100;
  if (brightness_ == 0 && gain == 100) {
    for (auto& c : output_) {
      c |= 0xFF000000u;
    }
    return;
  }
  std::array<std::uint8_t, 256> lut{};
  const int offset = brightness_ * 128 / 100;
  for (int i = 0; i < 256; ++i) {
    lut[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(std::clamp(i * gain / 100 + offset, 0, 255));
  }
  for (auto& c : output_) {
    c = 0xFF000000u | (static_cast<std::uint32_t>(lut[(c >> 16) & 0xFF]) << 16) | (static_cast<std::uint32_t>(lut[(c >> 8) & 0xFF]) << 8) |
        lut[c & 0xFF];
  }
}

void CrtMonitor::reset() {
  gun_pos_h_ = gun_pos_v_ = 0;
  h_phase_ = h_pulse_length_ = h_lines_unlocked_ = 0;
  h_pulse_rejected_ = false;
  pulse_count_ = 0;
  main_fine_ = -1;
  main_correction_ = 0;
  prev_fine_valid_ = false;
  prev_fine_error_ = 0;
  line_weighed_ = false;
  pull_fast_ = pull_slow_ = 0;
  // switched on ready for the first VSYNC, not slipping into lock for a dozen frames
  time_pos_v_ = v_earliest_pixels_;
  vsync_held_ = since_vsync_ = raw_vsync_held_ = 0;
  field_lines_ = field_offset_ = 0;
  field_start_ = interlaced_ = false;
  double_rows_ = true;
  quiet_ = 0;
  rolled = false;
  std::fill(frame_buffer_.begin(), frame_buffer_.end(), 0u);
}

void CrtMonitor::sync_state(emu::StateArchive& ar) {
  ar.section("crt_monitor", 1, [&] {
    ar.sync("gun_pos_h", gun_pos_h_);
    ar.sync("h_phase", h_phase_);
    ar.sync("prev_fine_error", prev_fine_error_);
    ar.sync("prev_fine_valid", prev_fine_valid_);
    ar.sync("h_pulse_length", h_pulse_length_);
    ar.sync("h_lines_unlocked", h_lines_unlocked_);
    ar.sync("h_pulse_rejected", h_pulse_rejected_);
    ar.sync_array("pulse_error", std::span(pulse_error_));
    ar.sync_array("pulse_width", std::span(pulse_width_));
    ar.sync("pulse_count", pulse_count_);
    ar.sync("line_weighed", line_weighed_);
    ar.sync("main_fine", main_fine_);
    ar.sync("main_correction", main_correction_);
    ar.sync("pull_fast", pull_fast_);
    ar.sync("pull_slow", pull_slow_);
    ar.sync("gun_pos_v", gun_pos_v_);
    ar.sync("light_gun_lit", light_gun_lit_);
    ar.sync("light_gun_strobe", light_gun_strobe);
    ar.sync("sensor_delay", sensor_delay_);
    ar.sync("sensor_hold", sensor_hold_);
    ar.sync("time_pos_v", time_pos_v_);
    ar.sync("vsync_held", vsync_held_);
    ar.sync("since_vsync", since_vsync_);
    ar.sync("raw_vsync_held", raw_vsync_held_);
    ar.sync("prev_hsync", prev_hsync_);
    ar.sync("rolled", rolled);
    // The picture on the tube (its visible area): the last frame, which the next is blended with, and,
    // for an interlaced signal, the other field's rows that the next pictures still show
    std::vector<std::uint8_t> rows;
    const int w = h_displayable(), h = v_displayable();
    if (!ar.is_reading()) {
      rows.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
      auto* out = rows.data();
      for (int y = 0; y < h; ++y) {
        const auto* src = frame_buffer_.data() + static_cast<std::size_t>(y + p_.trim_top) * p_.buffer_width + p_.trim_left;
        for (int x = 0; x < w; ++x) {
          *out++ = static_cast<std::uint8_t>(src[x] >> 16);
          *out++ = static_cast<std::uint8_t>(src[x] >> 8);
          *out++ = static_cast<std::uint8_t>(src[x]);
        }
      }
    }
    ar.sync_vector("picture", rows);
    ar.sync("blend_ready", blend_ready_);
    if (ar.is_reading() && rows.size() == static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3) {
      const auto* in = rows.data();
      previous_.resize(output_.size());
      for (int y = 0; y < h; ++y) {
        auto* dst = frame_buffer_.data() + static_cast<std::size_t>(y + p_.trim_top) * p_.buffer_width + p_.trim_left;
        for (int x = 0; x < w; ++x, in += 3) {
          dst[x] = 0xFF000000u | (static_cast<std::uint32_t>(in[0]) << 16) | (static_cast<std::uint32_t>(in[1]) << 8) | in[2];
          previous_[static_cast<std::size_t>(y) * w + x] = dst[x];
        }
      }
    }
    if (p_.interlace_rows) {
      ar.sync("field_lines", field_lines_);
      ar.sync("field_offset", field_offset_);
      ar.sync("field_start", field_start_);
      ar.sync("interlaced", interlaced_);
      ar.sync("double_rows", double_rows_);
    }
  });
  quiet_ = 0;  // worked out again by the next pixel
}

} // namespace vitrine::devices
