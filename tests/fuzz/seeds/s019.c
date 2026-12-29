int main(void){ int i=0; while (i<5) { i++; switch (i) { case 1: continue; case 2: break; default: i+=2; } } return i; }
