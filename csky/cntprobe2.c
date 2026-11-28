#include <stdio.h>
#include <string.h>
#include <glib.h>
#include <qemu-plugin.h>
QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static unsigned long long n_loop, n_rts, n_ainit;
static void c_loop(unsigned c,void*u){
    n_loop++;
    if (n_loop > 1280ULL*(n_rts+1) + 20000) {
        char b[128]; snprintf(b,sizeof b,"RUNAWAY after rts=%u ainit=%u loop=%llu\n",n_rts,n_ainit,n_loop);
        qemu_plugin_outs(b);
        n_loop = 1280ULL*n_rts; /* keep going, report again if repeats */
    }
}
static void c_rts(unsigned c,void*u){n_rts++;}
static void c_ainit(unsigned c,void*u){
    n_ainit++;
    if (n_ainit % 50 == 0) { char b[128]; snprintf(b,sizeof b,"AINIT #%u rts=%u loop=%llu\n",n_ainit,n_rts,n_loop); qemu_plugin_outs(b); }
}
static void vcpu_tb_trans(struct qemu_plugin_tb *tb,void*ud){
    switch(qemu_plugin_tb_vaddr(tb)){
    case 0x40b8: qemu_plugin_register_vcpu_tb_exec_cb(tb,c_loop,QEMU_PLUGIN_CB_NO_REGS,NULL); break;
    case 0x40bc: qemu_plugin_register_vcpu_tb_exec_cb(tb,c_rts,QEMU_PLUGIN_CB_NO_REGS,NULL); break;
    case 0x087c: qemu_plugin_register_vcpu_tb_exec_cb(tb,c_ainit,QEMU_PLUGIN_CB_NO_REGS,NULL); break;
    }
}
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,const qemu_info_t*i,int argc,char**argv){
    qemu_plugin_register_vcpu_tb_trans_cb(id,vcpu_tb_trans,NULL); return 0;
}
