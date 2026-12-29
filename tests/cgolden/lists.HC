//translated by cursedc from C
class node
{
  I32 value;
  node *next;
};
static node * push(node *head, I32 v)
{
  node *n = MAlloc(sizeof(node));
  (n->value = v);
  (n->next = head);
  return n;
}
static I32 count_primes(I32 limit)
{
  U8 sieve[200];
  I32 i;
  I32 j;
  I32 c = 0;
  MemSet(sieve, 0, sizeof(sieve));
  (i = 2);
  for (;(i < limit);(i++))
  {
    if (sieve[i])
      goto cursed_cont1;
    (c++);
    (j = (i * 2));
    for (;(j < limit);(j += i))
      (sieve[j] = 1);
    cursed_cont1:;
  }
  return c;
}
static U32 crc32(U8 *data, I32 len)
{
  U32 crc = 0xFFFFFFFF;
  I32 i;
  I32 k;
  (i = 0);
  for (;(i < len);(i++))
  {
    (crc ^= data[i]);
    (k = 0);
    for (;(k < 8);(k++))
      (crc = ((crc >> 1) ^ (0xEDB88320 & (((0 - (crc & 1)))&0xffffffff))));
  }
  return (((~crc))&0xffffffff);
}
static I32 str_rev_cmp(U8 *a, U8 *b)
{
  U8 t[16];
  I32 n = (((((StrLen(a))&0xffffffff)^0x80000000)-0x80000000));
  I32 i;
  (i = 0);
  for (;(i < n);(i++))
    (t[i] = a[((n - 1) - i)]);
  (t[n] = 0);
  return StrCmp(t, b);
}
I64 CMain()
{
  node *l = 0;
  node *p;
  I32 i;
  I32 total = 0;
  I64 big = (1 << 40);
  (i = 1);
  for (;(i <= 5);(i++))
    (l = push(l, (i * 10)));
  (p = l);
  for (;p;(p = p->next))
    (total += p->value);
  "total %d primes %d\n",total,count_primes(100);
  "crc %x\n",crc32(("123456789")(U8 *), 9);
  "rev %d %d\n",str_rev_cmp("abc", "cba"),(str_rev_cmp("abc", "abc") != 0);
  "big %d\n",((((((big >> 38))&0xffffffff)^0x80000000)-0x80000000));
  while (l)
  {
    (p = l->next);
    Free(l);
    (l = p);
  }
  return 0;
}
CMain;
