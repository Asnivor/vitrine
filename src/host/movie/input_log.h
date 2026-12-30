// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk @ b30494f03b src/BizHawk.Emulation.Common/Base Implementations/Bk2MnemonicLookup.cs and
//               src/BizHawk.Client.Common/movie/bk2/Bk2LogEntryGenerator.cs, Bk2Controller.cs
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

#include "emu/controller.h"

#include <string>
#include <string_view>
#include <vector>

namespace vitrine::host {

// BizHawk's mnemonic for a control: the character written in the input log when it is pressed
// ("P1 Up" -> 'U', ZX "Key Caps Shift" -> '^'). Only readability depends on it: parsing goes by
// column position, any character but '.' meaning pressed.
[[nodiscard]] char mnemonic(std::string_view control, std::string_view system_id);

// The input log's text form, BizHawk's Bk2 format:
//   LogKey:#Reset|Key Space|#P1 Paddle|P1 Up|...|      columns, grouped by player, axes first
//   |..|  128,U.....|                                  one line per frame
class InputLogCodec {
public:
  // Columns from the controller definition.
  InputLogCodec(const emu::ControllerDefinition& def, std::string system_id);
  // Columns from a movie's LogKey (playback): the movie decides the order. Names the core lacks are
  // kept as columns but ignored; core controls the LogKey lacks stay unpressed.
  InputLogCodec(const emu::ControllerDefinition& def, std::string system_id, std::string_view log_key);

  [[nodiscard]] const std::string& log_key() const { return log_key_; }
  [[nodiscard]] std::string encode(const emu::InputFrame& input) const;
  // Throws std::runtime_error on a malformed line.
  void decode(std::string_view line, emu::InputFrame& out) const;

private:
  struct Column {
    std::string name;
    bool is_axis = false;
    int index = -1;  // into the core's buttons/axes, -1 if the core has no such control
    char mnemonic = '!';
  };

  std::vector<std::vector<Column>> groups_;
  std::string log_key_;
};

} // namespace vitrine::host
