#include <stdint.h>
#include <stddef.h>
static volatile uint32_t *const uart = (volatile uint32_t *)0x40015000;
void _uart(const char *s){ while(*s) *uart = (uint32_t)*s++; }
void _exit(void){ asm volatile("bkpt"); for(;;); }
void *my_memset(void *d, int c, size_t n){ unsigned char *p=d; while(n--) *p++=(unsigned char)c; return d; }
static uint32_t buf[64];
void p3_main(void){
  my_memset(buf, 0xAA, sizeof buf);
  _uart(buf[63]==0xAAAAAAAAu ? "memset-ok\n" : "memset-bad\n");
  _uart("\n"); _exit();
}
