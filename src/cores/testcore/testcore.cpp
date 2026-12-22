// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#include "cores/testcore/testcore.h"

#include "common/hash.h"
#include "emu/media_queue.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <stdexcept>

namespace vitrine::cores {

namespace {

using namespace vitrine::emu;

constexpr std::uint64_t kCyclesPerFrame = 70'000;
constexpr int kBallSize = 12;
constexpr std::int16_t kToneAmplitude = 4000;
constexpr std::int16_t kClickAmplitude = 30000;

std::uint64_t xorshift64(std::uint64_t x) {
  x ^= x << 13;
  x ^= x >> 7;
  x ^= x << 17;
  return x;
}

constexpr std::uint32_t rgb(std::uint32_t r, std::uint32_t g, std::uint32_t b) {
  return 0xFF000000u | (r << 16) | (g << 8) | b;
}

const SettingsSchema& sync_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_enum("resolution", "Resolution", "Framebuffer size. 640x200 has non-square pixels, displayed at 640x480.",
               "320x240",
               {{"320x240", "320 x 240"}, {"256x192", "256 x 192"}, {"640x200", "640 x 200 (non-square)"}});
    s.add_enum("refresh", "Refresh rate", "Exact frame rate.", "50", {{"50", "50 Hz"}, {"59.94", "59.94 Hz (60000/1001)"}});
    s.add_int("ram_kb", "RAM (KB)", "Size of the machine's RAM. Large values stress savestates and rewind.", 64, 1,
              16384);
    s.add_int("poll_interval", "Poll interval", "Input is polled every N frames; the frames between are lag frames.", 1,
              1, 60);
    s.add_int("seed", "Seed", "Seed for the machine's pseudo-random generator.", 1, 1, 0x7FFFFFFF);
    s.add_int("click_interval", "Click interval",
              "Emit a one-sample click on the first sample of every Nth frame (0 = off). Used to check A/V sync.", 0, 0,
              1000);
    s.add_bool("leak_wall_clock", "Leak wall clock (broken)",
               "Deliberately non-deterministic: mixes the host clock into machine state. Proves the determinism "
               "checker catches it. Never enable for real use.",
               false);
    return s;
  }();
  return schema;
}

const SettingsSchema& settings_schema_instance() {
  static const SettingsSchema schema = [] {
    SettingsSchema s;
    s.add_bool("invert_colours", "Invert colours", "Cosmetic: inverts the picture.", false);
    return s;
  }();
  return schema;
}

class TestCore final : public Core, private MemoryDomains, private Debuggable, private MediaBay {
public:
  explicit TestCore(const CoreCreateParams& params) : controller_def_("TestCore Controller") {
    const auto& sync = params.sync_settings;

    const auto& res = sync.get_string("resolution");
    if (res == "256x192") {
      width_ = 256, height_ = 192, virtual_width_ = 256, virtual_height_ = 192;
    } else if (res == "640x200") {
      width_ = 640, height_ = 200, virtual_width_ = 640, virtual_height_ = 480;
    } else {
      width_ = 320, height_ = 240, virtual_width_ = 320, virtual_height_ = 240;
    }
    refresh_ = sync.get_string("refresh") == "59.94" ? Rational{60000, 1001} : Rational{50, 1};
    poll_interval_ = static_cast<std::uint64_t>(sync.get_int("poll_interval"));
    seed_ = static_cast<std::uint64_t>(sync.get_int("seed"));
    click_interval_ = static_cast<std::uint64_t>(sync.get_int("click_interval"));
    leak_wall_clock_ = sync.get_bool("leak_wall_clock");

    ram_.assign(static_cast<std::size_t>(sync.get_int("ram_kb")) * 1024, 0);
    framebuffer_.assign(static_cast<std::size_t>(width_) * height_, 0);
    // Worst case samples in one frame, so run_frame never allocates.
    const std::uint64_t max_frames_per_frame = kAudioSampleRate * refresh_.den / refresh_.num + 2;
    audio_.assign(static_cast<std::size_t>(max_frames_per_frame) * kAudioChannels, 0);

    btn_up_ = controller_def_.add_button("P1 Up", "Joystick");
    btn_down_ = controller_def_.add_button("P1 Down", "Joystick");
    btn_left_ = controller_def_.add_button("P1 Left", "Joystick");
    btn_right_ = controller_def_.add_button("P1 Right", "Joystick");
    btn_fire_ = controller_def_.add_button("P1 Fire", "Joystick");
    for (std::size_t i = 0; i < kKeys.size(); ++i) {
      btn_keys_[i] = controller_def_.add_button(kKeys[i], "Keyboard");
    }
    btn_reset_ = controller_def_.add_button("Reset", "Power");
    axis_paddle_ = controller_def_.add_axis("P1 Paddle", {0, 255, 128}, "Joystick");

    put_settings(params.settings);
    power_on();
  }

