# UT-88 and Micro-80

The Micro-80 (Radio, 1982 and 1983) and its descendants: the UT-88 (Yunyi Tekhnik, 1989), its first module by itself, the
Radio-99DM and the Kristall-2. The machine-level document is [docs/ut88.md](../../../docs/ut88.md).

| File | |
|---|---|
| `ut88.cpp` | The factory: models, settings, parts |
| `models.cpp` | The table of models and monitors, and the firmware |
| `text_machine.cpp` | The machines with a picture and a keyboard |
| `led_board.cpp` | The UT-88's first module: six digits and a keypad |
| `keyboard.cpp` | The keyboard and the keypad |
| `quasi_disk.cpp` | The memory behind the stack |
| `tape.cpp` | The tape files |

Vitrine's own code, written from the magazines' articles and circuits. MAME's `mikro80.cpp` and `ut88.cpp` (BSD-3-Clause)
and Emu80 (GPL-3.0-or-later) were read for the ports.
