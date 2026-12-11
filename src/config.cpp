#include "config.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <deque>
#include <cwchar>
#include <string>

#include "PadButtons.h"
#include "log.h"

namespace config {
namespace {

const wchar_t* kDefaultIni =
    L"; Survival mod for AC Odyssey. With the ACO Mod Menu installed, most settings can also be changed in the game\r\n"
    L"; (Esc menu > MODS); they take effect at once. After editing this file by hand, restart the game.\r\n"
    L"; Positions/sizes in [HUD] are fractions of the screen (0.5 = middle).\r\n"
    L"\r\n"
    L"[General]\r\n"
    L"Enabled=1\r\n"
    L"; 1 = meters pause while the game window is not in front\r\n"
    L"PauseWhenUnfocused=1\r\n"
    L"; 1 = meters pause while a game menu is open (pause menu, map, inventory, defeat screen...)\r\n"
    L"PauseInMenus=1\r\n"
    L"\r\n"
    L"[Saves]\r\n"
    L"; 1 = each save slot remembers its own meters (plugins\\SurvivalSaves\\<slot>.state)\r\n"
    L"PerSave=1\r\n"
    L"; reads/writes smaller than this are not game saves\r\n"
    L"MinSaveBytes=65536\r\n"
    L"; ms of quiet after a save read before it counts as a load (the menu reads all saves at once)\r\n"
    L"LoadQuietMs=1500\r\n"
    L"; 1 = when you die, restore the meters of the latest save (the game reloads it without reading the file)\r\n"
    L"RestoreOnDeath=1\r\n"
    L"\r\n"
    L"[Drain]\r\n"
    L"; 1 = Food, Drink and Energy (the bars). 0 = none of them, and nothing that uses them (low-meter effects,\r\n"
    L"; meditation, eating, shops, the waterskin and pack, fast-travel costs); torches, hunting, spoilage and\r\n"
    L"; [Travel] AllowFastTravel still work\r\n"
    L"Enabled=1\r\n"
    L"; hours of play for a full meter to empty\r\n"
    L"FoodHours=0.5\r\n"
    L"DrinkHours=0.5\r\n"
    L"EnergyHours=0.6\r\n"
    L"\r\n"
    L"[HUD]\r\n"
    L"Visible=1\r\n"
    L"X=0.02\r\n"
    L"Y=0.70\r\n"
    L"BarWidth=0.13\r\n"
    L"BarHeight=0.011\r\n"
    L"Spacing=0.019\r\n"
    L"LabelWidth=0.045\r\n"
    L"FontSize=0.016\r\n"
    L"; the empty part of each bar: colour (RRGGBB; 2B383A is the game's own) and opacity (0-1)\r\n"
    L"BarBackgroundColor=2B383A\r\n"
    L"BackgroundAlpha=0.85\r\n"
    L"; left of the bars: icons, words or none; icon height (share of screen height)\r\n"
    L"Labels=icons\r\n"
    L"IconSize=0.019\r\n"
    L"; an empty meter's bar flashes this colour, this fast\r\n"
    L"EmptyFlashColor=C0392B\r\n"
    L"EmptyFlashSpeed=5\r\n"
    L"; below this value a bar pulses\r\n"
    L"LowThreshold=25\r\n"
    L"; faintest opacity (0-1) and speed of the low-value pulse\r\n"
    L"LowPulseMin=0.25\r\n"
    L"LowPulseSpeed=6\r\n"
    L"; colours are RRGGBB\r\n"
    L"FoodColor=E0A040\r\n"
    L"DrinkColor=4FA3E6\r\n"
    L"EnergyColor=7CC46A\r\n"
    L"TextColor=F0E6D2\r\n"
    L"; seconds a message under the bars stays\r\n"
    L"ToastSeconds=6\r\n"
    L"; 1 = while a low need is costing you something, a line under the bars says which need and what it does\r\n"
    L"; (it stays until you eat, drink or rest)\r\n"
    L"StatusLines=1\r\n"
    L"; 1 = the waterskin right of the bars; its water level shows the sips left\r\n"
    L"WaterSkin=1\r\n"
    L"; its height (share of the screen height)\r\n"
    L"WaterSkinSize=0.0456\r\n"
    L"; 1 = hide the bars and the pack while a game menu (map, inventory...) or the Esc menu is open\r\n"
    L"HideInMenus=1\r\n"
    L"; 1 = also hide them in a merchant's shop\r\n"
    L"HideInShops=0\r\n"
    L"; 1 = hide the bars, the waterskin and the lines under them during dialogues (the game says when you talk;\r\n"
    L"; messages wait until the dialogue is over)\r\n"
    L"HideInDialogues=1\r\n"
    L"; 1 = hide them on loading screens (the meters also pause there when PauseInMenus=1)\r\n"
    L"HideWhileLoading=1\r\n"
    L"; after a loading screen the bars return this many seconds after the game gives you control back\r\n"
    L"; (the game's own HUD appears a moment after that)\r\n"
    L"LoadingEndDelay=1.5\r\n"
    L"; only if the game's \"control is back\" signal can't be found: once a loading screen has lasted this many\r\n"
    L"; seconds, the character walking (about a metre) brings the bars back\r\n"
    L"LoadingMinSeconds=3\r\n"
    L"; a font in C:\\Windows\\Fonts (e.g. segoeuib.ttf, georgiab.ttf) or a full path\r\n"
    L"Font=segoeuib.ttf\r\n"
    L"\r\n"
    L"[Keys]\r\n"
    L"; key names: F1-F12, A-Z, 0-9, or a virtual-key code like 0x76\r\n"
    L"ToggleHud=F7\r\n"
    L"\r\n"
    L"[Eating]\r\n"
    L"; 1 = the eat/drink keys use real food from your bag (Inventory > Browse Bag > Trade Goods)\r\n"
    L"Enabled=1\r\n"
    L"EatKey=H\r\n"
    L"DrinkKey=J\r\n"
    L"\r\n"
    L"[Gamepad]\r\n"
    L"; 1 = eat and drink with a gamepad: hold Hold, then press Eat or Drink (not in menus). While you hold Hold,\r\n"
    L"; the game doesn't see the Eat and Drink buttons, so they don't do their usual thing.\r\n"
    L"; Button names: A, B, X, Y, LB, RB, LT, RT, Back, Start, LS, RS (stick clicks: L3, R3), DpadUp, DpadDown, DpadLeft,\r\n"
    L"; DpadRight (PlayStation names work too: Cross, Circle, L1, R2...). Hold=None = Eat and Drink alone (the game\r\n"
    L"; then never sees those buttons).\r\n"
    L"Enabled=1\r\n"
    L"Hold=RS\r\n"
    L"Eat=DpadLeft\r\n"
    L"Drink=DpadRight\r\n"
    L"\r\n"
    L"[Meditation]\r\n"
    L"; 1 = meditating refills Energy\r\n"
    L"Enabled=1\r\n"
    L"; Energy gained = PerMeditation + PerSecond x seconds meditated (seconds capped at MaxSeconds)\r\n"
    L"EnergyPerMeditation=40\r\n"
    L"; ...given bit by bit over this many seconds (a meditation takes about 10), so the bar fills smoothly\r\n"
    L"BonusSeconds=9.5\r\n"
    L"EnergyPerSecond=5\r\n"
    L"; time passes while you meditate: Food and Drink lost per second meditated\r\n"
    L"FoodPerSecond=6\r\n"
    L"DrinkPerSecond=9\r\n"
    L"MinSeconds=1\r\n"
    L"MaxSeconds=30\r\n"
    L"; meditating never takes Food / Drink below these (0-100), so you wake up hungry, not starving\r\n"
    L"KeepFood=10\r\n"
    L"KeepDrink=10\r\n"
    L"\r\n"
    L"[Effects]\r\n"
    L"; 1 = low meters have effects on you\r\n"
    L"Enabled=1\r\n"
    L"; a meter below this counts as low\r\n"
    L"LowAt=25\r\n"
    L"; damage you deal while Food is low / empty (1 = normal, 0.8 = 80%)\r\n"
    L"DamageWhenHungry=0.8\r\n"
    L"DamageWhenStarving=0.5\r\n"
    L"; share of adrenaline you gain while Drink is low / empty (1 = normal, 0.5 = half, 0 = none)\r\n"
    L"AdrenalineWhenThirsty=0.5\r\n"
    L"AdrenalineWhenParched=0\r\n"
    L"; share of healing (regeneration) kept while Food is low (1 = normal, 0.5 = half speed, 0 = none)\r\n"
    L"HealingWhenHungry=0\r\n"
    L"; while Food is empty: percent of max health lost per minute (16 = about 6 minutes from full to 0),\r\n"
    L"; and the lowest it takes you (percent of max; 0 = starving kills you)\r\n"
    L"StarvingHealthLoss=16\r\n"
    L"StarvingHealthFloor=0\r\n"
    L"; 1 = while Food is empty, health doesn't regenerate or heal until you eat\r\n"
    L"NoHealingWhenStarving=1\r\n"
    L"; Energy below TiredAt: tired. Speed while tired / while Energy is empty (1 = normal; everything you do slows)\r\n"
    L"TiredAt=30\r\n"
    L"SpeedWhenTired=0.85\r\n"
    L"SpeedWhenExhausted=0.82\r\n"
    L"; keys and mouse buttons the game doesn't get while tired / while Energy is empty (comma-separated;\r\n"
    L"; names: A-Z, 0-9, F1-F24, Shift, Ctrl, Alt, Space, LButton, RButton, MButton, Mouse4, Mouse5...).\r\n"
    L"; Put Shift in TiredBlockKeys to stop sprinting when tired. ACO default: left mouse attack, right mouse bow,\r\n"
    L"; F assassinate, 1-4 abilities. E (knock out) is left out because it also opens chests and doors.\r\n"
    L"TiredBlockKeys=\r\n"
    L"ExhaustedBlockKeys=LButton, RButton, F, 1, 2, 3, 4\r\n"
    L"\r\n"
    L"[Travel]\r\n"
    L"; 0 = no fast travel: the game refuses it everywhere, as it does during some story missions\r\n"
    L"AllowFastTravel=1\r\n"
    L"; 1 = fast travel costs Food, Drink and Energy by the distance on the map\r\n"
    L"Enabled=1\r\n"
    L"; your travel range grows with your level, from RangeKmAtLevel1 to RangeKmAtMaxLevel (km on the map)\r\n"
    L"RangeKmAtLevel1=2\r\n"
    L"RangeKmAtMaxLevel=20\r\n"
    L"MaxLevel=99\r\n"
    L"; what a trip as long as your range costs (half as far: half that; twice as far: twice that)\r\n"
    L"FoodPerRange=30\r\n"
    L"DrinkPerRange=40\r\n"
    L"EnergyPerRange=30\r\n"
    L"; moves shorter than this (metres) cost nothing\r\n"
    L"MinMetres=200\r\n"
    L"; after arriving: seconds before the bars go down, and how long they take to go down\r\n"
    L"DrainDelaySeconds=1.5\r\n"
    L"DrainSeconds=2\r\n"
    L"\r\n"
    L"[Torches]\r\n"
    L"; 1 = torches are real items: holding T only gives you a torch if a Torch is in your bag. Throwing or dropping\r\n"
    L"; it takes one from the bag; picking a torch up from the ground puts one in; putting it away (T) keeps it.\r\n"
    L"Enabled=1\r\n"
    L"; 1 = show the game's \"+1 Torch\" pop-up when a picked-up torch goes into the bag\r\n"
    L"Popup=1\r\n"
    L"\r\n"
    L"[Shop]\r\n"
    L"; 1 = in a merchant's shop the eat key buys one FoodItem and the drink key one DrinkItem into your bag,\r\n"
    L"; paid in drachmae (unlocks after the mod has safely eaten one food from a stack of 2 or more)\r\n"
    L"Enabled=1\r\n"
    L"; item names from the [Food] table\r\n"
    L"FoodItem=Bread\r\n"
    L"FoodPrice=20\r\n"
    L"; empty = merchants sell no drink item, only the waterskin refill\r\n"
    L"DrinkItem=\r\n"
    L"DrinkPrice=15\r\n"
    L"; 1 = show the game's \"+1\" pop-up for a bought item\r\n"
    L"Popup=1\r\n"
    L"; merchants' stock (shared by all merchants, saved with each save); the waterskin refill is unlimited\r\n"
    L"StockFood=5\r\n"
    L"StockDrink=5\r\n"
    L"; minutes of play for an empty stock to refill completely (it refills a little at a time)\r\n"
    L"RestockMinutes=60\r\n"
    L"; a fast travel at least this far (km on the map) reaches merchants with full stock (0 = off)\r\n"
    L"RestockTravelKm=5\r\n"
    L"; 1 = after meditating (time passes) the merchants have full stock again\r\n"
    L"RestockMeditation=1\r\n"
    L"; the item paid with (Drachmae)\r\n"
    L"CurrencyId=0000001BFDB9F655\r\n"
    L"\r\n"
    L"[ShopHUD]\r\n"
    L"; in a merchant's shop: tiles like the shop's own BUY / SELL buttons, in a column to their right: the food\r\n"
    L"; merchants sell (price, stock left) and the waterskin refill. Click one to buy (the eat / drink keys work too).\r\n"
    L"Enabled=1\r\n"
    L"Clickable=1\r\n"
    L"; 1 = hide them while one of the shop's own pages (BUY, SELL, UPGRADE, ENGRAVE) is open: opened by clicking\r\n"
    L"; a tile of this grid, closed with Esc. GameX = left edge of the first game tile; ColumnStep = left edge\r\n"
    L"; to left edge; rows use TileHeight + Gap below.\r\n"
    L"HideOnPages=1\r\n"
    L"; 1 = tell the main page by the game's picture: the gold arrows of BUY and SELL at these two points\r\n"
    L"; (fractions of the screen). Works through nested pages; if the picture can't be read, clicks and Esc are used.\r\n"
    L"PixelCheck=1\r\n"
    L"Check1X=0.199\r\n"
    L"Check1Y=0.258\r\n"
    L"Check2X=0.299\r\n"
    L"Check2Y=0.253\r\n"
    L"GameX=0.155\r\n"
    L"GameColumnStep=0.10\r\n"
    L"GameColumns=2\r\n"
    L"GameRows=2\r\n"
    L"; positions and sizes are fractions of the screen (the defaults match the game's tiles)\r\n"
    L"X=0.355\r\n"
    L"Y=0.2204\r\n"
    L"Width=0.0885\r\n"
    L"TileHeight=0.1573\r\n"
    L"Gap=0.0204\r\n"
    L"IconSize=0.07\r\n"
    L"FontSize=0.019\r\n"
    L"InfoFontSize=0.015\r\n"
    L"BackgroundAlpha=0.85\r\n"
    L"; colours are RRGGBB\r\n"
    L"OuterColor=2F4148\r\n"
    L"PanelColor=1A262B\r\n"
    L"BorderColor=34474E\r\n"
    L"HoverColor=C9A55A\r\n"
    L"IconColor=D2B25E\r\n"
    L"TitleColor=D9CBA8\r\n"
    L"InfoColor=A89F8C\r\n"
    L"SoldOutColor=C0392B\r\n"
    L"\r\n"
    L"[Spoilage]\r\n"
    L"; 1 = food you carry goes bad over time. Every <minutes> of play, each food listed below loses ShareLost of\r\n"
    L"; what you carry (at least 1). Foods marked \"rots\" turn into RotsInto; the others are just gone.\r\n"
    L"; The game doesn't remember when you picked an item up, so the whole stack shrinks a little at a time:\r\n"
    L"; a fresh item never resets the clock, and old ones never vanish all at once.\r\n"
    L"Enabled=1\r\n"
    L"ShareLost=0.3\r\n"
    L"RotsInto=Rotten Meat\r\n"
    L"; Name (from [Food]) = minutes of play between losses[, rots]. Foods not listed never spoil.\r\n"
    L"Raw Meat=20, rots\r\n"
    L"Fish=20, rots\r\n"
    L"Chicken Egg=30\r\n"
    L"Red Apple=45\r\n"
    L"Green Apple=45\r\n"
    L"Cabbage=45\r\n"
    L"Garden Peas=45\r\n"
    L"Bread=60\r\n"
    L"Goat Cheese=90\r\n"
    L"\r\n"
    L"[Hunting]\r\n"
    L"; 1 = looting a hunted animal also gives meat. The mod notices the leather arriving in your bag;\r\n"
    L"; bigger animals give more leather, so they give more meat.\r\n"
    L"Enabled=1\r\n"
    L"; one meat per this much leather (rounded up; at least 1), at most MaxMeat per animal\r\n"
    L"LeatherPerMeat=3\r\n"
    L"MaxMeat=3\r\n"
    L"; more leather than this at once (a quest reward, a big chest) gives no meat\r\n"
    L"MaxLeather=25\r\n"
    L"; 1 = leather that arrives together with drachmae came from a chest or container (animals never carry\r\n"
    L"; money): no meat\r\n"
    L"SkipWithDrachmae=1\r\n"
    L"; seconds between checks of the bag\r\n"
    L"CheckSeconds=1.5\r\n"
    L"; 1 = show the game's \"+1\" pop-up for the meat\r\n"
    L"Popup=1\r\n"
    L"; item IDs: the leather that is watched (Soft Leather) and the meat given (Raw Meat, in [Food])\r\n"
    L"LeatherId=000001506FB5C135\r\n"
    L"MeatId=000001836BEE04C4\r\n"
    L"\r\n"
    L"[Pack]\r\n"
    L"; 1 = the survival pack: the mod's own bag. The game never sees it, so merchants can't buy from it\r\n"
    L"; and \"sell all trade goods\" can't sell it. It is saved with each save, like the meters.\r\n"
    L"; (experimental, off for now; the waterskin and the settings below it work either way)\r\n"
    L"Enabled=0\r\n"
    L"; key names: F1-F12, A-Z, 0-9, Up, Down, Left, Right, Insert, Delete, Home, End, PageUp, PageDown, Num0-Num9\r\n"
    L"OpenKey=F6\r\n"
    L"UpKey=Up\r\n"
    L"DownKey=Down\r\n"
    L"; eat or drink the selected item\r\n"
    L"UseKey=Right\r\n"
    L"; move one of the selected item back into the game's bag\r\n"
    L"TakeOutKey=Left\r\n"
    L"; throw one of the selected item away\r\n"
    L"DropKey=Delete\r\n"
    L"; move food from the game's bag into the pack (one stack per press)\r\n"
    L"StoreKey=Insert\r\n"
    L"; how many items fit (the waterskin doesn't count)\r\n"
    L"Slots=20\r\n"
    L"; 1 = the eat/drink keys use pack items before the game's bag\r\n"
    L"EatFromPackFirst=1\r\n"
    L"; 1 = shop purchases go into the pack instead of the game's bag\r\n"
    L"ShopBuysIntoPack=0\r\n"
    L"; the waterskin: every save has one. Drink a sip from the pack; in a shop the drink key\r\n"
    L"; fills it first (RefillPrice drachmae) before buying a drink.\r\n"
    L"WaterSkin=1\r\n"
    L"WaterSkinName=Waterskin\r\n"
    L"WaterSkinSips=5\r\n"
    L"SipDrink=20\r\n"
    L"RefillPrice=5\r\n"
    L"; 1 = while swimming or diving, the drink key fills the waterskin for free\r\n"
    L"SwimRefill=1\r\n"
    L"; 1 = also while standing in a river or lake (knee-deep)\r\n"
    L"WadingRefill=1\r\n"
    L"\r\n"
    L"[PackHUD]\r\n"
    L"; the pack panel, opened with OpenKey. Positions and sizes are fractions of the screen.\r\n"
    L"X=0.035\r\n"
    L"Y=0.38\r\n"
    L"Width=0.19\r\n"
    L"RowHeight=0.022\r\n"
    L"FontSize=0.016\r\n"
    L"; more items than this scroll\r\n"
    L"MaxRows=10\r\n"
    L"BackgroundAlpha=0.70\r\n"
    L"; colours are RRGGBB (text uses [HUD] TextColor)\r\n"
    L"SelectColor=E0A040\r\n"
    L"HintColor=A89F8C\r\n"
    L"\r\n"
    L"[Food]\r\n"
    L"; Name=item ID, Food, Drink[, last]\r\n"
    L"; The eat key picks the item that fills Food best without waste; the drink key does the same for Drink.\r\n"
    L"; \"last\" = only used when nothing else is carried. Only add Trade Goods here, never quest items.\r\n"
    L"Bread=000001836BED9290, 30, 0\r\n"
    L"Raw Meat=000001836BEE04C4, 25, 0\r\n"
    L"Fish=000001836BED9288, 25, 0\r\n"
    L"Goat Cheese=000001836BED9270, 25, 0\r\n"
    L"Chicken Egg=0000017D8972DB49, 12, 0\r\n"
    L"Red Apple=000001836BED9298, 10, 5\r\n"
    L"Green Apple=000001836BED92A0, 10, 5\r\n"
    L"Cabbage=000001836BED9268, 10, 3\r\n"
    L"Garden Peas=000001836BED92A8, 10, 3\r\n"
    L"Honey Bottle=000001836BED92C0, 15, 0\r\n"
    L"Rotten Meat=000001836BED9278, 5, 0, last\r\n";

std::wstring g_path;

std::wstring Str(const wchar_t* sec, const wchar_t* key, const wchar_t* def) {
    wchar_t buf[256];
    GetPrivateProfileStringW(sec, key, def, buf, 256, g_path.c_str());
    return buf;
}

float Float(const wchar_t* sec, const wchar_t* key, float def, float lo, float hi) {
    std::wstring s = Str(sec, key, L"");
    if (s.empty()) return def;
    wchar_t* end = nullptr;
    double v = std::wcstod(s.c_str(), &end);
    if (end == s.c_str() || !(v >= lo && v <= hi)) {
        LOG("config: [%ls] %ls='%ls' is invalid or out of range (%g-%g); using %g", sec, key, s.c_str(), lo, hi, def);
        return def;
    }
    return static_cast<float>(v);
}

bool Bool(const wchar_t* sec, const wchar_t* key, bool def) {
    return Float(sec, key, def ? 1.0f : 0.0f, 0.0f, 1.0f) != 0.0f;
}

unsigned Color(const wchar_t* sec, const wchar_t* key, unsigned def) {
    std::wstring s = Str(sec, key, L"");
    if (s.size() != 6) {
        if (!s.empty()) LOG("config: [%ls] %ls='%ls' is not RRGGBB; using default", sec, key, s.c_str());
        return def;
    }
    wchar_t* end = nullptr;
    unsigned long v = std::wcstoul(s.c_str(), &end, 16);
    return (end && *end == 0) ? static_cast<unsigned>(v) : def;
}

// Named keys besides letters, digits and F1-F24 (the first name of a key is the one shown on screen).
struct NamedKey {
    const wchar_t* name;
    int vk;
};
const NamedKey kNamedKeys[] = {
    {L"Up", VK_UP},         {L"Down", VK_DOWN},         {L"Left", VK_LEFT},       {L"Right", VK_RIGHT},
    {L"Insert", VK_INSERT}, {L"Ins", VK_INSERT},        {L"Delete", VK_DELETE},   {L"Del", VK_DELETE},
    {L"Home", VK_HOME},     {L"End", VK_END},           {L"PageUp", VK_PRIOR},    {L"PageDown", VK_NEXT},
    {L"Tab", VK_TAB},       {L"Enter", VK_RETURN},      {L"Backspace", VK_BACK},  {L"Space", VK_SPACE},
    {L"Shift", VK_SHIFT},   {L"Ctrl", VK_CONTROL},      {L"Alt", VK_MENU},
    {L"LButton", VK_LBUTTON}, {L"LeftMouse", VK_LBUTTON}, {L"RButton", VK_RBUTTON}, {L"RightMouse", VK_RBUTTON},
    {L"MButton", VK_MBUTTON}, {L"MiddleMouse", VK_MBUTTON}, {L"Mouse4", VK_XBUTTON1}, {L"Mouse5", VK_XBUTTON2},
};

int ParseKey(const std::wstring& raw) {
    std::wstring s;
    for (wchar_t c : raw) if (c != L' ') s += static_cast<wchar_t>(towupper(c));
    for (const NamedKey& k : kNamedKeys)
        if (_wcsicmp(s.c_str(), k.name) == 0) return k.vk;
    if (s.size() == 4 && s.rfind(L"NUM", 0) == 0 && s[3] >= L'0' && s[3] <= L'9') return VK_NUMPAD0 + (s[3] - L'0');
    if (s.size() == 1 && ((s[0] >= L'A' && s[0] <= L'Z') || (s[0] >= L'0' && s[0] <= L'9'))) return s[0];
    if (s.size() >= 2 && s[0] == L'F') {
        int n = _wtoi(s.c_str() + 1);
        if (n >= 1 && n <= 24) return VK_F1 + n - 1;
    }
    if (s.rfind(L"0X", 0) == 0) {
        int v = static_cast<int>(std::wcstol(s.c_str() + 2, nullptr, 16));
        if (v > 0 && v < 256) return v;
    }
    return 0;
}

// A comma-separated list of key names ("LButton, RButton, F"); empty = none. Unknown names are logged and skipped.
std::vector<int> KeyList(const wchar_t* sec, const wchar_t* key, const std::vector<int>& def) {
    const std::wstring s = Str(sec, key, L"\x1");
    if (s == L"\x1") return def;  // not in the file
    std::vector<int> out;
    size_t at = 0;
    while (at <= s.size()) {
        const size_t comma = s.find(L',', at);
        const std::wstring part = s.substr(at, comma == std::wstring::npos ? std::wstring::npos : comma - at);
        std::wstring trimmed;
        for (wchar_t c : part) if (c != L' ' && c != L'\t') trimmed += c;
        if (!trimmed.empty()) {
            if (const int vk = ParseKey(trimmed)) out.push_back(vk);
            else LOG("config: [%ls] %ls: '%ls' is not a key name; skipped", sec, key, trimmed.c_str());
        }
        if (comma == std::wstring::npos) break;
        at = comma + 1;
    }
    return out;
}

std::wstring Trim(const std::wstring& s);

// A hex item ID (like 000001836BEE04C4); a bad or empty value keeps `def` (logged).
unsigned long long HexId(const wchar_t* sec, const wchar_t* key, unsigned long long def) {
    const std::wstring s = Trim(Str(sec, key, L""));
    if (s.empty()) return def;
    wchar_t* end = nullptr;
    const unsigned long long v = std::wcstoull(s.c_str(), &end, 16);
    if (v && end && *end == 0) return v;
    LOG("config: [%ls] %ls='%ls' is not a hex item ID; using the default", sec, key, s.c_str());
    return def;
}

// A gamepad button name (include\PadButtons.h); "None" = no button. A bad value keeps `def` (logged).
unsigned PadButton(const wchar_t* sec, const wchar_t* key, unsigned def) {
    const std::wstring s = Str(sec, key, L"\x1");
    if (s == L"\x1") return def;  // not in the file
    unsigned bit = 0;
    std::string name;
    for (wchar_t c : s) name += static_cast<char>(c < 128 ? c : '?');
    if (padbuttons::Parse(name, bit)) return bit;
    LOG("config: [%ls] %ls='%ls' is not a gamepad button name; using %s", sec, key, s.c_str(), padbuttons::Name(def));
    return def;
}

int Key(const wchar_t* sec, const wchar_t* key, int def) {
    std::wstring s = Str(sec, key, L"");
    if (s.empty()) return def;
    int vk = ParseKey(s);
    if (!vk) {
        LOG("config: [%ls] %ls='%ls' is not a key name; using default", sec, key, s.c_str());
        return def;
    }
    return vk;
}

std::string Utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring Trim(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t"), b = s.find_last_not_of(L" \t");
    return a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
}

// The default ini, split into sections (block text plus its key=value lines).
struct DefaultSection {
    std::wstring name;
    std::wstring block;  // "[Name]\r\n" + comments + keys
    std::vector<std::pair<std::wstring, std::wstring>> keys;
};

std::vector<DefaultSection> DefaultSections() {
    std::vector<DefaultSection> out;
    const std::wstring all = kDefaultIni;
    size_t pos = 0;
    while (pos < all.size()) {
        size_t end = all.find(L"\r\n", pos);
        if (end == std::wstring::npos) end = all.size();
        const std::wstring line = all.substr(pos, end - pos);
        pos = end + 2;
        if (line.size() > 2 && line.front() == L'[' && line.back() == L']') {
            out.push_back({line.substr(1, line.size() - 2), line + L"\r\n", {}});
        } else if (!out.empty()) {
            if (line.empty()) continue;
            out.back().block += line + L"\r\n";
            size_t eq = line.find(L'=');
            if (line[0] != L';' && eq != std::wstring::npos) out.back().keys.push_back({line.substr(0, eq), line.substr(eq + 1)});
        }
    }
    return out;
}

// Adds settings that newer versions introduced to an existing ini, without changing any value
// already there: whole missing sections are appended with their comments, missing keys are added.
// [Food] is left alone once it exists (removing a food from it is a valid choice).
void AddMissingSettings() {
    wchar_t names[4096] = {};
    GetPrivateProfileSectionNamesW(names, 4096, g_path.c_str());
    auto has = [&](const std::wstring& sec) {
        for (const wchar_t* p = names; *p; p += std::wcslen(p) + 1)
            if (_wcsicmp(p, sec.c_str()) == 0) return true;
        return false;
    };
    std::wstring append;
    int keysAdded = 0;
    std::vector<std::wstring> sectionsAdded;
    for (const DefaultSection& s : DefaultSections()) {
        if (!has(s.name)) {
            append += L"\r\n" + s.block;
            sectionsAdded.push_back(s.name);
            continue;
        }
        if (s.name == L"Food" || s.name == L"Spoilage") continue;  // their item lines are the player's choice
        for (const auto& [key, value] : s.keys) {
            wchar_t buf[8];
            GetPrivateProfileStringW(s.name.c_str(), key.c_str(), L"\x1", buf, 8, g_path.c_str());
            if (buf[0] == L'\x1' && buf[1] == 0) {
                WritePrivateProfileStringW(s.name.c_str(), key.c_str(), value.c_str(), g_path.c_str());
                ++keysAdded;
            }
        }
    }
    if (!append.empty()) {
        // Read, add, write to a temporary file, then swap it in (never truncate the original first).
        std::wstring text;
        if (FILE* f = nullptr; _wfopen_s(&f, g_path.c_str(), L"rb") == 0 && f) {
            unsigned char bom[2] = {};
            if (std::fread(bom, 1, 2, f) == 2 && bom[0] == 0xFF && bom[1] == 0xFE) {
                wchar_t chunk[1024];
                size_t n;
                while ((n = std::fread(chunk, sizeof(wchar_t), 1024, f)) > 0) text.append(chunk, n);
            }
            std::fclose(f);
        }
        if (text.empty()) {
            LOG("config: Survival.ini is not UTF-16; new sections not added (delete it to get a fresh one)");
            return;
        }
        if (text.size() < 2 || text.substr(text.size() - 2) != L"\r\n") text += L"\r\n";
        text += append;
        const std::wstring tmp = g_path + L".tmp";
        FILE* f = nullptr;
        if (_wfopen_s(&f, tmp.c_str(), L"wb") == 0 && f) {
            const unsigned char bom[] = {0xFF, 0xFE};
            bool ok = std::fwrite(bom, 1, 2, f) == 2 && std::fwrite(text.data(), sizeof(wchar_t), text.size(), f) == text.size();
            ok = std::fclose(f) == 0 && ok;
            if (ok && MoveFileExW(tmp.c_str(), g_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                std::wstring list;
                for (const auto& n : sectionsAdded) list += (list.empty() ? L"" : L", ") + n;
                LOG("config: added new section(s) to Survival.ini: %ls", list.c_str());
            } else {
                LOG("config: could not add new sections to Survival.ini (%lu)", GetLastError());
            }
        }
    }
    if (keysAdded) LOG("config: added %d new setting(s) to existing sections of Survival.ini", keysAdded);
}

// "Name=ID, food, drink[, last]" lines -> food table. Invalid lines are logged and skipped.
std::vector<FoodItem> ParseFoods(const std::vector<std::wstring>& lines) {
    std::vector<FoodItem> out;
    for (const std::wstring& raw : lines) {
        const std::wstring line = Trim(raw);
        if (line.empty() || line[0] == L';') continue;
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::vector<std::wstring> parts;
        std::wstring rest = line.substr(eq + 1);
        for (size_t a = 0;;) {
            size_t c = rest.find(L',', a);
            parts.push_back(Trim(rest.substr(a, c == std::wstring::npos ? std::wstring::npos : c - a)));
            if (c == std::wstring::npos) break;
            a = c + 1;
        }
        FoodItem item{Utf8(Trim(line.substr(0, eq))), 0, 0, 0, false};
        wchar_t* end = nullptr;
        bool ok = parts.size() >= 3;
        if (ok) item.id = std::wcstoull(parts[0].c_str(), &end, 16), ok = end && *end == 0 && item.id;
        if (ok) item.food = static_cast<float>(std::wcstod(parts[1].c_str(), &end)), ok = end && *end == 0;
        if (ok) item.drink = static_cast<float>(std::wcstod(parts[2].c_str(), &end)), ok = end && *end == 0;
        if (ok && parts.size() >= 4) item.lastResort = _wcsicmp(parts[3].c_str(), L"last") == 0;
        if (!ok || item.food < -100 || item.food > 100 || item.drink < -100 || item.drink > 100) {
            LOG("config: [Food] line '%ls' is not 'Name=ID, Food, Drink[, last]'; skipped", line.c_str());
            continue;
        }
        out.push_back(item);
    }
    return out;
}

// Food names changed after release, so an ini kept from then shows the new name too
// ("Animal Meat" before 0.2.1; the game calls the item Raw Meat).
// Old name -> new name. Keep in step with NewFoodName (the Mod Menu's "Restore defaults" uses this list).
constexpr std::pair<const char*, const char*> kOldFoodNames[] = {{"Animal Meat", "Raw Meat"}};

std::string NewFoodName(const std::string& name) {
    for (const auto& [old, now] : kOldFoodNames)
        if (_stricmp(name.c_str(), old) == 0) return now;
    return name;
}

std::vector<FoodItem> LoadFoods() {
    std::vector<std::wstring> lines;
    std::vector<wchar_t> buf(32768);
    DWORD n = GetPrivateProfileSectionW(L"Food", buf.data(), static_cast<DWORD>(buf.size()), g_path.c_str());
    for (const wchar_t* p = buf.data(); p < buf.data() + n && *p; p += std::wcslen(p) + 1) lines.push_back(p);
    if (!lines.empty()) {
        std::vector<FoodItem> foods = ParseFoods(lines);
        for (FoodItem& f : foods) f.name = NewFoodName(f.name);
        return foods;
    }
    for (const DefaultSection& s : DefaultSections())  // no [Food] in the file: built-in table
        if (s.name == L"Food")
            for (const auto& [key, value] : s.keys) lines.push_back(key + L"=" + value);
    return ParseFoods(lines);
}

// [Spoilage]: Enabled, ShareLost, RotsInto, then "Food name=minutes[, rots]" lines (names from [Food]).
void LoadSpoilage(Config& c) {
    c.spoils.clear();  // read again after a change in the Mod Menu: start from nothing
    c.spoilRotsInto = Utf8(Trim(Str(L"Spoilage", L"RotsInto", L"Rotten Meat")));
    auto idOf = [&](const std::string& name) -> unsigned long long {
        for (const FoodItem& f : c.foods)
            if (_stricmp(f.name.c_str(), name.c_str()) == 0) return f.id;
        return 0;
    };
    c.spoilRotsIntoId = idOf(c.spoilRotsInto);
    std::vector<std::wstring> lines;
    std::vector<wchar_t> buf(32768);
    DWORD n = GetPrivateProfileSectionW(L"Spoilage", buf.data(), static_cast<DWORD>(buf.size()), g_path.c_str());
    for (const wchar_t* p = buf.data(); p < buf.data() + n && *p; p += std::wcslen(p) + 1) lines.push_back(p);
    for (const std::wstring& raw : lines) {
        const std::wstring line = Trim(raw);
        const size_t eq = line.find(L'=');
        if (line.empty() || line[0] == L';' || eq == std::wstring::npos) continue;
        const std::wstring key = Trim(line.substr(0, eq));
        if (!_wcsicmp(key.c_str(), L"Enabled") || !_wcsicmp(key.c_str(), L"ShareLost") || !_wcsicmp(key.c_str(), L"RotsInto")) continue;
        std::wstring rest = line.substr(eq + 1);
        const size_t comma = rest.find(L',');
        SpoilRule r{NewFoodName(Utf8(key)), 0, 0, false};
        wchar_t* end = nullptr;
        const std::wstring num = Trim(rest.substr(0, comma));
        r.minutes = static_cast<float>(std::wcstod(num.c_str(), &end));
        r.rots = comma != std::wstring::npos && !_wcsicmp(Trim(rest.substr(comma + 1)).c_str(), L"rots");
        r.id = idOf(r.name);
        if (!end || *end || r.minutes < 0.1f || !r.id) {
            LOG("config: [Spoilage] line '%ls' is not 'Food name=minutes[, rots]' with a name from [Food]; skipped", line.c_str());
            continue;
        }
        c.spoils.push_back(r);
    }
    LOG("config: %zu food(s) spoil%s", c.spoils.size(), c.spoilage ? "" : " (spoilage is off)");
    if (!c.spoilRotsIntoId) LOG("config: [Spoilage] RotsInto='%s' is not in [Food]; rotting foods just vanish", c.spoilRotsInto.c_str());
}


// ---- The single-value settings (see config.h): each is read, written and shown in the menu from its entry here.
// Ranges: a value outside lo..hi in the ini is logged and the default is used.
const std::vector<Setting> kSettings = {
    {.section = L"General", .key = L"PauseWhenUnfocused", .kind = Kind::Bool, .b = &Config::pauseWhenUnfocused},
    {.section = L"General", .key = L"PauseInMenus", .kind = Kind::Bool, .b = &Config::pauseInMenus},
    {.section = L"Saves", .key = L"RestoreOnDeath", .kind = Kind::Bool, .b = &Config::restoreOnDeath},
    {.section = L"Keys", .key = L"ToggleHud", .kind = Kind::Key, .i = &Config::keyToggleHud},
    {.section = L"Drain", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::needs},
    {.section = L"Drain", .key = L"FoodHours", .kind = Kind::Float, .f = &Config::foodHours, .lo = 0.0001f, .hi = 1000},
    {.section = L"Drain", .key = L"DrinkHours", .kind = Kind::Float, .f = &Config::drinkHours, .lo = 0.0001f, .hi = 1000},
    {.section = L"Drain", .key = L"EnergyHours", .kind = Kind::Float, .f = &Config::energyHours, .lo = 0.0001f, .hi = 1000},
    {.section = L"Effects", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::effects},
    {.section = L"Effects", .key = L"LowAt", .kind = Kind::Float, .f = &Config::effLowAt, .lo = 0, .hi = 100},
    {.section = L"Effects", .key = L"DamageWhenHungry", .kind = Kind::Float, .f = &Config::effDamageWhenHungry, .lo = 0.01f, .hi = 10},
    {.section = L"Effects", .key = L"DamageWhenStarving", .kind = Kind::Float, .f = &Config::effDamageWhenStarving, .lo = 0.01f, .hi = 10},
    {.section = L"Effects", .key = L"HealingWhenHungry", .kind = Kind::Float, .f = &Config::effHealingWhenHungry, .lo = 0, .hi = 10},
    {.section = L"Effects", .key = L"NoHealingWhenStarving", .kind = Kind::Bool, .b = &Config::effNoHealingWhenStarving},
    {.section = L"Effects", .key = L"StarvingHealthLoss", .kind = Kind::Float, .f = &Config::effStarvingHealthLoss, .lo = 0, .hi = 1000},
    {.section = L"Effects", .key = L"StarvingHealthFloor", .kind = Kind::Float, .f = &Config::effStarvingHealthFloor, .lo = 0, .hi = 100},
    {.section = L"Effects", .key = L"AdrenalineWhenThirsty", .kind = Kind::Float, .f = &Config::effAdrenalineWhenThirsty, .lo = 0, .hi = 10},
    {.section = L"Effects", .key = L"AdrenalineWhenParched", .kind = Kind::Float, .f = &Config::effAdrenalineWhenParched, .lo = 0, .hi = 10},
    {.section = L"Effects", .key = L"TiredAt", .kind = Kind::Float, .f = &Config::effTiredAt, .lo = 0, .hi = 100},
    {.section = L"Effects", .key = L"SpeedWhenTired", .kind = Kind::Float, .f = &Config::effSpeedWhenTired, .lo = 0.1f, .hi = 2},
    {.section = L"Effects", .key = L"SpeedWhenExhausted", .kind = Kind::Float, .f = &Config::effSpeedWhenExhausted, .lo = 0.1f, .hi = 2},
    {.section = L"Meditation", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::meditation},
    {.section = L"Meditation", .key = L"EnergyPerMeditation", .kind = Kind::Float, .f = &Config::medEnergyPerMeditation, .lo = -100, .hi = 100},
    {.section = L"Meditation", .key = L"EnergyPerSecond", .kind = Kind::Float, .f = &Config::medEnergyPerSecond, .lo = -100, .hi = 100},
    {.section = L"Meditation", .key = L"FoodPerSecond", .kind = Kind::Float, .f = &Config::medFoodPerSecond, .lo = -100, .hi = 100},
    {.section = L"Meditation", .key = L"DrinkPerSecond", .kind = Kind::Float, .f = &Config::medDrinkPerSecond, .lo = -100, .hi = 100},
    {.section = L"Meditation", .key = L"KeepFood", .kind = Kind::Float, .f = &Config::medKeepFood, .lo = 0, .hi = 100},
    {.section = L"Meditation", .key = L"KeepDrink", .kind = Kind::Float, .f = &Config::medKeepDrink, .lo = 0, .hi = 100},
    {.section = L"Meditation", .key = L"MaxSeconds", .kind = Kind::Float, .f = &Config::medMaxSeconds, .lo = 0, .hi = 3600},
    {.section = L"Eating", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::eating},
    {.section = L"Eating", .key = L"EatKey", .kind = Kind::Key, .i = &Config::keyEat},
    {.section = L"Eating", .key = L"DrinkKey", .kind = Kind::Key, .i = &Config::keyDrink},
    {.section = L"Gamepad", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::padEnabled},
    {.section = L"Gamepad", .key = L"Hold", .kind = Kind::Pad, .i = &Config::padHold},
    {.section = L"Gamepad", .key = L"Eat", .kind = Kind::Pad, .i = &Config::padEat},
    {.section = L"Gamepad", .key = L"Drink", .kind = Kind::Pad, .i = &Config::padDrink},
    {.section = L"Shop", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::shop},
    {.section = L"Shop", .key = L"FoodPrice", .kind = Kind::Int, .i = &Config::shopFoodPrice, .lo = 1, .hi = 100000},
    {.section = L"Shop", .key = L"DrinkPrice", .kind = Kind::Int, .i = &Config::shopDrinkPrice, .lo = 1, .hi = 100000},
    {.section = L"Shop", .key = L"StockFood", .kind = Kind::Int, .i = &Config::shopStockFood, .lo = 0, .hi = 9999},
    {.section = L"Shop", .key = L"StockDrink", .kind = Kind::Int, .i = &Config::shopStockDrink, .lo = 0, .hi = 9999},
    {.section = L"Shop", .key = L"RestockMinutes", .kind = Kind::Float, .f = &Config::shopRestockMinutes, .lo = 0.1f, .hi = 100000},
    {.section = L"Shop", .key = L"RestockTravelKm", .kind = Kind::Float, .f = &Config::shopRestockTravelKm, .lo = 0, .hi = 100000},
    {.section = L"Shop", .key = L"RestockMeditation", .kind = Kind::Bool, .b = &Config::shopRestockMeditation},
    {.section = L"Shop", .key = L"Popup", .kind = Kind::Bool, .b = &Config::shopPopup},
    {.section = L"ShopHUD", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::shopHud},
    {.section = L"ShopHUD", .key = L"Clickable", .kind = Kind::Bool, .b = &Config::shopHudClickable},
    {.section = L"Travel", .key = L"AllowFastTravel", .kind = Kind::Bool, .b = &Config::allowFastTravel},
    {.section = L"Travel", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::travel},
    {.section = L"Travel", .key = L"RangeKmAtLevel1", .kind = Kind::Float, .f = &Config::travelRangeKmAtLevel1, .lo = 0.1f, .hi = 1000},
    {.section = L"Travel", .key = L"RangeKmAtMaxLevel", .kind = Kind::Float, .f = &Config::travelRangeKmAtMaxLevel, .lo = 0.1f, .hi = 1000},
    {.section = L"Travel", .key = L"MaxLevel", .kind = Kind::Int, .i = &Config::travelMaxLevel, .lo = 2, .hi = 1000},
    {.section = L"Travel", .key = L"FoodPerRange", .kind = Kind::Float, .f = &Config::travelFoodPerRange, .lo = 0, .hi = 1000},
    {.section = L"Travel", .key = L"DrinkPerRange", .kind = Kind::Float, .f = &Config::travelDrinkPerRange, .lo = 0, .hi = 1000},
    {.section = L"Travel", .key = L"EnergyPerRange", .kind = Kind::Float, .f = &Config::travelEnergyPerRange, .lo = 0, .hi = 1000},
    {.section = L"Travel", .key = L"MinMetres", .kind = Kind::Float, .f = &Config::travelMinMetres, .lo = 0, .hi = 100000},
    {.section = L"Torches", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::torchItems},
    {.section = L"Torches", .key = L"Popup", .kind = Kind::Bool, .b = &Config::torchPopup},
    {.section = L"Hunting", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::hunting},
    {.section = L"Hunting", .key = L"LeatherPerMeat", .kind = Kind::Float, .f = &Config::huntLeatherPerMeat, .lo = 0.1f, .hi = 1000},
    {.section = L"Hunting", .key = L"MaxMeat", .kind = Kind::Int, .i = &Config::huntMaxMeat, .lo = 1, .hi = 99},
    {.section = L"Hunting", .key = L"SkipWithDrachmae", .kind = Kind::Bool, .b = &Config::huntSkipWithMoney},
    {.section = L"Hunting", .key = L"Popup", .kind = Kind::Bool, .b = &Config::huntPopup},
    {.section = L"Spoilage", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::spoilage},
    {.section = L"Spoilage", .key = L"ShareLost", .kind = Kind::Float, .f = &Config::spoilShare, .lo = 0.01f, .hi = 1},
    {.section = L"Pack", .key = L"WaterSkin", .kind = Kind::Bool, .b = &Config::packWaterSkin},
    {.section = L"Pack", .key = L"WaterSkinSips", .kind = Kind::Int, .i = &Config::packWaterSkinSips, .lo = 1, .hi = 99},
    {.section = L"Pack", .key = L"SipDrink", .kind = Kind::Float, .f = &Config::packSipDrink, .lo = 0, .hi = 100},
    {.section = L"Pack", .key = L"RefillPrice", .kind = Kind::Int, .i = &Config::packRefillPrice, .lo = 1, .hi = 100000},
    {.section = L"Pack", .key = L"SwimRefill", .kind = Kind::Bool, .b = &Config::packSwimRefill},
    {.section = L"Pack", .key = L"WadingRefill", .kind = Kind::Bool, .b = &Config::packWadingRefill},
    {.section = L"Pack", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::pack},
    {.section = L"Pack", .key = L"Slots", .kind = Kind::Int, .i = &Config::packSlots, .lo = 1, .hi = 999},
    {.section = L"Pack", .key = L"EatFromPackFirst", .kind = Kind::Bool, .b = &Config::packEatFirst},
    {.section = L"Pack", .key = L"ShopBuysIntoPack", .kind = Kind::Bool, .b = &Config::packShopBuysIntoPack},
    {.section = L"Pack", .key = L"OpenKey", .kind = Kind::Key, .i = &Config::keyPackOpen},
    {.section = L"HUD", .key = L"Visible", .kind = Kind::Bool, .b = &Config::hudVisible},
    {.section = L"HUD", .key = L"StatusLines", .kind = Kind::Bool, .b = &Config::hudStatus},
    {.section = L"HUD", .key = L"WaterSkin", .kind = Kind::Bool, .b = &Config::hudWaterSkin},
    {.section = L"HUD", .key = L"WaterSkinSize", .kind = Kind::Float, .f = &Config::hudWaterSkinSize, .lo = 0.01f, .hi = 0.3f},
    {.section = L"HUD", .key = L"HideInMenus", .kind = Kind::Bool, .b = &Config::hudHideInMenus},
    {.section = L"HUD", .key = L"HideInShops", .kind = Kind::Bool, .b = &Config::hudHideInShops},
    {.section = L"HUD", .key = L"HideInDialogues", .kind = Kind::Bool, .b = &Config::hudHideInDialogues},
    {.section = L"HUD", .key = L"HideWhileLoading", .kind = Kind::Bool, .b = &Config::hudHideWhileLoading},
    {.section = L"HUD", .key = L"X", .kind = Kind::Float, .f = &Config::hudX, .lo = 0, .hi = 1},
    {.section = L"HUD", .key = L"Y", .kind = Kind::Float, .f = &Config::hudY, .lo = 0, .hi = 1},
    {.section = L"HUD", .key = L"BarWidth", .kind = Kind::Float, .f = &Config::hudBarWidth, .lo = 0.01f, .hi = 1},
    {.section = L"HUD", .key = L"BarHeight", .kind = Kind::Float, .f = &Config::hudBarHeight, .lo = 0.001f, .hi = 0.2f},
    {.section = L"HUD", .key = L"Spacing", .kind = Kind::Float, .f = &Config::hudSpacing, .lo = 0.001f, .hi = 0.3f},
    {.section = L"HUD", .key = L"IconSize", .kind = Kind::Float, .f = &Config::hudIconSize, .lo = 0.002f, .hi = 0.2f},
    {.section = L"HUD", .key = L"FontSize", .kind = Kind::Float, .f = &Config::hudFontSize, .lo = 0.005f, .hi = 0.1f},
    {.section = L"HUD", .key = L"BackgroundAlpha", .kind = Kind::Float, .f = &Config::hudBackgroundAlpha, .lo = 0, .hi = 1},
    {.section = L"HUD", .key = L"LowThreshold", .kind = Kind::Float, .f = &Config::hudLowThreshold, .lo = 0, .hi = 100},
    {.section = L"HUD", .key = L"ToastSeconds", .kind = Kind::Float, .f = &Config::hudToastSeconds, .lo = 0, .hi = 60},
    {.section = L"HUD", .key = L"FoodColor", .kind = Kind::Color, .u = &Config::hudFoodColor},
    {.section = L"HUD", .key = L"DrinkColor", .kind = Kind::Color, .u = &Config::hudDrinkColor},
    {.section = L"HUD", .key = L"EnergyColor", .kind = Kind::Color, .u = &Config::hudEnergyColor},
    {.section = L"HUD", .key = L"TextColor", .kind = Kind::Color, .u = &Config::hudTextColor},
    {.section = L"General", .key = L"Enabled", .kind = Kind::Bool, .b = &Config::enabled},
    {.section = L"Saves", .key = L"PerSave", .kind = Kind::Bool, .b = &Config::perSave},
    {.section = L"Saves", .key = L"MinSaveBytes", .kind = Kind::UInt, .u = &Config::minSaveBytes, .lo = 1024, .hi = 1e8f},
    {.section = L"Saves", .key = L"LoadQuietMs", .kind = Kind::UInt, .u = &Config::loadQuietMs, .lo = 100, .hi = 30000},
    {.section = L"HUD", .key = L"LabelWidth", .kind = Kind::Float, .f = &Config::hudLabelWidth, .lo = 0, .hi = 0.5f},
    {.section = L"HUD", .key = L"LowPulseMin", .kind = Kind::Float, .f = &Config::hudLowPulseMin, .lo = 0, .hi = 1},
    {.section = L"HUD", .key = L"LowPulseSpeed", .kind = Kind::Float, .f = &Config::hudLowPulseSpeed, .lo = 0, .hi = 50},
    {.section = L"HUD", .key = L"BarBackgroundColor", .kind = Kind::Color, .u = &Config::hudBarBackgroundColor},
    {.section = L"HUD", .key = L"EmptyFlashColor", .kind = Kind::Color, .u = &Config::hudEmptyFlashColor},
    {.section = L"HUD", .key = L"EmptyFlashSpeed", .kind = Kind::Float, .f = &Config::hudEmptyFlashSpeed, .lo = 0, .hi = 50},
    {.section = L"HUD", .key = L"LoadingMinSeconds", .kind = Kind::Float, .f = &Config::hudLoadingMinSeconds, .lo = 0, .hi = 600},
    {.section = L"HUD", .key = L"LoadingEndDelay", .kind = Kind::Float, .f = &Config::hudLoadingEndDelay, .lo = 0, .hi = 30},
    {.section = L"Keys", .key = L"DebugEat", .kind = Kind::Key, .i = &Config::keyDebugEat},
    {.section = L"Keys", .key = L"DebugDrink", .kind = Kind::Key, .i = &Config::keyDebugDrink},
    {.section = L"Keys", .key = L"DebugRefill", .kind = Kind::Key, .i = &Config::keyDebugRefill},
    {.section = L"Meditation", .key = L"MinSeconds", .kind = Kind::Float, .f = &Config::medMinSeconds, .lo = 0, .hi = 600},
    {.section = L"Meditation", .key = L"BonusSeconds", .kind = Kind::Float, .f = &Config::medBonusSeconds, .lo = 0, .hi = 120},
    {.section = L"Travel", .key = L"DrainDelaySeconds", .kind = Kind::Float, .f = &Config::travelDrainDelaySeconds, .lo = 0, .hi = 60},
    {.section = L"Travel", .key = L"DrainSeconds", .kind = Kind::Float, .f = &Config::travelDrainSeconds, .lo = 0, .hi = 60},
    {.section = L"ShopHUD", .key = L"HideOnPages", .kind = Kind::Bool, .b = &Config::shopHudHideOnPages},
    {.section = L"ShopHUD", .key = L"PixelCheck", .kind = Kind::Bool, .b = &Config::shopHudPixelCheck},
    {.section = L"ShopHUD", .key = L"Check1X", .kind = Kind::Float, .f = &Config::shopHudCheck1X, .lo = 0, .hi = 1},
    {.section = L"ShopHUD", .key = L"Check1Y", .kind = Kind::Float, .f = &Config::shopHudCheck1Y, .lo = 0, .hi = 1},
    {.section = L"ShopHUD", .key = L"Check2X", .kind = Kind::Float, .f = &Config::shopHudCheck2X, .lo = 0, .hi = 1},
    {.section = L"ShopHUD", .key = L"Check2Y", .kind = Kind::Float, .f = &Config::shopHudCheck2Y, .lo = 0, .hi = 1},
    {.section = L"ShopHUD", .key = L"GameX", .kind = Kind::Float, .f = &Config::shopHudGameX, .lo = 0, .hi = 1},
    {.section = L"ShopHUD", .key = L"GameColumnStep", .kind = Kind::Float, .f = &Config::shopHudGameColumnStep, .lo = 0.01f, .hi = 1},
    {.section = L"ShopHUD", .key = L"GameColumns", .kind = Kind::Int, .i = &Config::shopHudGameColumns, .lo = 0, .hi = 10},
    {.section = L"ShopHUD", .key = L"GameRows", .kind = Kind::Int, .i = &Config::shopHudGameRows, .lo = 0, .hi = 10},
    {.section = L"ShopHUD", .key = L"X", .kind = Kind::Float, .f = &Config::shopHudX, .lo = 0, .hi = 1},
    {.section = L"ShopHUD", .key = L"Y", .kind = Kind::Float, .f = &Config::shopHudY, .lo = 0, .hi = 1},
    {.section = L"ShopHUD", .key = L"Width", .kind = Kind::Float, .f = &Config::shopHudWidth, .lo = 0.02f, .hi = 1},
    {.section = L"ShopHUD", .key = L"TileHeight", .kind = Kind::Float, .f = &Config::shopHudTileHeight, .lo = 0.02f, .hi = 1},
    {.section = L"ShopHUD", .key = L"Gap", .kind = Kind::Float, .f = &Config::shopHudGap, .lo = 0, .hi = 0.5f},
    {.section = L"ShopHUD", .key = L"IconSize", .kind = Kind::Float, .f = &Config::shopHudIconSize, .lo = 0.005f, .hi = 0.5f},
    {.section = L"ShopHUD", .key = L"FontSize", .kind = Kind::Float, .f = &Config::shopHudFontSize, .lo = 0.005f, .hi = 0.1f},
    {.section = L"ShopHUD", .key = L"InfoFontSize", .kind = Kind::Float, .f = &Config::shopHudInfoFontSize, .lo = 0.005f, .hi = 0.1f},
    {.section = L"ShopHUD", .key = L"BackgroundAlpha", .kind = Kind::Float, .f = &Config::shopHudAlpha, .lo = 0, .hi = 1},
    {.section = L"ShopHUD", .key = L"OuterColor", .kind = Kind::Color, .u = &Config::shopHudOuterColor},
    {.section = L"ShopHUD", .key = L"PanelColor", .kind = Kind::Color, .u = &Config::shopHudPanelColor},
    {.section = L"ShopHUD", .key = L"BorderColor", .kind = Kind::Color, .u = &Config::shopHudBorderColor},
    {.section = L"ShopHUD", .key = L"HoverColor", .kind = Kind::Color, .u = &Config::shopHudHoverColor},
    {.section = L"ShopHUD", .key = L"IconColor", .kind = Kind::Color, .u = &Config::shopHudIconColor},
    {.section = L"ShopHUD", .key = L"TitleColor", .kind = Kind::Color, .u = &Config::shopHudTitleColor},
    {.section = L"ShopHUD", .key = L"InfoColor", .kind = Kind::Color, .u = &Config::shopHudInfoColor},
    {.section = L"ShopHUD", .key = L"SoldOutColor", .kind = Kind::Color, .u = &Config::shopHudSoldOutColor},
    {.section = L"Hunting", .key = L"MaxLeather", .kind = Kind::Int, .i = &Config::huntMaxLeather, .lo = 1, .hi = 100000},
    {.section = L"Hunting", .key = L"CheckSeconds", .kind = Kind::Float, .f = &Config::huntCheckSeconds, .lo = 0.2f, .hi = 60},
    {.section = L"Pack", .key = L"UpKey", .kind = Kind::Key, .i = &Config::keyPackUp},
    {.section = L"Pack", .key = L"DownKey", .kind = Kind::Key, .i = &Config::keyPackDown},
    {.section = L"Pack", .key = L"UseKey", .kind = Kind::Key, .i = &Config::keyPackUse},
    {.section = L"Pack", .key = L"TakeOutKey", .kind = Kind::Key, .i = &Config::keyPackTakeOut},
    {.section = L"Pack", .key = L"DropKey", .kind = Kind::Key, .i = &Config::keyPackDrop},
    {.section = L"Pack", .key = L"StoreKey", .kind = Kind::Key, .i = &Config::keyPackStore},
    {.section = L"PackHUD", .key = L"X", .kind = Kind::Float, .f = &Config::packX, .lo = 0, .hi = 1},
    {.section = L"PackHUD", .key = L"Y", .kind = Kind::Float, .f = &Config::packY, .lo = 0, .hi = 1},
    {.section = L"PackHUD", .key = L"Width", .kind = Kind::Float, .f = &Config::packWidth, .lo = 0.05f, .hi = 1},
    {.section = L"PackHUD", .key = L"RowHeight", .kind = Kind::Float, .f = &Config::packRowHeight, .lo = 0.005f, .hi = 0.2f},
    {.section = L"PackHUD", .key = L"FontSize", .kind = Kind::Float, .f = &Config::packFontSize, .lo = 0.005f, .hi = 0.1f},
    {.section = L"PackHUD", .key = L"MaxRows", .kind = Kind::Int, .i = &Config::packMaxRows, .lo = 1, .hi = 40},
    {.section = L"PackHUD", .key = L"BackgroundAlpha", .kind = Kind::Float, .f = &Config::packBackgroundAlpha, .lo = 0, .hi = 1},
    {.section = L"PackHUD", .key = L"SelectColor", .kind = Kind::Color, .u = &Config::packSelectColor},
    {.section = L"PackHUD", .key = L"HintColor", .kind = Kind::Color, .u = &Config::packHintColor},
    {.section = L"Debug", .key = L"DebugKeys", .kind = Kind::Bool, .b = &Config::debugKeys},
    {.section = L"Debug", .key = L"DebugAmount", .kind = Kind::Float, .f = &Config::debugAmount, .lo = 0, .hi = 100},
    {.section = L"Debug", .key = L"SaveToasts", .kind = Kind::Bool, .b = &Config::saveToasts},
    {.section = L"Debug", .key = L"PlayerLog", .kind = Kind::Bool, .b = &Config::playerLog},
    {.section = L"Debug", .key = L"PlayerLogSeconds", .kind = Kind::Float, .f = &Config::playerLogSeconds, .lo = 0, .hi = 3600},
    {.section = L"Debug", .key = L"SettleAfterLoadingSeconds", .kind = Kind::Float, .f = &Config::settleAfterLoadingSeconds, .lo = 0, .hi = 60},
};

void Read(const Setting& s, Config& c) {
    switch (s.kind) {
        case Kind::Bool: c.*s.b = Bool(s.section, s.key, c.*s.b); break;
        case Kind::Float: c.*s.f = Float(s.section, s.key, c.*s.f, s.lo, s.hi); break;
        case Kind::Int: c.*s.i = static_cast<int>(Float(s.section, s.key, static_cast<float>(c.*s.i), s.lo, s.hi)); break;
        case Kind::UInt: c.*s.u = static_cast<unsigned>(Float(s.section, s.key, static_cast<float>(c.*s.u), s.lo, s.hi)); break;
        case Kind::Color: c.*s.u = Color(s.section, s.key, c.*s.u); break;
        case Kind::Key: c.*s.i = Key(s.section, s.key, c.*s.i); break;
        case Kind::Pad: c.*s.i = static_cast<int>(PadButton(s.section, s.key, static_cast<unsigned>(c.*s.i))); break;
    }
}

std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
}  // namespace

Config Load(const std::wstring& path) {
    g_path = path;
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        FILE* f = nullptr;
        if (_wfopen_s(&f, path.c_str(), L"wb") == 0 && f) {
            const unsigned char bom[] = {0xFF, 0xFE};  // UTF-16 LE so GetPrivateProfileString reads it natively
            std::fwrite(bom, 1, 2, f);
            std::fwrite(kDefaultIni, sizeof(wchar_t), std::wcslen(kDefaultIni), f);
            std::fclose(f);
            LOG("config: wrote default Survival.ini");
        }
    } else {
        AddMissingSettings();
    }
    Config c;
    for (const Setting& s : kSettings) Read(s, c);

