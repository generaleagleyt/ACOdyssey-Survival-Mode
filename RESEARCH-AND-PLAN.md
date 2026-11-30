# AC Odyssey Survival Mod: research and plan

Date: 2026-11-27. Game: Steam, version 1.5.6.
Research folder: `F:\SteamLibrary\steamapps\common\Assassins Creed Odyssey\modding\resources`

ACO - Assassin's Creed: Odyssey

## Bottom line

Existing ACO mods show that everything the survival mod needs has already been done by someone, just never together:

- **A code plugin that runs inside the game** (AutoLoot, ArrowAutoCraft). This is where the mod's "brain" lives: the meters, timers and effects.
- **Hooks into the game's own loot, reward and inventory routines** (AutoLoot). That's how we notice "player opened a chest" or "player looted a body".
- **Adding and removing items by ID through the game's own routines** (Hash Item Remover, Misthios Forge, the Cheat Engine tables).
- **Editing loot tables and merchant stock as game data, shipped as a separate patch file** (Gameplay Redux). That's the route to real food in chests and shops.

~~One thing is still unknown: whether a brand-new item type can be added.~~ **Update (same day): we may not need to create items at all. ACO already has about 20 food items in its data, and its loot tables already drop them.** See "Data findings" below.

## Data findings (2026-11-27, second session)

### How the game's data is organised

- The game data lives in `.forge` archives. Each archive has a table of contents listing every file's 64-bit ID, size and name. Our tool `tools/forge_index.py` reads these and builds `tools/odyssey_index.tsv`, a list of about **3 million files** across every archive.
- Each file is stored in blocks. Small ones are plain bytes; bigger ones are compressed with **Oodle**, and `tools/forge_read.py` unpacks them using the game's own `oo2core_4_win64.dll`.
- An item's **hash ID** (the number trainers use) is the ID of its data record. That's how we matched the spreadsheet to the game files.

### Where the important things live (all in `DataPC_patch_01.forge` unless noted)

| File | What it is |
|---|---|
| **`EconomicSystemSettings_ACD`** (1.5 MB) | **The master item catalogue**: 848 embedded items, including Drachmae, every crafting material and all TrashLoot items. Each record holds name, ID, category, value and flags. Gameplay Redux edited this file. |
| **`ACD_LootProps`** | Every container type and the loot table it uses: `ACD_LootProp_Generic` (ordinary containers in houses and camps), `…_MoneyOnly`, chests by rarity, jars of gold, weapon and ammo racks, ship chests. |
| **`ACD LootProp Generic WeightedTable`** | What ordinary containers can drop. **It already lists Bread, Fish, Cheese, Apples, Honey, Cabbage, Peas, Egg, Wheat** and crafting materials. |
| `ACD NPC TrashLoot WeightedTable` (DataPC.forge) | What enemy bodies drop. It already includes Bread, Apples, Goat Cheese and Empty Bottle. |
| `ACD All Trashloot WeightedTable` (DataPC.forge) | Every trash item. |
| **`ACD_Shops`** | Blacksmith definitions. Materials come from **`Blacksmith Material WeightedTable`**. This is where we'd add food to merchants. |
| `Reward Manager` | References Animal Meat and Chicken Egg; probably hunting and quest rewards. |
| Item files, type `C69075AB` | Standalone items such as `ACD_CraftingMaterial_Orichalcum` (only 250–700 bytes each). |
| Probability / weighted tables (types `1850AAAC` / `A75E1E80`) | Loot rolls: chests, NPC tiers, wood and metal nodes, ships, arena. |

### The hidden food items (already in the game)

| Item | ID | Already drops from |
|---|---|---|
| Bread | `000001836BED9290` | containers, enemy bodies |
| Fish | `000001836BED9288` | containers |
| Animal Meat | `000001836BEE04C4` | Reward Manager (likely hunting) |
| Goat Cheese | `000001836BED9270` | containers, enemy bodies |
| Red Apple | `000001836BED9298` | containers, enemy bodies |
| Green Apple | `000001836BED92A0` | containers, enemy bodies |
| Honey Bottle | `000001836BED92C0` | containers |
| Cabbage | `000001836BED9268` | containers |
| Garden Peas | `000001836BED92A8` | containers |
| Chicken Egg | `0000017D8972DB49` | containers, Reward Manager |
| Wheat Crops | `000001836BED9280` | containers |
| Rotten Meat | `000001836BED9278` | containers |
| Empty Bottle / Wooden Cup | `000001836BED9220` / `…92B8` | containers (drink containers) |

