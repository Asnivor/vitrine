# Thomson progress

1. [x] Read CLAUDE.md, common brief, docs/code-style.md and device/core examples.
2. [x] Implement and test src/devices/io/mc6846/ and register in device and test CMake files.
3. [x] Add src/cores/thomson/ models, memory, PIAs, timing, video, firmware and registry.
4. [x] Keyboard, OSKs, bindings, pointer, sound, BASIC cartridge and prompt tests.
5. [x] Cassette formats and loader, cartridge banking and game checks.
6. [x] CD 90-640 drives, floppy formats, write-back and DOS.
7. [ ] State, determinism, launcher, docs/thomson.md, docs index, THIRD-PARTY-NOTICES.md and licenses/.
8. [ ] Ordered tests, CLI picture and audio checks, ctest, scratch cleanup. Optional devices only after completion.

Started with documentation review pending. No builds yet.

Reviewed house rules, core examples and MAME mc6846.cpp. Implementing the four timer modes with one tick per E cycle and explicit flag acknowledgement. No builds yet.

MC6846 interface and BSD attribution in place. Implementation, CMake and tests next, not linked yet.

MC6846 implementation, README and device target added. Tests pending. Counter reads use the actual down counter including zero.

Five cases registered. Running cmd /c G:\Repos\vitrine-wt\tools\newcores\ninja-wt.cmd thomson vitrine_tests then vitrine_tests.exe "[mc6846]" to check timer and pins.

Test build exit 0 despite vswhere warning. [mc6846] exit 0, 5 cases / 50 assertions. Next inspect firmware, machine wiring and Dragon service code.

sha1sum exit 0. TO images combine 2K MC6846 and 4K monitor, MO5E has combined and split dumps and QWERTY keys. Using 19968 raster clocks plus 32 blank clocks for exact 50 Hz. Starting machine.h and machine.cpp.

Machine interface and MAME notices added. Bus, video and core wrapper pending, still outside target.

Machine bus, 6809, PIAs, video, input pins, cartridge, synth and state drafted. Uncompiled until core wrapper. Tape and CD absent. Next keyboard and service adapter.

Keyboard files added, matrix from KEY maps, pointer and both joysticks wired. OSK physical spacing/legends provisional. Wrapper next.

Core wrapper, firmware, controls, cartridge slot and Dragon-derived 6809 debug services drafted. Registering and checking compiler next.

Registered thomson. Formatting then running ninja-wt.cmd thomson vitrine_tests for first integrated compile. No boot tests yet.

Integrated test build exit 0. All four model paths compiled. Next add local boot, RAM and replay checks and inspect CLI frames.

Local boot and digest tests added. Running test build then [thomson], [mc6846], [m6809],[mc6821], [allcores] serially before CLI build and 300-frame dumps.

Test build 0, [thomson] 0 (1 case, 8 assertions). All models draw nonuniform forme RAM and replay identically. Continuing ordered checks.

[mc6846] 5/50, [m6809],[mc6821] 11/193 and [allcores] 1/1598 all exit 0. Building vitrine_cli to verify actual screens and WAV.

CLI build exit 0. About to dump 300 frames each for TO7, TO7/70 and MO5, 600 MO5E for WAV duration. Scratch build/thomson-check.

TO7 CLI 300 exit 0, inspected f_000300.png. Cyan menu with legible text but repeated logo at bottom. Diagnose CRT timing before other dumps.

TO7/70 CLI 300 exit 0. Grey menu and pen icon. Both TO logos are symmetric within 200 active lines, consistent with deliberate ROM layout. Checking MO5 BASIC next.

MO5 CLI 300 exit 0. Inspected MO5 BASIC 1.0 OK in blue on cyan. Next MO5E 600 frames and audio.

MO5E CLI 600 exit 0. Inspected BASIC OK with cursor. All four start screens visually checked. Checking audio, scripting PRINT 6*7 next.

