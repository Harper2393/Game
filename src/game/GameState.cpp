#include "game/GameState.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace mr {

static const ItemDef ITEM_DEFS[] = {
    {ItemId::None,              "Empty",              "",                                                              ItemCategory::Resource,   0,   0,  0,  0, WeaponClass::BusterSword, 1, {0.4f, 0.4f, 0.4f}},
    {ItemId::OakLogs,           "Oak Logs",           "Sturdy timber chopped from Mako Woods.",                        ItemCategory::Resource,   8,   0,  0,  0, WeaponClass::BusterSword, 1, {0.55f, 0.36f, 0.20f}},
    {ItemId::AetherLogs,        "Aether-Willow Logs", "Luminous wood infused with Lifestream sap.",                    ItemCategory::Resource,  22,   0,  0,  0, WeaponClass::BusterSword, 1, {0.25f, 0.85f, 0.72f}},
    {ItemId::IronOre,           "Iron Ore",           "Raw ore mined from the quarry cliffs.",                         ItemCategory::Resource,  12,   0,  0,  0, WeaponClass::BusterSword, 1, {0.58f, 0.54f, 0.52f}},
    {ItemId::MithrilOre,        "Mithril Ore",        "Silvery-blue alloy ore favored by SOLDIER smiths.",             ItemCategory::Resource,  32,   0,  0,  0, WeaponClass::BusterSword, 1, {0.35f, 0.58f, 0.88f}},
    {ItemId::MakoCrystal,       "Mako Crystal",       "Crystallized Lifestream energy shard.",                         ItemCategory::Resource,  55,   0,  0,  0, WeaponClass::BusterSword, 1, {0.15f, 0.96f, 0.78f}},
    {ItemId::RawTrout,          "Raw Shimmer Trout",  "Fresh river trout. Cook at a campfire.",                        ItemCategory::Resource,  10,   0,  0,  0, WeaponClass::BusterSword, 1, {0.52f, 0.72f, 0.84f}},
    {ItemId::CookedTrout,       "Grilled Trout",      "Restores 45 HP when eaten.",                                    ItemCategory::Food,      18,  45,  0,  0, WeaponClass::BusterSword, 1, {0.86f, 0.56f, 0.30f}},
    {ItemId::RawMakoSalmon,     "Raw Mako Salmon",    "Radiant river salmon. Cook at a campfire.",                     ItemCategory::Resource,  24,   0,  0,  0, WeaponClass::BusterSword, 1, {0.28f, 0.88f, 0.80f}},
    {ItemId::CookedMakoSalmon,  "Seared Mako Salmon", "Restores 85 HP and +25 MP when eaten.",                         ItemCategory::Food,      42,  85,  0,  0, WeaponClass::BusterSword, 1, {0.95f, 0.68f, 0.32f}},
    {ItemId::IronBusterSword,   "Iron Buster Sword",  "Heavy SOLDIER greatsword (+15 Power, STR focus).",              ItemCategory::Weapon,   120,  15,  0,  0, WeaponClass::BusterSword, 1, {0.62f, 0.68f, 0.74f}},
    {ItemId::MakoBusterBlade,   "Mako Buster Blade",  "Mako-infused greatsword (+29 Power, +25% ATB gain).",           ItemCategory::Weapon,   420,  29,  2,  4, WeaponClass::BusterSword, 3, {0.18f, 0.95f, 0.82f}},
    {ItemId::SoldierKatana,     "SOLDIER Katana",     "Swift curved blade (+13 Power, high crit & ATK focus).",        ItemCategory::Weapon,   135,  13,  0,  2, WeaponClass::Katana,      1, {0.82f, 0.86f, 0.95f}},
    {ItemId::MakoKatana,        "Masamune Aether",    "Razor Mako katana (+26 Power, 30% crit, ATK focus).",           ItemCategory::Weapon,   440,  26,  0,  6, WeaponClass::Katana,      3, {0.35f, 0.94f, 1.00f}},
    {ItemId::CitadelBladeShield,"Blade & Mako Shield","Balanced knight blade + energy shield (+11 Power, +10 DEF).",   ItemCategory::Weapon,   130,  11, 10,  0, WeaponClass::SwordShield, 1, {0.30f, 0.68f, 0.92f}},
    {ItemId::MakoAegisShield,   "Aegis Blade & Shield","Masterwork sword + reactor shield (+21 Power, +22 DEF).",      ItemCategory::Weapon,   430,  21, 22,  4, WeaponClass::SwordShield, 3, {0.16f, 0.90f, 0.86f}},
    {ItemId::LifestreamStaff,   "Lifestream Staff",   "Arcane Mako staff (+10 Power, +18 Magic, ranged bolts).",       ItemCategory::Weapon,   140,  10,  2, 18, WeaponClass::MakoStaff,   1, {0.22f, 0.98f, 0.78f}},
    {ItemId::SoldierCuirass,    "SOLDIER Harness",    "Reinforced alloy pauldron armor (+8 Defense).",                 ItemCategory::Armor,    110,   8,  0,  0, WeaponClass::BusterSword, 1, {0.22f, 0.28f, 0.42f}},
    {ItemId::MakoAegisArmor,    "Mako Aegis Plate",   "Mithril-Mako reactive armor (+20 Defense).",                    ItemCategory::Armor,    380,  20,  0,  0, WeaponClass::BusterSword, 3, {0.15f, 0.72f, 0.88f}},
    {ItemId::FireMateria,       "Fire Materia",       "Unlocks Ignis Fireball (high burn damage).",                    ItemCategory::Materia,  200,  22,  0,  0, WeaponClass::BusterSword, 1, {0.98f, 0.30f, 0.16f}},
    {ItemId::BlizzardMateria,   "Blizzard Materia",   "Unlocks Cryo Spike (chills & slows target).",                   ItemCategory::Materia,  200,  20,  0,  0, WeaponClass::BusterSword, 1, {0.32f, 0.82f, 1.00f}},
    {ItemId::ThunderMateria,    "Thunder Materia",    "Unlocks Volt Strike (massive stagger buildup).",                ItemCategory::Materia,  200,  24,  0,  0, WeaponClass::BusterSword, 1, {0.98f, 0.88f, 0.25f}},
    {ItemId::CureMateria,       "Cure Materia",       "Unlocks Lifestream Cure (restores HP).",                        ItemCategory::Materia,  200,  55,  0,  0, WeaponClass::BusterSword, 1, {0.22f, 0.96f, 0.45f}},
    {ItemId::MeteorMateria,     "Meteor Materia",     "Mythic Black Materia (+15 Magic Power passive).",               ItemCategory::Materia, 1200,  40,  0,  0, WeaponClass::BusterSword, 1, {0.72f, 0.24f, 0.98f}},
    {ItemId::MakoPotion,        "Mako Elixir",        "Restores 70 HP and 40 MP instantly.",                           ItemCategory::Consumable,65,  70,  0,  0, WeaponClass::BusterSword, 1, {0.18f, 0.94f, 0.74f}}
};

static const std::vector<CraftRecipe> RECIPES = {
    {0, "Grilled Trout",        ItemId::CookedTrout,      1, ItemId::RawTrout,      1, ItemId::None,        0, 1,  35, true},
    {1, "Seared Mako Salmon",   ItemId::CookedMakoSalmon, 1, ItemId::RawMakoSalmon, 1, ItemId::None,        0, 2,  65, true},
    {2, "Mako Elixir",          ItemId::MakoPotion,       1, ItemId::MakoCrystal,   1, ItemId::AetherLogs,  1, 1,  55, true},
    {3, "Mako Buster Blade",    ItemId::MakoBusterBlade,  1, ItemId::IronOre,       2, ItemId::MakoCrystal, 2, 1, 140, false},
    {4, "Masamune Aether",      ItemId::MakoKatana,       1, ItemId::MithrilOre,    1, ItemId::MakoCrystal, 2, 1, 145, false},
    {5, "Aegis Blade & Shield", ItemId::MakoAegisShield,  1, ItemId::IronOre,       2, ItemId::MithrilOre,  1, 1, 145, false},
    {6, "Mako Aegis Plate",     ItemId::MakoAegisArmor,   1, ItemId::MithrilOre,    2, ItemId::MakoCrystal, 2, 2, 160, false}
};

const char* GameState::getCombatStyleName(CombatStyle style) {
    switch (style) {
        case CombatStyle::Accurate:   return "Accurate";
        case CombatStyle::Aggressive: return "Aggressive";
        case CombatStyle::Defensive:  return "Defensive";
        case CombatStyle::Controlled: return "Controlled";
    }
    return "Controlled";
}

const char* GameState::getCombatStyleXpLabel(CombatStyle style) {
    switch (style) {
        case CombatStyle::Accurate:   return "Attack XP";
        case CombatStyle::Aggressive: return "Strength XP";
        case CombatStyle::Defensive:  return "Defense XP";
        case CombatStyle::Controlled: return "ATK+STR+DEF";
    }
    return "Balanced";
}

Vec3 GameState::getHairColor(int idx) {
    static const Vec3 palette[6] = {
        {0.94f, 0.80f, 0.34f}, // 0: SOLDIER Blonde Gold
        {0.82f, 0.86f, 0.92f}, // 1: Silver Sephiroth
        {0.12f, 0.13f, 0.17f}, // 2: Raven Black
        {0.44f, 0.25f, 0.16f}, // 3: Chestnut Brown
        {0.72f, 0.18f, 0.20f}, // 4: Crimson Red
        {0.20f, 0.84f, 0.82f}  // 5: Mako Cyan
    };
    return palette[clampf(float(idx), 0.0f, 5.0f) == idx ? idx : 0];
}

Vec3 GameState::getSkinColor(int idx) {
    static const Vec3 palette[5] = {
        {0.96f, 0.84f, 0.76f}, // 0: Fair
        {0.90f, 0.74f, 0.62f}, // 1: Warm Light
        {0.78f, 0.59f, 0.45f}, // 2: Olive / Tan
        {0.58f, 0.40f, 0.28f}, // 3: Brown
        {0.38f, 0.25f, 0.18f}  // 4: Deep
    };
    return palette[(idx >= 0 && idx < 5) ? idx : 1];
}

Vec3 GameState::getOutfitPrimary(int idx) {
    static const Vec3 palette[5] = {
        {0.13f, 0.18f, 0.30f}, // 0: SOLDIER Navy
        {0.46f, 0.14f, 0.19f}, // 1: Crimson Guard
        {0.12f, 0.34f, 0.32f}, // 2: Mako Emerald
        {0.11f, 0.12f, 0.15f}, // 3: Obsidian Shadow
        {0.72f, 0.74f, 0.78f}  // 4: Aether Ivory
    };
    return palette[(idx >= 0 && idx < 5) ? idx : 0];
}

Vec3 GameState::getOutfitAccent(int idx) {
    static const Vec3 palette[5] = {
        {0.20f, 0.76f, 0.88f}, // 0: Cyan steel
        {0.88f, 0.68f, 0.26f}, // 1: Royal Gold
        {0.22f, 0.96f, 0.76f}, // 2: Mako Teal
        {0.62f, 0.30f, 0.88f}, // 3: Violet Lifestream
        {0.32f, 0.66f, 0.95f}  // 4: Sapphire
    };
    return palette[(idx >= 0 && idx < 5) ? idx : 0];
}

