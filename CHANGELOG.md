<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# What is new in each version

Changes that users will notice. For the technical details see the commit history.

## 0.4.0 (in work)

- Nintendo 64: a new machine, with the American, Japanese, European, Australian and Brazilian models. It needs no ROM of its own. Games save, and the Controller Pak, the Transfer Pak and the mouse can be plugged in. It is young: busy scenes may run below full speed on slower computers, a few details of the picture are not exact, and *Jet Force Gemini* stops.
- **Show FPS** shows the speed again when a machine runs unthrottled, in turbo or while a tape loads fast. In 0.3.0 it said 0. It is right while you rewind, too.
- The Jaguar shades its 3D objects as it should. The silver "ATARI" that tumbles in when a game starts was mostly missing, and games with smoothly shaded 3D objects had wrong shades as well.
- The Jaguar takes `.rom`, `.cof` and `.abs` files, and its `.jag` programs start. Most of the newer games made by enthusiasts come as one of these. They start at once, without the console's own title.
- The Jaguar's picture ends in a straight line at the bottom, and the PAL model has no black strip there.
- Neo Geo: a game's zip dropped onto the window goes into the cartridge slot. Some went to the memory card and were refused.
- Neo Geo: games that leave a black strip at both sides, such as *Metal Slug*, are shown without it. The new setting **Borders** brings the strips back.
- Neo Geo: the revised set of *The King of Fighters '96* (`kof96a`) is taken.
- Game & Watch and the other LCD games: a printed background fills the window in the case. Stripes round it, and the dark corners of the glass, are gone.
- Checksums: CRC32, MD5, SHA-1 and SHA-256 of firmware, and of the disk, tape, cartridge or CD that is in. They are on the firmware page, in the media menu and in the media tool, and a click copies one. You can also search the firmware page by checksum.
- `vitrine-cli firmware --find` says what firmware a checksum or a file is, and `vitrine-cli media checksums` gives a file's own.
- Amstrad CPC: the CPC 472, the 464 that was sold in Spain with 8K more that nothing can reach, with its British or its Spanish keyboard, and the Spanish CPC 464.
- Colour Genie: disks with 80 tracks or two sides are listed at the start. Vitrine tells the DOS their shape first (`CMD"<0=L"`).
- Mega Drive and Master System: the new setting **Signal** shows the picture as a television did. Stripes that games use for see-through water and extra shades blend, as in the waterfalls of *Sonic the Hedgehog*.
- Archimedes and Risc PC: more disks start by themselves. Vitrine opens the disk's folder and starts the game as a double click does. *Elite* and *2067BC* start now; games that wait on the icon bar, such as *Aldebaran* and *OddBall*, get there, and a click on their picture starts them.
- The start screen has a **Continue** card: a click goes back to the game you played last, on the same machine with the same disks or tapes in.
- The menus show more clearly what the keyboard or gamepad is on.
- MSX, SC-3000, Spectravideo and PV-2000: the colours of an American or Japanese machine's **Composite** picture are as strong as they should be. They were washed out.
- Aquarius+: the numeric pad works, and the right Alt key composes accented letters and signs from two keys (`"` then `a` gives ä).
- Camputers Lynx: **Display** can be a colour television, with its softer picture and blended colours.
- A machine's settings list their sections at the side, so that you can go straight to one on a long page.
- TI-74 and TI-95: programs and memories are still there the next time you start the machine. Press OFF before you leave, as on the real ones.
- Poly-88: programs save to tape. In BASIC, `SAVE,NAME,P` saves one quickly and `SAVE,NAME` at the slower speed; the media tool makes blank tapes.
- HP-85: the media tool lists the files on a tape cartridge and copies them out.
- MicroBee: PAK and NET cartridges go in from files (`.mbp`, `.mbn`) and start by themselves: Chess, Forth, OZLOGO, Pascal and the rest.
- The game shelf shows the selected game's box art, where the game has it while it runs.
- The debugger's windows no longer cover each other: they are docked round the picture, can be dragged where you like and stay there. "Tidy" puts them back.
- Super Nintendo: games changed for the MSU-1 play their CD-quality music. Put `<game>.msu` and the `<game>-<number>.pcm` files beside the ROM, or all of them in one zip.
- Movies can have chapters. Press Shift+F11 to mark one while recording, or add and name them in Re-shoot a movie. Videos made of the movie have them, and a list to paste into a description is saved beside the video.
- Sharp X1: the FM sound board CZ-8BS1 is there, as a setting. *Crimsin*, *Hydlide 3* and other later games look for it and play their music on it.
- Jaguar: the Team Tap, for up to eight players, and a rotary controller for *Tempest 2000*, which the mouse turns. Both are in the machine's settings.
- PC Engine: the Memory Base 128, the box with 128K for saved games that some later CD games can use. It is a setting.
- Jaguar CD: the Memory Track, the cartridge in which games on disc keep their saves.
- Game Boy: the Game Boy Printer, which you choose under "Link cable" in the machine's settings. What a game prints is saved as a PNG picture.
- Famicom: eight more things to plug in, among them the Family Trainer's mat, Konami's Hyper Shot, the Party Tap for quizzes, a Mahjong controller and the Oeka Kids tablet. Vitrine now also knows which controller about 130 NES and Famicom games want, such as the Zapper for *Duck Hunt*, and plugs it in by itself.
- Atari 2600: the trak-ball, the Atari ST's and the Amiga's mouse, Atari's MindLink headband, the QuadTari for four joysticks, and the SaveKey, which keeps high scores. Games that Vitrine knows to want one get it by themselves. Choose a trak-ball or a mouse in the machine's settings to move it with yours.
- Atari 2600: **Memory at power-on** can be filled by chance, as on the console, and **Colour trimmer** turns an American console's colours.
- Amiga: original disks whose loader reads a whole track in one go start, such as *Datastorm*'s.
- Master System: the 3-D games no longer flicker. Vitrine puts the 3-D glasses on by itself when a game is in 3-D, and shows the left eye's picture. **3-D Glasses** in the settings has the other choices.
- Mega Drive: light guns. The Menacer and two Justifiers go into the second port by themselves for the games made for them, such as *T2: The Arcade Game* and *Lethal Enforcers*. Aim and shoot with the mouse.
- Mega Drive: models with the Mega-CD and the 32X together, for the six games on CD that want both, such as *Corpse Killer* and *Surgical Strike*.
- Select-A-Game: the machine can be seen from the home side (**Seen from** in its menu), and is by itself for *Space Invader 2*.
- Downloads are about 160 MB smaller: the pictures of the machines are packed better.
- 3DO: a mouse, a light gun and a joystick can be plugged in (**Player 1 holds**, **Player 2 holds**). *Mad Dog McCree*, which stayed black, starts.
- Amiga: a saved state brings a hard disk of any size back as it was. Disks over 128 MB were lost. States and rewinding also need much less memory with a hard disk in, because they hold only what was written to it.

