#include "game/GameState.hpp"
#include "game/WorldTerrain.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace mr;

static void testTerrainAndBiomes() {
    assert(WorldTerrain::getBiome(0.0f, 0.0f) == Biome::CitadelPlaza);
    assert(WorldTerrain::getBiome(-24.0f, 20.0f) == Biome::MakoForest);
    assert(WorldTerrain::getBiome(32.0f, -22.0f) == Biome::CrystalQuarry);
    assert(WorldTerrain::getBiome(0.0f, -44.0f) == Biome::AncientRuins);
    assert(WorldTerrain::isWalkable(0.0f, 9.0f));
    assert(!WorldTerrain::isWalkable(0.0f, 0.0f));
    assert(WorldTerrain::isWalkable(20.0f, 19.5f));
    assert(!WorldTerrain::isWalkable(80.0f, 0.0f));
    std::printf("[PASS] testTerrainAndBiomes\n");
}

static void testCharacterCreationAndStyles() {
    GameState gs;
    assert(gs.inCharacterCreator);

    // Customize hero with Katana (defaults to Accurate / Attack XP)
    gs.finalizeCharacter("Zack Fair", 2, 1, 2, 2, 1, 1);
    assert(!gs.inCharacterCreator);
    assert(gs.player.profile.name == "Zack Fair");
    assert(gs.player.profile.hairStyle == 1);
    assert(gs.player.equippedWeapon == ItemId::SoldierKatana);
    assert(gs.player.combatStyle == CombatStyle::Accurate);
    assert(gs.countItem(ItemId::IronBusterSword) == 1);
    assert(gs.countItem(ItemId::CitadelBladeShield) == 1);

    // Verify Accurate trains Attack XP only
    Enemy& e = gs.enemies[0];
    gs.player.pos = e.pos + Vec3(0, 0, 2.0f);
    gs.player.targetEnemyId = e.id;
    gs.player.atb = 200.0f;
    gs.castAbility(AbilityId::Braver);
    assert(gs.player.skills[static_cast<size_t>(SkillId::Attack)].xp > 0);
    assert(gs.player.skills[static_cast<size_t>(SkillId::Strength)].xp == 0);
    assert(gs.player.skills[static_cast<size_t>(SkillId::Defense)].xp == 0);

    // Switch to Aggressive -> trains Strength XP
    gs.setCombatStyle(CombatStyle::Aggressive);
    gs.player.atb = 200.0f;
    gs.castAbility(AbilityId::Braver);
    assert(gs.player.skills[static_cast<size_t>(SkillId::Strength)].xp > 0);

    // Switch to Defensive -> trains Defense XP
    gs.setCombatStyle(CombatStyle::Defensive);
    Enemy& e2 = gs.enemies[1];
    gs.player.pos = e2.pos + Vec3(0, 0, 2.0f);
    gs.player.targetEnemyId = e2.id;
    gs.player.atb = 200.0f;
    gs.castAbility(AbilityId::Braver);
    assert(gs.player.skills[static_cast<size_t>(SkillId::Defense)].xp > 0);

    // Switch to Controlled -> trains Attack + Strength + Defense together!
    int atkBefore = gs.player.skills[static_cast<size_t>(SkillId::Attack)].xp;
    int strBefore = gs.player.skills[static_cast<size_t>(SkillId::Strength)].xp;
    int defBefore = gs.player.skills[static_cast<size_t>(SkillId::Defense)].xp;
    gs.setCombatStyle(CombatStyle::Controlled);
    gs.player.atb = 200.0f;
    gs.castAbility(AbilityId::Braver);
    assert(gs.player.skills[static_cast<size_t>(SkillId::Attack)].xp > atkBefore);
    assert(gs.player.skills[static_cast<size_t>(SkillId::Strength)].xp > strBefore);
    assert(gs.player.skills[static_cast<size_t>(SkillId::Defense)].xp > defBefore);
    std::printf("[PASS] testCharacterCreationAndStyles\n");
}

static void testCombatAtbStaggerLimit() {
    GameState gs;
    gs.finalizeCharacter("Cloud", 0, 0, 0, 1, 0, 0);
    Enemy& e = gs.enemies[0];
    gs.player.pos = e.pos + Vec3(0.0f, 0.0f, 2.0f);
    gs.player.targetEnemyId = e.id;
    gs.player.atb = 200.0f;
    gs.player.mp = 60;

    int hpBefore = e.hp;
    assert(gs.castAbility(AbilityId::Fire));
    assert(e.hp < hpBefore);
    assert(gs.player.atb < 150.0f);

    Enemy* boss = nullptr;
    for (auto& en : gs.enemies) if (en.isBoss) boss = &en;
    assert(boss != nullptr);
    gs.player.pos = boss->pos + Vec3(0.0f, 0.0f, 4.0f);
    gs.player.targetEnemyId = boss->id;
    gs.player.limit = 100.0f;
    int bossHpBefore = boss->hp;
    assert(gs.useLimitBreak());
    assert(boss->hp < bossHpBefore);
    assert(gs.player.limit == 0.0f);
    assert(boss->stagger > 50.0f);
    std::printf("[PASS] testCombatAtbStaggerLimit\n");
}

static void testSkillingCraftingAndQuests() {
    GameState gs;
    gs.finalizeCharacter("Cid", 0, 0, 0, 1, 0, 0);
    gs.addItem(ItemId::IronOre, 2);
    gs.addItem(ItemId::MakoCrystal, 2);
    assert(gs.craftRecipe(3));
    assert(gs.player.equippedWeapon == ItemId::MakoBusterBlade);
    assert(gs.quests[0].completed);

    gs.addXp(SkillId::Crafting, GameState::xpForLevel(3));
    gs.addItem(ItemId::RawMakoSalmon, 2);
    assert(gs.craftRecipe(1));
    assert(gs.craftRecipe(1));
    assert(gs.quests[1].completed);
    std::printf("[PASS] testSkillingCraftingAndQuests\n");
}

static void testSaveLoadRoundTrip() {
    GameState gs;
    gs.finalizeCharacter("Aerith", 1, 1, 3, 0, 1, 3);
    gs.setCombatStyle(CombatStyle::Controlled);
    gs.player.gil = 999;
    gs.addXp(SkillId::Mining, 350);
    gs.addItem(ItemId::MakoCrystal, 5);

    std::string saved = gs.serializeSave();
    assert(saved.rfind("MR2|", 0) == 0);

    GameState gs2;
    assert(gs2.deserializeSave(saved));
    assert(!gs2.inCharacterCreator);
    assert(gs2.player.profile.name == "Aerith");
    assert(gs2.player.profile.hairStyle == 1);
    assert(gs2.player.combatStyle == CombatStyle::Controlled);
    assert(gs2.player.gil == 999);
    assert(gs2.player.skills[static_cast<size_t>(SkillId::Mining)].xp == 350);
    assert(gs2.countItem(ItemId::MakoCrystal) == 5);
    std::printf("[PASS] testSaveLoadRoundTrip\n");
}

int main() {
    testTerrainAndBiomes();
    testCharacterCreationAndStyles();
    testCombatAtbStaggerLimit();
    testSkillingCraftingAndQuests();
    testSaveLoadRoundTrip();
    std::printf("\nAll Mako Realm C++17 gameplay tests PASSED!\n");
    return 0;
}
