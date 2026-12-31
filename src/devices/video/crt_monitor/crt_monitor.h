// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <array>
#include <cstdint>
#include <vector>

namespace vitrine::devices {

// A CRT monitor fed RGB (or luminance) and composite sync, a pixel at a time: its beam, its horizontal
// phase-locked loop and its triggered vertical oscillator, a light gun's sensor, and the picture
// controls. The machine decides nothing about where the picture lands; the monitor's oscillators do,
// exactly as on the bench - an HSYNC moved by a character moves the picture by a character over a few
// lines, a VSYNC that wanders rolls it, a machine giving no VSYNC at all is caught by the escape that
// lets its frame end.
//
// Everything that belongs to one model of monitor - its timing, its PLL's response and the measured way
// a second sync in a line pulls its picture - is a Profile; the Amstrad CTM644 is the first, measured
// against Shaker's photographs on real hardware (see docs/amstradcpc.md).
class CrtMonitor {
public:
  struct Profile {
    // timing, in the machine's pixel clock
    int pixels_per_us = 16;  // the CPC's 16 MHz
    int line_period_us = 64;
    int field_lines = 312;
    int buffer_width = 1024;  // the working buffer: the whole line, sync included
    int buffer_lines = 625;   // two rows a scanline
    // the vertical oscillator: free-running this many lines past a field (below 50 Hz, so pulses pull it
    // forward), and pullable this far above (LA7800: 9-11 Hz)
    int v_free_run_extra_lines = 16;
    int v_pull_in_centihz = 1000;
    // the horizontal loop
    int h_hold_pixels = 118;       // how early a pulse may come and be taken; the slip while hunting
    int h_pulse_centre = 26;       // where the loop expects a pulse's centre before phase 0
    int h_min_pulse_pixels = 8;    // the shortest pulse the deflection sees
    int h_fine_pixels = 48;        // errors up to this are corrected gradually
    int h_loop_divisor = 8;        // the fraction of a small error corrected a line
    int h_slew_pixels = 8;         // the phase detector's limited output
    int h_sync_complex_pixels = 96;  // another pulse within this of the line's own belongs to it
    int asic_calibration_pixels = 16;  // a monitor aligned for a later HSYNC
    // a second sync in the line: step and lean (pixels) at four pulse widths, for late and early ones
    std::array<int, 4> pull_widths{18, 34, 50, 64};
    std::array<int, 4> step_late{6, 10, 15, 21}, step_early{6, 11, 17, 21};
    std::array<int, 4> lean_late{26, 34, 43, 59}, lean_early{10, 10, 10, 10};
    int pull_fast_256 = 73, pull_slow_256 = 3;  // 256(1 - e^-1/3), 256(1 - e^-1/73) per line
    // the late step's weight against distance (pixel clocks), measured
    std::array<int, 5> late_step_at{320, 464, 480, 496, 512}, late_step_weight{256, 154, 159, 72, 0};
    // the picture handed to the front end: the working buffer less these
    int trim_left = 121, trim_top = 39, trim_right = 87, trim_bottom = 10;
    double display_aspect = 4.0 / 3.0;
    // ---- a TDA1180-style line timebase (the Microvitec Cub) ----
    // A coincidence gate (this many pixels either side of the expected pulse; 0: the LA7800's model
    // above): locked, the phase detector sees only pulses within the gate, with the long time constant
    // (h_loop_divisor), and other pulses in the line do nothing; with the main pulse outside it, the
    // short time constant swings the oscillator a 1/h_capture_divisor of the error each line.
    int coincidence_gate_pixels = 0;
    int h_capture_divisor = 2;
    // the field sync pulse inhibits the line phase detector (no "top flutter" from equalising pulses)
    bool h_inhibit_in_vsync = false;
    // Rows follow the scanlines since the field began (not the time), and a field that begins half a
    // line later lands a row lower: an interlaced signal draws each field on its own rows, the two
    // interleaved as on the tube; a progressive one fills both rows of each scanline.
    bool interlace_rows = false;

