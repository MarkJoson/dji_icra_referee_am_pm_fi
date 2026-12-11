#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "fi/fi_seq.h"

static int failures;

static void check(int cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        ++failures;
    }
}

int main(void)
{
    fi_seq_table_t seq;

    uint16_t number;
    fi_seq_init(&seq);
    check(fi_seq_take(&seq, 1, 0, &number) && number == 0, "MC first");
    check(fi_seq_take(&seq, 1, 1, &number) && number == 1, "MC attributes share sequence");
    check(fi_seq_take(&seq, 0xff, 0xff, &number) && number == 2, "broadcast shares MC context");
    check(fi_seq_take(&seq, 0x80, 0, &number) && number == 0, "route base one");
    check(fi_seq_take(&seq, 0x0f, 1, &number) && number == 1, "same physical context");
    check(fi_seq_take(&seq, 0x81, 0, &number) && number == 3, "route base two");

    check(!fi_seq_take(&seq, 2, 0, &number), "unmapped peer has no context");
    printf("fi_seq: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
