/* Per-TB instruction profiler for the CSKY bench (codec2-vhf / CK803S).
 * One counter slot per TB translation (several TBs can share a start vaddr,
 * so slotting by vaddr over-counts). Dumps at chosen marker hits so phases
 * can be separated.
 *   -plugin symprof.so,marker=0x4240,dump=40,dump=80
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

#define MAX_TB 200000
static uint64_t tb_addr[MAX_TB];
static uint64_t tb_nins[MAX_TB];
static uint64_t tb_count[MAX_TB];
static int n_tb;

static uint64_t markers;
static uint64_t marker_addr;
static int dump_at[16];
static int n_dump;
static int dump_idx;

static void dump(const char *tag)
{
    /* aggregate per guest address */
    GHashTable *h = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    for (int i = 0; i < n_tb; i++) {
        if (!tb_count[i])
            continue;
        uint64_t *v = g_hash_table_lookup(h, GUINT_TO_POINTER(tb_addr[i]));
        if (!v) {
            v = g_new0(uint64_t, 1);
            *v = tb_count[i] * tb_nins[i];
            g_hash_table_insert(h, GUINT_TO_POINTER(tb_addr[i]), v);
        } else {
            *v += tb_count[i] * tb_nins[i];
        }
        tb_count[i] = 0;
    }
    GString *s = g_string_new(NULL);
    g_string_append_printf(s, "=== DUMP %s markers=%llu ===\n", tag, markers);
    GList *ks = g_hash_table_get_keys(h);
    for (GList *l = ks; l; l = l->next)
        g_string_append_printf(s, "P 0x%08x %llu\n",
                               (unsigned)GPOINTER_TO_UINT(l->data),
                               *(uint64_t *)g_hash_table_lookup(h, l->data));
    g_list_free(ks);
    g_hash_table_destroy(h);
    qemu_plugin_outs(s->str);
    g_string_free(s, TRUE);
}

static void on_marker(unsigned cpu, void *ud)
{
    (void)cpu;
    (void)ud;
    markers++;
    if (dump_idx < n_dump && (int)markers == dump_at[dump_idx]) {
        char tag[32];
        snprintf(tag, sizeof tag, "after%d", dump_at[dump_idx]);
        dump(tag);
        dump_idx++;
    }
}

static void on_tb_exec(unsigned cpu, void *ud)
{
    (void)cpu;
    tb_count[(uintptr_t)ud]++;
}

static void vcpu_tb_trans(struct qemu_plugin_tb *tb, void *ud)
{
    uint64_t a = qemu_plugin_tb_vaddr(tb);
    size_t n = qemu_plugin_tb_n_insns(tb);
    (void)ud;
    if (n_tb >= MAX_TB)
        return;
    int slot = n_tb++;
    tb_addr[slot] = a;
    tb_nins[slot] = n;
    if (a == marker_addr)
        qemu_plugin_register_vcpu_tb_exec_cb(tb, on_marker, QEMU_PLUGIN_CB_NO_REGS, NULL);
    else
        qemu_plugin_register_vcpu_tb_exec_cb(tb, on_tb_exec, QEMU_PLUGIN_CB_NO_REGS,
                                             (void *)(uintptr_t)slot);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info,
                                           int argc, char **argv)
{
    for (int i = 0; i < argc; i++) {
        if (!strncmp(argv[i], "marker=", 7))
            marker_addr = strtoull(argv[i] + 7, NULL, 0);
        else if (!strncmp(argv[i], "dump=", 5) && n_dump < 16)
            dump_at[n_dump++] = atoi(argv[i] + 5);
    }
    (void)info;
    qemu_plugin_register_vcpu_tb_trans_cb(id, vcpu_tb_trans, NULL);
    return 0;
}
