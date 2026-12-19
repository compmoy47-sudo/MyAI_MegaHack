#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/ui/Label.hpp>
#include <Geode/ui/Popup.hpp>

#include <cstddef>
#include <sstream>
#include <string>

#include "core/ModuleRegistry.hpp"

using namespace geode::prelude;

namespace {
    static constexpr const char* CATEGORIES[] = {
        "PLAYER", "GAMEPLAY", "CREATOR", "VISUALS", "BOT", "MISC"
    };
    static constexpr size_t CATEGORY_COUNT = sizeof(CATEGORIES) / sizeof(CATEGORIES[0]);

    std::string buildCategoryText(const std::string& category) {
        auto const& modules = myai::ModuleRegistry::get().modules();
        std::ostringstream out;
        size_t count = 0;

        for (auto const& module : modules) {
            if (module.category != category) continue;

            ++count;
            const char* status = "DISABLED — NOT IMPLEMENTED";
            if (module.state == myai::ModuleState::Available) {
                status = "READY";
            } else if (module.state == myai::ModuleState::Experimental) {
                status = "EXPERIMENTAL";
            }

            out << module.name << " — " << status << "\n";
        }

        if (count == 0) {
            out << "No features in this category yet.";
        }

        return out.str();
    }
}

class FeaturePopup final : public Popup {
protected:
    Label* m_categoryLabel = nullptr;
    Label* m_featureList = nullptr;
    CCMenuItemSpriteExtra* m_noDeathEffectToggle = nullptr;
    CCMenuItemSpriteExtra* m_hideAttemptsToggle = nullptr;
    size_t m_selectedCategory = 0;

    bool init() {
        if (!Popup::init(460.f, 300.f)) {
            return false;
        }

        // Draw a consistent dark panel instead of the default bright popup frame.
        m_bgSprite->setVisible(false);

        auto background = CCLayerColor::create(ccColor4B{17, 20, 29, 248}, 460.f, 300.f);
        m_mainLayer->addChildAtPosition(background, Anchor::Center);
        background->setZOrder(-2);

        auto sidebar = CCLayerColor::create(ccColor4B{11, 14, 22, 255}, 126.f, 248.f);
        m_mainLayer->addChildAtPosition(sidebar, Anchor::Left, {63.f, -8.f});
        sidebar->setZOrder(-1);

        this->setTitle("MyAI MegaHack", "goldFont.fnt", .62f, 19.f);

        m_categoryLabel = Label::create("PLAYER", "goldFont.fnt");
        if (!m_categoryLabel) return false;
        m_categoryLabel->setScale(.52f);
        m_mainLayer->addChildAtPosition(m_categoryLabel, Anchor::Center, {82.f, 87.f});

        m_featureList = Label::create("", "chatFont.fnt");
        if (!m_featureList) return false;
        m_featureList->setAlignment(Label::Alignment::Left);
        m_featureList->setMaxWidth(282.f);
        m_featureList->setScale(.52f);
        m_mainLayer->addChildAtPosition(m_featureList, Anchor::Center, {86.f, -13.f});

        auto footer = Label::create(
            "Experimental options are not yet verified in-game.",
            "chatFont.fnt"
        );
        if (footer) {
            footer->setScale(.38f);
            footer->setColor({175, 184, 198});
            m_mainLayer->addChildAtPosition(footer, Anchor::Bottom, {0.f, 12.f});
        }

        for (size_t i = 0; i < CATEGORY_COUNT; ++i) {
            auto sprite = ButtonSprite::create(CATEGORIES[i]);
            if (!sprite) continue;
            sprite->setScale(.68f);

            auto button = CCMenuItemSpriteExtra::create(
                sprite,
                this,
                menu_selector(FeaturePopup::onCategory)
            );
            if (!button) continue;

            button->setTag(static_cast<int>(i));
            m_buttonMenu->addChildAtPosition(
                button,
                Anchor::Center,
                {-169.f, 70.f - static_cast<float>(i) * 29.f}
            );
        }

        updateCategory();
        return true;
    }

