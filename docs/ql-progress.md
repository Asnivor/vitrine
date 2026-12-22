# QL core: progress

Working log; folded into [`ql.md`](ql.md) and removed when the core is done.

- [x] Research, `docs/ql.md`
- [ ] Board: 68008 on Moira, ZX8301, ZX8302, 8049, keyboard, sound
- [ ] Every ROM boots and takes typing
- [ ] 68008 and contention timing tests against real figures
- [ ] Microdrives: QLAY, MDI, Mdump; write-back; FORMAT
- [ ] ROM cartridge, expansion RAM, Trump Card
- [ ] Serial ports, network line
- [ ] States, determinism, debug services, `[allcores]`
- [ ] On-screen keyboard, bezel, bindings, cards
- [ ] Software table (ten or more programs)
- [ ] Release build, full suite, docs folded

## Notes

- The real-QL loop figures fit slot-aligned reads and one extra wait on writes: with 64 passes the overhead left per
  count is 207-211 cycles for six of the nine loops.