const char* ResourceNode::label() const {
    switch (type) {
        case ResourceType::OakTree:          return "Oak Tree";
        case ResourceType::AetherWillow:     return "Aether-Willow";
        case ResourceType::IronVein:         return "Iron Vein";
        case ResourceType::MithrilVein:      return "Mithril Vein";
        case ResourceType::MakoCrystalVein:  return "Mako Crystal Vein";
        case ResourceType::FishingTrout:     return "Trout Pool";
        case ResourceType::FishingMakoSalmon:return "Mako Salmon Pool";
        case ResourceType::CraftingAnvil:    return "Mako Forge Anvil";
        case ResourceType::CookingCampfire:  return "Campfire Hearth";
    }
    return "Node";
}

SkillId ResourceNode::requiredSkill() const {
    switch (type) {
        case ResourceType::OakTree:
        case ResourceType::AetherWillow:     return SkillId::Woodcutting;
        case ResourceType::IronVein:
        case ResourceType::MithrilVein:
        case ResourceType::MakoCrystalVein:  return SkillId::Mining;
        case ResourceType::FishingTrout:
        case ResourceType::FishingMakoSalmon:return SkillId::Fishing;
        case ResourceType::CraftingAnvil:
        case ResourceType::CookingCampfire:  return SkillId::Crafting;
    }
    return SkillId::Crafting;
}

int ResourceNode::requiredLevel() const {
    switch (type) {
        case ResourceType::AetherWillow:     return 3;
        case ResourceType::MithrilVein:      return 3;
        case ResourceType::MakoCrystalVein:  return 2;
        case ResourceType::FishingMakoSalmon:return 2;
        default:                             return 1;
    }
}

const ItemDef& GameState::getItemDef(ItemId id) {
    size_t idx = static_cast<size_t>(id);
    if (idx >= static_cast<size_t>(ItemId::Count)) idx = 0;
    return ITEM_DEFS[idx];
}

const std::vector<CraftRecipe>& GameState::getRecipes() {
    return RECIPES;
}

int GameState::xpForLevel(int level) {
    if (level <= 1) return 0;
    double pts = 0.0;
    for (int l = 1; l < level; ++l) {
        pts += std::floor(l + 240.0 * std::pow(2.0, l / 7.0));
    }
    return static_cast<int>(std::floor(pts / 4.0));
}

int GameState::levelForXp(int xp) {
    int lvl = 1;
    while (lvl < 99 && xp >= xpForLevel(lvl + 1)) {
        ++lvl;
    }
    return lvl;
}

GameState::GameState() {
    reset();
}

uint32_t GameState::nextRand() {
    uint32_t x = rngState_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState_ = x;
    return x;
}

int GameState::randRange(int lo, int hi) {
    if (hi <= lo) return lo;
    return lo + static_cast<int>(nextRand() % static_cast<uint32_t>(hi - lo + 1));
}

static std::string sanitizeName(const std::string& raw) {
    std::string out;
    for (char c : raw) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_') {
            out.push_back(c);
            if (out.size() >= 16) break;
        }
    }
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out.empty() ? "Strife" : out;
}

static ItemId weaponForStarterIdx(int idx) {
    switch (idx) {
        case 1: return ItemId::SoldierKatana;
        case 2: return ItemId::CitadelBladeShield;
        case 3: return ItemId::LifestreamStaff;
        default: return ItemId::IronBusterSword;
    }
}

static CombatStyle defaultStyleForWeapon(WeaponClass wc) {
    switch (wc) {
        case WeaponClass::BusterSword: return CombatStyle::Aggressive;
        case WeaponClass::Katana:      return CombatStyle::Accurate;
        case WeaponClass::SwordShield: return CombatStyle::Defensive;
        case WeaponClass::MakoStaff:   return CombatStyle::Controlled;
    }
    return CombatStyle::Controlled;
}

void GameState::setCharacterPreview(const std::string& name, int build, int hairStyle,
                                    int hairColorIdx, int skinToneIdx, int outfitIdx, int starterWeaponIdx) {
    player.profile.name = sanitizeName(name);
    player.profile.build = std::max(0, std::min(2, build));
    player.profile.hairStyle = std::max(0, std::min(3, hairStyle));
    player.profile.hairColorIdx = std::max(0, std::min(5, hairColorIdx));
    player.profile.skinToneIdx = std::max(0, std::min(4, skinToneIdx));
    player.profile.outfitIdx = std::max(0, std::min(4, outfitIdx));
    player.equippedWeapon = weaponForStarterIdx(starterWeaponIdx);
    player.combatStyle = defaultStyleForWeapon(getEquippedWeaponClass());
    player.weaponDrawn = true;
}

void GameState::finalizeCharacter(const std::string& name, int build, int hairStyle,
                                  int hairColorIdx, int skinToneIdx, int outfitIdx, int starterWeaponIdx) {
    setCharacterPreview(name, build, hairStyle, hairColorIdx, skinToneIdx, outfitIdx, starterWeaponIdx);
    player.profile.created = true;
    inCharacterCreator = false;
    player.weaponDrawn = false;
    player.yaw = PI;

    // Give starter alternative weapons in bag so player can test weapon styles immediately too!
    const ItemId starters[4] = {
        ItemId::IronBusterSword, ItemId::SoldierKatana,
        ItemId::CitadelBladeShield, ItemId::LifestreamStaff
    };
    for (ItemId wid : starters) {
        if (wid != player.equippedWeapon && countItem(wid) == 0) {
            addItem(wid, 1);
        }
    }

    addLog("Welcome, " + player.profile.name + "! Training: " + getCombatStyleName(player.combatStyle) +
           " (" + getCombatStyleXpLabel(player.combatStyle) + ").");
}

void GameState::setCombatStyle(CombatStyle style) {
    player.combatStyle = style;
    addLog(std::string("Combat Style: ") + getCombatStyleName(style) + " — trains " + getCombatStyleXpLabel(style) + ".");
}

void GameState::reset() {
    player = PlayerState{};
    player.pos = {0.0f, WorldTerrain::getHeight(0.0f, 9.5f), 9.5f};
    player.targetPos = player.pos;
    player.yaw = PI;

    const char* skillNames[SKILL_COUNT] = {
        "Attack", "Strength", "Defense", "Magic",
        "Mining", "Woodcutting", "Fishing", "Crafting"
    };
    for (size_t i = 0; i < SKILL_COUNT; ++i) {
        player.skills[i].id = static_cast<SkillId>(i);
        player.skills[i].name = skillNames[i];
        player.skills[i].level = 1;
        player.skills[i].xp = 0;
    }
    addItem(ItemId::MakoPotion, 2);
    addItem(ItemId::CookedTrout, 2);

    inCharacterCreator = true;
    worldTime = 0.0f;
    tickAccumulator = 0.0f;
    tickCount = 0;
    cameraShake = 0.0f;
    limitCinematicTimer = 0.0f;
    floatingEvents.clear();
    vfxEvents.clear();
    combatLog.clear();
    pendingSounds.clear();

    populateWorld();

    addLog("Welcome to Mako Realm! Tap the world to move, gather, or battle.");
}

void GameState::populateWorld() {
    resources.clear();
    enemies.clear();
    npcs.clear();
    quests.clear();

    int nextResId = 1;
    auto addNode = [&](ResourceType type, float x, float z, float radius, float scale, float respawn) {
        ResourceNode n;
        n.id = nextResId++;
        n.type = type;
        float y = (type == ResourceType::FishingTrout || type == ResourceType::FishingMakoSalmon)
                      ? WorldTerrain::WATER_LEVEL
                      : WorldTerrain::getHeight(x, z);
        n.pos = {x, y, z};
        n.radius = radius;
        n.scale = scale;
        n.yaw = static_cast<float>(nextRand() % 628) * 0.01f;
        n.maxRespawn = respawn;
        resources.push_back(n);
    };

    // Town stations
    addNode(ResourceType::CraftingAnvil,   -10.5f, -3.5f, 1.5f, 1.0f, 1.0f);
    addNode(ResourceType::CookingCampfire,   9.5f, -3.5f, 1.5f, 1.0f, 1.0f);

    // Whispering Mako Woods
    const Vec2 oakCoords[] = {
        {-16.0f, 11.0f}, {-22.0f, 15.0f}, {-28.0f, 10.0f}, {-19.0f, 22.0f},
        {-29.0f, 24.0f}, {-35.0f, 17.0f}, {-13.0f, 25.0f}, {-24.0f, 32.0f}
    };
    for (auto c : oakCoords) {
        addNode(ResourceType::OakTree, c.x, c.y, 1.8f, 0.95f + (nextRand() % 25) * 0.01f, 10.0f);
    }
    const Vec2 willowCoords[] = {
        {-34.0f, 28.0f}, {-26.0f, 38.0f}, {-39.0f, 22.0f}, {-17.0f, 34.0f}
    };
    for (auto c : willowCoords) {
        addNode(ResourceType::AetherWillow, c.x, c.y, 2.0f, 1.1f, 14.0f);
    }

    // Crystal Quarry
    const Vec2 ironCoords[] = {
        {21.0f, -12.0f}, {26.0f, -18.0f}, {23.0f, -24.0f}, {31.0f, -14.0f}
    };
    for (auto c : ironCoords) addNode(ResourceType::IronVein, c.x, c.y, 1.7f, 1.05f, 10.0f);

    const Vec2 mithrilCoords[] = {
        {35.0f, -21.0f}, {40.0f, -27.0f}, {33.0f, -31.0f}
    };
    for (auto c : mithrilCoords) addNode(ResourceType::MithrilVein, c.x, c.y, 1.8f, 1.15f, 14.0f);

    const Vec2 makoCoords[] = {
        {17.0f, -15.0f}, {29.0f, -26.0f}, {38.0f, -19.0f}, {42.0f, -31.0f}, {11.0f, -32.0f}
    };
    for (auto c : makoCoords) addNode(ResourceType::MakoCrystalVein, c.x, c.y, 1.9f, 1.25f, 13.0f);

    // Luminous River Fishing Spots
    addNode(ResourceType::FishingTrout,      22.5f, 16.5f, 2.4f, 1.0f, 8.0f);
    addNode(ResourceType::FishingTrout,      26.0f, 22.8f, 2.4f, 1.0f, 8.0f);
    addNode(ResourceType::FishingMakoSalmon, 27.5f, 19.5f, 2.6f, 1.1f, 11.0f);

    int nextEnemyId = 1;
    auto addEnemy = [&](EnemyKind kind, const char* name, float x, float z, int lvl,
                        int hp, int atk, ElementType weak, int xp, int gil, float radius, bool boss) {
        Enemy e;
        e.id = nextEnemyId++;
        e.kind = kind;
        e.name = name;
        float y = WorldTerrain::getHeight(x, z);
        e.homePos = {x, y, z};
        e.pos = e.homePos;
        e.combatLevel = lvl;
        e.hp = hp;
        e.maxHp = hp;
        e.attackPower = atk;
        e.weakness = weak;
        e.xpReward = xp;
        e.gilReward = gil;
        e.radius = radius;
        e.isBoss = boss;
        enemies.push_back(e);
    };

    addEnemy(EnemyKind::MakoScrapper, "Mako Scrapper", -14.0f, 16.0f, 3, 55, 6, ElementType::Fire, 55, 28, 1.05f, false);
    addEnemy(EnemyKind::MakoScrapper, "Mako Scrapper", -23.0f, 19.0f, 4, 65, 7, ElementType::Fire, 62, 34, 1.05f, false);
    addEnemy(EnemyKind::GuardHound,   "Shinra Hound",  -18.0f, 28.0f, 6, 85, 9, ElementType::Ice,  85, 48, 1.15f, false);
    addEnemy(EnemyKind::GuardHound,   "Shinra Hound",   10.0f, 21.0f, 5, 78, 8, ElementType::Ice,  78, 42, 1.15f, false);
    addEnemy(EnemyKind::MakoSentinel, "Mako Sentinel",  26.0f, -20.0f, 9, 125, 13, ElementType::Lightning, 120, 75, 1.25f, false);
    addEnemy(EnemyKind::MakoSentinel, "Mako Sentinel",  -8.0f, -31.0f, 10, 135, 14, ElementType::Lightning, 130, 82, 1.25f, false);
    addEnemy(EnemyKind::MakoSentinel, "Mako Sentinel",   9.0f, -33.0f, 10, 135, 14, ElementType::Lightning, 130, 82, 1.25f, false);
    addEnemy(EnemyKind::AncientMakoGolem, "Ancient Mako Golem", 0.0f, -45.0f, 18, 340, 20, ElementType::Lightning, 420, 350, 2.2f, true);

    npcs.push_back({
        1, "Forge-Master Cid", "Mako Armorer",
        "Mine 2 Iron Ore & 2 Mako Crystals in the Eastern Quarry, then forge a Mako weapon at my Anvil!",
        {-8.2f, WorldTerrain::getHeight(-8.2f, -4.2f), -4.2f}, 0.6f, {0.32f, 0.36f, 0.44f}, 0
    });
    npcs.push_back({
        2, "Captain Aeris", "Citadel Warden",
        "Head SE to the Luminous River Pier, catch 2 Mako Salmon, and sear them on our Campfire.",
        {7.2f, WorldTerrain::getHeight(7.2f, -3.8f), -3.8f}, -0.6f, {0.72f, 0.22f, 0.34f}, 1
    });
    npcs.push_back({
        3, "Elder Rowan", "Lifestream Sage",
        "An Ancient Mako Golem has awakened in the Northern Tech Ruins. Stagger it with Thunder Materia!",
        {0.0f, WorldTerrain::getHeight(0.0f, -6.5f), -6.5f}, 0.0f, {0.16f, 0.56f, 0.58f}, 2
    });

    quests.push_back({
        0, "Echoes of the Forge",
        "Forge a Mako Buster Blade, Masamune Aether, or Aegis Shield at Cid's Anvil.",
        "Forge 1 Masterwork Mako Weapon",
        true, false, 0, 1, 200, SkillId::Crafting, 180, ItemId::MakoPotion
    });
    quests.push_back({
        1, "Rations for the Watch",
        "Catch Mako Salmon at the Luminous River Pier and cook 2 at the Campfire.",
        "Cook 2 Seared Mako Salmon",
        true, false, 0, 2, 180, SkillId::Fishing, 160, ItemId::MakoPotion
    });
    quests.push_back({
        2, "Core of the Ruins",
        "Journey north to the Ancient Mako Ruins and defeat the Ancient Mako Golem.",
        "Defeat the Ancient Mako Golem",
        true, false, 0, 1, 500, SkillId::Attack, 400, ItemId::MeteorMateria
    });
}

