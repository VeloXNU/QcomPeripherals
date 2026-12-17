#include <cassert>
#include "../../wireless/wifi/ScanCompletion.h"

int main() {
    using S = ScanCompletion;
    S scan;
    for (unsigned i = 0; i < 2; ++i) {
        auto first = i ? S::Radio : S::Cache;
        auto second = i ? S::Cache : S::Radio;
        assert(!scan.pending());
        assert(scan.begin(first) == S::Start);
        assert(scan.begin(first) == S::Merged);
        assert(scan.begin(second, true) == S::Busy);
        scan.abort();
        scan.abort();
        assert(scan.begin(first) == S::Busy);
        assert(scan.begin(second) == S::Start);
        assert(!scan.complete(first));
        assert(scan.complete(second));
        assert(!scan.complete(second));
        assert(scan.begin(first) == S::Start);
        assert(scan.complete(first));
    }
    assert(scan.begin(S::Cache) == S::Start);
    assert(scan.begin(S::Radio) == S::Start);
    assert(!scan.complete(S::Cache));
    assert(scan.begin(S::Cache) == S::Merged);
    assert(scan.complete(S::Radio));
    assert(!scan.pending());
    assert(scan.begin(S::Cache) == S::Start);
    assert(scan.begin(S::Radio) == S::Start);
    assert(scan.complete(S::Radio));
    assert(!scan.complete(S::Cache));
    assert(!scan.pending());
}
