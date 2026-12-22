#include "main.h"
#include "natives.h"
#include "types.h"
#include "enums.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

struct RgbColor { int r, g, b; };
struct TrackedPed { int lastHealth = 0; int lastArmor = 0; float barTimer = 0.0f; };
struct Vec3f { float x, y, z; };
struct FloatingDamage {
    Vec3f worldPos;
    Vec3f velocity;
    std::string text;
    int r, g, b;
    float scale, elapsed, duration;
};

static bool g_modEnabled = true;
static bool g_onlyPlayerDamage = true;
static float g_trackRadius = 65.0f;

static bool g_enableHealthMultiplier = true;
static float g_healthMultiplier = 3.0f;
static int g_policeBonusArmor = 50;
static bool g_disableInstantHeadshotKill = true;

static bool g_showDamageNumbers = true;
static bool g_showCritTag = true;
static bool g_showKillTag = true;
static float g_numberDuration = 1.1f;
static float g_floatSpeed = 0.85f;
static float g_textScale = 0.45f;
static float g_critScaleMultiplier = 1.28f;
static int g_textFont = 4;

static RgbColor g_normalColor   = {255, 230, 90};
static RgbColor g_armorColor    = {90, 185, 255};
static RgbColor g_headshotColor = {255, 65, 65};
static RgbColor g_killColor     = {220, 40, 40};

static bool g_showHealthBar = true;
static bool g_showArmorBar = true;
static bool g_showBarWhenAiming = true;
static float g_healthBarDuration = 4.0f;
static float g_barWidth = 0.055f;
static float g_barHeight = 0.008f;
static RgbColor g_healthBarColor = {225, 55, 55};
static RgbColor g_armorBarColor  = {75, 170, 255};

static std::unordered_map<int, TrackedPed> g_trackedPeds;
static std::vector<FloatingDamage> g_floatingTexts;
static int g_cleanupTimerMs = 0;

static float ClampF(float v, float mn, float mx) { return (v < mn) ? mn : (v > mx ? mx : v); }
static int ClampI(int v, int mn, int mx) { return (v < mn) ? mn : (v > mx ? mx : v); }

