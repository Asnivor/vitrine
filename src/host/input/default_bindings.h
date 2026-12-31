// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/controller.h"

#include <map>
#include <string>

namespace vitrine::host {

using Bindings = std::map<std::string, std::string>; // by control

// A core's own bindings, with each of its F keys on the PC's F key of the same number as well: F1, f1 and PF1 on F1,
// and F0 on F10 where there is no other. Vitrine has hotkeys there: who gets the key is the user's choice for each
// machine.
[[nodiscard]] Bindings with_function_keys(Bindings cores_own);

// The bindings a machine starts with: the core's own, the host's mouse buttons for the machine's first mouse, and a
// gamepad for each joystick, paddle pair or pad that the core binds to none. The first of those gets Pad1, the next
// Pad2 and so on, leaving out the pads that the core uses. Analogue joysticks and paddles get the pad's sticks as they
// are. Whatever Pad1 plays has keys as well, for a host without one: the numeric keypad's, or the cursor keys, where
// the machine's own keyboard leaves them free.
[[nodiscard]] Bindings default_bindings(const Bindings& cores_own, const emu::ControllerDefinition& controls);

// The joystick that Pad1 plays by the cursor keys and Right Ctrl, whatever the machine's keyboard does with them
// (InputChain::set_keyboard_joystick). Empty: the machine has no joystick.
[[nodiscard]] Bindings keyboard_joystick(const Bindings& bindings, const emu::ControllerDefinition& controls);

// What the user has changed, which is all that the configuration keeps, so that better defaults reach everyone. A
// configuration of before kept every control's: against the core's own bindings, that gives the same.
[[nodiscard]] Bindings changed_bindings(const Bindings& now, const Bindings& defaults);

} // namespace vitrine::host
