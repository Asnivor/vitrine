<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Keyboard, mouse and controllers

What you type goes to the emulated machine. Vitrine has shortcuts of its own on the function keys, and where a machine has function keys too, [you choose who gets them](#who-gets-a-key).

## Finding the keys

Letters and numbers are where you would expect. Old keyboards had keys that yours doesn't, and Vitrine puts those on whatever is nearest. Every key of every machine is on your keyboard somewhere, apart from a few that restart the machine. The page for each machine lists them. You can change any of them in the machine's own menu, under **Controls**.

If you can't find a key, show the on-screen keyboard and click it there. It is laid out like the real one.

## Who gets a key

Many computers had function keys, and Vitrine puts them on your `F1` to `F12`. Those are also Vitrine's hotkeys, so `F5` could mean the machine's F5 or "save a state". **Keys** in the menu bar shows who gets such a key now, and lets you choose:

| Choice | What happens |
|---|---|
| **Vitrine first** | Vitrine's hotkey works, and the machine doesn't see the key. Every machine starts like this. |
| **Machine first** | The machine gets the key, and that hotkey does nothing. Hotkeys on keys that the machine doesn't have still work. |
| **Both** | The machine gets the key and the hotkey works too. Take care: on a machine with an F7, that key also loads a state. |

Each machine remembers its own choice. You can have the function keys on a Commodore 64 and still save a state with `F5` on a NES. `Shift+Scroll Lock` goes through the three choices without the menu. The first time you press a key that both want, Vitrine tells you who got it.

You can't lock yourself out. The menu bar appears when you move the mouse, and `Shift+Scroll Lock` and the middle button of a gamepad work whatever you choose. The menus always listen to Vitrine's hotkeys.

A gamepad's buttons are never shared: the ones that the machine uses are the machine's.

Machines whose function keys are on a combination such as `Alt+1` or on the numeric keypad keep those as well, so with **Vitrine first** you can still reach them.

## Hotkeys

| Key | What it does |
|---|---|
| `F12` | Menu (`Esc` closes it) |
| `F1`, `F2` | Slower, faster |
| `F3` | Unlimited speed on or off |
| `F4` (hold), `Shift+F4` | Rewind while held, or until pressed again |
| `F5`, `F7` | Save a state, load a state |
| `F6`, `Shift+F6` | Next save slot, previous slot |
| `F8` (hold), `Shift+F8` (hold) | Fast forward, or as fast as possible |
| `F9`, `Pause` | Pause |
| `F10` | Advance one frame |
| `F11`, `Alt+Enter` | Full screen |
| `Shift+F1` | Swap the joystick ports |
| `Shift+F2` | Play the joystick with the cursor keys, or stop |
| `Shift+F11` | Mark a chapter in the movie being recorded |
| `Shift+Scroll Lock` | Change who gets a shared key |

On a gamepad the button in the middle (Xbox, PS or Home) opens the menu. If the machine has no use for the two triggers, hold the left one to rewind and the right one to fast forward.

You can change these in **Settings > Hotkeys**.

## Joysticks

Plug in a game controller or a USB joystick, before or during a game, and it works as the first joystick. A second controller is the second joystick. Machines with two ports are a nuisance here, because games didn't agree on which one to use. If the joystick does nothing, press `Shift+F1` to swap them. Vitrine remembers the choice for that game.

Without a controller you can play the first joystick on the numeric keypad: `8`, `2`, `4` and `6` move it, `0` and `.` are its fire buttons. If the machine has a keypad of its own, the cursor keys and `Right Ctrl` do it instead.

Many machines, the Amiga and the Amstrad CPC among them, use both the keypad and the cursor keys themselves. Press `Shift+F2` there, and the cursor keys and `Right Ctrl` become the joystick. The machine no longer sees them as keys until you press `Shift+F2` again. Vitrine remembers this for the game too.

Some machines had analogue joysticks or paddles: the Apple II, the Dragon and the IBM PC, for example. There the controller's left stick moves them by as much as you push it, and the cross pushes them all the way. If the machine's settings let you plug in paddles, the left stick turns the first paddle and the right stick the second. On the Commodore 64, VIC-20 and Atari 8-bit machines the mouse turns the paddles too.

If your gamepad has motors, it vibrates in games that used them: on the PlayStation, and in the Game Boy and Game Boy Advance cartridges that had a motor of their own. To switch this off, use **Vibration** in the **Vitrine** settings.

You can choose other keys, sticks and buttons in the machine's own settings, under **Controls**. Every control has two columns, one for the keyboard and mouse and one for a gamepad, and both work at the same time. For an analogue joystick, either push a stick or press two keys: the one for left or up, then the one for right or down.

## Going back to the defaults

| To reset | Go to |
|---|---|
| This machine's controls | The machine's own menu, **Controls**, then **Reset this machine's controls** |
| The controls of every machine | The same page, **Reset every machine's controls** |
| Vitrine's hotkeys | **Settings > Hotkeys**, then **Reset the hotkeys** |
| Everything | **Settings > Vitrine**, then **Reset everything** |

The first three change keys and gamepad buttons only. **Reset everything** puts all of Vitrine back to how it was when you first started it: settings, controls, the machines' own set-ups, your list of game folders, recent files, and any folders you chose for states or videos. It asks first, stops the machine and goes back to the start screen.

Your saved games, states, movies, videos, firmware and games stay where they are. The old configuration is kept beside the new one, as `config-` with the date and time in its name. To have it back, close Vitrine and rename that file to `config.json`.