static void TrimLower(const char* src, char* dst, size_t dstSize) {
    if (!src || dstSize == 0) { if (dstSize > 0) dst[0] = '\0'; return; }
    while (*src == ' ' || *src == '\t' || *src == '\r' || *src == '\n') ++src;
    size_t len = strlen(src);
    while (len > 0 && (src[len - 1] == ' ' || src[len - 1] == '\t' ||
                       src[len - 1] == '\r' || src[len - 1] == '\n')) --len;
    if (len >= dstSize) len = dstSize - 1;
    for (size_t i = 0; i < len; ++i) {
        char c = src[i];
        dst[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    dst[len] = '\0';
}

static RgbColor ParseColor(const char* raw, int dr, int dg, int db) {
    if (!raw || !*raw) return {dr, dg, db};
    char clean[64];
    TrimLower(raw, clean, sizeof(clean));
    if (strcmp(clean, "white") == 0)  return {255, 255, 255};
    if (strcmp(clean, "yellow") == 0) return {255, 230, 90};
    if (strcmp(clean, "red") == 0)    return {255, 65, 65};
    if (strcmp(clean, "blue") == 0)   return {75, 170, 255};
    if (strcmp(clean, "cyan") == 0)   return {80, 235, 255};
    if (strcmp(clean, "green") == 0)  return {85, 235, 110};
    if (strcmp(clean, "orange") == 0) return {255, 155, 45};
    if (strcmp(clean, "purple") == 0) return {195, 100, 255};
    if (strcmp(clean, "pink") == 0)   return {255, 115, 185};
    if (strcmp(clean, "gold") == 0)   return {255, 205, 55};
    if (strcmp(clean, "gray") == 0 || strcmp(clean, "grey") == 0) return {200, 200, 200};
    int r = 0, g = 0, b = 0;
    if (sscanf(clean, "%d,%d,%d", &r, &g, &b) == 3) {
        return {ClampI(r, 0, 255), ClampI(g, 0, 255), ClampI(b, 0, 255)};
    }
    return {dr, dg, db};
}

static float GetIniFloat(const char* section, const char* key, float defVal, const char* path) {
    char buf[64] = {0}, defBuf[64] = {0};
    snprintf(defBuf, sizeof(defBuf), "%.4f", defVal);
    GetPrivateProfileStringA(section, key, defBuf, buf, sizeof(buf), path);
    return strtof(buf, nullptr);
}

static RgbColor GetIniColor(const char* section, const char* key, const char* defVal,
                            int dr, int dg, int db, const char* path) {
    char buf[64] = {0};
    GetPrivateProfileStringA(section, key, defVal, buf, sizeof(buf), path);
    return ParseColor(buf, dr, dg, db);
}

static void LoadSettings() {
    const char* ini = "RPDamageNumbers.ini";
    g_modEnabled = GetPrivateProfileIntA("GENERAL", "EnabledByDefault", 1, ini) != 0;
    g_onlyPlayerDamage = GetPrivateProfileIntA("GENERAL", "OnlyPlayerDamage", 1, ini) != 0;
    g_trackRadius = ClampF(GetIniFloat("GENERAL", "TrackRadius", 65.0f, ini), 10.0f, 200.0f);

    g_enableHealthMultiplier = GetPrivateProfileIntA("NPC_HEALTH", "EnableHealthMultiplier", 1, ini) != 0;
    g_healthMultiplier = ClampF(GetIniFloat("NPC_HEALTH", "HealthMultiplier", 3.0f, ini), 1.0f, 50.0f);
    g_policeBonusArmor = std::max(0, (int)GetPrivateProfileIntA("NPC_HEALTH", "PoliceBonusArmor", 50, ini));
    g_disableInstantHeadshotKill = GetPrivateProfileIntA("NPC_HEALTH", "DisableInstantHeadshotKill", 1, ini) != 0;

    g_showDamageNumbers = GetPrivateProfileIntA("DAMAGE_NUMBERS", "ShowDamageNumbers", 1, ini) != 0;
    g_showCritTag = GetPrivateProfileIntA("DAMAGE_NUMBERS", "ShowCritTag", 1, ini) != 0;
    g_showKillTag = GetPrivateProfileIntA("DAMAGE_NUMBERS", "ShowKillTag", 1, ini) != 0;
    g_numberDuration = ClampF(GetIniFloat("DAMAGE_NUMBERS", "NumberDuration", 1.1f, ini), 0.2f, 5.0f);
    g_floatSpeed = ClampF(GetIniFloat("DAMAGE_NUMBERS", "FloatSpeed", 0.85f, ini), 0.0f, 4.0f);
    g_textScale = ClampF(GetIniFloat("DAMAGE_NUMBERS", "TextScale", 0.45f, ini), 0.15f, 2.0f);
    g_critScaleMultiplier = ClampF(GetIniFloat("DAMAGE_NUMBERS", "CritScaleMultiplier", 1.28f, ini), 1.0f, 3.0f);
    g_textFont = GetPrivateProfileIntA("DAMAGE_NUMBERS", "TextFont", 4, ini);

    g_normalColor   = GetIniColor("DAMAGE_NUMBERS", "NormalColor", "255,230,90", 255, 230, 90, ini);
    g_armorColor    = GetIniColor("DAMAGE_NUMBERS", "ArmorColor", "90,185,255", 90, 185, 255, ini);
    g_headshotColor = GetIniColor("DAMAGE_NUMBERS", "HeadshotColor", "255,65,65", 255, 65, 65, ini);
    g_killColor     = GetIniColor("DAMAGE_NUMBERS", "KillColor", "220,40,40", 220, 40, 40, ini);

    g_showHealthBar = GetPrivateProfileIntA("HEALTH_BARS", "ShowHealthBar", 1, ini) != 0;
    g_showArmorBar = GetPrivateProfileIntA("HEALTH_BARS", "ShowArmorBar", 1, ini) != 0;
    g_showBarWhenAiming = GetPrivateProfileIntA("HEALTH_BARS", "ShowBarWhenAiming", 1, ini) != 0;
    g_healthBarDuration = ClampF(GetIniFloat("HEALTH_BARS", "HealthBarDuration", 4.0f, ini), 0.5f, 15.0f);
    g_barWidth = ClampF(GetIniFloat("HEALTH_BARS", "BarWidth", 0.055f, ini), 0.02f, 0.2f);
    g_barHeight = ClampF(GetIniFloat("HEALTH_BARS", "BarHeight", 0.008f, ini), 0.003f, 0.04f);

    g_healthBarColor = GetIniColor("HEALTH_BARS", "HealthBarColor", "225,55,55", 225, 55, 55, ini);
    g_armorBarColor  = GetIniColor("HEALTH_BARS", "ArmorBarColor", "75,170,255", 75, 170, 255, ini);
}

static void Draw3DText(const Vec3f& pos, const char* text, int r, int g, int b, int a, float scale) {
    GRAPHICS::SET_DRAW_ORIGIN(pos.x, pos.y, pos.z, 0);
    UI::SET_TEXT_FONT(g_textFont);
    UI::SET_TEXT_SCALE(scale, scale);
    UI::SET_TEXT_COLOUR(r, g, b, a);
    UI::SET_TEXT_CENTRE(true);
    UI::SET_TEXT_OUTLINE();
    UI::SET_TEXT_DROP_SHADOW();
    UI::_SET_TEXT_ENTRY("STRING");
    UI::_ADD_TEXT_COMPONENT_STRING(const_cast<char*>(text));
    UI::_DRAW_TEXT(0.0f, 0.0f);
    GRAPHICS::CLEAR_DRAW_ORIGIN();
}

static void UpdateFloatingTexts(float dt) {
    for (int i = static_cast<int>(g_floatingTexts.size()) - 1; i >= 0; --i) {
        FloatingDamage& item = g_floatingTexts[i];
        item.elapsed += dt;
        if (item.elapsed >= item.duration) { g_floatingTexts.erase(g_floatingTexts.begin() + i); continue; }
        item.worldPos.x += item.velocity.x * dt;
        item.worldPos.y += item.velocity.y * dt;
        item.worldPos.z += item.velocity.z * dt;
        float progress = item.elapsed / item.duration;
        int alpha = ClampI(static_cast<int>(255.0f * (1.0f - progress * progress)), 0, 255);
        Draw3DText(item.worldPos, item.text.c_str(), item.r, item.g, item.b, alpha, item.scale);
    }
}

static Vec3f GetHeadPos(int ped) {
    Vector3 bone = PED::GET_PED_BONE_COORDS(ped, 31086, 0.0f, 0.0f, 0.0f);
    if (bone.x == 0.0f && bone.y == 0.0f && bone.z == 0.0f) {
        Vector3 pos = ENTITY::GET_ENTITY_COORDS(ped, true);
        return {pos.x, pos.y, pos.z + 0.9f};
    }
    return {bone.x, bone.y, bone.z};
}

static void SpawnDamageNumber(int ped, int damage, bool isHeadshot, bool hitArmor, bool isFatal) {
    Vec3f headPos = GetHeadPos(ped);
    float offsetX = (static_cast<float>(rand()) / static_cast<float>(RAND_MAX)) * 0.44f - 0.22f;
    float offsetY = (static_cast<float>(rand()) / static_cast<float>(RAND_MAX)) * 0.44f - 0.22f;
    char buf[64];
    snprintf(buf, sizeof(buf), "-%d", damage);
    std::string label = buf;
    RgbColor col = g_normalColor;
    float scale = g_textScale;
    if (hitArmor) col = g_armorColor;
    if (isHeadshot) {
        col = g_headshotColor;
        scale = g_textScale * g_critScaleMultiplier;
        if (g_showCritTag) label += " CRIT!";
    } else if (isFatal && g_showKillTag) {
        col = g_killColor;
        label += " DEAD";
    }
    g_floatingTexts.push_back({
        {headPos.x + offsetX, headPos.y + offsetY, headPos.z + 0.28f},
        {offsetX * 0.25f, offsetY * 0.25f, g_floatSpeed},
        label, col.r, col.g, col.b, scale, 0.0f, g_numberDuration
    });
}

static void DrawPedBars(int ped) {
    Vec3f headPos = GetHeadPos(ped);
    GRAPHICS::SET_DRAW_ORIGIN(headPos.x, headPos.y, headPos.z + 0.36f, 0);
    if (g_showHealthBar) {
        float maxHp = std::max(1.0f, static_cast<float>(ENTITY::GET_ENTITY_MAX_HEALTH(ped)));
        float hpRatio = ClampF(static_cast<float>(ENTITY::GET_ENTITY_HEALTH(ped)) / maxHp, 0.0f, 1.0f);
        GRAPHICS::DRAW_RECT(0.0f, 0.0f, g_barWidth + 0.004f, g_barHeight + 0.004f, 0, 0, 0, 170);
        float fillW = g_barWidth * hpRatio;
        float fillX = -g_barWidth * 0.5f + fillW * 0.5f;
        GRAPHICS::DRAW_RECT(fillX, 0.0f, fillW, g_barHeight, g_healthBarColor.r, g_healthBarColor.g, g_healthBarColor.b, 225);
    }
    int armor = PED::GET_PED_ARMOUR(ped);
    if (g_showArmorBar && armor > 0) {
        float armorOffsetY = g_showHealthBar ? -(g_barHeight + 0.003f) : 0.0f;
        float armorRatio = ClampF(static_cast<float>(armor) / 100.0f, 0.0f, 1.0f);
        float aFillW = g_barWidth * armorRatio;
        float aFillX = -g_barWidth * 0.5f + aFillW * 0.5f;
        GRAPHICS::DRAW_RECT(0.0f, armorOffsetY, g_barWidth + 0.004f, g_barHeight + 0.002f, 0, 0, 0, 170);
        GRAPHICS::DRAW_RECT(aFillX, armorOffsetY, aFillW, g_barHeight * 0.8f, g_armorBarColor.r, g_armorBarColor.g, g_armorBarColor.b, 235);
    }
    GRAPHICS::CLEAR_DRAW_ORIGIN();
}

static void ApplyNpcHealthBuff(int ped) {
    if (g_enableHealthMultiplier && g_healthMultiplier > 1.01f) {
        int baseMax = std::max(200, static_cast<int>(ENTITY::GET_ENTITY_MAX_HEALTH(ped)));
        int newMax = static_cast<int>(baseMax * g_healthMultiplier);
        ENTITY::SET_ENTITY_MAX_HEALTH(ped, newMax);
        ENTITY::SET_ENTITY_HEALTH(ped, newMax);
    }
    if (g_policeBonusArmor > 0) {
        int pedType = PED::GET_PED_TYPE(ped);
        if (pedType == 6 || pedType == 27 || pedType == 29) {
            int curArmor = PED::GET_PED_ARMOUR(ped);
            PED::SET_PED_ARMOUR(ped, std::max(curArmor, g_policeBonusArmor));
        }
    }
    if (g_disableInstantHeadshotKill) PED::SET_PED_SUFFERS_CRITICAL_HITS(ped, false);
}

static void ScriptMain() {
    LoadSettings();
    srand(static_cast<unsigned int>(GetTickCount()));
    int peds[256];

    while (true) {
        float dt = SYSTEM::TIMESTEP();
        if (dt <= 0.0f) dt = 0.016f;
        UpdateFloatingTexts(dt);

        if (g_modEnabled) {
            int playerPed = PLAYER::PLAYER_PED_ID();
            if (ENTITY::DOES_ENTITY_EXIST(playerPed)) {
                Vector3 pPos = ENTITY::GET_ENTITY_COORDS(playerPed, true);
                Entity targeted = 0;
                if (g_showBarWhenAiming) PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(PLAYER::PLAYER_ID(), &targeted);

                int count = worldGetAllPeds(peds, 256);
                for (int i = 0; i < count; ++i) {
                    int ped = peds[i];
                    if (!ENTITY::DOES_ENTITY_EXIST(ped) || ped == playerPed || !PED::IS_PED_HUMAN(ped)) continue;

                    Vector3 pos = ENTITY::GET_ENTITY_COORDS(ped, true);
                    float dx = pos.x - pPos.x, dy = pos.y - pPos.y, dz = pos.z - pPos.z;
                    if (dx * dx + dy * dy + dz * dz > g_trackRadius * g_trackRadius) continue;

                    auto it = g_trackedPeds.find(ped);
                    if (it == g_trackedPeds.end()) {
                        if (!ENTITY::IS_ENTITY_DEAD(ped)) ApplyNpcHealthBuff(ped);
                        g_trackedPeds[ped] = {
                            std::max(0, static_cast<int>(ENTITY::GET_ENTITY_HEALTH(ped))),
                            std::max(0, static_cast<int>(PED::GET_PED_ARMOUR(ped))),
                            0.0f
                        };
                        continue;
                    }

                    TrackedPed& state = it->second;
                    int curHp = std::max(0, static_cast<int>(ENTITY::GET_ENTITY_HEALTH(ped)));
                    int curAr = std::max(0, static_cast<int>(PED::GET_PED_ARMOUR(ped)));
                    int hpLoss = state.lastHealth - curHp;
                    int arLoss = state.lastArmor - curAr;
                    int totalLoss = std::max(0, hpLoss) + std::max(0, arLoss);

                    if (totalLoss > 0) {
                        bool byPlayer = ENTITY::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(ped, playerPed, true) != 0;
                        if (!g_onlyPlayerDamage || byPlayer) {
                            if (g_showDamageNumbers) {
                                int bone = 0;
                                bool isHead = PED::GET_PED_LAST_DAMAGE_BONE(ped, &bone) && (bone == 31086);
                                bool hitArmor = (arLoss > 0 && hpLoss <= 0);
                                bool isFatal = ENTITY::IS_ENTITY_DEAD(ped) && state.lastHealth > 0;
                                SpawnDamageNumber(ped, totalLoss, isHead, hitArmor, isFatal);
                            }
                            state.barTimer = g_healthBarDuration;
                        }
                        if (byPlayer) ENTITY::CLEAR_ENTITY_LAST_DAMAGE_ENTITY(ped);
                        PED::CLEAR_PED_LAST_DAMAGE_BONE(ped);
                    }

                    if (state.barTimer > 0.0f) state.barTimer -= dt;
                    if (!ENTITY::IS_ENTITY_DEAD(ped) && (g_showHealthBar || g_showArmorBar) &&
                        (state.barTimer > 0.0f || (targeted != 0 && ped == targeted))) {
                        DrawPedBars(ped);
                    }
                    state.lastHealth = curHp;
                    state.lastArmor = curAr;
                }

                g_cleanupTimerMs += static_cast<int>(dt * 1000.0f);
                if (g_cleanupTimerMs >= 2500) {
                    g_cleanupTimerMs = 0;
                    for (auto it = g_trackedPeds.begin(); it != g_trackedPeds.end();) {
                        if (!ENTITY::DOES_ENTITY_EXIST(it->first)) it = g_trackedPeds.erase(it);
                        else ++it;
                    }
                }
            }
        }
        WAIT(0);
    }
}
} // namespace

extern "C" __attribute__((visibility("default"))) void DllMain(void*, unsigned int reason, void*) {
    if (reason == 1) scriptRegister(nullptr, ScriptMain);
    else if (reason == 0) scriptUnregister(nullptr);
}
