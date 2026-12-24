#pragma once

#include "math/Math.hpp"
#include "game/WorldTerrain.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace mr {

// 8 Classic RuneScape + Mako-Fantasy Skills
enum class SkillId : uint8_t {
    Attack = 0,
    Strength,
    Defense,
    Magic,
    Mining,
    Woodcutting,
    Fishing,
    Crafting,
    Count
};

constexpr size_t SKILL_COUNT = static_cast<size_t>(SkillId::Count);

struct SkillData {
    SkillId id = SkillId::Attack;
    const char* name = "";
    int level = 1;
    int xp = 0;
};

// Classic RuneScape Combat Training Styles!
enum class CombatStyle : uint8_t {
    Accurate = 0,    // Trains Attack XP (+accuracy/crit)
    Aggressive = 1,  // Trains Strength XP (+max hit)
    Defensive = 2,   // Trains Defense XP (+damage mitigation)
    Controlled = 3   // Trains Attack + Strength + Defense evenly (+balanced)
};

enum class WeaponClass : uint8_t {
    BusterSword = 0, // Heavy two-handed greatsword (STR / Controlled)
    Katana = 1,      // Fast curved SOLDIER blade (ATK / High Crit)
    SwordShield = 2, // Knight blade + glowing Mako shield (DEF / High Stagger)
    MakoStaff = 3    // Arcane Lifestream staff (MAG / Ranged bolts + ATB)
};

struct CharacterProfile {
    std::string name = "Strife";
    int build = 0;         // 0=Athletic, 1=Lean, 2=Heroic
    int hairStyle = 0;     // 0=Spiky SOLDIER, 1=Long Swept, 2=Tactical Short, 3=Twin Locks
    int hairColorIdx = 0;  // 0=Gold, 1=Silver, 2=Raven, 3=Chestnut, 4=Crimson, 5=Mako Cyan
    int skinToneIdx = 1;   // 0..4 realistic skin tones
    int outfitIdx = 0;     // 0=SOLDIER Navy, 1=Crimson Guard, 2=Mako Emerald, 3=Obsidian, 4=Aether Ivory
    bool created = false;
};

enum class ItemId : uint16_t {
    None = 0,
    OakLogs,
    AetherLogs,
    IronOre,
    MithrilOre,
    MakoCrystal,
    RawTrout,
    CookedTrout,
    RawMakoSalmon,
    CookedMakoSalmon,
    IronBusterSword,
    MakoBusterBlade,
    SoldierKatana,
    MakoKatana,
    CitadelBladeShield,
    MakoAegisShield,
    LifestreamStaff,
    SoldierCuirass,
    MakoAegisArmor,
    FireMateria,
    BlizzardMateria,
    ThunderMateria,
    CureMateria,
    MeteorMateria,
    MakoPotion,
    Count
};

enum class ItemCategory : uint8_t {
    Resource = 0,
    Food,
    Weapon,
    Armor,
    Materia,
    Consumable
};

struct ItemDef {
    ItemId id;
    const char* name;
    const char* desc;
    ItemCategory category;
    int valueGil;
    int power;          // Attack bonus, Defense bonus, or Heal amount
    int defenseBonus;   // Extra defense (e.g. Sword & Shield)
    int magicBonus;     // Extra magic (e.g. Mako Staff)
    WeaponClass weaponClass;
    int reqLevel;
    Vec3 color;
};

struct InventorySlot {
    ItemId id = ItemId::None;
    int count = 0;
};

enum class ResourceType : uint8_t {
    OakTree = 0,
    AetherWillow,
    IronVein,
    MithrilVein,
    MakoCrystalVein,
    FishingTrout,
    FishingMakoSalmon,
    CraftingAnvil,
    CookingCampfire
};

struct ResourceNode {
    int id = 0;
    ResourceType type = ResourceType::OakTree;
    Vec3 pos;
    float radius = 1.6f;
    float scale = 1.0f;
    float yaw = 0.0f;
    bool depleted = false;
    float respawnTimer = 0.0f;
    float maxRespawn = 12.0f;
    float shakeTimer = 0.0f;
    const char* label() const;
    SkillId requiredSkill() const;
    int requiredLevel() const;
};

enum class EnemyKind : uint8_t {
    MakoScrapper = 0,
    GuardHound,
    MakoSentinel,
    AncientMakoGolem
};

enum class ElementType : uint8_t {
    Physical = 0,
    Fire,
    Ice,
    Lightning
};

