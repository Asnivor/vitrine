# Intel 8253 and 8254

Original implementation from Intel's 8253 programmable interval timer mode descriptions and timing diagrams.
Supply independent falling CLK edges to each channel and set GATE explicitly. The return value counts
falling OUT edges for cascading. Read the level after each clock when individual transitions matter.
A count is held as two bytes, so a periodic counter that reloads between the two writes takes the new low byte with
the old high one. The write that completes a count is loaded by the first whole CLK pulse after it: `write()` is told
when CLK was high as the write ended, and the load then comes one falling edge later. Area 5150's last part (on an IBM
PC) depends on both. No output delay is modelled here: the machine adds the data sheet's 400 ns where it matters.
State includes partially read latches and partially written counts. Assumes valid packed BCD and legal
divisors. No analogue setup/hold times.

`I8253(I8253::Part::k8254)` is the 8254 of the PC AT and later: the same counters with the read-back command, which
latches several counts at once and each counter's status (OUT, NULL COUNT and its programming). Only an 8254 saves the
extra state, so the 8253's savestates have not changed.

`I8253(I8253::Part::kKr580Vi53)` is the Soviet copy as Ivan Gorodetsky's test programs for the Vector-06C (2016, checked
on a real machine) show it: a count arrives one CLK later, and a control word stops a counter but leaves its value, from
which modes 1 and 5 count on until a trigger. Only the Vector-06C and the Byte (`zxspectrum`) ask for it; its state has two more fields.
