<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# I/O

Shared input, output and bus-controller devices.

| Folder | What |
|---|---|
| `adb/` | The Apple Desktop Bus: mouse, keyboard and the Macintosh's transceiver |
| `adc0844/` | ADC0844 analogue-to-digital converter |
| `adb_gs/` | Apple Desktop Bus keyboard and mouse at the level of the wire, as the Apple IIGS uses them; `adb/` takes whole transactions |
| `apple_rtc/` | Apple 343-0042 clock and battery RAM |
| `barcode/` | Barcodes: their check sums and bars, and the lead of Epoch's Barcode Battler II |
| `cia6526/` | MOS 6526/8521 complex interface adapter |
| `cuda/` | Apple's Cuda: the Desktop Bus, an I2C bus, clock and parameter RAM of later Macintoshes and the Pippin |
| `dbdma/` | A channel of Apple's descriptor-based DMA |
| `f018/` | CSG F018 "DMAgic", the Commodore 65's DMA controller |
| `grand_central/` | The interrupt controller of Apple's Grand Central |
| `hd63450/` | Hitachi HD63450 (MC68450) DMA controller |
| `i2c_registers/` | A chip of byte registers on an I2C bus |
| `i80130/` | Intel 80130 operating system processor: its interrupt controller, timers and baud rate generator |
| `i80186_peripherals/` | The 80186's own interrupt controller, timers, DMA channels and chip selects |
| `i8042/` | Intel 8042 as the PC AT's keyboard controller, and the keyboard |
| `i8155/` | Intel 8155 ports and timer |
| `amx_cpc_mouse/` | The AMX mouse for the Amstrad CPC, on its joystick port |
| `msx_mouse/` | The MSX's mouse, on a joystick port |
| `ps2_mouse/` | IBM PS/2 mouse, on the 8042's second port |
| `tms9914/` | Texas Instruments TMS9914A HP-IB (IEEE 488) controller |
| `i8237/` | Intel 8237A DMA controller |
| `i8251/` | Intel 8251A serial interface |
| `k1801vp014/` | 1801VP1-014, the Elektronika BK's keyboard controller |
| `mpu401/` | Roland MPU-401 MIDI interface |
| `i8253/` | Intel 8253 and 8254 programmable interval timers |
| `i8256/` | Intel 8256AH MUART: a serial port, two parallel ports, five timers and an interrupt controller |
| `i8257/` | Intel 8257 DMA controller |
| `i8259/` | Intel 8259A interrupt controller |
| `ins8154/` | National INS8154 RAM I/O: two ports with single-line access |
| `im6402/` | Intersil IM6402 UART |
| `lk201/` | Digital's LK201 keyboard |
| `ins8250/` | National INS8250, 16450 and 16550A serial ports |
| `mc6821/` | Motorola MC6821 peripheral interface adapter |
| `mc6846/` | Motorola MC6846 programmable communications interface |
| `mc6850/` | Motorola MC6850 asynchronous communications interface adapter |
| `mac_pmu/` | The Macintosh Portable's and PowerBook 100's power manager: Desktop Bus, clock, parameter RAM, power and sleep |
| `hp82937/` | HP 82937A HP-IB interface of the Series 80: an 8049 and the 1MB5 translator |
| `mos6525/` | MOS 6525 tri-port interface |
| `mos6551/` | MOS 6551 ACIA |
| `mos6702/` | MOS 6702, the SuperPET's key |
| `i8279/` | Intel 8279 keyboard and display interface: the keyboard's side |
| `e0516/` | Microelectronic-Marin E050-16 real-time clock |
| `msm58321/` | OKI MSM58321 real-time clock |
| `mc68681/` | Motorola MC68681 / Signetics SCN2681 DUART |
| `ppi8255/` | Intel 8255 programmable peripheral interface |
| `ez80f92/` | The timers, ports, serial ports, SPI and watchdog on Zilog's eZ80F92 |
| `f3853/` | Fairchild 3853 memory interface: the F8's timer and interrupts |
| `scn2661/` | Signetics 2661 enhanced programmable communications interface |
| `kr2376/` | `Kr2376`: the SMC KR2376-12 keyboard encoder (the Transam Triton) | MAME `kr2376.cpp` (BSD-3); see its README |
| `tms9901/` | TI TMS9901 programmable systems interface: interrupts, ports and a timer on the serial I/O bus (the Geneve 9640, CorComp's disk card) |
| `tms9902/` | TI TMS9902 UART and timer on the TMS9900's serial I/O bus (the Powertran Cortex) |
| `tms9911/` | TI TMS9911 DMA controller (the Powertran Cortex) |
| `mc6840/` | Motorola MC6840 programmable timer (the Polycorp Poly and Proteus) |
| `mc6854/` | Motorola MC6854 data-link controller: HDLC frames, and its loop mode (the Poly's network) |
| `tms5501/` | TI TMS5501 multifunction I/O controller: serial port, timers and interrupts |
| `tube/` | Acorn Tube ULA |
| `uart4510/` | The UART in the Commodore 65's CSG 4510 |
| `upd4990a/` | NEC uPD4990A serial calendar |
| `upd71071/` | NEC uPD71071 DMA controller |
| `upd7002/` | NEC uPD7002 analogue-to-digital converter |
| `via6522/` | MOS 6522 versatile interface adapter |
| `z80ctc/` | Z80 counter/timer channel |
| `z80dart/` | Z80 dual asynchronous receiver/transmitter |
| `z80dma/` | Zilog Z80 DMA |
| `z80pio/` | Zilog Z80 PIO |
| `z80sio/` | Z80 SIO synchronous serial interface |
| `z8530/` | Zilog Z8530 serial communications controller |
| `cdp1871/` | RCA CDP1871 keyboard encoder |
| `ins8154/` | National INS8154 RAM and I/O ports |
| `mos6530/` | MOS 6530 and 6532: RAM, ports and timer (and the 6530's ROM, which the machine keeps) |
