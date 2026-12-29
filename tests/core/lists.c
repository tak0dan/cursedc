/* CursedC-core sample: valid C11, valid C++17, translatable to HolyC. Linked list, sieve, CRC-32, string helpers. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIMIT 100
#define SEED 0xFFFFFFFF

struct node {
    int value;
    struct node *next;
};

enum { RED, GREEN, BLUE };

static struct node *push(struct node *head, int v)
{
    struct node *n = (struct node *)malloc(sizeof(struct node));
    n->value = v;
    n->next = head;
    return n;
}

static int count_primes(int limit)
{
    char sieve[LIMIT + 1];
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

static unsigned int crc32_of(const unsigned char *data, int len)
{
    unsigned int crc = SEED;
    int i, k;
    for (i = 0; i < len; i++) {
        crc ^= data[i];
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static int word_len(const char *s)
{
    int n = 0;
    while (s[n] && s[n] != ' ')
        n++;
    return n;
}

int main(void)
{
    struct node *l = 0, *p;
    int i, total = 0, color = BLUE;
    for (i = 1; i <= 5; i++)
        l = push(l, i * 10);
    for (p = l; p; p = p->next)
        total += p->value;
    printf("total %d primes %d color %d\n", total, count_primes(LIMIT), color);
    printf("crc %x\n", crc32_of((const unsigned char *)"123456789", 9));
    printf("word %d %d\n", word_len("hello world"), strncmp("abc", "abd", 2));
    switch (total % 3) {
    case 0: puts("zero"); break;
    case 1: puts("one"); break;
    default: puts("two"); break;
    }
    while (l) {
        p = l->next;
        free(l);
        l = p;
    }
    return 0;
}
