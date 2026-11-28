/* trace_ring plugin: ring buffer of executed TB vaddrs + counter,
 * dumped on exit. Build:
 *   gcc -O2 -shared -fPIC -I<qemu>/include/plugins $(pkg-config --cflags glib-2.0) \
 *       trace_ring.c -o trace_ring.so
 * Usage: -plugin ./trace_ring.so -d plugin
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

#define RING 4096
static uint64_t ring[RING];
static uint64_t seq;
static struct qemu_plugin_scoreboard *total;

static void tb_exec(unsigned int cpu_index, void *udata)
{
    ring[seq & (RING - 1)] = (uint64_t)(uintptr_t)udata;
    seq++;
}

static void vcpu_tb_trans(struct qemu_plugin_tb *tb, void *userdata)
{
    size_t n = qemu_plugin_tb_n_insns(tb);
    qemu_plugin_register_vcpu_tb_exec_cb(tb, tb_exec, QEMU_PLUGIN_CB_NO_REGS,
                        (void *)(uintptr_t)qemu_plugin_tb_vaddr(tb));
    qemu_plugin_register_vcpu_tb_exec_inline_per_vcpu(
        tb, QEMU_PLUGIN_INLINE_ADD_U64, qemu_plugin_scoreboard_u64(total), n);
}

static void plugin_exit(void *p)
{
    char buf[128];
    uint64_t start = seq > RING ? seq - RING : 0;
    snprintf(buf, sizeof buf, "RING seq=%" PRIu64 " (last %u TBs)\n", seq, RING);
    qemu_plugin_outs(buf);
    for (uint64_t i = start; i < seq; i++) {
        snprintf(buf, sizeof buf, "TB %08" PRIx64 "\n", ring[i & (RING - 1)]);
        qemu_plugin_outs(buf);
    }
}

QEMU_PLUGIN_EXPORT
int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info,
                        int argc, char **argv)
{
    total = qemu_plugin_scoreboard_new(sizeof(uint64_t));
    qemu_plugin_register_vcpu_tb_trans_cb(id, vcpu_tb_trans, NULL);
    qemu_plugin_register_atexit_cb(id, plugin_exit, NULL);
    return 0;
}
