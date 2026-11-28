/* memset_probe plugin v2: dump r0-r2 + return addr at each memset entry.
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
static int nprint;

static uint64_t rd_reg(unsigned idx)
{
    if (!regs) regs = qemu_plugin_get_registers();
    if (idx >= regs->len) return 0;
    qemu_plugin_reg_descriptor *rd = &g_array_index(regs, qemu_plugin_reg_descriptor, idx);
    GByteArray *v = g_byte_array_new();
    qemu_plugin_read_register(rd->handle, v);
    uint64_t val = 0;
    memcpy(&val, v->data, v->len < 8 ? v->len : 8);
    g_byte_array_free(v, TRUE);
    return val;
}

static void probe_exec(unsigned int cpu_index, void *udata)
{
    static int second;
    if (nprint > 30) return;
    second++;
    uint64_t r0 = rd_reg(0), r1 = rd_reg(1), r2 = rd_reg(2), r15 = rd_reg(15);
    char buf[256];
    snprintf(buf, sizeof buf, "MEMSET r0=0x%08" PRIx64 " r1=0x%" PRIx64
             " r2=0x%" PRIx64 " ret=0x%08" PRIx64 "\n", r0, r1, r2, r15);
    qemu_plugin_outs(buf);
    nprint++;
}

static void vcpu_tb_trans(struct qemu_plugin_tb *tb, void *userdata)
{
    if (qemu_plugin_tb_vaddr(tb) == memset_addr)
        qemu_plugin_register_vcpu_tb_exec_cb(tb, probe_exec, QEMU_PLUGIN_CB_R_REGS, NULL);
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
