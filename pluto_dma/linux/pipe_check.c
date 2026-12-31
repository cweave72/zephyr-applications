/*******************************************************************************
 *  @file: pipe_check.c
 *
 *  @brief: Linux side of the pluto_dma pipe test. Reads the count packets from
 *  the AMP pipe and prints the data rate.
 *
 *  Word i of a packet has the value i. A word 0 thus starts a packet.
*******************************************************************************/
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define BUF_BYTES   65536
#define MAX_LENS    16      /* Number of different packet lengths. */

typedef struct len_count_t
{
    uint32_t words;
    uint32_t packets;
} len_count_t;

typedef struct check_t
{
    bool synced;            /* A word 0 came. */
    uint32_t next;          /* Expected value of the next word. */
    uint32_t errors;        /* Words with an incorrect value. */
    uint32_t bad_word;      /* First incorrect word and its expected value. */
    uint32_t bad_next;
    uint32_t other;         /* Packets that do not fit in lens[]. */
    len_count_t lens[MAX_LENS];
} check_t;

static double
now(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* Reads the total and idle time of the CPU from /proc/stat. */
static void
cpu_times(unsigned long long *total, unsigned long long *idle)
{
    unsigned long long v[8] = { 0 };
    FILE *f = fopen("/proc/stat", "r");
    int i;

    *total = 0;
    *idle = 0;
    if (!f)
    {
        return;
    }
    if (fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1],
        &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) == 8)
    {
        for (i = 0; i < 8; i++)
        {
            *total += v[i];
        }
        *idle = v[3] + v[4];
    }
    fclose(f);
}

/* Adds one complete packet to the table of lengths. */
static void
count_packet(check_t *c, uint32_t words)
{
    int i;

    for (i = 0; i < MAX_LENS; i++)
    {
        if (c->lens[i].packets == 0)
        {
            c->lens[i].words = words;
        }
        if (c->lens[i].words == words)
        {
            c->lens[i].packets++;
            return;
        }
    }
    c->other++;
}

/* Checks the words of one read. After an error, waits for the next word 0. */
static void
check_words(check_t *c, const uint32_t *w, size_t num)
{
    uint32_t next = c->next;
    size_t i;

    for (i = 0; i < num; i++)
    {
        if (c->synced && (w[i] == next) && (next != 0))
        {
            next++;
            continue;
        }
        if (w[i] == 0)
        {
            if (c->synced && (next != 0))
            {
                count_packet(c, next);
            }
            c->synced = true;
            next = 1;
            continue;
        }
        if (c->synced)
        {
            if (c->errors++ == 0)
            {
                c->bad_word = w[i];
                c->bad_next = next;
            }
            c->synced = false;
        }
    }
    c->next = next;
}

static void
usage(const char *name)
{
    fprintf(stderr,
        "Usage: %s [-c] [-t seconds] [-i seconds] [device]\n"
        "  -c  Check each word. The default only reads the data.\n"
        "  -t  Time of the test. Default 10.\n"
        "  -i  Time between two reports. Default 5.\n"
        "  The default device is /dev/amp_pipe0.\n", name);
}

int
main(int argc, char **argv)
{
    static uint32_t buf[BUF_BYTES / sizeof(uint32_t)];
    static check_t c;
    const char *dev = "/dev/amp_pipe0";
    unsigned long long tot0, idle0, tot1, idle1;
    uint64_t bytes = 0, total = 0;
    uint32_t reads = 0;
    double t_test = 10, t_rep = 5, start, last, t;
    bool check = false, fail = false;
    int fd, opt, i;

    while ((opt = getopt(argc, argv, "ct:i:h")) != -1)
    {
        switch (opt)
        {
        case 'c': check = true; break;
        case 't': t_test = atof(optarg); break;
        case 'i': t_rep = atof(optarg); break;
        default:  usage(argv[0]); return 2;
        }
    }
    if (optind < argc)
    {
        dev = argv[optind];
    }

    fd = open(dev, O_RDONLY);
    if (fd < 0)
    {
        fprintf(stderr, "%s: %s\n", dev, strerror(errno));
        return 2;
    }

    cpu_times(&tot0, &idle0);
    start = last = now();
    for (;;)
    {
        struct pollfd p = { .fd = fd, .events = POLLIN };
        ssize_t n;

        /* Poll only for the time limit. A read alone could wait forever. */
        if (poll(&p, 1, 1000) == 0)
        {
            n = 0;
            if (now() - start < t_test)
            {
                printf("No data for 1 s.\n");
                fail = true;
                continue;
            }
        }
        else
        {
            n = read(fd, buf, sizeof(buf));
            if (n < 0)
            {
                fprintf(stderr, "read: %s\n", strerror(errno));
                fail = true;
                break;
            }
            if (n == 0)
            {
                printf("End of the stream.\n");
            }
            if (n % sizeof(uint32_t) != 0)
            {
                fprintf(stderr, "Incomplete word: %zd bytes.\n", n);
                fail = true;
                break;
            }
            if (check)
            {
                check_words(&c, buf, n / sizeof(uint32_t));
            }
            bytes += n;
            total += n;
            reads++;
        }

        t = now();
        if ((t - last >= t_rep) || (t - start >= t_test) || (n == 0))
        {
            cpu_times(&tot1, &idle1);
            printf("%6.1f MB/s, %u bytes for each read, CPU0 load %.0f%%\n",
                bytes / (t - last) / 1e6,
                reads ? (uint32_t)(bytes / reads) : 0,
                (tot1 > tot0) ?
                    100.0 - 100.0 * (idle1 - idle0) / (tot1 - tot0) : 0.0);
            fflush(stdout);
            bytes = 0;
            reads = 0;
            tot0 = tot1;
            idle0 = idle1;
            last = t;
        }
        if ((t - start >= t_test) || (n == 0))
        {
            break;
        }
    }
    close(fd);

    if (total == 0)
    {
        fail = true;
    }
    if (check)
    {
        for (i = 0; (i < MAX_LENS) && (c.lens[i].packets != 0); i++)
        {
            printf("%6u words: %u packets\n", c.lens[i].words,
                c.lens[i].packets);
        }
        if (c.other != 0)
        {
            printf("Other lengths: %u packets\n", c.other);
        }
        if (c.errors != 0)
        {
            printf("Data errors: %u. First: 0x%08x, expected 0x%08x\n",
                c.errors, c.bad_word, c.bad_next);
            fail = true;
        }
        if (c.lens[0].packets == 0)
        {
            fail = true;
        }
    }
    printf("%s: %.1f MB in %.1f s\n", fail ? "FAIL" : "PASS", total / 1e6,
        now() - start);
    return fail ? 1 : 0;
}
