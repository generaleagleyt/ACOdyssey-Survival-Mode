#pragma once
#include <windows.h>
#include <string>
#include <vector>

#include "ModMenuAPI.h"

// One row of the [Food] table in Survival.ini.
struct FoodItem {
    std::string name;        // shown in messages (UTF-8)
    unsigned long long id;   // the game's item ID
    float food;              // added to Food when eaten
    float drink;             // added to Drink when eaten
    bool lastResort;         // only used when nothing else is carried
};

// [Spoilage] one line: a food that goes bad while carried.
struct SpoilRule {
    std::string name;       // from [Food]
    unsigned long long id;  // resolved from [Food]
    float minutes;          // play minutes between losses
    bool rots;              // turns into [Spoilage] RotsInto instead of vanishing
};

// Every tunable number lives here, mirrored 1:1 in Survival.ini.
// The defaults below are what a fresh Survival.ini is written with.
struct Config {
    // [General]
    bool enabled = true;
    bool pauseWhenUnfocused = true;   // meters stop while you alt-tab away
    bool pauseInMenus = true;         // meters stop while a game menu is open (pause, map, defeat screen...)

    // [Saves] meters are stored per save slot in plugins\SurvivalSaves\<slot>.state
    bool perSave = true;              // 0 = one shared set of meters (version 0.1.0 behaviour)
    unsigned minSaveBytes = 65536;    // smaller save files (slot 1 = 8 KB settings) are not game saves
    unsigned loadQuietMs = 1500;      // a lone save read = a load; many at once = the menu's save list
    bool restoreOnDeath = true;       // when you die, the game reloads the latest save from memory (no file read)

    // [Drain] hours of played time for a full meter to reach empty
    bool needs = true;  // 0 = no Food, Drink and Energy at all: no bars, no drain, and nothing that uses them
    float foodHours = 0.5f;
    float drinkHours = 0.5f;
    float energyHours = 0.6f;


    // [HUD] positions and sizes are fractions of the screen (0-1), so they scale with resolution
    bool hudVisible = true;
    float hudX = 0.02f;           // left edge of the labels
    float hudY = 0.70f;           // top of the first bar
    float hudBarWidth = 0.13f;    // bar length
    float hudBarHeight = 0.011f;  // bar thickness
    float hudSpacing = 0.019f;    // distance between bars (top to top)
    float hudLabelWidth = 0.045f; // space reserved for the label text left of each bar
    float hudFontSize = 0.018f;   // text height
    float hudBackgroundAlpha = 0.85f;       // opacity of the empty part of a bar
    unsigned hudBarBackgroundColor = 0x2B383A;  // the empty part of a bar (the game's own empty-bar colour)
    int hudLabels = 2;                      // left of the bars: 0 = nothing, 1 = words, 2 = drawn icons
    float hudIconSize = 0.019f;             // icon height (share of screen height)
    unsigned hudEmptyFlashColor = 0xC0392B; // an empty meter's bar flashes this colour...
    float hudEmptyFlashSpeed = 5.0f;        // ...this fast
    float hudLowThreshold = 25.0f;  // below this the bar pulses
    float hudLowPulseMin = 0.25f;   // faintest opacity of a pulsing bar (0-1)
    float hudLowPulseSpeed = 6.0f;  // pulse speed
    unsigned hudFoodColor = 0xE0A040;
    unsigned hudDrinkColor = 0x4FA3E6;
    unsigned hudEnergyColor = 0x7CC46A;
    unsigned hudTextColor = 0xF0E6D2;
    float hudToastSeconds = 6.0f;
    bool hudStatus = true;  // lasting lines under the bars: each penalty now active, its cause and its effect
    bool hudWaterSkin = true;        // the waterskin right of the bars, filled by the sips left
    float hudWaterSkinSize = 0.0456f; // its height (share of screen height)
    bool hudHideInMenus = true;   // hide the bars and the pack while a game menu or the Esc menu is open
    bool hudHideInShops = false;  // also hide them in a merchant's shop
    bool hudHideInDialogues = true;  // hide the bars, the waterskin and the status lines while the player talks
    bool hudHideWhileLoading = true;  // hide them on loading screens
    float hudLoadingMinSeconds = 3.0f;  // fallback: after this long, the character walking ends a loading screen
    float hudLoadingEndDelay = 1.5f;    // seconds after the game hands back control before the bars return
    std::wstring hudFont = L"segoeuib.ttf";  // a file in C:\Windows\Fonts, or a full path

