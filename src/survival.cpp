#include "survival.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "imgui.h"
#include "input.h"
#include "inventory.h"
#include "PadButtons.h"
#include "gamepad.h"
#include "log.h"
#include "effects.h"
#include "survivalevents.h"
#include "pack.h"
#include "fasttravel.h"
#include "gamestates.h"
#include "ModMenuAPI.h"
#include "overlay.h"
#include "player.h"
#include "saves.h"
#include "torches.h"
#include "waterskin_art.h"

namespace survival {
namespace {

// Shared-meters mode only (PerSave=0 or save hooks unavailable): autosave interval.
constexpr float kSharedSaveIntervalSec = 30.0f;

// More open menus than this = we missed some "menu closed" events; don't count higher.
constexpr int kMaxMenusOpen = 4;
// Each kind of game event is written to the log at most this often per session (page events are frequent).
constexpr int kMaxLogPerEvent = 150;
constexpr float kHurtEverySec = 1.0f;         // starving damage is applied in steps this far apart
constexpr float kStarveReportSec = 30.0f;     // while hungry or starving, a log line this often (health, cut heals)
constexpr ULONGLONG kKillFallbackMs = 500;     // no game health change this long after starving to 0: kill directly
constexpr ULONGLONG kQueuedBiteMs = 1500;      // an eat/drink press that met a busy bag (a count, not a bite) waits this long
constexpr ULONGLONG kStarveDeathWaitMs = 6000; // ...and if no defeat follows this long after 0, set health to 1
// A loading screen the game didn't report ending is over once the character really walks: this far across the
// ground, in small steps (a step longer than kWalkMaxStepMetres in one frame is the game placing the character,
// not walking, and starts the count again). Keys alone don't count: the game ignores them while loading.
constexpr float kWalkMetres = 1.0f;
// When the "control is back" event is watched, walking ends a loading screen only if the event hasn't come this long
// after the loading screen started (a safety net; the event came 23-33 s in on the 2026-12-04 test).
constexpr float kNoControlsEventSeconds = 90.0f;
constexpr float kWalkMaxStepMetres = 3.0f;
// Only if the character's position can't be found at all: these keys end a loading screen instead.
constexpr int kGameplayKeys[] = {'W', 'A', 'S', 'D', VK_SPACE, VK_SHIFT, VK_LBUTTON, VK_RBUTTON};

// Pack panel layout, in rows of [PackHUD] RowHeight.
constexpr float kPackPaddingRows = 0.35f;   // empty space around the panel's contents
constexpr float kPackHintGapRows = 0.25f;   // gap above the key hints
constexpr float kPackSelectAlpha = 0.30f;   // opacity of the selected row's highlight

// The waterskin right of the bars ([HUD] WaterSkin, WaterSkinSize): the drawing in art/waterskin.webp, split by
// tools/make_waterskin.py into layers (src/waterskin_art.h), each tinted below; it fills like a bar, by area (one sip
// of five = a fifth of the water). The layers are resized to the size on screen once (and again when it changes), so
// they are drawn pixel for pixel.
constexpr float kSkinGap = 0.2f;                  // from the bars' right end to the drawing (share of its height)
constexpr unsigned kSkinCorkColor = 0xC9A55A;     // the cork (the strap, bag and neck take the HUD text colour)
constexpr float kSkinWallAlpha = 0.95f;           // opacity of the strap, bag and neck...
constexpr float kSkinLineAlpha = 0.9f;            // ...of the black lines
constexpr float kSkinLevelSpeed = 1.5f;           // the water level moves at most this share of the bag per second
constexpr float kSkinLevelLift = 0.03f;           // the water line drawn this much higher (share of the drawing's
                                                  // height) when full, less in proportion with less water: by area
                                                  // alone 4/5 looked low

// Shop tiles: the drachma coin left of the price, sized and spaced in heights of the price text.
constexpr float kCoinSize = 1.15f;
constexpr float kCoinGap = 0.30f;
constexpr float kFastTravelLogSec = 10.0f;  // refused fast-travel checks are counted into the log this often

// Message texts.
constexpr const char* kVerbEat = "Ate";
constexpr const char* kVerbDrink = "Drank";
constexpr const char* kMsgNoFood = "No food in your bag";
constexpr const char* kMsgNoDrink = "Nothing to drink in your bag";
constexpr const char* kMsgFailedFmt = "Couldn't %s: %s";  // "eat"/"drink", reason
constexpr const char* kMsgMeditatedFmt = "Meditated: Energy %+.0f, Food %+.0f, Drink %+.0f";
constexpr const char* kMsgDeathRestoreFmt = "Survival: meters restored (save %u)";
constexpr const char* kMsgHungryFmt = "You are hungry: you deal %.0f%% damage";
constexpr const char* kMsgStarvingFmt = "You are starving: you deal %.0f%% damage";
constexpr const char* kMsgFed = "You are no longer hungry";
constexpr const char* kMsgStarvingHealth = "Starving: you are losing health. Eat something!";
constexpr const char* kMsgHungryHealing = "Hungry: your health heals slower";
constexpr const char* kMsgHungryNoHealing = "Hungry: your health no longer heals";
constexpr const char* kMsgThirstyFmt = "You are thirsty: adrenaline builds at %.0f%%";
constexpr const char* kMsgParchedFmt = "You are parched: adrenaline builds at %.0f%%";
constexpr const char* kMsgParchedNone = "You are parched: adrenaline no longer builds";
constexpr const char* kMsgQuenched = "You are no longer thirsty";
constexpr const char* kMsgBoughtFmt = "Bought %s for %d drachmae (%s left); you carry %s";  // name, price, money, count
constexpr const char* kMsgTooPoorFmt = "Not enough drachmae: %s costs %d";
constexpr const char* kMsgNoShopItemFmt = "No %s set to sell ([Shop] in Survival.ini)";  // "food" / "drink"
constexpr const char* kMsgShopLocked = "Buying and storing unlock after you eat one food from a stack of 2 or more";
constexpr const char* kMsgShopUnlocked = "Shop meals unlocked (the safety check passed)";
constexpr const char* kMsgShopBroken = "The game took more drachmae than the price; buying is now off. Please send Survival.log";
constexpr const char* kMsgUnavailable = "Eating is off this time (details in Survival.log)";
constexpr const char* kMsgWaitSettleFmt = "The game is still loading: you %s in a moment";  // "eat"/"drink"
// Pack texts.
constexpr const char* kPackTitle = "Survival pack";
constexpr const char* kPackEmpty = "Empty";
constexpr const char* kPackHint1Fmt = "%s: use   %s: to bag   %s: drop";        // use, take out, drop keys
constexpr const char* kPackHint2Fmt = "%s: store food from bag   %s: close";     // store, open keys
constexpr const char* kMsgPackAteFmt = "%s %s from the pack: %s, %d left in the pack";  // Ate, Bread, gains, n
constexpr const char* kMsgPackSipFmt = "Drank from the %s: %s, %d/%d sips left";
constexpr const char* kMsgSkinEmptyFmt = "Your %s is empty (fill it in a shop with the drink key)";
constexpr const char* kMsgSkinStaysFmt = "The %s stays in the pack";
constexpr const char* kMsgDroppedFmt = "Dropped %s (%d left in the pack)";
constexpr const char* kMsgPackFullFmt = "The pack is full (%d/%d)";
constexpr const char* kMsgNothingToStore = "No food in your bag to store";
constexpr const char* kMsgStoredFmt = "Stored %d %s in the pack (%d/%d)";
constexpr const char* kMsgTakenOutFmt = "Moved %s to your bag (you carry %s)";
constexpr const char* kMsgCantEatUnknown = "The mod doesn't know this item any more (not in [Food])";
constexpr const char* kMsgFilledFmt = "You refilled your %s (%d/%d sips) for %d drachmae (%s left)";
constexpr const char* kMsgBoughtPackFmt = "Bought %s for %d drachmae (%s left); pack %d/%d";
constexpr const char* kMsgSoldOutFmt = "The merchants are out of %s (more in about %d min)";
constexpr const char* kMsgStockFmt = "%d %s left in stock";
constexpr const char* kMsgTravelFmt = "Fast travel, %.1f km (your range %.1f km): Food -%.0f, Drink -%.0f, Energy -%.0f";
constexpr const char* kMsgStarvedOut = "You collapse from hunger";
constexpr const char* kMsgTired = "You are tired: you move slower";
constexpr const char* kMsgExhausted = "You are exhausted: too weak to fight. Rest (meditate)!";
constexpr const char* kMsgRested = "You are no longer tired";
// Shop tiles ([ShopHUD]).
constexpr const char* kShopInfoFmt = "%d  \xC2\xB7  %s";  // price (after a drawn drachma coin), state
constexpr const char* kShopStockFmt = "%d left";
constexpr const char* kShopSoldOutFmt = "sold out, ~%d min";
constexpr const char* kShopSkinFmt = "%d/%d";
constexpr const char* kShopSkinFull = "full";
constexpr const char* kShopLocked = "locked: eat once first";
constexpr const char* kShopNoItem = "not in [Food]";
constexpr const char* kMsgSkinFullFmt = "Your %s is already full";
constexpr const char* kMsgNotThirsty = "You aren't thirsty";
constexpr const char* kMsgSpoiledFmt = "%d %s spoiled";             // amount, food
constexpr const char* kMsgRottedFmt = "%d %s went bad (now %s)";    // amount, food, rotten item
constexpr const char* kMsgRestocked = "Merchants have restocked their food supplies";
constexpr const char* kMsgMeatFmt = "You carve %d %s from the animal";  // amount, item name
constexpr const char* kMsgSwimFilledFmt = "You refilled your %s (%d/%d sips)";
constexpr const char* kWaterNames[] = {"unknown", "on land", "swimming", "wading"};  // player::Water order
// Lasting status lines under the bars ([HUD] StatusLines): "<state>: <effects>". The numbers come from the
// [Effects] settings, so they follow the ini.
constexpr const char* kStatusHungry = "Hungry";
constexpr const char* kStatusStarving = "Starving (no Food)";
constexpr const char* kStatusThirsty = "Thirsty";
constexpr const char* kStatusParched = "Parched";
constexpr const char* kStatusTired = "Tired (low Energy)";
constexpr const char* kStatusExhausted = "Exhausted (no Energy)";
constexpr const char* kStatusNoHealing = "no health regeneration";
constexpr const char* kStatusSlowHealing = "slower health regeneration";
constexpr const char* kStatusLosingHealth = "losing health";
constexpr const char* kStatusDamageFmt = "-%.0f %% damage";  // the damage lost, in percent
constexpr const char* kStatusSlowAdrenaline = "slower adrenaline buildup";
constexpr const char* kStatusNoAdrenaline = "no adrenaline regeneration";
constexpr const char* kStatusSlowerFmt = "%.0f%% speed";
constexpr const char* kStatusNoSprint = "can't sprint";
constexpr const char* kStatusCantFight = "can't attack or assassinate";

// A name inside a sentence: first letter small ("your waterskin"), the rest as set in the ini.
std::string InText(std::string name) {
    if (!name.empty() && name[0] >= 'A' && name[0] <= 'Z') name[0] = static_cast<char>(name[0] - 'A' + 'a');
    return name;
}

struct Meter {
    const char* label;
    float value;     // 0..100
    float hours;     // full -> empty
    unsigned color;  // RRGGBB
};

Config g_cfg;
std::wstring g_dir;
bool g_perSave = false;
bool g_active = false;  // false until a save is loaded or written (launch / main menu)
// Low meters have effects: the needs exist ([Drain] Enabled) and their effects are on ([Effects] Enabled).
bool EffectsOn() { return g_active && g_cfg.needs && g_cfg.effects; }
Meter g_meters[3];
enum { kFood, kDrink, kEnergy };
bool g_hudVisible = true;
float g_sinceSave = 0.0f;
float g_clock = 0.0f;
bool g_wasFocused = true;
bool g_dirty = false;
bool g_keyDown[256] = {};
bool g_meditating = false;  // a start event arrived and no end yet
ULONGLONG g_medStartTick = 0;
float g_medLive[3] = {};    // changes already applied while meditating (per meter, as applied after clamping)
float g_medLiveSec = 0.0f;  // seconds already applied
float g_medBonusGiven = 0.0f;  // how much of the one-off EnergyPerMeditation was already given live
enum Hunger { kFed, kHungry, kStarving };
Hunger g_hunger = kFed;
Hunger g_thirst = kFed;  // same three levels for Drink: fine, thirsty, parched
int g_energyTier = 0;
bool g_shopHover = false;  // the mouse is over one of our shop tiles (the game doesn't get that left click)    // 0 rested, 1 tired, 2 exhausted (as last applied)
// Hunting: leather in the bag at the last check (-1 = not known: just loaded, or a menu/shop was open).
int g_leatherKnown = -1;
int g_moneyKnown = -1;  // drachmae at the same check (leather + drachmae together = a chest, not an animal)
unsigned g_leatherGen = 0, g_leatherAskGen = 0;  // a count started before a reset is ignored
float g_sinceLeatherCheck = 0.0f;
int g_meatOwed = 0, g_meatGiving = 0;
bool g_huntFailLogged = false;
// Spoilage: play seconds since each [Spoilage] food last lost some (saved per save), and the job in progress.
std::vector<float> g_spoilTimer;
int g_spoilRule = -1;   // the rule being applied
int g_spoilStep = 0;    // 0 idle, 1 counting, 2 remove next, 3 removing, 4 add next, 5 adding
int g_spoilAmount = 0;
bool g_shopPage = false;  // one of the shop's own pages (BUY, SELL...) is open: our tiles hide
bool g_shopPicture = false;  // the page check reads the game's picture (else clicks + Esc)
int g_menusOpen = 0;      // game menus open (map, inventory, defeat screen...; not shops): meters pause
int g_pausePages = 0;     // Esc menu pages alive (built and not yet deleted): meters pause
bool g_inShop = false;    // a merchant's shop menu is open: the eat/drink keys buy instead; meters pause
bool g_loading = false;   // a loading screen is showing: bars hidden, meters pause
bool g_metersRunning = false;  // the meters drain this frame (not paused by a menu, loading or focus)
ULONGLONG g_loadingSince = 0;  // GetTickCount64 when it started
bool g_walkHave = false;        // ...g_walkFrom holds the character's position last frame
player::Vec3 g_walkFrom{};
float g_walked = 0.0f;          // ...metres walked since (small steps only)
bool g_controlsEvent = false;   // the game's "world transition over" event is watched: it ends loading screens
ULONGLONG g_controlsBackAt = 0; // ...when it came during this loading screen (0 = not yet)
ULONGLONG g_settledAt = 0;      // bag changes are held until then ([Debug] SettleAfterLoadingSeconds after a loading screen)
bool g_haveTravelFrom = false;  // the player's position when the loading screen started is known
player::Vec3 g_travelFrom{};
uintptr_t g_travelChar = 0;     // the character it was measured on (a loaded save brings a new one)
ULONGLONG g_lastDefeat = 0;       // GetTickCount64 of the last defeat: respawning after it isn't travel
constexpr ULONGLONG kDefeatBeforeLoadMs = 60000;  // a defeat this long before a loading screen counts
constexpr ULONGLONG kDefeatHealGraceMs = 60000;   // healing is never blocked this long after a defeat (respawn)
float g_sincePlayerLog = 0.0f;
// A fast-travel cost waits until the HUD is back, then drains visibly.
bool g_travelPending = false;
float g_travelWait = 0.0f;       // seconds left before it starts draining
float g_travelTotal[3] = {};     // the whole cost per meter
float g_travelLeft[3] = {};      // what is still to drain
char g_travelMsg[160] = "";
ULONGLONG g_starvedToZeroAt = 0;  // starving took health to 0 at this time (waiting for the game's defeat)
float g_stock[2] = {};    // merchants' stock of the shop's food [kFood] and drink [kDrink] item (refills over play time)
// Buying removes many drachmae at once. It stays locked until removing one item from a stack of
// 2+ has been seen to take exactly one (marker file), and switches off if a purchase ever takes more.
bool g_partialOk = false;
bool g_shopBroken = false;
constexpr int kTagBuyMeal = 10;
constexpr int kTagBuyDrink = 11;
constexpr int kTagRefill = 12;        // paying to fill the waterskin
constexpr int kTagPackBuyFood = 13;   // paying for food that goes into the pack
constexpr int kTagPackBuyDrink = 14;
constexpr int kTagStore = 20;         // food moved from the game's bag into the pack
constexpr int kTagTakeOut = 21;       // a pack item moved back into the game's bag
constexpr int kTagLeatherCount = 30;  // hunting: how much leather the bag holds
constexpr int kTagHuntMeat = 31;      // hunting: meat added for a looted animal
constexpr int kTagSpoilCount = 40;    // spoilage: how much of a food is carried
constexpr int kTagSpoilRemove = 41;   // spoilage: the spoiled share removed
constexpr int kTagSpoilAdd = 42;      // spoilage: the rotten item added
bool g_packOpen = false;
int g_packSel = 0;    // selected row
int g_packFirst = 0;  // first visible row (scrolling)
FoodItem g_water;     // the waterskin as a "food" (one sip), so eating code treats it like any item
unsigned g_lastSlot = 0;  // the save most recently loaded or written (what a death reloads)
// TestHost.exe exports this to press keys in tests; the game never does.
using TestKeyFn = int (*)(int vk);
TestKeyFn g_testKey = nullptr;

struct Toast {
    std::string text;
    float until;
};
std::deque<Toast> g_toasts;

void Clamp(Meter& m) { m.value = m.value < 0 ? 0 : (m.value > 100 ? 100 : m.value); }

void AddToast(const std::string& text) {
    g_toasts.push_back({text, g_clock + g_cfg.hudToastSeconds});
    while (g_toasts.size() > 4) g_toasts.pop_front();
}

bool Pressed(int vk, bool focused) {
    if (vk <= 0 || vk > 255) return false;
    bool down = g_testKey ? g_testKey(vk) != 0 : focused && (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool fired = down && !g_keyDown[vk];
    g_keyDown[vk] = down;
    return fired;
}

ImU32 Rgb(unsigned rgb, float alpha) {
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, static_cast<int>(alpha * 255));
}

std::wstring SlotPath(unsigned slot) { return g_dir + L"SurvivalSaves\\" + std::to_wstring(slot) + L".state"; }
std::wstring SharedPath() { return g_dir + L"Survival.state"; }

void ResetToStart() {
    // A save the mod hasn't seen yet starts with full meters.
    for (Meter& m : g_meters) m.value = 100.0f;
    pack::Reset();
    g_stock[0] = static_cast<float>(g_cfg.shopStockFood);
    g_stock[1] = static_cast<float>(g_cfg.shopStockDrink);
    g_spoilTimer.assign(g_cfg.spoils.size(), 0.0f);
    g_spoilStep = 0;
}

int StockMax(int meter) { return meter == kFood ? g_cfg.shopStockFood : g_cfg.shopStockDrink; }

// Reads meter values from `path`; returns how many values were found.
int ReadState(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"r") != 0 || !f) return 0;
    char key[64];
    float v;
    int read = 0;
    while (fscanf_s(f, " %63[^=]=%f", key, static_cast<unsigned>(sizeof key), &v) == 2) {
        std::string k = key;
        if (pack::ReadLine(k, v)) continue;
        if (k.rfind("spoil.", 0) == 0) {
            const unsigned long long id = std::strtoull(k.c_str() + 6, nullptr, 16);
            for (size_t i = 0; i < g_cfg.spoils.size() && i < g_spoilTimer.size(); ++i)
                if (g_cfg.spoils[i].id == id && v >= 0) g_spoilTimer[i] = v;
            continue;
        }
        if (k == "stock.food" || k == "stock.drink") {
            const int m = k == "stock.food" ? kFood : kDrink;
            if (v >= 0) g_stock[m] = std::min(v, static_cast<float>(StockMax(m)));
            continue;
        }
        if (!(v >= 0 && v <= 100)) continue;
        if (k == "food") g_meters[kFood].value = v, ++read;
        else if (k == "drink") g_meters[kDrink].value = v, ++read;
        else if (k == "energy") g_meters[kEnergy].value = v, ++read;
    }
    std::fclose(f);
    return read;
}

