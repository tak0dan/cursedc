extern I64 CAdd(I64 a,I64 b);
extern I64 CFactPlus(I64 n);
I64 Fact(I64 n)
{
  if (n<2)
    return 1;
  return n*Fact(n-1);
}
U0 Show(I64 n=5)
{
  "HolyC sees C: add=%d factplus=%d\n",CAdd(40,2),CFactPlus(n);
}
"game init\n";
