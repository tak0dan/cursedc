//translated by cursedc from C
#define N 10
#define GREETING "hi"
class point
{
  I32 x;
  I32 y;
};
static I32 fib(I32 n)
{
  if ((n < 2))
    return n;
  return (fib((n - 1)) + fib((n - 2)));
}
static U32 rotr(U32 x, I32 n)
{
  return ((x >> n) | (((x << (32 - n)))&0xffffffff));
}
static I32 sum_to(I32 n)
{
  I32 i;
  I32 s = 0;
  i = 1;
  for (;(i <= n);(i++))
  {
    if (((i % 2) == 0))
      goto cursed_cont1;
    (s += i);
    cursed_cont1:;
  }
  return s;
}
static U0 swap(I32 *a, I32 *b)
{
  I32 t = (*a);
  ((*a) = (*b));
  ((*b) = t);
}
I64 CMain()
{
  I32 arr[10];
  point p;
  U8 buf[32];
  I32 i;
  I32 j;
  U8 b = 250;
  (i = 0);
  for (;(i < N);(i++))
    (arr[i] = (i * i));
  "fib(%d)=%d sum=%d\n",N,fib(N),sum_to(N);
  "rotr %x\n",rotr(0x12345678, 8);
  (p.x = 3);
  (p.y = 4);
  "point %d,%d dist2=%d\n",p.x,p.y,((p.x * p.x) + (p.y * p.y));
  (i = 1);
  (j = 2);
  swap((&i), (&j));
  "swap %d %d\n",i,j;
  (b += 10);
  "wrap %d\n",b;
  StrPrint(buf, "%s-%03d", GREETING, 7);
  "%s len=%d\n",buf,(((((StrLen(buf))&0xffffffff)^0x80000000)-0x80000000));
  F64 d = 1.5;
  (d = ((d * 4) + 0.25));
  "d=%f\n",d;
  (j = 0);
  while (1)
  {
    if (((++j) > 5))
      break;
  }
  do
  {
    (j--);
  }
  while ((j > 3));
  switch (j)
  {
    case 3:
      "three\n";
      break;
    default:
      "other\n";
  }
  "%d %d\n",arr[(N - 1)],j;
  '' 'Z';
  '' '\n';
  return 0;
}
CMain;
