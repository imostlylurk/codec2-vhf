#include <stdint.h>
#include <stddef.h>
static volatile uint32_t *const uart = (volatile uint32_t *)0x40015000;
void _uart(const char *s){ while(*s) *uart = (uint32_t)*s++; }
void _exit(void){ asm volatile("bkpt"); for(;;); }
int __attribute__((noinline)) g(int a, int b){ int s=a*7+b; s^=0x5a5a; s+=b*3; return s&0x7fffffff; }
int __attribute__((noinline)) f(int a){ return g(a,a+3)+1; }
static const char hx[]="0123456789abcdef";
void p5_main(void){
  int v = f(5); char b[16]; int i=12; b[i]=0;
  do { b[--i]=hx[v&15]; v>>=4; } while(v);
  b[--i]='x'; b[--i]='0';
  _uart("p5="); _uart(&b[i]); _uart("\n"); _exit();
}