struct Enemy {
    int id = 0;
    EnemyKind kind = EnemyKind::MakoScrapper;
    std::string name;
    Vec3 homePos;
    Vec3 pos;
    float yaw = 0.0f;
    int combatLevel = 3;
    int hp = 40;
    int maxHp = 40;
    int attackPower = 5;
    float stagger = 0.0f;        // 0..100 (FF7 Remake Stagger!)
    bool staggered = false;
    float staggerTimer = 0.0f;
    ElementType weakness = ElementType::Fire;
    bool alive = true;
    float respawnTimer = 0.0f;
    float attackCooldown = 0.0f;
    float attackTimer = 0.0f;
    float hitFlash = 0.0f;
    float animPhase = 0.0f;
    float speedNorm = 0.0f;
    Vec3 vel{0.0f, 0.0f, 0.0f};
    Vec3 knockbackVel{0.0f, 0.0f, 0.0f};
    float recoilSpring = 0.0f;
    float recoilVel = 0.0f;
    float chillTimer = 0.0f;
    float burnTimer = 0.0f;
    float radius = 1.1f;
    bool isBoss = false;
    int xpReward = 45;
    int gilReward = 25;
};

struct Npc {
    int id = 0;
    std::string name;
    std::string title;
    std::string dialogue;
    Vec3 pos;
    float yaw = 0.0f;
    Vec3 tunicColor;
    int questId = -1;
};

struct Quest {
    int id = 0;
    std::string title;
    std::string description;
    std::string objectiveText;
    bool accepted = false;
    bool completed = false;
    int progress = 0;
    int target = 1;
    int rewardGil = 150;
    SkillId rewardSkill = SkillId::Attack;
    int rewardXp = 150;
    ItemId rewardItem = ItemId::None;
};

enum class PlayerAction : uint8_t {
    Idle = 0,
    Moving,
    Combat,
    Woodcutting,
    Mining,
    Fishing,
    Crafting,
    Cooking
};

enum class AbilityId : uint8_t {
    Fire = 0,
    Blizzard,
    Thunder,
    Cure,
    Braver,
    CrossSlashLimit
};

struct FloatingEvent {
    Vec3 worldPos;
    std::string text;
    Vec3 color;
    float age = 0.0f;
    float lifetime = 1.4f;
    bool isBig = false;
};

enum class VfxKind : uint8_t {
    SlashArc = 0,
    Fireball,
    IceSpike,
    LightningBolt,
    CureSpiral,
    CrossSlash,
    GatherSparks,
    LevelUpPillar,
    MoveRing
};

struct VfxEvent {
    VfxKind kind = VfxKind::SlashArc;
    Vec3 startPos;
    Vec3 endPos;
    Vec3 color;
    float age = 0.0f;
    float duration = 0.5f;
    float scale = 1.0f;
};

enum class SoundCue : uint8_t {
    SwordHit = 0,
    FireCast,
    IceCast,
    ThunderCast,
    CureCast,
    LimitBreak,
    MineHit,
    ChopHit,
    FishSplash,
    CraftAnvil,
    LevelUp,
    StaggerBreak,
    EnemyHit,
    ItemPickup
};

struct PlayerState {
    CharacterProfile profile;
    CombatStyle combatStyle = CombatStyle::Aggressive;

    Vec3 pos{0.0f, 0.25f, 9.5f};
    Vec3 vel{0.0f, 0.0f, 0.0f};
    Vec3 knockbackVel{0.0f, 0.0f, 0.0f};
    Vec3 targetPos{0.0f, 0.25f, 9.5f};
    bool hasMoveTarget = false;
    float yaw = PI; // Facing north toward Citadel Spire
    float moveSpeed = 6.2f;
    float speedNorm = 0.0f;
    float leanSpring = 0.0f;
    float leanVel = 0.0f;
    float recoilSpring = 0.0f;
    float recoilVel = 0.0f;
    float animPhase = 0.0f;
    float swingTimer = 0.0f;
    float castTimer = 0.0f;
    float hitFlash = 0.0f;
    bool weaponDrawn = false;

    int hp = 120;
    int maxHp = 120;
    int mp = 60;
    int maxMp = 60;
    float atb = 100.0f;       // 0..200 (2 ATB segments like FF7 Remake!)
    float maxAtb = 200.0f;
    float limit = 35.0f;      // 0..100 Limit Break gauge
    int gil = 120;
    bool autoCombat = true;

    PlayerAction action = PlayerAction::Idle;
    int targetEnemyId = -1;
    int targetResourceId = -1;
    int targetNpcId = -1;

