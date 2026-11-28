#include <stdint.h>
#include <stddef.h>
static volatile uint32_t *const uart = (volatile uint32_t *)0x40015000;
void _uart(const char *s){ while(*s) *uart = (uint32_t)*s++; }
void _exit(void){ asm volatile("bkpt"); for(;;); }
long long __udivdi3(long long, long long);
int __attribute__((noinline)) f2(int a, int b){ int s=a*7+b; s^=0x5a5a; s+=__udivdi3(((long long)a<<32)|b, 7); return s&0x7fffffff; }
int __attribute__((noinline)) f1(int a){ return f2(a,a+3)+1; }
static const char hx[]="0123456789abcdef";
void p4_main(void){
  int v = f1(5);
  char b[16]; int i=12; b[i]=0;
  do { b[--i]=hx[v&15]; v>>=4; } while(v);
  b[--i]='x'; b[--i]='0';
  _uart("p4="); _uart(&b[i]); _uart(" expect=");
  int e=5*7+8; e^=0x5a5a; e+= (int)((((long long)5<<32)|8)/7);
  v=e&0x7fffffff; i=12; b[i]=0;
  do { b[--i]=hx[v&15]; v>>=4; } while(v);
  b[--i]='x'; b[--i]='0';
  _uart(&b[i]); _uart("\n"); _exit();
}
