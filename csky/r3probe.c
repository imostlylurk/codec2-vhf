#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static GArray *regs; static int n;
static uint64_t rd_reg(unsigned idx){
    if(!regs) regs=qemu_plugin_get_registers();
    if(idx>=regs->len) return 0;
    qemu_plugin_reg_descriptor *rd=&g_array_index(regs,qemu_plugin_reg_descriptor,idx);
    GByteArray *v=g_byte_array_new(); qemu_plugin_read_register(rd->handle,v);
    uint64_t val=0; memcpy(&val,v->data,v->len<8?v->len:8); g_byte_array_free(v,TRUE); return val;
}
static void p8_exec(unsigned int c, void *u){
    if(n>24) return; n++;
    char buf[256];
    snprintf(buf,sizeof buf,"LOOP r3=0x%08llx r2=0x%08llx r1=0x%llx n=%d\n",
      (unsigned long long)rd_reg(3),(unsigned long long)rd_reg(2),
      (unsigned long long)rd_reg(1),n);
    qemu_plugin_outs(buf);
}
static void vcpu_tb_trans(struct qemu_plugin_tb *tb, void *ud){
    if(qemu_plugin_tb_vaddr(tb)==0x40b8)
        qemu_plugin_register_vcpu_tb_exec_cb(tb,p8_exec,QEMU_PLUGIN_CB_R_REGS,NULL);
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,const qemu_info_t *i,int argc,char**argv){
    qemu_plugin_register_vcpu_tb_trans_cb(id,vcpu_tb_trans,NULL); return 0;
}