WAV check exit 0, 576000 stereo samples at 48000 Hz = 12 s. Running CLI Lua PRINT via keyboard on MO5 and TO7 with BASIC in slot 0.

MO5 scripted CLI exit 0, print_000245.png shows PRINT 6*7, 42 and OK. Checking TO7 BASIC now.

TO7 scripted CLI exit 0. Key 2 correctly enters pen calibration. Menu shows BASIC at 1, rerunning with 1.

TO7 with basic.zip and Key 1 exit 0. to_000347.png shows BASIC Version 1.0, PRINT 6*7, 42, OK. Adding glyph regression checks and UI hooks.

Mouse Left binding, frontend TV and keyboard styling added. New PRINT test checks 42 glyphs on four models. Running test build and [thomson].

Test build 0, [thomson] 0 (2 cases, 12 assertions), all four models answered PRINT. Pen game validation and physical OSK review still open. Next inspect K7 and test cartridge games.

Selected TOSEC Pilote and La Grignote II BASIC tapes. First checking TOSEC Blitz cartridge on MO5 via 300-frame CLI dump.

Blitz MO5 .m5 CLI exit 0, inspected animated title at frame 160 and chessboard being populated at 300. Next cassette signal conversion and motor.

Cassette conversion drafted (TO demodulated K7 or WAV/CSW, MO bi-phase pulses). Deck, controls and loader acceleration next, not compiled yet.

Machine now clocks shared TapeBlock data with a local cursor. TapeDeck::ear_bit formats block notifications so avoided that on the bus. MediaBay wiring pending.

MediaBay slot 1, transport, state and accelerated ROM playback wired. Running test build then CLI to check real LOAD on both families.

Test build exit 0. Building CLI and running two scripted TOSEC RUN attempts for tape screen checks.

CLI build 0. Testing RUN"" (Shift+2 twice) on TO7.

TO7 Pilote RUN"" CLI 0. Inspected Found: PILOTE BAS at 275 and moving sprite at 484. Next MO5 La Grignote II.

MO5 RUN"" CLI 0. motape_000382.png shows La Grignote II instructions, sprites, grey border. Add real-time vs accelerated tests and game checks before floppy.

Added TOSEC LOAD speed comparison and Blitz cartridge cases. Building tests then [thomson] to validate program locations and timing.

Test build 1, Catch2 streamed conditional needed parentheses. Corrected, rebuilding and rerunning [thomson].

Build 0. [thomson] 1, 3/4 pass incl Blitz. Both loaders stop motor after directory (~2 s). Test now waits across the pause. Rebuilding and running [thomsontape].

Build and [thomsontape] 0, 10 assertions. Both BASIC bodies match at real and accelerated speed. LOADM, WAV and CSW still need media trials. Starting CD 90-640.

Added disk.h/.cpp and three MAME notices. WD1770 and standard FD/SAP sectors with native write-back drafted. 320 KiB FD taken as two 40-track sides, SAP geometry explicit. Bus and services next.

CD latch, WD1770, two disk queues, activity, write-back and state wired. Running test build and CLI build for boot and DIR checks.

Disk-integrated test build exit 0. Next CLI link, boot Blitz FD on MO5, inspect picture.

CLI link 0. Running 300-frame CLI with cd90_640=true and Blitz FD in slot 2.

Blitz FD CLI 0 but frame 300 shows plain BASIC. Investigating controller polling, ROM and sector timing.

Added preliminary [thomsonfd] port trace to tests/thomson_tests.cpp for diagnosis only. Build and run it now. Replace WARN with boot assertions afterwards.

Build and trace [thomsonfd] 0. ROM receives D0, selects drive 0, issues seek 10 then D0 and deselect, no sectors. Inspecting ROM deadlines vs drive spin-up.

ROM +$287 waits $8200 iterations for INDEX. Generic drive takes 1 s. Trying 200 ms spin-up and 300 rpm profile, rebuilding and rerunning [thomsonfd].

