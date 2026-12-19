#include <Geode/Geode.hpp>
#include "core/ModuleRegistry.hpp"

using namespace geode::prelude;

$on_mod(Loaded) {
    auto& registry = myai::ModuleRegistry::get();
    registry.initialize();

    log::info("MyAI MegaHack 1.0 loaded.");
    log::info("Registered {} feature descriptors; unimplemented features remain unavailable.",
        registry.modules().size());
}
