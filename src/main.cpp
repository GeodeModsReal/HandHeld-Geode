#include <Geode/Geode.hpp>
#include <Geode/modify/CCTextInputNode.hpp>
#include <Geode/modify/LevelSearchLayer.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>

using namespace geode::prelude;

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------

static bool keyboardWanted() {
    auto mode = Mod::get()->getSettingValue<std::string>("keyboard-mode");
    if (mode == "Always") return true;
    if (mode == "Off") return false;
    return PlatformToolbox::isControllerConnected();
}

static std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// ---------------------------------------------------------------------------
// The big on-screen keyboard (touch + controller)
// ---------------------------------------------------------------------------

class HandheldKeyboard : public Popup {
protected:
    static constexpr float W = 470.f;
    static constexpr float H = 285.f;
    static constexpr float KEY_H = 30.f;
    static constexpr float GAP = 4.f;

    struct Key {
        std::string label; // one character, or SHIFT / SPACE / DEL / CLEAR / DONE
        float width;
        CCScale9Sprite* bg = nullptr;
        CCLabelBMFont* text = nullptr;
    };

    std::vector<std::vector<Key>> m_rows;
    std::string m_text;
    std::string m_allowed;
    size_t m_maxLen = 0;
    bool m_upper = false;
    int m_row = 1;
    int m_col = 0;
    CCLabelBMFont* m_display = nullptr;
    std::function<void(std::string const&)> m_onDone;

    static inline bool s_open = false;

    bool init(std::string const& title, std::string initial, size_t maxLen, std::string allowed,
              std::function<void(std::string const&)> onDone) {
        if (!Popup::init(W, H)) return false;
        this->setTitle(title);
        m_text = std::move(initial);
        m_maxLen = maxLen;
        m_allowed = std::move(allowed);
        m_onDone = std::move(onDone);
        s_open = true;

        // What you've typed so far
        auto box = CCScale9Sprite::create("square02b_001.png");
        box->setColor({ 0, 0, 0 });
        box->setOpacity(110);
        box->setContentSize({ W - 50.f, 34.f });
        box->setPosition({ W / 2, H - 62.f });
        m_mainLayer->addChild(box);

        m_display = CCLabelBMFont::create("", "bigFont.fnt");
        m_display->setPosition({ W / 2, H - 62.f });
        m_mainLayer->addChild(m_display);

        auto row = [](std::string chars, std::vector<std::string> extra = {}) {
            std::vector<Key> keys;
            for (char c : chars) keys.push_back({ std::string(1, c), 38.f });
            for (auto& e : extra) keys.push_back({ e, 38.f });
            return keys;
        };
        m_rows = {
            row("1234567890"),
            row("qwertyuiop"),
            row("asdfghjkl", { "-" }),
            row("zxcvbnm", { ".", "!", "?" }),
            { { "SHIFT", 70.f }, { "SPACE", 150.f }, { "DEL", 60.f }, { "CLEAR", 64.f }, { "DONE", 80.f } },
        };

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(menu);

        float y = H - 104.f;
        for (int r = 0; r < static_cast<int>(m_rows.size()); r++) {
            auto& keys = m_rows[r];
            float total = -GAP;
            for (auto& k : keys) total += k.width + GAP;
            float x = W / 2 - total / 2;
            for (int c = 0; c < static_cast<int>(keys.size()); c++) {
                auto& k = keys[c];
                auto node = CCNode::create();
                node->setContentSize({ k.width, KEY_H });

                k.bg = CCScale9Sprite::create("square02b_001.png");
                k.bg->setContentSize({ k.width, KEY_H });
                k.bg->setPosition({ k.width / 2, KEY_H / 2 });
                node->addChild(k.bg);

                k.text = CCLabelBMFont::create(k.label.c_str(), "bigFont.fnt");
                k.text->limitLabelWidth(k.width - 8.f, k.label.size() == 1 ? 0.55f : 0.42f, 0.1f);
                k.text->setPosition({ k.width / 2, KEY_H / 2 + 1.f });
                node->addChild(k.text);

                auto btn = CCMenuItemExt::createSpriteExtra(node, [this, r, c](CCMenuItemSpriteExtra*) {
                    m_row = r;
                    m_col = c;
                    this->pressSelected();
                });
                btn->setPosition({ x + k.width / 2, y });
                menu->addChild(btn);
                x += k.width + GAP;
            }
            y -= KEY_H + GAP;
        }

        auto hint = CCLabelBMFont::create("A: press   X: delete   Y: space   LB: shift   Start: done   B: close", "chatFont.fnt");
        hint->setScale(0.5f);
        hint->setOpacity(170);
        hint->setPosition({ W / 2, 16.f });
        m_mainLayer->addChild(hint);

        this->refresh();
        return true;
    }