Build and [thomsonfd] 0. 200 ms spin-up fixes boot, ROM reads cylinders 0-2, 20 and 8. Rebuilding CLI to dump 600 Blitz frames and SAP Disk BASIC with DIR.

CLI build and 600-frame Blitz FD exit 0. Game loader says Chargement... at 600. Running SAP DIR and longer FD dump for gameplay.

SAP MO5 Disk BASIC 1.1 boot and DIR exit 0. Inspected frame 508, DIR replies Double density, OK on empty DOS disk. Running 1300 FD frames.

1300 frame FD run exit 0. Returns to OK by frame 1300. Checking intermediate pictures and loader files.

Blitz loader disassembly at $5F00 exposed missing MO5 banked RAM. Implemented $A7CB page and write enable, replaced trace with replay and transferred game assertions. Building and running [thomsonfd].

Test build and [thomsonfd] exit 0, 3 assertions incl mid-load replay and Blitz mapped at B000. Relinking CLI and repeating 1300-frame dump to inspect the chessboard.

CLI build and 1300 FD frames exit 0. Frame 1300 shows Blitz chessboard being populated, matching cartridge. Next test sector write-back, disk listing with files, light pen selection, LOADM and polish.

Running CLI pen press on TO7 BASIC box (36,96) then switching SAP DOS to the Blitz FD for DIR.

TO7 CLI pen 0. Frame 210 shows BASIC OK after a click on the first menu box. Checking DIR on Blitz now.

SAP boot then media.insert Blitz and DIR CLI 0. Frame 518 lists BLITZ! BAS, BLITZ! BIN and AUTO BAT. Inspecting TOSEC binary tapes.

Running LOADM"",,R through Lua on TO7 Ping-Pong and MO5 Tetris GD to verify machine code loader.

TO7 Ping-Pong LOADM"",,R CLI 0, inspected speed selection menu at 624. Next MO5 binary run.

MO5 Tetris GD LOADM"",,R exit 0. Frame 522 shows Appuyez sur <ENTREE>. Next disk write regression, input/CRT accuracy, style review and docs.

OSK adjusted to Le guide du TO7-70 p.22 diagram with arrows, CNT/ACC/RAZ/INS/EFF and shifted legends. MO BASIC physical placement inferred from matrix, no complete keyboard photo in technical manual. Next add disk and pen tests.

Added disk_tests.cpp for drive B FD and SAP writes. TO7 BASIC test now uses pen, tape test still selects by keyboard. Formatting and building then [cd90],[thomsonbasic].

Build 1 due to escaping of Shift+2 label in keyboard.cpp. Corrected quote and arrows, retrying test target and disk/pen cases.

Build and [cd90],[thomsonbasic] exit 0. 269 assertions in 3 cases, including pen selection and real WD writes to FD and SAP. Next review firmware, state, style and performance.

Review found TO7/70 bank selection uses the PIA high-impedance mask. Fixed DDR decode, 64K option, installed RAM domain, LT3, lag accounting, DAC direction and opposing joystick contacts. Adding direct bus tests before build.

Bus cases added for TO7 colour, TO7/70 paging and MO5 cartridge/RAM latches. Building and running [thomsonbus],[thomsonbasic].

Test build 0, [thomsonbus],[thomsonbasic] 0 (4 cases, 19 assertions). Explicit byte cast fixes the fill warning for next build. Next waveform and audio regression checks.

Checking TOSEC MO5 Eliminator WAV via RUN"" and CLI dump. Relink CLI first for latest bank and keyboard changes.

CLI relink 0 with no fill warning, MO5 WAV CLI exit 0. Inspected LORICIELS Presente ELIMINATOR screen at frame 582, still loading. Next add standalone tape, sound and state tests.

Added mid-tape state replay, CSW frequency discriminator and isolated DAC/buzzer cases. Formatting then building and running [thomsonsignal],[thomsontape].

Build and [thomsonsignal],[thomsontape] exit 0, 3 cases / 26 assertions. Mid-tape replay, CSW, DAC and buzzer pass. Reviewing media edge cases and notices before final run.
