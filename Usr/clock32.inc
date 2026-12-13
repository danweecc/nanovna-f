/* HW3.2 stock 1.0.5 stores binary year/month/day in DR2..4.
 * CNT is seconds from midnight on that date. Never reset the backup
 * domain, or write it during startup, display or file operations. */
#include "clock32.h"
#define CLOCK_MARK 0x32f2
static unsigned month_days(unsigned y,unsigned m)
{
  static const unsigned char lengths[]={31,28,31,30,31,30,31,31,30,31,30,31};
  return lengths[m-1]+(m==2 && y%4==0);
}
int clock32_valid(unsigned date,unsigned time)
{
  unsigned y=date/10000,m=date/100%100,d=date%100;
  return y>=2000 && y<=2099 && m && m<=12 && d && d<=month_days(y,m)
    && time<240000 && time/100%100<60 && time%100<60;
}
int clock32_read(clock32_t *v)
{
  v->date=v->time=0;
  if(!(RCC->BDCR&RCC_BDCR_RTCEN) || !(RTC->CRL&RTC_CRL_RSF) ||
     (RTC->CRL&(RTC_CRL_OWF|RTC_CRL_CNF)) || BKP->DR1!=CLOCK_MARK)return 0;
  unsigned y=BKP->DR2+2000,m=BKP->DR3,d=BKP->DR4;
  if(y>2099 || !m || m>12 || !d || d>month_days(y,m))return 0;
  unsigned hi=RTC->CNTH,t=RTC->CNTL;
  if(hi!=RTC->CNTH || BKP->DR1!=CLOCK_MARK)return 0;
  t|=hi<<16;
  d+=t/86400;
  while(d>month_days(y,m)){
    d-=month_days(y,m);
    if(++m>12){m=1;if(++y>2099)return 0;}
  }
  v->date=y*10000+m*100+d;
  v->time=t/3600%24*10000+t/60%60*100+t%60;
  return 1;
}
#ifndef NANOVNA_CAL_STORAGE_READONLY
static int clock_wait(unsigned mask)
{
  unsigned start=HAL_GetTick();
  while(!(RTC->CRL&mask))if(HAL_GetTick()-start>100)return 0;
  return 1;
}
#endif
int clock32_set(unsigned date,unsigned time)
{
#ifdef NANOVNA_CAL_STORAGE_READONLY
  return 0;
#else
  if(!clock32_valid(date,time))return 0;
  unsigned src=RCC->BDCR&RCC_BDCR_RTCSEL;
  if(src && src!=RCC_BDCR_RTCSEL_0)return 0;
  unsigned prev=PWR->CR&PWR_CR_DBP;
  PWR->CR|=PWR_CR_DBP;
  int ok=0;
  RCC->BDCR|=RCC_BDCR_LSEON;
  unsigned start=HAL_GetTick();
  while(!(RCC->BDCR&RCC_BDCR_LSERDY))if(HAL_GetTick()-start>2000)goto done;
  RCC->BDCR|=RCC_BDCR_RTCSEL_0|RCC_BDCR_RTCEN;
  if(!clock_wait(RTC_CRL_RSF)||!clock_wait(RTC_CRL_RTOFF))goto done;
  BKP->DR1=0;
  RTC->CRL|=RTC_CRL_CNF;
  RTC->PRLH=0;RTC->PRLL=32767;
  unsigned t=time/10000*3600+time/100%100*60+time%100;
  RTC->CNTH=t>>16;RTC->CNTL=t&65535;
  RTC->CRL&=~(RTC_CRL_CNF|RTC_CRL_OWF);
  if(!clock_wait(RTC_CRL_RTOFF))goto done;
  BKP->DR2=date/10000-2000;
  BKP->DR3=date/100%100;
  BKP->DR4=date%100;
  BKP->DR1=CLOCK_MARK;
  clock32_t verify;
  ok=clock32_read(&verify) && verify.date==date && verify.time==time;
done:
  if(!prev)PWR->CR&=~PWR_CR_DBP;
  return ok;
#endif
}
