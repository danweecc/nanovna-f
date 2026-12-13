/* Newlib-nano __cvt calls _dtoa_r in modes 2 (significant digits) and
 * 3 (fixed decimals). Keep printf's field, exponent, sign and special-value
 * handling. Expand the finite binary significand exactly, then round once.
 * Binary64 needs at most 767 significant decimal digits (5^1074 * 2^53).
 * Each application task owns its result until printf finishes padding it. */
extern osThreadId TaskCmdHandle;
char *__wrap__dtoa_r(struct _reent *r,double x,int mode,int precision,
                     int *point,int *sign,char **end)
{
  (void)r;
  static char digits[2][400];
  char *buf=digits[osThreadGetId()==TaskCmdHandle];
  char *last=buf+400, *p=last;
  union {double d; uint64_t u;} bits={x};
  *sign=bits.u>>63;
  int e=(bits.u>>52)&2047;
  uint64_t n=bits.u&((1ULL<<52)-1);
  if(e)n|=1ULL<<52;
  else e=1;
  e-=1075;
  if(!n)goto zero;
  while(!(n&1)){n>>=1;e++;}
  while(n){
    *--p=n%100;
    n/=100;
  }
  int scale=e<0?e:0;
  /* Multiply decimal digits in batches, bounded to fit a 32-bit carry. */
  while(e){
    unsigned factor=1,carry=0;
    while(e && factor<=8000000u){
      if(e<0){factor*=5;e++;}
      else{factor*=2;e--;}
    }
    for(char *q=last;q>p;){
      unsigned v=*--q*factor+carry;
      *q=v%100;
      carry=v/100;
    }
    while(carry){*--p=carry%100;carry/=100;}
  }
  /* Base 100 halves workspace. Expand from the left, keeping a sticky
   * bit for rounding. More than 320 digits means a fractional input:
   * at most 16 integer digits and our printf formats use <=7 decimals. */
  *point=2*(last-p)+scale-(*p<10);
  int sticky=0;
  while(last-p>160)sticky|=*--last;
  char *out=buf;
  while(p<last){
    unsigned pair=*p++;
    if(out!=buf || pair>=10)*out++='0'+pair/10;
    *out++='0'+pair%10;
  }
  last=out;p=buf;
  int keep=precision+(mode==3?*point:0);
  if(keep<0)goto zero;
  if(keep<last-p){
    char *q=p+keep;
    int up=*q>'5';
    if(*q=='5'){
      up=sticky || (keep && (q[-1]&1));
      for(char *t=q+1;t<last;t++)if(*t!='0')up=1;
    }
    last=q;
    if(up){
      while(last>p && last[-1]=='9')last--;
      if(last==p){*p='1';last=p+1;(*point)++;}
      else last[-1]++;
    }else if(!keep)goto zero;
  }
  while(last>p+1 && last[-1]=='0')last--;
  goto done;
zero:
  *point=1;
  p=buf;last=p+1;
  *p='0';
done:
  *last=0;
  *end=last;
  return p;
}