WeaponClass GameState::getEquippedWeaponClass() const {
    return getItemDef(player.equippedWeapon).weaponClass;
}

int GameState::getCombatLevel() const {
    int atk = player.skills[static_cast<size_t>(SkillId::Attack)].level;
    int str = player.skills[static_cast<size_t>(SkillId::Strength)].level;
    int def = player.skills[static_cast<size_t>(SkillId::Defense)].level;
    int mag = player.skills[static_cast<size_t>(SkillId::Magic)].level;
    return std::max(1, (atk + str + def + mag) / 2);
}

int GameState::getTotalLevel() const {
    int total = 0;
    for (const auto& s : player.skills) total += s.level;
    return total;
}

int GameState::getAttackPower() const {
    int atk = player.skills[static_cast<size_t>(SkillId::Attack)].level;
    int str = player.skills[static_cast<size_t>(SkillId::Strength)].level;
    int base = 6 + atk * 2 + str * 3 + getItemDef(player.equippedWeapon).power;
    if (player.combatStyle == CombatStyle::Aggressive) base = static_cast<int>(base * 1.15f);
    else if (player.combatStyle == CombatStyle::Controlled) base = static_cast<int>(base * 1.05f);
    return base;
}

int GameState::getDefensePower() const {
    int def = player.skills[static_cast<size_t>(SkillId::Defense)].level;
    int base = 3 + def * 2 + getItemDef(player.equippedArmor).power + getItemDef(player.equippedWeapon).defenseBonus;
    if (player.combatStyle == CombatStyle::Defensive) base = static_cast<int>(base * 1.25f);
    else if (player.combatStyle == CombatStyle::Controlled) base = static_cast<int>(base * 1.08f);
    return base;
}

int GameState::getMagicPower() const {
    int mag = player.skills[static_cast<size_t>(SkillId::Magic)].level;
    int bonus = (countItem(ItemId::MeteorMateria) > 0 ? 15 : 0) + getItemDef(player.equippedWeapon).magicBonus;
    return 12 + mag * 4 + bonus;
}

int GameState::countItem(ItemId id) const {
    int total = 0;
    for (const auto& slot : player.inventory) {
        if (slot.id == id) total += slot.count;
    }
    return total;
}

bool GameState::addItem(ItemId id, int count) {
    if (id == ItemId::None || count <= 0) return false;
    for (auto& slot : player.inventory) {
        if (slot.id == id) {
            slot.count += count;
            return true;
        }
    }
    for (auto& slot : player.inventory) {
        if (slot.id == ItemId::None) {
            slot.id = id;
            slot.count = count;
            return true;
        }
    }
    addLog("Inventory full!");
    return false;
}

bool GameState::removeItem(ItemId id, int count) {
    if (countItem(id) < count) return false;
    int rem = count;
    for (auto& slot : player.inventory) {
        if (slot.id == id) {
            int take = std::min(slot.count, rem);
            slot.count -= take;
            rem -= take;
            if (slot.count <= 0) {
                slot.id = ItemId::None;
                slot.count = 0;
            }
            if (rem <= 0) break;
        }
    }
    return true;
}

void GameState::addXp(SkillId skill, int amount) {
    if (amount <= 0) return;
    auto& s = player.skills[static_cast<size_t>(skill)];
    int prevLvl = s.level;
    s.xp += amount;
    s.level = levelForXp(s.xp);

    char buf[64];
    std::snprintf(buf, sizeof(buf), "+%d %s XP", amount, s.name);
    pushFloating(player.pos + Vec3(0.0f, 2.35f, 0.0f), buf, {0.25f, 0.92f, 1.0f}, false);

    if (s.level > prevLvl) {
        player.maxHp = 110 + getCombatLevel() * 10;
        player.hp = player.maxHp;
        player.maxMp = 55 + player.skills[static_cast<size_t>(SkillId::Magic)].level * 6;
        player.mp = player.maxMp;

        char lvlBuf[96];
        std::snprintf(lvlBuf, sizeof(lvlBuf), "LEVEL UP! %s %d", s.name, s.level);
        pushFloating(player.pos + Vec3(0.0f, 2.85f, 0.0f), lvlBuf, {1.0f, 0.90f, 0.30f}, true);
        pushVfx(VfxKind::LevelUpPillar, player.pos, player.pos + Vec3(0, 5.5f, 0), {0.22f, 0.98f, 0.85f}, 1.3f, 1.4f);
        pushSound(SoundCue::LevelUp);
        addLog(std::string("Level Up! ") + s.name + " is now Lv " + std::to_string(s.level) + "!");
    }
}

// Classic RuneScape Combat Style XP routing!
void GameState::awardMeleeCombatXp(int xpAmount) {
    if (xpAmount <= 0) return;
    switch (player.combatStyle) {
        case CombatStyle::Accurate:
            addXp(SkillId::Attack, xpAmount);
            break;
        case CombatStyle::Aggressive:
            addXp(SkillId::Strength, xpAmount);
            break;
        case CombatStyle::Defensive:
            addXp(SkillId::Defense, xpAmount);
            break;
        case CombatStyle::Controlled: {
            int split = std::max(1, xpAmount / 3);
            addXp(SkillId::Attack, split);
            addXp(SkillId::Strength, split);
            addXp(SkillId::Defense, std::max(1, xpAmount - split * 2));
            break;
        }
    }
}

void GameState::addLog(const std::string& msg) {
    combatLog.push_back(msg);
    if (combatLog.size() > 14) combatLog.erase(combatLog.begin());
}

void GameState::pushFloating(const Vec3& pos, const std::string& text, const Vec3& color, bool big) {
    FloatingEvent fe;
    fe.worldPos = pos;
    fe.text = text;
    fe.color = color;
    fe.lifetime = big ? 1.9f : 1.35f;
    fe.isBig = big;
    floatingEvents.push_back(fe);
    if (floatingEvents.size() > 36) floatingEvents.erase(floatingEvents.begin());
}

void GameState::pushVfx(VfxKind kind, const Vec3& start, const Vec3& end, const Vec3& color, float duration, float scale) {
    VfxEvent v;
    v.kind = kind;
    v.startPos = start;
    v.endPos = end;
    v.color = color;
    v.duration = duration;
    v.scale = scale;
    vfxEvents.push_back(v);
}

void GameState::pushSound(SoundCue cue) {
    if (pendingSounds.size() < 16) pendingSounds.push_back(cue);
}

Enemy* GameState::findEnemyById(int id) {
    for (auto& e : enemies) if (e.id == id) return &e;
    return nullptr;
}

ResourceNode* GameState::findResourceById(int id) {
    for (auto& r : resources) if (r.id == id) return &r;
    return nullptr;
}

Npc* GameState::findNpcById(int id) {
    for (auto& n : npcs) if (n.id == id) return &n;
    return nullptr;
}

void GameState::setJoystickInput(float jx, float jy, float cameraYaw) {
    if (inCharacterCreator) { joyInput_ = {0, 0}; return; }
    joyInput_ = {clampf(jx, -1.0f, 1.0f), clampf(jy, -1.0f, 1.0f)};
    joyCamYaw_ = cameraYaw;
    if (joyInput_.length() > 0.12f) {
        player.hasMoveTarget = false;
        player.targetResourceId = -1;
        player.targetNpcId = -1;
    }
}

