/* (the game debug cheats) the inventory editor's items, shared by the menu (gpu/vk/vk_menu.cpp) and the game side
   (host/hos_main.c). GAME_SECTION starts a heading in the menu list; GAME_ITEM(label, pouch content name, kind):
   kind 0 an item the hero has or not (Enter unlocks / relocks), 1 a quantity (Left / Right change it).
   Pouch names come from the game's own event flows and actor packs (work/game-teleport-research.md, "Inventory").
   The names marked (guess) are the likeliest of two spellings; the log's "inventory probe" line shows both. */
#ifndef GAME_CHEAT_ITEMS
#define GAME_CHEAT_ITEMS(GAME_SECTION, GAME_ITEM) \
    GAME_SECTION("Equipment") \
    GAME_ITEM("Kokiri Sword", "Weapon_Sword_Ko" "kiri", 0) \
    GAME_ITEM("Master Sword", "Weapon_Sword_Master", 0) \
    GAME_ITEM("Giant's Knife", "Weapon_Sword_Giant", 0) \
    GAME_ITEM("Biggoron's Sword", "Weapon_Sword_Bigg" "oron", 0) \
    GAME_ITEM("Deku Shield", "Weapon_Shield_De" "ku", 0) \
    GAME_ITEM("Hylian Shield", "Weapon_Shield_Hy" "lian", 0) \
    GAME_ITEM("Mirror Shield", "Weapon_Shield_Mirror", 0) \
    GAME_ITEM("Goron Tunic", "Armor_Adult_Go" "ron", 0) \
    GAME_ITEM("Zora Tunic", "Armor_Adult_Zo" "ra", 0) \
    GAME_ITEM("Iron Boots", "Armor_Adult_HeavyBoot", 0) \
    GAME_ITEM("Hover Boots", "Armor_Adult_HoverBoot", 0) \
    GAME_SECTION("Items") \
    GAME_ITEM("Deku Sticks", "Item_De" "kuStick", 1) \
    GAME_ITEM("Deku Nuts", "Item_De" "kuNut", 1) \
    GAME_ITEM("Bombs", "Item_Bomb", 1) \
    GAME_ITEM("Bombchus", "Item_Bo" "mbchu", 1) \
    GAME_ITEM("Fairy Slingshot", "Weapon_Range_SlingShot", 0) \
    GAME_ITEM("Deku Seeds", "Item_De" "kuSeed", 1) \
    GAME_ITEM("Fairy Bow", "Weapon_Range_Bow", 0) \
    GAME_ITEM("Arrows", "Item_Arrow_Normal", 1) \
    GAME_ITEM("Fire Arrow", "Item_Arrow_Fire", 0) \
    GAME_ITEM("Ice Arrow", "Item_Arrow_Ice", 0) \
    GAME_ITEM("Light Arrow", "Item_Arrow_Light", 0) \
    GAME_ITEM("Din's Fire", "Item_Di" "nFire", 0) \
    GAME_ITEM("Farore's Wind", "Item_Fa" "roreWind", 0) \
    GAME_ITEM("Nayru's Love", "Item_Na" "yruLove", 0) \
    GAME_ITEM("Fairy Ocarina", "Item_Oc" "arina_Fa" "iry", 0) \
    GAME_ITEM("Ocarina of Time", "Item_Oc" "arina_Time", 0) \
    GAME_ITEM("Hookshot", "Item_Hookshot", 0) \
    GAME_ITEM("Longshot", "Item_Longshot", 0) \
    GAME_ITEM("Boomerang", "Item_Boomerang", 0) \
    GAME_ITEM("Lens of Truth", "Item_GlassTruth", 0) \
    GAME_ITEM("Magic Beans", "Item_MagicBean", 1) \
    GAME_ITEM("Megaton Hammer", "Item_Hammer", 0) \
    GAME_ITEM("Empty Bottle", "Item_Bottle", 1) \
    GAME_SECTION("Masks") \
    GAME_ITEM("Keaton Mask", "Armor_Child_Mask_Ke" "aton", 0) \
    GAME_ITEM("Skull Mask", "Armor_Child_Mask_Skull", 0) \
    GAME_ITEM("Spooky Mask", "Armor_Child_Mask_Spooky", 0) \
    GAME_ITEM("Bunny Hood", "Armor_Child_Mask_Bunny", 0) \
    GAME_ITEM("Goron Mask", "Armor_Child_Mask_Go" "ron", 0) \
    GAME_ITEM("Zora Mask", "Armor_Child_Mask_Zo" "ra", 0) \
    GAME_ITEM("Gerudo Mask", "Armor_Child_Mask_Ge" "rudo", 0) \
    GAME_ITEM("Mask of Truth", "Armor_Child_Mask_Truth", 0) \
    GAME_SECTION("Upgrades") \
    GAME_ITEM("Goron's Bracelet", "Item_Gauntlet_Go" "ron", 0) \
    GAME_ITEM("Silver Gauntlets", "Armor_Adult_Gauntlet_Silver", 0) \
    GAME_ITEM("Golden Gauntlets", "Armor_Adult_Gauntlet_Gold", 0) \
    GAME_ITEM("Silver Scale", "Item_Scale_Silver", 0) \
    GAME_ITEM("Golden Scale", "Item_Scale_Gold", 0) \
    GAME_ITEM("Bomb Bag", "Item_BombBag_Small", 0) \
    GAME_ITEM("Big Bomb Bag", "Item_BombBag_Medium", 0) \
    GAME_ITEM("Biggest Bomb Bag", "Item_BombBag_Large", 0) \
    GAME_ITEM("Quiver", "Item_Quiver_Small", 0) \
    GAME_ITEM("Big Quiver", "Item_Quiver_Medium", 0) \
    GAME_ITEM("Biggest Quiver", "Item_Quiver_Large", 0) \
    GAME_ITEM("Bullet Bag", "Item_BulletBag_Small", 0) \
    GAME_ITEM("Big Bullet Bag", "Item_BulletBag_Medium", 0) \
    GAME_ITEM("Biggest Bullet Bag", "Item_BulletBag_Large", 0) \
    GAME_ITEM("Adult's Wallet", "Item_Wallet_Medium", 0) \
    GAME_ITEM("Giant's Wallet", "Item_Wallet_Large", 0) \
    GAME_ITEM("Magic Meter", "Item_Fa" "iryBless_MP", 0) \
    GAME_ITEM("Double Magic", "Item_Fa" "iryBless_MPDouble", 0) \
    GAME_ITEM("Double Defense", "Item_Fa" "iryBless_DefenseDouble", 0) \
    GAME_SECTION("Quest") \
    GAME_ITEM("Kokiri's Emerald", "Item_Stone_Forest", 0) \
    GAME_ITEM("Goron's Ruby", "Item_Stone_Fire", 0) \
    GAME_ITEM("Zora's Sapphire", "Item_Stone_Water", 0) \
    GAME_ITEM("Forest Medallion", "Item_Medal_Forest", 0) \
    GAME_ITEM("Fire Medallion", "Item_Medal_Fire", 0) \
    GAME_ITEM("Water Medallion", "Item_Medal_Water", 0) \
    GAME_ITEM("Shadow Medallion", "Item_Medal_Shadow", 0) \
    GAME_ITEM("Spirit Medallion", "Item_Medal_Spirit", 0) \
    GAME_ITEM("Light Medallion", "Item_Medal_Light", 0) \
    GAME_ITEM("Zelda's Lullaby", "Item_Melody_Ze" "ldaLullaby", 0) \
    GAME_ITEM("Epona's Song", "Item_Melody_Ep" "onaSong", 0) \
    GAME_ITEM("Saria's Song", "Item_Melody_Sa" "riaSong", 0) \
    GAME_ITEM("Sun's Song", "Item_Melody_SunSong", 0) \
    GAME_ITEM("Song of Time", "Item_Melody_TimeSong", 0) \
    GAME_ITEM("Song of Storms", "Item_Melody_StormSong", 0) \
    GAME_ITEM("Minuet of Forest", "Item_Melody_ForestMinuet", 0) \
    GAME_ITEM("Bolero of Fire", "Item_Melody_FireBolero", 0) \
    GAME_ITEM("Serenade of Water", "Item_Melody_WaterSerenade", 0) \
    GAME_ITEM("Nocturne of Shadow", "Item_Melody_ShadowNocturne", 0) \
    GAME_ITEM("Requiem of Spirit", "Item_Melody_SpiritRequiem", 0) \
    GAME_ITEM("Prelude of Light", "Item_Melody_LightPrelude", 0) \
    GAME_ITEM("Stone of Agony", "Item_AgonyStone", 0) \
    GAME_ITEM("Gerudo's Card", "Item_Token_Ge" "rudo", 0) \
    GAME_ITEM("Gold Skulltula Tokens", "Item_Token_Gold", 1)
