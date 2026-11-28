#include <stdio.h>
#include <string.h>
#include <inttypes.h>
#include <glib.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static GArray *regs; static int n;
static uint64_t rd(unsigned i){
    if(!regs) regs=qemu_plugin_get_registers();
    qemu_plugin_reg_descriptor *d=&g_array_index(regs,qemu_plugin_reg_descriptor,i);
    GByteArray *v=g_byte_array_new(); qemu_plugin_read_register(d->handle,v);
    uint64_t val=0; memcpy(&val,v->data,v->len<8?v->len:8); g_byte_array_free(v,TRUE); return val;
}
static void h(unsigned c,void*u){
    if(n>10)return; n++;
    char b[160];
    snprintf(b,sizeof b,"%s sp=0x%llx r15=0x%llx mem[sp]=0x%llx mem[sp+4]=0x%llx\n",
        (const char*)u,(unsigned long long)rd(14),(unsigned long long)rd(15),
        (unsigned long long)rd(0),0ULL);
    qemu_plugin_outs(b);
}
static void tt(struct qemu_plugin_tb *tb,void*ud){ uint64_t v=qemu_plugin_tb_vaddr(tb);
    if(v==0x38) qemu_plugin_register_vcpu_tb_exec_cb(tb,h,QEMU_PLUGIN_CB_R_REGS,(void*)"f-entry");
    if(v==0x40) qemu_plugin_register_vcpu_tb_exec_cb(tb,h,QEMU_PLUGIN_CB_R_REGS,(void*)"f-pop ");
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,const qemu_info_t*i,int a,char**v){
    qemu_plugin_register_vcpu_tb_trans_cb(id,tt,NULL); return 0;}