    // ---- a signal off the whole-microsecond grid (the C64's VIC-II) ----
    // The line in pixels (0: line_period_us x pixels_per_us) and the pixel clock in Hz (0: pixels_per_us MHz).
    int line_pixels = 0;
    int pixel_hz = 0;
    // ---- the line oscillator's own frequency (0: it always runs at the signal's) ----
    // It free-runs at h_free_run_centihz, plus h_hold_step_centihz a step of the H-Hold knob. A signal within
    // h_hold_range_centihz of it holds it locked; once lost, it catches one again within h_catch_range_centihz.
    // Locked, the loop's finite gain leaves a static phase error, the frequency difference over the control
    // sensitivity (h_control_hz_per_us), which moves the picture across; out of lock the line runs at its own
    // rate, the pulses steer nothing and the picture tears into slanting bands.
    int h_free_run_centihz = 0;
    int h_hold_range_centihz = 0, h_catch_range_centihz = 0;
    int h_hold_step_centihz = 0;
    int h_control_hz_per_us = 0;
    // ---- a counting vertical divider (the TDA2579), in place of the triggered oscillator ----
    // Counting half lines since its reset, it takes a field sync only inside a window: the wide (search) window
    // until v_narrow_after syncs have come inside it, then the narrow one (60 Hz or 50 Hz, whichever the count
    // fell in). With no sync in the window it resets itself at the window's end; in the narrow window each
    // miss counts down, and at none left it searches again. The reset comes half a line after the sync began.
    bool v_divider = false;
    int v_wide_first = 488, v_wide_last = 722;
    std::array<int, 2> v_narrow_first{522, 622}, v_narrow_last{528, 628};
    int v_narrow_after = 12;

    // The Amstrad CTM640/CTM644 (and the GT64/GT65, set up by eye on the same signals). `visible`:
    // what a CTM shows (ACCC chapter 23: 48 characters across from the 15th after C0 = R2, 272 lines
    // from the 34th after VSYNC), else the whole picture the signal carries.
    static Profile ctm644(bool visible);
    // The Microvitec Cub (1431, the school BBC's), from its service manual: a TDA1180P line timebase (7 us
    // coincidence gate, line pull-in 15-16 kHz), a TDA1170S field timebase (pull-in 45-65 Hz), 11.8 us line
    // flyback.
    static Profile cub();

    // ---- Commodore's monitors for the C64 (docs/research/commodore-monitors.md) ----
    // The signal they are fed: its pixel clock, its line and field, its line sync's width (pixels), and its
    // picture: from `active_start` pixels after the line sync's leading edge for `active_width`, and from
    // `active_first_line` lines after the field sync begins for `active_lines`. The monitors' centring
    // controls put that picture in the middle of the scan.
    struct Signal {
      int pixel_hz = 0;
      int line_pixels = 0;
      int field_lines = 0;
      int sync_pixels = 0;
      bool pal = true;
      int active_start = 0, active_width = 0;
      int active_first_line = 0, active_lines = 0;
    };
    // The 1701/1702 (JVC's CM-141 chassis): an HA11244 line and field oscillator, the line an AFC loop, the
    // field triggered (V-Hold), with H-Hold and V-Hold on the front.
    static Profile c1702(const Signal& s);
    // The 1084S-P (Philips): a TDA2579A, its line loop gated by a coincidence detector, its field a counting
    // divider; no hold controls.
    static Profile c1084s(const Signal& s);
    // A TV through the modulator: an AFC line loop and a triggered field, overscanned more.
    static Profile tv(const Signal& s);
  };

  enum class Tube : int { Colour, Green };  // a green screen takes the LUM pin: R + G + B summed
  enum class SensorShape : int { Held, Pulse };

  explicit CrtMonitor(const Profile& profile);

