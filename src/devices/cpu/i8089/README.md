# Intel 8089 I/O processor

Two channels, each of which runs a small program of its own (a task block) and transfers blocks of memory or of a
peripheral's data at up to a word every eight clocks. The ACT Apricot PC and Xi move their disk sectors with it.

Ported from MAME's `src/devices/cpu/i8089/` (Dirk Best and Carl, GPL-2.0-or-later): the instruction set, the
initialisation, the channel commands and the transfer's rules. Changed here:

- a template over the machine's bus, one action a `step()`, which returns the clocks it took;
- translation, the masked compare and the single transfer end or change a transfer as Intel describes them (MAME stops
  with an error);
- the external signal only ends a transfer whose control register asks for that, and is looked at between transfers, so
  a peripheral that raises its interrupt with its last byte doesn't lose that byte;
- the program status word has Intel's bit order;
- `MOVP` reads the pointer from the operand's address.

**Time.** Each bus cycle takes four clocks, which makes a transfer's time exact. An instruction adds three clocks of its
own (five for a jump on a register), the shortest that Intel's table gives; the slower ones are up to ten clocks quicker
than the real chip's. The bus load limit and the wait for a bus grant are the machine's affair or are left out.

**Tests:** `tests/i8089_tests.cpp`, with task blocks assembled by hand from Intel's encoding.
