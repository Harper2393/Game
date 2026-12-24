#include "game/GameState.hpp"
#include "game/WorldTerrain.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <iostream>

using namespace mr;

static void testTerrainAndBiomes() {
    assert(WorldTerrain::getBiome(0.0f, 0.0f) == Biome::CitadelPlaza);
    assert(WorldTerrain::getBiome(-24.0f, 20.0f) == Biome::MakoForest);
    assert(WorldTerrain::getBiome(32.0f, -22.0f) == Biome::CrystalQuarry);
    assert(WorldTerrain::getBiome(0.0f, -44.0f) == Biome::AncientRuins);
    assert(WorldTerrain::isWalkable(0.0f, 9.0f));
    assert(!WorldTerrain::isWalkable(0.0f, 0.0f)); // Central Mako Reactor Fountain collision
    assert(WorldTerrain::isWalkable(20.0f, 19.5f)); // Wooden fishing pier is walkable!
    assert(!WorldTerrain::isWalkable(80.0f, 0.0f)); // Outside world bounds
    std::printf("[PASS] testTerrainAndBiomes\n");
}

static void testXpAndLeveling() {
    assert(GameState::xpForLevel(1) == 0);
    assert(GameState::xpForLevel(2) > 0);
    assert(GameState::xpForLevel(10) > GameState::xpForLevel(5));
    assert(GameState::levelForXp(0) == 1);
    assert(GameState::levelForXp(GameState::xpForLevel(7)) == 7);

    GameState gs;
    int startHp = gs.player.maxHp;
    gs.addXp(SkillId::Attack, GameState::xpForLevel(5));
    gs.addXp(SkillId::Strength, GameState::xpForLevel(5));
    assert(gs.player.skills[static_cast<size_t>(SkillId::Attack)].level >= 5);
    assert(gs.player.maxHp > startHp);
    std::printf("[PASS] testXpAndLeveling\n");
}

static void testCombatAtbStaggerLimit() {
    GameState gs;
    // Place player near the first Mako Scrapper (weak to Fire)
    assert(!gs.enemies.empty());
    Enemy& e = gs.enemies[0];
    gs.player.pos = e.pos + Vec3(0.0f, 0.0f, 2.0f);
    gs.player.targetEnemyId = e.id;
    gs.player.atb = 200.0f;
    gs.player.mp = 60;

    int hpBefore = e.hp;
    bool castOk = gs.castAbility(AbilityId::Fire);
    assert(castOk);
    assert(e.hp < hpBefore);
    assert(gs.player.atb < 150.0f); // Spent 1 ATB bar
    assert(e.stagger > 0.0f || !e.alive);

    // Test Limit Break Cross-Slash on Ancient Mako Golem boss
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
    gs.addItem(ItemId::IronOre, 2);
    gs.addItem(ItemId::MakoCrystal, 2);
    assert(gs.countItem(ItemId::IronOre) == 2);
    assert(gs.countItem(ItemId::MakoCrystal) == 2);

    // Craft Mako Buster Blade (recipe 3) -> completes Quest 0 ("Echoes of the Forge")!
    assert(gs.craftRecipe(3));
    assert(gs.player.equippedWeapon == ItemId::MakoBusterBlade);
    assert(gs.quests[0].completed);
    assert(gs.player.skills[static_cast<size_t>(SkillId::Crafting)].xp > 0);

    // Cook 2 Mako Salmon -> completes Quest 1 ("Rations for the Watch")!
    gs.addXp(SkillId::Crafting, GameState::xpForLevel(3));
    gs.addItem(ItemId::RawMakoSalmon, 2);
    assert(gs.craftRecipe(1));
    assert(gs.craftRecipe(1));
    assert(gs.quests[1].completed);
    assert(gs.countItem(ItemId::CookedMakoSalmon) == 2);

    // Eating cooked salmon restores HP
    gs.player.hp = 30;
    int slotIdx = -1;
    for (size_t i = 0; i < gs.player.inventory.size(); ++i) {
        if (gs.player.inventory[i].id == ItemId::CookedMakoSalmon) {
            slotIdx = static_cast<int>(i);
            break;
        }
    }
    assert(slotIdx >= 0);
    assert(gs.useInventorySlot(slotIdx));
    assert(gs.player.hp > 30);
    std::printf("[PASS] testSkillingCraftingAndQuests\n");
}

static void testSaveLoadRoundTrip() {
    GameState gs;
    gs.player.gil = 999;
    gs.addXp(SkillId::Mining, 350);
    gs.addItem(ItemId::MakoCrystal, 5);
    gs.quests[0].completed = true;
    gs.quests[0].progress = 1;

    std::string saved = gs.serializeSave();
    assert(saved.rfind("MR1|", 0) == 0);

    GameState gs2;
    assert(gs2.deserializeSave(saved));
    assert(gs2.player.gil == 999);
    assert(gs2.player.skills[static_cast<size_t>(SkillId::Mining)].xp == 350);
    assert(gs2.countItem(ItemId::MakoCrystal) == 5);
    assert(gs2.quests[0].completed);

    std::string json = gs2.buildStateJson();
    assert(json.find("\"biome\"") != std::string::npos);
    assert(json.find("\"skills\"") != std::string::npos);
    std::printf("[PASS] testSaveLoadRoundTrip\n");
}

int main() {
    testTerrainAndBiomes();
    testXpAndLeveling();
    testCombatAtbStaggerLimit();
    testSkillingCraftingAndQuests();
    testSaveLoadRoundTrip();
    std::printf("\nAll Mako Realm C++17 gameplay tests PASSED!\n");
    return 0;
}
