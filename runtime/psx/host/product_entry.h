#pragma once

#include "title_catalog.h"

#include <memory>

namespace psx::host {

// Defined by each product's product_entry.cpp, made from product_entry.cpp.in, so the framework itself
// carries nothing of the product it is linked into.
std::unique_ptr<TitleCatalog> productCatalog();

// `<app describe>+psxport-<framework describe>` of this build; UNKNOWN(<reason>) is no identity.
const char *buildIdentity();

} // namespace psx::host
