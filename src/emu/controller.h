// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::emu {

struct AxisSpec {
  std::int32_t min = 0;
  std::int32_t max = 0;
  std::int32_t neutral = 0;
};

// The player a control belongs to, from BizHawk's "P<n> " name prefix; 0 for console controls
// such as "Reset" or "Key Space".
[[nodiscard]] int player_number(std::string_view control_name);

// The named controls a core accepts, fixed for the lifetime of a core instance. This keeps
// BizHawk's model exactly - named bool buttons plus named axes - because movie input logs are
// keyed by these names. Cores refer to controls by the index add_button()/add_axis() returned.
class ControllerDefinition {
public:
  struct Button {
    std::string name;
    std::string category;
  };
  struct Axis {
    std::string name;
    AxisSpec spec;
    std::string category;
  };
  struct LogControl {
    bool is_axis = false;
    std::size_t index = 0;
  };

  explicit ControllerDefinition(std::string name) : name_(std::move(name)) {}

  // Both throw std::invalid_argument on a duplicate control name.
  std::size_t add_button(std::string name, std::string category = {});
  std::size_t add_axis(std::string name, AxisSpec spec, std::string category = {});

  [[nodiscard]] const std::string& name() const { return name_; }
  [[nodiscard]] std::span<const Button> buttons() const { return buttons_; }
  [[nodiscard]] std::span<const Axis> axes() const { return axes_; }
  [[nodiscard]] std::optional<std::size_t> find_button(std::string_view name) const;
  [[nodiscard]] std::optional<std::size_t> find_axis(std::string_view name) const;

  // The movie input-log column order (BizHawk's ControlsOrdered): one group per player, console
  // controls (player 0) first, and within each group the axes first then the buttons, each in the
  // order they were added.
  [[nodiscard]] std::vector<std::vector<LogControl>> log_groups() const;

private:
  [[nodiscard]] bool name_taken(std::string_view name) const;

  std::string name_;
  std::vector<Button> buttons_;
  std::vector<Axis> axes_;
};

// One frame of input, as the core receives it: a dense button bitset and axis values, indexed by
// position in the ControllerDefinition. Names are resolved to indices once, never per frame.
class InputFrame {
public:
  InputFrame() = default;
  explicit InputFrame(const ControllerDefinition& def);

  [[nodiscard]] bool pressed(std::size_t button) const { return (bits_[button / 64] >> (button % 64)) & 1u; }
  void set_pressed(std::size_t button, bool down);

  [[nodiscard]] std::int32_t axis(std::size_t index) const { return axes_[index]; }
  void set_axis(std::size_t index, std::int32_t value) { axes_[index] = value; }

  // All buttons up, all axes at neutral.
  void clear();

  [[nodiscard]] std::size_t button_count() const { return button_count_; }
  [[nodiscard]] std::size_t axis_count() const { return axes_.size(); }

  friend bool operator==(const InputFrame&, const InputFrame&) = default;

private:
  std::vector<std::uint64_t> bits_;
  std::size_t button_count_ = 0;
  std::vector<std::int32_t> axes_;
  std::vector<std::int32_t> neutral_;
};

} // namespace vitrine::emu
