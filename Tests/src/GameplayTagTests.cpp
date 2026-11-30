#include <gtest/gtest.h>
#include "Engivix/GameplayTags/GameplayTag.h"
#include "Engivix/GameplayTags/GameplayTagContainer.h"
#include "Engivix/GameplayTags/GameplayTagsManager.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"

using namespace Engivix;

TEST(GameplayTagTests, TagValidation) {
    auto& mgr = GameplayTagsManager::Get();

    EXPECT_TRUE(mgr.ValidateTagString("Character"));
    EXPECT_TRUE(mgr.ValidateTagString("Character.State.Stunned"));
    EXPECT_TRUE(mgr.ValidateTagString("Ability_1.Skill_Fire_99"));

    std::string err;
    EXPECT_FALSE(mgr.ValidateTagString("", &err));
    EXPECT_FALSE(mgr.ValidateTagString("Character..Stunned", &err));
    EXPECT_FALSE(mgr.ValidateTagString(".Character", &err));
    EXPECT_FALSE(mgr.ValidateTagString("Character.", &err));
    EXPECT_FALSE(mgr.ValidateTagString("Character.Stunned!", &err));
    EXPECT_FALSE(mgr.ValidateTagString("Character with spaces", &err));
}

TEST(GameplayTagTests, HierarchicalMatching) {
    auto& mgr = GameplayTagsManager::Get();

    GameplayTag tagRoot = mgr.RequestGameplayTag("Weapon");
    GameplayTag tagMid  = mgr.RequestGameplayTag("Weapon.Ranged");
    GameplayTag tagLeaf = mgr.RequestGameplayTag("Weapon.Ranged.SniperRifle");
    GameplayTag tagUnrelated = mgr.RequestGameplayTag("Damage.Physical");

    EXPECT_TRUE(tagLeaf.IsValid());
    EXPECT_TRUE(tagMid.IsValid());
    EXPECT_TRUE(tagRoot.IsValid());

    // MatchesTag checks if tagLeaf is equal to or a child of target
    EXPECT_TRUE(tagLeaf.MatchesTag(tagLeaf));
    EXPECT_TRUE(tagLeaf.MatchesTag(tagMid));
    EXPECT_TRUE(tagLeaf.MatchesTag(tagRoot));

    // Reverse matching is false (Parent does not match Child)
    EXPECT_FALSE(tagRoot.MatchesTag(tagLeaf));
    EXPECT_FALSE(tagMid.MatchesTag(tagLeaf));

    // Unrelated branches
    EXPECT_FALSE(tagLeaf.MatchesTag(tagUnrelated));
    EXPECT_FALSE(tagUnrelated.MatchesTag(tagRoot));

    // Exact matching
    EXPECT_TRUE(tagLeaf.MatchesTagExact(tagLeaf));
    EXPECT_FALSE(tagLeaf.MatchesTagExact(tagMid));
    EXPECT_FALSE(tagLeaf.MatchesTagExact(tagRoot));
}

TEST(GameplayTagTests, DirectParent) {
    auto& mgr = GameplayTagsManager::Get();

    GameplayTag tagPistol = mgr.RequestGameplayTag("Item.Weapon.Ranged.Pistol");
    GameplayTag tagRanged = mgr.RequestGameplayTag("Item.Weapon.Ranged");
    GameplayTag tagWeapon = mgr.RequestGameplayTag("Item.Weapon");
    GameplayTag tagItem   = mgr.RequestGameplayTag("Item");

    EXPECT_EQ(tagPistol.RequestDirectParent(), tagRanged);
    EXPECT_EQ(tagRanged.RequestDirectParent(), tagWeapon);
    EXPECT_EQ(tagWeapon.RequestDirectParent(), tagItem);
    EXPECT_EQ(tagItem.RequestDirectParent(), GameplayTag::EmptyTag);
}

TEST(GameplayTagTests, ContainerHierarchicalLookups) {
    auto& mgr = GameplayTagsManager::Get();

    GameplayTag tSniper = mgr.RequestGameplayTag("Weapon.Ranged.Sniper");
    GameplayTag tFire   = mgr.RequestGameplayTag("Damage.Elemental.Fire");
    GameplayTag tArmor  = mgr.RequestGameplayTag("Defense.Armor.Heavy");

    GameplayTagContainer container;
    container.AddTag(tSniper);
    container.AddTag(tFire);

    EXPECT_EQ(container.Num(), 2);
    EXPECT_FALSE(container.IsEmpty());

    // Exact queries
    EXPECT_TRUE(container.HasTagExact(tSniper));
    EXPECT_TRUE(container.HasTagExact(tFire));
    EXPECT_FALSE(container.HasTagExact(tArmor));
    EXPECT_FALSE(container.HasTagExact(mgr.RequestGameplayTag("Weapon.Ranged"))); // Exact is false for parent

    // Hierarchical queries (HasTag tests parents too!)
    EXPECT_TRUE(container.HasTag(tSniper));
    EXPECT_TRUE(container.HasTag(mgr.RequestGameplayTag("Weapon.Ranged")));
    EXPECT_TRUE(container.HasTag(mgr.RequestGameplayTag("Weapon")));
    EXPECT_TRUE(container.HasTag(mgr.RequestGameplayTag("Damage")));
    EXPECT_TRUE(container.HasTag(mgr.RequestGameplayTag("Damage.Elemental")));
    EXPECT_FALSE(container.HasTag(mgr.RequestGameplayTag("Defense")));

    // HasAny and HasAll
    GameplayTagContainer requiredAny({
        mgr.RequestGameplayTag("Defense.Armor"),
        mgr.RequestGameplayTag("Weapon.Ranged")
    });
    EXPECT_TRUE(container.HasAny(requiredAny));

    GameplayTagContainer requiredAll({
        mgr.RequestGameplayTag("Weapon"),
        mgr.RequestGameplayTag("Damage.Elemental")
    });
    EXPECT_TRUE(container.HasAll(requiredAll));

    GameplayTagContainer missingAll({
        mgr.RequestGameplayTag("Weapon"),
        mgr.RequestGameplayTag("Defense.Armor")
    });
    EXPECT_FALSE(container.HasAll(missingAll));
}