// Write-then-rename so a crash never leaves a half-written file.
bool WriteState(const std::wstring& path) {
    std::wstring tmp = path + L".tmp";
    FILE* f = nullptr;
    if (_wfopen_s(&f, tmp.c_str(), L"w") != 0 || !f) {
        LOG("state: could not write %ls", tmp.c_str());
        return false;
    }
    std::fprintf(f, "food=%.3f\ndrink=%.3f\nenergy=%.3f\n", g_meters[kFood].value, g_meters[kDrink].value, g_meters[kEnergy].value);
    pack::Write(f);
    std::fprintf(f, "stock.food=%.3f\nstock.drink=%.3f\n", g_stock[kFood], g_stock[kDrink]);
    for (size_t i = 0; i < g_cfg.spoils.size() && i < g_spoilTimer.size(); ++i)
        std::fprintf(f, "spoil.%016llX=%.1f\n", g_cfg.spoils[i].id, g_spoilTimer[i]);
    bool ok = std::fclose(f) == 0 && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!ok) LOG("state: save to %ls failed (%lu)", path.c_str(), GetLastError());
    return ok;
}

void RestockShops(const char* why);
void ForgetLeather();
bool HiddenByMenu();

// A loading screen ended: how far the player was carried (fast travel distance, for testing).
// Fast travel costs Food, Drink and Energy by the distance on the map ([Travel]).
// Takes whatever is still waiting from an earlier trip at once (a new loading screen, a load...).
void FinishTravelNow() {
    if (!g_travelPending) return;
    for (int m = 0; m < 3; ++m) {
        g_meters[m].value -= g_travelLeft[m];
        Clamp(g_meters[m]);
        g_travelLeft[m] = 0.0f;
    }
    g_travelPending = false;
    g_dirty = true;
}

// The travel range at the player's level: a trip this long costs [Travel] FoodPerRange etc.
float TravelRangeKm(int level) {
    const float lv = static_cast<float>(level > 0 ? level : 1);
    float t = g_cfg.travelMaxLevel > 1 ? (lv - 1.0f) / static_cast<float>(g_cfg.travelMaxLevel - 1) : 1.0f;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return g_cfg.travelRangeKmAtLevel1 + (g_cfg.travelRangeKmAtMaxLevel - g_cfg.travelRangeKmAtLevel1) * t;
}

// Fast travel costs Food, Drink and Energy by the map distance compared with the player's range ([Travel]).
// The cost waits until the HUD is back (UpdateTravelDrain), so the player sees the bars go down.
void ChargeTravel(float metres) {
    if (!g_cfg.needs || !g_cfg.travel || !g_active || metres < g_cfg.travelMinMetres) return;
    FinishTravelNow();
    const float km = metres / 1000.0f;
    const int level = player::Level();
    const float range = TravelRangeKm(level);
    const float trips = range > 0.0f ? km / range : 0.0f;
    const float per[3] = {g_cfg.travelFoodPerRange, g_cfg.travelDrinkPerRange, g_cfg.travelEnergyPerRange};
    for (int m = 0; m < 3; ++m) g_travelTotal[m] = g_travelLeft[m] = trips * per[m];
    g_travelPending = true;
    g_travelWait = g_cfg.travelDrainDelaySeconds;
    std::snprintf(g_travelMsg, sizeof g_travelMsg, kMsgTravelFmt, km, range, g_travelTotal[kFood], g_travelTotal[kDrink],
                  g_travelTotal[kEnergy]);
    LOG("travel: %.2f km at level %d%s (range %.2f km = %.2f ranges) -> food -%.1f, drink -%.1f, energy -%.1f once the HUD is back",
        km, level > 0 ? level : 1, level > 0 ? "" : " (level not seen yet)", range, trips, g_travelTotal[kFood],
        g_travelTotal[kDrink], g_travelTotal[kEnergy]);
}

// A loading screen ended: how far the player was carried (fast travel).
void OnLoadingOver() {
    // Bag changes wait until the game has settled (see Config::settleAfterLoadingSeconds); a press meanwhile waits too.
    g_settledAt = GetTickCount64() + static_cast<ULONGLONG>(g_cfg.settleAfterLoadingSeconds * 1000.0f);
    if (g_cfg.playerLog) player::LogState("loading screen over");
    player::Vec3 to{};
    if (!g_haveTravelFrom) {
    } else if (player::Character() != g_travelChar) {
        LOG("player: a different character after the loading screen (a save was loaded): no travel distance");
    } else if (g_lastDefeat && g_lastDefeat + kDefeatBeforeLoadMs >= g_loadingSince) {
        LOG("player: defeated during the loading screen: respawning isn't travel");
    } else if (player::Position(to)) {
        const float dx = to.x - g_travelFrom.x, dy = to.y - g_travelFrom.y, dz = to.z - g_travelFrom.z;
        const float map = std::sqrt(dx * dx + dy * dy);
        LOG("player: carried %.0f m across the loading screen (%.0f m on the map, height %+.0f m)",
            std::sqrt(dx * dx + dy * dy + dz * dz), map, dz);
        if (g_cfg.shopRestockTravelKm > 0.0f && map >= g_cfg.shopRestockTravelKm * 1000.0f) RestockShops("a long fast travel");
        ChargeTravel(map);
    }
    g_haveTravelFrom = false;
}

void OnSaveEvent(const saves::Event& e) {
    char msg[96];
    g_lastSlot = e.slot;
    if (e.kind == saves::Event::Loaded) {
        g_menusOpen = 0;
        g_pausePages = 0;
        g_inShop = false;
        g_travelPending = false;  // the save's own meters win
        ForgetLeather();
        torches::Reset("a save was loaded");
        ResetToStart();
        int n = ReadState(SlotPath(e.slot));
        LOG("save: slot %u loaded -> %s (food %.1f, drink %.1f, energy %.1f; pack %d item(s), waterskin %d/%d)", e.slot,
            n ? "restored its meters" : "no meters stored yet, starting full", g_meters[kFood].value,
            g_meters[kDrink].value, g_meters[kEnergy].value, pack::Total(), pack::Sips(), pack::MaxSips());
        std::snprintf(msg, sizeof msg, n ? "Survival: meters restored (save %u)" : "Survival: new save, meters full (save %u)", e.slot);
    } else {
        // After fast travel the game autosaves right as it hands control back (0.7.2 log: the save came
        // 12.0 / 11.5 / 25.2 s in, the HUD returned at about 12 / 11 / 24 s): the loading screen is over.
        if (g_loading) {
            g_loading = false;
            LOG("loading screen over: the game saved %.1f s after it started", (GetTickCount64() - g_loadingSince) / 1000.0);
            OnLoadingOver();
        }
        WriteState(SlotPath(e.slot));
        LOG("save: slot %u written -> stored food %.1f, drink %.1f, energy %.1f; pack %d item(s), waterskin %d/%d", e.slot,
            g_meters[kFood].value, g_meters[kDrink].value, g_meters[kEnergy].value, pack::Total(), pack::Sips(), pack::MaxSips());
        std::snprintf(msg, sizeof msg, "Survival: meters saved (save %u)", e.slot);
    }
    if (!g_active) LOG("meters active");
    g_active = true;
    if (g_cfg.saveToasts) AddToast(msg);
}

// The [Food] entry (or the waterskin) for an item ID; nullptr = unknown.
const FoodItem* FoodById(unsigned long long id) {
    if (id == pack::kWaterSkinId) return &g_water;
    for (const FoodItem& f : g_cfg.foods)
        if (f.id == id) return &f;
    return nullptr;
}

std::vector<const FoodItem*> BagPool() {
    std::vector<const FoodItem*> pool;
    for (const FoodItem& f : g_cfg.foods) pool.push_back(&f);
    return pool;
}

// What the pack holds that can be eaten (the waterskin while it has sips).
std::vector<const FoodItem*> PackPool() {
    std::vector<const FoodItem*> pool;
    for (const pack::Entry& e : pack::Rows())
        if (const FoodItem* f = FoodById(e.id); f && e.count > 0 && (g_cfg.pack || e.id == pack::kWaterSkinId)) pool.push_back(f);
    return pool;
}

// Foods from `pool` for `meter`, best first: the biggest that fits without waste, then the
// smallest that overshoots, then "last resort" items.
std::vector<unsigned long long> EatOrder(int meter, const std::vector<const FoodItem*>& pool) {
    const float need = 100.0f - g_meters[meter].value;
    auto amount = [meter](const FoodItem& f) { return meter == kFood ? f.food : f.drink; };
    std::vector<const FoodItem*> fit, over, last;
    for (const FoodItem* p : pool) {
        const FoodItem& f = *p;
        if (amount(f) <= 0) continue;
        (f.lastResort ? last : amount(f) <= need + 0.5f ? fit : over).push_back(&f);
    }
    auto desc = [&](const FoodItem* a, const FoodItem* b) { return amount(*a) > amount(*b); };
    std::stable_sort(fit.begin(), fit.end(), desc);
    std::stable_sort(over.begin(), over.end(), [&](const FoodItem* a, const FoodItem* b) { return amount(*a) < amount(*b); });
    std::stable_sort(last.begin(), last.end(), desc);
    std::vector<unsigned long long> ids;
    for (auto* list : {&fit, &over, &last})
        for (const FoodItem* f : *list) ids.push_back(f->id);
    return ids;
}

std::wstring PartialOkPath() { return g_dir + L"SurvivalSaves\\partial-remove-ok"; }
std::wstring PartialBadPath() { return g_dir + L"SurvivalSaves\\partial-remove-bad"; }
bool FileExists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
void TouchFile(const std::wstring& p, const char* text) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, p.c_str(), L"w") == 0 && f) {
        std::fputs(text, f);
        std::fclose(f);
    }
}

// The [Food] table entry the shop sells for `meter` (nullptr = the name in [Shop] isn't in [Food]).
const FoodItem* ShopItem(int meter) {
    const std::string& name = meter == kFood ? g_cfg.shopFoodItem : g_cfg.shopDrinkItem;
    for (const FoodItem& f : g_cfg.foods)
        if (_stricmp(f.name.c_str(), name.c_str()) == 0) return &f;
    return nullptr;
}

void TryBuy(int meter) {
    if (inventory::Busy()) return;
    if (g_shopBroken || FileExists(PartialBadPath())) {
        AddToast(kMsgShopBroken);
        return;
    }
    if (!g_partialOk) {
        AddToast(kMsgShopLocked);
        return;
    }
    const bool food = meter == kFood;
    char msg[128];
    if (!food && pack::HasWaterSkin() && pack::Sips() < pack::MaxSips()) {
        inventory::StartRemove({g_cfg.shopCurrencyId}, g_cfg.packRefillPrice, kTagRefill);
        return;
    }
    const FoodItem* item = ShopItem(meter);
    if (!item) {
        if (!food && pack::HasWaterSkin()) std::snprintf(msg, sizeof msg, kMsgSkinFullFmt, InText(g_cfg.packWaterSkinName).c_str());
        else std::snprintf(msg, sizeof msg, kMsgNoShopItemFmt, food ? "food" : "drink");
        AddToast(msg);
        return;
    }
    if (g_stock[meter] < 1.0f) {
        const float perMinute = StockMax(meter) / g_cfg.shopRestockMinutes;
        const int minutes = perMinute > 0 ? static_cast<int>(std::ceil((1.0f - g_stock[meter]) / perMinute)) : 0;
        std::snprintf(msg, sizeof msg, kMsgSoldOutFmt, item->name.c_str(), minutes);
        AddToast(msg);
        return;
    }
    const int price = food ? g_cfg.shopFoodPrice : g_cfg.shopDrinkPrice;
    if (g_cfg.pack && g_cfg.packShopBuysIntoPack) {
        if (pack::Room() < 1) {
            std::snprintf(msg, sizeof msg, kMsgPackFullFmt, pack::Total(), pack::Slots());
            AddToast(msg);
            return;
        }
        inventory::StartRemove({g_cfg.shopCurrencyId}, price, food ? kTagPackBuyFood : kTagPackBuyDrink);
        return;
    }
    inventory::StartBuy(g_cfg.shopCurrencyId, price, item->id, 1, g_cfg.shopPopup, food ? kTagBuyMeal : kTagBuyDrink);
}