Icons exist for all of these (`ACD_TrashLoot_Uncommon_*` textures), plus a Rum Bottle and AC Origins leftovers: Grapes, Honeycomb, Salt, Animal Chunk. There's no "water" or "wine" item, but Honey Bottle, Rum Bottle and Empty Bottle can stand in, or we can create our own.

### Confirmed in-game

- Ordinary (non-chest) containers give mostly drachmae, but **sometimes food**: "+1 Green Apple" and "+1 Rotten Meat" with their icons in the pickup pop-up.
- The food goes into **Inventory → Browse Bag → Trade Goods**, next to junk like rings and fangs.
- Merchants have **"Sell trade goods"**, which sells the whole section for drachmae. That's the only use the game gives them.
- **Hunting gives only leather**, in amounts that depend on the animal. No meat.

### What this means for the plan

The food already exists, already drops and already shows in the inventory. **No new items are needed to start.**

1. **Eating and drinking**: the plugin "uses" a food item by removing one through the game's own remove routine (the one the Hash Item Remover calls), then refills the meter. First version: hotkeys (eat best food / drink). Later, if possible, an "Eat" action inside the Trade Goods screen, the way ArrowAutoCraft added switches to the quiver.
2. **Food values**: a table in the plugin's `.ini`. For example, Bread +30 food, Apple +10 food +5 drink, Honey Bottle +10 food +15 drink, Rotten Meat +5 food but **a short debuff** (Skyrim-style).
3. **Loot already works**: we only tune how often food drops (data edit to `ACD LootProp Generic WeightedTable` / `ACD NPC TrashLoot WeightedTable`), if the current rate feels too low.
4. **"Sell trade goods" would sell the food too.** Try to move food into its own category (data edit).
5. **Merchants don't sell trade goods**: add food to a shop table (`ACD_Shops` / `Blacksmith Material WeightedTable`), or have the plugin offer "buy provisions" near a merchant.
6. **Hunting**: the plugin's corpse hook adds Animal Meat (`000001836BEE04C4`) when I loot an animal, or we find the animals' loot tables and add meat there.
7. **Drinks**: Honey Bottle is the closest item to a drink. Water or wine would be **cloned** from a food record: new ID, name and icon (there's a Rum Bottle icon), added to the tables. Or turn "Empty Bottle" into a water skin you refill at wells and rivers (plugin logic).

Fallback if any data edit fails: the plugin handles that part itself.

### What AnvilToolkit is for now

Our own tools can already **find and read** any file. AnvilToolkit is the tested way to **write**: unpack an archive, replace a file and **repack it as a new `DataPC_patch_XX.forge`**, which is how Gameplay Redux shipped. Its viewer might also show the *names* of the record fields, which would speed up decoding.

## What each mod revealed

| Mod | What it is | What it proves |
|---|---|---|
| **Ultimate ASI Loader** | Loader DLL (`dinput8.dll`/`winmm.dll`) that loads `.asi` plugins from a `plugins` folder | The standard way to run our own code inside ACO. Same idea as SKSE's loader. |
| **AutoLoot** (SuperMan4eg) | ASI plugin, C++ built with MinGW GCC 15 | Hooks the game's **RewardManager**, **InventoryAdd/Create**, **CorpseReward**, **CurrencyAward**, **LootRequest / LootBatch / LootFinalize**, manual loot and shop/blacksmith UI. Recognises container types by name: `loot_prop_generic`, `small_loot_chest`, `loot_prop_chest`, `loot_envelope`, `nation_crate_loot`, `treasure_pile_loot`. These are exactly the events "food from containers / corpses" needs. It also checks the exe before hooking, a good safety pattern to copy. |
| **ArrowAutoCraft** (same author) | ASI plugin | Adds new switches to the game's **own quiver menu** and calls the game's **crafting** routine. So adding things to the native UI is possible, not just drawing an overlay on top. |
| **Hash Item Remover** (SyphLR) | Small unprotected .NET app | Finds the game's "get item" and "inventory list" routines by byte signature, and calls the game's own **"remove this exact item"** routine. Because it's .NET, it can be decompiled back to readable source, which gives working signatures for free. |
| **Misthios Forge** | Trainer | Adds items by 64-bit **hash ID**, changes rarity, perks, names and level. Items are fully controllable at runtime. |
| **Cheat Engine tables** (1.5.6, Inventory Editor, Get All Items) | Readable XML with scripts | Item layout in memory (`pItem`, Category, HashId, SubCategory, name override, perk pointers), crafting-material counters, damage and XP multipliers, horse speed. |
| **Inventory spreadsheet** | List of ~990 items with hash IDs
| **Gameplay Redux** (offatlast) | Edited `.forge` data, made with **ACViewer** + **AnvilToolkit** | Edited the **"probability bags"** (the loot/spawn tables), **blacksmith stock** ("renew every minute, 4 items per category"), perk values, abilities, projectile physics and Ikaros flight. It ships as **extra `DataPC_patch_XX.forge` files that override without overwriting anything**. This is Odyssey's version of an ESP plugin. |
| **AnvilToolkit 1.3.7** | Unpacks and repacks `.forge`; edits textures, meshes and text (`LocalizationPackage`) | Enough to make new item names and descriptions. Its readable "item definition" editor (`InventoryItemSettings`) only supports older AC games, so Odyssey item data has to be edited at byte level, as Gameplay Redux did. |
| **AC Odyssey Trainer 2.5** | Trainer | Its authors found health, healing, adrenaline, slow motion and enemy levels. So those can be found in memory. |
| **Parkour Resurrection** | `dinput8.dll` plugin | Another native-code mod. It confirms the DLL route works alongside others. |

## How the mod would be built

```
                 ┌───────────────────────────────────────────┐
   ACOdyssey.exe │  ASI Loader ─► plugins\Survival.asi        │
                 │                 • Food / Thirst / Energy    │
                 │                 • timers, effects, death    │
                 │                 • hooks: loot, shop, meditate│
                 │                 • HUD meters                │
                 └──────────────┬────────────────────────────┘
                                │ reads/writes
                 ┌──────────────▼────────────────────────────┐
   game data     │  DataPC_patch_XX.forge  (later)            │
                 │  • food/drink items, names, icons          │
                 │  • added to loot tables + merchant stock   │
                 └────────────────────────────────────────────┘
```

**Part A, the plugin (required).** Everything except real items.
**Part B, the data patch (optional, later).** Only needed for real food items in the inventory.

## Feature by feature

| Feature | How | Evidence it works | Difficulty |
|---|---|---|---|
| Meters that drain | Timers inside the plugin, paused in menus and cutscenes | Pure plugin logic | Easy |
| Meters on screen | Draw a small HUD over the game (hook DirectX 11). Later, maybe inside the native UI like ArrowAutoCraft. | Overlay hooks are standard; ArrowAutoCraft shows native UI works | Medium |
| Debuffs when low | Lower healing, damage or max health | The Tweak Pack and Cheat Engine tables already patch damage and healing values; the trainer has health bonus | Medium |
| Death when all empty | Set player health to -1 (0 doesn't trigger death) | The trainer can control health, so it can be found | Medium |
| Energy refills by meditating | Detect the game clock jumping forward | Clock address not yet found (needs a Cheat Engine session) | Medium |
| Food from looting bodies | Hook corpse reward | AutoLoot hooks it | Medium |
| Food and drink from containers | Hook loot request/finalize; container type tells us "house crate" from "military chest" | AutoLoot hooks it and reads the type names | Medium |
| Food from hunting | Corpse reward where the victim is an animal (they drop Soft Leather) | AutoLoot hooks it | Medium |
| Buying food and drink | V1: plugin adds a "buy provisions" action at merchants. V2: real items in blacksmith stock via the data patch. | Gameplay Redux edited blacksmith stock | Medium / Hard |
| **Real food items in inventory** | New item definitions plus name/icon in a data patch, added to probability bags | **Unproven.** Nobody has shown a new item type in Odyssey. (Time to change that.) | **Hard, unknown** |
| Meters saved with your save | V1: side file per save slot. V2: store them as hidden item counts, which the game saves itself. | Needs research on save-slot detection | Medium |