void GameState::commandMoveTo(const Vec3& worldPos) {
    if (inCharacterCreator) return;
    player.targetPos = {worldPos.x, WorldTerrain::getHeight(worldPos.x, worldPos.z), worldPos.z};
    player.hasMoveTarget = true;
    player.targetEnemyId = -1;
    player.targetResourceId = -1;
    player.targetNpcId = -1;
    player.action = PlayerAction::Moving;
    pushVfx(VfxKind::MoveRing, player.targetPos + Vec3(0, 0.08f, 0), player.targetPos, {0.18f, 0.94f, 0.88f}, 0.65f, 0.85f);
}

void GameState::commandInteractAt(const Vec3& worldPos) {
    if (inCharacterCreator) return;

    int bestEnemy = -1;
    float bestDist = 3.2f;
    for (const auto& e : enemies) {
        if (!e.alive) continue;
        float d = distXZ(worldPos, e.pos);
        if (d < e.radius + 1.8f && d < bestDist) { bestDist = d; bestEnemy = e.id; }
    }
    if (bestEnemy != -1) {
        player.targetEnemyId = bestEnemy;
        player.targetResourceId = -1;
        player.targetNpcId = -1;
        player.hasMoveTarget = false;
        player.weaponDrawn = true;
        player.action = PlayerAction::Combat;
        if (Enemy* e = findEnemyById(bestEnemy)) {
            addLog("Locked onto " + e->name + " (Lv " + std::to_string(e->combatLevel) + ").");
        }
        return;
    }

    for (const auto& npc : npcs) {
        if (distXZ(worldPos, npc.pos) < 2.5f) {
            player.targetNpcId = npc.id;
            player.targetEnemyId = -1;
            player.targetResourceId = -1;
            player.hasMoveTarget = false;
            return;
        }
    }

    int bestRes = -1;
    float bestResDist = 3.2f;
    for (const auto& r : resources) {
        if (r.depleted) continue;
        float d = distXZ(worldPos, r.pos);
        if (d < r.radius + 1.4f && d < bestResDist) { bestResDist = d; bestRes = r.id; }
    }
    if (bestRes != -1) {
        player.targetResourceId = bestRes;
        player.targetEnemyId = -1;
        player.targetNpcId = -1;
        player.hasMoveTarget = false;
        if (ResourceNode* r = findResourceById(bestRes)) {
            addLog(std::string("Moving to ") + r->label() + "...");
        }
        return;
    }

    commandMoveTo(worldPos);
}

void GameState::commandInteractNearest() {
    if (inCharacterCreator) return;
    float bestDist = 9.5f;
    int bestType = 0;
    int bestId = -1;

    for (const auto& e : enemies) {
        if (!e.alive) continue;
        float d = distXZ(player.pos, e.pos);
        if (d < bestDist) { bestDist = d; bestType = 1; bestId = e.id; }
    }
    for (const auto& r : resources) {
        if (r.depleted) continue;
        float d = distXZ(player.pos, r.pos);
        if (d < bestDist) { bestDist = d; bestType = 2; bestId = r.id; }
    }
    for (const auto& n : npcs) {
        float d = distXZ(player.pos, n.pos);
        if (d < bestDist) { bestDist = d; bestType = 3; bestId = n.id; }
    }

    if (bestType == 1) {
        player.targetEnemyId = bestId;
        player.targetResourceId = -1;
        player.targetNpcId = -1;
        player.weaponDrawn = true;
        player.action = PlayerAction::Combat;
    } else if (bestType == 2) {
        player.targetResourceId = bestId;
        player.targetEnemyId = -1;
        player.targetNpcId = -1;
    } else if (bestType == 3) {
        player.targetNpcId = bestId;
        player.targetEnemyId = -1;
        player.targetResourceId = -1;
    } else {
        addLog("Nothing nearby. Explore the woods, river, quarry, or north ruins!");
    }
}

void GameState::damageEnemy(Enemy& e, int baseDmg, ElementType elem, float staggerAdd, bool isCrit, const char* label) {
    if (!e.alive) return;

    float mult = 1.0f;
    bool hitWeakness = (elem != ElementType::Physical && elem == e.weakness);
    if (hitWeakness) {
        mult *= 1.55f;
        staggerAdd *= 1.85f;
    }
    if (e.staggered) mult *= 2.0f;
    if (isCrit) mult *= 1.35f;

    int finalDmg = std::max(1, static_cast<int>(std::round(baseDmg * mult)));
    e.hp = std::max(0, e.hp - finalDmg);
    e.hitFlash = 0.25f;

    // Real impact knockback & torso spring-damper recoil physics!
    Vec3 away = e.pos - player.pos;
    away.y = 0.0f;
    if (away.lengthSq() > 1e-4f) away = away.normalized();
    else away = {0.0f, 0.0f, -1.0f};
    float kbScale = (e.isBoss ? 0.35f : 1.0f) * (isCrit || hitWeakness ? 1.45f : 1.0f);
    e.knockbackVel = e.knockbackVel + away * (4.2f * kbScale);
    e.recoilVel += (hitWeakness || isCrit ? 11.5f : 7.5f) * (e.isBoss ? 0.55f : 1.0f);

    if (!e.staggered) {
        e.stagger = std::min(100.0f, e.stagger + staggerAdd);
        if (e.stagger >= 100.0f) {
            e.staggered = true;
            e.staggerTimer = 7.5f;
            cameraShake = std::max(cameraShake, 0.45f);
            pushFloating(e.pos + Vec3(0, 2.8f, 0), "STAGGERED! x2", {1.0f, 0.65f, 0.15f}, true);
            pushSound(SoundCue::StaggerBreak);
            addLog(e.name + " is STAGGERED! Attacks deal 200% damage!");
        }
    }

    player.limit = std::min(100.0f, player.limit + (hitWeakness ? 11.0f : 6.5f));

    // Per-hit RuneScape XP drop! (Just like RuneScape — every hit awards combat XP based on your Combat Style!)
    if (elem == ElementType::Physical) {
        awardMeleeCombatXp(std::max(3, finalDmg / 2));
    } else {
        addXp(SkillId::Magic, std::max(4, finalDmg / 2));
    }

    std::string txt = std::to_string(finalDmg);
    if (hitWeakness) txt += " WEAK!";
    else if (isCrit) txt += "!";
    if (label && label[0]) txt = std::string(label) + " " + txt;

    Vec3 col = {1.0f, 0.96f, 0.90f};
    if (elem == ElementType::Fire)      col = {1.0f, 0.45f, 0.18f};
    if (elem == ElementType::Ice)       col = {0.35f, 0.85f, 1.0f};
    if (elem == ElementType::Lightning) col = {1.0f, 0.94f, 0.28f};
    if (e.staggered)                    col = {1.0f, 0.72f, 0.15f};
    pushFloating(e.pos + Vec3(0, 2.0f, 0), txt, col, hitWeakness || isCrit || e.staggered);

    if (e.hp <= 0) {
        e.alive = false;
        e.respawnTimer = e.isBoss ? 28.0f : 14.0f;
        e.stagger = 0.0f;
        e.staggered = false;
        player.gil += e.gilReward;
        addLog("Defeated " + e.name + "! +" + std::to_string(e.gilReward) + " Gil.");
        pushFloating(e.pos + Vec3(0, 2.5f, 0), "+" + std::to_string(e.gilReward) + " Gil", {1.0f, 0.88f, 0.30f}, false);

        // Defeat bonus XP routed by RuneScape Combat Style!
        if (elem == ElementType::Physical) {
            awardMeleeCombatXp(e.xpReward);
        } else {
            addXp(SkillId::Magic, e.xpReward);
            if (player.combatStyle == CombatStyle::Defensive) {
                addXp(SkillId::Defense, std::max(8, e.xpReward / 3));
            }
        }

        if (e.isBoss) {
            addItem(ItemId::MakoCrystal, 3);
            addItem(ItemId::MithrilOre, 2);
            if (!quests[2].completed) {
                quests[2].progress = 1;
                checkQuestProgress();
            }
            addLog("The Ancient Mako Golem shatters into radiant Mako Crystals!");
        } else if (nextRand() % 100 < 65) {
            ItemId drop = (e.kind == EnemyKind::MakoSentinel) ? ItemId::MakoCrystal : ItemId::IronOre;
            addItem(drop, 1);
            pushSound(SoundCue::ItemPickup);
            addLog(std::string("Looted ") + getItemDef(drop).name + ".");
        }
        if (player.targetEnemyId == e.id) {
            player.targetEnemyId = -1;
            player.action = PlayerAction::Idle;
        }
    }
}

bool GameState::castAbility(AbilityId ability) {
    if (inCharacterCreator) return false;
    if (ability == AbilityId::Cure) {
        if (player.atb < 100.0f) { addLog("Need 1 ATB bar for Cure!"); return false; }
        if (player.mp < 10)      { addLog("Not enough MP for Cure!"); return false; }
        player.atb -= 100.0f;
        player.mp -= 10;
        player.castTimer = 0.55f;
        int heal = 48 + getMagicPower();
        player.hp = std::min(player.maxHp, player.hp + heal);
        pushFloating(player.pos + Vec3(0, 2.2f, 0), "+" + std::to_string(heal) + " HP", {0.25f, 1.0f, 0.48f}, true);
        pushVfx(VfxKind::CureSpiral, player.pos, player.pos + Vec3(0, 3.0f, 0), {0.22f, 1.0f, 0.52f}, 0.9f, 1.2f);
        pushSound(SoundCue::CureCast);
        addXp(SkillId::Magic, 24);
        addLog("Cast Cure! Restored " + std::to_string(heal) + " HP.");
        return true;
    }

    Enemy* target = findEnemyById(player.targetEnemyId);
    if (!target || !target->alive) {
        float bestD = 18.0f;
        for (auto& e : enemies) {
            if (!e.alive) continue;
            float d = distXZ(player.pos, e.pos);
            if (d < bestD) { bestD = d; target = &e; }
        }
        if (target) player.targetEnemyId = target->id;
    }
    if (!target || !target->alive) { addLog("No enemy in range!"); return false; }
    if (player.atb < 100.0f) { addLog("Need 1 ATB bar to use Materia / Skills!"); return false; }

    Vec3 dir = target->pos - player.pos;
    player.yaw = std::atan2(dir.x, dir.z);
    player.weaponDrawn = true;

    if (ability == AbilityId::Braver) {
        if (distXZ(player.pos, target->pos) > 5.5f) {
            Vec3 step = (target->pos - player.pos).normalized();
            Vec3 dst = target->pos - step * (target->radius + 1.4f);
            if (WorldTerrain::isWalkable(dst.x, dst.z)) {
                player.pos = {dst.x, WorldTerrain::getHeight(dst.x, dst.z), dst.z};
            }
        }
        player.atb -= 100.0f;
        player.swingTimer = 0.6f;
        cameraShake = std::max(cameraShake, 0.35f);
        int dmg = static_cast<int>(getAttackPower() * 2.15f) + randRange(4, 12);
        float stag = (getEquippedWeaponClass() == WeaponClass::SwordShield) ? 42.0f : 28.0f;
        pushVfx(VfxKind::SlashArc, player.pos + Vec3(0, 1.4f, 0), target->pos + Vec3(0, 1.1f, 0), {0.18f, 0.92f, 1.0f}, 0.5f, 1.6f);
        pushSound(SoundCue::SwordHit);
        damageEnemy(*target, dmg, ElementType::Physical, stag, true, "BRAVER");
        return true;
    }

    if (player.mp < 12) { addLog("Not enough MP!"); return false; }
    player.atb -= 100.0f;
    player.mp -= 12;
    player.castTimer = 0.55f;

    int magBase = getMagicPower() + randRange(6, 16);
    if (ability == AbilityId::Fire) {
        target->burnTimer = 5.0f;
        pushVfx(VfxKind::Fireball, player.pos + Vec3(0, 1.5f, 0), target->pos + Vec3(0, 1.2f, 0), {1.0f, 0.38f, 0.12f}, 0.55f, 1.3f);
        pushSound(SoundCue::FireCast);
        damageEnemy(*target, static_cast<int>(magBase * 1.45f), ElementType::Fire, 22.0f, false, "FIRE");
    } else if (ability == AbilityId::Blizzard) {
        target->chillTimer = 6.0f;
        pushVfx(VfxKind::IceSpike, target->pos + Vec3(0, 0.1f, 0), target->pos + Vec3(0, 2.8f, 0), {0.32f, 0.84f, 1.0f}, 0.75f, 1.35f);
        pushSound(SoundCue::IceCast);
        damageEnemy(*target, static_cast<int>(magBase * 1.35f), ElementType::Ice, 28.0f, false, "BLIZZARD");
    } else if (ability == AbilityId::Thunder) {
        pushVfx(VfxKind::LightningBolt, target->pos + Vec3(0, 14.0f, 0), target->pos + Vec3(0, 0.4f, 0), {0.98f, 0.94f, 0.32f}, 0.55f, 1.45f);
        pushSound(SoundCue::ThunderCast);
        cameraShake = std::max(cameraShake, 0.32f);
        damageEnemy(*target, static_cast<int>(magBase * 1.40f), ElementType::Lightning, 42.0f, false, "THUNDER");
    }
    return true;
}