    ItemId equippedWeapon = ItemId::IronBusterSword;
    ItemId equippedArmor = ItemId::SoldierCuirass;
    std::array<ItemId, 4> materiaSlots = {
        ItemId::FireMateria,
        ItemId::BlizzardMateria,
        ItemId::ThunderMateria,
        ItemId::CureMateria
    };

    std::array<SkillData, SKILL_COUNT> skills;
    std::array<InventorySlot, 20> inventory;
};

struct CraftRecipe {
    int id;
    const char* name;
    ItemId output;
    int outputCount;
    ItemId ing1;
    int count1;
    ItemId ing2;
    int count2;
    int reqCraftingLevel;
    int xpReward;
    bool isCooking;
};

class GameState {
public:
    static constexpr float TICK_INTERVAL = 0.6f; // Classic RuneScape 0.6s tick!

    GameState();
    void reset();
    void update(float dt);

    // Character Creation & Combat Style
    void setCharacterPreview(const std::string& name, int build, int hairStyle,
                             int hairColorIdx, int skinToneIdx, int outfitIdx, int starterWeaponIdx);
    void finalizeCharacter(const std::string& name, int build, int hairStyle,
                           int hairColorIdx, int skinToneIdx, int outfitIdx, int starterWeaponIdx);
    void setCombatStyle(CombatStyle style);
    static const char* getCombatStyleName(CombatStyle style);
    static const char* getCombatStyleXpLabel(CombatStyle style);
    static Vec3 getHairColor(int idx);
    static Vec3 getSkinColor(int idx);
    static Vec3 getOutfitPrimary(int idx);
    static Vec3 getOutfitAccent(int idx);

    // Input actions
    void setJoystickInput(float jx, float jy, float cameraYaw);
    void commandMoveTo(const Vec3& worldPos);
    void commandInteractAt(const Vec3& worldPos);
    void commandInteractNearest();
    bool castAbility(AbilityId ability);
    bool useLimitBreak();
    bool useInventorySlot(int slotIndex);
    bool craftRecipe(int recipeId);
    void acceptAllAvailableQuests();
    void toggleAutoCombat();

    // Queries & helpers
    static const ItemDef& getItemDef(ItemId id);
    static const std::vector<CraftRecipe>& getRecipes();
    static int xpForLevel(int level);
    static int levelForXp(int xp);

    WeaponClass getEquippedWeaponClass() const;
    int getCombatLevel() const;
    int getTotalLevel() const;
    int getAttackPower() const;
    int getDefensePower() const;
    int getMagicPower() const;
    int countItem(ItemId id) const;
    bool addItem(ItemId id, int count = 1);
    bool removeItem(ItemId id, int count = 1);
    void addXp(SkillId skill, int amount);
    void addLog(const std::string& msg);

    // Persistence & Web/UI Bridge
    std::string serializeSave() const;
    bool deserializeSave(const std::string& data);
    std::string buildStateJson() const;

    // Public game state accessed by renderer & HUD
    PlayerState player;
    std::vector<ResourceNode> resources;
    std::vector<Enemy> enemies;
    std::vector<Npc> npcs;
    std::vector<Quest> quests;
    std::vector<FloatingEvent> floatingEvents;
    std::vector<VfxEvent> vfxEvents;
    std::vector<std::string> combatLog;
    std::vector<SoundCue> pendingSounds;

    bool inCharacterCreator = true;
    float worldTime = 0.0f;
    float tickAccumulator = 0.0f;
    uint64_t tickCount = 0;
    float cameraShake = 0.0f;
    float limitCinematicTimer = 0.0f;
    std::string activeDialogNpc;
    std::string activeDialogText;
    float activeDialogTimer = 0.0f;
    bool nearAnvil = false;
    bool nearCampfire = false;

private:
    Vec2 joyInput_{0.0f, 0.0f};
    float joyCamYaw_ = 0.0f;
    uint32_t rngState_ = 2463534242u;

    uint32_t nextRand();
    int randRange(int lo, int hi);
    void populateWorld();
    void onGameTick();
    void processPlayerTick();
    void processEnemyTicks();
    void awardMeleeCombatXp(int xpAmount);
    void damageEnemy(Enemy& e, int baseDmg, ElementType elem, float staggerAdd, bool isCrit, const char* label = nullptr);
    void checkQuestProgress();
    void pushFloating(const Vec3& pos, const std::string& text, const Vec3& color, bool big = false);
    void pushVfx(VfxKind kind, const Vec3& start, const Vec3& end, const Vec3& color, float duration, float scale = 1.0f);
    void pushSound(SoundCue cue);
    Enemy* findEnemyById(int id);
    ResourceNode* findResourceById(int id);
    Npc* findNpcById(int id);
};

} // namespace mr