    void updateNoDeathEffectToggle() {
        if (m_noDeathEffectToggle) {
            m_buttonMenu->removeChild(m_noDeathEffectToggle, true);
            m_noDeathEffectToggle = nullptr;
        }

        if (m_selectedCategory != 1) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("no-death-effect", false);
        auto sprite = ButtonSprite::create(
            enabled ? "NO DEATH EFFECT: ON" : "NO DEATH EFFECT: OFF"
        );
        if (!sprite) return;
        sprite->setScale(.56f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite,
            this,
            menu_selector(FeaturePopup::onToggleNoDeathEffect)
        );
        if (!toggle) return;

        m_noDeathEffectToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -111.f});
    }

    void updateHideAttemptsToggle() {
        if (m_hideAttemptsToggle) {
            m_buttonMenu->removeChild(m_hideAttemptsToggle, true);
            m_hideAttemptsToggle = nullptr;
        }

        if (m_selectedCategory != 3) return;

        const bool enabled = Mod::get()->getSavedValue<bool>("hide-attempts-progress", false);
        auto sprite = ButtonSprite::create(
            enabled ? "HIDE ATTEMPTS: ON" : "HIDE ATTEMPTS: OFF"
        );
        if (!sprite) return;
        sprite->setScale(.56f);

        auto toggle = CCMenuItemSpriteExtra::create(
            sprite,
            this,
            menu_selector(FeaturePopup::onToggleHideAttempts)
        );
        if (!toggle) return;

        m_hideAttemptsToggle = toggle;
        m_buttonMenu->addChildAtPosition(toggle, Anchor::Center, {86.f, -111.f});
    }

    void updateCategory() {
        if (m_selectedCategory >= CATEGORY_COUNT) {
            m_selectedCategory = 0;
        }

        const std::string category = CATEGORIES[m_selectedCategory];
        if (m_categoryLabel) {
            m_categoryLabel->setText(category);
        }
        if (m_featureList) {
            m_featureList->setText(buildCategoryText(category));
        }
        updateNoDeathEffectToggle();
        updateHideAttemptsToggle();
    }

    void onToggleNoDeathEffect(CCObject*) {
        const bool currentlyEnabled =
            Mod::get()->getSavedValue<bool>("no-death-effect", false);
        Mod::get()->setSavedValue<bool>("no-death-effect", !currentlyEnabled);
        updateCategory();
    }

    void onToggleHideAttempts(CCObject*) {
        const bool currentlyEnabled =
            Mod::get()->getSavedValue<bool>("hide-attempts-progress", false);
        Mod::get()->setSavedValue<bool>("hide-attempts-progress", !currentlyEnabled);
        updateCategory();
    }

    void onCategory(CCObject* sender) {
        auto node = static_cast<CCNode*>(sender);
        if (!node) return;

        const int tag = node->getTag();
        if (tag < 0 || static_cast<size_t>(tag) >= CATEGORY_COUNT) return;

        m_selectedCategory = static_cast<size_t>(tag);
        updateCategory();
    }

public:
    static FeaturePopup* create() {
        auto popup = new FeaturePopup();
        if (popup && popup->init()) {
            popup->autorelease();
            return popup;
        }

        delete popup;
        return nullptr;
    }
};

class $modify(MyAI_PlayerObject, PlayerObject) {
    void playDeathEffect() {
        if (Mod::get()->getSavedValue<bool>("no-death-effect", false)) {
            return;
        }

        PlayerObject::playDeathEffect();
    }
};

class $modify(MyAI_PlayLayer, PlayLayer) {
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        if (!Mod::get()->getSavedValue<bool>("hide-attempts-progress", false)) {
            return;
        }

        if (m_attemptLabel) {
            m_attemptLabel->setVisible(false);
        }
        if (m_percentageLabel) {
            m_percentageLabel->setVisible(false);
        }
    }
};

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
        auto popup = FeaturePopup::create();
        if (popup) {
            popup->show();
        } else {
            log::error("MyAI MegaHack: failed to create the feature window.");
        }
    }
};

$on_mod(Loaded) {
    auto& registry = myai::ModuleRegistry::get();
    registry.initialize();

    log::info("MyAI MegaHack 1.0 loaded.");
    log::info("Registered {} feature descriptors; unimplemented features remain unavailable.",
        registry.modules().size());
}
