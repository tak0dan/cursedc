class Vec
{
  I64 x;
  I64 y;
};
union Word
{
  I64 all;
  U8 b[8];
};
I64 Scale(I64 v,I64 k=3,I64 off=1)
{
  return v*k+off;
}
U0 Hello()
{
  "hello from Hello\n";
}
U0 Bump(Vec *v,I64 d=1)
{
  v.x+=d;
  v->y+=2*d;
}
I64 Fact(I64 n)
{
  if (n<2)
    return 1;
  return n*Fact(n-1);
}
Vec v;
Word w;
I64 i,sum=0;
v.x=1;
v.y=2;
Bump(&v);
Bump(&v,10);
"%d %d\n",v.x,v.y;
Hello;
"%d %d %d\n",Scale(5),Scale(5,2),Scale(5,2,0);
w.all=0x0807060504030201;
"%d %d\n",w.b[0],w.b[7];
for (i=1;i<=5;i++)
  sum+=Fact(i);
"sum %d, hex %X, pad %05d, str %s, char %c\n",sum,255,42,"ok",'Z';
"dollar $$ sign\n";
'A';
"\n";
U8 *p=MAlloc(4);
StrPrint(p,"%d",12345);
"%s %d\n",p,StrLen(p);
Free(p);
"%d\n",sizeof(Vec);
"%d\n",-7/2;
"%d\n",(3.5*2)(I64);
U0 Thrower(I64 n)
{
  if (n>1)
    throw('X');
  "no throw %d\n",n;
}
try {
  Thrower(1);
  Thrower(2);
  "unreached\n";
} catch {
  "caught\n";
}