    void onClose(CCObject* sender) override {
        s_open = false;
        Popup::onClose(sender);
    }

    bool allowed(char c) const {
        if (m_maxLen > 0 && m_text.size() >= m_maxLen) return false;
        return m_allowed.empty() || m_allowed.find(c) != std::string::npos;
    }

    void type(char c) {
        if (m_upper && std::isalpha(static_cast<unsigned char>(c))) c = static_cast<char>(std::toupper(c));
        if (!this->allowed(c)) return;
        m_text += c;
        this->refresh();
    }

    void backspace() {
        if (!m_text.empty()) m_text.pop_back();
        this->refresh();
    }

    void toggleShift() {
        m_upper = !m_upper;
        this->refresh();
    }

    void finish() {
        auto done = m_onDone;
        auto text = m_text;
        this->onClose(nullptr);
        if (done) done(text);
    }

    void pressSelected() {
        auto const& label = m_rows[m_row][m_col].label;
        if (label == "SHIFT") this->toggleShift();
        else if (label == "SPACE") this->type(' ');
        else if (label == "DEL") this->backspace();
        else if (label == "CLEAR") { m_text.clear(); this->refresh(); }
        else if (label == "DONE") this->finish();
        else this->type(label[0]);
    }

    void move(int dr, int dc) {
        int rows = static_cast<int>(m_rows.size());
        if (dr != 0) {
            // keep roughly the same horizontal spot when changing rows
            float frac = (m_col + 0.5f) / m_rows[m_row].size();
            m_row = (m_row + dr + rows) % rows;
            m_col = std::clamp(static_cast<int>(frac * m_rows[m_row].size()), 0, static_cast<int>(m_rows[m_row].size()) - 1);
        }
        if (dc != 0) {
            int cols = static_cast<int>(m_rows[m_row].size());
            m_col = (m_col + dc + cols) % cols;
        }
        this->refresh();
    }

    void refresh() {
        m_display->setString(m_text.empty() ? "Type here..." : (m_text + "_").c_str());
        m_display->setOpacity(m_text.empty() ? 120 : 255);
        m_display->limitLabelWidth(W - 70.f, 0.6f, 0.2f);
        for (int r = 0; r < static_cast<int>(m_rows.size()); r++) {
            for (int c = 0; c < static_cast<int>(m_rows[r].size()); c++) {
                auto& k = m_rows[r][c];
                bool selected = r == m_row && c == m_col;
                bool special = k.label.size() > 1;
                ccColor3B col = special ? ccColor3B{ 45, 52, 78 } : ccColor3B{ 34, 38, 56 };
                if (k.label == "DONE") col = { 30, 130, 60 };
                if (k.label == "SHIFT" && m_upper) col = { 120, 90, 20 };
                if (selected) col = { 0, 160, 255 };
                k.bg->setColor(col);
                k.bg->setScale(selected ? 1.06f : 1.f);
                if (k.label.size() == 1 && std::isalpha(static_cast<unsigned char>(k.label[0]))) {
                    char shown = m_upper ? static_cast<char>(std::toupper(k.label[0])) : k.label[0];
                    k.text->setString(std::string(1, shown).c_str());
                }
            }
        }
    }

