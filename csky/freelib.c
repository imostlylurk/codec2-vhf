#include <stddef.h>
#include <stdint.h>
void *memset(void *d, int c, size_t n){ unsigned char *p=d; while(n--) *p++=(unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n){ unsigned char *dp=d; const unsigned char *sp=s; while(n--) *dp++=*sp++; return d; }
void *memmove(void *d, const void *s, size_t n){ unsigned char *dp=d; const unsigned char *sp=s;
    if (dp<sp){ while(n--) *dp++=*sp++; } else { dp+=n; sp+=n; while(n--) *--dp=*--sp; } return d; }
int memcmp(const void *a, const void *b, size_t n){ const unsigned char *x=a,*y=b;
    for(size_t i=0;i<n;i++){ if(x[i]!=y[i]) return (int)x[i]-(int)y[i]; } return 0; }