  // ---- Core ----

  [[nodiscard]] const ControllerDefinition& controller() const override { return controller_def_; }

  FrameResult run_frame(const InputFrame& input, RunFlags flags) override {
    const std::uint64_t frame = counters_.frame;
    counters_.is_lag = frame % poll_interval_ != 0;
    if (counters_.is_lag) {
      ++counters_.lag_count;
    } else {
      poll(input);
    }

    // Machine "work": move the ball, advance the RNG, scribble into RAM, read the tape.
    ball_x_ += vel_x_;
    ball_y_ += vel_y_;
    if (ball_x_ < 0 || ball_x_ > width_ - kBallSize) {
      vel_x_ = -vel_x_;
      ball_x_ += 2 * vel_x_;
    }
    if (ball_y_ < 0 || ball_y_ > height_ - kBallSize) {
      vel_y_ = -vel_y_;
      ball_y_ += 2 * vel_y_;
    }
    ball_x_ = std::clamp(ball_x_, 0, width_ - kBallSize);
    ball_y_ = std::clamp(ball_y_, 0, height_ - kBallSize);
    rng_ = xorshift64(rng_);
    if (leak_wall_clock_) {
      rng_ ^= static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    }
    ram_[rng_ % ram_.size()] = static_cast<std::uint8_t>(rng_ >> 56);
    if (const auto* tape = this->tape()) {
      ram_[0] ^= (*tape)[tape_pos_ % tape->size()];
      ++tape_pos_;
    }

    if (flags.render_video) {
      render();
    }
    // After render(): the flash shows for 8 rendered-or-not frames, independent of rendering.
    if (flash_ > 0) {
      --flash_;
    }
    synthesise_audio(frame, flags.render_audio);

    ++counters_.frame;
    total_cycles_ += kCyclesPerFrame;
    return {counters_.is_lag, kCyclesPerFrame};
  }

  [[nodiscard]] VideoView video() const override {
    return {framebuffer_.data(), width_, height_, width_, virtual_width_, virtual_height_};
  }

  [[nodiscard]] AudioView audio() const override { return {std::span(audio_.data(), audio_count_)}; }

  [[nodiscard]] Rational refresh_rate() const override { return refresh_; }

  [[nodiscard]] FrameCounters counters() const override { return counters_; }
  void reset_counters() override { counters_ = {}; }

  void sync_state(StateArchive& ar) override {
    ar.section("testcore", 1, [&] {
      ar.section("counters", 1, [&] {
        ar.sync("frame", counters_.frame);
        ar.sync("lag_count", counters_.lag_count);
        ar.sync("is_lag", counters_.is_lag);
        ar.sync("total_cycles", total_cycles_);
      });
      ar.section("machine", 1, [&] {
        ar.sync("ball_x", ball_x_);
        ar.sync("ball_y", ball_y_);
        ar.sync("vel_x", vel_x_);
        ar.sync("vel_y", vel_y_);
        ar.sync("rng", rng_);
        ar.sync("tone_phase_l", tone_phase_l_);
        ar.sync("tone_phase_r", tone_phase_r_);
        ar.sync("tone_step", tone_step_);
        ar.sync("flash", flash_);
        ar.sync_array("ram", std::span(ram_));
      });
      ar.section("tape", 2, [&] {
        tapes_.sync_state(ar, "testcore/tape");
        ar.sync("position", tape_pos_);
      });
    });
  }

