#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <algorithm>

using namespace geode::prelude;

// ---------- Macro data ----------

struct Input {
    int frame;
    int button;   // 1 = jump, 2 = left, 3 = right
    bool down;
    bool p1;
};

enum class State { Off, Recording, Playing };

struct Bot {
    State state = State::Off;
    std::vector<Input> inputs;
    size_t index = 0;
    bool injecting = false;
    int levelID = 0;

    static Bot& get() {
        static Bot b;
        return b;
    }

    auto pathFor(int id, bool autosave = false) {
        return Mod::get()->getSaveDir() / "macros" /
            fmt::format(autosave ? "{}.autosave.json" : "{}.json", id);
    }

    bool save(int id, bool autosave = false) {
        auto dir = Mod::get()->getSaveDir() / "macros";
        (void)file::createDirectoryAll(dir);

        auto arr = matjson::Value::array();
        for (auto& in : inputs) {
            arr.push(matjson::makeObject({
                {"f", in.frame},
                {"b", in.button},
                {"d", in.down},
                {"p1", in.p1},
            }));
        }
        auto root = matjson::makeObject({
            {"version", 1},
            {"level", id},
            {"inputs", arr},
        });
        return file::writeString(pathFor(id, autosave), root.dump()).isOk();
    }

    // loads the finished macro, or falls back to the autosave
    bool load(int id) {
        auto res = file::readJson(pathFor(id));
        if (!res) res = file::readJson(pathFor(id, true));
        if (!res) return false;
        auto json = res.unwrap();

        inputs.clear();
        for (auto& v : json["inputs"]) {
            inputs.push_back({
                (int)v["f"].asInt().unwrapOr(0),
                (int)v["b"].asInt().unwrapOr(1),
                v["d"].asBool().unwrapOr(false),
                v["p1"].asBool().unwrapOr(true),
            });
        }
        std::stable_sort(inputs.begin(), inputs.end(),
            [](Input const& a, Input const& b) { return a.frame < b.frame; });
        index = 0;
        return true;
    }

    // first input at or after frame f
    void seek(int f) {
        index = std::lower_bound(inputs.begin(), inputs.end(), f,
            [](Input const& in, int fr) { return in.frame < fr; }) - inputs.begin();
    }
};

static int currentFrame(GJBaseGameLayer* layer) {
    return layer->m_gameState.m_currentProgress;
}

// ---------- Input recording / playback ----------

class $modify(BotGameLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        auto& b = Bot::get();

        if (!b.injecting && PlayLayer::get()) {
            if (b.state == State::Playing && Mod::get()->getSettingValue<bool>("block-input")) {
                return; // keep the showcase clean
            }
            if (b.state == State::Recording) {
                b.inputs.push_back({currentFrame(this), button, down, isPlayer1});
            }
        }
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    // Runs once per physics tick in 2.2091 — perfect for frame-exact playback
    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto& b = Bot::get();
        if (b.state == State::Playing && PlayLayer::get()) {
            int f = currentFrame(this);
            while (b.index < b.inputs.size() && b.inputs[b.index].frame <= f) {
                auto in = b.inputs[b.index++];
                b.injecting = true;
                this->handleButton(in.down, in.button, in.p1);
                b.injecting = false;
            }
        }
        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
    }
};

// ---------- Level hooks ----------

