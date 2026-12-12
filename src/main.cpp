#include <Geode/Geode.hpp>
#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/LevelInfoLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>

using namespace geode::prelude;

// ---------------------------------------------------------------- data

static constexpr int TIER_COUNT = 11;
static char const* TIER_NAMES[TIER_COUNT] = {
    "Auto", "Easy", "Normal", "Hard", "Harder", "Insane",
    "Easy Demon", "Medium Demon", "Hard Demon", "Insane Demon", "Extreme Demon"
};
static ccColor3B const TIER_COLORS[TIER_COUNT] = {
    {255, 220, 60}, {80, 200, 255}, {90, 220, 90}, {255, 170, 40}, {255, 110, 110}, {255, 80, 200},
    {170, 130, 255}, {200, 110, 255}, {230, 70, 70}, {255, 60, 140}, {160, 20, 40}
};
// frame names are best-effort; missing frames just fall back to no icon
static char const* TIER_FRAMES[TIER_COUNT] = {
    "diffIcon_auto_btn_001.png", "diffIcon_01_btn_001.png", "diffIcon_02_btn_001.png",
    "diffIcon_03_btn_001.png", "diffIcon_04_btn_001.png", "diffIcon_05_btn_001.png",
    "diffIcon_07_btn_001.png", "diffIcon_08_btn_001.png", "diffIcon_06_btn_001.png",
    "diffIcon_09_btn_001.png", "diffIcon_10_btn_001.png"
};

struct RankedLevel {
    int id = 0;
    std::string name;
    std::string creator;
};

// tiers[t] is ordered hardest (index 0) -> easiest
using Tiers = std::array<std::vector<RankedLevel>, TIER_COUNT>;

static std::string clean(std::string s) {
    for (auto& c : s) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return s;
}

static Tiers loadTiers() {
    Tiers t;
    auto raw = Mod::get()->getSavedValue<std::string>("ranking", "");
    size_t pos = 0;
    while (pos < raw.size()) {
        auto end = raw.find('\n', pos);
        if (end == std::string::npos) end = raw.size();
        auto line = raw.substr(pos, end - pos);
        pos = end + 1;

        std::vector<std::string> f;
        size_t p = 0;
        while (true) {
            auto q = line.find('\t', p);
            if (q == std::string::npos) { f.push_back(line.substr(p)); break; }
            f.push_back(line.substr(p, q - p));
            p = q + 1;
        }
        if (f.size() < 4) continue;
        int tier = std::atoi(f[0].c_str());
        if (tier < 0 || tier >= TIER_COUNT) continue;
        t[tier].push_back({std::atoi(f[1].c_str()), f[2], f[3]});
    }
    return t;
}

static void saveTiers(Tiers const& t) {
    std::string out;
    for (int i = 0; i < TIER_COUNT; i++)
        for (auto const& l : t[i])
            out += fmt::format("{}\t{}\t{}\t{}\n", i, l.id, clean(l.name), clean(l.creator));
    Mod::get()->setSavedValue<std::string>("ranking", out);
}

static void removeLevel(Tiers& t, int id) {
    for (auto& v : t)
        std::erase_if(v, [id](RankedLevel const& l) { return l.id == id; });
}

// m_levelID may be a plain int or a wrapped value depending on version
template <class T>
static int toInt(T const& v) {
    if constexpr (requires { v.value(); }) return static_cast<int>(v.value());
    else return static_cast<int>(v);
}

// ---------------------------------------------------------------- ui helpers

static CCLabelBMFont* makeLabel(std::string const& text, char const* font, float maxW, float scale) {
    auto l = CCLabelBMFont::create(text.c_str(), font);
    l->limitLabelWidth(maxW, scale, 0.15f);
    return l;
}

static CCSprite* safeFrame(char const* name) {
    if (CCSpriteFrameCache::sharedSpriteFrameCache()->spriteFrameByName(name))
        return CCSprite::createWithSpriteFrameName(name);
    return nullptr;
}

