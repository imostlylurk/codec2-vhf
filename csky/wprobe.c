#include <stdio.h>
#include <string.h>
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
static void h412e(unsigned c,void*u){ if(n>20)return; n++; char b[128];
    snprintf(b,sizeof b,"W r0=0x%08llx r3=0x%llx r15=0x%llx\n",(unsigned long long)rd(0),(unsigned long long)rd(3),(unsigned long long)rd(15));
    qemu_plugin_outs(b);}
static void hmain(unsigned c,void*u){ char b[128]; snprintf(b,sizeof b,"MAIN\n"); qemu_plugin_outs(b);}
static void tt(struct qemu_plugin_tb *tb,void*ud){ uint64_t v=qemu_plugin_tb_vaddr(tb);
    if(v==0x412e) qemu_plugin_register_vcpu_tb_exec_cb(tb,h412e,QEMU_PLUGIN_CB_R_REGS,NULL);
    if(v==0x42e0) qemu_plugin_register_vcpu_tb_exec_cb(tb,hmain,QEMU_PLUGIN_CB_R_REGS,NULL);}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,const qemu_info_t*i,int a,char**v){
    qemu_plugin_register_vcpu_tb_trans_cb(id,tt,NULL); return 0;}
