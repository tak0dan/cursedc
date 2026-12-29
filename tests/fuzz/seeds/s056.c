struct a { int x; }; struct b { struct a in; int y; }; int main(void){ struct b v; v.in.x = 1; v.y = 2; return v.in.x + v.y; }