static CCNode* makePill(std::string const& text, float w, float h, ccColor3B color, float textScale = 0.5f) {
    auto node = CCNode::create();
    node->setContentSize({w, h});
    node->setAnchorPoint({0.5f, 0.5f});
    auto bg = CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
    bg->setContentSize({w, h});
    bg->setColor(color);
    bg->setPosition({w / 2, h / 2});
    node->addChild(bg);
    auto l = makeLabel(text, "bigFont.fnt", w - 12.f, textScale);
    l->setPosition({w / 2, h / 2});
    node->addChild(l);
    return node;
}

// ---------------------------------------------------------------- ranking flow popups

class ComparePopup;

class RankPopup : public Popup {
public:
    static RankPopup* create(RankedLevel info) {
        auto ret = new RankPopup();
        if (ret->init(std::move(info))) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }

protected:
    RankedLevel m_info;

    bool init(RankedLevel info) {
        if (!Popup::init(380.f, 270.f)) return false;
        m_info = std::move(info);
        this->setTitle("How hard is it?");

        auto size = m_size;
        auto name = makeLabel(fmt::format("{} by {}", m_info.name, m_info.creator), "goldFont.fnt", size.width - 40.f, 0.6f);
        name->setPosition({size.width / 2, size.height - 52.f});
        m_mainLayer->addChild(name);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);

        // 3 columns, easiest at top-left, hardest at bottom-right
        float const bw = 108.f, bh = 32.f, gx = 6.f, gy = 6.f;
        float const startX = size.width / 2 - (bw + gx);
        float const startY = size.height - 90.f;
        for (int i = 0; i < TIER_COUNT; i++) {
            int col = i % 3, row = i / 3;
            auto btn = CCMenuItemSpriteExtra::create(
                makePill(TIER_NAMES[i], bw, bh, TIER_COLORS[i], 0.45f), this, menu_selector(RankPopup::onTier));
            btn->setTag(i);
            btn->setPosition({startX + col * (bw + gx), startY - row * (bh + gy)});
            menu->addChild(btn);
        }
        return true;
    }

    void onTier(CCObject* sender);
};

class ComparePopup : public Popup {
public:
    static ComparePopup* create(RankedLevel info, int tier, std::vector<RankedLevel> cand, int lo, int hi) {
        auto ret = new ComparePopup();
        if (ret->init(std::move(info), tier, std::move(cand), lo, hi)) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }

    static void finish(RankedLevel const& info, int tier, int pos) {
        auto t = loadTiers();
        removeLevel(t, info.id);
        auto& v = t[tier];
        pos = std::clamp(pos, 0, static_cast<int>(v.size()));
        v.insert(v.begin() + pos, info);
        saveTiers(t);
        Notification::create(fmt::format("Ranked in {}", TIER_NAMES[tier]), NotificationIcon::Success)->show();
    }

protected:
    RankedLevel m_info;
    int m_tier = 0, m_lo = 0, m_hi = 0;
    std::vector<RankedLevel> m_cand;

    bool init(RankedLevel info, int tier, std::vector<RankedLevel> cand, int lo, int hi) {
        if (!Popup::init(340.f, 220.f)) return false;
        m_info = std::move(info); m_tier = tier; m_cand = std::move(cand); m_lo = lo; m_hi = hi;
        this->setTitle(TIER_NAMES[tier]);

        int mid = (lo + hi) / 2;
        auto const& other = m_cand[mid];
        auto size = m_size;

        auto q = makeLabel("Is this level...", "bigFont.fnt", size.width - 40.f, 0.5f);
        q->setPosition({size.width / 2, size.height - 56.f});
        m_mainLayer->addChild(q);

        auto a = makeLabel(m_info.name, "goldFont.fnt", size.width - 40.f, 0.9f);
        a->setPosition({size.width / 2, size.height - 84.f});
        m_mainLayer->addChild(a);

        auto b = makeLabel("...harder or easier than", "bigFont.fnt", size.width - 40.f, 0.5f);
        b->setPosition({size.width / 2, size.height - 112.f});
        m_mainLayer->addChild(b);

        auto c = makeLabel(fmt::format("{} by {}", other.name, other.creator), "goldFont.fnt", size.width - 40.f, 0.9f);
        c->setPosition({size.width / 2, size.height - 140.f});
        m_mainLayer->addChild(c);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu);