  // One pixel clock: the colour (RGB, alpha ignored) and the two composite sync windows. `render`
  // false still runs the beam and the sensor (a frame no one will see).
  //
  // Most pixels change nothing but the beam's place: no sync now or a pixel ago, none being held, no
  // light gun, and no line, half line or frame threshold reached. The slow path, which does
  // everything, works out after each pixel how many such quiet pixels can follow before anything
  // else could happen (quiet_), and those take this inline path: the same result, a few adds. Any
  // sync edge, wherever in the line (a CRTC's mid-line HSYNC or VSYNC), ends the run.
  void video_clock(std::uint32_t colour, bool c_hsync, bool c_vsync, bool render) {
    if (quiet_ > 0 && !c_hsync && !c_vsync) {
      --quiet_;
      ++time_pos_v_;
      h_phase_ += 256;
      ++since_vsync_;
      const int beam = (h_phase_ + pull_fast_ + pull_slow_ + h_offset_256_) >> 8;
      gun_pos_h_ = beam < 0 ? 0 : beam >= p_.buffer_width ? p_.buffer_width - 1 : beam;
      if (render) {
        const auto cur = static_cast<std::size_t>(gun_pos_v_) * static_cast<std::size_t>(p_.buffer_width) +
                         static_cast<std::size_t>(gun_pos_h_);
        frame_buffer_[cur] = colour;
        if (const auto next = cur + static_cast<std::size_t>(p_.buffer_width); double_rows_ && next < frame_buffer_.size()) {
          frame_buffer_[next] = colour;
        }
      }
      return;
    }
    video_clock_slow(colour, c_hsync, c_vsync, render);
  }
  // The same as video_clock() for each of `count` pixels, none of them in a sync, but faster.
  void video_run(const std::uint32_t* colours, int count, bool render);
  // The same for pixels that all have the syncs at the same levels.
  void video_dots(const std::uint32_t* colours, int count, bool c_hsync, bool c_vsync, bool render) {
    if (c_hsync || c_vsync) {
      video_sync(colours, count, c_hsync, c_vsync, render);
    } else {
      video_run(colours, count, render);
    }
  }
  // A line of `count` pixels with its horizontal sync from one place up to another, and in the vertical sync or not.
  void video_line(const std::uint32_t* colours, int count, int sync, int sync_end, bool c_vsync, bool render);

  // ---- the frame ----
  // The vertical oscillator gave up waiting for any VSYNC (or one never ended): the machine's frame
  // ends on it. Cleared by the machine.
  bool rolled = false;
  // Pick up the finished picture once per emulated frame (blend, picture controls).
  void end_frame();
  // The picture: width x height, ARGB.
  [[nodiscard]] const std::vector<std::uint32_t>& picture() const { return output_; }
  [[nodiscard]] int width() const { return h_displayable(); }
  [[nodiscard]] int height() const { return v_displayable(); }
  [[nodiscard]] int virtual_height() const {
    return static_cast<int>(v_displayable() * (static_cast<double>(h_displayable()) / v_displayable()) / p_.display_aspect);
  }

  // ---- settings (display only) ----
  void set_tube(Tube t) {
    tube_ = t;
    quiet_ = 0;
  }
  [[nodiscard]] Tube tube() const { return tube_; }
  void set_v_hold(int steps);  // -20..20, two lines of free-running period a step
  void set_h_hold(int steps);  // -20..20, h_hold_step_centihz a step (a profile with its own line oscillator)
  [[nodiscard]] bool h_locked() const { return h_locked_; }
  [[nodiscard]] bool v_narrow_window() const { return v_narrow_; }  // the divider has found the standard
  void set_brightness(int v);  // -100..100
  void set_contrast(int v);    // 50..150, the green screen's knob
  void set_blend_frames(bool b) { blend_frames_ = b; }
  // Aligned for an ASIC machine's later HSYNC (ACCC 15.1).
  void set_asic_calibrated(bool b) { asic_calibrated_ = b; }

  // ---- a light gun ----
  // Aimed at a fraction of the picture, in `max`ths; negative: no gun.
  void aim_light_gun(int x, int y, int max);
  [[nodiscard]] bool light_gun_near() const;
  [[nodiscard]] bool light_gun_aimed() const { return light_gun_v_ >= 0; }
  bool light_gun_strobe = false;  // the sensor's output rose (a latching gun); the machine clears it
  [[nodiscard]] bool light_sensor_output() const { return sensor_hold_ > 0; }  // a polled gun's output
  void set_sensor_shape(SensorShape s) { sensor_shape_ = s; }

