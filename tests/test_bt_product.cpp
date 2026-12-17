// Host double for the 22G100 IORegistry property fallback.
#include <cassert>
#include <cstring>
static const char *client;
extern "C" void proc_selfname(char *name, int size) {
    assert(strlen(client) < unsigned(size));
    strcpy(name, client);
}
struct OSObject { const unsigned char *value; unsigned length; };
struct OSData {
    static OSObject *withBytes(const unsigned char *value, unsigned size) {
        static OSObject data;
        data = {value, size};
        return &data;
    }
};
static int gIODTPlane;
struct IORegistryEntry {
    const char *getName() { return "product"; }
    static IORegistryEntry *fromPath(const char *, int);
    void release() {}
};
static IORegistryEntry product;
IORegistryEntry *IORegistryEntry::fromPath(const char *, int) { return &product; }
#include "../adapters/xnu-11417/bt-product.inc"
int main() {
    IORegistryEntry other;
    client = "bluetoothd";
    assert(qw_bluetooth_product(&product,"product-id")->length == 20);
    assert(!qw_bluetooth_product(&other,"bluetooth-le"));
    assert(!qw_bluetooth_product(&product,"bluetooth-lea2"));
    auto le = qw_bluetooth_product(&product,"bluetooth-le");
#ifdef QW_PRODUCT_LE
    assert(le && le->length == 4 && !memcmp(le->value,"\1\0\0\0",4));
#else
    assert(!le);
#endif
    client = "SpringBoard";
    assert(!qw_bluetooth_product(&product,"bluetooth-le"));
    assert(!qw_bluetooth_product(&product,"product-id"));
}
