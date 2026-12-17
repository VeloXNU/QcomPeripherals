// 22G100 J720 /device-tree/product/product-id. The display stack relies on
// the board's original product node. Never mutate it or replace existing data.
extern "C" void proc_selfname(char *, int);
static OSObject *
qw_bluetooth_product(IORegistryEntry *entry, const char *key)
{
    if (strcmp(entry->getName(), "product")) return nullptr;
    const bool productId = !strcmp(key, "product-id");
#ifdef QW_PRODUCT_LE
    if (!productId && strcmp(key, "bluetooth-le")) return nullptr;
#else
    if (!productId) return nullptr;
#endif
    char name[32] = {};
    proc_selfname(name, sizeof(name));
    if (strcmp(name, "bluetoothd") && strcmp(name, "BlueTool")) return nullptr;
    IORegistryEntry *product = IORegistryEntry::fromPath("/product", gIODTPlane);
    if (!product) return nullptr;
    bool matches = product == entry;
    product->release();
    if (!matches) return nullptr;
    // J720 product properties are little-endian words. LE audio is independent.
    if (!productId) {
        static const unsigned char enabled[] = {1, 0, 0, 0};
        return OSData::withBytes(enabled, sizeof(enabled));
    }
    static const unsigned char id[] = {
        0x73,0xfd,0x0a,0x58,0xaa,0xc6,0x2c,0x06,0x23,0x5d,
        0x17,0x89,0x61,0xaa,0xdf,0x37,0x32,0x73,0x3b,0x43,
    };
    return OSData::withBytes(id, sizeof(id));
}
