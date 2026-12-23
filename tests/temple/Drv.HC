//Test driver: TPrint writes to the screen and to COM1, so the host can compare the output with a file.
U0 TPrint(U8 *fmt,...)
{
  U8 *b=StrPrintJoin(NULL,fmt,argc,argv),*p=b;
  while (*p) {
    OutU8(0x3F8,*p);
    p++;
  }
  "%s",b;
  Free(b);
}