bool GameState::useLimitBreak() {
    if (inCharacterCreator) return false;
    if (player.limit < 100.0f) {
        addLog("Limit Break not full (" + std::to_string(static_cast<int>(player.limit)) + "%)!");
        return false;
    }

    Enemy* target = findEnemyById(player.targetEnemyId);
    if (!target || !target->alive) {
        float bestD = 20.0f;
        for (auto& e : enemies) {
            if (!e.alive) continue;
            float d = distXZ(player.pos, e.pos);
            if (d < bestD) { bestD = d; target = &e; }
        }
        if (target) player.targetEnemyId = target->id;
    }
    if (!target || !target->alive) { addLog("No enemy nearby for Limit Break!"); return false; }

    Vec3 step = (target->pos - player.pos).normalized();
    Vec3 dst = target->pos - step * (target->radius + 1.5f);
    if (WorldTerrain::isWalkable(dst.x, dst.z)) {
        player.pos = {dst.x, WorldTerrain::getHeight(dst.x, dst.z), dst.z};
    }
    Vec3 dir = target->pos - player.pos;
    player.yaw = std::atan2(dir.x, dir.z);

    player.limit = 0.0f;
    player.weaponDrawn = true;
    player.swingTimer = 0.95f;
    limitCinematicTimer = 1.15f;
    cameraShake = 0.75f;

    pushVfx(VfxKind::CrossSlash, target->pos + Vec3(0, 1.4f, 0), target->pos + Vec3(0, 1.4f, 0), {0.20f, 0.98f, 0.92f}, 1.05f, 2.2f);
    pushSound(SoundCue::LimitBreak);
    addLog("LIMIT BREAK: CROSS-SLASH unleashed on " + target->name + "!");

    int dmg = static_cast<int>((getAttackPower() + getMagicPower()) * 2.65f) + randRange(15, 30);
    damageEnemy(*target, dmg, ElementType::Physical, 65.0f, true, "CROSS-SLASH");
    awardMeleeCombatXp(60);
    return true;
}

bool GameState::useInventorySlot(int slotIndex) {
    if (slotIndex < 0 || slotIndex >= static_cast<int>(player.inventory.size())) return false;
    auto& slot = player.inventory[static_cast<size_t>(slotIndex)];
    if (slot.id == ItemId::None || slot.count <= 0) return false;

    const auto& def = getItemDef(slot.id);
    if (def.category == ItemCategory::Food || def.category == ItemCategory::Consumable) {
        int heal = def.power;
        player.hp = std::min(player.maxHp, player.hp + heal);
        if (slot.id == ItemId::CookedMakoSalmon) player.mp = std::min(player.maxMp, player.mp + 25);
        else if (slot.id == ItemId::MakoPotion)  player.mp = std::min(player.maxMp, player.mp + 40);
        pushFloating(player.pos + Vec3(0, 2.2f, 0), "+" + std::to_string(heal) + " HP", {0.28f, 1.0f, 0.52f}, false);
        pushVfx(VfxKind::CureSpiral, player.pos, player.pos + Vec3(0, 2.4f, 0), {0.25f, 0.95f, 0.65f}, 0.65f, 0.9f);
        pushSound(SoundCue::CureCast);
        addLog(std::string("Used ") + def.name + " (+" + std::to_string(heal) + " HP).");
        removeItem(slot.id, 1);
        return true;
    }
    if (def.category == ItemCategory::Weapon) {
        ItemId old = player.equippedWeapon;
        player.equippedWeapon = slot.id;
        removeItem(slot.id, 1);
        if (old != ItemId::None) addItem(old, 1);
        // Auto-suggest matching Combat Style when swapping weapons (player can override anytime!)
        player.combatStyle = defaultStyleForWeapon(def.weaponClass);
        addLog(std::string("Equipped ") + def.name + " (" + getCombatStyleName(player.combatStyle) + ").");
        return true;
    }
    if (def.category == ItemCategory::Armor) {
        ItemId old = player.equippedArmor;
        player.equippedArmor = slot.id;
        removeItem(slot.id, 1);
        if (old != ItemId::None) addItem(old, 1);
        addLog(std::string("Equipped ") + def.name + "!");
        return true;
    }
    addLog(std::string(def.name) + ": " + def.desc);
    return false;
}

bool GameState::craftRecipe(int recipeId) {
    if (recipeId < 0 || recipeId >= static_cast<int>(RECIPES.size())) return false;
    const auto& r = RECIPES[static_cast<size_t>(recipeId)];

    int craftLvl = player.skills[static_cast<size_t>(SkillId::Crafting)].level;
    if (craftLvl < r.reqCraftingLevel) {
        addLog("Requires Crafting level " + std::to_string(r.reqCraftingLevel) + "!");
        return false;
    }
    if (countItem(r.ing1) < r.count1 || (r.ing2 != ItemId::None && countItem(r.ing2) < r.count2)) {
        addLog(std::string("Missing materials for ") + r.name + "!");
        return false;
    }

    removeItem(r.ing1, r.count1);
    if (r.ing2 != ItemId::None) removeItem(r.ing2, r.count2);

    bool isMasterworkWeapon = (r.output == ItemId::MakoBusterBlade ||
                               r.output == ItemId::MakoKatana ||
                               r.output == ItemId::MakoAegisShield);
    if (isMasterworkWeapon) {
        addItem(player.equippedWeapon, 1);
        player.equippedWeapon = r.output;
        player.combatStyle = defaultStyleForWeapon(getItemDef(r.output).weaponClass);
        addLog(std::string("Forged & equipped ") + r.name + "!");
        if (!quests[0].completed) quests[0].progress = 1;
    } else if (r.output == ItemId::MakoAegisArmor && player.equippedArmor != ItemId::MakoAegisArmor) {
        addItem(player.equippedArmor, 1);
        player.equippedArmor = ItemId::MakoAegisArmor;
        addLog("Forged & equipped Mako Aegis Plate!");
    } else {
        addItem(r.output, r.outputCount);
        addLog(std::string(r.isCooking ? "Cooked " : "Forged ") + r.name + "!");
    }

    addXp(SkillId::Crafting, r.xpReward);
    pushVfx(VfxKind::GatherSparks, player.pos + Vec3(0, 1.3f, 0), player.pos + Vec3(0, 2.0f, 0),
            r.isCooking ? Vec3(1.0f, 0.62f, 0.18f) : Vec3(0.22f, 0.96f, 0.88f), 0.7f, 1.3f);
    pushSound(SoundCue::CraftAnvil);

    if (r.output == ItemId::CookedMakoSalmon && !quests[1].completed) {
        quests[1].progress = std::min(quests[1].target, quests[1].progress + 1);
    }
    checkQuestProgress();
    return true;
}

void GameState::acceptAllAvailableQuests() {
    for (auto& q : quests) q.accepted = true;
}

void GameState::toggleAutoCombat() {
    player.autoCombat = !player.autoCombat;
    addLog(player.autoCombat ? "Auto-Combat enabled." : "Auto-Combat paused.");
}

void GameState::checkQuestProgress() {
    for (auto& q : quests) {
        if (!q.completed && q.progress >= q.target) {
            q.completed = true;
            player.gil += q.rewardGil;
            addXp(q.rewardSkill, q.rewardXp);
            if (q.rewardItem != ItemId::None) addItem(q.rewardItem, 1);
            pushFloating(player.pos + Vec3(0, 3.0f, 0), "QUEST COMPLETE!", {1.0f, 0.92f, 0.28f}, true);
            pushVfx(VfxKind::LevelUpPillar, player.pos, player.pos + Vec3(0, 6.0f, 0), {1.0f, 0.85f, 0.25f}, 1.5f, 1.6f);
            pushSound(SoundCue::LevelUp);
            addLog("Quest Complete: " + q.title + "! (+" + std::to_string(q.rewardGil) + " Gil)");
        }
    }
}

