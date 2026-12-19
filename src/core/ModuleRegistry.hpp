#pragma once

#include <string>
#include <vector>

namespace myai {
    enum class ModuleState {
        Unavailable,
        Experimental,
        Available
    };

    struct ModuleDescriptor {
        std::string id;
        std::string category;
        std::string name;
        std::string description;
        ModuleState state;
    };

    class ModuleRegistry {
    public:
        static ModuleRegistry& get();
        void initialize();
        const std::vector<ModuleDescriptor>& modules() const noexcept;

    private:
        std::vector<ModuleDescriptor> m_modules;
        bool m_initialized = false;
    };
}
