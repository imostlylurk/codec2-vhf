#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static unsigned n_loop, n_rts, n_ainit, n_bsr, n_ret8a0;
static int reported;
static void cnt(unsigned *ctr){
    (*ctr)++;
    if (reported) return;
    if (n_rts == 10) {
        reported = 1;
        char buf[256];
        snprintf(buf,sizeof buf,"REPORT loop=%u rts=%u ainit=%u bsr=%u\n",n_loop,n_rts,n_ainit,n_bsr);
        qemu_plugin_outs(buf);
    }
}
static void c_loop(unsigned c,void*u){cnt(&n_loop);}
static void c_rts(unsigned c,void*u){cnt(&n_rts);}
static void c_ainit(unsigned c,void*u){cnt(&n_ainit);}
static void c_bsr(unsigned c,void*u){cnt(&n_bsr);}
static void vcpu_tb_trans(struct qemu_plugin_tb *tb,void*ud){
    switch(qemu_plugin_tb_vaddr(tb)){
    case 0x40b8: qemu_plugin_register_vcpu_tb_exec_cb(tb,c_loop,QEMU_PLUGIN_CB_NO_REGS,NULL); break;
    case 0x40bc: qemu_plugin_register_vcpu_tb_exec_cb(tb,c_rts,QEMU_PLUGIN_CB_NO_REGS,NULL); break;
    case 0x087c: qemu_plugin_register_vcpu_tb_exec_cb(tb,c_ainit,QEMU_PLUGIN_CB_NO_REGS,NULL); break;
    case 0x40b4: qemu_plugin_register_vcpu_tb_exec_cb(tb,c_bsr,QEMU_PLUGIN_CB_NO_REGS,NULL); break;
    }
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,const qemu_info_t*i,int argc,char**argv){
    qemu_plugin_register_vcpu_tb_trans_cb(id,vcpu_tb_trans,NULL); return 0;
}