// One item sold: the stock shrinks and a toast says what is left.
void TakeFromStock(int meter, const char* what) {
    g_stock[meter] = std::max(0.0f, g_stock[meter] - 1.0f);
    g_dirty = true;
    char msg[96];
    std::snprintf(msg, sizeof msg, kMsgStockFmt, static_cast<int>(g_stock[meter]), what);
    AddToast(msg);
}

// A purchase took more drachmae than the price: switch buying off for good.
void CheckOverpay(const inventory::Result& r) {
    if (r.stackAfter < 0 || r.stackAfter >= r.stackBefore - r.amount) return;
    g_shopBroken = true;
    TouchFile(PartialBadPath(), "a removal took more than asked\n");
    LOG("shop: ALERT: stack went %d -> %d when %d were to be removed; buying and storing switched off", r.stackBefore,
        r.stackAfter, r.amount);
    AddToast(kMsgShopBroken);
}

std::string Num(int v) { return v >= 0 ? std::to_string(v) : std::string("?"); }

// Paid with drachmae for something the mod gives itself (waterskin, pack items).
void OnPaid(const inventory::Result& r) {
    const bool refill = r.tag == kTagRefill;
    const FoodItem* item = refill ? &g_water : ShopItem(r.tag == kTagPackBuyFood ? kFood : kDrink);
    const char* what = item ? item->name.c_str() : "it";
    char msg[192];
    if (r.kind == inventory::Result::NoneCarried || r.kind == inventory::Result::NotEnough) {
        std::snprintf(msg, sizeof msg, kMsgTooPoorFmt, refill ? "filling it" : what, r.amount);
        AddToast(msg);
        return;
    }
    if (r.kind != inventory::Result::Removed) {
        LOG("shop: paying failed: %s", r.error.c_str());
        std::snprintf(msg, sizeof msg, kMsgFailedFmt, "pay", r.error.c_str());
        AddToast(msg);
        return;
    }
    CheckOverpay(r);
    if (refill) {
        pack::SetSips(pack::MaxSips());
        std::snprintf(msg, sizeof msg, kMsgFilledFmt, InText(g_water.name).c_str(), pack::Sips(), pack::MaxSips(), r.amount,
                      Num(r.left).c_str());
    } else {
        if (item) pack::Add(item->id, 1);
        TakeFromStock(r.tag == kTagPackBuyFood ? kFood : kDrink, what);
        std::snprintf(msg, sizeof msg, kMsgBoughtPackFmt, what, r.amount, Num(r.left).c_str(), pack::Total(), pack::Slots());
    }
    g_dirty = true;
    AddToast(msg);
    LOG("shop: %s", msg);
}

void OnBought(const inventory::Result& r) {
    const bool food = r.tag == kTagBuyMeal;
    const FoodItem* item = ShopItem(food ? kFood : kDrink);
    const char* what = item ? item->name.c_str() : (food ? "food" : "a drink");
    const int price = food ? g_cfg.shopFoodPrice : g_cfg.shopDrinkPrice;
    char msg[192];
    if (r.kind == inventory::Result::NoneCarried || r.kind == inventory::Result::NotEnough) {
        std::snprintf(msg, sizeof msg, kMsgTooPoorFmt, what, price);
        AddToast(msg);
        LOG("shop: not enough drachmae for %s (price %d, biggest stack %d)", what, price, r.stackBefore);
        return;
    }
    if (r.kind == inventory::Result::Failed) {
        LOG("shop: buying failed: %s", r.error.c_str());
        std::snprintf(msg, sizeof msg, kMsgFailedFmt, "buy", r.error.c_str());
        AddToast(msg);
        return;
    }
    CheckOverpay(r);
    TakeFromStock(food ? kFood : kDrink, what);
    std::snprintf(msg, sizeof msg, kMsgBoughtFmt, what, r.amount, r.left >= 0 ? std::to_string(r.left).c_str() : "?",
                  r.itemCount >= 0 ? std::to_string(r.itemCount).c_str() : "?");
    AddToast(msg);
    LOG("shop: %s", msg);
}

// Adds `item` to the meters; returns "Food +30, Drink +5" with the pressed key's meter first.
std::string ApplyFood(const FoodItem& item, bool drink) {
    g_meters[kFood].value += item.food;
    g_meters[kDrink].value += item.drink;
    Clamp(g_meters[kFood]);
    Clamp(g_meters[kDrink]);
    g_dirty = true;
    std::string gains;
    auto add = [&gains](const char* label, float v) {
        if (v == 0) return;
        char part[48];
        std::snprintf(part, sizeof part, "%s%s %+.0f", gains.empty() ? "" : ", ", label, v);
        gains += part;
    };
    if (drink) add("Drink", item.drink), add("Food", item.food);
    else add("Food", item.food), add("Drink", item.drink);
    return gains;
}

// Eats or drinks one `item` from the pack (instant: the game isn't involved).
void EatFromPack(const FoodItem& item, bool drink) {
    char msg[192];
    if (item.id == pack::kWaterSkinId) {
        if (pack::Sips() < 1) {
            std::snprintf(msg, sizeof msg, kMsgSkinEmptyFmt, InText(item.name).c_str());
            AddToast(msg);
            return;
        }
        pack::SetSips(pack::Sips() - 1);
        const std::string gains = ApplyFood(item, true);
        std::snprintf(msg, sizeof msg, kMsgPackSipFmt, InText(item.name).c_str(), gains.c_str(), pack::Sips(), pack::MaxSips());
    } else {
        if (!pack::Take(item.id, 1)) return;
        const std::string gains = ApplyFood(item, drink);
        std::snprintf(msg, sizeof msg, kMsgPackAteFmt, drink ? kVerbDrink : kVerbEat, item.name.c_str(), gains.c_str(),
                      pack::Count(item.id));
    }
    AddToast(msg);
    LOG("pack: %s (food %.1f, drink %.1f)", msg, g_meters[kFood].value, g_meters[kDrink].value);
}

// In the water the drink key fills the waterskin for free ([Pack] SwimRefill, WadingRefill). True = filled.
bool TrySwimRefill() {
    if (!pack::HasWaterSkin() || (!g_cfg.packSwimRefill && !g_cfg.packWadingRefill)) return false;
    const player::Water w = player::WaterState();
    LOG("pack: drink key while %s (%s)", kWaterNames[static_cast<int>(w)], player::WaterDebug().c_str());
    const bool ok = (w == player::Water::Swimming && g_cfg.packSwimRefill) || (w == player::Water::Wading && g_cfg.packWadingRefill);
    if (!ok || pack::Sips() >= pack::MaxSips()) return false;
    pack::SetSips(pack::MaxSips());
    g_dirty = true;
    char msg[128];
    std::snprintf(msg, sizeof msg, kMsgSwimFilledFmt, InText(g_cfg.packWaterSkinName).c_str(), pack::Sips(), pack::MaxSips());
    AddToast(msg);
    LOG("pack: %s", msg);
    return true;
}

// A bite in progress (the press that started it is answered; more presses meanwhile are ignored), and a press that
// arrived while the bag was busy with something else (a background count: torches, hunting, spoilage), which runs
// as soon as the bag is free. Before 0.3.0's release the press was lost: the first H after a loading screen often
// met the torch count.
bool g_biteInFlight = false;
int g_queuedBite = -1;  // kFood / kDrink, -1 = none
ULONGLONG g_queuedAt = 0;

void TryConsume(int meter) {
    if (meter == kDrink && !g_inShop && TrySwimRefill()) return;
    if (meter == kDrink && !g_inShop && g_meters[kDrink].value >= 99.5f) {
        AddToast(kMsgNotThirsty);
        return;
    }
    if (g_inShop && g_cfg.shop) {
        if (inventory::Available()) TryBuy(meter);
        else AddToast(kMsgUnavailable);
        return;
    }
    if (!g_cfg.pack || g_cfg.packEatFirst) {  // with the pack off it only holds the waterskin
        const std::vector<unsigned long long> fromPack = EatOrder(meter, PackPool());
        if (!fromPack.empty()) {
            EatFromPack(*FoodById(fromPack.front()), meter == kDrink);
            return;
        }
    }
    if (!inventory::Available()) {
        AddToast(kMsgUnavailable);
        return;
    }
    if (inventory::Busy()) {
        if (!g_biteInFlight) {  // busy with a background job: take the bite once it is done
            g_queuedBite = meter;
            g_queuedAt = GetTickCount64();
        }
        return;  // (the previous bite is still being taken: this press is ignored)
    }
    std::vector<unsigned long long> order = EatOrder(meter, BagPool());
    if (!order.empty() && inventory::StartConsumeOne(order, meter)) {
        g_biteInFlight = true;
        if (inventory::GameCallsHeld()) {  // taken once the game has settled after a loading screen
            char msg[96];
            std::snprintf(msg, sizeof msg, kMsgWaitSettleFmt, meter == kDrink ? "drink" : "eat");
            AddToast(msg);
        }
    } else {
        AddToast(meter == kDrink ? kMsgNoDrink : kMsgNoFood);
    }
}

void RunQueuedBite() {
    if (!inventory::Busy()) g_biteInFlight = false;  // (in case a bite's result never came back)
    if (g_queuedBite < 0) return;
    if (GetTickCount64() - g_queuedAt > kQueuedBiteMs) {
        LOG("eat: a key press waited %llu ms for the bag and was dropped", kQueuedBiteMs);
        g_queuedBite = -1;
        return;
    }
    if (inventory::Busy()) return;
    const int meter = g_queuedBite;
    g_queuedBite = -1;
    TryConsume(meter);
}

// ---- Pack actions (keys work while the pack panel is open) ----

const FoodItem* SelectedItem(unsigned long long* id = nullptr) {
    const std::vector<pack::Entry> rows = pack::Rows();
    if (rows.empty()) return nullptr;
    const pack::Entry& e = rows[std::clamp(g_packSel, 0, static_cast<int>(rows.size()) - 1)];
    if (id) *id = e.id;
    return FoodById(e.id);
}

void PackUse() {
    unsigned long long id = 0;
    const FoodItem* item = SelectedItem(&id);
    if (!id) return;
    if (!item) {
        AddToast(kMsgCantEatUnknown);
        return;
    }
    EatFromPack(*item, item->drink > item->food);
}

void PackDrop() {
    unsigned long long id = 0;
    const FoodItem* item = SelectedItem(&id);
    if (!id) return;
    if (id == pack::kWaterSkinId) {
        char stays[96];
        std::snprintf(stays, sizeof stays, kMsgSkinStaysFmt, InText(g_water.name).c_str());
        AddToast(stays);
        return;
    }
    if (!pack::Take(id, 1)) return;
    g_dirty = true;
    char msg[128];
    std::snprintf(msg, sizeof msg, kMsgDroppedFmt, item ? item->name.c_str() : "it", pack::Count(id));
    AddToast(msg);
    LOG("pack: %s", msg);
}

void PackTakeOut() {
    unsigned long long id = 0;
    SelectedItem(&id);
    if (!id) return;
    if (id == pack::kWaterSkinId) {
        char stays[96];
        std::snprintf(stays, sizeof stays, kMsgSkinStaysFmt, InText(g_water.name).c_str());
        AddToast(stays);
        return;
    }
    if (!inventory::Available()) {
        AddToast(kMsgUnavailable);
        return;
    }
    if (inventory::Busy() || !pack::Take(id, 1)) return;
    // Taken out of the pack now; put back if the game doesn't accept it.
    if (!inventory::StartAdd(id, 1, g_cfg.shopPopup, kTagTakeOut)) pack::Add(id, 1);
    g_dirty = true;
}

void PackStore() {
    if (!inventory::Available()) {
        AddToast(kMsgUnavailable);
        return;
    }
    if (inventory::Busy()) return;
    if (g_shopBroken || FileExists(PartialBadPath())) {
        AddToast(kMsgShopBroken);
        return;
    }
    if (!g_partialOk) {  // storing removes part of a stack, like paying
        AddToast(kMsgShopLocked);
        return;
    }
    char msg[96];
    if (pack::Room() < 1) {
        std::snprintf(msg, sizeof msg, kMsgPackFullFmt, pack::Total(), pack::Slots());
        AddToast(msg);
        return;
    }
    std::vector<unsigned long long> ids;
    for (const FoodItem& f : g_cfg.foods) ids.push_back(f.id);
    if (!inventory::StartRemoveUpTo(ids, pack::Room(), kTagStore)) AddToast(kMsgNothingToStore);
}

void OnStored(const inventory::Result& r) {
    char msg[160];
    if (r.kind == inventory::Result::NoneCarried || r.kind == inventory::Result::NotEnough) {
        AddToast(kMsgNothingToStore);
        return;
    }
    if (r.kind != inventory::Result::Removed) {
        LOG("pack: storing failed: %s", r.error.c_str());
        std::snprintf(msg, sizeof msg, kMsgFailedFmt, "store", r.error.c_str());
        AddToast(msg);
        return;
    }
    CheckOverpay(r);
    pack::Add(r.id, r.amount);
    g_dirty = true;
    const FoodItem* item = FoodById(r.id);
    std::snprintf(msg, sizeof msg, kMsgStoredFmt, r.amount, item ? item->name.c_str() : "items", pack::Total(), pack::Slots());
    AddToast(msg);
    LOG("pack: %s (bag stack %d -> %s)", msg, r.stackBefore, Num(r.stackAfter).c_str());
}

void OnTakenOut(const inventory::Result& r) {
    const FoodItem* item = FoodById(r.id);
    const char* what = item ? item->name.c_str() : "the item";
    char msg[160];
    if (r.kind != inventory::Result::Added) {
        pack::Add(r.id, 1);  // back into the pack
        LOG("pack: moving %016llX to the bag failed: %s", r.id, r.error.c_str());
        std::snprintf(msg, sizeof msg, kMsgFailedFmt, "move it", r.error.c_str());
        AddToast(msg);
        return;
    }
    std::snprintf(msg, sizeof msg, kMsgTakenOutFmt, what, Num(r.itemCount).c_str());
    AddToast(msg);
    LOG("pack: %s", msg);
}

// ---- Hunting: leather arriving in the bag outside menus = an animal was looted -> add meat ----

void ForgetLeather() {
    g_leatherKnown = -1;
    g_moneyKnown = -1;
    ++g_leatherGen;
}

void OnLeatherCount(const inventory::Result& r) {
    if (g_leatherAskGen != g_leatherGen) return;  // counted before a menu / load: not comparable
    if (r.kind != inventory::Result::Counted) {
        if (!g_huntFailLogged) LOG("hunting: couldn't count leather: %s", r.error.c_str());
        g_huntFailLogged = true;
        return;
    }
    const int now = r.itemCount;
    if (g_leatherKnown < 0) {
        static bool reported = false;
        if (!reported) LOG("hunting: watching leather in the bag (you carry %d)", now);
        reported = true;
        g_leatherKnown = now;
        g_moneyKnown = r.itemCount2;
        return;
    }
    const int gain = now - g_leatherKnown;
    const int moneyGain = r.itemCount2 >= 0 && g_moneyKnown >= 0 ? r.itemCount2 - g_moneyKnown : 0;
    g_leatherKnown = now;
    g_moneyKnown = r.itemCount2;
    if (gain <= 0) return;
    if (g_cfg.huntSkipWithMoney && moneyGain > 0) {
        LOG("hunting: +%d leather came with +%d drachmae (now %d): a chest or container, no meat", gain, moneyGain, now);
        return;
    }
    if (gain > g_cfg.huntMaxLeather) {
        LOG("hunting: +%d leather at once (now %d): more than MaxLeather=%d, a reward rather than a kill: no meat", gain, now,
            g_cfg.huntMaxLeather);
        return;
    }
    int meat = static_cast<int>(std::ceil(static_cast<float>(gain) / g_cfg.huntLeatherPerMeat));
    meat = std::clamp(meat, 1, g_cfg.huntMaxMeat);
    g_meatOwed += meat;
    LOG("hunting: +%d leather (now %d) -> %d meat", gain, now, meat);
}