void GameState::update(float dt) {
    dt = clampf(dt, 0.0f, 0.1f);
    worldTime += dt;

    // Heroic idle breathing pose while customizing in Character Creator
    if (inCharacterCreator) {
        player.yaw = 0.0f;
        player.animPhase += dt * 2.0f;
        return;
    }

    cameraShake = std::max(0.0f, cameraShake - dt * 1.6f);
    limitCinematicTimer = std::max(0.0f, limitCinematicTimer - dt);
    player.swingTimer = std::max(0.0f, player.swingTimer - dt);
    player.castTimer = std::max(0.0f, player.castTimer - dt);
    player.hitFlash = std::max(0.0f, player.hitFlash - dt);
    if (activeDialogTimer > 0.0f) {
        activeDialogTimer = std::max(0.0f, activeDialogTimer - dt);
        if (activeDialogTimer <= 0.0f) { activeDialogNpc.clear(); activeDialogText.clear(); }
    }

    float atbRate = (player.action == PlayerAction::Combat) ? 24.0f : 14.0f;
    if (player.equippedWeapon == ItemId::MakoBusterBlade || player.equippedWeapon == ItemId::LifestreamStaff) {
        atbRate *= 1.25f;
    }
    player.atb = std::min(player.maxAtb, player.atb + atbRate * dt);

    Vec3 desiredDir{0.0f, 0.0f, 0.0f};
    bool moving = false;

    if (joyInput_.length() > 0.12f) {
        float sy = std::sin(joyCamYaw_);
        float cy = std::cos(joyCamYaw_);
        Vec3 forward{-sy, 0.0f, -cy};
        Vec3 right{cy, 0.0f, -sy};
        desiredDir = (right * joyInput_.x + forward * (-joyInput_.y));
        if (desiredDir.length() > 1e-4f) {
            desiredDir = desiredDir.normalized();
            moving = true;
            player.action = PlayerAction::Moving;
        }
    } else if (player.targetEnemyId != -1) {
        if (Enemy* e = findEnemyById(player.targetEnemyId)) {
            if (!e->alive) {
                player.targetEnemyId = -1;
                player.action = PlayerAction::Idle;
            } else {
                float d = distXZ(player.pos, e->pos);
                float engageDist = (getEquippedWeaponClass() == WeaponClass::MakoStaff)
                                       ? (e->radius + 7.5f)
                                       : (e->radius + 1.75f);
                if (d > engageDist) {
                    desiredDir = (e->pos - player.pos);
                    desiredDir.y = 0.0f;
                    desiredDir = desiredDir.normalized();
                    moving = true;
                } else {
                    player.yaw = angleLerp(player.yaw, std::atan2(e->pos.x - player.pos.x, e->pos.z - player.pos.z), dt * 10.0f);
                }
                player.action = PlayerAction::Combat;
                player.weaponDrawn = true;
            }
        }
    } else if (player.targetResourceId != -1) {
        if (ResourceNode* r = findResourceById(player.targetResourceId)) {
            if (r->depleted) {
                player.targetResourceId = -1;
                player.action = PlayerAction::Idle;
            } else {
                float d = distXZ(player.pos, r->pos);
                float stopDist = r->radius + 1.45f;
                if (d > stopDist) {
                    desiredDir = (r->pos - player.pos);
                    desiredDir.y = 0.0f;
                    desiredDir = desiredDir.normalized();
                    moving = true;
                    player.action = PlayerAction::Moving;
                } else {
                    player.yaw = angleLerp(player.yaw, std::atan2(r->pos.x - player.pos.x, r->pos.z - player.pos.z), dt * 10.0f);
                    if (r->type == ResourceType::OakTree || r->type == ResourceType::AetherWillow) player.action = PlayerAction::Woodcutting;
                    else if (r->type == ResourceType::IronVein || r->type == ResourceType::MithrilVein || r->type == ResourceType::MakoCrystalVein) player.action = PlayerAction::Mining;
                    else if (r->type == ResourceType::FishingTrout || r->type == ResourceType::FishingMakoSalmon) player.action = PlayerAction::Fishing;
                    else if (r->type == ResourceType::CraftingAnvil) player.action = PlayerAction::Crafting;
                    else if (r->type == ResourceType::CookingCampfire) player.action = PlayerAction::Cooking;
                }
            }
        }
    } else if (player.targetNpcId != -1) {
        if (Npc* npc = findNpcById(player.targetNpcId)) {
            float d = distXZ(player.pos, npc->pos);
            if (d > 2.8f) {
                desiredDir = (npc->pos - player.pos);
                desiredDir.y = 0.0f;
                desiredDir = desiredDir.normalized();
                moving = true;
                player.action = PlayerAction::Moving;
            } else {
                player.yaw = angleLerp(player.yaw, std::atan2(npc->pos.x - player.pos.x, npc->pos.z - player.pos.z), dt * 10.0f);
                activeDialogNpc = npc->name + " — " + npc->title;
                activeDialogText = npc->dialogue;
                activeDialogTimer = 7.0f;
                addLog(npc->name + ": \"" + npc->dialogue + "\"");
                player.targetNpcId = -1;
                player.action = PlayerAction::Idle;
            }
        }
    } else if (player.hasMoveTarget) {
        float d = distXZ(player.pos, player.targetPos);
        if (d > 0.35f) {
            desiredDir = (player.targetPos - player.pos);
            desiredDir.y = 0.0f;
            desiredDir = desiredDir.normalized();
            moving = true;
            player.action = PlayerAction::Moving;
        } else {
            player.hasMoveTarget = false;
            player.action = PlayerAction::Idle;
        }
    }

    // Smooth acceleration/deceleration + knockback damping for natural RPG movement physics
    Vec3 targetVel = moving ? (desiredDir * player.moveSpeed) : Vec3{0.0f, 0.0f, 0.0f};
    float accelRate = moving ? 14.0f : 11.0f;
    player.vel = lerp(player.vel, targetVel, std::min(1.0f, dt * accelRate));
    player.knockbackVel = player.knockbackVel * std::exp(-9.5f * dt);

    Vec3 totalVel = player.vel + player.knockbackVel;
    float horizSpeed = std::sqrt(totalVel.x * totalVel.x + totalVel.z * totalVel.z);
    if (horizSpeed > 0.02f) {
        Vec3 next = player.pos + totalVel * dt;
        if (WorldTerrain::isWalkable(next.x, next.z)) {
            player.pos.x = next.x;
            player.pos.z = next.z;
        } else if (WorldTerrain::isWalkable(next.x, player.pos.z)) {
            player.pos.x = next.x;
            player.vel.z *= 0.25f;
        } else if (WorldTerrain::isWalkable(player.pos.x, next.z)) {
            player.pos.z = next.z;
            player.vel.x *= 0.25f;
        } else {
            player.hasMoveTarget = false;
            player.vel = {0.0f, 0.0f, 0.0f};
        }
    }

    float groundY = WorldTerrain::getWalkHeight(player.pos.x, player.pos.z);
    player.pos.y = lerpf(player.pos.y, groundY, std::min(1.0f, dt * 16.0f));

    if (moving) {
        player.yaw = angleLerp(player.yaw, std::atan2(desiredDir.x, desiredDir.z), std::min(1.0f, dt * 12.0f));
    }

    // Second-order spring-damper forward sprint lean & hit recoil (realistic inertia!)
    float moveSpeedOnly = std::sqrt(player.vel.x * player.vel.x + player.vel.z * player.vel.z);
    player.speedNorm = clampf(moveSpeedOnly / std::max(0.1f, player.moveSpeed), 0.0f, 1.0f);
    float targetLean = player.speedNorm * 0.16f;
    player.leanVel += ((targetLean - player.leanSpring) * 65.0f - player.leanVel * 11.0f) * dt;
    player.leanSpring = clampf(player.leanSpring + player.leanVel * dt, -0.35f, 0.35f);

    player.recoilVel += ((-player.recoilSpring) * 95.0f - player.recoilVel * 12.0f) * dt;
    player.recoilSpring = clampf(player.recoilSpring + player.recoilVel * dt, -0.45f, 0.45f);

    // Advance stride phase proportionally to actual velocity so feet never slide or bounce!
    player.animPhase += dt * (1.8f + player.speedNorm * 9.2f);

    nearAnvil = false;
    nearCampfire = false;
    for (auto& r : resources) {
        r.shakeTimer = std::max(0.0f, r.shakeTimer - dt);
        if (r.depleted) {
            r.respawnTimer -= dt;
            if (r.respawnTimer <= 0.0f) { r.depleted = false; r.respawnTimer = 0.0f; }
        }
        if (r.type == ResourceType::CraftingAnvil && distXZ(player.pos, r.pos) < 5.5f) nearAnvil = true;
        if (r.type == ResourceType::CookingCampfire && distXZ(player.pos, r.pos) < 5.5f) nearCampfire = true;
    }

    for (auto& e : enemies) {
        e.hitFlash = std::max(0.0f, e.hitFlash - dt);
        e.attackCooldown = std::max(0.0f, e.attackCooldown - dt);
        e.attackTimer = std::max(0.0f, e.attackTimer - dt);
        e.chillTimer = std::max(0.0f, e.chillTimer - dt);
        if (!e.alive) {
            e.respawnTimer -= dt;
            if (e.respawnTimer <= 0.0f) {
                e.alive = true; e.hp = e.maxHp; e.pos = e.homePos;
                e.vel = {0, 0, 0}; e.knockbackVel = {0, 0, 0};
                e.recoilSpring = 0.0f; e.recoilVel = 0.0f; e.speedNorm = 0.0f;
                e.stagger = 0.0f; e.staggered = false;
            }
            continue;
        }

        // Integrate knockback & torso spring recoil even while staggered!
        e.knockbackVel = e.knockbackVel * std::exp(-8.5f * dt);
        e.recoilVel += ((-e.recoilSpring) * 85.0f - e.recoilVel * 10.5f) * dt;
        e.recoilSpring = clampf(e.recoilSpring + e.recoilVel * dt, -0.55f, 0.55f);

        if (e.knockbackVel.lengthSq() > 0.002f) {
            Vec3 kbNext = e.pos + e.knockbackVel * dt;
            if (WorldTerrain::isWalkable(kbNext.x, kbNext.z)) {
                e.pos.x = kbNext.x;
                e.pos.z = kbNext.z;
                e.pos.y = WorldTerrain::getWalkHeight(e.pos.x, e.pos.z);
            }
        }

        if (e.staggered) {
            e.vel = e.vel * std::exp(-10.0f * dt);
            e.speedNorm = clampf(e.vel.length() / 3.2f, 0.0f, 1.0f);
            e.staggerTimer -= dt;
            if (e.staggerTimer <= 0.0f) { e.staggered = false; e.stagger = 0.0f; }
            continue;
        }

        float distPlayer = distXZ(e.pos, player.pos);
        float distHome = distXZ(e.pos, e.homePos);
        bool engaged = (player.targetEnemyId == e.id) || (distPlayer < 9.5f && distHome < 14.0f);
        float speed = (e.chillTimer > 0.0f ? 1.8f : 3.2f) * (e.isBoss ? 0.78f : 1.0f);

        Vec3 desiredEnemyVel{0.0f, 0.0f, 0.0f};
        if (engaged && distPlayer > e.radius + 1.55f) {
            Vec3 d = (player.pos - e.pos); d.y = 0.0f; d = d.normalized();
            desiredEnemyVel = d * speed;
            e.yaw = angleLerp(e.yaw, std::atan2(d.x, d.z), dt * 7.0f);
        } else if (!engaged && distHome > 1.2f) {
            Vec3 d = (e.homePos - e.pos); d.y = 0.0f; d = d.normalized();
            desiredEnemyVel = d * 2.4f;
            e.yaw = angleLerp(e.yaw, std::atan2(d.x, d.z), dt * 5.0f);
        } else {
            if (engaged) e.yaw = angleLerp(e.yaw, std::atan2(player.pos.x - e.pos.x, player.pos.z - e.pos.z), dt * 8.0f);
        }

        e.vel = lerp(e.vel, desiredEnemyVel, std::min(1.0f, dt * 8.5f));
        float eSpd = std::sqrt(e.vel.x * e.vel.x + e.vel.z * e.vel.z);
        if (eSpd > 0.03f) {
            Vec3 next = e.pos + e.vel * dt;
            if (WorldTerrain::isWalkable(next.x, next.z)) {
                e.pos.x = next.x; e.pos.z = next.z;
                e.pos.y = WorldTerrain::getWalkHeight(e.pos.x, e.pos.z);
            }
        }
        e.speedNorm = clampf(eSpd / std::max(0.5f, speed), 0.0f, 1.0f);
        float gaitMul = (e.kind == EnemyKind::GuardHound) ? 10.5f : (e.isBoss ? 5.2f : 7.8f);
        e.animPhase += dt * (1.6f + e.speedNorm * gaitMul);
    }

    for (auto it = floatingEvents.begin(); it != floatingEvents.end(); ) {
        it->age += dt;
        it->worldPos.y += dt * 0.95f;
        if (it->age >= it->lifetime) it = floatingEvents.erase(it);
        else ++it;
    }
    for (auto it = vfxEvents.begin(); it != vfxEvents.end(); ) {
        it->age += dt;
        if (it->age >= it->duration) it = vfxEvents.erase(it);
        else ++it;
    }

    tickAccumulator += dt;
    while (tickAccumulator >= TICK_INTERVAL) {
        tickAccumulator -= TICK_INTERVAL;
        onGameTick();
    }
}