## 0.3.0 (2027-01-01)

- Saturn games run at the speed they should. In 0.2.0 its recompiler, and its use of a second processor of your computer, stayed off until you changed one of its settings while it ran, which halved its speed. The Poisk forgot the volume you had set in the same way.
- The Saturn is also faster in itself: its sound, and its sprites and polygons, now have a processor each. That needs a computer with six processors or more (counted as Windows does, with two for most cores), and can be switched off in the machine's settings. The timing has changed slightly, so Saturn movies recorded with an earlier version may no longer play back exactly.
- *Silent Hill* on the PlayStation no longer freezes for a few seconds at a time. Other PlayStation games may have had the same fault.
- Music and speech that PlayStation games play from the disc no longer crackle in games that keep asking the drive for its place. *Street Fighter Alpha 3* and *Mega Man X4* did.
- The start screen lists the machines by name, by maker or by year, as you choose, and remembers it.
- The speed shown by **Show FPS** is steady when the machine is. It used to jump between 58 and 62 in games that ran at exactly their own speed.
- LCD games show their printed background and the Vectrex its coloured overlays, if you have the artwork. Put MAME's zip files or your own PNG pictures into the `screen-artwork` folder. The firmware page shows what was found.
- The Vectrex has a bezel of its own case, and so do most of the LCD games: the Game & Watch series, and those of Konami, Tiger, Elektronika and Tronica.
- The Kaypro, Zorba, Visual 1050, Tiki 100, alphaTronic PC and Zenith Z-100 can receive a text file through their serial
  port, as if another computer were sending it.
