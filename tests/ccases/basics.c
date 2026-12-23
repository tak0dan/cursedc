#include <stdio.h>
#include <string.h>
#include <stdint.h>
#define N 10
#define GREETING "hi"

struct point { int x; int y; };

static int fib(int n)
{
    if (n < 2)
        return n;
    return fib(n - 1) + fib(n - 2);
}

static uint32_t rotr(uint32_t x, int n)
{
    return (x >> n) | (x << (32 - n));
}

static int sum_to(int n)
{
    int s = 0;
    for (int i = 1; i <= n; i++) {
        if (i % 2 == 0)
            continue;
        s += i;
    }
    return s;
}

static void swap(int *a, int *b)
{
    int t = *a;
    *a = *b;
    *b = t;
}

int main(void)
{
    int arr[N];
    struct point p;
    char buf[32];
    int i, j;
    uint8_t b = 250;
    for (i = 0; i < N; i++)
        arr[i] = i * i;
    printf("fib(%d)=%d sum=%d\n", N, fib(N), sum_to(N));
    printf("rotr %x\n", rotr(0x12345678u, 8));
    p.x = 3; p.y = 4;
    printf("point %d,%d dist2=%d\n", p.x, p.y, p.x * p.x + p.y * p.y);
    i = 1; j = 2;
    swap(&i, &j);
    printf("swap %d %d\n", i, j);
    b += 10;
    printf("wrap %d\n", b);
    sprintf(buf, "%s-%03d", GREETING, 7);
    printf("%s len=%d\n", buf, (int)strlen(buf));
    double d = 1.5;
    d = d * 4 + 0.25;
    printf("d=%f\n", d);
    j = 0;
    while (1) { if (++j > 5) break; }
    do { j--; } while (j > 3);
    switch (j) { case 3: printf("three\n"); break; default: printf("other\n"); }
    printf("%d %d\n", arr[N - 1], j);
    putchar('Z'); putchar('\n');
    return 0;
}