void GameState::onGameTick() {
    ++tickCount;
    if (tickCount % 3 == 0) {
        if (player.mp < player.maxMp) player.mp = std::min(player.maxMp, player.mp + 2);
        if (player.action != PlayerAction::Combat && player.hp < player.maxHp) {
            player.hp = std::min(player.maxHp, player.hp + 3);
        }
    }
    processPlayerTick();
    processEnemyTicks();
}

void GameState::processPlayerTick() {
    if (player.targetEnemyId != -1 && player.autoCombat) {
        Enemy* e = findEnemyById(player.targetEnemyId);
        WeaponClass wc = getEquippedWeaponClass();
        float range = (wc == WeaponClass::MakoStaff) ? (e ? e->radius + 8.5f : 9.0f) : (e ? e->radius + 2.3f : 3.0f);

        if (e && e->alive && distXZ(player.pos, e->pos) <= range) {
            // Katana strikes faster (every 2 ticks with high crit), others every 2 ticks
            if (tickCount % 2 == 0) {
                player.swingTimer = 0.45f;
                int critChance = 15;
                if (player.combatStyle == CombatStyle::Accurate) critChance += 12;
                if (wc == WeaponClass::Katana) critChance += 15;
                bool crit = static_cast<int>(nextRand() % 100) < critChance;

                if (wc == WeaponClass::MakoStaff) {
                    int mag = getMagicPower();
                    int dmg = randRange(std::max(4, mag / 2), mag);
                    player.atb = std::min(player.maxAtb, player.atb + 22.0f);
                    pushVfx(VfxKind::Fireball, player.pos + Vec3(0, 1.5f, 0), e->pos + Vec3(0, 1.1f, 0), {0.18f, 0.96f, 0.85f}, 0.35f, 0.7f);
                    pushSound(SoundCue::IceCast);
                    damageEnemy(*e, dmg, ElementType::Lightning, 12.0f, crit);
                } else {
                    int atk = getAttackPower();
                    int dmg = randRange(std::max(3, atk / 2), atk);
                    float stag = (wc == WeaponClass::SwordShield) ? 14.0f : (crit ? 14.0f : 8.5f);
                    player.atb = std::min(player.maxAtb, player.atb + 18.0f);
                    Vec3 slashCol = (wc == WeaponClass::Katana) ? Vec3(0.75f, 0.94f, 1.0f)
                                  : (player.equippedWeapon == ItemId::MakoBusterBlade ? Vec3(0.18f, 0.96f, 0.85f) : Vec3(0.88f, 0.92f, 1.0f));
                    pushVfx(VfxKind::SlashArc, player.pos + Vec3(0, 1.3f, 0), e->pos + Vec3(0, 1.1f, 0), slashCol, 0.32f, 1.15f);
                    pushSound(SoundCue::SwordHit);
                    damageEnemy(*e, dmg, ElementType::Physical, stag, crit);
                }
            }
        }
        return;
    }

    if (player.targetResourceId != -1) {
        ResourceNode* r = findResourceById(player.targetResourceId);
        if (!r || r->depleted) { player.targetResourceId = -1; player.action = PlayerAction::Idle; return; }
        if (distXZ(player.pos, r->pos) > r->radius + 2.1f) return;

        if (r->type == ResourceType::CraftingAnvil) {
            addLog("At Cid's Mako Anvil! Open Craft to forge Mako weapons & armor.");
            player.targetResourceId = -1; player.action = PlayerAction::Idle; return;
        }
        if (r->type == ResourceType::CookingCampfire) {
            if (countItem(ItemId::RawMakoSalmon) > 0) { craftRecipe(1); return; }
            if (countItem(ItemId::RawTrout) > 0) { craftRecipe(0); return; }
            addLog("At the Campfire! Catch Trout or Mako Salmon at the SE Pier to cook.");
            player.targetResourceId = -1; player.action = PlayerAction::Idle; return;
        }

        SkillId sk = r->requiredSkill();
        int skLvl = player.skills[static_cast<size_t>(sk)].level;
        if (skLvl < r->requiredLevel()) {
            addLog(std::string("Need ") + player.skills[static_cast<size_t>(sk)].name +
                   " level " + std::to_string(r->requiredLevel()) + " for " + r->label() + "!");
            player.targetResourceId = -1; player.action = PlayerAction::Idle; return;
        }

        if (tickCount % 2 == 0) {
            player.swingTimer = 0.42f;
            r->shakeTimer = 0.3f;
            player.atb = std::min(player.maxAtb, player.atb + 10.0f);

            Vec3 sparkCol = {0.95f, 0.80f, 0.35f};
            if (r->type == ResourceType::MakoCrystalVein || r->type == ResourceType::AetherWillow) sparkCol = {0.18f, 0.98f, 0.84f};
            else if (sk == SkillId::Fishing) sparkCol = {0.32f, 0.82f, 1.0f};
            pushVfx(VfxKind::GatherSparks, r->pos + Vec3(0, 1.0f, 0), r->pos + Vec3(0, 1.8f, 0), sparkCol, 0.4f, 0.9f);

            if (sk == SkillId::Mining) pushSound(SoundCue::MineHit);
            else if (sk == SkillId::Woodcutting) pushSound(SoundCue::ChopHit);
            else if (sk == SkillId::Fishing) pushSound(SoundCue::FishSplash);

            int chance = std::min(92, 48 + skLvl * 7);
            if (static_cast<int>(nextRand() % 100) < chance) {
                ItemId reward = ItemId::OakLogs;
                int xp = 25;
                switch (r->type) {
                    case ResourceType::OakTree:          reward = ItemId::OakLogs;       xp = 28; break;
                    case ResourceType::AetherWillow:     reward = ItemId::AetherLogs;    xp = 52; break;
                    case ResourceType::IronVein:         reward = ItemId::IronOre;       xp = 32; break;
                    case ResourceType::MithrilVein:      reward = ItemId::MithrilOre;    xp = 56; break;
                    case ResourceType::MakoCrystalVein:  reward = ItemId::MakoCrystal;   xp = 68; break;
                    case ResourceType::FishingTrout:     reward = ItemId::RawTrout;      xp = 34; break;
                    case ResourceType::FishingMakoSalmon:reward = ItemId::RawMakoSalmon; xp = 60; break;
                    default: break;
                }
                addItem(reward, 1);
                addXp(sk, xp);
                pushSound(SoundCue::ItemPickup);
                addLog(std::string("Gathered 1 ") + getItemDef(reward).name + ".");

                if (sk != SkillId::Fishing && (nextRand() % 100) < 35) {
                    r->depleted = true;
                    r->respawnTimer = r->maxRespawn;
                    player.targetResourceId = -1;
                    player.action = PlayerAction::Idle;
                    addLog(std::string(r->label()) + " depleted. Regenerating...");
                }
            }
        }
    }
}

void GameState::processEnemyTicks() {
    for (auto& e : enemies) {
        if (!e.alive) continue;
        if (e.burnTimer > 0.0f) {
            e.burnTimer = std::max(0.0f, e.burnTimer - TICK_INTERVAL);
            if (tickCount % 2 == 0) {
                damageEnemy(e, 6 + getMagicPower() / 4, ElementType::Fire, 4.0f, false, "BURN");
                if (!e.alive) continue;
            }
        }
        if (e.staggered) continue;

        float dist = distXZ(e.pos, player.pos);
        if (dist <= e.radius + 2.1f && e.attackCooldown <= 0.0f) {
            e.attackCooldown = e.chillTimer > 0.0f ? 2.6f : 1.75f;
            e.attackTimer = 0.48f;
            int raw = randRange(std::max(2, e.attackPower / 2), e.attackPower);
            int mitigated = std::max(1, raw - getDefensePower() / 4);
            player.hp = std::max(0, player.hp - mitigated);
            player.hitFlash = 0.25f;
            Vec3 push = player.pos - e.pos;
            push.y = 0.0f;
            if (push.lengthSq() > 1e-4f) push = push.normalized();
            player.knockbackVel = player.knockbackVel + push * (e.isBoss ? 3.8f : 1.8f);
            player.recoilVel += (e.isBoss ? 10.5f : 6.2f);
            player.limit = std::min(100.0f, player.limit + 9.5f);
            pushFloating(player.pos + Vec3(0, 2.0f, 0), "-" + std::to_string(mitigated), {1.0f, 0.28f, 0.28f}, false);
            pushSound(SoundCue::EnemyHit);

            if (player.autoCombat && player.targetEnemyId == -1) {
                player.targetEnemyId = e.id;
                player.weaponDrawn = true;
                player.action = PlayerAction::Combat;
            }

            if (player.hp <= 0) {
                player.hp = player.maxHp;
                player.mp = player.maxMp;
                player.pos = {0.0f, WorldTerrain::getHeight(0.0f, 8.5f), 8.5f};
                player.targetEnemyId = -1;
                player.targetResourceId = -1;
                player.hasMoveTarget = false;
                player.action = PlayerAction::Idle;
                addLog("The Lifestream restores you at Aetherbrook Fountain.");
            }
        }
    }
}

std::string GameState::serializeSave() const {
    std::ostringstream os;
    os << "MR2|" << player.pos.x << "," << player.pos.z << "|"
       << player.hp << "," << player.mp << "," << player.gil << ","
       << static_cast<int>(player.equippedWeapon) << "," << static_cast<int>(player.equippedArmor) << ","
       << static_cast<int>(player.combatStyle) << "|";
    for (size_t i = 0; i < SKILL_COUNT; ++i) {
        if (i) os << ",";
        os << player.skills[i].xp;
    }
    os << "|";
    for (size_t i = 0; i < player.inventory.size(); ++i) {
        if (i) os << ",";
        os << static_cast<int>(player.inventory[i].id) << ":" << player.inventory[i].count;
    }
    os << "|";
    for (size_t i = 0; i < quests.size(); ++i) {
        if (i) os << ",";
        os << (quests[i].completed ? 1 : 0) << ":" << quests[i].progress;
    }
    os << "|" << player.profile.name << "," << player.profile.build << ","
       << player.profile.hairStyle << "," << player.profile.hairColorIdx << ","
       << player.profile.skinToneIdx << "," << player.profile.outfitIdx << ","
       << (player.profile.created ? 1 : 0);
    return os.str();
}

