#ifndef CPU_H
#define CPU_H

#include <stdint.h>

#define MEM_SIZE    (64 * 1024)   /* 64 KB of RAM, like a small microcontroller */
#define CACHE_LINES 16            /* direct-mapped data cache: 16 lines ... */
#define LINE_SIZE   16            /* ... of 16 bytes each = 256 bytes */

typedef enum { CPU_RUNNING, CPU_HALTED, CPU_FAULT } CpuState;

typedef struct {
    int      valid[CACHE_LINES];
    uint32_t tag[CACHE_LINES];
    unsigned hits, misses;
} Cache;

typedef struct {
    uint32_t r[16];               /* r13 = SP, r14 = LR, r15 = PC */
    int n, z, c, v;               /* condition flags */
    uint8_t  mem[MEM_SIZE];
    Cache    dcache;
    CpuState state;
    unsigned long steps;
} Cpu;

void cpu_init(Cpu *cpu);
int  cpu_load(Cpu *cpu, const uint16_t *code, int count);  /* 0 = ok, -1 = too big */
void cpu_step(Cpu *cpu);                                   /* fetch, decode, execute one */
void cpu_run(Cpu *cpu, unsigned long max_steps);

#endif
