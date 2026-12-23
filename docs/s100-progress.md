# Sol-20, H89, H8, Altair and IMSAI: progress

Branch `cl/s100`. Remove this file in the last commit. Paused on 2026-12-23 at the coordinator's word; nothing here has been
built or tested yet, and nothing is in any CMakeLists yet.

## Done (written, never compiled)

- `src/devices/io/im6402`: taken unchanged from `cl/smallmix` (the Sol's serial UART).
- `src/devices/io/cuts`: the CUTS cassette interface with its UART. The decoder's method was tried in Python on 38 recordings
  of Sol software: every checksum was right.
- `src/devices/storage/tape/formats/cuts_tape`: SVT images, their files and signal.
- `src/devices/video/vdm1`: the Sol's display.
- `merge/night` (2552484) is merged in, for the media tool's slot test.

## Next step

`src/cores/sol20/`: `keyboard.{h,cpp}`, then `sol20.{h,cpp}`, tests, README. Then the CMake and other touch points. Decisions:

- The machine's clock is the dot clock, 14,318,181 Hz: 7 (or 6, 5) to a CPU state, 918 to a line, 260 lines (312 at 50 Hz).
  A cassette and serial tick is 746 dot clocks (19,200 Hz).
- Keyboard rows, from Commons "Front view (6693968673).jpg": ESCAPE 1-0 -= ^~ [{ \| ]} / BREAK TAB Q-P @` RETURN LINE-FEED LOAD /
  CTRL SHIFT-LOCK A-L ;+ :* DEL_ REPEAT CTRL / UPPER-CASE SHIFT Z-M ,< .> /? SHIFT MODE-SELECT / LOCAL up left SPACE right
  down HOME-CURSOR CLEAR; pad - * ÷ / 789 / 456 / 123 / 0 . +. SHIFT LOCK, UPPER CASE and LOCAL latch and light; REPEAT with
  UPPER CASE restarts. UPPER CASE is down at power-on by a setting, for SOLOS's commands are capitals.
- Loading: `XE` and Return runs the tape's next file (the motor is the machine's). Shelf script `~100XE\n` and Play.
- Accelerated loading as in the Sorcerer: a status read with nothing received moves the tape on to the next character. When the
  tape stops, the next tick must come back to the present.
- Media tool: `svt` needs a `Format` with a probe (`is_svt`), its files listed (`svt_files`) and a test.
- Card: the machine at the bottom right of the same photograph (CC BY-SA 2.0, _brouhaha_).

Then the H89 (H19 terminal as a device: Z80, 6845, 8250, its own ROMs), before the first build request; then Altair and IMSAI,
then the H8. Commons has free photographs of all of them.