- The Victor 9000 takes disks as Applesauce's flux images (`.a2r`).
- The Videoton TVC takes cartridges in `.rom` files.
- The Commodore 128 starts CP/M from its system disk. It used to stop at "BOOTING ...".
- The Vectrex looks more like the real one. Bright lines and dots have a glow, and come through the coloured overlay nearly white. The overlay's border and title are bright enough to read. New settings: **Glow**, **Overlay's printing** and **Overlay's tint**.
- The Vectrex fills the window in the bezel's **Picture first** view. It used to stop at a whole multiple of its size.
- The PC-98, IBM PC, Amiga, Macintosh, Archimedes and Sprinter take CD images of 256 MB and more in one file, which they refused.
- The ZX80 with the 8K ROM draws whole characters. Their upper lines were shown twice and their lower ones left out.
- Tapes on the Z80NE start by themselves, and load much faster. Those of the ZX80 and ZX81 load faster too, about seven times on the ZX81.
- The Z80NE's disk drives run on for four seconds after they are used, as the real ones do.
- Tape recorders on the RC759 and the Compis, and recording on the MZ-2500.
- Printing on more machines: the Osborne 1 (serial and parallel), the serial printer port of the later Kaypros,
  MS-DOS's `PRN` on the RM Nimbus, `AUX` on the LSI Octopus, and the serial ports of the Tiki 100, Zenith Z-100,
  Visual 1050, Philips :YES, Olivetti M20, Zorba, Epson QX-10, alphaTronic PC, Memotech RS128, CBM-II, Apple III and
  Dragon 64.
- The Bit 90 takes the ColecoVision's other controllers: the Super Action Controllers, the steering wheel and the Roller Controller.
- The Sega SC-3000 prints: BASIC's `LPRINT` and `LLIST`, and the printer of the SF-7000 disk unit.
- Coleco Adam: the 1.44 MB disk controller reads its disks; before, nothing started from one. Disk files of odd sizes
  work as well (Buck Rogers, Donkey Kong Jr, Jeopardy, Super Zaxxon, 2010, Modem Chess).
- The configuration now keeps only the settings and hotkeys you have changed. When a later version comes with a better standard setting, you get it unless you chose your own.
- The Laser 2001 and Salora Manager format disks and save programs on them, and the media tool makes new disks for them.
- The Tandy 2000 shows underlined text and its block graphics, and the Game Master and Game Pocket Computer have a contrast setting.
- More machines print, and what they print is kept in a file: the Acorn Atom, Colour Genie, CreatiVision, Einstein, Lviv, Tandy 2000, MC-10 and the Color Computers. The ZX Printer keeps its text as well as its picture.
- The Epson HX-20 can have a second TF-20 disk unit, with drives C: and D:. The Super-80 also has drives C and D.
- The ULAplus colours work on the Timex machines, and the Multiface One has its on/off switch.
- The PV-2000, the VZ200 and the Aquarius can show their picture as a television does, with its colour fringes (the setting Signal or Picture).
- Programs, disks and tapes of more kinds go in: Applesauce's flux images (`.a2r`) for the Apple II, IIGS and III, 80-track disks for the RC759, Microbee `.bin` programs, Nascom `.chr` character sets, Visual Memory `.vmi` files, and a CP/M `.com` by itself for the alphaTronic PC.
- The Microbee records tapes. The MPF-II and TK2000 have a second recorder, which runs while MOTOR B is on.
- The TRS-80 Model II can have four disk drives.
- `vitrine-cli` can save the settings of a filmed screen under a name and use them again (`--film-save`, `--film-load`).
- The list of games can show the ones you played last first.
- The Dragon and the Color Computer can have four disk drives, and the Spectravideo SVI-318 and 328 have a printer.
- Amiga: a setting chooses which game of a WHDLoad pack with several starts.
- The media tool adds, renames and deletes files on VTech Laser and VZ disks, `.vz` programs among them.
- The media tool adds, renames and deletes files on disks of the SF-7000, the EXL 100 and the Poly-8813.
- The media tool changes files in folders on QL disks, and adds and removes partitions on a PC hard disk that has some already
  (`vitrine-cli media add-partition` and `delete-partition`).
- The media tool lists BASIC programs of the KC 85 and KC 87 (`.sss`).
- The media tool writes hard disks as `.chd`, compressed or in the plain kind that MAME can write to; it converts hard
  disks of more than 2 GB; and a file can be changed inside an `.hfe` disk image.
