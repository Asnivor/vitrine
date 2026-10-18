// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

// ACCC n.n: "The Amstrad CPC CRTC Compendium" v1.11 by Longshot / Logon System (facts only). The
// CTM644 figures come from its service manual (the LA7800 sync IC) and Shaker's photographs.

#include "devices/video/crt_monitor/crt_monitor.h"

#include <algorithm>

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

CrtMonitor::CrtMonitor(const Profile& profile) : p_(profile) {
  frame_buffer_.assign(static_cast<std::size_t>(p_.buffer_width) * p_.buffer_lines, 0);
  output_.assign(static_cast<std::size_t>(h_displayable()) * v_displayable(), 0);
  v_escape_pixels_ = (p_.field_lines + p_.v_free_run_extra_lines) * total_pixels();
  set_v_hold(0);
  reset();
}

// The V-Hold knob: when the oscillator retraces by itself, and so how early a VSYNC it takes.
void CrtMonitor::set_v_hold(int steps) {
  quiet_ = 0;
  v_hold_ = std::clamp(steps, -20, 20);
  const int free_run_lines = p_.field_lines + p_.v_free_run_extra_lines + v_hold_ * 2;
  v_free_run_pixels_ = free_run_lines * total_pixels();
  // the shortest period the pull-in range reaches: 1 / (f0 + pull-in)
  const std::int64_t line_rate_centihz = 100LL * 1'000'000 / p_.line_period_us;  // 15625 Hz at 64 us
  const std::int64_t fastest = line_rate_centihz / free_run_lines + p_.v_pull_in_centihz;
  v_earliest_pixels_ = static_cast<int>(line_rate_centihz * total_pixels() / fastest);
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
  if (p_.h_inhibit_in_vsync && c_vsync) {
    c_hsync = false;  // the field sync inhibits the line phase detector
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
  const int line_period = h_lines_unlocked_ >= 2 && h_pulse_rejected_ ? total + p_.h_hold_pixels : total;
  if (h_phase_ >= line_period * 256) {
    h_phase_ -= line_period * 256;
    ++h_lines_unlocked_;
    line_weighed_ = false;
    ++field_lines_;
  }

  const int beam = (h_phase_ + pull_fast_ + pull_slow_) >> 8;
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

  // ---- vertical: triggered, but only within the pull-in range (ACCC 16.7) ----
  const bool vsync_accepted = c_vsync && (vsync_held_ > 0 || time_pos_v_ >= v_earliest_pixels_);
  if (vsync_accepted && vsync_held_ < v_free_run_pixels_) {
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
int CrtMonitor::quiet_run() const {
  if (prev_hsync_ || vsync_held_ != 0 || raw_vsync_held_ != 0 || h_pulse_length_ != 0 || tube_ == Tube::Green ||
      light_gun_v_ >= 0 || field_start_) {
    return 0;
  }
  const int total = total_pixels();
  // pixels j = 1.. until h_phase_ + 256 j reaches a mark; the pixel that reaches it is not quiet
  const auto before = [&](std::int64_t mark) -> std::int64_t {
    const std::int64_t gap = mark - h_phase_;
    return gap <= 0 ? 0 : (gap + 255) / 256 - 1;
  };
  std::int64_t run = before(static_cast<std::int64_t>(
      (h_lines_unlocked_ >= 2 && h_pulse_rejected_ ? total + p_.h_hold_pixels : total)) * 256);
  if (!line_weighed_) {
    run = std::min(run, before(static_cast<std::int64_t>(total) * 128));
  }
  run = std::min<std::int64_t>(run, v_escape_pixels_ - since_vsync_ - 1);
  run = std::min<std::int64_t>(run, v_free_run_pixels_ - time_pos_v_ - 1);
  run = std::min<std::int64_t>(run, total - 1 - time_pos_v_ % total);  // the same scanline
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
    const auto* src = frame_buffer_.data() + static_cast<std::size_t>(y + p_.trim_top) * p_.buffer_width + p_.trim_left;
    std::copy(src, src + w, output_.data() + static_cast<std::size_t>(y) * w);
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
  for (int y = 0; y < h; ++y) {
    const auto src = static_cast<std::size_t>(y + p_.trim_top) * p_.buffer_width + p_.trim_left;
    const auto dst = static_cast<std::size_t>(y) * w;
    for (int x = 0; x < w; ++x) {
      const std::uint32_t now = frame_buffer_[src + x];
      const std::uint32_t before = blend_ready_ ? previous_[dst + x] : now;
      previous_[dst + x] = now;
      output_[dst + x] = 0xFF000000u | (((now >> 1) & 0x7F7F7F) + ((before >> 1) & 0x7F7F7F));
    }
  }
  blend_ready_ = true;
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