void OnMeatAdded(const inventory::Result& r) {
    const int amount = g_meatGiving;
    g_meatGiving = 0;
    if (r.kind != inventory::Result::Added) {
        LOG("hunting: adding %d meat failed: %s", amount, r.error.c_str());
        return;
    }
    const FoodItem* f = FoodById(g_cfg.huntMeatId);
    char msg[128];
    std::snprintf(msg, sizeof msg, kMsgMeatFmt, amount, f ? f->name.c_str() : "meat");
    AddToast(msg);
    LOG("hunting: %s (you carry %d)", msg, r.itemCount);
}

// Checks the bag's leather now and then during play; any menu, shop or loading screen forgets the count
// (dismantling, crafting and buying change leather there), so only leather picked up in the world counts.
void UpdateHunting(float dt) {
    if (!g_cfg.hunting || !g_active || !inventory::Available()) return;
    const bool calm = g_metersRunning && !HiddenByMenu() && !g_inShop && !g_loading && g_menusOpen == 0 && g_pausePages == 0;
    if (!calm) {
        if (g_leatherKnown >= 0 || g_leatherAskGen == g_leatherGen) ForgetLeather();
        g_sinceLeatherCheck = 0.0f;
        return;
    }
    if (inventory::Busy()) return;
    if (g_meatOwed > 0) {
        const int n = g_meatOwed;
        if (inventory::StartAdd(g_cfg.huntMeatId, n, g_cfg.huntPopup, kTagHuntMeat)) {
            g_meatGiving = n;
            g_meatOwed = 0;
        }
        return;
    }
    if ((g_sinceLeatherCheck += dt) < g_cfg.huntCheckSeconds) return;
    g_sinceLeatherCheck = 0.0f;
    g_leatherAskGen = g_leatherGen;
    inventory::StartCount(g_cfg.huntLeatherId, kTagLeatherCount,
                          g_cfg.huntSkipWithMoney ? g_cfg.shopCurrencyId : 0);
}

// ---- Spoilage: every [Spoilage] food carried loses a share now and then (rotting ones become Rotten Meat) ----

void OnSpoilResult(const inventory::Result& r) {
    if (g_spoilRule < 0 || g_spoilRule >= static_cast<int>(g_cfg.spoils.size())) {
        g_spoilStep = 0;
        return;
    }
    const SpoilRule& rule = g_cfg.spoils[g_spoilRule];
    char msg[128];
    if (r.tag == kTagSpoilCount) {
        if (r.kind != inventory::Result::Counted || r.itemCount < 1) {
            g_spoilStep = 0;
            return;
        }
        g_spoilAmount = std::max(1, static_cast<int>(std::floor(r.itemCount * g_cfg.spoilShare)));
        g_spoilStep = 2;
        LOG("spoilage: %s: %d carried, %d spoil", rule.name.c_str(), r.itemCount, g_spoilAmount);
    } else if (r.tag == kTagSpoilRemove) {
        if (r.kind != inventory::Result::Removed) {
            LOG("spoilage: removing %s failed (%s)", rule.name.c_str(), r.error.c_str());
            g_spoilStep = 0;
            return;
        }
        g_spoilAmount = r.amount;
        const bool rot = rule.rots && g_cfg.spoilRotsIntoId && g_cfg.spoilRotsIntoId != rule.id;
        if (rot) std::snprintf(msg, sizeof msg, kMsgRottedFmt, r.amount, rule.name.c_str(), g_cfg.spoilRotsInto.c_str());
        else std::snprintf(msg, sizeof msg, kMsgSpoiledFmt, r.amount, rule.name.c_str());
        AddToast(msg);
        LOG("spoilage: %s", msg);
        g_spoilStep = rot ? 4 : 0;
    } else {
        if (r.kind != inventory::Result::Added) LOG("spoilage: adding %s failed (%s)", g_cfg.spoilRotsInto.c_str(), r.error.c_str());
        g_spoilStep = 0;
    }
}

// Runs the spoilage clock (play time only) and, during calm play, one job step at a time.
// ---- Torches: the torch pulled out with T is a Torch item from the bag (src/torches.cpp) ----

void UpdateTorches() {
    const bool quiet = g_active && !g_loading;
    const bool calm = quiet && !HiddenByMenu() && !g_inShop && g_menusOpen == 0 && g_pausePages == 0;
    torches::Frame(player::Character(), quiet, calm);
    if (const char* m = torches::TakeMessage()) AddToast(m);
}

void UpdateSpoilage(float dt) {
    if (!g_cfg.spoilage || !g_active || g_cfg.spoils.empty() || !inventory::Available()) return;
    if (g_spoilTimer.size() != g_cfg.spoils.size()) g_spoilTimer.assign(g_cfg.spoils.size(), 0.0f);
    if (g_metersRunning)
        for (float& t : g_spoilTimer) t += dt;
    const bool calm = g_metersRunning && !HiddenByMenu() && !g_inShop && !g_loading && g_menusOpen == 0 && g_pausePages == 0;
    if (!calm || inventory::Busy()) return;
    if (g_spoilStep == 0) {
        for (size_t i = 0; i < g_cfg.spoils.size(); ++i) {
            if (g_spoilTimer[i] < g_cfg.spoils[i].minutes * 60.0f) continue;
            if (!inventory::StartCount(g_cfg.spoils[i].id, kTagSpoilCount)) return;
            g_spoilTimer[i] = 0.0f;
            g_spoilRule = static_cast<int>(i);
            g_spoilStep = 1;
            g_dirty = true;
            return;
        }
    } else if (g_spoilStep == 2) {
        if (inventory::StartRemoveUpTo({g_cfg.spoils[g_spoilRule].id}, g_spoilAmount, kTagSpoilRemove)) g_spoilStep = 3;
    } else if (g_spoilStep == 4) {
        if (inventory::StartAdd(g_cfg.spoilRotsIntoId, g_spoilAmount, g_cfg.shopPopup, kTagSpoilAdd)) g_spoilStep = 5;
    }
}

void OnConsumed(const inventory::Result& r) {
    if (r.tag == kFood || r.tag == kDrink) g_biteInFlight = false;
    if (torches::OnResult(r)) return;
    switch (r.tag) {
        case kTagBuyMeal:
        case kTagBuyDrink: OnBought(r); return;
        case kTagRefill:
        case kTagPackBuyFood:
        case kTagPackBuyDrink: OnPaid(r); return;
        case kTagStore: OnStored(r); return;
        case kTagTakeOut: OnTakenOut(r); return;
        case kTagLeatherCount: OnLeatherCount(r); return;
        case kTagHuntMeat: OnMeatAdded(r); return;
        case kTagSpoilCount:
        case kTagSpoilRemove:
        case kTagSpoilAdd: OnSpoilResult(r); return;
        default: break;
    }
    // Safety check for buying: one item from a stack of 2+ must leave exactly one fewer in that stack.
    if (r.kind == inventory::Result::Removed && r.stackBefore >= 2 && r.stackAfter >= 0) {
        if (r.stackAfter == r.stackBefore - 1 && !g_partialOk && !FileExists(PartialBadPath())) {
            g_partialOk = true;
            TouchFile(PartialOkPath(), "removing one item from a stack of 2+ took exactly one\n");
            LOG("shop: removing one item from a stack works (%d -> %d); buying in shops unlocked", r.stackBefore, r.stackAfter);
            AddToast(kMsgShopUnlocked);
        } else if (r.stackAfter < r.stackBefore - 1) {
            TouchFile(PartialBadPath(), "eating one item removed more than one\n");
            LOG("shop: ALERT: eating one item took the stack %d -> %d; buying stays off", r.stackBefore, r.stackAfter);
        }
    }
    const bool drink = r.tag == kDrink;
    char msg[160];
    if (r.kind == inventory::Result::NoneCarried) {
        AddToast(drink ? kMsgNoDrink : kMsgNoFood);
        return;
    }
    if (r.kind == inventory::Result::Failed) {
        LOG("eat: failed: %s", r.error.c_str());
        std::snprintf(msg, sizeof msg, kMsgFailedFmt, drink ? "drink" : "eat", r.error.c_str());
        AddToast(msg);
        return;
    }
    const FoodItem* item = FoodById(r.id);
    if (!item) return;
    // The pressed key's meter is named first: "Drank Honey Bottle: Drink +20, Food +8, 2 left".
    const std::string gains = ApplyFood(*item, drink);
    char left[24] = "";
    if (r.left >= 0) std::snprintf(left, sizeof left, ", %d left", r.left);
    std::snprintf(msg, sizeof msg, "%s %s: %s%s", drink ? kVerbDrink : kVerbEat, item->name.c_str(), gains.c_str(), left);
    AddToast(msg);
    LOG("eat: %s (food %.1f, drink %.1f)", msg, g_meters[kFood].value, g_meters[kDrink].value);
}

// The player died: the game reloads the latest save from memory, so restore that save's meters.
void OnPlayerDeath() {
    g_meditating = false;
    g_travelPending = false;
    if (g_starvedToZeroAt) LOG("effects: starvation defeated the player");
    g_starvedToZeroAt = 0;
    if (!g_perSave || !g_cfg.restoreOnDeath || !g_lastSlot) return;
    ResetToStart();
    int n = ReadState(SlotPath(g_lastSlot));
    LOG("death: restored the meters of save %u, the latest one (%s: food %.1f, drink %.1f, energy %.1f)", g_lastSlot,
        n ? "stored values" : "none stored, full", g_meters[kFood].value, g_meters[kDrink].value, g_meters[kEnergy].value);
    char msg[96];
    std::snprintf(msg, sizeof msg, kMsgDeathRestoreFmt, g_lastSlot);
    if (g_cfg.saveToasts) AddToast(msg);
}

void KeepAfterMeditation(int m, float before);

void OnGameEvent(const gameevents::Event& e) {
    static int logged[gameevents::kKindCount] = {};
    if (logged[e.kind] < kMaxLogPerEvent && ++logged[e.kind]) {
        char during[64] = "";
        if (g_loading) std::snprintf(during, sizeof during, " (%.1f s into a loading screen)", (e.tick - g_loadingSince) / 1000.0);
        LOG("event: %s (created by code at exe+0x%llX)%s%s%s", gameevents::Name(e.kind), static_cast<unsigned long long>(e.caller),
            during, g_active ? "" : " (no save loaded; ignored)", logged[e.kind] == kMaxLogPerEvent ? " [last log line for this event]" : "");
    }
    // Loading screens count even before a save is active: the first one starts before the load is seen.
    if (e.kind == gameevents::LoadingStarted || e.kind == gameevents::LoadingEnded) {
        g_loading = e.kind == gameevents::LoadingStarted;
        if (g_loading) {
            torches::Reset("loading screen");
            FinishTravelNow();
            // No menu survives a loading screen (fast travel from the map may send fewer "closed" than "opened").
            if (g_menusOpen || g_pausePages) LOG("loading screen: %d menu(s) and %d Esc page(s) still counted; cleared", g_menusOpen, g_pausePages);
            g_menusOpen = 0;
            g_pausePages = 0;
            g_loadingSince = e.tick;
            g_walkHave = false;
            g_walked = 0.0f;
            g_controlsBackAt = 0;
            g_haveTravelFrom = (g_cfg.playerLog || g_cfg.travel) && player::Position(g_travelFrom);
            g_travelChar = player::Character();
            if (g_cfg.playerLog) player::LogState("loading screen started");
        }
        LOG("loading screen %s (food %.1f, drink %.1f, energy %.1f)", g_loading ? "started: meters paused, bars hidden" : "ended",
            g_meters[kFood].value, g_meters[kDrink].value, g_meters[kEnergy].value);
        return;
    }
    // The game hands control back (the HUD follows a moment later): the bars return LoadingEndDelay after this.
    if (e.kind == gameevents::WorldTransitionEnd) {
        if (g_loading && !g_controlsBackAt) g_controlsBackAt = e.tick;
        return;
    }
    if (!g_active) return;
    switch (e.kind) {
        case gameevents::MainMenuEntered:
        case gameevents::MenuEnter:
            if (g_menusOpen < kMaxMenusOpen && ++g_menusOpen == 1)
                LOG("meters paused (menu open; food %.1f, drink %.1f, energy %.1f)", g_meters[kFood].value,
                    g_meters[kDrink].value, g_meters[kEnergy].value);
            return;
        case gameevents::MainMenuExited:
        case gameevents::MenuExit:
            if (g_menusOpen > 0 && --g_menusOpen == 0)
                LOG("meters running (menus closed; food %.1f, drink %.1f, energy %.1f)", g_meters[kFood].value,
                    g_meters[kDrink].value, g_meters[kEnergy].value);
            return;
        case gameevents::EscPageOpened:
            if (g_pausePages < kMaxMenusOpen && ++g_pausePages == 1)
                LOG("meters paused (Esc menu open; food %.1f, drink %.1f, energy %.1f)", g_meters[kFood].value,
                    g_meters[kDrink].value, g_meters[kEnergy].value);
            return;
        case gameevents::EscPageClosed:
            if (g_pausePages > 0 && --g_pausePages == 0)
                LOG("meters running (Esc menu closed; food %.1f, drink %.1f, energy %.1f)", g_meters[kFood].value,
                    g_meters[kDrink].value, g_meters[kEnergy].value);
            return;
        case gameevents::ShopEnter:
            g_inShop = true;
            g_shopPage = false;
            g_shopPicture = false;
            LOG("meters paused (shop open; stock: %.1f food, %.1f drink)", g_stock[kFood], g_stock[kDrink]);
            return;
        case gameevents::ShopExit:
            g_inShop = false;
            LOG("meters running (shop closed)");
            return;
        case gameevents::ReturnToTitle:
            g_pausePages = 0;
            g_inShop = false;
            if (g_perSave) {
                g_active = false;
                g_menusOpen = 0;
                g_meditating = false;
                LOG("return to title: meters hidden and stopped until a save is loaded (F7 shows them again)");
            }
            return;
        default:
            break;
    }
    if (e.kind == gameevents::PlayerDeath) {
        g_lastDefeat = GetTickCount64();
        OnPlayerDeath();
        return;
    }
    if (e.kind != gameevents::MeditationStart && e.kind != gameevents::MeditationEnd) return;
    if (!(g_cfg.meditation && g_cfg.needs) && !g_meditating) return;  // switched off ([Meditation] or [Drain] Enabled)
    if (e.kind == gameevents::MeditationStart) {
        if (!g_meditating) {
            g_medLive[0] = g_medLive[1] = g_medLive[2] = 0.0f;
            g_medLiveSec = 0.0f;
            g_medBonusGiven = 0.0f;
        }
        g_meditating = true;
        g_medStartTick = e.tick;
        return;
    }
    if (!g_meditating) {
        LOG("meditation: end without a start; ignored");
        return;
    }
    g_meditating = false;
    const float sec = static_cast<float>(e.tick - g_medStartTick) / 1000.0f;
    if (sec < g_cfg.medMinSeconds) {
        for (int m = 0; m < 3; ++m) {  // undo what was applied live
            g_meters[m].value -= g_medLive[m];
            Clamp(g_meters[m]);
        }
        LOG("meditation: only %.1f s; ignored (MinSeconds=%.1f)", sec, g_cfg.medMinSeconds);
        return;
    }
    // Most of it was applied while meditating (MeditationLive); settle the rest, and whatever of the one-off Energy
    // a short meditation hadn't given yet.
    const float counted = sec < g_cfg.medMaxSeconds ? sec : g_cfg.medMaxSeconds;
    const float rest = counted > g_medLiveSec ? counted - g_medLiveSec : 0.0f;
    const float before[3] = {g_meters[kFood].value, g_meters[kDrink].value, g_meters[kEnergy].value};
    const float bonusLeft = g_cfg.medEnergyPerMeditation > g_medBonusGiven ? g_cfg.medEnergyPerMeditation - g_medBonusGiven : 0.0f;
    g_meters[kEnergy].value += bonusLeft + g_cfg.medEnergyPerSecond * rest;
    g_meters[kFood].value -= g_cfg.medFoodPerSecond * rest;
    g_meters[kDrink].value -= g_cfg.medDrinkPerSecond * rest;
    for (Meter& m : g_meters) Clamp(m);
    KeepAfterMeditation(kFood, before[kFood]);
    KeepAfterMeditation(kDrink, before[kDrink]);
    for (int m = 0; m < 3; ++m) g_medLive[m] += g_meters[m].value - before[m];
    const float gain = g_medLive[kEnergy], food = g_medLive[kFood], drink = g_medLive[kDrink];
    g_dirty = true;
    if (g_cfg.shopRestockMeditation) RestockShops("meditation");
    char msg[128];
    std::snprintf(msg, sizeof msg, kMsgMeditatedFmt, gain, food, drink);
    AddToast(msg);
    LOG("meditation: %.1f s -> Energy %+.1f, Food %+.1f, Drink %+.1f (now %.1f / %.1f / %.1f)", sec, gain, food, drink,
        g_meters[kEnergy].value, g_meters[kFood].value, g_meters[kDrink].value);
}

