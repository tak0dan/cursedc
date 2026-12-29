int main(void){ int a = 1; { int a = 2; char c = 'x'; } { char a = 'y'; } return a; }