  void reset();
  void sync_state(emu::StateArchive& ar);

private:
  [[nodiscard]] int total_pixels() const {
    return p_.line_pixels > 0 ? p_.line_pixels : p_.line_period_us * p_.pixels_per_us;
  }
  [[nodiscard]] std::int64_t pixel_hz() const {
    return p_.pixel_hz > 0 ? p_.pixel_hz : static_cast<std::int64_t>(p_.pixels_per_us) * 1'000'000;
  }
  [[nodiscard]] std::int64_t line_rate_centihz() const { return 100 * pixel_hz() / total_pixels(); }
  // the line's period while the oscillator runs free of the signal, in 256ths of a pixel
  [[nodiscard]] int line_period_256() const;
  void divider_clock(bool c_vsync);
  [[nodiscard]] std::int64_t divider_window_end() const;
  [[nodiscard]] bool anti_top_flutter() const;
  void reset_field();
  [[nodiscard]] int h_displayable() const { return p_.buffer_width - p_.trim_left - p_.trim_right; }
  [[nodiscard]] int v_displayable() const { return p_.buffer_lines - p_.trim_top - p_.trim_bottom; }
  [[nodiscard]] int view_half_rows() const { return sensor_shape_ == SensorShape::Pulse ? 2 * kPulseHalfLines : 0; }
  void video_clock_slow(std::uint32_t colour, bool c_hsync, bool c_vsync, bool render);
  // How many quiet pixels can follow now (see video_clock): 0 if the next must take the slow path.
  [[nodiscard]] int quiet_run() const;
  // The same whatever the tube: a green one's pixels are quiet too, but video_clock's short path can't draw them.
  [[nodiscard]] int calm_run() const;
  // How many pixels more of a sync that is under way only move the beam: 0 if the next must take the slow path.
  [[nodiscard]] int steady_run(bool c_hsync, bool c_vsync) const;
  void video_sync(const std::uint32_t* colours, int count, bool c_hsync, bool c_vsync, bool render);
  [[nodiscard]] std::int64_t before_mark(std::int64_t mark) const;
  [[nodiscard]] std::int64_t before_field_mark() const;
  void weigh_line();
  [[nodiscard]] int pull(const std::array<int, 4>& table, int width, int weight) const;
  [[nodiscard]] int late_step_weight(int distance) const;
  static int ramp(int distance, int full, int zero) {
    return distance <= full ? 256 : distance >= zero ? 0 : 256 * (zero - distance) / (zero - full);
  }
  void copy_picture();
  // A row of what the tube shows, in what the beam has drawn.
  [[nodiscard]] const std::uint32_t* picture_row(int y) const {
    return frame_buffer_.data() + static_cast<std::size_t>(y + p_.trim_top) * p_.buffer_width + p_.trim_left;
  }
  void apply_picture_controls();

  static constexpr int kLightGunHalfWidth = 8;
  static constexpr int kPulseHalfLines = 4;
  static constexpr int kPulseDecay = 256;
  static constexpr std::uint32_t kBlanked = 0xFF000000u;

  Profile p_;
  Tube tube_ = Tube::Colour;
  int v_hold_ = 0;
  int v_free_run_pixels_ = 0, v_earliest_pixels_ = 0, v_escape_pixels_ = 0;
  // the beam
  int gun_pos_h_ = 0, gun_pos_v_ = 0;
  bool prev_hsync_ = false;
  int h_phase_ = 0, h_pulse_length_ = 0, h_lines_unlocked_ = 0;
  bool h_pulse_rejected_ = false;
  std::array<int, 8> pulse_error_{}, pulse_width_{};
  int pulse_count_ = 0;
  int prev_fine_error_ = 0;
  bool prev_fine_valid_ = false;
  int main_fine_ = -1, main_correction_ = 0;
  bool line_weighed_ = false;
  int pull_fast_ = 0, pull_slow_ = 0;
  int time_pos_v_ = 0, vsync_held_ = 0, since_vsync_ = 0, raw_vsync_held_ = 0;
  int quiet_ = 0;  // derived from the above after each slow pixel (not state)
  // interlace_rows: scanlines since the field began, the field's row offset, and whether the fields alternate
  int field_lines_ = 0, field_offset_ = 0;
  bool field_start_ = false, interlaced_ = false, double_rows_ = true;
  bool asic_calibrated_ = false;
  // The line oscillator's own frequency (set_h_hold), and the counting divider. Derived from the settings, or
  // (the divider) settled within a few fields of any signal, so not part of the state: only display-only
  // users (the C64) have either.
  int h_hold_ = 0;
  bool h_locked_ = true;
  int h_offset_256_ = 0, h_free_period_256_ = 0;
  bool prev_vsync_ = false, v_narrow_ = false;
  int v_count_ = 0, v_narrow_index_ = 1, v_reset_in_ = 0, v_period_ = 0;
  // the light gun
  int light_gun_h_ = -1, light_gun_v_ = -1;
  bool light_gun_lit_ = false;
  int sensor_delay_ = -1, sensor_hold_ = 0;
  SensorShape sensor_shape_ = SensorShape::Held;
  // the picture
  std::vector<std::uint32_t> frame_buffer_, output_, previous_;
  bool blend_frames_ = false, blend_ready_ = false;
  int brightness_ = 0, contrast_ = 100;
};

} // namespace vitrine::devices
