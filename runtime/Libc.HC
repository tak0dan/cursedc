//Libc.HC: a small C library subset for TempleOS (HolyC), so source translated from C finds the names it expects.
//SPDX-License-Identifier: LGPL-3.0-or-later (public-domain-compatible use: link it into any program).  Part of CursedC.
//Everything is a thin call into the TempleOS API.  No files, no sockets, no locale, no floating-point printf flags.
//snprintf/sprintf take C format strings: the C length modifiers (h hh l ll z j t) are removed, because %d is 64 bit in HolyC.

U8 *LibcFmt(U8 *fmt)
{//C format -> HolyC format (MAlloced)
  U8 *r=MAlloc(StrLen(fmt)+1),*d=r;
  Bool inconv=FALSE;
  while (*fmt) {
    if (inconv) {
      if (*fmt=='h' || *fmt=='l' || *fmt=='z' || *fmt=='j' || *fmt=='t')
        fmt++;
      else {
        if ((*fmt>='a' && *fmt<='z') || (*fmt>='A' && *fmt<='Z') || *fmt=='%')
          inconv=FALSE;
        *d++=*fmt++;
      }
    } else {
      if (*fmt=='%')
        inconv=TRUE;
      *d++=*fmt++;
    }
  }
  *d=0;
  return r;
}

I64 snprintf(U8 *buf,I64 n,U8 *fmt,...)
{
  U8 *f=LibcFmt(fmt),*b=StrPrintJoin(NULL,f,argc,argv);
  I64 len=StrLen(b);
  if (n>0) {
    if (len<n)
      MemCpy(buf,b,len+1);
    else {
      MemCpy(buf,b,n-1);
      buf[n-1]=0;
    }
  }
  Free(f);
  Free(b);
  return len;
}

I64 sprintf(U8 *buf,U8 *fmt,...)
{
  U8 *f=LibcFmt(fmt),*b=StrPrintJoin(NULL,f,argc,argv);
  I64 len=StrLen(b);
  MemCpy(buf,b,len+1);
  Free(f);
  Free(b);
  return len;
}

U8 *memcpy(U8 *d,U8 *s,I64 n)
{
  MemCpy(d,s,n);
  return d;
}

U8 *memset(U8 *d,I64 c,I64 n)
{
  MemSet(d,c,n);
  return d;
}

I64 memcmp(U8 *a,U8 *b,I64 n)
{
  I64 i;
  for (i=0;i<n;i++)
    if (a[i]!=b[i])
      return a[i]-b[i];
  return 0;
}

I64 strlen(U8 *s)
{
  return StrLen(s);
}

I64 strcmp(U8 *a,U8 *b)
{
  while (*a && *a==*b) {
    a++;
    b++;
  }
  return *a-*b;
}

I64 strncmp(U8 *a,U8 *b,I64 n)
{
  I64 i;
  for (i=0;i<n;i++) {
    if (a[i]!=b[i])
      return a[i]-b[i];
    if (!a[i])
      return 0;
  }
  return 0;
}

U8 *strcpy(U8 *d,U8 *s)
{
  StrCpy(d,s);
  return d;
}

U8 *strcat(U8 *d,U8 *s)
{
  StrCpy(d+StrLen(d),s);
  return d;
}

U8 *strchr(U8 *s,I64 c)
{
  while (*s) {
    if (*s==c)
      return s;
    s++;
  }
  if (c==0)
    return s;
  return NULL;
}

I64 atoi(U8 *s)
{
  I64 sign=1,v=0;
  while (*s==' ')
    s++;
  if (*s=='-') {
    sign=-1;
    s++;
  } else if (*s=='+')
    s++;
  while (*s>='0' && *s<='9') {
    v=v*10+(*s-'0');
    s++;
  }
  return sign*v;
}

U8 *malloc(I64 n)
{
  return MAlloc(n);
}

U8 *calloc(I64 n,I64 size)
{
  return CAlloc(n*size);
}

U0 free(U8 *p)
{
  Free(p);
}

I64 putchar(I64 c)
{
  '' c;
  return c;
}

I64 puts(U8 *s)
{
  "%s\n",s;
  return 1;
}
