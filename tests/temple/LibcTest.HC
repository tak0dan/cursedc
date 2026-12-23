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
