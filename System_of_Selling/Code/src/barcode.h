#pragma once
#include <string>
// Basic stored product codes: preserve text and leading zeros.
// Trim scanner whitespace and normalize Arabic/Persian digits only.
namespace Barcode {
std::string normalize(const std::string &scan);
}
