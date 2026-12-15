#include <Geode/Geode.hpp>
#include <Geode/modify/CCTextInputNode.hpp>
#include <Geode/modify/LevelSearchLayer.hpp>
#include <Geode/modify/LevelBrowserLayer.hpp>
#include <Geode/modify/CCKeyboardDispatcher.hpp>
#include <Geode/modify/CCMenuItem.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include "rumble.hpp"

using namespace geode::prelude;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

template <class T>
static T setting(char const* key) {
    return Mod::get()->getSettingValue<T>(key);
}

static bool controllerConnected() {
    return PlatformToolbox::isControllerConnected();
}

static bool keyboardWanted() {
    auto mode = setting<std::string>("keyboard-mode");
    if (mode == "Always") return true;
    if (mode == "Off") return false;
    return controllerConnected();
}

static std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

static std::string trim(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}

static bool inGameplay() {
    return PlayLayer::get() != nullptr || LevelEditorLayer::get() != nullptr;
}

// ----- Recent searches (saved between sessions) -----

static std::vector<std::string> recentSearches() {
    auto all = Mod::get()->getSavedValue<std::vector<std::string>>("recent-searches");
    size_t count = static_cast<size_t>(std::max<int64_t>(0, setting<int64_t>("recent-count")));
    if (all.size() > count) all.resize(count);
    return all;
}

static void rememberSearch(std::string text) {
    text = trim(text);
    if (text.empty()) return;
    auto all = Mod::get()->getSavedValue<std::vector<std::string>>("recent-searches");
    std::erase_if(all, [&](std::string const& s) { return lower(s) == lower(text); });
    all.insert(all.begin(), text);
    if (all.size() > 8) all.resize(8);
    Mod::get()->setSavedValue("recent-searches", all);
}

// ---------------------------------------------------------------------------
// The big on-screen keyboard (touch + controller)
// ---------------------------------------------------------------------------

struct KeyboardOptions {
    std::string title = "Type";
    std::string initial;
    size_t maxLen = 0;
    std::string allowed;          // empty = anything
    bool numpad = false;          // 0-9 pad (level IDs, numbers)
    std::vector<std::string> recent;
    std::function<void(std::string const&)> onDone;
};

class HandheldKeyboard : public Popup {
protected:
    static constexpr float W = 470.f;
    static constexpr float KEY_H = 30.f;
    static constexpr float GAP = 4.f;
    static constexpr char RECENT_MARK = '\x01';

    struct Key {
        std::string label; // one character, SHIFT / SPACE / DEL / CLEAR / DONE, or RECENT_MARK + text
        float width;
        CCScale9Sprite* bg = nullptr;
        CCLabelBMFont* text = nullptr;
    };

    std::vector<std::vector<Key>> m_rows;
    KeyboardOptions m_opts;
    std::string m_text;
    bool m_upper = false;
    int m_row = 0;
    int m_col = 0;
    float m_h = 285.f;
    CCLabelBMFont* m_display = nullptr;

    static inline bool s_open = false;

    static bool isRecent(Key const& k) { return !k.label.empty() && k.label[0] == RECENT_MARK; }

    void buildRows() {
        auto row = [](std::string chars, std::vector<std::string> extra = {}, float w = 38.f) {
            std::vector<Key> keys;
            for (char c : chars) keys.push_back({ std::string(1, c), w });
            for (auto& e : extra) keys.push_back({ e, w });
            return keys;
        };

        if (!m_opts.recent.empty()) {
            std::vector<Key> chips;
            for (auto& r : m_opts.recent) {
                float w = std::clamp(18.f + static_cast<float>(r.size()) * 7.f, 50.f, 120.f);
                chips.push_back({ std::string(1, RECENT_MARK) + r, w });
            }
            m_rows.push_back(std::move(chips));
        }

        if (m_opts.numpad) {
            m_rows.push_back(row("123", {}, 70.f));
            m_rows.push_back(row("456", {}, 70.f));
            m_rows.push_back(row("789", {}, 70.f));
            m_rows.push_back({ { "DEL", 70.f }, { "0", 70.f }, { "DONE", 70.f } });
            return;
        }
        m_rows.push_back(row("1234567890"));
        m_rows.push_back(row("qwertyuiop"));
        m_rows.push_back(row("asdfghjkl", { "-" }));
        m_rows.push_back(row("zxcvbnm", { ".", "!", "?" }));
        m_rows.push_back({ { "SHIFT", 70.f }, { "SPACE", 150.f }, { "DEL", 60.f }, { "CLEAR", 64.f }, { "DONE", 80.f } });
    }

