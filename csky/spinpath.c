/* spinpath plugin: ring-buffer TB sequence; dump it once memset entry #40 hits.
 * Usage: -plugin ./spinpath.so,memset=0x40b4 -d plugin
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

#define RING 512
static uint64_t memset_addr;
static uint64_t ring[RING];
static unsigned rng, rcount;
static unsigned ms_count;
static int dumped;

static void memset_exec(unsigned int cpu_index, void *udata)
{
    ms_count++;
    if (ms_count == 40 && !dumped) {
        dumped = 1;
        char buf[64];
        snprintf(buf, sizeof buf, "SPINPATH (%u entries):\n", rcount);
        qemu_plugin_outs(buf);
        unsigned start = rcount < RING ? 0 : rng;
        for (unsigned i = 0; i < (rcount < RING ? rcount : RING); i++) {
            unsigned idx = (start + i) % RING;
            snprintf(buf, sizeof buf, "%08" PRIx64 "\n", ring[idx]);
            qemu_plugin_outs(buf);
        }
    }
}

static void tb_exec(unsigned int cpu_index, void *udata)
{
    ring[rng] = (uint64_t)(uintptr_t)udata;
    rng = (rng + 1) % RING;
    if (rcount < RING) rcount++;
}

static void vcpu_tb_trans(struct qemu_plugin_tb *tb, void *userdata)
{
    uint64_t va = qemu_plugin_tb_vaddr(tb);
    qemu_plugin_register_vcpu_tb_exec_cb(tb, tb_exec, QEMU_PLUGIN_CB_NO_REGS,
                                         (void *)(uintptr_t)va);
    if (va == memset_addr)
        qemu_plugin_register_vcpu_tb_exec_cb(tb, memset_exec, QEMU_PLUGIN_CB_NO_REGS, NULL);
}

QEMU_PLUGIN_EXPORT
int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info,
                        int argc, char **argv)
{
    for (int i = 0; i < argc; i++)
        if (!strncmp(argv[i], "memset=", 7))
            memset_addr = strtoull(argv[i] + 7, NULL, 0);
    qemu_plugin_register_vcpu_tb_trans_cb(id, vcpu_tb_trans, NULL);
    return 0;
}
