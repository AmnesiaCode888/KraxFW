#pragma once

#include "IModule.hpp"
#include <cstddef>
#include <cstdint>

namespace krax {

using ModuleConstructFn = IModule* (*)(void* arena);

struct ModuleEntry {
    ModuleDescriptor desc;
    ModuleConstructFn construct;
};

// Compile-time registry backed by a single reusable placement-new arena.
// Only ONE module instance lives in RAM at a time -> zero heap churn on navigation.
class ModuleRegistry {
public:
    static constexpr size_t kArenaSize = 4096;

    static size_t totalCount();
    static const ModuleEntry* entryAt(size_t index);

    static size_t countInCategory(Category cat, bool includeStubs = true);
    static size_t liveCountInCategory(Category cat);
    // Returns global registry index for the Nth module in a category, or totalCount() if OOB
    static size_t findByCategory(Category cat, size_t ordinal);
    static size_t findById(const char* id);

    static IModule* constructActive(size_t index);
    static void destroyActive();
    static IModule* active();

private:
    alignas(8) static uint8_t s_arena[kArenaSize];
    static IModule* s_active;
};

} // namespace krax
