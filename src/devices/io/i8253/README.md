# Intel 8253

Original implementation from Intel's 8253 programmable interval timer mode descriptions and timing diagrams.
Supply independent falling CLK edges to each channel and set GATE explicitly. The return value counts
falling OUT edges for cascading. Read the level after each clock when individual transitions matter.
State includes partially read latches and partially written counts. Assumes valid packed BCD and legal
divisors. No analogue setup/hold times or 8254 status read-back.
