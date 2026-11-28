#include <stdint.h>
static volatile uint32_t *const uart = (volatile uint32_t *)0x40015000;
void _uart(const char *s){ while(*s) *uart = (uint32_t)*s++; }
void _exit(void){ asm volatile("bkpt"); for(;;); }
void tiny_main(void){ _uart("HELLO-CSKY\n"); _exit(); }
