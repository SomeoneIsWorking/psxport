// The framework's only process entry: the product's catalog, run by ProductHost.
#include "product_entry.h"
#include "product_host.h"

#include <memory>

#if defined(__ANDROID__)
#include <SDL3/SDL_main.h>
#endif

int main(int argc, char **argv) {
  const std::unique_ptr<psx::host::TitleCatalog> catalog = psx::host::productCatalog();
  psx::host::ProductHost host(*catalog, psx::host::buildIdentity());
  return host.run(argc, argv);
}
