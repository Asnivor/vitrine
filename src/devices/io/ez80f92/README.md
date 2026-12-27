# Zilog eZ80F92: the devices on the chip

What the eZ80F92 has beside its [processor](../../cpu/ez80/README.md): six 16-bit timers, ports B, C and D with their
interrupt modes, two serial ports, the SPI and I2C controllers, the watchdog, and the order of their interrupts. The
Agon Light has one.

Written for Vitrine from Zilog's product specification PS0153. The serial ports are 16550s and use
[`ins8250`](../ins8250/README.md). Five clocks pass between the end of a timer's count and its interrupt: that was
measured on a real chip by the authors of fab-agon-emulator, and is a fact from there, not code.

`advance()` only adds up the clocks until something is due or a register is used, so it costs an addition for each
instruction. The memories are the machine's: chip selects, wait states, the on-chip RAM's address and the flash.

Not done: timers that count the crystal or a pin (port 92h is kept but does nothing), the real-time clock's registers,
the infrared coder, the debug interface, SPI as a slave. On the I2C bus nothing answers.