  void put_settings(const SettingsValues& settings) override { invert_ = settings.get_bool("invert_colours"); }

protected:
  [[nodiscard]] void* query_service(ServiceId id) override {
    switch (id) {
    case ServiceId::MemoryDomains: return static_cast<MemoryDomains*>(this);
    case ServiceId::Debuggable: return static_cast<Debuggable*>(this);
    case ServiceId::MediaBay: return static_cast<MediaBay*>(this);
    default: return nullptr;
    }
  }

private:
  static constexpr std::array<const char*, 3> kKeys = {"Key A", "Key B", "Key Space"};

  void power_on() {
    counters_ = {};
    total_cycles_ = 0;
    soft_reset();
    rng_ = seed_;
    // Fixed power-on RAM pattern, never uninitialised (determinism rules).
    for (std::size_t i = 0; i < ram_.size(); ++i) {
      ram_[i] = static_cast<std::uint8_t>(i * 37);
    }
  }

  void soft_reset() {
    ball_x_ = (width_ - kBallSize) / 2;
    ball_y_ = (height_ - kBallSize) / 2;
    vel_x_ = 2;
    vel_y_ = 1;
    tone_phase_l_ = 0;
    tone_phase_r_ = 0x40000000u;
    tone_step_ = tone_step_for(128);
    flash_ = 0;
  }

  static std::uint32_t tone_step_for(std::int32_t paddle) {
    const std::uint64_t freq = 220 + static_cast<std::uint64_t>(paddle) * 2;
    return static_cast<std::uint32_t>((freq << 32) / kAudioSampleRate);
  }

  void poll(const InputFrame& in) {
    if (in.pressed(btn_reset_)) {
      soft_reset();
      return;
    }
    if (in.pressed(btn_left_)) {
      vel_x_ = -3;
    }
    if (in.pressed(btn_right_)) {
      vel_x_ = 3;
    }
    if (in.pressed(btn_up_)) {
      vel_y_ = -3;
    }
    if (in.pressed(btn_down_)) {
      vel_y_ = 3;
    }
    if (in.pressed(btn_fire_)) {
      flash_ = 8;
    }
    for (std::size_t i = 0; i < kKeys.size(); ++i) {
      if (in.pressed(btn_keys_[i])) {
        ram_[1 + i] = static_cast<std::uint8_t>(ram_[1 + i] + 1);
      }
    }
    tone_step_ = tone_step_for(in.axis(axis_paddle_));
  }

  void render() {
    const std::uint32_t frame_tint = static_cast<std::uint32_t>(counters_.frame & 0xFF);
    const int ram_rows = 8;
    for (int y = 0; y < height_; ++y) {
      std::uint32_t* row = framebuffer_.data() + static_cast<std::ptrdiff_t>(y) * width_;
      for (int x = 0; x < width_; ++x) {
        std::uint32_t pixel;
        if (y >= height_ - ram_rows) {
          const std::size_t i = (static_cast<std::size_t>(y - (height_ - ram_rows)) * width_ + x) % ram_.size();
          const std::uint32_t v = ram_[i];
          pixel = rgb(v, v, v);
        } else {
          pixel = rgb(static_cast<std::uint32_t>(x * 255 / width_), static_cast<std::uint32_t>(y * 255 / height_),
                      frame_tint);
        }
        row[x] = pixel;
      }
    }
    const std::uint32_t ball = flash_ > 0 ? rgb(255, 64, 64) : rgb(255, 255, 255);
    for (int y = ball_y_; y < ball_y_ + kBallSize; ++y) {
      for (int x = ball_x_; x < ball_x_ + kBallSize; ++x) {
        framebuffer_[static_cast<std::size_t>(y) * width_ + x] = ball;
      }
    }
    if (invert_) {
      for (auto& p : framebuffer_) {
        p = 0xFF000000u | ~p;
      }
    }
  }