    {
        const std::wstring labels = Str(L"HUD", L"Labels", L"icons");
        c.hudLabels = _wcsicmp(labels.c_str(), L"none") == 0 ? 0 : _wcsicmp(labels.c_str(), L"words") == 0 ? 1 : 2;
    }
    {
        std::wstring font = Str(L"HUD", L"Font", c.hudFont.c_str());
        if (!font.empty() && font.find(L'\\') == std::wstring::npos && font.find(L'/') == std::wstring::npos) {
            wchar_t win[MAX_PATH];
            GetWindowsDirectoryW(win, MAX_PATH);
            font = std::wstring(win) + L"\\Fonts\\" + font;
        }
        c.hudFont = font;
    }

    c.effTiredBlockKeys = KeyList(L"Effects", L"TiredBlockKeys", c.effTiredBlockKeys);
    c.effExhaustedBlockKeys = KeyList(L"Effects", L"ExhaustedBlockKeys", c.effExhaustedBlockKeys);
    c.shopFoodItem = Utf8(Trim(Str(L"Shop", L"FoodItem", L"Bread")));
    c.shopDrinkItem = Utf8(Trim(Str(L"Shop", L"DrinkItem", L"")));
    c.huntLeatherId = HexId(L"Hunting", L"LeatherId", c.huntLeatherId);
    c.huntMeatId = HexId(L"Hunting", L"MeatId", c.huntMeatId);
    {
        std::wstring id = Str(L"Shop", L"CurrencyId", L"");
        wchar_t* end = nullptr;
        unsigned long long v = id.empty() ? 0 : std::wcstoull(id.c_str(), &end, 16);
        if (v && end && *end == 0) c.shopCurrencyId = v;
        else if (!id.empty()) LOG("config: [Shop] CurrencyId='%ls' is not a hex item ID; using Drachmae", id.c_str());
    }
    c.packWaterSkinName = Utf8(Trim(Str(L"Pack", L"WaterSkinName", L"Waterskin")));
    // "Water skin" was the default before 0.2.1: an ini kept from then gets the new spelling too.
    if (c.packWaterSkinName.empty() || c.packWaterSkinName == "Water skin") c.packWaterSkinName = "Waterskin";

