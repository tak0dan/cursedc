int main(void){ int a = 1; int *p = &a, **pp = &p; return **pp; }
