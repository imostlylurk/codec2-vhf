/* Instruction + helper-call profiler for the CSKY bench.
 *  - per-TB instruction counts (one slot per TB translation)
 *  - per-call-site counts of a chosen helper, via the link register r15 at the
 *    helper entry (r15 = return address of the bsr that got us here)
 *  - dumps at chosen marker hits so phases separate
 *   -plugin prof.so,marker=0x4240,muldi=0x4244,dump=40,dump=80
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

#define MAX_TB 300000
static uint64_t tb_addr[MAX_TB];
static uint64_t tb_nins[MAX_TB];
static uint64_t tb_count[MAX_TB];
static int n_tb;

static uint64_t markers;
static uint64_t marker_addr;
static uint64_t muldi_addr;
static int dump_at[16];
static int n_dump;
static int dump_idx;

/* lazy register descriptor (qemu_plugin_get_registers needs current_cpu) */
static GArray *regs;
static GHashTable *g_calls;

static int reg_lr_index(void)
{
    if (!regs) {
        regs = qemu_plugin_get_registers();
    }
    GString *names = g_string_new(NULL);
    int found = -1;
    for (unsigned i = 0; i < regs->len; i++) {
        qemu_plugin_reg_descriptor *d = &g_array_index(regs, qemu_plugin_reg_descriptor, i);
        g_string_append_printf(names, "%s ", d->name ? d->name : "?");
        if (found < 0 && d->name && (strcmp(d->name, "lr") == 0 || strcmp(d->name, "r15") == 0 ||
                                     strcmp(d->name, "LR") == 0))
            found = (int)i;
    }
    g_string_append_printf(names, "\n=> lr index %d\n", found);
    qemu_plugin_outs(names->str);
    g_string_free(names, TRUE);
    return found;
}

static void dump(const char *tag)
{
    GHashTable *h = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    for (int i = 0; i < n_tb; i++) {
        if (!tb_count[i])
            continue;
        uint64_t *v = g_hash_table_lookup(h, GUINT_TO_POINTER(tb_addr[i]));
        if (!v) {
            v = g_new0(uint64_t, 1);
            g_hash_table_insert(h, GUINT_TO_POINTER(tb_addr[i]), v);
        }
        *v += tb_count[i] * tb_nins[i];
        tb_count[i] = 0;
    }
    GString *s = g_string_new(NULL);
    g_string_append_printf(s, "=== DUMP %s markers=%llu ===\n", tag, markers);
    GList *ks = g_hash_table_get_keys(h);
    for (GList *l = ks; l; l = l->next)
        g_string_append_printf(s, "P 0x%08x %llu\n", (unsigned)GPOINTER_TO_UINT(l->data),
                               *(uint64_t *)g_hash_table_lookup(h, l->data));
    g_list_free(ks);
    g_hash_table_destroy(h);
    qemu_plugin_outs(s->str);
    g_string_free(s, TRUE);
}

static void on_muldi(unsigned cpu, void *ud)
{
    (void)ud;
    static int lr_idx = -2;
    if (lr_idx == -2)
        lr_idx = reg_lr_index();
    if (lr_idx < 0)
        return;
    GByteArray *b = g_byte_array_new();
    if (qemu_plugin_read_register(g_array_index(regs, qemu_plugin_reg_descriptor, lr_idx).handle, b) && b->len >= 4) {
        uint64_t ret = 0;
        memcpy(&ret, b->data, b->len > 8 ? 8 : b->len);
        uint64_t site = ret & ~(uint64_t)1;
        if (!g_calls)
            g_calls = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
        uint64_t *v = g_hash_table_lookup(g_calls, GUINT_TO_POINTER((guint)site));
        if (!v) {
            v = g_new0(uint64_t, 1);
            g_hash_table_insert(g_calls, GUINT_TO_POINTER((guint)site), v);
        }
        (*v)++;
    }
    g_byte_array_free(b, TRUE);
}

static void dump_calls(const char *tag);

static void on_marker(unsigned cpu, void *ud)
{
    (void)cpu;
    (void)ud;
    markers++;
    if (dump_idx < n_dump && (int)markers == dump_at[dump_idx]) {
        char tag[32];
        snprintf(tag, sizeof tag, "after%d", dump_at[dump_idx]);
        dump(tag);
        dump_calls(tag);
        dump_idx++;
    }
}

static void on_tb_exec(unsigned cpu, void *ud)
{
    (void)cpu;
    tb_count[(uintptr_t)ud]++;
}

static void dump_calls(const char *tag)
{
    if (!g_calls)
        return;
    GString *s = g_string_new(NULL);
    g_string_append_printf(s, "=== CALLS %s ===\n", tag);
    GList *ks = g_hash_table_get_keys(g_calls);
    for (GList *l = ks; l; l = l->next) {
        uint64_t *v = g_hash_table_lookup(g_calls, l->data);
        g_string_append_printf(s, "C 0x%08x %llu\n", (unsigned)GPOINTER_TO_UINT(l->data), *v);
        *v = 0;
    }
    g_list_free(ks);
    qemu_plugin_outs(s->str);
    g_string_free(s, TRUE);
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
    if (!g_calls)
        g_calls = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    if (a == marker_addr)
        qemu_plugin_register_vcpu_tb_exec_cb(tb, on_marker, QEMU_PLUGIN_CB_NO_REGS, NULL);
    else if (muldi_addr && a == muldi_addr)
        qemu_plugin_register_vcpu_tb_exec_cb(tb, on_muldi, QEMU_PLUGIN_CB_R_REGS, NULL);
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
        else if (!strncmp(argv[i], "muldi=", 6))
            muldi_addr = strtoull(argv[i] + 6, NULL, 0);
        else if (!strncmp(argv[i], "dump=", 5) && n_dump < 16)
            dump_at[n_dump++] = atoi(argv[i] + 5);
    }
    (void)info;
    qemu_plugin_register_vcpu_tb_trans_cb(id, vcpu_tb_trans, NULL);
    return 0;
}