// Meditating never takes Food / Drink below [Meditation] KeepFood / KeepDrink (nor lower if already below).
void KeepAfterMeditation(int m, float before) {
    if (m == kEnergy) return;
    const float keep = m == kFood ? g_cfg.medKeepFood : g_cfg.medKeepDrink;
    const float floor = before < keep ? before : keep;
    if (g_meters[m].value < floor) g_meters[m].value = floor;
}

// While meditating, time passes: Energy rises and Food / Drink fall second by second (up to MaxSeconds).
void MeditationLive(float dt) {
    if (!g_meditating || !g_active || !g_cfg.needs || g_medLiveSec >= g_cfg.medMaxSeconds) return;
    const float left = g_cfg.medMaxSeconds - g_medLiveSec;
    const float s = dt < left ? dt : left;
    g_medLiveSec += s;
    // The one-off Energy too, spread over BonusSeconds (0 = all of it at the end).
    float bonus = 0.0f;
    if (g_cfg.medBonusSeconds > 0.0f && g_medBonusGiven < g_cfg.medEnergyPerMeditation) {
        bonus = g_cfg.medEnergyPerMeditation / g_cfg.medBonusSeconds * s;
        if (bonus > g_cfg.medEnergyPerMeditation - g_medBonusGiven) bonus = g_cfg.medEnergyPerMeditation - g_medBonusGiven;
        g_medBonusGiven += bonus;
    }
    const float rate[3] = {-g_cfg.medFoodPerSecond, -g_cfg.medDrinkPerSecond, g_cfg.medEnergyPerSecond};
    for (int m = 0; m < 3; ++m) {
        const float before = g_meters[m].value;
        g_meters[m].value += rate[m] * s + (m == kEnergy ? bonus : 0.0f);
        Clamp(g_meters[m]);
        KeepAfterMeditation(m, before);
        g_medLive[m] += g_meters[m].value - before;
    }
}

// The level of a meter: fine, low (below [Effects] LowAt) or empty.
Hunger LevelOf(float value) {
    if (!EffectsOn()) return kFed;
    return value <= 0.0f ? kStarving : value < g_cfg.effLowAt ? kHungry : kFed;
}

// Drink -> how much adrenaline you gain.
void UpdateThirst() {
    const Hunger t = LevelOf(g_meters[kDrink].value);
    const float factor = t == kStarving ? g_cfg.effAdrenalineWhenParched : t == kHungry ? g_cfg.effAdrenalineWhenThirsty : 1.0f;
    effects::SetAdrenalineFactor(factor);
    if (t == g_thirst) return;
    LOG("effects: %s (drink %.1f) -> adrenaline gains x%.2f", t == kStarving ? "parched" : t == kHungry ? "thirsty" : "not thirsty",
        g_meters[kDrink].value, factor);
    if (g_active && g_cfg.needs) {
        char msg[96];
        if (t == kFed) std::snprintf(msg, sizeof msg, "%s", kMsgQuenched);
        else if (factor <= 0.0f) std::snprintf(msg, sizeof msg, "%s", kMsgParchedNone);
        else std::snprintf(msg, sizeof msg, t == kStarving ? kMsgParchedFmt : kMsgThirstyFmt, factor * 100.0f);
        AddToast(msg);
    }
    g_thirst = t;
}

// Empty Food: health drains slowly (never below the floor) and doesn't recover until you eat.
// Food and health. Fed: normal healing. Hungry (Food below LowAt): healing slowed or stopped
// ([Effects] HealingWhenHungry). Empty: no healing, and health drains ([Effects] StarvingHealthLoss) down to
// StarvingHealthFloor; at 0 the game is left to treat it as a defeat.
void UpdateHungerHealth(float dt) {
    static float owed = 0.0f, sinceHurt = 0.0f, sinceReport = 0.0f;
    static int shownTier = 0;  // 0 fed, 1 hungry, 2 starving: for the one-time messages
    static int zeroTimes = 0;  // times health reached 0 in this starving spell (message once, log a few)
    const float food = g_meters[kFood].value;
    const bool on = EffectsOn() && !g_loading;
    const bool starving = on && food <= 0.0f;
    const bool hungry = on && !starving && food < g_cfg.effLowAt;
    const bool justDefeated = g_lastDefeat && GetTickCount64() - g_lastDefeat < kDefeatHealGraceMs;
    float factor = 1.0f;
    if (starving) factor = g_cfg.effNoHealingWhenStarving ? 0.0f : g_cfg.effHealingWhenHungry;
    else if (hungry) factor = g_cfg.effHealingWhenHungry;
    if (justDefeated) factor = 1.0f;
    player::SetHealingFactor(factor);

    const int tier = starving ? 2 : hungry ? 1 : 0;
    if (tier != shownTier && player::HealthAvailable()) {
        if (tier == 1 && shownTier == 0 && g_cfg.effHealingWhenHungry < 1.0f)
            AddToast(g_cfg.effHealingWhenHungry <= 0.0f ? kMsgHungryNoHealing : kMsgHungryHealing);
        if (tier == 2 && g_cfg.effStarvingHealthLoss > 0.0f) AddToast(kMsgStarvingHealth);
        shownTier = tier;
    }

    // Health 0 from starving: a defeat, sent through the game's own next health change; directly if none comes.
    if (g_starvedToZeroAt) {
        const ULONGLONG since = GetTickCount64() - g_starvedToZeroAt;
        if (player::KillPending() && since > kKillFallbackMs) {
            player::KillNow();
            LOG("effects: no game health change %llu ms after starving to 0; defeat sent directly", kKillFallbackMs);
        } else if (since > kStarveDeathWaitMs) {
            g_starvedToZeroAt = 0;
            player::SetHealthTo(1);
            if (zeroTimes <= 3) LOG("effects: no defeat %llu ms after starving to 0 health; health set to 1", kStarveDeathWaitMs);
        }
    }

    int cur = 0, max = 0;
    const bool known = player::CurrentHealth(cur, max);
    if ((sinceReport += dt) >= kStarveReportSec) {
        sinceReport = 0.0f;
        const player::HealthStats h = player::TakeHealthStats();
        if (starving || hungry || h.cut)
            LOG("effects: %s (food %.1f): health %s%d/%d; healed %d time(s) (+%d), %d heal(s) cut (-%d)",
                starving ? "starving" : hungry ? "hungry" : "fed", food, known ? "" : "unknown ", cur, max, h.rose, h.roseHp,
                h.cut, h.cutHp);
    }
    if (!starving) {
        owed = 0.0f;
        zeroTimes = 0;
        return;
    }
    if (g_metersRunning && known && !g_starvedToZeroAt) {
        owed += dt * g_cfg.effStarvingHealthLoss / 100.0f * static_cast<float>(max) / 60.0f;
        if ((sinceHurt += dt) >= kHurtEverySec && owed >= 1.0f) {
            const int amount = static_cast<int>(owed);
            owed -= static_cast<float>(amount);
            sinceHurt = 0.0f;
            const int now = player::Hurt(amount, static_cast<int>(g_cfg.effStarvingHealthFloor / 100.0f * static_cast<float>(max)));
            if (now == 0) {
                g_starvedToZeroAt = GetTickCount64();
                player::RequestKill();
                if (zeroTimes == 0) AddToast(kMsgStarvedOut);
                if (zeroTimes++ < 3) LOG("effects: starving took health to 0; waiting for the game's defeat");
            }
        }
    }
}

// Low meters -> effects on the player. Called every frame; only changes things when the state changes.
void UpdateEffects() {
    UpdateThirst();
    const float food = g_meters[kFood].value;
    Hunger h = kFed;
    if (EffectsOn()) h = food <= 0.0f ? kStarving : food < g_cfg.effLowAt ? kHungry : kFed;
    const float damage = h == kStarving ? g_cfg.effDamageWhenStarving : h == kHungry ? g_cfg.effDamageWhenHungry : 1.0f;
    effects::SetDamageFactor(damage);
    if (h == g_hunger) return;
    LOG("effects: %s (food %.1f) -> damage x%.2f", h == kStarving ? "starving" : h == kHungry ? "hungry" : "fed", food, damage);
    if (g_active && g_cfg.needs) {
        char msg[96];
        if (h == kFed) std::snprintf(msg, sizeof msg, "%s", kMsgFed);
        else std::snprintf(msg, sizeof msg, h == kStarving ? kMsgStarvingFmt : kMsgHungryFmt, damage * 100.0f);
        AddToast(msg);
    }
    g_hunger = h;
}

// Dialogues: the game's own "is the player in a dialogue?" (its AI's state 0x4C; kit gamestates), asked once a
// frame on the render thread. -1 = can't be asked (other game version, no character): the bars stay.
int g_talking = 0;
int g_talks = 0;          // dialogues seen this session (for the log)
float g_talkSince = 0.0f;  // g_clock when the current one started

void UpdateDialogue() {
    const int now = g_cfg.hudHideInDialogues ? gamestates::InDialogue(player::Character()) : -1;
    const bool was = g_talking == 1, is = now == 1;
    if (is && !was) {
        g_talkSince = g_clock;
        LOG("hud: a dialogue started (the game's state 0x4C; %d so far): the bars are hidden", ++g_talks);
    } else if (was && !is) {
        LOG("hud: the dialogue is over after %.1f s: the bars are back", g_clock - g_talkSince);
    }
    g_talking = now;
}
// The bars, the waterskin, the status lines and the messages stay off screen in dialogues (HideInDialogues); messages
// wait until it is over.
bool HiddenInDialogue() { return g_talking == 1 && g_cfg.hudHideInDialogues; }

// The bars and the pack stay off screen while a game menu or the Esc menu is open (and in shops, if set).
bool HiddenByMenu() {
    if (g_loading && g_cfg.hudHideWhileLoading) return true;
    if (!g_cfg.hudHideInMenus) return false;
    return g_menusOpen > 0 || g_pausePages > 0 || (g_inShop && g_cfg.hudHideInShops);
}

// Energy: tired (below TiredAt) = slower; exhausted (empty) = slower and chosen keys (attack, bow, knock out,
// assassinate) don't reach the game. Keys are only held back during play, never in menus or loading screens.
void UpdateEnergyEffects(float dt) {
    static int shown = 0;  // 0 rested, 1 tired, 2 exhausted
    static float sinceReport = 0.0f;
    const float energy = g_meters[kEnergy].value;
    const bool on = EffectsOn() && !g_loading;
    const int tier = !on ? 0 : energy <= 0.0f ? 2 : energy < g_cfg.effTiredAt ? 1 : 0;
    player::SetSpeed(tier == 2 ? g_cfg.effSpeedWhenExhausted : tier == 1 ? g_cfg.effSpeedWhenTired : 1.0f);
    std::vector<int> keys;
    // Never in a menu (a click there is for the menu), whatever the HUD settings say.
    const bool inMenu = g_menusOpen > 0 || g_pausePages > 0 || g_inShop || ModMenu_IsOpenNow();
    if (on && !inMenu) {
        if (tier >= 1) keys = g_cfg.effTiredBlockKeys;
        if (tier == 2) keys.insert(keys.end(), g_cfg.effExhaustedBlockKeys.begin(), g_cfg.effExhaustedBlockKeys.end());
    }
    if (g_shopHover) keys.push_back(VK_LBUTTON);  // a click on our shop tile isn't also a click in the game
    input::SetBlocked(keys);
    if (tier != shown) {
        LOG("effects: %s (energy %.1f) -> speed x%.2f, %d key(s) held back", tier == 2 ? "exhausted" : tier == 1 ? "tired" : "rested",
            energy, tier == 2 ? g_cfg.effSpeedWhenExhausted : tier == 1 ? g_cfg.effSpeedWhenTired : 1.0f, static_cast<int>(keys.size()));
        if (on) AddToast(tier == 2 ? kMsgExhausted : tier == 1 ? kMsgTired : kMsgRested);
        shown = tier;
    }
    g_energyTier = tier;
    if ((sinceReport += dt) >= kStarveReportSec) {
        sinceReport = 0.0f;
        const input::Stats st = input::TakeStats();
        static bool reportedInput = false;
        if (!reportedInput && (st.keyboard || st.mouse)) {
            reportedInput = true;
            LOG("input: the game reads raw input (%d keyboard, %d mouse events in %.0f s)", st.keyboard, st.mouse, kStarveReportSec);
        }
        if (st.blocked) LOG("effects: %d key/button press(es) held back from the game (energy %.1f)", st.blocked, energy);
    }
}

// The merchants' stock is full again (a long fast travel, meditating). A message only if something was missing.
void RestockShops(const char* why) {
    const bool wasShort = g_stock[kFood] < StockMax(kFood) || g_stock[kDrink] < StockMax(kDrink);
    g_stock[kFood] = static_cast<float>(StockMax(kFood));
    g_stock[kDrink] = static_cast<float>(StockMax(kDrink));
    g_dirty = true;
    if (!wasShort) return;
    LOG("shop: merchants restocked after %s (%d food, %d drink)", why, StockMax(kFood), StockMax(kDrink));
    if (g_cfg.shop) AddToast(kMsgRestocked);
}

// The lasting status lines: one per penalty now active, built from the current settings.
struct StatusLine {
    int meter;
    std::string text;
};
std::vector<StatusLine> StatusLines() {
    std::vector<StatusLine> out;
    if (!EffectsOn()) return out;
    char buf[64];
    // The first effect follows a colon, the others a comma.
    auto join = [](std::string& s, const std::string& part) { s += s.find(':') == std::string::npos ? ": " + part : ", " + part; };
    if (g_hunger != kFed) {
        const bool starving = g_hunger == kStarving;
        std::string s = starving ? kStatusStarving : kStatusHungry;
        if (starving && g_cfg.effStarvingHealthLoss > 0.0f) join(s, kStatusLosingHealth);
        const float heal = starving && g_cfg.effNoHealingWhenStarving ? 0.0f : g_cfg.effHealingWhenHungry;
        if (heal < 1.0f) join(s, heal <= 0.0f ? kStatusNoHealing : kStatusSlowHealing);
        const float dmg = starving ? g_cfg.effDamageWhenStarving : g_cfg.effDamageWhenHungry;
        if (dmg < 1.0f) std::snprintf(buf, sizeof buf, kStatusDamageFmt, (1.0f - dmg) * 100.0f), join(s, buf);
        out.push_back({kFood, s});
    }
    if (g_thirst != kFed) {
        const bool parched = g_thirst == kStarving;
        std::string s = parched ? kStatusParched : kStatusThirsty;
        const float a = parched ? g_cfg.effAdrenalineWhenParched : g_cfg.effAdrenalineWhenThirsty;
        if (a <= 0.0f) join(s, kStatusNoAdrenaline);
        else if (a < 1.0f) join(s, kStatusSlowAdrenaline);
        out.push_back({kDrink, s});
    }
    if (g_energyTier > 0) {
        const bool exhausted = g_energyTier == 2;
        std::string s = exhausted ? kStatusExhausted : kStatusTired;
        const float speed = exhausted ? g_cfg.effSpeedWhenExhausted : g_cfg.effSpeedWhenTired;
        if (speed < 1.0f) std::snprintf(buf, sizeof buf, kStatusSlowerFmt, speed * 100.0f), join(s, buf);
        const auto has = [](const std::vector<int>& v, int vk) { return std::find(v.begin(), v.end(), vk) != v.end(); };
        if (has(g_cfg.effTiredBlockKeys, VK_SHIFT) || (exhausted && has(g_cfg.effExhaustedBlockKeys, VK_SHIFT))) join(s, kStatusNoSprint);
        if (exhausted && has(g_cfg.effExhaustedBlockKeys, VK_LBUTTON)) join(s, kStatusCantFight);
        out.push_back({kEnergy, s});
    }
    return out;
}

