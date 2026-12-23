//Exercises Libc.HC; expected output in LibcTest.out
U0 LibcTestMain()
{
  U8 buf[64],big[16];
  I64 n;
  memset(buf,0,sizeof(buf));
  memcpy(buf,"hello",6);
  TPrint("len %d cmp %d %d\n",strlen(buf),strcmp(buf,"hello"),strcmp("abc","abd")<0);
  n=snprintf(buf,sizeof(buf),"%s-%05d-%x %lld",buf,42,255,123456789012);
  TPrint("%s n=%d\n",buf,n);
  n=snprintf(big,6,"%s","truncated");
  TPrint("%s n=%d\n",big,n);
  strcpy(buf,"ab");
  strcat(buf,"cd");
  TPrint("%s %d %d\n",buf,atoi("  -17x"),memcmp("abc","abd",3)<0);
  TPrint("%d %d\n",strchr(buf,'c')-buf,strchr(buf,'z')==NULL);
  U8 *p=malloc(8);
  memset(p,'q',7);
  p[7]=0;
  TPrint("%s\n",p);
  free(p);
}
LibcTestMain;
//Facts about the real compiler that CursedC's translator relies on (operator precedence table, %x case):
U0 FactsMain()
{
  TPrint("prec %d %d %d %d %d\n",1+2<<3,6&3==2,5-1>>1,1|2^3,2<3<4);
  TPrint("hex %x %X %08x\n",255,255,48879);
  TPrint("xor %d %d\n",5^^0,0^^0);
}
FactsMain;
