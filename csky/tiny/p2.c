#include <stdint.h>
static volatile uint32_t *const uart = (volatile uint32_t *)0x40015000;
void _uart(const char *s){ while(*s) *uart = (uint32_t)*s++; }
void _exit(void){ asm volatile("bkpt"); for(;;); }
uint32_t d_u(uint32_t a,uint32_t b){ return a/b; }
int lz(uint32_t a){ return __builtin_clz(a); }
uint64_t m64(uint32_t a,uint32_t b){ return (uint64_t)a*b; }   /* __muldi3 */
void p2_main(void){
  volatile uint32_t x=7;
  _uart("div="); _uart(d_u(100,x)? "ok ":"bad ");
  _uart("clz="); _uart(lz(1)==31 ? "ok ":"bad ");
  _uart("muldi="); _uart(m64(0x10000u,0x10001u)==0x100010000ull ? "ok ":"bad ");
  _uart("\n"); _exit();
}