// A waiting fast-travel cost: after the HUD is back and a short pause, the bars go down over a moment.
void UpdateTravelDrain(float dt) {
    if (!g_travelPending || !g_active || g_loading || HiddenByMenu()) return;
    if (g_travelWait > 0.0f) {
        if ((g_travelWait -= dt) <= 0.0f) AddToast(g_travelMsg);
        return;
    }
    const float share = g_cfg.travelDrainSeconds > 0.0f ? dt / g_cfg.travelDrainSeconds : 1.0f;
    bool done = true;
    for (int m = 0; m < 3; ++m) {
        float step = g_travelTotal[m] * share;
        if (step > g_travelLeft[m]) step = g_travelLeft[m];
        g_meters[m].value -= step;
        Clamp(g_meters[m]);
        g_travelLeft[m] -= step;
        if (g_travelLeft[m] > 0.001f) done = false;
    }
    if (!done) return;
    g_travelPending = false;
    g_dirty = true;
    LOG("travel: cost taken (now food %.1f, drink %.1f, energy %.1f)", g_meters[kFood].value, g_meters[kDrink].value,
        g_meters[kEnergy].value);
    // The arrival autosave was written before the cost: store it with that save too.
    if (g_perSave && g_lastSlot) WriteState(SlotPath(g_lastSlot));
}

// Small line-art icons left of the bars, drawn (no image files), centred on `c`, `s` pixels tall.
enum Icon { kIconLoaf, kIconJar, kIconMoon, kIconSkin, kIconCoin };

void IconShape(ImDrawList* dl, Icon icon, ImVec2 c, float s, ImU32 col, ImU32 cut) {
    switch (icon) {
        case kIconLoaf: {  // a domed loaf with three scores
            const ImVec2 a(c.x - 0.50f * s, c.y - 0.30f * s), b(c.x + 0.50f * s, c.y + 0.28f * s);
            dl->AddRectFilled(a, b, col, 0.32f * s, ImDrawFlags_RoundCornersTop);
            const float t = s * 0.08f > 1.0f ? s * 0.08f : 1.0f;
            for (int i = -1; i <= 1; ++i) {
                const float x = c.x + i * 0.27f * s;
                dl->AddLine(ImVec2(x - 0.08f * s, c.y + 0.02f * s), ImVec2(x + 0.08f * s, c.y - 0.20f * s), cut, t);
            }
            break;
        }
        case kIconJar: {  // an amphora: lip, neck, body, two handles
            const float t = s * 0.09f > 1.0f ? s * 0.09f : 1.0f;
            dl->AddRectFilled(ImVec2(c.x - 0.20f * s, c.y - 0.50f * s), ImVec2(c.x + 0.20f * s, c.y - 0.41f * s), col);
            dl->AddRectFilled(ImVec2(c.x - 0.11f * s, c.y - 0.44f * s), ImVec2(c.x + 0.11f * s, c.y - 0.18f * s), col);
            dl->AddEllipseFilled(ImVec2(c.x, c.y + 0.10f * s), ImVec2(0.30f * s, 0.36f * s), col);
            for (int side = -1; side <= 1; side += 2) {
                const ImVec2 pts[3] = {ImVec2(c.x + side * 0.10f * s, c.y - 0.36f * s), ImVec2(c.x + side * 0.34f * s, c.y - 0.34f * s),
                                       ImVec2(c.x + side * 0.27f * s, c.y - 0.08f * s)};
                dl->AddPolyline(pts, 3, col, ImDrawFlags_None, t);
            }
            break;
        }
        case kIconSkin: {  // a waterskin: a round bag, a short neck and a carrying strap
            const float t = s * 0.08f > 1.0f ? s * 0.08f : 1.0f;
            dl->AddEllipseFilled(ImVec2(c.x, c.y + 0.14f * s), ImVec2(0.36f * s, 0.32f * s), col);
            dl->AddRectFilled(ImVec2(c.x - 0.09f * s, c.y - 0.30f * s), ImVec2(c.x + 0.09f * s, c.y - 0.10f * s), col);
            dl->AddRectFilled(ImVec2(c.x - 0.13f * s, c.y - 0.36f * s), ImVec2(c.x + 0.13f * s, c.y - 0.29f * s), col);
            dl->PathArcTo(ImVec2(c.x, c.y + 0.05f * s), 0.48f * s, 3.14159265f * 1.08f, 3.14159265f * 1.92f, 16);
            dl->PathStroke(col, ImDrawFlags_None, t);
            break;
        }
        case kIconCoin: {  // a drachma: a round coin with a struck inner ring and a delta (the game's coins say "ΔΡ")
            const float r = 0.5f * s, t = s * 0.08f > 1.0f ? s * 0.08f : 1.0f;
            dl->AddCircleFilled(c, r, col, 24);
            dl->AddCircle(c, r * 0.74f, cut, 24, t);
            dl->AddTriangle(ImVec2(c.x, c.y - 0.20f * s), ImVec2(c.x - 0.19f * s, c.y + 0.15f * s), ImVec2(c.x + 0.19f * s, c.y + 0.15f * s),
                            cut, t);
            break;
        }
        case kIconMoon: {  // a crescent opening to the upper right
            const float r = 0.45f * s, ri = 0.38f * s;
            const float off = -0.6f;  // direction of the cut-out circle (radians; up-right)
            const float d = 0.30f * s;
            const ImVec2 ci(c.x + std::cos(off) * d, c.y + std::sin(off) * d);
            const float alpha = std::acos((r * r + d * d - ri * ri) / (2.0f * r * d));
            const float beta = std::acos((ri * ri + d * d - r * r) / (2.0f * ri * d));
            const float pi = 3.14159265f;
            dl->PathArcTo(c, r, off + alpha, off + 2.0f * pi - alpha, 24);
            dl->PathArcTo(ci, ri, off + pi + beta, off + pi - beta, 24);
            dl->PathFillConcave(col);
            break;
        }
    }
}

void DrawIcon(ImDrawList* dl, Icon icon, ImVec2 c, float s, ImU32 col) {
    const ImU32 shadow = IM_COL32(0, 0, 0, 170);
    IconShape(dl, icon, ImVec2(c.x + 1, c.y + 1), s, shadow, shadow);
    IconShape(dl, icon, c, s, col, IM_COL32(0, 0, 0, 150));
}

// ---- The waterskin next to the bars ----
// The drawing's layers at one size on screen: one picture, the four layers side by side (lines, walls, cork,
// inside), white with the layer as opacity, so a tint gives each its colour.
struct SkinPicture {
    uint64_t texture = 0;
    int w = 0, h = 0;            // one layer's size in pixels
    std::vector<float> below;    // below[r] = the inside's area in rows r..h-1 (in pixels)
};

// A run-length coded layer (see waterskin_art.h), unpacked.
std::vector<float> SkinLayer(const unsigned char* rle, size_t bytes) {
    std::vector<float> out;
    out.reserve(static_cast<size_t>(skinart::kW) * skinart::kH);
    for (size_t i = 0; i + 1 < bytes; i += 2) out.insert(out.end(), rle[i], rle[i + 1] / 255.0f);
    out.resize(static_cast<size_t>(skinart::kW) * skinart::kH, 0.0f);
    return out;
}

// Shrinks (or grows) a layer to w x h, each new pixel the average of what it covers.
std::vector<float> SkinResize(const std::vector<float>& src, int w, int h) {
    const int sw = skinart::kW, sh = skinart::kH;
    // One direction at a time: weights of the source pixels each new pixel covers.
    auto weights = [](int from, int to, int i, std::vector<std::pair<int, float>>& out) {
        out.clear();
        const float scale = static_cast<float>(from) / to;
        const float a = i * scale, b = (i + 1) * scale;
        if (scale <= 1.0f) {  // growing: plain linear between the two nearest source pixels
            const float c = std::clamp((i + 0.5f) * scale - 0.5f, 0.0f, from - 1.0f);
            const int k = static_cast<int>(c);
            const float f = c - k;
            out.emplace_back(k, 1.0f - f);
            if (k + 1 < from) out.emplace_back(k + 1, f);
            return;
        }
        for (int k = static_cast<int>(a); k < from && k < b; ++k) {
            const float cover = std::min(b, k + 1.0f) - std::max(a, static_cast<float>(k));
            if (cover > 0.0f) out.emplace_back(k, cover / scale);
        }
    };
    std::vector<float> rows(static_cast<size_t>(w) * sh), out(static_cast<size_t>(w) * h);
    std::vector<std::pair<int, float>> wt;
    for (int x = 0; x < w; ++x) {
        weights(sw, w, x, wt);
        for (int y = 0; y < sh; ++y) {
            float v = 0.0f;
            for (auto [k, f] : wt) v += src[static_cast<size_t>(y) * sw + k] * f;
            rows[static_cast<size_t>(y) * w + x] = v;
        }
    }
    for (int y = 0; y < h; ++y) {
        weights(sh, h, y, wt);
        for (int x = 0; x < w; ++x) {
            float v = 0.0f;
            for (auto [k, f] : wt) v += rows[static_cast<size_t>(k) * w + x] * f;
            out[static_cast<size_t>(y) * w + x] = v;
        }
    }
    return out;
}

// The picture for a drawing `height` pixels tall (made again when the height changes; 0 = not made).
const SkinPicture& SkinPictureFor(int height) {
    static SkinPicture pic;
    static int failedAt = -1;
    if (pic.texture && pic.h == height) return pic;
    if (failedAt == height) return pic;
    overlay::ReleaseTexture(pic.texture);
    pic = SkinPicture{};
    const int h = std::max(4, height), w = std::max(1, static_cast<int>(std::lround(static_cast<double>(skinart::kW) * h / skinart::kH)));
    const std::vector<float> layers[4] = {
        SkinResize(SkinLayer(skinart::kLines, sizeof skinart::kLines), w, h),
        SkinResize(SkinLayer(skinart::kWalls, sizeof skinart::kWalls), w, h),
        SkinResize(SkinLayer(skinart::kCork, sizeof skinart::kCork), w, h),
        SkinResize(SkinLayer(skinart::kInside, sizeof skinart::kInside), w, h)};
    std::vector<uint32_t> rgba(static_cast<size_t>(w) * 4 * h);
    for (int l = 0; l < 4; ++l)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const float v = std::clamp(layers[l][static_cast<size_t>(y) * w + x], 0.0f, 1.0f);
                rgba[static_cast<size_t>(y) * w * 4 + l * w + x] = (static_cast<uint32_t>(std::lround(v * 255)) << 24) | 0xFFFFFFu;
            }
    pic.texture = overlay::CreateTexture(rgba.data(), w * 4, h);
    if (!pic.texture) {
        failedAt = height;
        LOG("hud: the waterskin picture (%dx%d) could not be made", w, h);
        return pic;
    }
    pic.w = w, pic.h = h;
    pic.below.assign(static_cast<size_t>(h) + 1, 0.0f);
    for (int y = h - 1; y >= 0; --y) {
        float row = 0.0f;
        for (int x = 0; x < w; ++x) row += layers[3][static_cast<size_t>(y) * w + x];
        pic.below[y] = pic.below[y + 1] + row;
    }
    LOG("hud: waterskin picture made at %dx%d", w, h);
    return pic;
}

// The waterskin with its top left corner at `at` (whole pixels), `share` of it full of water.
void DrawWaterSkin(ImDrawList* dl, const SkinPicture& pic, ImVec2 at, float share) {
    const float w = static_cast<float>(pic.w), h = static_cast<float>(pic.h);
    auto layer = [&](int l, float top, ImU32 tint) {  // one layer, from row `top` down
        const float u0 = l * 0.25f, u1 = u0 + 0.25f;
        dl->AddImage(static_cast<ImTextureID>(pic.texture), ImVec2(at.x, at.y + top), ImVec2(at.x + w, at.y + h),
                     ImVec2(u0, top / h), ImVec2(u1, 1.0f), tint);
    };
    layer(3, 0.0f, Rgb(g_cfg.hudBarBackgroundColor, g_cfg.hudBackgroundAlpha));
    if (share > 0.0f) {
        // The water line: the row with `share` of the inside's area below it, raised a little; on a whole row.
        const float want = share * pic.below[0];
        int top = pic.h;
        while (top > 0 && pic.below[top - 1] <= want) --top;
        top = std::max(0, top - static_cast<int>(std::lround(kSkinLevelLift * share * h)));
        if (top < pic.h) layer(3, static_cast<float>(top), Rgb(g_cfg.hudDrinkColor, 0.95f));
    }
    layer(1, 0.0f, Rgb(g_cfg.hudTextColor, kSkinWallAlpha));
    layer(2, 0.0f, Rgb(kSkinCorkColor, kSkinWallAlpha));
    layer(0, 0.0f, IM_COL32(0, 0, 0, static_cast<int>(kSkinLineAlpha * 255)));
}

void Shadowed(ImDrawList* dl, float px, ImVec2 at, ImU32 color, const char* text) {
    dl->AddText(ImGui::GetFont(), px, ImVec2(at.x + 1, at.y + 1), IM_COL32(0, 0, 0, 200), text);
    dl->AddText(ImGui::GetFont(), px, at, color, text);
}

float TextWidth(float px, const char* text) { return ImGui::GetFont()->CalcTextSizeA(px, FLT_MAX, 0, text).x; }