    c.foods = LoadFoods();
    LOG("config: %zu food(s) in the [Food] table", c.foods.size());
    LoadSpoilage(c);

    // [Debug] and the test keys in [Keys] are for development only: not written into Survival.ini (add them by
    // hand to use them; the keys are listed in the developer notes).
    return c;
}
std::string KeyName(int vk) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num" + std::to_string(vk - VK_NUMPAD0);
    for (const NamedKey& k : kNamedKeys)
        if (k.vk == vk) return Utf8(k.name);
    char hex[8];
    std::snprintf(hex, sizeof hex, "0x%02X", vk);
    return hex;
}

// ---- For the ACO Mod Menu (it shows these settings; the texts are in data\ModMenu\Survival Mode.ini) ----

const std::vector<ModMenuSetting>& Describe() {
    static std::deque<std::string> strings;  // the UTF-8 copies the list points into (a deque never moves them)
    static const std::vector<ModMenuSetting> list = [] {
        const std::vector<DefaultSection> ini = DefaultSections();
        std::vector<ModMenuSetting> out;
        for (const Setting& s : kSettings) {
            ModMenuSetting m{};
            strings.push_back(Utf8(s.section));
            m.section = strings.back().c_str();
            strings.push_back(Utf8(s.key));
            m.key = strings.back().c_str();
            switch (s.kind) {
                case Kind::Bool: m.type = MODMENU_BOOL; break;
                case Kind::Float: m.type = MODMENU_NUMBER; break;
                case Kind::Int:
                case Kind::UInt: m.type = MODMENU_WHOLE; break;
                case Kind::Color: m.type = MODMENU_COLOR; break;
                case Kind::Key: m.type = MODMENU_KEY; break;
                case Kind::Pad: m.type = MODMENU_PAD; break;
            }
            m.min = s.lo;
            m.max = s.hi;
            for (const DefaultSection& sec : ini)
                if (_wcsicmp(sec.name.c_str(), s.section) == 0)
                    for (const auto& [key, raw] : sec.keys)
                        if (_wcsicmp(key.c_str(), s.key) == 0) {
                            strings.push_back(Utf8(Trim(raw)));
                            m.defaultValue = strings.back().c_str();
                        }
            out.push_back(m);
        }
        // The default lines of the [Food] and [Spoilage] tables, so "Restore defaults" can put them back
        // (also under a food's old name, which an ini from an earlier version still uses).
        for (const DefaultSection& sec : ini) {
            if (sec.name != L"Food" && sec.name != L"Spoilage") continue;
            for (const auto& [key, raw] : sec.keys) {
                if (!_wcsicmp(key.c_str(), L"Enabled") || !_wcsicmp(key.c_str(), L"ShareLost") || !_wcsicmp(key.c_str(), L"RotsInto"))
                    continue;
                strings.push_back(Utf8(sec.name));
                const char* section = strings.back().c_str();
                strings.push_back(Utf8(Trim(raw)));
                const char* line = strings.back().c_str();
                strings.push_back(Utf8(Trim(key)));
                out.push_back(ModMenuSetting{section, strings.back().c_str(), MODMENU_ROW, 0, 0, line});
                for (const auto& [old, now] : kOldFoodNames)
                    if (_stricmp(strings.back().c_str(), now) == 0) out.push_back(ModMenuSetting{section, old, MODMENU_ROW, 0, 0, line});
            }
        }
        return out;
    }();
    return list;
}

bool Reload(Config& c, const std::wstring& section, const std::wstring& key) {
    if (_wcsicmp(section.c_str(), L"Food") == 0 || _wcsicmp(section.c_str(), L"Spoilage") == 0) {
        c.foods = LoadFoods();
        LoadSpoilage(c);
        LOG("config: [%ls] %ls changed in the Mod Menu: %zu food(s), %zu spoiling", section.c_str(), key.c_str(), c.foods.size(),
            c.spoils.size());
        return true;
    }
    for (const Setting& s : kSettings)
        if (_wcsicmp(s.section, section.c_str()) == 0 && _wcsicmp(s.key, key.c_str()) == 0) {
            Read(s, c);
            LOG("config: [%ls] %ls changed in the Mod Menu", section.c_str(), key.c_str());
            return true;
        }
    LOG("config: [%ls] %ls changed in the Mod Menu, but it is only read at start", section.c_str(), key.c_str());
    return false;
}

}  // namespace config
