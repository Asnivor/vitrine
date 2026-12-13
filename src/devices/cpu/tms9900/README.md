# TMS9900

Vitrine implementation of the TI-99/4A CPU from the TI TMS9900 Data Manual,
sections 3.5 and 3.6. Call step once per instruction and add READY waits in
the link. The workspace, including saved interrupt contexts, is bus memory.
The CPU samples interrupts between instructions. It does not model individual
clock phases, HOLD or pin waveforms. DIV estimates variable timing from the
quotient. Nested X is bounded to keep recursive guest code from hanging a step.

Run vitrine_tests "[tms9900]" for instruction, status, timing, bus and listing tests.
