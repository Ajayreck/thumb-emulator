#include "cpu.h"
#include <stdio.h>
#include <string.h>

#define PC 15

/* ---------- helpers ---------- */

static void fault(Cpu *cpu, const char *why, uint32_t value)
{
    fprintf(stderr, "FAULT: %s (0x%08x)\n", why, (unsigned)value);
    cpu->state = CPU_FAULT;
}

/* The cache only tracks tags to count hits and misses. Data stays in mem[]. */
static void cache_access(Cache *c, uint32_t addr)
{
    uint32_t block = addr / LINE_SIZE;
    uint32_t index = block % CACHE_LINES;
    uint32_t tag   = block / CACHE_LINES;

    if (c->valid[index] && c->tag[index] == tag) {
        c->hits++;
    } else {
        c->misses++;
        c->valid[index] = 1;
        c->tag[index]   = tag;
    }
}

/* Word access must be 4-byte aligned and inside RAM. */
static int check_word(Cpu *cpu, uint32_t addr)
{
    if (addr % 4 != 0)        { fault(cpu, "unaligned access", addr); return 0; }
    if (addr > MEM_SIZE - 4)  { fault(cpu, "address out of range", addr); return 0; }
    return 1;
}

/* Memory is little-endian: lowest byte at the lowest address. */
static uint32_t load_word(Cpu *cpu, uint32_t addr)
{
    if (!check_word(cpu, addr)) return 0;
    cache_access(&cpu->dcache, addr);
    const uint8_t *p = &cpu->mem[addr];
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void store_word(Cpu *cpu, uint32_t addr, uint32_t val)
{
    if (!check_word(cpu, addr)) return;
    cache_access(&cpu->dcache, addr);
    for (int i = 0; i < 4; i++)
        cpu->mem[addr + i] = (uint8_t)(val >> (8 * i));
}

static void set_nz(Cpu *cpu, uint32_t result)
{
    cpu->n = result >> 31;
    cpu->z = (result == 0);
}

/* One adder does both add and subtract: a - b is a + ~b + 1. */
static uint32_t add_with_carry(Cpu *cpu, uint32_t a, uint32_t b, int carry_in)
{
    uint64_t wide   = (uint64_t)a + b + (uint64_t)carry_in;
    uint32_t result = (uint32_t)wide;

    set_nz(cpu, result);
    cpu->c = (int)(wide >> 32);
    /* signed overflow: inputs have the same sign, result has the other sign */
    cpu->v = (int)((~(a ^ b) & (a ^ result)) >> 31);
    return result;
}

static uint32_t add(Cpu *cpu, uint32_t a, uint32_t b) { return add_with_carry(cpu, a, b, 0); }
static uint32_t sub(Cpu *cpu, uint32_t a, uint32_t b) { return add_with_carry(cpu, a, ~b, 1); }

static int condition_true(const Cpu *cpu, int cond)
{
    switch (cond) {
    case 0x0: return cpu->z;                            /* EQ */
    case 0x1: return !cpu->z;                           /* NE */
    case 0x2: return cpu->c;                            /* CS: unsigned >= */
    case 0x3: return !cpu->c;                           /* CC: unsigned <  */
    case 0x4: return cpu->n;                            /* MI */
    case 0x5: return !cpu->n;                           /* PL */
    case 0x6: return cpu->v;                            /* VS */
    case 0x7: return !cpu->v;                           /* VC */
    case 0x8: return cpu->c && !cpu->z;                 /* HI: unsigned >  */
    case 0x9: return !cpu->c || cpu->z;                 /* LS: unsigned <= */
    case 0xA: return cpu->n == cpu->v;                  /* GE: signed >= */
    case 0xB: return cpu->n != cpu->v;                  /* LT: signed <  */
    case 0xC: return !cpu->z && cpu->n == cpu->v;       /* GT: signed >  */
    case 0xD: return cpu->z || cpu->n != cpu->v;        /* LE: signed <= */
    }
    return 0;
}

/* ---------- instruction groups ---------- */

/* 000xx: shift by immediate, and 3-operand add/subtract */
static void exec_shift_addsub(Cpu *cpu, uint16_t op)
{
    int      rd   = op & 7;
    int      rs   = (op >> 3) & 7;
    int      imm5 = (op >> 6) & 31;
    uint32_t x    = cpu->r[rs];

    switch ((op >> 11) & 3) {
    case 0: /* LSLS (shift by 0 is a plain register move, carry unchanged) */
        if (imm5) cpu->c = (x >> (32 - imm5)) & 1;
        cpu->r[rd] = x << imm5;
        set_nz(cpu, cpu->r[rd]);
        break;
    case 1: /* LSRS (imm5 = 0 encodes a shift by 32) */
        cpu->c = imm5 ? (x >> (imm5 - 1)) & 1 : x >> 31;
        cpu->r[rd] = imm5 ? x >> imm5 : 0;
        set_nz(cpu, cpu->r[rd]);
        break;
    case 2:{
        int times=imm5?imm5:32;
        for(int i=0;i<times;i++)
        {
            cpu->c=x&1;
            x=(x>>1)| (x&0X80000000);
        }
            cpu->r[rd]=x;
            set_nz(cpu,x);
            break;
        
    }
    case 3: { /* bit 10: immediate or register, bit 9: subtract or add */
        uint32_t field = (op >> 6) & 7;
        uint32_t y     = (op & 0x0400) ? field : cpu->r[field];
        cpu->r[rd] = (op & 0x0200) ? sub(cpu, x, y) : add(cpu, x, y);
        break;
    }
    }
}

/* 001xx: MOVS / CMP / ADDS / SUBS with an 8-bit immediate */
static void exec_imm8(Cpu *cpu, uint16_t op)
{
    int      rd  = (op >> 8) & 7;
    uint32_t imm = op & 0xFF;

    switch ((op >> 11) & 3) {
    case 0: cpu->r[rd] = imm; set_nz(cpu, imm);      break;
    case 1: sub(cpu, cpu->r[rd], imm);               break; /* CMP: flags only */
    case 2: cpu->r[rd] = add(cpu, cpu->r[rd], imm);  break;
    case 3: cpu->r[rd] = sub(cpu, cpu->r[rd], imm);  break;
    }
}

/* 010000: register-to-register ALU operations */
static void exec_alu(Cpu *cpu, uint16_t op)
{
    uint32_t *rd = &cpu->r[op & 7];
    uint32_t  rm = cpu->r[(op >> 3) & 7];

    switch ((op >> 6) & 15) {
    case 0x0: *rd &= rm;            break; /* ANDS */
    case 0x1: *rd ^= rm;            break; /* EORS */
    case 0xA: sub(cpu, *rd, rm);    return; /* CMP  */
    case 0xC: *rd |= rm;            break; /* ORRS */
    case 0xD: *rd *= rm;            break; /* MULS */
    case 0xF: *rd = ~rm;            break; /* MVNS */
    default:  fault(cpu, "unsupported ALU operation", op); return;
    }
    set_nz(cpu, *rd);
}

/* 0110x: STR / LDR word, address = Rn + imm5 * 4 */
static void exec_load_store(Cpu *cpu, uint16_t op)
{
    int      rt   = op & 7;
    uint32_t addr = cpu->r[(op >> 3) & 7] + ((op >> 6) & 31) * 4;

    if (op & 0x0800) {
        uint32_t val = load_word(cpu, addr);
        if (cpu->state == CPU_RUNNING) cpu->r[rt] = val;
    } else {
        store_word(cpu, addr, cpu->r[rt]);
    }
}

/* ---------- public API ---------- */

void cpu_init(Cpu *cpu)
{
    memset(cpu, 0, sizeof *cpu);
    cpu->r[13] = MEM_SIZE;        /* stack would grow down from the top of RAM */
}

int cpu_load(Cpu *cpu, const uint16_t *code, int count)
{
    if (count < 0 || count > MEM_SIZE / 2) return -1;
    for (int i = 0; i < count; i++) {
        cpu->mem[2 * i]     = code[i] & 0xFF;
        cpu->mem[2 * i + 1] = code[i] >> 8;
    }
    return 0;
}

void cpu_step(Cpu *cpu)
{
    if (cpu->state != CPU_RUNNING) return;

    /* FETCH */
    uint32_t pc = cpu->r[PC];
    if (pc > MEM_SIZE - 2) { fault(cpu, "PC out of range", pc); return; }
    uint16_t op = (uint16_t)(cpu->mem[pc] | cpu->mem[pc + 1] << 8);
    cpu->r[PC] = pc + 2;
    cpu->steps++;

    /* DECODE + EXECUTE. Branch offsets are relative to pc + 4 because a real
       3-stage pipeline has already fetched two instructions ahead. */
    if ((op >> 13) == 0x0) {
        exec_shift_addsub(cpu, op);
    } else if ((op >> 13) == 0x1) {
        exec_imm8(cpu, op);
    } else if ((op >> 10) == 0x10) {
        exec_alu(cpu, op);
    } else if ((op >> 12) == 0x6) {
        exec_load_store(cpu, op);
    } else if ((op >> 8) == 0xDF) {            /* SVC: r0 is printed (our own convention) */
        printf("%d\n", (int)(int32_t)cpu->r[0]);
    } else if ((op >> 12) == 0xD && ((op >> 8) & 15) < 14) {   /* B<cond> */
        if (condition_true(cpu, (op >> 8) & 15))
            cpu->r[PC] = pc + 4 + (uint32_t)((int32_t)(int8_t)(op & 0xFF) * 2);
    } else if ((op >> 11) == 0x1C) {           /* B, 11-bit signed offset */
        int32_t off = op & 0x7FF;
        if (off & 0x400) off -= 0x800;
        cpu->r[PC] = pc + 4 + (uint32_t)(off * 2);
    } else if ((op >> 8) == 0xBE) {            /* BKPT: stop */
        cpu->state = CPU_HALTED;
    } else {
        fault(cpu, "unsupported instruction", op);
    }
}

void cpu_run(Cpu *cpu, unsigned long max_steps)
{
    while (cpu->state == CPU_RUNNING && cpu->steps < max_steps)
        cpu_step(cpu);
}
