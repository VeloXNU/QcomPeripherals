#pragma once
#include "RadioModel.h"
// Derived from cnss-kiwi and the GENI UART pin group in the stock device tree.
namespace radio {
constexpr Model model{{16,19,94},{24,27,17,18},0x52020};
static_assert(model.valid(),"inconsistent radio wiring");
}