- The Sharp PC-1500 takes BASIC listings (`.bas`, `.txt`): Vitrine types them in and runs them.
- The EXL 100, the KC 85 and the Memotech MTX save tapes as `.k7`, `.kcc` and `.mtx`.
- Saves are kept in more cartridges: Jaguar and Lynx games with larger memories, and the ColecoVision and Bit 90 cartridges that have one. The CC-40 and the QL's Thor keep their memory when you close them.
- The Super Nintendo's Twin Tap, the Master System's Japanese Sports Pad and the Sord M5's Brno board ports are there. TS-Conf has the mouse's wheel, and the Aquarius's hand controllers use a gamepad's stick in all sixteen directions.
- You can choose low batteries on the NC100 and NC200, the Manga-Juku, the Neo Geo Pocket and the Virtual Boy, to see what the machine does then.
- You can hear the tape on the P2000T and the VG 5000, and choose the Sorcerer's monitor ROM.
- The media tool changes disk images larger than 64 MB, and says when an archive has a password or is only one part of several.

## 0.2.0 (2026-12-31)

- Every key of every machine now has a key on your keyboard, function keys included. Before, many computers had no function keys because Vitrine's hotkeys were in the way.
- **Keys** in the menu bar chooses who gets a key that Vitrine and the machine both use: Vitrine first, Machine first or Both. Each machine remembers its own choice. `Shift+Scroll Lock` changes it too (it was `Scroll Lock`, which many machines need themselves).
- You can reset the controls of one machine or of all of them, the hotkeys, or everything. The old configuration is kept as a copy.
- On machines whose function keys are on `Alt` with a number, that number is no longer typed as well.
- The Saturn and the PlayStation run a good deal faster, which helps older computers most. PlayStation films and games with a lot of program code, such as *Spyro: Year of the Dragon*, gain the most.
- The Saturn has a recompiler, like the PlayStation (a setting, on from the start). It runs games faster and plays exactly the same.
- The Saturn's picture is drawn on a second processor of your computer, if it has four or more, which makes 3D games about a fifth faster (a setting, on from the start). Recordings and saved states stay exactly the same.
- *Mr. Bones* on the Saturn no longer has a white line under its picture.
- *OutRun*, *Independence Day*, *GunBlaze-S* and *Magical Drop III* start on the Saturn; they stopped at a black screen or the first logo.
- The PlayStation's picture fills the screen, without the black strips at its sides that a television's frame hid. In a bezel a few lines at the top and bottom are hidden too, as on a television. The new setting Borders shows everything again.
- Movie > Re-shoot has a seventh style, Your own, with every option for the video: size, monitor, picture style, phosphor mask, scaling and borders. The machine's settings and the file format are there too, and you can make a video of only part of a movie.
- PlayStation games no longer slow right down while they load their sounds, as Ridge Racer did before its first loading screen.
- The Saturn, PC-FX, Pippin, Loopy, Super A'Can, Cortex and MPF-II now have a television round their picture, like the other machines.
- Super Nintendo: old copies of Pilotwings that were changed for a floppy disk copier no longer show a black screen when you fly.
- A recording with cropped borders no longer loses part of the picture when a program draws wider later on.
- Saved games from other emulators work in the consoles that save to a memory card or to a memory of their own: PlayStation, PocketStation, Saturn, Mega-CD, Neo Geo, PC-FX, 3DO, Tandy VIS and the Visual Memory. The Media menu has a slot for each. There you can also make a new card, or save a copy of what is in to use elsewhere.
- The media tool opens memory cards and backup memories of the PlayStation, Saturn, Mega-CD and Dreamcast. It lists the saves, copies them between cards, converts and repairs cards, and makes new ones.
- Saved games in battery memory and on memory cards are safer. They are written soon after the game saves, not only when you close the machine. When you load an old state or rewind, the newer saves are kept as a dated copy, and your other games' saves stay as they are.
- Rewind no longer slows down machines with a lot of memory, such as the PlayStation and the Saturn. Another processor of your computer packs its data.
- The PlayStation's CD drive pauses, restarts and finds its place as the real one does. Loading can take a moment longer than before.
- 32X games run up to half as fast again, with a recompiler for the 32X's two processors (a setting, on from the start).
- The VIC-20, the C16 and the Plus/4 run more than twice as fast, and the C64 and the C128 are faster too. So are the other home computers whose picture goes through a television, such as the Apple II, the Dragon and the MSX.
- The Atari ST, STE and Mega STE run about half as fast again, and so does the MEGA65.
- Many other machines need less of your computer too. The X68000, the CD-i, the FM-7, the Sharp X1 and MZ-80B, the Nascom and the Ace gain half or more, and the Sorcerer more than doubles. The Amstrad CPC and the Thomson MO6, TO8 and TO9 gain about 40%. The PC-88, the Commodore 65, the BBC Micro and the PC-6001 gain less.
- Super Nintendo games run about twice as fast. Atari Jaguar games run faster, *Doom* twice as fast. 3DO games that smooth their picture run up to 60% faster, Pippin titles up to a quarter, and some PC Engine games run twice as fast. Game Boy Advance games gain 15 to 60%, the FM Towns about 30%, the PC-88VA up to 20% and the Mega Drive a little.
- Machines with a floppy controller chip, such as the X68000, the PC-98 and the Amstrad CPC, no longer slow down while their drive reads.
- The buttons of a gamepad that a machine uses no longer rewind, fast forward or open the menu as well. The Xbox button always opens the menu.
- On the PlayStation, the left stick moves you while the pad's Analog mode is off. Push both sticks in to switch Analog on or off.
- What a program prints goes to a printer on the Videoton TVC, the Philips P2000T, the VG 5000 and the Z80NE too.
- Tapes load faster on the Videoton TVC, the RX-78, the MC-10 and the Alice.
- The Camputers Lynx 128K can load the 48K's `.tap` files: choose their speed in the settings and type `TAPE 0` first.
- The FM-11 has all four of its disk drives.
- The MPF-IP's battery keeps its memory, and the Sprinter keeps the settings of its BIOS 2.13.
- The Amiga no longer hangs when you put in a disk in a PC's or an Atari ST's format.
- Neo Geo games in zip files of more than 64 MB are found in a games folder.
- Packed Teledisk images (`.td0`) that were damaged by a transfer as text can be read, among them programs for the Compis.
- 32X games kept as `.bin` files are no longer taken for Super A'Can cartridges.
- The firmware page says which of the included files are the makers' own and which are free replacements. Where a free one is included, the original is optional.
- A Mega-CD disc of another region tells you so, instead of leaving you at the console's menu.
- The FM-7 and FM-8 take ImageDisk files (`.imd`), and the Nascom loads BASIC programs from `.tap` files.
- The Memotech MTX can have up to four Silicon Discs.
- The Visual Memory takes saved games as `.vms` files.
- The firmware screen has a tab that shows only the required files you are missing.

