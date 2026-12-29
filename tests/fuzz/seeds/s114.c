struct s { int a[3]; char name[8]; }; int main(void){ struct s v; v.a[1] = 2; v.name[0] = 'a'; return v.a[1]; }
