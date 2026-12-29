int main(void){ int a[4]; int *p = a; return p[1] + *(p + 1) + sizeof(a) + sizeof(int) + sizeof a[0]; }
