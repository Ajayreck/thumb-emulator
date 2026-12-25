# Arm Thumb Emulator (C)

A small emulator that runs a subset of the 16-bit Arm Thumb instruction set, the
instruction set used by Cortex-M microcontrollers. It also counts hits and misses
in a simulated data cache.

## Features

- Fetch, decode, execute loop with 16 registers, N/Z/C/V flags and 64 KB of little-endian memory
- Instructions: `MOVS ADDS SUBS CMP LSLS LSRS ANDS EORS ORRS MULS MVNS LDR STR B B<cond> SVC BKPT`
- Faults on unaligned access, out-of-range access and unsupported instructions
- Direct-mapped data cache model (16 lines of 16 bytes) that reports the hit rate

## Build and run

```
make
./emulator programs/factorial.hex
./emulator programs/array_sum.hex
make test
```

Without `make`: `gcc -std=c11 -Wall -Wextra -o emulator main.c cpu.c`

## Limitations

- It covers a subset: no `ASRS`, `PUSH`/`POP`, `BL`, byte/halfword access or interrupts.
- `SVC` prints `r0`. This is a convention of this emulator, not Arm behaviour.
- The cache model counts hits and misses only. It does not model timing.
- Programs are written as hex machine code, because there is no assembler.
