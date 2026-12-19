#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <sstream>
#include <string>

#include "core/ModuleRegistry.hpp"

using namespace geode::prelude;

namespace {
    const char* stateLabel(myai::ModuleState state) {
        switch (state) {
            case myai::ModuleState::Available: return "<cg>READY</c>";
            case myai::ModuleState::Experimental: return "<cy>TESTING</c>";
            default: return "<cr>NOT IMPLEMENTED</c>";
        }
    }

    std::string buildCatalogueText() {
        auto const& modules = myai::ModuleRegistry::get().modules();
        static constexpr const char* categories[] = {
            "PLAYER", "GAMEPLAY", "CREATOR", "VISUALS", "BOT", "MISC"
        };

        std::ostringstream out;
        out << "MyAI MegaHack 1.0\n";
        out << "Feature catalogue: " << modules.size() << " entries\n\n";

        for (auto const* category : categories) {
            out << "<cy>" << category << "</c>\n";
            for (auto const& module : modules) {
                if (module.category != category) continue;
                out << (module.state == myai::ModuleState::Available ? "<cg>[+]</c> " : "<cr>[-]</c> ");
                out << module.name << "  " << stateLabel(module.state) << "\n";
            }
            out << "\n";
        }

        out << "Features marked NOT IMPLEMENTED are deliberately disabled. ";
        out << "They will become available only after implementation and testing.";
        return out.str();
    }
}

class $modify(MyAI_MenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;

        auto menu = this->getChildByID("bottom-menu");
        if (!menu) {
            log::warn("MyAI MegaHack: bottom-menu was not found; menu button was skipped.");
            return true;
        }

        auto sprite = ButtonSprite::create("MyAI");
        if (!sprite) {
            log::warn("MyAI MegaHack: unable to create menu button sprite.");
            return true;
        }

        auto button = CCMenuItemSpriteExtra::create(
            sprite,
            this,
            menu_selector(MyAI_MenuLayer::onMyAI)
        );
        if (!button) {
            log::warn("MyAI MegaHack: unable to create menu button.");
            return true;
        }

        button->setID("myai-megahack-button"_spr);
        menu->addChild(button);
        menu->updateLayout();
        return true;
    }

    void onMyAI(CCObject*) {
        auto text = buildCatalogueText();
        auto alert = FLAlertLayer::create(
            "MyAI MegaHack",
            text.c_str(),
            "Close"
        );
        if (alert) alert->show();
    }
};

$on_mod(Loaded) {
    auto& registry = myai::ModuleRegistry::get();
    registry.initialize();

    log::info("MyAI MegaHack 1.0 loaded.");
    log::info("Registered {} feature descriptors; unimplemented features remain unavailable.",
        registry.modules().size());
}
