# x86 groundwork: progress

Working log for the branch `cl/x86`; removed when the work is done. The design is in [x86.md](x86.md).

- [x] Research, licences, suites downloaded (`tests/data/local/x86/README.txt`)
- [x] 8088 and 8086, disassembler, MOO reader
- [x] 8259A, 8254 (extend `io/i8253`), 8237A, 8255 check, bench machine through the PC and XT POST
- [x] V20/V30 with 8080 mode (all of the suite passes)
- [ ] 80186/80188
- [ ] 80286, 8042, MC146818, AT POST
- [ ] 80386, 486 instructions
- [ ] x87
- [ ] 8250/16450/16550, uPD765 check, speeds, full suite, final docs

Tests: `vitrine_tests "[x86]"` (samples), `"[x86-full]"` (every recorded test).