        auto harder = CCMenuItemSpriteExtra::create(
            makePill("Harder", 120.f, 36.f, {200, 60, 60}, 0.6f), this, menu_selector(ComparePopup::onAnswer));
        harder->setTag(1);
        harder->setPosition({size.width / 2 - 70.f, 34.f});
        menu->addChild(harder);

        auto easier = CCMenuItemSpriteExtra::create(
            makePill("Easier", 120.f, 36.f, {60, 160, 80}, 0.6f), this, menu_selector(ComparePopup::onAnswer));
        easier->setTag(0);
        easier->setPosition({size.width / 2 + 70.f, 34.f});
        menu->addChild(easier);
        return true;
    }

    void onAnswer(CCObject* sender) {
        bool harder = static_cast<CCNode*>(sender)->getTag() == 1;
        int mid = (m_lo + m_hi) / 2;
        int lo = m_lo, hi = m_hi;
        if (harder) hi = mid;      // goes above the compared level
        else lo = mid + 1;         // goes below it

        auto info = m_info;
        int tier = m_tier;
        auto cand = m_cand;
        this->onClose(nullptr);

        if (lo >= hi) {
            finish(info, tier, lo);
        } else {
            ComparePopup::create(info, tier, cand, lo, hi)->show();
        }
    }
};

void RankPopup::onTier(CCObject* sender) {
    int tier = static_cast<CCNode*>(sender)->getTag();
    auto t = loadTiers();
    std::vector<RankedLevel> cand;
    for (auto const& l : t[tier])
        if (l.id != m_info.id) cand.push_back(l);

    auto info = m_info;
    this->onClose(nullptr);

    if (cand.empty()) ComparePopup::finish(info, tier, 0);
    else ComparePopup::create(info, tier, cand, 0, static_cast<int>(cand.size()))->show();
}

// ---------------------------------------------------------------- list screen

class RankListLayer : public CCLayer {
protected:
    ScrollLayer* m_scroll = nullptr;
    std::vector<RankedLevel> m_flat;
    float m_listW = 340.f, m_listH = 210.f;

    bool init() override {
        if (!CCLayer::init()) return false;
        this->setKeypadEnabled(true);

        auto win = CCDirector::sharedDirector()->getWinSize();

        auto bg = CCSprite::create("GJ_gradientBG.png");
        bg->setAnchorPoint({0, 0});
        bg->setScaleX(win.width / bg->getContentWidth());
        bg->setScaleY(win.height / bg->getContentHeight());
        bg->setColor({30, 40, 90});
        bg->setZOrder(-10);
        this->addChild(bg);

        auto title = CCLabelBMFont::create("My Level Ranking", "goldFont.fnt");
        title->setPosition({win.width / 2, win.height - 22.f});
        this->addChild(title);

        auto panel = CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
        panel->setColor({0, 0, 0});
        panel->setOpacity(110);
        panel->setContentSize({m_listW + 10.f, m_listH + 10.f});
        panel->setPosition({win.width / 2, win.height / 2 - 12.f});
        this->addChild(panel);

        m_scroll = ScrollLayer::create({m_listW, m_listH});
        m_scroll->setPosition({win.width / 2 - m_listW / 2, win.height / 2 - 12.f - m_listH / 2});
        this->addChild(m_scroll);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        this->addChild(menu, 5);
        CCNode* arrow = safeFrame("GJ_arrow_01_001.png");
        if (!arrow) arrow = makePill("Back", 50.f, 24.f, {60, 120, 60});
        auto back = CCMenuItemSpriteExtra::create(arrow, this, menu_selector(RankListLayer::onBack));
        back->setPosition({25.f, win.height - 25.f});
        menu->addChild(back);

        this->refresh();
        return true;
    }

