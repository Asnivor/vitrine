# IBM PC family: progress (removed when the work is done)

Branch `cl/pcfam`. Brief: `BRIEF-cl-pcfam.md` beside the worktree. Builds are asked of "main".

1. Tandy 1000 TX, TL and SL/2: written. The TX and TL are `AtMachine<I80286, TandyTraits>` on `Tandy286Board`
   (a `Board`); the SL/2 is `Machine<I8086>` on `Board`. New device `sound/pssj`. To do: first build, cards, docs, shelf,
   DeskMate, a program for the converter.
2. Amstrad PC1640: not begun.
3. Olivetti M24: not begun; its characters are in `pcfamily/cga_m24.zip`.
4. PS/2 mouse, Gravis Ultrasound: not begun. ATAPI audio exists (`AtBoard::mix_disc`).
5. Crossfire, Defender of the Crown, Gauntlet on the PC1512, Rampage, Super Sunday: not begun.