    // [Keys] names like F7, H, 0x76
    int keyToggleHud = 0x76;   // F7
    int keyDebugEat = 0x77;    // F8
    int keyDebugDrink = 0x78;  // F9
    int keyDebugRefill = 0x79; // F10

    // [Eating] real food from the bag (Inventory > Browse Bag > Trade Goods)
    bool eating = true;
    int keyEat = 'H';
    int keyDrink = 'J';
    // [Gamepad] eat/drink with a pad: hold padHold, press padEat / padDrink (button bits, include\PadButtons.h)
    bool padEnabled = true;
    int padHold = 0x0080;    // RS (right stick click, R3)
    int padEat = 0x0004;     // DpadLeft
    int padDrink = 0x0008;   // DpadRight

    // [Meditation] Energy gained = PerMeditation + PerSecond x seconds (seconds capped at MaxSeconds)
    bool meditation = true;
    float medEnergyPerMeditation = 40.0f;
    float medBonusSeconds = 9.5f;   // the one-off Energy is given gradually over this long (a meditation's usual length)
    float medEnergyPerSecond = 5.0f;
    float medFoodPerSecond = 6.0f;   // Food lost per second meditated (time passes)
    float medDrinkPerSecond = 9.0f;  // Drink lost per second meditated
    float medMinSeconds = 1.0f;   // shorter start/end pairs are ignored
    float medMaxSeconds = 30.0f;
    float medKeepFood = 10.0f;    // meditating never takes Food below this (if it is already lower, not further)
    float medKeepDrink = 10.0f;

    // [Effects] what low meters do to you
    bool effects = true;
    float effLowAt = 25.0f;              // a meter below this counts as low ("hungry")
    float effDamageWhenHungry = 0.8f;    // damage you deal while Food is low (1 = normal)
    float effDamageWhenStarving = 0.5f;  // damage you deal while Food is empty
    float effAdrenalineWhenThirsty = 0.5f;  // share of adrenaline gains kept while Drink is low
    float effAdrenalineWhenParched = 0.0f;  // ... while Drink is empty (0 = adrenaline doesn't build at all)
    float effHealingWhenHungry = 0.0f;      // share of healing kept while Food is low (1 = normal, 0 = none)
    float effStarvingHealthLoss = 16.0f;    // while Food is empty: % of max health lost per minute (16 = about 6 min to 0)
    float effStarvingHealthFloor = 0.0f;    // ...down to this % of max health (0 = starving can kill)
    bool effNoHealingWhenStarving = true;   // while Food is empty, health doesn't regenerate or heal
    float effTiredAt = 30.0f;               // Energy below this: tired
    float effSpeedWhenTired = 0.85f;        // the character's speed while tired (1 = normal; also animations)
    float effSpeedWhenExhausted = 0.82f;    // ...while Energy is empty
    std::vector<int> effTiredBlockKeys;     // keys / mouse buttons the game doesn't get while tired (e.g. Shift)
    std::vector<int> effExhaustedBlockKeys = {VK_LBUTTON, VK_RBUTTON, 'F', '1', '2', '3', '4'};  // ...while Energy is empty (1-4: abilities)

    // [Travel] fast travel costs needs by the distance on the map
    bool allowFastTravel = true;            // 0 = the game refuses fast travel (as during some story missions)
    bool travel = true;
    float travelRangeKmAtLevel1 = 2.0f;     // how far a level 1 player travels for one "range" of cost
    float travelRangeKmAtMaxLevel = 20.0f;  // ...and a player at MaxLevel (in between: grows evenly with level)
    int travelMaxLevel = 99;
    float travelFoodPerRange = 30.0f;       // Food lost for a trip as long as the player's range (twice as far: twice that)
    float travelDrinkPerRange = 40.0f;
    float travelEnergyPerRange = 30.0f;
    float travelMinMetres = 200.0f;         // shorter moves across a loading screen cost nothing