    void keyDown(enumKeyCodes key, double timestamp) override {
        int code = static_cast<int>(key);
        // Typing on a real keyboard still works
        if (code >= 0x41 && code <= 0x5A) { this->type(static_cast<char>('a' + (code - 0x41))); return; }
        if (code >= 0x30 && code <= 0x39) { this->type(static_cast<char>(code)); return; }
        switch (key) {
            case enumKeyCodes::KEY_Up: case enumKeyCodes::CONTROLLER_Up: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_UP:
                return this->move(-1, 0);
            case enumKeyCodes::KEY_Down: case enumKeyCodes::CONTROLLER_Down: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_DOWN:
                return this->move(1, 0);
            case enumKeyCodes::KEY_Left: case enumKeyCodes::CONTROLLER_Left: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_LEFT:
                return this->move(0, -1);
            case enumKeyCodes::KEY_Right: case enumKeyCodes::CONTROLLER_Right: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_RIGHT:
                return this->move(0, 1);
            case enumKeyCodes::CONTROLLER_A: return this->pressSelected();
            case enumKeyCodes::KEY_Enter: case enumKeyCodes::CONTROLLER_Start: return this->finish();
            case enumKeyCodes::KEY_Backspace: case enumKeyCodes::CONTROLLER_X: return this->backspace();
            case enumKeyCodes::KEY_Space: case enumKeyCodes::CONTROLLER_Y: return this->type(' ');
            case enumKeyCodes::CONTROLLER_LB: return this->toggleShift();
            case enumKeyCodes::CONTROLLER_B: return this->onClose(nullptr);
            default: break;
        }
        Popup::keyDown(key, timestamp);
    }

public:
    static bool isOpen() { return s_open; }