## 0.1.0 (2026-12-30)

The first release. It has over 1,300 computers, consoles and handhelds, the oldest from 1972.

- Most tapes, disks and cartridges load by themselves. You can also add a folder of games and start them from a list.
- You can save states, rewind, go back through the session on a timeline, and record movies that replay exactly.
- The picture looks like a CRT from the start, in the bezel of the machine's own monitor where Vitrine has one. Handhelds and portable computers show the dots of their liquid crystal screens instead. View > Picture style has plain pixels.
- Video recording, either while playing or later from a movie, with the option of showing the machine's monitor in up to 4K.
- More games start on the right machine without your help: VIC-20 games that need extra memory, TRS-80 disks that ask for the date, Aquarius machine code tapes, Enterprise tapes, Atari ST programs in folders, and protected BBC Micro and Electron tapes.
- An About window, from the start screen, the Machine menu and the media tool, shows the licence and everything Vitrine is built with.
- Archimedes and Risc PC disks start their game from the desktop, and the Sprinter starts its system from a floppy or a hard disk.
- Keys that you hold on the Otrona Attaché repeat, as on the real one.
- Sony's PlayStation and PS one, in 45 models from the first Japanese one of 1994 to the Net Yaroze. Discs start on a console of their own region.
- The PlayStation has a recompiler (a setting, on from the start), which runs its programs faster and plays exactly the same.
- Gamepads vibrate in PlayStation games, and in Game Boy and Game Boy Advance games whose cartridge had a motor (*Pokémon Pinball*, *Drill Dozer*).
- You can fit a modchip in the PlayStation. Homebrew discs without Sony's licence mark get one by themselves.
- Some European PlayStation games are copy-protected and need an `.sbi` file that most disc images lack. Vitrine tells you when a game misses it, and finds the file beside the image or anywhere in the firmware folder.
- The North Star Advantage, an American desktop computer of 1981, with its CP/M, its graphics BASIC and its demonstrations.
- The RC759 Piccoline, the computer of Danish schools in the 1980s. It runs Concurrent CP/M-86 and Concurrent DOS, with colour programs, turtle graphics and the GEM desktop.
- The HP 150, Hewlett-Packard's computer of 1983 with a touch screen. Your mouse is the finger. It runs MS-DOS and Windows 1.03 from floppy and hard disks.
- The CST Thor 8, a QL rebuilt in Cambridge with floppy disks, a PC's keyboard and a hard disk.
- The Elektronika BK takes a second joystick, a stereo Covox and the SMK-512 disk controller, whose 512K of memory the newest games need.
- On an Exeltel, disks with a program in BASIC start by themselves. The Spanish model starts with the 64K Exelmemoire too.
- The Tandy Color Computer 3 reads two-sided OS-9 disks and underlines text only where a program asks for it.
- MSX cartridges with a battery keep your saved games without a setting: *Hydlide II*, *Xanadu*, *Wizardry*, *Royal Blood*
  and some forty more. *Harry Fox MSX Special* starts.