    // [Torches] the torch pulled out with T is a "Torch" item from the bag
    bool torchItems = true;   // T needs a Torch in the bag; throwing one takes it, picking one up gives one
    bool torchPopup = true;   // the game's "+1 Torch" pop-up when a picked-up torch goes into the bag
    float travelDrainDelaySeconds = 1.5f;   // after the HUD is back, wait this long...
    float travelDrainSeconds = 2.0f;        // ...then the bars go down over this long

    // [Shop] in a merchant's shop, the eat/drink keys buy one food/drink item into the bag
    bool shop = true;
    unsigned long long shopCurrencyId = 0x0000001BFDB9F655ull;  // Drachmae
    std::string shopFoodItem = "Bread";          // a name from the [Food] table
    int shopFoodPrice = 20;
    std::string shopDrinkItem;                   // a name from the [Food] table; empty = merchants only fill the waterskin
    int shopDrinkPrice = 15;
    bool shopPopup = true;                       // the game's "+1 Bread" pop-up
    int shopStockFood = 5;        // how many FoodItems the merchants have
    int shopStockDrink = 5;       // how many DrinkItems
    float shopRestockMinutes = 60.0f;  // minutes of play for an empty stock to refill completely
    float shopRestockTravelKm = 5.0f;  // a fast travel at least this far (map km) finds the merchants fully stocked (0 = off)
    bool shopRestockMeditation = true; // so does meditating (time passes)

    // [ShopHUD] tiles left of the shop's own buttons: what the eat/drink keys buy, price, stock, waterskin
    // Sizes copy the game's own BUY/SELL tiles (measured on a 2000x1125 screenshot); clickable with the mouse.
    bool shopHud = true;
    bool shopHudClickable = true;
    // The game's own shop tiles (BUY, SELL / UPGRADE, ENGRAVE): clicking one opens a page that covers ours,
    // so our tiles hide until Esc. Grid: first tile at GameX/Y, then columns / rows.
    bool shopHudHideOnPages = true;
    // Main page check: the game's picture at two points (the gold arrows of BUY and SELL); both gold = the main
    // page is showing. Used when the picture can be read; otherwise clicks on the grid and Esc are followed.
    bool shopHudPixelCheck = true;
    float shopHudCheck1X = 0.199f, shopHudCheck1Y = 0.258f;
    float shopHudCheck2X = 0.299f, shopHudCheck2Y = 0.253f;
    float shopHudGameX = 0.155f;
    float shopHudGameColumnStep = 0.10f;
    int shopHudGameColumns = 2;
    int shopHudGameRows = 2;
    float shopHudX = 0.355f;           // a third column right of SELL / ENGRAVE
    float shopHudY = 0.2204f;          // top of the first tile (level with BUY)
    float shopHudWidth = 0.0885f;
    float shopHudTileHeight = 0.1573f;
    float shopHudGap = 0.0204f;        // between tiles, top to bottom
    float shopHudIconSize = 0.07f;
    float shopHudFontSize = 0.019f;     // the name, like the game's "BUY"
    float shopHudInfoFontSize = 0.015f; // price and stock under it
    float shopHudAlpha = 0.85f;
    unsigned shopHudOuterColor = 0x2F4148;
    unsigned shopHudPanelColor = 0x1A262B;
    unsigned shopHudBorderColor = 0x34474E;
    unsigned shopHudHoverColor = 0xC9A55A;
    unsigned shopHudIconColor = 0xD2B25E;
    unsigned shopHudTitleColor = 0xD9CBA8;
    unsigned shopHudInfoColor = 0xA89F8C;
    unsigned shopHudSoldOutColor = 0xC0392B;

    // [Spoilage] carried food goes bad over play time: each listed food loses ShareLost of the carried amount
    // (at least 1) every <minutes>; "rots" foods become RotsInto
    bool spoilage = true;
    float spoilShare = 0.3f;
    std::string spoilRotsInto = "Rotten Meat";
    unsigned long long spoilRotsIntoId = 0;  // resolved from [Food]
    std::vector<SpoilRule> spoils;

    // [Hunting] looting an animal: leather arrives in the bag -> the mod adds meat (more leather = bigger animal)
    bool hunting = true;
    unsigned long long huntLeatherId = 0x000001506FB5C135ull;  // Soft Leather
    unsigned long long huntMeatId = 0x000001836BEE04C4ull;     // Raw Meat
    float huntLeatherPerMeat = 3.0f;  // one meat per this much leather (rounded up, at least 1)
    int huntMaxMeat = 3;              // at most this much meat per animal
    int huntMaxLeather = 25;          // more leather than this at once is a reward or a chest, not a kill: no meat
    float huntCheckSeconds = 1.5f;    // how often the bag is checked for new leather
    bool huntPopup = true;            // the game's "+1" pop-up for the meat
    bool huntSkipWithMoney = true;    // leather that came with drachmae is from a chest or container: no meat

