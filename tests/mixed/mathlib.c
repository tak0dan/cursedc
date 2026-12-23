#include "cursed.h"
I64 CAdd(I64 a, I64 b) { return a + b; }
I64 Fact(I64 n); /* defined in HolyC */
I64 CFactPlus(I64 n) { return Fact(n) + CAdd(1, 1); }