void DrawPack(ImDrawList* dl, float W, float H) {
    const std::vector<pack::Entry> rows = pack::Rows();
    const int n = static_cast<int>(rows.size());
    g_packSel = n ? std::clamp(g_packSel, 0, n - 1) : 0;
    const int shown = std::min(n, g_cfg.packMaxRows);
    if (g_packSel < g_packFirst) g_packFirst = g_packSel;
    if (g_packSel >= g_packFirst + shown) g_packFirst = g_packSel - shown + 1;
    g_packFirst = std::clamp(g_packFirst, 0, std::max(0, n - shown));

    const float rowH = g_cfg.packRowHeight * H, px = g_cfg.packFontSize * H;
    const float pad = rowH * kPackPaddingRows, x = g_cfg.packX * W, w = g_cfg.packWidth * W, y0 = g_cfg.packY * H;
    const float height = pad * 2 + rowH * (1 + std::max(shown, 1) + kPackHintGapRows + 2);
    dl->AddRectFilled(ImVec2(x, y0), ImVec2(x + w, y0 + height), IM_COL32(0, 0, 0, static_cast<int>(g_cfg.packBackgroundAlpha * 255)), pad);
    const ImU32 text = Rgb(g_cfg.hudTextColor, 0.95f), select = Rgb(g_cfg.packSelectColor, 1.0f);
    const ImU32 hint = Rgb(g_cfg.packHintColor, 0.95f);
    const float left = x + pad, right = x + w - pad, dy = (rowH - px) * 0.5f;
    char buf[160];

    float y = y0 + pad;
    Shadowed(dl, px, ImVec2(left, y + dy), select, kPackTitle);
    std::snprintf(buf, sizeof buf, "%d/%d", pack::Total(), pack::Slots());
    Shadowed(dl, px, ImVec2(right - TextWidth(px, buf), y + dy), text, buf);
    y += rowH;
    if (!n) Shadowed(dl, px, ImVec2(left, y + dy), hint, kPackEmpty);
    for (int i = g_packFirst; i < g_packFirst + shown; ++i, y += rowH) {
        const pack::Entry& e = rows[i];
        const bool sel = i == g_packSel;
        if (sel) dl->AddRectFilled(ImVec2(x + pad * 0.5f, y), ImVec2(x + w - pad * 0.5f, y + rowH), Rgb(g_cfg.packSelectColor, kPackSelectAlpha), pad * 0.5f);
        const FoodItem* item = FoodById(e.id);
        if (item) std::snprintf(buf, sizeof buf, "%s", item->name.c_str());
        else std::snprintf(buf, sizeof buf, "Item %016llX", e.id);
        Shadowed(dl, px, ImVec2(left, y + dy), sel ? select : text, buf);
        if (e.id == pack::kWaterSkinId) std::snprintf(buf, sizeof buf, "%d/%d", e.count, pack::MaxSips());
        else std::snprintf(buf, sizeof buf, "x%d", e.count);
        Shadowed(dl, px, ImVec2(right - TextWidth(px, buf), y + dy), sel ? select : text, buf);
    }
    if (!n) y += rowH;
    y += rowH * kPackHintGapRows;
    std::snprintf(buf, sizeof buf, kPackHint1Fmt, config::KeyName(g_cfg.keyPackUse).c_str(),
                  config::KeyName(g_cfg.keyPackTakeOut).c_str(), config::KeyName(g_cfg.keyPackDrop).c_str());
    Shadowed(dl, px, ImVec2(left, y + dy), hint, buf);
    y += rowH;
    std::snprintf(buf, sizeof buf, kPackHint2Fmt, config::KeyName(g_cfg.keyPackStore).c_str(), config::KeyName(g_cfg.keyPackOpen).c_str());
    Shadowed(dl, px, ImVec2(left, y + dy), hint, buf);
}

// Shop tiles: like the game's own BUY / SELL buttons (big gold icon, name, then price and stock), one for the
// food merchants sell, one for a drink item if set, one for the waterskin refill. Clicking one buys.
void ShopClick(int what) {  // kFood, kDrink (the drink item), 2 = waterskin refill
    if (!inventory::Available()) {
        AddToast(kMsgUnavailable);
        return;
    }
    // TryBuy(kDrink) fills the waterskin first when it isn't full (then says so if it is).
    TryBuy(what == kFood ? kFood : kDrink);
}

// The shop's own pages: a click on one of its tiles (BUY, SELL / UPGRADE, ENGRAVE grid) opens a page that covers
// our tiles; Esc goes back. Only mouse clicks are seen (opening a page with the keyboard isn't noticed).
// Gold like the game's BUY / SELL arrows: clearly warm and bright.
bool Gold(unsigned rgb) {
    const int r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
    return r >= 130 && g >= 100 && r > b + 45 && g > b + 20 && r >= g;
}

// The main page check by picture ([ShopHUD] PixelCheck). Returns false when the picture can't be used.
bool ShopPageByPicture() {
    if (!g_cfg.shopHudPixelCheck) return false;
    overlay::SetSamplePoints({{g_cfg.shopHudCheck1X, g_cfg.shopHudCheck1Y}, {g_cfg.shopHudCheck2X, g_cfg.shopHudCheck2Y}});
    std::vector<unsigned> c;
    if (!overlay::SampledColors(c) || c.size() < 2) return g_shopPicture;  // keep the last answer while waiting
    const bool main = Gold(c[0]) && Gold(c[1]);
    // A few frames in a row before changing (page fades).
    static int streak = 0;
    static bool lastMain = true;
    streak = main == lastMain ? streak + 1 : 1;
    lastMain = main;
    if (streak >= 3 && g_shopPage == main) {
        g_shopPage = !main;
        LOG("shop: %s (picture %06X %06X)", main ? "the main page shows: our tiles show" : "a page covers the main page: our tiles hide",
            c[0], c[1]);
    }
    g_shopPicture = true;
    return true;
}

void UpdateShopPage(float W, float H, POINT m, bool clicked, bool focused) {
    if (ShopPageByPicture()) return;
    static bool escWas = false;
    const bool esc = focused && (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
    if (esc && !escWas && g_shopPage) {
        g_shopPage = false;
        LOG("shop: back to the shop's main page (Esc)");
    }
    escWas = esc;
    if (!clicked || g_shopPage || !g_cfg.shopHudHideOnPages) return;
    const float w = g_cfg.shopHudWidth * W, th = g_cfg.shopHudTileHeight * H, gap = g_cfg.shopHudGap * H;
    for (int col = 0; col < g_cfg.shopHudGameColumns; ++col)
        for (int row = 0; row < g_cfg.shopHudGameRows; ++row) {
            const float x = (g_cfg.shopHudGameX + col * g_cfg.shopHudGameColumnStep) * W, y = g_cfg.shopHudY * H + row * (th + gap);
            if (m.x >= x && m.x < x + w && m.y >= y && m.y < y + th) {
                g_shopPage = true;
                LOG("shop: the shop's own tile %d,%d clicked: a page opens, our tiles hide", col + 1, row + 1);
                return;
            }
        }
}

void DrawShopTiles(ImDrawList* dl, float W, float H, POINT m, bool clicked) {
    struct Tile {
        int what;
        Icon icon;
        std::string name, info;  // info: "<price>  ·  <state>", drawn after a coin
        bool bad;
    };
    std::vector<Tile> tiles;
    char a[64], b[96];
    const bool locked = !g_partialOk || g_shopBroken;
    for (int meter : {kFood, kDrink}) {
        const FoodItem* item = ShopItem(meter);
        if (!item && meter == kDrink) continue;  // no drink item sold: the waterskin tile is the drink
        const int left = static_cast<int>(g_stock[meter]);
        bool bad = locked || left < 1;
        if (locked) std::snprintf(a, sizeof a, "%s", kShopLocked);
        else if (left < 1) {
            const float perMinute = StockMax(meter) / g_cfg.shopRestockMinutes;
            std::snprintf(a, sizeof a, kShopSoldOutFmt, perMinute > 0 ? static_cast<int>(std::ceil((1.0f - g_stock[meter]) / perMinute)) : 0);
        } else std::snprintf(a, sizeof a, kShopStockFmt, left);
        std::snprintf(b, sizeof b, kShopInfoFmt, meter == kFood ? g_cfg.shopFoodPrice : g_cfg.shopDrinkPrice, a);
        tiles.push_back({meter, meter == kFood ? kIconLoaf : kIconJar, item ? item->name : kShopNoItem, b, bad});
    }
    if (pack::HasWaterSkin()) {
        const bool full = pack::Sips() >= pack::MaxSips();
        if (locked) std::snprintf(a, sizeof a, "%s", kShopLocked);
        else if (full) std::snprintf(a, sizeof a, "%s", kShopSkinFull);
        else std::snprintf(a, sizeof a, kShopSkinFmt, pack::Sips(), pack::MaxSips());
        std::snprintf(b, sizeof b, kShopInfoFmt, g_cfg.packRefillPrice, a);
        tiles.push_back({2, kIconSkin, g_cfg.packWaterSkinName, b, locked});
    }

    const float x = g_cfg.shopHudX * W, w = g_cfg.shopHudWidth * W, th = g_cfg.shopHudTileHeight * H, gap = g_cfg.shopHudGap * H;
    const float inset = th * 0.04f, px = g_cfg.shopHudFontSize * H, info = g_cfg.shopHudInfoFontSize * H;
    const float alpha = g_cfg.shopHudAlpha;
    bool hoverAny = false;
    float y = g_cfg.shopHudY * H;
    for (const Tile& t : tiles) {
        const bool hover = g_cfg.shopHudClickable && m.x >= x && m.x < x + w && m.y >= y && m.y < y + th;
        hoverAny |= hover;
        // Outer frame, inset panel with its own border (as the game's tiles); gold border when pointed at.
        dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + th), Rgb(g_cfg.shopHudOuterColor, alpha), 0.0f, 0, 1.5f);
        const ImVec2 p0(x + inset, y + inset), p1(x + w - inset, y + th - inset);
        dl->AddRectFilled(p0, p1, Rgb(g_cfg.shopHudPanelColor, alpha));
        dl->AddRect(p0, p1, hover ? Rgb(g_cfg.shopHudHoverColor, 0.95f) : Rgb(g_cfg.shopHudBorderColor, alpha), 0.0f, 0, hover ? 2.0f : 1.5f);
        const float cx = x + w * 0.5f;
        DrawIcon(dl, t.icon, ImVec2(cx, y + th * 0.38f), g_cfg.shopHudIconSize * H, Rgb(g_cfg.shopHudIconColor, 0.95f));
        std::string name = t.name;
        for (char& ch : name) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        Shadowed(dl, px, ImVec2(cx - TextWidth(px, name.c_str()) * 0.5f, y + th * 0.68f - px * 0.5f),
                 Rgb(g_cfg.shopHudTitleColor, 0.95f), name.c_str());
        {  // the price line: a drachma coin, then "price  ·  state", centred together
            const float coin = info * kCoinSize, gapc = info * kCoinGap;
            const float left = cx - (coin + gapc + TextWidth(info, t.info.c_str())) * 0.5f, ty = y + th * 0.84f - info * 0.5f;
            DrawIcon(dl, kIconCoin, ImVec2(left + coin * 0.5f, ty + info * 0.52f), coin, Rgb(g_cfg.shopHudIconColor, 0.95f));
            Shadowed(dl, info, ImVec2(left + coin + gapc, ty),
                     t.bad ? Rgb(g_cfg.shopHudSoldOutColor, 0.95f) : Rgb(g_cfg.shopHudInfoColor, 0.95f), t.info.c_str());
        }
        if (hover && clicked) {
            LOG("shop: tile '%s' clicked", t.name.c_str());
            ShopClick(t.what);
        }
        y += th + gap;
    }
    g_shopHover = hoverAny;
}

// Settings changed in the ACO Mod Menu, waiting for the next frame.
std::mutex g_changedLock;
std::vector<std::pair<std::wstring, std::wstring>> g_changed;

// Gamepad: hold [Gamepad] Hold, press Eat or Drink. Only in the game world (in menus the pad moves the cursor);
// while a combo works, gamepad.cpp keeps its second button from the game.
void PadCombos(bool focused) {
    static unsigned was = 0;
    static int logged = 0;
    const bool live = g_cfg.padEnabled && focused && g_active && g_cfg.eating && g_cfg.needs && g_menusOpen == 0 && g_pausePages == 0 &&
                      !g_inShop && !g_loading;
    const unsigned hold = static_cast<unsigned>(g_cfg.padHold);
    const unsigned eat = static_cast<unsigned>(g_cfg.padEat), drink = static_cast<unsigned>(g_cfg.padDrink);
    gamepad::SetCombos({{hold, eat}, {hold, drink}}, live);
    if (!g_cfg.padEnabled) return;
    const unsigned pad = gamepad::Read();
    const unsigned fresh = pad & ~was;
    was = pad;
    if (fresh && logged < 40) {  // the first presses of a session, to check a player's pad from their log
        ++logged;
        std::string names;
        for (unsigned bit = 1; bit <= padbuttons::kRT; bit <<= 1)
            if (fresh & bit) names += std::string(names.empty() ? "" : " + ") + padbuttons::Name(bit);
        LOG("gamepad: pressed %s (holding 0x%05X)%s", names.c_str(), pad, live ? "" : " (combos off: menu, loading or not focused)");
    }
    if (!live || (pad & hold) != hold) return;
    if (eat && (fresh & eat)) {
        LOG("gamepad: %s + %s: eat", padbuttons::Name(hold), padbuttons::Name(eat));
        TryConsume(kFood);
    }
    if (drink && (fresh & drink)) {
        LOG("gamepad: %s + %s: drink", padbuttons::Name(hold), padbuttons::Name(drink));
        TryConsume(kDrink);
    }
}

// After a change in the Mod Menu: values the mod keeps outside g_cfg follow it.
void ApplyConfig() {
    static bool hudVisible = g_cfg.hudVisible;  // the show/hide key's state is left alone unless this changes
    if (hudVisible != g_cfg.hudVisible) g_hudVisible = hudVisible = g_cfg.hudVisible;
    g_meters[kFood].hours = g_cfg.foodHours;
    g_meters[kDrink].hours = g_cfg.drinkHours;
    g_meters[kEnergy].hours = g_cfg.energyHours;
    g_meters[kFood].color = g_cfg.hudFoodColor;
    g_meters[kDrink].color = g_cfg.hudDrinkColor;
    g_meters[kEnergy].color = g_cfg.hudEnergyColor;
    pack::SetLimits(g_cfg.packSlots, g_cfg.packWaterSkin, g_cfg.packWaterSkinSips);
    g_water.drink = g_cfg.packSipDrink;
    for (int m : {kFood, kDrink}) g_stock[m] = std::min(g_stock[m], static_cast<float>(StockMax(m)));
    fasttravel::SetAllowed(g_cfg.allowFastTravel);
    torches::Configure(g_cfg.torchItems, g_cfg.torchPopup);
}

