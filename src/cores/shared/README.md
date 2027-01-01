# Parts shared by the cores

Building blocks a core puts together, so that a new machine is mostly its own hardware. They hold no machine
knowledge. The Robotron Z 1013, Specialist, PK-01 Lviv, Primo, Orion-128, Sanyo PHC-25, Bandai RX-78, Sony SMC-777,
Casio FP-1100, Mitsubishi MULTI 8, COSMAC VIP, ELF II, Telmac and TRS-80 Model II cores and the TRS-80 core's MAX-80 are
made with them; older cores have their own copies of the same code.

| File | What it is |
|---|---|
| `serial_file.h/.cpp` | Another computer on the serial port: the slot "serial", whose text file is sent as the machine takes it |
| `serial_file_slot.h` | The same for a machine whose slots are in a `SlotBay` |
| `slot_bay.h` | A `MediaBay` made of slot devices, each with its own queue; `ImageSlot` for ROM modules and programs |
| `psx_card_file.h` | The files that a PlayStation's memory card comes from and goes back into, for the console and the PocketStation |
| `image_file_slot.h` | A slot for a hard disk's or a memory card's image that stays in its file |
| `cassette.h` | A cassette recorder: slot, deck, transport buttons, optional motor relay, status, recordings kept as CSW |
| `coleco_pad.h`, `coleco_cartridge.h` | The ColecoVision's hand controllers and what turns on its others; its cartridge boards, for the machines that take them |
| `cbm_drive.h` | A Commodore 1541 as device 8 on a serial bus, with its slot, status and firmware list |
| `luxor_drives.h` | Luxor's disk units on the ABC bus, for the ABC 80 and ABC 800: the card, two slots and their status |
| `flux_station.h` | A WD1772 family controller with two drives that read tracks as flux: single density, any sector sizes, protected disks |
| `parallel_printer.h` | What a printer on a parallel port hears: data and a strobe |
| `text_crtc.h` | An MC6845's registers and what they say of a text picture that is drawn a whole frame at once |
| `disk_station.h` | Two floppy drives with their slots and status, on a WD1793 (`DiskStation`) or a uPD765 (`Upd765Station`); disks written back in the machine's raw format or as D88 |
| `vp128_station.h` | An 1801VP1-128 with two or four drives, their slots and status |
| `z80_tape_skip.h` | Loader acceleration: whole passes of a loader's waiting loop taken out of the tape |
| `matrix_keyboard.h` | A keyboard from one table: buttons, matrix, on-screen keyboard and default bindings |
| `i80186_unit.h` | An 80186 with its own peripherals and the debug services over it; the board gives memory, ports and interrupts |
| `pc_drives.h` | Drives for PC disk images, and SCSI-sized hard disk images, with their slots and status |
| `bit_serial_line.h` | a serial line that a program drives bit by bit from a port pin, with the terminal at the other end (MIKBUG on the MP-C card) |
| `h19_console.h`, `h19_keyboard.h` | Heath's H19 terminal as a machine's console: picture, keyboard, beeper, switches, ROMs |
| `paddle.h` | A potentiometer turned by two buttons, an axis or the host's pointer; and the sound pin of a one-chip television game |
| `panel_strip.h/.cpp` | A front panel's lamps and legends drawn below a terminal's picture (the Altair's, the H8's) |
| `usart_port.h/.cpp` | An 8251 with the H19 on its line |
| `epson_drives.h`, `epson_drive_line.h` | Epson's TF-20 as the PX-8 and PX-4 see it: messages answered on the disk itself, without its program |
| `epson_tf20.h/.cpp` | The TF-20 itself, on the HX-20: its Z80, ROM, uPD765 and serial chip, a line's clock at a time |
| `sector_disk_slot.h` | A floppy drive's slot for a controller that works on whole sectors |
| `parallel_printer.h` | A printer on a parallel port: a byte and its strobe, for the host to keep |
| `vdg_screen.h` | An MC6847 on a video RAM of its own: the address counter and the 60 Hz picture |
| `z80_debug.h` | Registers, disassembly, tracing and execution hooks over a machine's Z80 |
| `cell_video.h` | The display of the Victor 9000 and the Apricot PC: a 6845 whose cells each point at their dots in the main memory |
| `i8086_unit.h` | An 8086 or 8088 and the debug services over it; the board gives memory, ports and interrupts, and may take the bus |
| `pc_drives.h` | Drives for PC disk images, and hard disk images, with their slots and status |
| `i8080_cycles.h` | Which opcodes the 8080 fetches in five states, for machines that make it wait in each machine cycle |
| `i8080_debug.h` | The same over a machine's 8080 |
| `m6800_debug.h` | The same over a machine's MC6800 |
| `f8_debug.h` | The same over a machine's F8 |
| `capricorn_debug.h` | The same over a machine's HP Capricorn |
| `cpu_debug.h` | What those have in common whatever the CPU, for a new one to add its registers and disassembler to |
| `m6809_debug.h` | The same over a machine's 6809 |
| `hd6301_debug.h` | The same over a machine's HD6301 or HD6303, or another of the 6801 family |
| `m68000_debug.h` | The same over a machine's copy of Moira, the 68000 |
| `flux_station.h` | A WD177x or WD179x that follows the disk's cells, with two to four drives and their slots: FM and MFM, disks of any format or size |
| `parallel_printer.h` | A printer on a parallel port: a byte and its strobe, for the host to keep |
| `m6502_debug.h` | The same over a machine's 6502 |
| `x86_debug.h` | The same over a machine's 8086, 8088, V20 or V30 |
| `hd6301_debug.h` | The same over a machine's HD6301 |
| `pdp11_debug.h` | The same over a machine's 1801VM1 or 1801VM2 |
| `zx_tape_loops.h` | The waiting loops of Sinclair's tape routine in the ZX80 and ZX81, for `z80_tape_skip.h` |
| `i8080_tape_skip.h` | Loader acceleration on the 8080, for any loader: a loop whose tape reads find nothing changed |
| `cosmac_machine.h` | A CDP1802 machine: the CPU, its bus, a cassette recorder on a flag line and the debugger |
| `cdp1802_debug.h` | Registers, disassembly, tracing and execution hooks over a machine's CDP1802 |
| `cdp1802_tape_skip.h` | Loader acceleration on the CDP1802: a loop that waits for the tape's flag, and the delays between |
| `cosmac_programs.h` | A program file kept in memory over a power cycle, with the CHIP-8 interpreter it needs |
| `pixie_screen.h` | What a television shows of a CDP1861's or CDP1864's raster |
| `atari_tos_names.h` | What an Atari TOS or EmuTOS image is, in words, for the firmware list |
| `ascii_keyboard.h` | A keyboard that sends ASCII with a strobe |
| `terminal_keyboard.h` | A terminal's keyboard: ASCII with small letters, arrows and repeat |
| `machine_base.h` | What every core has: Reset and Power, frame and lag counters, sound, domains, services |
| `kept_memory.h` | A memory for saved games with a slot for files of it, which other emulators read and write too |
| `cartridge_batteries.h` | What the batteries in a console's cartridges kept, for every cartridge that has been in, as one save RAM |
| `calendar.h` | A date and time that counts emulated seconds, read from a setting |
| `bus_domain.h` | The "System Bus" memory domain |
| `comx_programs.h` | A program file put in memory once COMX's, Pecom's or TMC-600's BASIC is ready |
| `vis_screen.h` | What a television shows of a CDP1869's raster |

All are written for Vitrine (GPL-3.0-or-later).
