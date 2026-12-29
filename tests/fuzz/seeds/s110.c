int main(void){ int a = 1; int a2 = a; { int a = 3; a2 = a; } return a2; }
