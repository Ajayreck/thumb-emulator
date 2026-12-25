#include "cpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_STEPS 1000000UL

/* Program file: one 16-bit hex instruction per line, anything after ';' is a comment. */
static int read_program(const char *path, uint16_t *code, int max)
{
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); return -1; }

    char line[256];
    int  count = 0, line_no = 0;
    while (fgets(line, sizeof line, f)) {
        line_no++;
        line[strcspn(line, ";\r\n")] = '\0';
        char *start = line + strspn(line, " \t");
        if (*start == '\0') continue;

        char *end;
        unsigned long v = strtoul(start, &end, 16);
        end += strspn(end, " \t");
        if (end == start || *end != '\0' || v > 0xFFFF || count == max) {
            fprintf(stderr, "%s:%d: bad instruction\n", path, line_no);
            fclose(f);
            return -1;
        }
        code[count++] = (uint16_t)v;
    }
    fclose(f);
    return count;
}

static void dump(const Cpu *cpu)
{
    printf("\n--- registers ---\n");
    for (int i = 0; i < 16; i++)
        printf("r%-2d = 0x%08x%s", i, (unsigned)cpu->r[i], i % 4 == 3 ? "\n" : "   ");
    printf("flags: N=%d Z=%d C=%d V=%d\n", cpu->n, cpu->z, cpu->c, cpu->v);

    unsigned total = cpu->dcache.hits + cpu->dcache.misses;
    printf("instructions executed: %lu\n", cpu->steps);
    printf("data cache: %u hits, %u misses", cpu->dcache.hits, cpu->dcache.misses);
    if (total) printf(" (%.1f%% hit rate)", 100.0 * cpu->dcache.hits / total);
    printf("\n");
}

int main(int argc, char **argv)
{
    static uint16_t code[MEM_SIZE / 2];
    static Cpu cpu;

    if (argc != 2) {
        fprintf(stderr, "usage: %s program.hex\n", argv[0]);
        return 2;
    }
    int count = read_program(argv[1], code, MEM_SIZE / 2);
    if (count < 0) return 1;

    cpu_init(&cpu);
    cpu_load(&cpu, code, count);
    cpu_run(&cpu, MAX_STEPS);
    dump(&cpu);

    if (cpu.state == CPU_RUNNING) fprintf(stderr, "stopped: step limit reached\n");
    return cpu.state == CPU_HALTED ? 0 : 1;
}
