# Intel 80130

The iRMX 86 operating system's kernel on a chip ("operating system firmware", also sold as the 80150 with CP/M-86).
Beside its ROM it has an 8259A and an 8254, whose counters are SYSTICK, DELAY and BAUD.

- **Origin:** our own, from Intel's 80130/80130-2 data sheet, over `io/i8259` and `io/i8253`.
- **Not here:** the 16K ROM, which nobody has dumped, and the slave-mode lines (LIR).
- The machine runs SYSTICK and DELAY with `run_to()` and BAUD on its own with `run_baud_to()`, so that the bits of a serial
  line can be timed against whatever sends them.
- **Used by:** the TeleNova Compis.