  // Exact sample count: the total number of samples after n frames is floor(n * rate / refresh),
  // so frames alternate lengths as needed and never drift (e.g. 800 or 801 at 59.94 Hz).
  [[nodiscard]] std::uint64_t total_samples(std::uint64_t frames) const {
    return frames * kAudioSampleRate * refresh_.den / refresh_.num;
  }

  void synthesise_audio(std::uint64_t frame, bool render) {
    const auto count = static_cast<std::size_t>(total_samples(frame + 1) - total_samples(frame));
    if (!render) {
      // Keep the oscillator state identical whether or not audio is rendered.
      tone_phase_l_ += static_cast<std::uint32_t>(tone_step_ * count);
      tone_phase_r_ += static_cast<std::uint32_t>(tone_step_ * count);
      audio_count_ = 0;
      return;
    }
    for (std::size_t i = 0; i < count; ++i) {
      audio_[2 * i] = (tone_phase_l_ & 0x80000000u) ? kToneAmplitude : static_cast<std::int16_t>(-kToneAmplitude);
      audio_[2 * i + 1] = (tone_phase_r_ & 0x80000000u) ? kToneAmplitude : static_cast<std::int16_t>(-kToneAmplitude);
      tone_phase_l_ += tone_step_;
      tone_phase_r_ += tone_step_;
    }
    if (click_interval_ != 0 && frame % click_interval_ == 0 && count > 0) {
      audio_[0] = kClickAmplitude;
      audio_[1] = kClickAmplitude;
    }
    audio_count_ = count * kAudioChannels;
  }

  // ---- MemoryDomains ----

  [[nodiscard]] std::span<MemoryDomain* const> domains() override {
    if (domain_ptrs_.empty()) {
      ram_domain_.rebind(ram_);
      bus_domain_.rebind(ram_);
      domain_ptrs_ = {&ram_domain_, &bus_domain_};
    }
    return domain_ptrs_;
  }
  [[nodiscard]] MemoryDomain* main_memory() override { return domains()[0]; }

  // ---- Debuggable ----

  [[nodiscard]] std::vector<RegisterValue> registers() const override {
    return {{"BALL_X", static_cast<std::uint64_t>(ball_x_), 16},
            {"BALL_Y", static_cast<std::uint64_t>(ball_y_), 16},
            {"RNG", rng_, 64},
            {"FRAME", counters_.frame, 64}};
  }
  bool set_register(std::string_view name, std::uint64_t value) override {
    if (name == "BALL_X") {
      ball_x_ = static_cast<std::int32_t>(value % static_cast<std::uint64_t>(width_ - kBallSize));
      return true;
    }
    if (name == "BALL_Y") {
      ball_y_ = static_cast<std::int32_t>(value % static_cast<std::uint64_t>(height_ - kBallSize));
      return true;
    }
    return false;
  }
  [[nodiscard]] std::uint64_t total_cycles() const override { return total_cycles_; }

  // ---- MediaBay ----

  [[nodiscard]] std::span<const MediaSlot> slots() const override { return media_slots_; }
  std::size_t add(std::size_t slot, std::vector<std::uint8_t> image, std::string name) override {
    if (slot != 0) {
      throw std::out_of_range("testcore has one media slot");
    }
    if (image.empty()) {
      throw std::runtime_error("testcore: an empty tape image cannot be inserted");
    }
    const auto hash = fnv1a64(std::as_bytes(std::span(image)));
    const auto index = tapes_.add(std::move(name), hash, std::move(image));
    if (!tapes_.current()) {
      select(slot, index);
    }
    return index;
  }
  void select(std::size_t slot, std::optional<std::size_t> index) override {
    if (slot == 0) {
      tapes_.set_current(index);
      tape_pos_ = 0;
    }
  }
  void remove(std::size_t slot, std::size_t index) override {
    if (slot == 0) {
      if (tapes_.current() == index) {
        select(slot, std::nullopt);
      }
      tapes_.remove(index);
    }
  }
  [[nodiscard]] std::vector<std::string> queue(std::size_t slot) const override {
    return slot == 0 ? tapes_.names() : std::vector<std::string>{};
  }
  [[nodiscard]] std::optional<std::size_t> current(std::size_t slot) const override {
    return slot == 0 ? tapes_.current() : std::nullopt;
  }
  [[nodiscard]] const std::vector<std::uint8_t>* tape() const {
    const auto c = tapes_.current();
    return c ? &tapes_.entries()[*c].value : nullptr;
  }