TEST(GameplayTagTests, TagQueries) {
    auto& mgr = GameplayTagsManager::Get();

    GameplayTag tFrost = mgr.RequestGameplayTag("Element.Frost");
    GameplayTag tMagic = mgr.RequestGameplayTag("School.Magic");
    GameplayTag tMelee = mgr.RequestGameplayTag("Weapon.Melee.Sword");

    GameplayTagContainer container({ tFrost, tMagic });

    // MatchAnyTags query
    GameplayTagQuery queryAny = GameplayTagQuery::MakeQuery_MatchAnyTags({
        mgr.RequestGameplayTag("Weapon.Melee"),
        mgr.RequestGameplayTag("Element.Frost")
    });
    EXPECT_TRUE(queryAny.Matches(container));

    // MatchAllTags query
    GameplayTagQuery queryAllPass = GameplayTagQuery::MakeQuery_MatchAllTags({
        mgr.RequestGameplayTag("Element"),
        mgr.RequestGameplayTag("School.Magic")
    });
    EXPECT_TRUE(queryAllPass.Matches(container));

    GameplayTagQuery queryAllFail = GameplayTagQuery::MakeQuery_MatchAllTags({
        mgr.RequestGameplayTag("Element.Frost"),
        mgr.RequestGameplayTag("Weapon.Melee")
    });
    EXPECT_FALSE(queryAllFail.Matches(container));

    // MatchNoTags query
    GameplayTagQuery queryNoPass = GameplayTagQuery::MakeQuery_MatchNoTags({
        mgr.RequestGameplayTag("Weapon.Melee"),
        mgr.RequestGameplayTag("Defense.Shield")
    });
    EXPECT_TRUE(queryNoPass.Matches(container));

    GameplayTagQuery queryNoFail = GameplayTagQuery::MakeQuery_MatchNoTags({
        mgr.RequestGameplayTag("Element")
    });
    EXPECT_FALSE(queryNoFail.Matches(container));
}

TEST(GameplayTagTests, DelegateAndChildrenGathering) {
    auto& mgr = GameplayTagsManager::Get();

    int treeChangeCount = 0;
    auto delegateHandle = mgr.OnTagTreeChanged.AddLambda([&treeChangeCount]() {
        treeChangeCount++;
    });

    GameplayTag newTag = mgr.RequestGameplayTag("Vehicle.Ground.Tank.Heavy");
    EXPECT_TRUE(newTag.IsValid());
    EXPECT_GT(treeChangeCount, 0);

    // Request all children of Vehicle.Ground
    GameplayTag groundParent = mgr.RequestGameplayTag("Vehicle.Ground");
    GameplayTagContainer groundChildren;
    mgr.RequestAllChildren(groundParent, groundChildren);

    EXPECT_TRUE(groundChildren.HasTagExact(mgr.RequestGameplayTag("Vehicle.Ground.Tank")));
    EXPECT_TRUE(groundChildren.HasTagExact(mgr.RequestGameplayTag("Vehicle.Ground.Tank.Heavy")));

    mgr.OnTagTreeChanged.Remove(delegateHandle);
}

TEST(GameplayTagTests, GASGameplayTagComponentIntegration) {
    auto scene = std::make_shared<Scene>();
    Entity hero = scene->CreateEntity();

    auto& tagComp = hero.AddComponent<GameplayTagComponent>();
    auto& attrComp = hero.AddComponent<AttributeSetComponent>();
    auto& asc = hero.AddComponent<AbilitySystemComponent>();

    attrComp.SetBaseValue("Health", 100.0f);
    attrComp.SetBaseValue("Mana", 50.0f);

    // Test both string-based and GameplayTag-based additions
    tagComp.AddTag("Status.Buff.Shield");
    EXPECT_TRUE(tagComp.HasTag("Status.Buff.Shield"));
    EXPECT_TRUE(tagComp.HasTag("Status.Buff")); // Hierarchical!
    EXPECT_TRUE(tagComp.HasTag("Status"));      // Hierarchical!

    GameplayTag stunTag = GameplayTag::RequestGameplayTag("Status.Debuff.Stun");
    tagComp.AddTag(stunTag);
    EXPECT_TRUE(tagComp.HasTag(stunTag));
    EXPECT_TRUE(tagComp.HasTag("Status.Debuff"));

    // Query integration
    GameplayTagQuery stunnedQuery = GameplayTagQuery::MakeQuery_MatchAnyTags({
        GameplayTag::RequestGameplayTag("Status.Debuff")
    });
    EXPECT_TRUE(tagComp.MatchesQuery(stunnedQuery));

    // Remove stun tag
    tagComp.RemoveTag(stunTag);
    EXPECT_FALSE(tagComp.HasTag(stunTag));
    EXPECT_FALSE(tagComp.MatchesQuery(stunnedQuery));

    // Buff is still there
    EXPECT_TRUE(tagComp.HasTag("Status.Buff.Shield"));
}
