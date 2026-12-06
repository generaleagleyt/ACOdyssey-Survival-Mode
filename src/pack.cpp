#include "pack.h"

#include <cstdlib>
#include <cstring>

namespace pack {
namespace {
constexpr int kMaxStack = 9999;  // a stored count above this is treated as a broken file
constexpr const char* kItemPrefix = "pack.";
constexpr const char* kSipsKey = "waterskin";

std::vector<Entry> g_items;  // only counts > 0
int g_slots = 20;
bool g_waterSkin = true;
int g_maxSips = 5;
int g_sips = 5;
}  // namespace

void Configure(int slots, bool waterSkin, int sips) {
    g_slots = slots;
    g_waterSkin = waterSkin;
    g_maxSips = sips;
    Reset();
}

void SetLimits(int slots, bool waterSkin, int sips) {
    g_slots = slots;
    g_waterSkin = waterSkin;
    g_maxSips = sips;
    if (g_sips > g_maxSips) g_sips = g_maxSips;
}

void Reset() {
    g_items.clear();
    g_sips = g_maxSips;
}

std::vector<Entry> Rows() {
    std::vector<Entry> rows;
    if (g_waterSkin) rows.push_back({kWaterSkinId, g_sips});
    rows.insert(rows.end(), g_items.begin(), g_items.end());
    return rows;
}

int Count(unsigned long long id) {
    if (id == kWaterSkinId) return g_waterSkin ? g_sips : 0;
    for (const Entry& e : g_items)
        if (e.id == id) return e.count;
    return 0;
}

int Total() {
    int n = 0;
    for (const Entry& e : g_items) n += e.count;
    return n;
}

int Room() { return g_slots > Total() ? g_slots - Total() : 0; }
int Slots() { return g_slots; }

void Add(unsigned long long id, int n) {
    if (n <= 0 || id == kWaterSkinId) return;
    for (Entry& e : g_items)
        if (e.id == id) {
            e.count += n;
            return;
        }
    g_items.push_back({id, n});
}

bool Take(unsigned long long id, int n) {
    for (size_t i = 0; i < g_items.size(); ++i) {
        if (g_items[i].id != id) continue;
        if (g_items[i].count < n) return false;
        g_items[i].count -= n;
        if (g_items[i].count == 0) g_items.erase(g_items.begin() + static_cast<long long>(i));
        return true;
    }
    return false;
}

bool HasWaterSkin() { return g_waterSkin; }
int Sips() { return g_sips; }
int MaxSips() { return g_maxSips; }
void SetSips(int sips) { g_sips = sips < 0 ? 0 : (sips > g_maxSips ? g_maxSips : sips); }

void Write(FILE* f) {
    std::fprintf(f, "%s=%d\n", kSipsKey, g_sips);
    for (const Entry& e : g_items) std::fprintf(f, "%s%016llX=%d\n", kItemPrefix, e.id, e.count);
}

bool ReadLine(const std::string& key, float value) {
    if (key == kSipsKey) {
        if (value >= 0 && value <= kMaxStack) SetSips(static_cast<int>(value));
        return true;
    }
    if (key.rfind(kItemPrefix, 0) != 0) return false;
    char* end = nullptr;
    const unsigned long long id = std::strtoull(key.c_str() + std::strlen(kItemPrefix), &end, 16);
    if (id && end && *end == 0 && value >= 1 && value <= kMaxStack) Add(id, static_cast<int>(value));
    return true;
}

}  // namespace pack