    static HandheldKeyboard* create(std::string const& title, std::string initial, size_t maxLen, std::string allowed,
                                    std::function<void(std::string const&)> onDone) {
        auto ret = new HandheldKeyboard();
        if (ret->init(title, std::move(initial), maxLen, std::move(allowed), std::move(onDone))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

static void openKeyboard(std::string const& title, std::string initial, std::function<void(std::string const&)> onDone,
                         size_t maxLen = 0, std::string allowed = "") {
    if (HandheldKeyboard::isOpen()) return;
    if (auto kb = HandheldKeyboard::create(title, std::move(initial), maxLen, std::move(allowed), std::move(onDone))) kb->show();
}

// ---------------------------------------------------------------------------
// Any text box: open the big keyboard instead of the system one
// ---------------------------------------------------------------------------

class $modify(HandheldTextInput, CCTextInputNode) {
    void onClickTrackNode(bool selected) {
        if (!selected || HandheldKeyboard::isOpen() || !keyboardWanted()) {
            return CCTextInputNode::onClickTrackNode(selected);
        }
        Ref<CCTextInputNode> self = this;
        size_t maxLen = m_maxLabelLength > 0 ? static_cast<size_t>(m_maxLabelLength) : 0;
        auto title = m_caption.empty() ? std::string("Type") : m_caption;
        openKeyboard(title, this->getString(), [self](std::string const& text) {
            self->setString(text);
            if (self->m_delegate) self->m_delegate->textChanged(self);
        }, maxLen, m_allowedChars);
    }
};

// ---------------------------------------------------------------------------
// Search screen: handheld search button
// ---------------------------------------------------------------------------

class $modify(HandheldSearchLayer, LevelSearchLayer) {
    bool init(int type) {
        if (!LevelSearchLayer::init(type)) return false;
        if (!m_searchInput) return true;

        auto spr = ButtonSprite::create("Type", "bigFont.fnt", "GJ_button_04.png", 0.8f);
        spr->setScale(0.55f);
        auto btn = CCMenuItemExt::createSpriteExtra(spr, [this](CCMenuItemSpriteExtra*) {
            openKeyboard("Search levels", m_searchInput->getString(), [this](std::string const& text) {
                m_searchInput->setString(text);
                this->onSearch(nullptr);
            }, 20);
        });
        btn->setID("handheld-search-button"_spr);

        auto parent = m_searchInput->getParent();
        auto world = parent ? parent->convertToWorldSpace(m_searchInput->getPosition()) : m_searchInput->getPosition();
        float inputW = m_searchInput->getScaledContentSize().width;
        if (inputW < 50.f) inputW = 300.f;

        auto menu = CCMenu::create();
        menu->setID("handheld-search-menu"_spr);
        menu->setPosition({ 0.f, 0.f });
        btn->setPosition({ std::max(world.x - inputW / 2 - 34.f, 70.f), world.y });
        menu->addChild(btn);
        this->addChild(menu, 10);
        return true;
    }
};

// ---------------------------------------------------------------------------
// Level lists: filter by name
// ---------------------------------------------------------------------------

class $modify(HandheldBrowser, LevelBrowserLayer) {
    struct Fields {
        std::string filter;
        Ref<CCArray> lastItems;
        CCLabelBMFont* label = nullptr;
        CCMenuItemSpriteExtra* clearBtn = nullptr;
    };

    bool init(GJSearchObject* object) {
        if (!LevelBrowserLayer::init(object)) return false;
        if (!Mod::get()->getSettingValue<bool>("list-search")) return true;

        auto win = CCDirector::sharedDirector()->getWinSize();
        auto menu = CCMenu::create();
        menu->setID("handheld-list-search"_spr);
        menu->setPosition({ 0.f, 0.f });
        this->addChild(menu, 20);

        CCNode* spr = CCSprite::createWithSpriteFrameName("gj_findBtn_001.png");
        if (spr) spr->setScale(0.75f);
        else {
            auto b = ButtonSprite::create("Find", "bigFont.fnt", "GJ_button_04.png", 0.8f);
            b->setScale(0.5f);
            spr = b;
        }
        auto btn = CCMenuItemExt::createSpriteExtra(spr, [this](CCMenuItemSpriteExtra*) {
            openKeyboard("Filter by name", m_fields->filter, [this](std::string const& text) {
                this->setFilter(text);
            }, 40);
        });
        btn->setPosition({ 26.f, win.height - 70.f });
        menu->addChild(btn);

        auto clearSpr = CCSprite::createWithSpriteFrameName("GJ_deleteIcon_001.png");
        if (clearSpr) {
            clearSpr->setScale(0.55f);
            m_fields->clearBtn = CCMenuItemExt::createSpriteExtra(clearSpr, [this](CCMenuItemSpriteExtra*) { this->setFilter(""); });
            m_fields->clearBtn->setPosition({ 26.f, win.height - 98.f });
            m_fields->clearBtn->setVisible(false);
            menu->addChild(m_fields->clearBtn);
        }

        m_fields->label = CCLabelBMFont::create("", "goldFont.fnt");
        m_fields->label->setAnchorPoint({ 0.f, 0.5f });
        m_fields->label->setPosition({ 44.f, win.height - 70.f });
        m_fields->label->setVisible(false);
        this->addChild(m_fields->label, 20);
        return true;
    }

    void setFilter(std::string text) {
        while (!text.empty() && text.back() == ' ') text.pop_back();
        m_fields->filter = text;
        if (m_fields->label) {
            m_fields->label->setString(fmt::format("\"{}\"", text).c_str());
            m_fields->label->limitLabelWidth(110.f, 0.45f, 0.2f);
            m_fields->label->setVisible(!text.empty());
        }
        if (m_fields->clearBtn) m_fields->clearBtn->setVisible(!text.empty());
        if (m_fields->lastItems) this->setupLevelBrowser(m_fields->lastItems);
    }

    // Your own / saved lists are filtered as a whole, not just the page you're on
    CCArray* everything() {
        if (!m_searchObject) return nullptr;
        int type = static_cast<int>(m_searchObject->m_searchType);
        int folder = m_searchObject->m_folder;
        switch (type) {
            case 98: return LocalLevelManager::get()->m_localLevels;          // My Levels
            case 99: return GameLevelManager::get()->getSavedLevels(false, folder); // Saved
            case 100: return GameLevelManager::get()->getSavedLevels(true, folder); // Favorites
            case 102: return LocalLevelManager::get()->m_localLists;          // My Lists
#ifndef GEODE_IS_IOS
            case 103: return GameLevelManager::get()->getSavedLevelLists(folder); // Saved Lists (not bound on iOS)
#endif
            default: return nullptr;
        }
    }

    void setupLevelBrowser(CCArray* items) {
        if (items != m_fields->lastItems.data()) m_fields->lastItems = items;
        auto needle = lower(m_fields->filter);
        if (needle.empty() || !items) return LevelBrowserLayer::setupLevelBrowser(items);

        auto source = this->everything();
        if (!source) source = items;
        auto out = CCArray::create();
        for (auto obj : CCArrayExt<CCObject*>(source)) {
            std::string name;
            if (auto lvl = typeinfo_cast<GJGameLevel*>(obj)) name = lvl->m_levelName;
            else if (auto list = typeinfo_cast<GJLevelList*>(obj)) name = list->m_listName;
            else continue;
            if (lower(name).find(needle) != std::string::npos) out->addObject(obj);
        }
        LevelBrowserLayer::setupLevelBrowser(out);
    }
};