bool GameState::deserializeSave(const std::string& data) {
    bool isV2 = (data.rfind("MR2|", 0) == 0);
    bool isV1 = (data.rfind("MR1|", 0) == 0);
    if (!isV2 && !isV1) return false;

    std::vector<std::string> parts;
    std::stringstream ss(data);
    std::string seg;
    while (std::getline(ss, seg, '|')) parts.push_back(seg);
    if (parts.size() < 6) return false;

    float px = 0, pz = 9.5f;
    if (std::sscanf(parts[1].c_str(), "%f,%f", &px, &pz) == 2 && WorldTerrain::isWalkable(px, pz)) {
        player.pos = {px, WorldTerrain::getHeight(px, pz), pz};
        player.targetPos = player.pos;
    }
    int hp = 120, mp = 60, gil = 120, wep = 10, arm = 17, style = 1;
    int read = std::sscanf(parts[2].c_str(), "%d,%d,%d,%d,%d,%d", &hp, &mp, &gil, &wep, &arm, &style);
    if (read >= 5) {
        player.hp = std::max(1, hp);
        player.mp = std::max(0, mp);
        player.gil = std::max(0, gil);
        if (wep > 0 && wep < static_cast<int>(ItemId::Count)) player.equippedWeapon = static_cast<ItemId>(wep);
        if (arm > 0 && arm < static_cast<int>(ItemId::Count)) player.equippedArmor = static_cast<ItemId>(arm);
        if (read >= 6 && style >= 0 && style <= 3) player.combatStyle = static_cast<CombatStyle>(style);
    }

    std::stringstream sks(parts[3]);
    size_t idx = 0;
    while (std::getline(sks, seg, ',') && idx < SKILL_COUNT) {
        int xp = std::max(0, std::atoi(seg.c_str()));
        player.skills[idx].xp = xp;
        player.skills[idx].level = levelForXp(xp);
        ++idx;
    }
    player.maxHp = 110 + getCombatLevel() * 10;
    player.hp = std::min(player.hp, player.maxHp);
    player.maxMp = 55 + player.skills[static_cast<size_t>(SkillId::Magic)].level * 6;
    player.mp = std::min(player.mp, player.maxMp);

    std::stringstream invs(parts[4]);
    idx = 0;
    while (std::getline(invs, seg, ',') && idx < player.inventory.size()) {
        int id = 0, cnt = 0;
        if (std::sscanf(seg.c_str(), "%d:%d", &id, &cnt) == 2 && id >= 0 && id < static_cast<int>(ItemId::Count)) {
            player.inventory[idx].id = static_cast<ItemId>(id);
            player.inventory[idx].count = std::max(0, cnt);
        }
        ++idx;
    }

    std::stringstream qs(parts[5]);
    idx = 0;
    while (std::getline(qs, seg, ',') && idx < quests.size()) {
        int comp = 0, prog = 0;
        if (std::sscanf(seg.c_str(), "%d:%d", &comp, &prog) == 2) {
            quests[idx].completed = (comp != 0);
            quests[idx].progress = prog;
        }
        ++idx;
    }

    if (isV2 && parts.size() >= 7) {
        std::vector<std::string> prof;
        std::stringstream ps(parts[6]);
        while (std::getline(ps, seg, ',')) prof.push_back(seg);
        if (prof.size() >= 7) {
            player.profile.name = sanitizeName(prof[0]);
            player.profile.build = std::atoi(prof[1].c_str());
            player.profile.hairStyle = std::atoi(prof[2].c_str());
            player.profile.hairColorIdx = std::atoi(prof[3].c_str());
            player.profile.skinToneIdx = std::atoi(prof[4].c_str());
            player.profile.outfitIdx = std::atoi(prof[5].c_str());
            player.profile.created = (std::atoi(prof[6].c_str()) != 0);
            inCharacterCreator = !player.profile.created;
        }
    }
    return true;
}

static std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        if (c == '\"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else out += c;
    }
    return out;
}

std::string GameState::buildStateJson() const {
    std::ostringstream os;
    Biome b = WorldTerrain::getBiome(player.pos.x, player.pos.z);

    os << "{";
    os << "\"creator\":" << (inCharacterCreator ? "true" : "false") << ",";
    os << "\"biome\":\"" << WorldTerrain::getBiomeName(b) << "\",";
    os << "\"player\":{";
    os << "\"name\":\"" << jsonEscape(player.profile.name) << "\",";
    os << "\"build\":" << player.profile.build << ",\"hairStyle\":" << player.profile.hairStyle << ",";
    os << "\"hairColor\":" << player.profile.hairColorIdx << ",\"skinTone\":" << player.profile.skinToneIdx << ",";
    os << "\"outfit\":" << player.profile.outfitIdx << ",";
    os << "\"combatStyle\":" << static_cast<int>(player.combatStyle) << ",";
    os << "\"combatStyleName\":\"" << getCombatStyleName(player.combatStyle) << "\",";
    os << "\"combatStyleXp\":\"" << getCombatStyleXpLabel(player.combatStyle) << "\",";
    os << "\"weaponClass\":" << static_cast<int>(getEquippedWeaponClass()) << ",";
    os << "\"x\":" << player.pos.x << ",\"z\":" << player.pos.z << ",\"yaw\":" << player.yaw << ",";
    os << "\"hp\":" << player.hp << ",\"maxHp\":" << player.maxHp << ",";
    os << "\"mp\":" << player.mp << ",\"maxMp\":" << player.maxMp << ",";
    os << "\"atb\":" << player.atb << ",\"maxAtb\":" << player.maxAtb << ",";
    os << "\"limit\":" << player.limit << ",\"gil\":" << player.gil << ",";
    os << "\"combatLevel\":" << getCombatLevel() << ",\"totalLevel\":" << getTotalLevel() << ",";
    os << "\"atk\":" << getAttackPower() << ",\"def\":" << getDefensePower() << ",\"mag\":" << getMagicPower() << ",";
    os << "\"weapon\":\"" << getItemDef(player.equippedWeapon).name << "\",";
    os << "\"armor\":\"" << getItemDef(player.equippedArmor).name << "\",";
    os << "\"autoCombat\":" << (player.autoCombat ? "true" : "false") << ",";
    os << "\"action\":" << static_cast<int>(player.action) << ",";
    os << "\"nearAnvil\":" << (nearAnvil ? "true" : "false") << ",";
    os << "\"nearCampfire\":" << (nearCampfire ? "true" : "false");
    os << "},";

    const Enemy* tgt = nullptr;
    for (const auto& e : enemies) {
        if (e.id == player.targetEnemyId && e.alive) { tgt = &e; break; }
    }
    if (tgt) {
        const char* weakStr = "None";
        if (tgt->weakness == ElementType::Fire) weakStr = "Fire";
        else if (tgt->weakness == ElementType::Ice) weakStr = "Ice";
        else if (tgt->weakness == ElementType::Lightning) weakStr = "Thunder";
        os << "\"target\":{";
        os << "\"name\":\"" << jsonEscape(tgt->name) << "\",\"level\":" << tgt->combatLevel << ",";
        os << "\"hp\":" << tgt->hp << ",\"maxHp\":" << tgt->maxHp << ",";
        os << "\"stagger\":" << tgt->stagger << ",\"staggered\":" << (tgt->staggered ? "true" : "false") << ",";
        os << "\"weakness\":\"" << weakStr << "\",\"boss\":" << (tgt->isBoss ? "true" : "false");
        os << "},";
    } else {
        os << "\"target\":null,";
    }

    os << "\"skills\":[";
    for (size_t i = 0; i < SKILL_COUNT; ++i) {
        if (i) os << ",";
        const auto& s = player.skills[i];
        int curBase = xpForLevel(s.level);
        int nextBase = xpForLevel(s.level + 1);
        float pct = nextBase > curBase ? clampf(float(s.xp - curBase) / float(nextBase - curBase), 0.0f, 1.0f) : 1.0f;
        os << "{\"name\":\"" << s.name << "\",\"level\":" << s.level << ",\"xp\":" << s.xp << ",\"pct\":" << pct << "}";
    }
    os << "],";

    os << "\"inventory\":[";
    for (size_t i = 0; i < player.inventory.size(); ++i) {
        if (i) os << ",";
        const auto& sl = player.inventory[i];
        const auto& d = getItemDef(sl.id);
        os << "{\"slot\":" << i << ",\"id\":" << static_cast<int>(sl.id)
           << ",\"name\":\"" << d.name << "\",\"count\":" << sl.count
           << ",\"cat\":" << static_cast<int>(d.category)
           << ",\"desc\":\"" << jsonEscape(d.desc) << "\"}";
    }
    os << "],";

    os << "\"recipes\":[";
    for (size_t i = 0; i < RECIPES.size(); ++i) {
        if (i) os << ",";
        const auto& r = RECIPES[i];
        bool canCraft = countItem(r.ing1) >= r.count1 &&
                        (r.ing2 == ItemId::None || countItem(r.ing2) >= r.count2) &&
                        player.skills[static_cast<size_t>(SkillId::Crafting)].level >= r.reqCraftingLevel;
        std::string req = std::to_string(r.count1) + "x " + getItemDef(r.ing1).name;
        if (r.ing2 != ItemId::None) {
            req += " + " + std::to_string(r.count2) + "x " + getItemDef(r.ing2).name;
        }
        os << "{\"id\":" << r.id << ",\"name\":\"" << r.name << "\",\"req\":\"" << req
           << "\",\"canCraft\":" << (canCraft ? "true" : "false")
           << ",\"cooking\":" << (r.isCooking ? "true" : "false") << "}";
    }
    os << "],";

    os << "\"quests\":[";
    for (size_t i = 0; i < quests.size(); ++i) {
        if (i) os << ",";
        const auto& q = quests[i];
        os << "{\"id\":" << q.id << ",\"title\":\"" << jsonEscape(q.title)
           << "\",\"obj\":\"" << jsonEscape(q.objectiveText)
           << "\",\"progress\":" << q.progress << ",\"target\":" << q.target
           << ",\"done\":" << (q.completed ? "true" : "false") << "}";
    }
    os << "],";

    os << "\"dialog\":{\"npc\":\"" << jsonEscape(activeDialogNpc)
       << "\",\"text\":\"" << jsonEscape(activeDialogText) << "\"},";

    os << "\"logs\":[";
    size_t startLog = combatLog.size() > 5 ? combatLog.size() - 5 : 0;
    for (size_t i = startLog; i < combatLog.size(); ++i) {
        if (i > startLog) os << ",";
        os << "\"" << jsonEscape(combatLog[i]) << "\"";
    }
    os << "],";

    os << "\"minimap\":{\"enemies\":[";
    bool first = true;
    for (const auto& e : enemies) {
        if (!e.alive) continue;
        if (!first) os << ",";
        first = false;
        os << "{\"x\":" << e.pos.x << ",\"z\":" << e.pos.z << ",\"boss\":" << (e.isBoss ? "true" : "false") << "}";
    }
    os << "],\"nodes\":[";
    first = true;
    for (const auto& r : resources) {
        if (r.depleted) continue;
        if (!first) os << ",";
        first = false;
        os << "{\"x\":" << r.pos.x << ",\"z\":" << r.pos.z << ",\"t\":" << static_cast<int>(r.type) << "}";
    }
    os << "]}";
    os << "}";
    return os.str();
}

} // namespace mr
