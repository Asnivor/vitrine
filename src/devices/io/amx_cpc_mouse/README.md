# AMX mouse for the Amstrad CPC

Advanced Memory Systems' mouse of 1985, on the CPC's joystick port. *AMX Art*, *Stop Press* and *Advanced Art Studio* use it.

## Origin

Vitrine's own code. The directions were read in the notes of konCePCja ("AMX Mouse - Device spec") and MAME's `amstrad_m.cpp`, which
agree on them. No description by its maker was found.

## In Vitrine

- **`AmxCpcMouse`** holds a joystick direction for each step to report while the joystick's row is selected. Letting go of the row takes
  the step off, so a program reads one step for each time that it looks.
- **The buttons:** left is fire 1 (bit 5), the middle one fire 3 (bit 6), right fire 2 (bit 4). The maker's programs call them Execute,
  Move and Cancel, and *AMX Art* reads those as joystick keys 77, 78 and 76. The other two emulators have left and right the
  other way round.
- **Another account** (MAME, CPCCore) has the steps come by a clock of 300 a second instead. Programs that look oftener than that would
  see fewer steps.

`tests/amx_cpc_mouse_tests.cpp` checks the steps and the buttons.
