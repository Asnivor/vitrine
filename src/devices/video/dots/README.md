# Dots

`dots.h` turns a byte of picture memory into its eight dots with a table, for the machines whose pictures are made of bits
and bit planes. A renderer that takes the dots from here works out what a line has in common once and then only looks up
colours. Written for Vitrine; the tests are in `tests/`.
