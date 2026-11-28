#include <stdio.h>
#include <string.h>
#include <glib.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static GArray *regs; static int n;
static uint64_t rd(unsigned i){
    if(!regs) regs=qemu_plugin_get_registers();
    if(i>=regs->len) return 0;
    qemu_plugin_reg_descriptor *rd_=&g_array_index(regs,qemu_plugin_reg_descriptor,i);
    GByteArray *v=g_byte_array_new(); qemu_plugin_read_register(rd_->handle,v);
    uint64_t val=0; memcpy(&val,v->data,v->len<8?v->len:8); g_byte_array_free(v,TRUE); return val;
}
static void p(unsigned c,void*u){
    if(n>14) return; n++;
    char b[256];
    snprintf(b,sizeof b,"EINIT r0=0x%08llx ret=0x%08llx r15=0x%08llx\n",(unsigned long long)rd(0),(unsigned long long)rd(15),(unsigned long long)rd(15));
    qemu_plugin_outs(b);
}
static void pmain(unsigned c,void*u){
    char b[128]; snprintf(b,sizeof b,"MAIN hit ret=0x%08llx\n",(unsigned long long)rd(15));
    qemu_plugin_outs(b);
}
static void tt(struct qemu_plugin_tb *tb,void*ud){
    uint64_t v=qemu_plugin_tb_vaddr(tb);
    if(v==0x9dc) qemu_plugin_register_vcpu_tb_exec_cb(tb,p,QEMU_PLUGIN_CB_R_REGS,NULL);
    if(v==0x42e0) qemu_plugin_register_vcpu_tb_exec_cb(tb,pmain,QEMU_PLUGIN_CB_R_REGS,NULL);
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,const qemu_info_t*i,int argc,char**argv){
    qemu_plugin_register_vcpu_tb_trans_cb(id,tt,NULL); return 0;
}