- Disk BASIC on the Philips P2000M can save programs.
- Tape recordings made at low sample rates load more reliably.
- Orion-128 disks with OS-DOS 3 or ACP/M start by themselves, games disks among them.
- PK-01 Lviv games in several files load as one tape, and BASIC games that need an extension get it when it is in the same folder.
- *Duck Adventures* for the Mega Duck shows its first world.
- *Elite 65* and *Unicone* run on the MEGA65.
- PocketStation programs start by themselves again. The clock's setting could hang before.
- The menus of *Chip-chan Kick!* on the PC-FX are drawn whole.
- Agat disks of 840K start on the Agat-9, which nearly all of them need, and four protected game collections kept as `.nib` files run.
- An MSX1's disk drive can be fitted in cartridge slot 2, which a few disks need (*Hype*).
- Oric disk images whose checksums were never filled in can be read (*Magnetix*).
- The Galaksija Plus's graphics no longer have a stray strip at the right edge, and *Pac Man Plus* starts in the mode it needs.
- The Galaksija Plus reads and records tapes at the speed of its `QSAVE` and `QLOAD` (*Tetris*).
- Jupiter Ace games that come in several parts start by themselves (*Black Island Adventure*, *Meteor Racer*), and so do
  recorded tapes (*Gobbledegook*).
- The media tool saves a Macintosh or Apple IIGS file's resource fork with the file, also when you pick one file.
- Dragon tapes in a games folder start on a Dragon 32 without a disk system, because some need the memory that a disk
  system takes. A large BASIC program gets the memory kept for graphics too.
- Disks for the Tandy Color Computer are recognised in a games folder, and start on a Color Computer 3 if they need one.
- The Pravetz 8M shows its Cyrillic letters.
- The Dimension 68000 has its bitmap graphics, 640 x 240 dots, in colour and in black and white.
- Three electronic games in their later versions: Entex's Space Invader in the grey case, QuizKid Racer and Tandy's Computerized Arcade.
- The Elektor TV Games Computer has the noise and the explosions of its small sound board.
- The Z 1013 starts a ROM module by itself, KC-BASIC's among them.
- The Sanyo MBC-55x runs *Time Bandit* and *Mudpies* from dumps of their original protected disks.
- The Amiga 500 and 2000 can have Datel's Action Replay, MK II or MK III. Its button is Page Down. You need its ROM.
- The Amstrad CPC can have the AMX mouse, for *AMX Art*, *Stop Press* and other programs that know it.
- The ZX81 has colour with the Chroma 81 interface, high-resolution graphics, Quicksilva's Character Board, the ZX Printer and a joystick.
- The PC-88VA works with its own disk unit ROM, which *Sorcerian* needs. Before, only the PC-8801's would do.
- The C64 and C128 take the early freezer cartridges: the Action Replay 1 to 4, the Super Snapshot 2 to 4 and the
  Snapshot 64.
- The Sord M5 can have the memory modules that were made for it in Czechoslovakia: the 64KBF with BASIC-F, the 64KRX with
  three BASICs or MSX BASIC, and the Brno board with a megabyte, two disk drives and CP/M. Its tapes and disks start with the
  BASIC they were written for.
