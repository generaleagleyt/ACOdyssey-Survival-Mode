#pragma once
// The survival pack: a small bag that belongs only to the mod. The game never sees it, so
// merchants can't buy from it and "sell all trade goods" can't sell it. Stored per save,
// next to the meters (plugins\SurvivalSaves\<slot>.state).
#include <cstdio>
#include <string>
#include <vector>

namespace pack {

// The waterskin is the mod's own item (not a game item); it holds sips instead of a count.
constexpr unsigned long long kWaterSkinId = 1;

struct Entry {
    unsigned long long id;  // a [Food] table item ID, or kWaterSkinId
    int count;
};

// `slots` = how many items fit (the waterskin doesn't count); `sips` = a full waterskin.
void Configure(int slots, bool waterSkin, int sips);
void Reset();  // empty pack, full waterskin (a new save)
// The same limits changed while playing (settings menu): the pack keeps what it holds; sips above a smaller
// waterskin are cut to its size.
void SetLimits(int slots, bool waterSkin, int sips);

// Rows in display order: the waterskin first (if on), then items in the order they were packed.
std::vector<Entry> Rows();
int Count(unsigned long long id);
int Total();  // items carried (waterskin not counted)
int Room();   // free slots
int Slots();
void Add(unsigned long long id, int n);
bool Take(unsigned long long id, int n);  // false = not enough carried

bool HasWaterSkin();
int Sips();
int MaxSips();
void SetSips(int sips);

// State file lines: "pack.<16 hex digits>=count" and "waterskin=sips".
void Write(FILE* f);
bool ReadLine(const std::string& key, float value);  // true = this was a pack line

}  // namespace pack
