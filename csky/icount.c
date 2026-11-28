/* icount_marker plugin: per-vcpu retired-instruction counter with
 * marker-TB emissions. Build (against matching-version qemu-plugin.h):
 *   gcc -O2 -shared -fPIC -I. $(pkg-config --cflags glib-2.0) icount.c -o icount.so
 * Usage:
 *   -plugin ./icount.so,marker=0xADDR -d plugin
 * Emits "M <count>" (via qemu_plugin_outs) each time a TB starting at
 * marker executes; final cumulative counts at exit ("TOTAL <count>").
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

static struct qemu_plugin_scoreboard *total;
static uint64_t marker_vaddr;
static unsigned long emissions;

static void marker_exec(unsigned int cpu_index, void *udata) {
    char buf[64];
    uint64_t v = qemu_plugin_u64_get(qemu_plugin_scoreboard_u64(total), cpu_index);
    snprintf(buf, sizeof(buf), "M %" PRIu64 "\n", v);
    qemu_plugin_outs(buf);
    emissions++;
}

static void vcpu_tb_trans(struct qemu_plugin_tb *tb, void *userdata) {
    size_t n = qemu_plugin_tb_n_insns(tb);
    if (marker_vaddr && qemu_plugin_tb_vaddr(tb) == marker_vaddr)
        qemu_plugin_register_vcpu_tb_exec_cb(tb, marker_exec, QEMU_PLUGIN_CB_NO_REGS, NULL);
    qemu_plugin_register_vcpu_tb_exec_inline_per_vcpu(
        tb, QEMU_PLUGIN_INLINE_ADD_U64, qemu_plugin_scoreboard_u64(total), n);
}

static void plugin_exit(void *p) {
    char buf[64];
    uint64_t v = qemu_plugin_u64_sum(qemu_plugin_scoreboard_u64(total));
    snprintf(buf, sizeof(buf), "TOTAL %" PRIu64 " markers=%lu\n", v, emissions);
    qemu_plugin_outs(buf);
}

QEMU_PLUGIN_EXPORT
int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info,
                        int argc, char **argv) {
    for (int i = 0; i < argc; i++) {
        if (!strncmp(argv[i], "marker=", 7))
            marker_vaddr = strtoull(argv[i] + 7, NULL, 0);
        else {
            fprintf(stderr, "icount: unknown option %s\n", argv[i]);
            return -1;
        }
    }
    total = qemu_plugin_scoreboard_new(sizeof(uint64_t));
    qemu_plugin_register_vcpu_tb_trans_cb(id, vcpu_tb_trans, NULL);
    qemu_plugin_register_atexit_cb(id, plugin_exit, NULL);
    return 0;
}