void Draw(HWND hwnd, bool focused) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const float W = static_cast<float>(rc.right - rc.left), H = static_cast<float>(rc.bottom - rc.top);
    if (W < 16 || H < 16) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float fontPx = g_cfg.hudFontSize * H;
    const float iconPx = g_cfg.hudIconSize * H;
    const float x = g_cfg.hudX * W;
    const float labelW = g_cfg.hudLabels == 2 ? iconPx * 1.5f : g_cfg.hudLabels == 1 ? g_cfg.hudLabelWidth * W : 0.0f;
    const float barW = g_cfg.hudBarWidth * W, barH = g_cfg.hudBarHeight * H;
    const float step = g_cfg.hudSpacing * H;
    const float wave = 0.5f + 0.5f * std::sin(g_clock * g_cfg.hudLowPulseSpeed);  // 0..1
    const float pulse = g_cfg.hudLowPulseMin + (0.95f - g_cfg.hudLowPulseMin) * wave;
    const ImU32 text = Rgb(g_cfg.hudTextColor, 0.95f);
    const ImU32 shadow = IM_COL32(0, 0, 0, 200);
    const float flash = 0.5f + 0.5f * std::sin(g_clock * g_cfg.hudEmptyFlashSpeed);  // 0..1, for empty meters
    const Icon icons[3] = {kIconLoaf, kIconJar, kIconMoon};

    if (g_hudVisible && g_active && g_cfg.needs && !HiddenByMenu() && !HiddenInDialogue()) {
        float y = g_cfg.hudY * H;
        for (int i = 0; i < 3; ++i) {
            const Meter& m = g_meters[i];
            if (g_cfg.hudLabels == 1) {
                const float ty = y + barH * 0.5f - fontPx * 0.5f;
                dl->AddText(ImGui::GetFont(), fontPx, ImVec2(x + 1, ty + 1), shadow, m.label);
                dl->AddText(ImGui::GetFont(), fontPx, ImVec2(x, ty), text, m.label);
            } else if (g_cfg.hudLabels == 2) {
                DrawIcon(dl, icons[i], ImVec2(x + iconPx * 0.5f, y + barH * 0.5f), iconPx, text);
            }
            // Square bars like the game's: the empty part in the game's empty-bar colour; an empty meter flashes.
            const ImVec2 a(x + labelW, y), b(x + labelW + barW, y + barH);
            const bool empty = m.value <= 0.0f;
            dl->AddRectFilled(a, b, Rgb(g_cfg.hudBarBackgroundColor, g_cfg.hudBackgroundAlpha));
            if (empty) dl->AddRectFilled(a, b, Rgb(g_cfg.hudEmptyFlashColor, 0.85f * flash));
            const bool low = m.value < g_cfg.hudLowThreshold;
            const float fill = barW * (m.value / 100.0f);
            if (fill > 0.5f) dl->AddRectFilled(a, ImVec2(a.x + fill, b.y), Rgb(m.color, low ? pulse : 0.95f));
            y += step;
        }
        // The waterskin right of the bars, its middle level with the middle bar; the water follows the sips left.
        static float shown = -1.0f, shownAt = 0.0f;
        if (g_cfg.hudWaterSkin && g_cfg.packWaterSkin && pack::HasWaterSkin() && pack::MaxSips() > 0) {
            const float target = static_cast<float>(pack::Sips()) / pack::MaxSips();
            const float move = kSkinLevelSpeed * (g_clock - shownAt);
            shown = shown < 0.0f ? target : shown < target ? std::min(target, shown + move) : std::max(target, shown - move);
            shownAt = g_clock;
            const SkinPicture& pic = SkinPictureFor(static_cast<int>(std::lround(g_cfg.hudWaterSkinSize * H)));
            if (pic.texture) {
                const float left = x + labelW + barW + pic.h * kSkinGap;
                const float middle = g_cfg.hudY * H + step + barH * 0.5f;
                DrawWaterSkin(dl, pic, ImVec2(std::round(left), std::round(middle - 0.5f * pic.h)), shown);
            }
        }
    }
    const bool tiles = g_inShop && g_active && g_cfg.needs && g_cfg.eating && g_cfg.shop && g_cfg.shopHud && g_hudVisible && !g_loading;
    // The mouse, in the game window's pixels, and a new left click this frame.
    POINT mouse{-1, -1};
    if (focused && GetCursorPos(&mouse)) ScreenToClient(hwnd, &mouse);
    static bool wasDown = false;
    const bool down = focused && (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    const bool clicked = down && !wasDown;
    wasDown = down;
    if (tiles) UpdateShopPage(W, H, mouse, clicked, focused);
    else overlay::SetSamplePoints({});
    if (tiles && !g_shopPage) {
        if (!g_cfg.shopHudClickable) mouse = {-1, -1};
        DrawShopTiles(dl, W, H, mouse, clicked);
    } else {
        g_shopHover = false;
    }
    if (g_packOpen && g_active && g_cfg.needs && g_cfg.pack && !HiddenByMenu()) DrawPack(dl, W, H);  // over the shop tiles
    if (g_loading && g_cfg.hudHideWhileLoading) return;  // messages wait until the loading screen ends
    if (HiddenInDialogue()) return;                        // ... and until the dialogue is over
    float ty = g_cfg.hudY * H + step * 3.0f + fontPx * 0.2f;
    if (g_cfg.hudStatus && g_hudVisible && g_active && !HiddenByMenu() && !HiddenInDialogue()) {
        // Each active penalty: the need's icon in its colour, then what it does, until it's fixed.
        const float s = fontPx * 0.95f;
        for (const StatusLine& line : StatusLines()) {
            const Meter& m = g_meters[line.meter];
            DrawIcon(dl, icons[line.meter], ImVec2(x + s * 0.5f, ty + fontPx * 0.55f), s, Rgb(m.color, 0.95f));
            Shadowed(dl, fontPx, ImVec2(x + s * 1.5f, ty), Rgb(m.color, 0.95f), line.text.c_str());
            ty += fontPx * 1.25f;
        }
        ty += fontPx * 0.35f;
    }
    for (const Toast& t : g_toasts) {
        const float left = t.until - g_clock;
        const float alpha = left < 0.5f ? (left / 0.5f) : 1.0f;
        dl->AddText(ImGui::GetFont(), fontPx, ImVec2(x + 1, ty + 1), IM_COL32(0, 0, 0, static_cast<int>(200 * alpha)), t.text.c_str());
        dl->AddText(ImGui::GetFont(), fontPx, ImVec2(x, ty), Rgb(g_cfg.hudTextColor, alpha), t.text.c_str());
        ty += fontPx * 1.25f;
    }
}

}  // namespace

void Init(const Config& cfg, const std::wstring& dir, bool perSaveAvailable, bool controlsEvent) {
    g_controlsEvent = controlsEvent;
    if (!controlsEvent) LOG("loading screens: the game's \"control is back\" event isn't watched; walking ends them instead");
    g_cfg = cfg;
    g_dir = dir;
    g_hudVisible = cfg.hudVisible;
    g_testKey = reinterpret_cast<TestKeyFn>(GetProcAddress(GetModuleHandleW(nullptr), "SurvivalTest_KeyDown"));
    fasttravel::SetAllowed(cfg.allowFastTravel);
    torches::Configure(cfg.torchItems, cfg.torchPopup);
    g_meters[kFood] = {"Food", 0, cfg.foodHours, cfg.hudFoodColor};
    g_meters[kDrink] = {"Drink", 0, cfg.drinkHours, cfg.hudDrinkColor};
    g_meters[kEnergy] = {"Energy", 0, cfg.energyHours, cfg.hudEnergyColor};
    pack::Configure(cfg.packSlots, cfg.packWaterSkin, cfg.packWaterSkinSips);
    g_water = {cfg.packWaterSkinName, pack::kWaterSkinId, 0.0f, cfg.packSipDrink, false};
    ResetToStart();
    g_perSave = cfg.perSave && perSaveAvailable;
    CreateDirectoryW((dir + L"SurvivalSaves").c_str(), nullptr);
    g_partialOk = FileExists(PartialOkPath()) && !FileExists(PartialBadPath());
    LOG("shop: buying %s", !cfg.shop ? "disabled in Survival.ini" : g_partialOk ? "unlocked" : FileExists(PartialBadPath()) ? "OFF (a removal took too much once; see partial-remove-bad)" : "locked until one food is eaten from a stack of 2+");
    if (g_perSave) {
        CreateDirectoryW((dir + L"SurvivalSaves").c_str(), nullptr);
        g_active = false;
        LOG("meters: per-save mode; hidden until a save is loaded or written");
    } else {
        int n = ReadState(SharedPath());
        g_active = true;
        LOG("meters: shared mode (one set for all saves); loaded %d value(s)", n);
    }
}

void SettingChanged(const char* section, const char* key) {
    auto wide = [](const char* u) {
        wchar_t w[256] = {};
        MultiByteToWideChar(CP_UTF8, 0, u ? u : "", -1, w, 256);
        return std::wstring(w);
    };
    std::lock_guard<std::mutex> lock(g_changedLock);
    if (g_changed.size() < 512) g_changed.emplace_back(wide(section), wide(key));
}

void Frame(float dt, HWND gameWindow) {
    if (dt < 0) dt = 0;
    if (dt > 0.5f) dt = 0.5f;  // a hitch never drains a big chunk at once
    g_clock += dt;
    UpdateDialogue();
    const HWND fg = GetForegroundWindow();
    const bool focused = fg == gameWindow || fg == GetAncestor(gameWindow, GA_ROOT);

    if (g_perSave)
        for (const saves::Event& e : saves::Poll()) OnSaveEvent(e);

    const bool menuPause = g_cfg.pauseInMenus && (g_menusOpen > 0 || g_pausePages > 0 || g_inShop || g_loading);
    g_metersRunning = g_active && !menuPause && (!g_cfg.pauseWhenUnfocused || focused);
    if (g_metersRunning && g_cfg.needs) {  // (g_metersRunning = play time passes: hunting and spoilage use it too)
        for (Meter& m : g_meters) {
            m.value -= dt * 100.0f / (m.hours * 3600.0f);
            Clamp(m);
        }
        for (int m : {kFood, kDrink})
            g_stock[m] = std::min(static_cast<float>(StockMax(m)), g_stock[m] + dt * StockMax(m) / (g_cfg.shopRestockMinutes * 60.0f));
        g_dirty = true;
    }

    // While the Mod Menu is open, keys typed there are not the mod's keys.
    const bool keys = focused && !ModMenu_IsOpenNow();
    if (Pressed(g_cfg.keyToggleHud, keys)) {
        // If the bars aren't showing for any reason, show them (and switch the meters back on).
        const bool showing = g_hudVisible && g_active && !HiddenByMenu();
        if (showing) {
            g_hudVisible = false;
        } else {
            g_hudVisible = true;
            g_menusOpen = 0;
            g_pausePages = 0;
            g_inShop = false;
            g_loading = false;
            if (!g_active) {
                g_active = true;
                LOG("hud: meters switched back on with the toggle key");
            }
        }
        LOG("hud: %s", g_hudVisible ? "shown" : "hidden");
        if (g_cfg.playerLog) player::LogState("toggle key");
    }
    if (g_cfg.debugKeys && g_active) {
        char msg[96];
        if (Pressed(g_cfg.keyDebugEat, keys)) {
            g_meters[kFood].value += g_cfg.debugAmount;
            Clamp(g_meters[kFood]);
            std::snprintf(msg, sizeof msg, "[debug] Food +%.0f", g_cfg.debugAmount);
            AddToast(msg);
            LOG("debug: test key: %s (food %.1f)", msg, g_meters[kFood].value);
        }
        if (Pressed(g_cfg.keyDebugDrink, keys)) {
            g_meters[kDrink].value += g_cfg.debugAmount;
            Clamp(g_meters[kDrink]);
            std::snprintf(msg, sizeof msg, "[debug] Drink +%.0f", g_cfg.debugAmount);
            AddToast(msg);
            LOG("debug: test key: %s (drink %.1f)", msg, g_meters[kDrink].value);
        }
        if (Pressed(g_cfg.keyDebugRefill, keys)) {
            for (Meter& m : g_meters) m.value = 100;
            AddToast("[debug] All meters refilled");
            LOG("debug: test key: all meters refilled");
        }
    }
    if (g_active && g_cfg.eating && g_cfg.needs) {
        if (Pressed(g_cfg.keyEat, keys)) TryConsume(kFood);
        if (Pressed(g_cfg.keyDrink, keys)) TryConsume(kDrink);
        RunQueuedBite();
    } else {
        g_queuedBite = -1;
    }
    PadCombos((focused || g_testKey != nullptr) && !ModMenu_IsOpenNow());  // the stand-in game is never in front
    if (g_active && g_cfg.pack && g_cfg.needs) {
        // Every key is read each frame (so a held key isn't seen as a new press later); acted on only while open.
        const bool open = Pressed(g_cfg.keyPackOpen, keys), up = Pressed(g_cfg.keyPackUp, keys);
        const bool down = Pressed(g_cfg.keyPackDown, keys), use = Pressed(g_cfg.keyPackUse, keys);
        const bool out = Pressed(g_cfg.keyPackTakeOut, keys), drop = Pressed(g_cfg.keyPackDrop, keys);
        const bool store = Pressed(g_cfg.keyPackStore, keys);
        if (open) {
            g_packOpen = !g_packOpen;
            LOG("pack: %s (%d/%d items, waterskin %d/%d)", g_packOpen ? "opened" : "closed", pack::Total(), pack::Slots(),
                pack::Sips(), pack::MaxSips());
        }
        if (g_packOpen) {
            if (up) --g_packSel;
            if (down) ++g_packSel;
            const int n = static_cast<int>(pack::Rows().size());
            g_packSel = n ? std::clamp(g_packSel, 0, n - 1) : 0;
            if (use) PackUse();
            if (out) PackTakeOut();
            if (drop) PackDrop();
            if (store) PackStore();
        }
    }
    // End of a loading screen: a moment after the game hands back control.
    if (g_loading && g_controlsBackAt && (GetTickCount64() - g_controlsBackAt) / 1000.0f >= g_cfg.hudLoadingEndDelay) {
        g_loading = false;
        LOG("loading screen over: the game handed back control %.1f s after it started, %.1f s ago (food %.1f, drink %.1f, energy %.1f)",
            (g_controlsBackAt - g_loadingSince) / 1000.0, (GetTickCount64() - g_controlsBackAt) / 1000.0, g_meters[kFood].value,
            g_meters[kDrink].value, g_meters[kEnergy].value);
        OnLoadingOver();
    }
    // Fallback end of a loading screen: after it has lasted a moment, the character walks. With the game's own
    // signal watched, walking counts only if that signal never came (it comes first, and walking would beat the delay).
    const float loadingFor = (GetTickCount64() - g_loadingSince) / 1000.0f;
    if (g_loading && !g_controlsBackAt && loadingFor >= (g_controlsEvent ? kNoControlsEventSeconds : g_cfg.hudLoadingMinSeconds)) {
        bool moved = false;
        player::Vec3 p{};
        if (player::Position(p)) {
            if (g_walkHave) {
                const float step = std::hypot(p.x - g_walkFrom.x, p.y - g_walkFrom.y);  // across the ground
                g_walked = step > kWalkMaxStepMetres ? 0.0f : g_walked + step;
            }
            g_walkFrom = p;
            g_walkHave = true;
            moved = g_walked >= kWalkMetres;
        } else {
            g_walkHave = false;
            g_walked = 0.0f;
            if (!player::PositionEverFound())  // the position was never found this session: keys are all there is
                for (int vk : kGameplayKeys) moved |= g_testKey ? g_testKey(vk) != 0 : focused && (GetAsyncKeyState(vk) & 0x8000) != 0;
        }
        if (moved) {
            g_loading = false;
            LOG("loading screen over: you moved %.1f s after it started (%s; food %.1f, drink %.1f, energy %.1f)",
                (GetTickCount64() - g_loadingSince) / 1000.0, g_walkHave ? "the character walked" : "a key, the position is unknown",
                g_meters[kFood].value, g_meters[kDrink].value, g_meters[kEnergy].value);
            OnLoadingOver();
        }
    }
    if (g_cfg.playerLog && g_cfg.playerLogSeconds > 0 && g_active && !g_loading &&
        (g_sincePlayerLog += dt) >= g_cfg.playerLogSeconds) {
        g_sincePlayerLog = 0.0f;
        player::LogState("regular check");
    }
    inventory::HoldGameCalls(g_loading || GetTickCount64() < g_settledAt);
    for (inventory::Result r; inventory::PollResult(r);) OnConsumed(r);
    for (const gameevents::Event& e : gameevents::Poll()) OnGameEvent(e);
    UpdateEffects();
    MeditationLive(dt);
    UpdateHungerHealth(dt);
    UpdateTravelDrain(dt);
    UpdateEnergyEffects(dt);
    UpdateHunting(dt);
    UpdateSpoilage(dt);
    UpdateTorches();
    // Hidden messages keep their full time for after the loading screen or the dialogue.
    if ((g_loading && g_cfg.hudHideWhileLoading) || HiddenInDialogue())
        for (Toast& t : g_toasts) t.until += dt;
    while (!g_toasts.empty() && g_toasts.front().until < g_clock) g_toasts.pop_front();

    if (!g_perSave) {  // shared mode keeps the old periodic file
        g_sinceSave += dt;
        const bool lostFocus = g_wasFocused && !focused;
        g_wasFocused = focused;
        if (g_dirty && (g_sinceSave >= kSharedSaveIntervalSec || lostFocus)) {
            if (WriteState(SharedPath())) g_dirty = false;
            g_sinceSave = 0;
        }
    }
    Draw(gameWindow, focused);

    // Settings the Mod Menu changed (it tells us on the render thread; applied here, between frames).
    std::vector<std::pair<std::wstring, std::wstring>> changed;
    {
        std::lock_guard<std::mutex> lock(g_changedLock);
        changed.swap(g_changed);
    }
    bool reloaded = false;
    for (const auto& [section, key] : changed) reloaded |= config::Reload(g_cfg, section, key);
    if (reloaded) ApplyConfig();

    static float sinceTravelLog = 0.0f;
    if ((sinceTravelLog += dt) >= kFastTravelLogSec) {
        sinceTravelLog = 0.0f;
        if (const int n = fasttravel::TakeRefusals()) LOG("fast travel: the game asked %d time(s) while it is off: answered 'locked'", n);
    }
}
}  // namespace survival
