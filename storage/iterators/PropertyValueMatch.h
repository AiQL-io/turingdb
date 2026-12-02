#pragma once

#include <stdint.h>

namespace db {

// How a scan by property value compares the stored value with the literal. Prefix is for
// string properties only.
enum class PropertyValueMatch : uint8_t {
    Equal,
    Prefix,
};

}
