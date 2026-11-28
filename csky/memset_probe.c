/* memset_probe plugin: on first execution of TB at memset_addr, dump r0-r5.
 * Build: gcc -O2 -shared -fPIC -I<qemu>/include/plugins $(pkg-config --cflags glib-2.0) \
 *            memset_probe.c -o memset_probe.so
 * Usage: -plugin ./memset_probe.so,memset=0x40b4 -d plugin
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

static uint64_t memset_addr;
static GArray *regs;
static int fired;

static void dump_regs(unsigned int cpu_index, void *udata)
{
    if (fired > 25) return;   /* stop spam after a few dumps */
    GByteArray *v2 = g_byte_array_new();
    qemu_plugin_reg_descriptor *r2d = &g_array_index(regs, qemu_plugin_reg_descriptor, 2);
    qemu_plugin_read_register(r2d->handle, v2);
    uint64_t n = 0;
    memcpy(&n, v2->data, v2->len < 8 ? v2->len : 8);
    g_byte_array_free(v2, TRUE);
    if (fired && n < 0x100000) return;   /* first dump unconditional */
    fired++;
    char buf[256];
    snprintf(buf, sizeof buf, "MEMSET ENTRY huge n=0x%" PRIx64 ":\n", n);
    qemu_plugin_outs(buf);
    for (unsigned i = 0; i < regs->len && i < 6; i++) {
        qemu_plugin_reg_descriptor *rd = &g_array_index(regs, qemu_plugin_reg_descriptor, i);
        GByteArray *v = g_byte_array_new();
        qemu_plugin_read_register(rd->handle, v);
        uint64_t val = 0;
        memcpy(&val, v->data, v->len < 8 ? v->len : 8);
        snprintf(buf, sizeof buf, "  %-6s = 0x%08" PRIx64 "\n", rd->name, val);
        qemu_plugin_outs(buf);
        g_byte_array_free(v, TRUE);
    }
}

static void vcpu_tb_trans(struct qemu_plugin_tb *tb, void *userdata)
{
    if (qemu_plugin_tb_vaddr(tb) == memset_addr)
        qemu_plugin_register_vcpu_tb_exec_cb(tb, dump_regs, QEMU_PLUGIN_CB_R_REGS, NULL);
}

QEMU_PLUGIN_EXPORT
int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info,
                        int argc, char **argv)
{
    for (int i = 0; i < argc; i++)
        if (!strncmp(argv[i], "memset=", 7))
            memset_addr = strtoull(argv[i] + 7, NULL, 0);
    regs = qemu_plugin_get_registers();
    qemu_plugin_register_vcpu_tb_trans_cb(id, vcpu_tb_trans, NULL);
    return 0;
}