class $modify(BotPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* status = nullptr;
    };

    bool init(GJGameLevel* level, bool dontCreateObjects) {
        if (!PlayLayer::init(level, dontCreateObjects)) return false;

        auto& b = Bot::get();
        int id = level->m_levelID.value();
        if (id != b.levelID) {
            b.levelID = id;
            b.inputs.clear();
            b.state = State::Off;
            if (Mod::get()->getSettingValue<bool>("auto-load") && b.load(id)) {
                Notification::create("Macro loaded", NotificationIcon::Success)->show();
            }
        }
        b.index = 0;

        auto win = CCDirector::get()->getWinSize();
        auto label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setScale(0.4f);
        label->setAnchorPoint({0.f, 0.f});
        label->setPosition({5.f, 5.f});
        label->setOpacity(180);
        label->setZOrder(999);
        this->addChild(label);
        m_fields->status = label;
        return true;
    }

    void resetLevel() {
        PlayLayer::resetLevel();
        auto& b = Bot::get();
        int f = currentFrame(this);

        if (b.state == State::Recording) {
            // practice mode: throw away inputs after the checkpoint
            std::erase_if(b.inputs, [f](Input const& in) { return in.frame >= f; });
            if (!b.inputs.empty()) b.save(b.levelID, true); // backup on every respawn
        }
        else if (b.state == State::Playing) {
            b.seek(f);
        }
    }

    void levelComplete() {
        auto& b = Bot::get();
        if (b.state == State::Recording && !b.inputs.empty()) {
            bool ok = b.save(b.levelID);
            b.state = State::Off;
            Notification::create(ok ? "Macro auto-saved!" : "Auto-save failed",
                ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
        }
        PlayLayer::levelComplete();
    }

    void onQuit() {
        auto& b = Bot::get();
        if (b.state == State::Recording && !b.inputs.empty()) {
            b.save(b.levelID, true);
            Notification::create("Recording backed up", NotificationIcon::Info)->show();
        }
        PlayLayer::onQuit();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto label = m_fields->status;
        if (!label) return;

        auto& b = Bot::get();
        bool show = b.state == State::Recording && Mod::get()->getSettingValue<bool>("show-status");
        label->setVisible(show);
        if (show) {
            label->setString(fmt::format("REC  {} inputs", b.inputs.size()).c_str());
        }
    }
};

// ---------- Pause menu buttons ----------

class $modify(BotPauseLayer, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();

        auto win = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({win.width / 2, 30.f});
        menu->setLayout(RowLayout::create()->setGap(6.f));
        menu->setContentSize({win.width - 40.f, 30.f});
        menu->setID("showcase-bot-menu"_spr);

        auto add = [&](char const* text, char const* bg, SEL_MenuHandler cb) {
            auto spr = ButtonSprite::create(text, "goldFont.fnt", bg, 0.7f);
            spr->setScale(0.7f);
            menu->addChild(CCMenuItemSpriteExtra::create(spr, this, cb));
        };

        add("Record", "GJ_button_06.png", menu_selector(BotPauseLayer::onBotRecord));
        add("Play",   "GJ_button_01.png", menu_selector(BotPauseLayer::onBotPlay));
        add("Off",    "GJ_button_04.png", menu_selector(BotPauseLayer::onBotOff));
        add("Save",   "GJ_button_02.png", menu_selector(BotPauseLayer::onBotSave));
        add("Load",   "GJ_button_03.png", menu_selector(BotPauseLayer::onBotLoad));

        menu->updateLayout();
        this->addChild(menu);
    }

    void onBotRecord(CCObject*) {
        auto& b = Bot::get();
        b.inputs.clear();
        b.index = 0;
        b.state = State::Recording;
        Notification::create("Recording from restart", NotificationIcon::Info)->show();
        this->onRestart(nullptr);
    }

    void onBotPlay(CCObject*) {
        auto& b = Bot::get();
        if (b.inputs.empty()) {
            Notification::create("No macro loaded!", NotificationIcon::Error)->show();
            return;
        }
        b.state = State::Playing;
        b.index = 0;
        this->onRestart(nullptr);
    }

    void onBotOff(CCObject*) {
        Bot::get().state = State::Off;
        Notification::create("Bot off", NotificationIcon::Info)->show();
    }

    void onBotSave(CCObject*) {
        auto& b = Bot::get();
        if (b.inputs.empty()) {
            Notification::create("Nothing to save", NotificationIcon::Error)->show();
            return;
        }
        bool ok = b.save(b.levelID);
        Notification::create(ok ? "Macro saved" : "Save failed",
            ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
    }

    void onBotLoad(CCObject*) {
        auto& b = Bot::get();
        bool ok = b.load(b.levelID);
        if (ok) b.state = State::Off;
        Notification::create(ok ? "Macro loaded" : "No macro for this level",
            ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
    }
};
