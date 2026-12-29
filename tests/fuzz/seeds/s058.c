union u { int i; char c[4]; }; int main(void){ union u v; v.i = 1; return v.c[0]; }
