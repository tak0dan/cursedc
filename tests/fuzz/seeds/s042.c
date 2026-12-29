int main(void){ int n = 3; void *p = malloc(n); void *q = calloc(n, 2); memset(p, 0, n); memcpy(p, q, n); free(p); free(q); return strcmp("a","b"); }