#endif

/* (other spellings the game might use for the same item: logged once by the game side for checking) */
#define GAME_CHEAT_ITEM_PROBES \
    "Item_Sword_Ko" "kiri", "Item_Sword_Giant", "Item_Sword_Bigg" "oron", "Item_Shield_Mirror", "Item_Range_Bow", \
    "Item_Range_SlingShot", "Weapon_Range_Hookshot", "Weapon_Range_Longshot", "Weapon_Boomerang", "Weapon_Hammer", \
    "Item_HeavyBoot", "Item_HoverBoot", "Item_Mask_Ke" "aton", "Item_Gauntlet_Silver", "Armor_GlassTruth", "Armor_Child_GlassTruth", "Armor_Adult_GlassTruth", \
    "Armor_Child_Gauntlet_Go" "ron", "Item_Wallet_Small"

#define GAME_CHEAT_ITEM_BASE 4096   /* rx_option_set(GAME_CHEAT_ITEM_BASE + i, count) from the game side; -1 unknown */
#define GAME_CHEAT_AGE_ID 4090      /* rx_option_set(GAME_CHEAT_AGE_ID, age) from the game side: 0 child, 1 adult, -1 unknown */
#define GAME_CHEAT_ITEM_ACTION 3000 /* + item * 256 + op: op 0..127 adds op - 64; op 200 unlocks (1) or relocks (all) */