    void refresh() {
        auto content = m_scroll->m_contentLayer;
        content->removeAllChildrenWithCleanup(true);
        content->setLayout(
            ColumnLayout::create()
                ->setAxisReverse(true)
                ->setAxisAlignment(AxisAlignment::End)
                ->setAutoGrowAxis(m_listH)
                ->setGap(4.f));

        m_flat.clear();
        auto t = loadTiers();
        int rank = 0;
        for (int tier = TIER_COUNT - 1; tier >= 0; tier--) {
            if (t[tier].empty()) continue;

            auto header = CCNode::create();
            header->setContentSize({m_listW, 20.f});
            auto hl = makeLabel(fmt::format("{} ({})", TIER_NAMES[tier], t[tier].size()), "bigFont.fnt", 200.f, 0.5f);
            hl->setColor(TIER_COLORS[tier]);
            hl->setAnchorPoint({0, 0.5f});
            hl->setPosition({10.f, 10.f});
            header->addChild(hl);
            content->addChild(header);

            for (auto const& lvl : t[tier]) {
                rank++;
                int idx = static_cast<int>(m_flat.size());
                m_flat.push_back(lvl);
                content->addChild(makeCell(lvl, tier, rank, idx));
            }
        }
        if (m_flat.empty()) {
            auto empty = CCNode::create();
            empty->setContentSize({m_listW, m_listH});
            auto l = makeLabel("Nothing ranked yet! Open a level and press Rank.", "bigFont.fnt", m_listW - 30.f, 0.5f);
            l->setPosition({m_listW / 2, m_listH / 2});
            empty->addChild(l);
            content->addChild(empty);
        }
        content->updateLayout();
        m_scroll->moveToTop();
    }

    CCNode* makeCell(RankedLevel const& lvl, int tier, int rank, int idx) {
        float h = 36.f;
        auto cell = CCNode::create();
        cell->setContentSize({m_listW, h});

        auto bg = CCScale9Sprite::create("square02b_001.png", {0, 0, 80, 80});
        bg->setContentSize({m_listW, h});
        bg->setColor({20, 20, 40});
        bg->setOpacity(150);
        bg->setPosition({m_listW / 2, h / 2});
        cell->addChild(bg);

        auto num = makeLabel(fmt::format("#{}", rank), "goldFont.fnt", 34.f, 0.5f);
        num->setPosition({22.f, h / 2});
        cell->addChild(num);

        float textX = 48.f;
        if (auto face = safeFrame(TIER_FRAMES[tier])) {
            face->setScale(std::min(0.55f, 28.f / std::max(1.f, face->getContentHeight())));
            face->setPosition({58.f, h / 2});
            cell->addChild(face);
            textX = 80.f;
        }

        auto name = makeLabel(lvl.name, "bigFont.fnt", m_listW - textX - 90.f, 0.5f);
        name->setAnchorPoint({0, 0.5f});
        name->setPosition({textX, h / 2 + 6.f});
        cell->addChild(name);

        auto by = makeLabel("by " + lvl.creator, "goldFont.fnt", m_listW - textX - 90.f, 0.4f);
        by->setAnchorPoint({0, 0.5f});
        by->setPosition({textX, h / 2 - 8.f});
        cell->addChild(by);

        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        cell->addChild(menu);

        auto view = CCMenuItemSpriteExtra::create(
            makePill("View", 46.f, 22.f, {60, 160, 80}, 0.4f), this, menu_selector(RankListLayer::onView));
        view->setTag(idx);
        view->setPosition({m_listW - 62.f, h / 2});
        menu->addChild(view);

        auto del = CCMenuItemSpriteExtra::create(
            makePill("X", 22.f, 22.f, {190, 60, 60}, 0.5f), this, menu_selector(RankListLayer::onRemove));
        del->setTag(idx);
        del->setPosition({m_listW - 20.f, h / 2});
        menu->addChild(del);
        return cell;
    }

