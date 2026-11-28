#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include <glib.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
#define RING 1024
static uint64_t ring[RING]; static unsigned rng,rc,mainn;
static void m(unsigned c,void*u){
    mainn++;
    if(mainn!=2) return;
    char b[64]; snprintf(b,sizeof b,"RING@2ndMAIN (%u):\n",rc); qemu_plugin_outs(b);
    unsigned start = rc<RING?0:rng, lim = rc<RING?rc:RING;
    for(unsigned i=0;i<lim;i++){ snprintf(b,sizeof b,"%08" PRIx64 "\n",ring[(start+i)%RING]); qemu_plugin_outs(b);}
}
static void tbe(unsigned c,void*u){ ring[rng]=(uint64_t)(uintptr_t)u; rng=(rng+1)%RING; if(rc<RING)rc++; }
static void tt(struct qemu_plugin_tb *tb,void*ud){ uint64_t v=qemu_plugin_tb_vaddr(tb);
    qemu_plugin_register_vcpu_tb_exec_cb(tb,tbe,QEMU_PLUGIN_CB_NO_REGS,(void*)(uintptr_t)v);
    if(v==0x42e0) qemu_plugin_register_vcpu_tb_exec_cb(tb,m,QEMU_PLUGIN_CB_NO_REGS,NULL);}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,const qemu_info_t*i,int a,char**v){
    qemu_plugin_register_vcpu_tb_trans_cb(id,tt,NULL); return 0;}