    // [Pack] the mod's own bag (hidden from the game, saved per save)
    bool pack = false;  // the pack's item bag (F6); the waterskin works either way
    int keyPackOpen = 0x75;      // F6
    int keyPackUp = 0x26;        // Up arrow
    int keyPackDown = 0x28;      // Down arrow
    int keyPackUse = 0x27;       // Right arrow: eat / drink the selected item
    int keyPackTakeOut = 0x25;   // Left arrow: move one back into the game's bag
    int keyPackDrop = 0x2E;      // Delete: throw one away
    int keyPackStore = 0x2D;     // Insert: move food from the game's bag into the pack
    int packSlots = 20;          // how many items fit (the waterskin doesn't count)
    bool packEatFirst = true;    // the eat/drink keys use pack items before the game's bag
    bool packShopBuysIntoPack = false;  // shop purchases go into the pack instead of the game's bag
    bool packWaterSkin = true;
    std::string packWaterSkinName = "Waterskin";
    int packWaterSkinSips = 5;
    float packSipDrink = 20.0f;  // Drink per sip
    int packRefillPrice = 5;     // in a shop the drink key fills the waterskin first (drachmae)
    bool packSwimRefill = true;   // swimming or diving: the drink key fills the waterskin for free
    bool packWadingRefill = true; // ...also standing in a river or lake (knee-deep)

    // [PackHUD] the pack panel; positions and sizes are fractions of the screen
    float packX = 0.035f;
    float packY = 0.38f;
    float packWidth = 0.19f;
    float packRowHeight = 0.022f;
    float packFontSize = 0.016f;
    int packMaxRows = 10;          // more items scroll
    float packBackgroundAlpha = 0.70f;
    unsigned packSelectColor = 0xE0A040;
    unsigned packHintColor = 0xA89F8C;

    // [Food] Name=item ID, Food, Drink[, last]
    std::vector<FoodItem> foods;

    // [Debug]
    bool debugKeys = false;
    float debugAmount = 30.0f;
    bool saveToasts = false;  // short message when meters are stored/restored with a save
    bool playerLog = true;          // log where the player is (testing the player finder, fast-travel distance)
    float playerLogSeconds = 120.0f; // ...also this often during play (0 = only around loading screens)
    // Bag changes (eating, torches, spoilage, hunting, shop) wait during a loading screen and this long after it is over
    // (the bars are back): the game crashed on 2026-12-06 when a drink was taken 1 s after the bars came back from a
    // fast travel, while it was still clearing away the old area. Developer setting (the stand-in's quick-eating test
    // sets 0); players keep the default.
    float settleAfterLoadingSeconds = 5.0f;
};

namespace config {
// Loads (and creates with defaults when missing) the ini at `path`.
Config Load(const std::wstring& path);
// A key's name as written in Survival.ini ("F6", "H", "Insert"), for on-screen hints.
std::string KeyName(int vk);

// ---- Single-value settings: one entry each, used to read the ini and to tell the ACO Mod Menu about them.
// (Tables like [Food], lists, names and item IDs are read separately in Load.)
enum class Kind { Bool, Float, Int, UInt, Color, Key, Pad };
struct Setting {
    const wchar_t* section;
    const wchar_t* key;
    Kind kind;
    // The Config member (only the one matching `kind` is set).
    bool Config::*b = nullptr;
    float Config::*f = nullptr;
    int Config::*i = nullptr;
    unsigned Config::*u = nullptr;
    float lo = 0, hi = 0;  // allowed values (Float, Int, UInt); out of range in the ini = default
};
// Every single-value setting with its type, range and default, for the Mod Menu's ModMenu_GetSettings.
const std::vector<ModMenuSetting>& Describe();
// Re-reads one setting (or the [Food]/[Spoilage] tables) after the Mod Menu wrote it. False = only read at start.
bool Reload(Config& c, const std::wstring& section, const std::wstring& key);
}