  // configuration (from SyncSettings)
  ControllerDefinition controller_def_;
  int width_ = 0, height_ = 0, virtual_width_ = 0, virtual_height_ = 0;
  Rational refresh_;
  std::uint64_t poll_interval_ = 1;
  std::uint64_t seed_ = 1;
  std::uint64_t click_interval_ = 0;
  bool leak_wall_clock_ = false;
  bool invert_ = false;  // cosmetic

  // control indices
  std::size_t btn_up_ = 0, btn_down_ = 0, btn_left_ = 0, btn_right_ = 0, btn_fire_ = 0, btn_reset_ = 0;
  std::array<std::size_t, kKeys.size()> btn_keys_{};
  std::size_t axis_paddle_ = 0;

  // machine state (all of it is in sync_state)
  FrameCounters counters_;
  std::uint64_t total_cycles_ = 0;
  std::int32_t ball_x_ = 0, ball_y_ = 0, vel_x_ = 0, vel_y_ = 0;
  std::uint64_t rng_ = 1;
  std::uint32_t tone_phase_l_ = 0, tone_phase_r_ = 0, tone_step_ = 0;
  std::uint8_t flash_ = 0;
  std::vector<std::uint8_t> ram_;
  std::uint64_t tape_pos_ = 0;

  // media (not in the state; identified by hash)
  emu::MediaQueue<std::vector<std::uint8_t>> tapes_;

  // outputs
  std::vector<std::uint32_t> framebuffer_;
  std::vector<std::int16_t> audio_;
  std::size_t audio_count_ = 0;

  // services
  ByteSpanDomain ram_domain_{"RAM", {}};
  ByteSpanDomain bus_domain_{"System Bus", {}};
  std::vector<MemoryDomain*> domain_ptrs_;
  std::vector<MediaSlot> media_slots_{{"tape", "Tape", {"bin", "tap"}}};
};

class TestCoreFactory final : public CoreFactory {
public:
  [[nodiscard]] const CoreInfo& info() const override {
    static const CoreInfo kInfo{"testcore", "TestCore", "Test Machine", "TestCore", "Vitrine contributors",
                                "A synthetic machine for testing Vitrine itself.", "Vitrine", 0, false};
    return kInfo;
  }
  [[nodiscard]] const SettingsSchema& sync_schema() const override { return sync_schema_instance(); }
  [[nodiscard]] const SettingsSchema& settings_schema() const override { return settings_schema_instance(); }
  [[nodiscard]] std::unique_ptr<Core> create(const CoreCreateParams& params) const override {
    return std::make_unique<TestCore>(params);
  }
  [[nodiscard]] std::map<std::string, std::string> default_bindings() const override {
    return {
        {"P1 Up", "Up, Pad1 Up, Pad1 LStickUp"},
        {"P1 Down", "Down, Pad1 Down, Pad1 LStickDown"},
        {"P1 Left", "Left, Pad1 Left, Pad1 LStickLeft"},
        {"P1 Right", "Right, Pad1 Right, Pad1 LStickRight"},
        {"P1 Fire", "Z, Pad1 A"},
        {"Key A", "A"},
        {"Key B", "B"},
        {"Key Space", "Space"},
        {"Reset", "Ctrl+Backspace, Pad1 Back"},
    };
  }
};

} // namespace

const emu::CoreFactory& testcore_factory() {
  static const TestCoreFactory factory;
  return factory;
}

} // namespace vitrine::cores