- The Epson HX-20 can have the TF-20, a pair of floppy drives, and runs Disk BASIC from its system disk. It needs the unit's ROM.
- The SwanCrystal starts with its own opening screen if you have its ROM.
- On a ZX Spectrum with a +D, recordings and saved snapshots carry G+DOS with them, and Spectaculator's recordings made with
  a +D play in step. Recordings from old versions of Spectaculator also start with the right processor.
- The French, Swedish and Finnish QL, with their own messages and keyboards. You need their ROMs.
- The TI-99/4 of 1979, the first model, with its small calculator keys and its Equation Calculator.
- The SYM-1's key pad has RST and the DEBUG keys in their real places.
- The CDTV has its remote control's Stop, Play, Rewind and Forward keys, on the keyboard's media keys.
- The ELF II can have Netronics' Full BASIC board, with its calculator chip and a terminal. It needs its ROM.
- The HP-85B and the HP-87XM are models of the HP Series 80 core.
- The Kyotronic 85, the Japanese original of the TRS-80 Model 100, is a model of its core.
- The Radofin 1292 can have the Hobby Module, with which its owners wrote programs of their own and kept them on tape. It needs its ROM.
- The Socrates talks, in English or as Professor Weiss-Alles in German. It needs the ROMs of its speech module.
- The VideoBrain has its Expander 1 with two cassette recorders, so *Money Minder*, *Information Manager* and the APL cartridge can save and load.
- The keyboards on the screen for the KC 85 and the Galaksija have their keys where the real ones do.
- Some ninety BBC Micro game discs that stopped with "Bad command" now run: they were copied for Watford's disc system, and Vitrine chooses it for them.
- The Spectravideo SVI-318 and SVI-328 can have the SV-806, which shows 80 columns of text on a monitor of its own. CP/M uses it, and ZCPR3 needs it.
- Hybrid Technology's Music 5000 and 4000 software runs on the BBC Micro.
- The MicroBee's on-screen keyboard has the real machine's keys in their real places, and its colours.
- The Tesla PMI-80 takes programs for its second ROM socket, and a program file starts by itself on it and on the LC 80.
- The Casio FP-1000, the FP-1100's smaller sister without colours, with the Spanish keyboard and letters of the one whose ROMs have survived.
- The NABU PC runs the NABU Network of 1984 as it was, menus and all, from the preserved files.
- The Casio PV-2000 can have its memory cartridges, the OR-104 and the OR-116, which give BASIC 4K or 16K more.
- The RC2014, the Z80 computer that people build from kits: the Classic, Mini II, Pro and Zed. They run BASIC, CP/M and RomWBW on a terminal in colour, and can have a video card, a sound card and a CompactFlash card.
- The Nascom 2 has floppy disks, with NAS-DOS or CP/M, and Lucas Logic's Advanced Video Card for colour and 80 columns.
- The Super-80R and Super-80V start CP/M and the Super-80 DOS from floppy disks.
- The Cerberus 2080 and 2100, a hobby computer of 2021 with a Z80 and a 6502 that take turns.
- Nuova Elettronica's Z80NE, an Italian kit computer of 1979, from the first model with eight digits for a screen to the last with graphics. It has NE-DOS, tapes and SONE, the magazine's CP/M.
- The Watara Supervision and the Gamate have slow screens like the other handhelds, so that flickering sprites look as they should.
- The second version of the *Scrabble Lexor*, with Matsushita's chip, is among the electronic games.
- MAME's own floppy images (`.mfi`) work in every drive that takes flux images such as SCP and HFE.
- Worn Apple II cassettes load: weak recordings that a real machine managed are now read.
- Apple 1 cassettes start by themselves even when the file's name doesn't say where they belong.
- Tape recordings can be AIFF or FLAC files as well as WAV, on every machine with a tape deck.
- Games open from 7z, RAR and LHA archives as they do from zips, and from a zip inside a zip.
- ZX Spectrum Next games run straight from the zip they are downloaded in, with their levels and music, and need no system card.
- The Poly-8813, PolyMorphic's disk computer of 1977. It starts its Exec system and its games from disk images (`.pm`).
- The Exelvision EXL 100 and Exeltel have their two joysticks, each with its pad of number keys, and the Exeldisk, with ExelDOS and its programs. They also have the Exelmemoire, the cartridge of battery-backed memory, and games kept from one start from their `.cram` and `.bkp` files. The Exeltel's cartridge slot works, so ExelBASIC runs on it, and the Spanish Exeltel comes to its menu.
- Sega's Saturn and NEC's PC-FX, which play from CD.
- The Bandai Pippin, the small Power Macintosh that Apple and Bandai sold as a games console in 1996.
- Black-and-white Game Boy games can have the colours that a Game Boy Color gives them, on any Game Boy: the set for the game, or one of twelve others.
- The Game Boy Advance, with the SP and the Micro. It needs no BIOS of your own, and the tilt, turning and sunlight sensors of its odder cartridges work.
- Pioneer's LaserActive, the LaserDisc player that is also a console. It plays Mega LD and LD-ROM² discs from MMI images, with Sega's or NEC's module.
- More consoles and handhelds of the 1990s: the Jaguar CD, Virtual Boy, WonderSwan, Neo Geo Pocket, Game.com, R-Zone, Mangajuku, Capcom's CPS Changer, the Dreamcast's Visual Memory, Sony's PocketStation, Casio's Loopy and Taiwan's Super A'Can. The Loopy needs no ROM files of your own.
- The Philips P2000C, a Dutch portable with two processors, which runs CP/M.
- The Multitech MPF-III, a Taiwanese relative of the Apple IIe with a sound chip and keys that type whole words of BASIC.
- The Wren Executive, a British portable of 1984 with CP/M Plus and its own desktop programs.
- Apple II cassettes load by themselves, at eight times the real speed. Where a recording's first copy is damaged, the next one is used.
- The Apple II, II+ and IIe take hard disks, so collections such as *Total Replay* run on them.
- The Apple II runs CP/M with a SoftCard: put the disk in and it starts.
- The Apple II and II+ have an 80-column card: `PR#3` in BASIC, and CP/M uses it by itself.
- The Apple II to the IIe have a clock card, which ProDOS uses to date files.
- Games written for the Roland MT-32 play their music on one (or on a CM-32L), on the Atari ST family, PCs, PC-98, X68000, SAM Coupé and FS-A1GT. You need its ROMs.
- Game consoles and electronic games, from the Magnavox Odyssey of 1972 to the 3DO, the Jaguar and the Super Nintendo. Among them are the Atari 2600, 5200 and 7800, Intellivision, ColecoVision, NES and Famicom, Master System, Mega Drive with Mega-CD and 32X, PC Engine with its CD drives, Neo Geo, Neo Geo CD and CD-i.
- Handhelds: Game Boy, Game Boy Color, Game Gear, Lynx, Supervision, Gamate and others, and more than a hundred pocket games with their own displays, such as Nintendo's Game & Watch, *Simon* and *Merlin*.
- A media tool for viewing, editing, converting and repairing disk and tape images. It is also a separate program. It reads the disks of more than thirty filing systems, and makes blank ones. You can add, rename and delete files on most of them, in D88, DMK, ImageDisk and FDI images too.
- A jukebox for AY, SID and VGM music, which can also extract tunes from games.
- Gamepads, plain USB joysticks and the mouse work straight away on every machine with a joystick or a mouse. You can change what each button does, with a key and a gamepad button for the same control.
- Without a gamepad, the first joystick is on the numeric keypad, or on the cursor keys at the press of `Shift+F2`.
- Every machine with a tape deck, disk drive, hard disk, CD drive or cartridge slot has a panel that shows what is in it and what is on it.
- The FM-11 runs Fujitsu's own F-BASIC V5.0 from disk, and the SWTPC has its 6809 model, which runs FLEX 9.
- Tapes recorded on real Meritums load, and so do TRS-80 recordings whose signal is upside down.
- The EACA Genie III, the German business machine of the TRS-80 family, which runs CP/M and G-DOS.
- The NABU PC has its hard disk, and starts CP/M from it.
- HP-85 and HP-86B disks start their programs by themselves.
- The MEGA65 can use its own ROM, if you have it: BASIC 65 starts, and with it the machine's games on disk.
- The Amstrad PCW can have dk'tronics' sound board, on which *Spirits*, *Hero Quest*, *Pac-Mania* and *Knight Lore* play music.
- The Macintosh Plus and later have a CD-ROM drive, and the MSX and Commodore 128 can have a mouse.
- A debugger, RAM Watch, Lua scripting and remote control.
- The firmware screen and the website give each firmware file's CRC32 as well as its SHA-1, for searching.
