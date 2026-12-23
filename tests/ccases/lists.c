#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct node { int value; struct node *next; };

static struct node *push(struct node *head, int v)
{
    struct node *n = malloc(sizeof(struct node));
    n->value = v;
    n->next = head;
    return n;
}

static int count_primes(int limit)
{
    char sieve[200];
    int i, j, c = 0;
    memset(sieve, 0, sizeof(sieve));
    for (i = 2; i < limit; i++) {
        if (sieve[i])
            continue;
        c++;
        for (j = i * 2; j < limit; j += i)
            sieve[j] = 1;
    }
    return c;
}

static unsigned int crc32(const unsigned char *data, int len)
{
    unsigned int crc = 0xFFFFFFFFu;
    int i, k;
    for (i = 0; i < len; i++) {
        crc ^= data[i];
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static int str_rev_cmp(const char *a, const char *b)
{
    char t[16];
    int n = (int)strlen(a), i;
    for (i = 0; i < n; i++)
        t[i] = a[n - 1 - i];
    t[n] = 0;
    return strcmp(t, b);
}

int main(void)
{
    struct node *l = 0, *p;
    int i, total = 0;
    long big = 1L << 40;
    for (i = 1; i <= 5; i++)
        l = push(l, i * 10);
    for (p = l; p; p = p->next)
        total += p->value;
    printf("total %d primes %d\n", total, count_primes(100));
    printf("crc %x\n", crc32((const unsigned char *)"123456789", 9));
    printf("rev %d %d\n", str_rev_cmp("abc", "cba"), str_rev_cmp("abc", "abc") != 0);
    printf("big %d\n", (int)(big >> 38));
    while (l) { p = l->next; free(l); l = p; }
    return 0;
}