    bool init(KeyboardOptions opts) {
        m_opts = std::move(opts);
        if (!m_opts.allowed.empty() && std::all_of(m_opts.allowed.begin(), m_opts.allowed.end(),
                [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) {
            m_opts.numpad = true;
        }
        this->buildRows();
        int keyRows = static_cast<int>(m_rows.size());
        m_h = 120.f + keyRows * (KEY_H + GAP);

        if (!Popup::init(W, m_h)) return false;
        this->setTitle(m_opts.title);
        m_text = m_opts.initial;
        s_open = true;

        // What you've typed so far
        auto box = CCScale9Sprite::create("square02b_001.png");
        box->setColor({ 0, 0, 0 });
        box->setOpacity(110);
        box->setContentSize({ W - 50.f, 34.f });
        box->setPosition({ W / 2, m_h - 62.f });
        m_mainLayer->addChild(box);

        m_display = CCLabelBMFont::create("", "bigFont.fnt");
        m_display->setPosition({ W / 2, m_h - 62.f });
        m_mainLayer->addChild(m_display);

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(menu);

        float y = m_h - 104.f;
        for (int r = 0; r < keyRows; r++) {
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

                bool recent = isRecent(k);
                auto shown = recent ? k.label.substr(1) : k.label;
                k.text = CCLabelBMFont::create(shown.c_str(), recent ? "chatFont.fnt" : "bigFont.fnt");
                k.text->limitLabelWidth(k.width - 8.f, recent ? 0.7f : (shown.size() == 1 ? 0.55f : 0.42f), 0.1f);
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

        // start on the first normal key row
        m_row = (!m_opts.recent.empty() && keyRows > 1) ? 1 : 0;
        if (!m_opts.numpad && m_row + 1 < keyRows) m_row += 1; // letters row, not digits
        m_col = 0;

        auto hint = CCLabelBMFont::create(m_opts.numpad
            ? "A: press   X: delete   Start: done   B: close"
            : "A: press   X: delete   Y: space   LB: shift   Start: done   B: close", "chatFont.fnt");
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
        if (m_opts.maxLen > 0 && m_text.size() >= m_opts.maxLen) return false;
        return m_opts.allowed.empty() || m_opts.allowed.find(c) != std::string::npos;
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
        if (m_opts.numpad) return;
        m_upper = !m_upper;
        this->refresh();
    }

    void finish() {
        auto done = m_opts.onDone;
        auto text = m_text;
        this->onClose(nullptr);
        if (done) done(text);
    }

    void pressSelected() {
        auto const& key = m_rows[m_row][m_col];
        auto const& label = key.label;
        if (isRecent(key)) { m_text = label.substr(1); return this->finish(); }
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
                if (isRecent(k)) col = { 70, 45, 100 };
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

    static HandheldKeyboard* create(KeyboardOptions opts) {
        auto ret = new HandheldKeyboard();
        if (ret->init(std::move(opts))) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

static void openKeyboard(KeyboardOptions opts) {
    if (HandheldKeyboard::isOpen()) return;
    if (auto kb = HandheldKeyboard::create(std::move(opts))) kb->show();
}

// ---------------------------------------------------------------------------
// Quick filters: one press for the common online lists
// ---------------------------------------------------------------------------

static void openSearch(GJSearchObject* obj) {
    CCDirector::get()->pushScene(CCTransitionFade::create(0.4f, LevelBrowserLayer::scene(obj)));
}

class QuickFilters : public Popup {
protected:
    bool init() {
        if (!Popup::init(400.f, 230.f)) return false;
        this->setTitle("Quick Filters");

        struct Preset {
            char const* name;
            std::function<GJSearchObject*()> make;
        };
        auto plain = [](SearchType t) { return [t] { return GJSearchObject::create(t); }; };
        auto filtered = [](std::function<void(GJSearchObject*)> set) {
            return [set] {
                auto obj = GJSearchObject::create(SearchType::Search, "");
                set(obj);
                return obj;
            };
        };
        std::vector<Preset> presets = {
            { "Featured", plain(SearchType::Featured) },
            { "Trending", plain(SearchType::Trending) },
            { "Recent", plain(SearchType::Recent) },
            { "Most Liked", plain(SearchType::MostLiked) },
            { "Awarded", plain(SearchType::Awarded) },
            { "Magic", plain(SearchType::Magic) },
            { "Demons", filtered([](GJSearchObject* o) { o->m_difficulty = "-2"; o->m_starFilter = true; }) },
            { "Epic", filtered([](GJSearchObject* o) { o->m_epicFilter = true; }) },
            { "Legendary", filtered([](GJSearchObject* o) { o->m_legendaryFilter = true; }) },
        };

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        m_mainLayer->addChild(menu);

        for (size_t i = 0; i < presets.size(); i++) {
            auto make = presets[i].make;
            auto spr = ButtonSprite::create(presets[i].name, 100, true, "bigFont.fnt", "GJ_button_04.png", 32.f, 0.6f);
            auto btn = CCMenuItemExt::createSpriteExtra(spr, [this, make](CCMenuItemSpriteExtra*) {
                auto obj = make();
                this->onClose(nullptr);
                openSearch(obj);
            });
            int col = static_cast<int>(i % 3);
            int row = static_cast<int>(i / 3);
            btn->setPosition({ 200.f + (col - 1) * 125.f, 160.f - row * 50.f });
            menu->addChild(btn);
        }
        return true;
    }

public:
    static QuickFilters* create() {
        auto ret = new QuickFilters();
        if (ret->init()) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

// ---------------------------------------------------------------------------
// Menu cursor: move through any menu with a controller
// ---------------------------------------------------------------------------

class MenuCursor : public CCObject {
    Ref<CCMenuItem> m_selected;
    Ref<CCDrawNode> m_draw;
    bool m_shown = false;
    float m_time = 0.f;

    // battery saver state
    double m_normalInterval = 0.0;
    bool m_saving = false;

public:
    static MenuCursor* get() {
        static MenuCursor* s = [] {
            auto c = new MenuCursor();
            c->m_draw = CCDrawNode::create();
            return c;
        }();
        return s;
    }

    static CCScene* scene() {
        auto s = CCDirector::get()->getRunningScene();
        if (!s || typeinfo_cast<CCTransitionScene*>(s)) return nullptr;
        return s;
    }

    // The front-most layer (a popup if one is open)
    CCNode* topLayer() {
        auto s = scene();
        if (!s) return nullptr;
        CCNode* best = nullptr;
        for (auto child : CCArrayExt<CCNode*>(s->getChildren())) {
            if (child == m_draw.data() || !child->isVisible()) continue;
            if (!best || child->getZOrder() >= best->getZOrder()) best = child;
        }
        return best;
    }

    static void collect(CCNode* node, std::vector<CCMenuItem*>& out) {
        if (!node || !node->isVisible()) return;
        if (auto menu = typeinfo_cast<CCMenu*>(node)) {
            if (!menu->isEnabled() || !menu->isTouchEnabled()) return;
            for (auto child : CCArrayExt<CCNode*>(menu->getChildren())) {
                auto item = typeinfo_cast<CCMenuItem*>(child);
                if (item && item->isVisible() && item->isEnabled()) out.push_back(item);
            }
            return;
        }
        if (auto children = node->getChildren()) {
            for (auto child : CCArrayExt<CCNode*>(children)) collect(child, out);
        }
    }

    static CCRect worldRect(CCMenuItem* item) {
        auto parent = item->getParent();
        auto bb = item->boundingBox();
        if (!parent) return bb;
        auto a = parent->convertToWorldSpace(bb.origin);
        auto b = parent->convertToWorldSpace(bb.origin + CCPoint(bb.size.width, bb.size.height));
        return { std::min(a.x, b.x), std::min(a.y, b.y), std::abs(b.x - a.x), std::abs(b.y - a.y) };
    }

    static CCPoint center(CCRect const& r) { return { r.getMidX(), r.getMidY() }; }

    std::vector<CCMenuItem*> items() {
        std::vector<CCMenuItem*> out;
        collect(this->topLayer(), out);
        auto win = CCDirector::get()->getWinSize();
        std::erase_if(out, [&](CCMenuItem* item) {
            auto c = center(worldRect(item));
            return c.x < 0 || c.y < 0 || c.x > win.width || c.y > win.height;
        });
        return out;
    }

    CCMenuItem* pickDefault(std::vector<CCMenuItem*> const& list) {
        auto win = CCDirector::get()->getWinSize();
        CCPoint mid = { win.width / 2, win.height / 2 };
        CCMenuItem* best = nullptr;
        float bestD = 1e9f;
        for (auto item : list) {
            float d = ccpDistance(center(worldRect(item)), mid);
            if (d < bestD) { bestD = d; best = item; }
        }
        return best;
    }

    bool active() {
        return setting<bool>("controller-cursor") && controllerConnected() && !inGameplay()
            && !HandheldKeyboard::isOpen() && scene() != nullptr;
    }

    void hide() {
        if (m_draw->getParent()) m_draw->removeFromParentAndCleanup(false);
    }

    void move(float dx, float dy) {
        auto list = this->items();
        if (list.empty()) return;
        if (!m_selected || std::find(list.begin(), list.end(), m_selected.data()) == list.end()) {
            m_selected = this->pickDefault(list);
            return;
        }
        auto from = center(worldRect(m_selected));
        CCMenuItem* best = nullptr;
        float bestScore = 1e9f;
        for (auto item : list) {
            if (item == m_selected.data()) continue;
            auto d = center(worldRect(item)) - from;
            float along = d.x * dx + d.y * dy;
            if (along <= 4.f) continue;
            float across = std::abs(d.x * dy - d.y * dx);
            float score = along + across * 2.2f;
            if (score < bestScore) { bestScore = score; best = item; }
        }
        if (best) m_selected = best;
    }

    // Returns true when the key was used by the cursor
    bool handle(enumKeyCodes key) {
        if (!this->active()) return false;
        float dx = 0, dy = 0;
        switch (key) {
            case enumKeyCodes::CONTROLLER_Up: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_UP: dy = 1; break;
            case enumKeyCodes::CONTROLLER_Down: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_DOWN: dy = -1; break;
            case enumKeyCodes::CONTROLLER_Left: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_LEFT: dx = -1; break;
            case enumKeyCodes::CONTROLLER_Right: case enumKeyCodes::CONTROLLER_LTHUMBSTICK_RIGHT: dx = 1; break;
            case enumKeyCodes::CONTROLLER_A: {
                if (!m_shown || !m_selected) return false;
                Ref<CCMenuItem> item = m_selected;
                item->selected();
                item->unselected();
                item->activate();
                return true;
            }
            default: return false;
        }
        if (!m_shown) {
            m_shown = true;
            auto list = this->items();
            if (!m_selected || std::find(list.begin(), list.end(), m_selected.data()) == list.end()) {
                m_selected = this->pickDefault(list);
            }
            return true;
        }
        this->move(dx, dy);
        return true;
    }

    void batterySaver() {
        auto dir = CCDirector::get();
        bool on = setting<bool>("battery-saver");
        double want = 1.0 / static_cast<double>(std::max<int64_t>(15, setting<int64_t>("menu-fps")));
        if (!on || inGameplay()) {
            if (m_saving) {
                dir->setAnimationInterval(m_normalInterval);
                m_saving = false;
            }
            return;
        }
        if (!m_saving) {
            double cur = dir->getAnimationInterval();
            if (cur < want) {
                m_normalInterval = cur;
                dir->setAnimationInterval(want);
                m_saving = true;
            }
        }
    }

    void tick(float dt) {
        this->batterySaver();
        m_time += dt;
        if (!this->active() || !m_shown) {
            if (!controllerConnected()) m_shown = false;
            return this->hide();
        }
        auto list = this->items();
        if (!m_selected || std::find(list.begin(), list.end(), m_selected.data()) == list.end()) {
            m_selected = this->pickDefault(list);
        }
        auto s = scene();
        if (!m_selected || !s) return this->hide();

        if (m_draw->getParent() != s) {
            this->hide();
            s->addChild(m_draw, 100000);
        }
        m_draw->clear();
        auto r = worldRect(m_selected);
        float pad = 3.f;
        CCPoint a = { r.getMinX() - pad, r.getMinY() - pad };
        CCPoint b = { r.getMaxX() + pad, r.getMinY() - pad };
        CCPoint c = { r.getMaxX() + pad, r.getMaxY() + pad };
        CCPoint d = { r.getMinX() - pad, r.getMaxY() + pad };
        float pulse = 0.65f + 0.35f * std::sin(m_time * 6.f);
        ccColor4F col = { 1.f, 0.85f, 0.1f, pulse };
        m_draw->drawSegment(a, b, 1.6f, col);
        m_draw->drawSegment(b, c, 1.6f, col);
        m_draw->drawSegment(c, d, 1.6f, col);
        m_draw->drawSegment(d, a, 1.6f, col);
    }
};

$on_mod(Loaded) {
    CCDirector::get()->getScheduler()->scheduleSelector(
        schedule_selector(MenuCursor::tick), MenuCursor::get(), 0.f, false);
}

// ----- Every controller button goes through here first -----

static CCScrollLayerExt* findScroll(CCNode* node) {
    if (!node || !node->isVisible()) return nullptr;
    if (auto s = typeinfo_cast<CCScrollLayerExt*>(node)) return s;
    if (auto children = node->getChildren()) {
        for (auto child : CCArrayExt<CCNode*>(children)) {
            if (auto s = findScroll(child)) return s;
        }
    }
    return nullptr;
}

static bool handleControllerKey(enumKeyCodes key) {
    if (inGameplay() || HandheldKeyboard::isOpen()) return false;
    auto cursor = MenuCursor::get();

    if ((key == enumKeyCodes::CONTROLLER_LB || key == enumKeyCodes::CONTROLLER_RB) && setting<bool>("page-buttons")) {
        if (auto browser = typeinfo_cast<LevelBrowserLayer*>(cursor->topLayer())) {
            bool next = key == enumKeyCodes::CONTROLLER_RB;
            auto arrow = next ? browser->m_rightArrow : browser->m_leftArrow;
            if (arrow && arrow->isVisible()) {
                if (next) browser->onNextPage(nullptr);
                else browser->onPrevPage(nullptr);
            }
            return true;
        }
    }

    if ((key == enumKeyCodes::CONTROLLER_RTHUMBSTICK_UP || key == enumKeyCodes::CONTROLLER_RTHUMBSTICK_DOWN)
        && setting<bool>("stick-scroll")) {
        if (auto scroll = findScroll(cursor->topLayer())) {
            scroll->scrollLayer(key == enumKeyCodes::CONTROLLER_RTHUMBSTICK_DOWN ? 40.f : -40.f);
            return true;
        }
    }

    return cursor->handle(key);
}

class $modify(HandheldDispatcher, CCKeyboardDispatcher) {
    bool dispatchKeyboardMSG(enumKeyCodes key, bool down, bool repeat, double time) {
        if (down && handleControllerKey(key)) return true;
        return CCKeyboardDispatcher::dispatchKeyboardMSG(key, down, repeat, time);
    }
};

// ---------------------------------------------------------------------------
// Bigger tap areas (same look, easier to hit)
// ---------------------------------------------------------------------------

class $modify(HandheldMenuItem, CCMenuItem) {
    CCRect rect() {
        auto r = CCMenuItem::rect();
        float f = static_cast<float>(setting<double>("tap-area"));
        if (f <= 1.001f) return r;
        float dw = r.size.width * (f - 1.f) / 2.f;
        float dh = r.size.height * (f - 1.f) / 2.f;
        return { r.origin.x - dw, r.origin.y - dh, r.size.width + dw * 2.f, r.size.height + dh * 2.f };
    }
};

// ---------------------------------------------------------------------------
// Rumble when you die or win
// ---------------------------------------------------------------------------

class $modify(HandheldPlayLayer, PlayLayer) {
    void destroyPlayer(PlayerObject* player, GameObject* object) {
        bool wasDead = player && player->m_isDead;
        PlayLayer::destroyPlayer(player, object);
        if (player && !wasDead && player->m_isDead && object != m_anticheatSpike && setting<bool>("rumble")) {
            hhRumble(0.6f, 220);
        }
    }

    void levelComplete() {
        PlayLayer::levelComplete();
        if (setting<bool>("rumble")) hhRumble(0.35f, 450);
    }
};

// ---------------------------------------------------------------------------
// Any text box: open the big keyboard instead of the system one
// ---------------------------------------------------------------------------

class $modify(HandheldTextInput, CCTextInputNode) {
    void onClickTrackNode(bool selected) {
        if (!selected || HandheldKeyboard::isOpen() || !keyboardWanted()) {
            return CCTextInputNode::onClickTrackNode(selected);
        }
        Ref<CCTextInputNode> self = this;
        KeyboardOptions opts;
        opts.title = m_caption.empty() ? std::string("Type") : m_caption;
        opts.initial = this->getString();
        opts.maxLen = m_maxLabelLength > 0 ? static_cast<size_t>(m_maxLabelLength) : 0;
        opts.allowed = m_allowedChars;
        opts.onDone = [self](std::string const& text) {
            self->setString(text);
            if (self->m_delegate) self->m_delegate->textChanged(self);
        };
        openKeyboard(std::move(opts));
    }
};

// ---------------------------------------------------------------------------
// Search screen: Type / ID / Quick buttons
// ---------------------------------------------------------------------------

class $modify(HandheldSearchLayer, LevelSearchLayer) {
    void runSearch(std::string const& text) {
        rememberSearch(text);
        m_searchInput->setString(text);
        this->onSearch(nullptr);
    }

    bool init(int type) {
        if (!LevelSearchLayer::init(type)) return false;
        if (!m_searchInput) return true;

        auto button = [](char const* text, std::function<void()> cb) {
            auto spr = ButtonSprite::create(text, "bigFont.fnt", "GJ_button_04.png", 0.8f);
            spr->setScale(0.55f);
            return CCMenuItemExt::createSpriteExtra(spr, [cb](CCMenuItemSpriteExtra*) { cb(); });
        };

        auto typeBtn = button("Type", [this] {
            KeyboardOptions opts;
            opts.title = "Search levels";
            opts.initial = m_searchInput->getString();
            opts.maxLen = 20;
            opts.recent = recentSearches();
            opts.onDone = [this](std::string const& text) { this->runSearch(text); };
            openKeyboard(std::move(opts));
        });
        typeBtn->setID("handheld-type-button"_spr);

        auto idBtn = button("ID", [this] {
            KeyboardOptions opts;
            opts.title = "Level ID";
            opts.maxLen = 10;
            opts.allowed = "0123456789";
            opts.onDone = [this](std::string const& text) { if (!text.empty()) this->runSearch(text); };
            openKeyboard(std::move(opts));
        });
        idBtn->setID("handheld-id-button"_spr);

        auto quickBtn = button("Quick", [] {
            if (auto p = QuickFilters::create()) p->show();
        });
        quickBtn->setID("handheld-quick-button"_spr);

        auto parent = m_searchInput->getParent();
        auto world = parent ? parent->convertToWorldSpace(m_searchInput->getPosition()) : m_searchInput->getPosition();
        float inputW = m_searchInput->getScaledContentSize().width;
        if (inputW < 50.f) inputW = 300.f;

        auto menu = CCMenu::create();
        menu->setID("handheld-search-menu"_spr);
        menu->setPosition({ 0.f, 0.f });
        typeBtn->setPosition({ std::max(world.x - inputW / 2 - 34.f, 70.f), world.y });
        menu->addChild(typeBtn);

        // ID and Quick sit in the bottom-left corner
        idBtn->setPosition({ 34.f, 26.f });
        quickBtn->setPosition({ 92.f, 26.f });
        menu->addChild(idBtn);
        menu->addChild(quickBtn);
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
        if (!setting<bool>("list-search")) return true;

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
            KeyboardOptions opts;
            opts.title = "Filter by name";
            opts.initial = m_fields->filter;
            opts.maxLen = 40;
            opts.onDone = [this](std::string const& text) { this->setFilter(text); };
            openKeyboard(std::move(opts));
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
        text = trim(text);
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
            case 98: return LocalLevelManager::get()->m_localLevels;                  // My Levels
            case 99: return GameLevelManager::get()->getSavedLevels(false, folder);   // Saved
            case 100: return GameLevelManager::get()->getSavedLevels(true, folder);   // Favorites
            case 102: return LocalLevelManager::get()->m_localLists;                  // My Lists
#ifndef GEODE_IS_IOS
            case 103: return GameLevelManager::get()->getSavedLevelLists(folder);     // Saved Lists (not bound on iOS)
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