    void onView(CCObject* sender) {
        int idx = static_cast<CCNode*>(sender)->getTag();
        if (idx < 0 || idx >= static_cast<int>(m_flat.size())) return;
        auto search = GJSearchObject::create(SearchType::Search, std::to_string(m_flat[idx].id));
        CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(0.5f, LevelBrowserLayer::scene(search)));
    }

    void onRemove(CCObject* sender) {
        int idx = static_cast<CCNode*>(sender)->getTag();
        if (idx < 0 || idx >= static_cast<int>(m_flat.size())) return;
        int id = m_flat[idx].id;
        auto name = m_flat[idx].name;
        createQuickPopup(
            "Remove", fmt::format("Remove <cy>{}</c> from your ranking?", name), "Cancel", "Remove", 320.f,
            [this, id](FLAlertLayer*, bool btn2) {
                if (!btn2) return;
                auto t = loadTiers();
                removeLevel(t, id);
                saveTiers(t);
                this->refresh();
            });
    }

    void onBack(CCObject*) {
        CCDirector::sharedDirector()->popSceneWithTransition(0.5f, PopTransition::kPopTransitionFade);
    }

    void keyBackClicked() override { this->onBack(nullptr); }

public:
    static RankListLayer* create() {
        auto ret = new RankListLayer();
        if (ret->init()) { ret->autorelease(); return ret; }
        delete ret;
        return nullptr;
    }
    static CCScene* scene() {
        auto s = CCScene::create();
        s->addChild(RankListLayer::create());
        return s;
    }
};

// ---------------------------------------------------------------- hooks

class $modify(RankMenuLayer, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;

        auto btn = CCMenuItemSpriteExtra::create(
            makePill("Ranks", 64.f, 36.f, {60, 100, 200}, 0.55f), this, menu_selector(RankMenuLayer::onRankList));
        btn->setID("ranks-button"_spr);

        if (auto menu = this->getChildByID("bottom-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        } else {
            auto menu = CCMenu::create();
            menu->setPosition({50.f, 40.f});
            menu->addChild(btn);
            this->addChild(menu);
        }
        return true;
    }

    void onRankList(CCObject*) {
        CCDirector::sharedDirector()->pushScene(CCTransitionFade::create(0.5f, RankListLayer::scene()));
    }
};

class $modify(RankLevelInfoLayer, LevelInfoLayer) {
    bool init(GJGameLevel* level, bool challenge) {
        if (!LevelInfoLayer::init(level, challenge)) return false;

        auto btn = CCMenuItemSpriteExtra::create(
            makePill("Rank", 54.f, 30.f, {60, 100, 200}, 0.5f), this, menu_selector(RankLevelInfoLayer::onRank));
        btn->setID("rank-button"_spr);

        if (auto menu = this->getChildByID("left-side-menu")) {
            menu->addChild(btn);
            menu->updateLayout();
        } else {
            auto menu = CCMenu::create();
            menu->setPosition({35.f, 100.f});
            menu->addChild(btn);
            this->addChild(menu);
        }
        return true;
    }

    void onRank(CCObject*) {
        int id = toInt(m_level->m_levelID);
        if (id <= 0) {
            FLAlertLayer::create("Level Ranker", "Upload the level first, local levels have no ID.", "OK")->show();
            return;
        }
        RankedLevel info;
        info.id = id;
        info.name = std::string(m_level->m_levelName);
        info.creator = std::string(m_level->m_creatorName);
        RankPopup::create(std::move(info))->show();
    }
};
