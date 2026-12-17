// Sample only property names and availability, never their value.
extern "C" void proc_selfname(char *, int);
static void
qw_trace_radio_property(IORegistryEntry *entry, const char *key, bool found)
{
    static unsigned count;
    if (__atomic_load_n(&count, __ATOMIC_RELAXED) >= 96) return;
    char name[32] = {};
    proc_selfname(name, sizeof(name));
    if (strcmp(name, "bluetoothd") && strcmp(name, "BlueTool")) return;
    if (__atomic_fetch_add(&count, 1, __ATOMIC_RELAXED) < 96)
        printf("QW_BT_PROP %s[%d] %.48s %.64s ok=%d\n", name, proc_selfpid(),
               entry->getName(), key, found);
}
