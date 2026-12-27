#include "cpu.h"
#include <stdio.h>

static int checks, failed;
static Cpu cpu;

#define CHECK(cond) do { checks++; \
    if (!(cond)) { failed++; printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

/* Load one instruction with r0 = a, r1 = b and execute it. */
static void one(uint16_t op, uint32_t a, uint32_t b)
{
    cpu_init(&cpu);
    cpu_load(&cpu, &op, 1);
    cpu.r[0] = a;
    cpu.r[1] = b;
    cpu_step(&cpu);
}

int main(void)
{
    /* ADDS r2, r0, r1 */
    one(0x1842, 2, 3);                   CHECK(cpu.r[2] == 5 && !cpu.c && !cpu.v);
    one(0x1842, 0xFFFFFFFF, 1);          CHECK(cpu.r[2] == 0 && cpu.z && cpu.c && !cpu.v);
    one(0x1842, 0x7FFFFFFF, 1);          CHECK(cpu.n && cpu.v && !cpu.c);

    /* SUBS r2, r0, r1 : C = 1 means "no borrow" on Arm */
    one(0x1A42, 5, 3);                   CHECK(cpu.r[2] == 2 && cpu.c);
    one(0x1A42, 3, 5);                   CHECK(cpu.r[2] == 0xFFFFFFFE && cpu.n && !cpu.c);
    one(0x1A42, 0x80000000, 1);          CHECK(cpu.v);

    /* ALU: r0 op= r1 */
    one(0x4008, 0xF0, 0x3C);             CHECK(cpu.r[0] == 0x30);          /* ANDS */
    one(0x4048, 0xF0, 0x3C);             CHECK(cpu.r[0] == 0xCC);          /* EORS */
    one(0x4308, 0xF0, 0x3C);             CHECK(cpu.r[0] == 0xFC);          /* ORRS */
    one(0x4348, 6, 7);                   CHECK(cpu.r[0] == 42);            /* MULS */
    one(0x43C8, 0, 0);                   CHECK(cpu.r[0] == 0xFFFFFFFF);    /* MVNS */
    one(0x4288, 9, 9);                   CHECK(cpu.r[0] == 9 && cpu.z);    /* CMP  */

    /* shifts */
    one(0x0048, 0, 0x80000001);          CHECK(cpu.r[0] == 2 && cpu.c);    /* LSLS r0,r1,#1 */
    one(0x0848, 0, 3);                   CHECK(cpu.r[0] == 1 && cpu.c);    /* LSRS r0,r1,#1 */
    one(0x0808, 5, 0x80000000);          CHECK(cpu.r[0] == 0 && cpu.c);    /* LSRS r0,r1,#32 */
one(0x1048,0,0xFFFFFFF8); CHECK(cpu.r[0]==0xFFFFFFFC);
    /* memory: STR r0, [r1] is little-endian; unaligned and out-of-range accesses fault */
    one(0x6008, 0x11223344, 0x200);      CHECK(cpu.mem[0x200] == 0x44 && cpu.mem[0x203] == 0x11);
    fprintf(stderr, "(3 FAULT messages below are expected)\n");
    one(0x6008, 1, 0x201);               CHECK(cpu.state == CPU_FAULT);
    one(0x6808, 1, MEM_SIZE);            CHECK(cpu.state == CPU_FAULT && cpu.r[0] == 1);
    one(0xFFFF, 0, 0);                   CHECK(cpu.state == CPU_FAULT);

    /* signed and unsigned comparison differ: -1 vs 1 */
    const uint16_t blt[] = { 0x4288, 0xDB00, 0xBE00, 0xBE00 };  /* CMP r0,r1; BLT +0 */
    cpu_init(&cpu); cpu_load(&cpu, blt, 4);
    cpu.r[0] = 0xFFFFFFFF; cpu.r[1] = 1;
    cpu_step(&cpu); cpu_step(&cpu);      CHECK(cpu.r[15] == 6);            /* taken: -1 < 1 */
    const uint16_t bcc[] = { 0x4288, 0xD300, 0xBE00, 0xBE00 };  /* CMP r0,r1; BCC +0 */
    cpu_init(&cpu); cpu_load(&cpu, bcc, 4);
    cpu.r[0] = 0xFFFFFFFF; cpu.r[1] = 1;
    cpu_step(&cpu); cpu_step(&cpu);      CHECK(cpu.r[15] == 4);            /* not taken */

    /* whole program: 5! = 120 */
    const uint16_t fact[] = { 0x2001, 0x2105, 0x4348, 0x3901, 0xD1FC, 0xBE00 };
    cpu_init(&cpu); cpu_load(&cpu, fact, 6); cpu_run(&cpu, 1000);
    CHECK(cpu.state == CPU_HALTED && cpu.r[0] == 120);

    /* an infinite loop (B .) must stop at the step limit */
    const uint16_t spin[] = { 0xE7FE };
    cpu_init(&cpu); cpu_load(&cpu, spin, 1); cpu_run(&cpu, 100);
    CHECK(cpu.state == CPU_RUNNING && cpu.steps == 100 && cpu.r[15] == 0);

    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
