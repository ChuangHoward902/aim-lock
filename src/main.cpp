// aim_lock - SHVI plugin (EXPERIMENTAL, story mode only)
//
// While a mouse side button is held, the camera turns onto the neck of a
// target (picked by [lock] order: nearest the crosshair, nearest or furthest,
// people attacking you first) and stays there until they die, go behind cover
// or you let go: aiming or not, so aiming then finds them.
//
// SHVI has no native that turns the gameplay camera, and writing the camera's
// memory crashed the game, so the plugin turns it the way you do: with the
// right stick. ReVIctory (with the aim nudge patch) publishes a word as
// VICTORY_AIM_NUDGE that it adds to the right stick it gives the game.
//
// The lock is closed-loop: the target's head is projected to the screen
// (GET_SCREEN_COORD_FROM_WORLD_COORD) and the stick is pushed toward it, harder
// the further it is from the centre. Which way the stick turns the view up or
// down is learned from the camera pitch; left/right is [lock] invert_x.
//
// Settings in aim_lock.ini, [lock].
//
// Everything it sees and does goes to shvi\shvi.log ("aim_lock:").

#include <shvi/natives_full.hpp>
#include <shvi/shvi.hpp>
#include <shvi/ui.hpp>
#include <shvi/vi_ui.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

namespace N = shvi::nativedb::all;
using shvi::nativedb::Vec3;
using Ref = shvi_entity_ref;

constexpr float kPi = 3.14159265f;
constexpr float kRad2Deg = 57.2957795f;


void Log(const char* fmt, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    shvi::api()->log(b);
}


std::wstring IniPath() {
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&IniPath), &self);
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(self, p, MAX_PATH);
    std::wstring s = p;
    s = s.substr(0, s.find_last_of(L'.')) + L".ini";
    return s;
}

float IniFloat(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, float def) {
    wchar_t v[64];
    wchar_t d[32];
    std::swprintf(d, 32, L"%g", def);
    GetPrivateProfileStringW(sec, key, d, v, 64, ini.c_str());
    return static_cast<float>(_wtof(v));
}
void IniWrite(const std::wstring& ini, const wchar_t* sec, const wchar_t* key, const char* value) {
    wchar_t w[256];
    std::swprintf(w, 256, L"%hs", value);
    WritePrivateProfileStringW(sec, key, w, ini.c_str());
}

// ------------------------------------------------------------ the stick

struct AimNudge {
    std::atomic<std::uint64_t> xy;
    std::atomic<std::uint64_t> untilMs;
};

AimNudge* FindNudge() {
    char v[32];
    if (!GetEnvironmentVariableA("VICTORY_AIM_NUDGE", v, sizeof(v))) return nullptr;
    return reinterpret_cast<AimNudge*>(static_cast<std::uintptr_t>(std::strtoull(v, nullptr, 16)));
}

void Push(AimNudge* n, float x, float y) {
    std::uint32_t bx, by;
    std::memcpy(&bx, &x, 4);
    std::memcpy(&by, &y, 4);
    n->xy.store(bx | (static_cast<std::uint64_t>(by) << 32), std::memory_order_relaxed);
    n->untilMs.store(x == 0 && y == 0 ? 0 : GetTickCount64() + 100, std::memory_order_relaxed);
}

void Text(const char* s, float y, std::uint32_t rgba = 0xFFFFFFFF) {
    shvi::invoke<void>(shvi::vi::engine::UI_DRAW_TEXT, s, 0.5f, y, 0.45f, 0, rgba, 1);
}

// The lock works while a mouse side button is held, aiming or not, so the
// crosshair is already on the head when you aim. `key` in aim_lock.ini:
// 1 = back button (XBUTTON1), 2 = forward (XBUTTON2), 0 = either.
std::atomic<int> g_key{0};
bool Held() {
    const int k = g_key.load(std::memory_order_relaxed);
    const bool b1 = (GetAsyncKeyState(VK_XBUTTON1) & 0x8000) != 0;
    const bool b2 = (GetAsyncKeyState(VK_XBUTTON2) & 0x8000) != 0;
    return k == 1 ? b1 : k == 2 ? b2 : (b1 || b2);
}

// ------------------------------------------------------------ the lock

struct Settings {
    float maxDistance = 120.0f;
    float cone = 0.75f;      // screen distance from the centre a target may start at (0.75 = whole screen)
    float fullAt = 8.0f;     // degrees off the head at which the stick is pushed all the way
    float deadZone = 0.12f;  // the least push the game reacts to
    float maxPush = 1.0f;
    float lead = 2.5f;       // frames the game lags behind the stick
    float aimOffset = -0.15f;  // metres up from the head to aim at (-0.15 = neck)
    int bone = 31086;          // head bone id (GTA V's SKEL_Head); 0 = no bones
    float headHeight = 0.0f;   // metres from the body position to the head; 0 = measured in first person
    float leadSec = 0.10f;     // aim where a moving target will be this much later
    float turnRate = 170.0f;   // degrees a second the camera turns at full stick
    float ki = 0.3f;           // integral gain: stick per degree-second off
    bool silent = true;        // each shot also puts a bullet in the head of the target
    float silentCone = 0.2f;   // screen distance from the centre a silent target may be
    int silentDamage = 200;
    bool hostileOnly = false;
    bool invertX = false, invertY = false;  // stick the other way (inverted look settings)
    bool preferAttackers = true;  // people fighting you are locked first
    int order = 2;                // 0 nearest the crosshair, 1 nearest you, 2 furthest first
    bool aimDowned = false;       // also lock people lying wounded on the ground
    bool lineOfSight = true;
};

Settings LoadSettings(const std::wstring& ini) {
    Settings s;
    s.maxDistance = IniFloat(ini, L"lock", L"max_distance", s.maxDistance);
    s.cone = IniFloat(ini, L"lock", L"cone", s.cone);
    s.fullAt = std::clamp(IniFloat(ini, L"lock", L"full_at_degrees", s.fullAt), 0.5f, 60.0f);
    s.deadZone = std::clamp(IniFloat(ini, L"lock", L"dead_zone", s.deadZone), 0.0f, 0.8f);
    s.lead = std::clamp(IniFloat(ini, L"lock", L"lead_frames", s.lead), 0.0f, 10.0f);
    s.maxPush = std::clamp(IniFloat(ini, L"lock", L"max_push", s.maxPush), 0.1f, 1.0f);
    s.headHeight = IniFloat(ini, L"lock", L"head_height", s.headHeight);
    s.aimOffset = IniFloat(ini, L"lock", L"aim_offset", s.aimOffset);
    s.bone = GetPrivateProfileIntW(L"lock", L"bone", s.bone, ini.c_str());
    s.leadSec = std::clamp(IniFloat(ini, L"lock", L"lead_seconds", s.leadSec), 0.0f, 0.5f);
    s.turnRate = std::clamp(IniFloat(ini, L"lock", L"turn_rate", s.turnRate), 20.0f, 2000.0f);
    s.silent = GetPrivateProfileIntW(L"silent", L"enabled", 1, ini.c_str()) != 0;
    s.silentCone = IniFloat(ini, L"silent", L"cone", s.silentCone);
    s.silentDamage = GetPrivateProfileIntW(L"silent", L"damage", s.silentDamage, ini.c_str());
    s.ki = std::clamp(IniFloat(ini, L"lock", L"integral", s.ki), 0.0f, 5.0f);
    g_key = GetPrivateProfileIntW(L"lock", L"key", 0, ini.c_str());
    s.aimDowned = GetPrivateProfileIntW(L"lock", L"aim_downed", 0, ini.c_str()) != 0;
    s.order = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"lock", L"order", s.order, ini.c_str())), 0, 2);
    s.preferAttackers = GetPrivateProfileIntW(L"lock", L"prefer_attackers", 1, ini.c_str()) != 0;
    s.invertX = GetPrivateProfileIntW(L"lock", L"invert_x", 0, ini.c_str()) != 0;
    s.invertY = GetPrivateProfileIntW(L"lock", L"invert_y", 0, ini.c_str()) != 0;
    s.hostileOnly = GetPrivateProfileIntW(L"lock", L"hostile_only", 0, ini.c_str()) != 0;
    s.lineOfSight = GetPrivateProfileIntW(L"lock", L"line_of_sight", 1, ini.c_str()) != 0;
    return s;
}

bool Screen(const Vec3& w, float* x, float* y) {
    float sx = -1, sy = -1;
    const bool on = N::GET_SCREEN_COORD_FROM_WORLD_COORD(w, shvi_p2u(&sx), shvi_p2u(&sy));
    *x = sx; *y = sy;
    return on && sx >= 0.0f && sx <= 1.0f && sy >= 0.0f && sy <= 1.0f;
}

bool Same(const Ref& a, const Ref& b) { return a.lo == b.lo && a.hi == b.hi; }
bool Valid(const Ref& r) { return r.lo || r.hi; }

float Dist(const Vec3& a, const Vec3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

class Lock {
public:
    explicit Lock(const Settings& s) : s_(s) {}
    void SetSettings(const Settings& s) { s_ = s; }
    // Which way the stick turns the view up/down differs (first or third
    // person, look settings), so it is learned from how the camera pitch
    // answers our own pushes; [lock] invert_y is only the first guess.
    float UpSign() const { return vote_ > 2 ? 1.0f : vote_ < -2 ? -1.0f : (s_.invertY ? -1.0f : 1.0f); }
    void Learn(bool firing) {
        const float pitch = N::GET_GAMEPLAY_CAM_ROT(2).x * kRad2Deg;
        if (std::isfinite(pitch) && std::isfinite(lastPitch_) && std::fabs(sentY_) >= 0.3f && !firing && Held()) {
            const float dp = pitch - lastPitch_;
            if (std::fabs(dp) > 0.03f && std::fabs(dp) < 20.0f) {
                const int was = UpSign() > 0 ? 1 : -1;
                vote_ = std::clamp(vote_ + ((dp > 0) == (sentY_ > 0) ? 1 : -1), -6, 6);
                const int now = UpSign() > 0 ? 1 : -1;
                if (now != was) Log("aim_lock: up/down learned as %s", now > 0 ? "normal" : "inverted");
            }
        }
        lastPitch_ = pitch;
    }
    void Sent(float y) { sentY_ = y; }

    // Stick push (x right, y up) toward the target this frame; 0, 0 for none.
    void Frame(float* outX, float* outY) {
        *outX = *outY = 0;
        const Ref me = N::PLAYER_PED_ID();
        MeasureHead(me);
        LARGE_INTEGER now, freq;
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        const float dt = last_ ? std::clamp(static_cast<float>(now.QuadPart - last_) / freq.QuadPart, 0.001f, 0.1f) : 0.016f;
        last_ = now.QuadPart;
        if (!Held()) { target_ = {}; lastPitch_ = NAN; return; }
        Vec3 head;
        float sx, sy;
        bool lost = !Valid(target_) || !Alive(target_) || !Head(target_, &head) || !Screen(head, &sx, &sy) ||
                    (!s_.aimDowned && Downed(target_));
        // Every few frames: let go of one who went behind cover, and switch to
        // a clearly better one (by the order).
        if (!lost && ++repick_ % 6 == 0) {
            float cur;
            if (!Score(target_, me, N::GET_GAMEPLAY_CAM_COORD(), &cur)) {
                lost = true;
            } else {
                float best;
                const Ref other = Pick(me, &best, false);
                if (Valid(other) && !Same(other, target_) && best < cur - (s_.order == 0 ? cur * 0.5f : 0.08f)) lost = true;
            }
        }
        if (lost) {
            target_ = Pick(me);
            if (!Valid(target_)) return;
            if (!Head(target_, &head) || !Screen(head, &sx, &sy)) { target_ = {}; return; }
            x_ = Axis{}; y_ = Axis{};
            vel_ = Vec3{0, 0, 0, 0};
            lastHead_ = Vec3{head.x, head.y, head.z + (lying_ ? 0.0f : s_.aimOffset), 0};
        }
        // Aim a little under the head (the neck by default, [lock] aim_offset).
        Head(target_, &head);  // again: picking looked at others since (lying_)
        if (!lying_) head.z += s_.aimOffset;
        if (!Screen(head, &sx, &sy)) return;
        // The target's velocity, smoothed over a few frames.
        const float k = std::min(1.0f, dt / 0.08f);
        vel_.x += ((head.x - lastHead_.x) / dt - vel_.x) * k;
        vel_.y += ((head.y - lastHead_.y) / dt - vel_.y) * k;
        vel_.z += ((head.z - lastHead_.z) / dt - vel_.z) * k;
        lastHead_ = head;
        auto at = [&](float sec) { return Vec3{head.x + vel_.x * sec, head.y + vel_.y * sec, head.z + vel_.z * sec, 0}; };

        const float vfov = N::GET_FINAL_RENDERED_CAM_FOV() / kRad2Deg;
        if (!(vfov > 0.05f && vfov < 3.0f)) return;
        const float t = std::tan(vfov * 0.5f);
        auto angles = [&](float px, float py, float* ex, float* ey) {
            *ex = std::atan((px * 2 - 1) * t * (16.0f / 9.0f)) * kRad2Deg;  // + right of centre
            *ey = std::atan((1 - py * 2) * t) * kRad2Deg;                   // + above centre
        };
        // Where to aim: the head a little ahead along its path.
        float ax = sx, ay = sy;
        Screen(at(s_.leadSec), &ax, &ay);
        float errX, errY;
        angles(ax, ay, &errX, &errY);
        // How fast it crosses the view (degrees a second): the stick that
        // turns the camera along with it, so the lock keeps up with a runner
        // instead of trailing behind.
        float fx = 0, fy = 0, bx = sx, by = sy;
        if (Screen(at(s_.leadSec + 0.1f), &bx, &by)) {
            float e2x, e2y;
            angles(bx, by, &e2x, &e2y);
            fx = (e2x - errX) / 0.1f / s_.turnRate;
            fy = (e2y - errY) / 0.1f / s_.turnRate;
        }
        const bool firing = N::IS_PED_SHOOTING(me);
        // On target within ~6 cm at its distance (0.05 to 0.5 degrees).
        const float dist = std::max(1.0f, Dist(head, N::GET_GAMEPLAY_CAM_COORD()));
        const float band = std::clamp(std::atan(0.06f / dist) * kRad2Deg, 0.05f, 0.5f);
        *outX = x_.Push(errX, fx, dt, firing, band, s_.invertX ? -1.0f : 1.0f, s_);
        Learn(firing);
        *outY = y_.Push(errY, fy, dt, firing, band, UpSign(), s_);
        if (traced_ < 8) {
            ++traced_;
            Log("aim_lock: trace off %.1f %.1f deg, crossing %.2f %.2f, push %.2f %.2f, head +%.2f m", errX, errY, fx, fy,
                *outX, *outY, HeadHeight());
        }
    }

    // Silent aim: while you shoot, a bullet of your weapon goes from just in
    // front of the target's head into it (SHOOT_SINGLE_BULLET_BETWEEN_COORDS),
    // whatever the crosshair is on. The target is the locked one, else the one
    // nearest the crosshair within [silent] cone.
    void Shoot() {
        if (!s_.silent || silentBroken_) return;
        const Ref me = N::PLAYER_PED_ID();
        if (!N::IS_PED_SHOOTING(me)) return;
        const ULONGLONG now = GetTickCount64();
        if (now - lastShot_ < 60) return;
        lastShot_ = now;
        if (!silentChecked_) {
            silentChecked_ = true;
            if (!shvi::native_exists("SHOOT_SINGLE_BULLET_BETWEEN_COORDS")) {
                silentBroken_ = true;
                Log("aim_lock: SHOOT_SINGLE_BULLET_BETWEEN_COORDS is not in this game build; silent aim off");
                return;
            }
        }
        Ref t = target_;
        if (!Valid(t) || !Alive(t)) {
            const float keep = s_.cone;
            s_.cone = s_.silentCone;
            t = Pick(me);
            s_.cone = keep;
        }
        if (!Valid(t)) return;
        Vec3 head;
        Head(t, &head);
        const Vec3 cam = N::GET_GAMEPLAY_CAM_COORD();
        float dx = head.x - cam.x, dy = head.y - cam.y, dz = head.z - cam.z;
        const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (len < 0.5f) return;
        dx /= len; dy /= len; dz /= len;
        const Vec3 from{head.x - dx * 0.8f, head.y - dy * 0.8f, head.z - dz * 0.8f, 0};
        const Vec3 to{head.x + dx * 0.3f, head.y + dy * 0.3f, head.z + dz * 0.3f, 0};
        std::uint32_t weapon = 0;
        if (!N::GET_CURRENT_PED_WEAPON(me, shvi_p2u(&weapon), 0, true) || !weapon) weapon = 0x1B06D571;  // weapon_pistol in GTA V
        N::SHOOT_SINGLE_BULLET_BETWEEN_COORDS(from, to, s_.silentDamage, true, weapon, me, false, -1.0f, false);
        if (shots_ < 5) {
            ++shots_;
            Log("aim_lock: silent shot %d at %.1f m (weapon %08X)", shots_, len, weapon);
        }
    }

private:
    int vote_ = 0;
    float lastPitch_ = NAN, sentY_ = 0;
    // One stick axis: proportional (with a look ahead at the game's lag),
    // integral (no steady gap behind a target) and the target's own speed.
    struct Axis {
        float lastErr = 0;
        float integ = 0;
        float duty = 0;
        bool started = false;
        float rateS = 0;
        // err: degrees off (+ right / up); ff: stick that keeps pace with the
        // target; band: degrees counted as on it (smaller far away).
        float Push(float err, float ff, float dt, bool firing, float band, float sign, const Settings& s) {
            // Error rate, smoothed: recoil and frame jitter make it noisy.
            const float rate = started ? err - lastErr : 0.0f;
            rateS += (rate - rateS) * 0.35f;
            started = true;
            lastErr = err;
            // While firing the recoil kicks the view: no look ahead on it, and
            // the integral holds.
            const float ahead = err + (firing ? 0.0f : rateS * s.lead);
            if (!firing && std::fabs(err) < 6.0f && std::fabs(err) > band) integ += err * dt;
            if ((err > 0) != (integ > 0)) integ *= 0.5f;
            const float imax = s.ki > 0 ? 0.6f / s.ki : 0.0f;
            integ = std::clamp(integ, -imax, imax);
            float out;
            if (std::fabs(err) < band) {
                out = ff;  // on it: only keep pace
                integ *= 0.9f;
            } else {
                const float p = (err > 0) == (ahead > 0) ? std::clamp(ahead / s.fullAt, -1.0f, 1.0f) : 0.0f;
                out = p + ff + s.ki * integ;
            }
            out = std::clamp(out, -s.maxPush, s.maxPush);
            // The game ignores pushes under its dead zone, so a small one is
            // given as the least push it takes, only in a share of the frames:
            // the same turn on average, fine enough for a head far away.
            if (std::fabs(out) < s.deadZone) {
                duty += std::fabs(out) / s.deadZone;
                if (duty >= 1.0f) { duty -= 1.0f; out = out > 0 ? s.deadZone : -s.deadZone; }
                else out = 0;
            } else {
                duty = 0;
            }
            return sign * out;
        }
    };

    float HeadHeight() const { return s_.headHeight > 0 ? s_.headHeight : (measured_ > 0 ? measured_ : 0.62f); }

    // In first person the gameplay camera sits at your eyes: its height over
    // your body position is where other people's heads are too.
    void MeasureHead(const Ref& me) {
        const Vec3 cam = N::GET_GAMEPLAY_CAM_COORD();
        const Vec3 body = N::GET_ENTITY_COORDS(me, true);
        if (std::hypot(cam.x - body.x, cam.y - body.y) > 0.35f) return;
        const float eye = cam.z - body.z;
        if (!(eye > 0.2f && eye < 2.2f)) return;
        measured_ = measured_ > 0 ? measured_ + (eye - measured_) * 0.05f : eye;
        if (!measuredLogged_ && measured_ > 0) {
            measuredLogged_ = true;
            Log("aim_lock: head measured at %.2f m above the body position", eye);
        }
    }

    // Wounded on the ground, not dead: lying (Head just looked) or dying.
    bool Downed(const Ref&) { return lying_; }

    bool Alive(const Ref& p) { return !N::IS_ENTITY_DEAD(p) && !N::IS_PED_DEAD_OR_DYING(p, true); }
    // The head: the head bone where the game gives it (GET_PED_BONE_INDEX +
    // GET_WORLD_POSITION_OF_ENTITY_BONE; GET_PED_BONE_COORDS faults in this
    // build), else the body position raised by the head height, lower for one
    // crouching or lying on the ground. Bones are tried on two people; if
    // neither gives a sensible head, never again.
    bool Head(const Ref& p, Vec3* out) {
        const Vec3 base = N::GET_ENTITY_COORDS(p, true);
        if (bones_ >= 0 && s_.bone) {
            const int idx = N::GET_PED_BONE_INDEX(p, s_.bone);
            Vec3 h{};
            bool ok = idx >= 0 && idx < 4096;
            if (ok) {
                h = N::GET_WORLD_POSITION_OF_ENTITY_BONE(p, idx);
                ok = std::isfinite(h.z) && std::hypot(h.x - base.x, h.y - base.y) < 1.2f && h.z - base.z > -1.3f &&
                     h.z - base.z < 2.3f && !(h.x == 0 && h.y == 0);
            }
            if (ok) {
                if (bones_ == 0) {
                    bones_ = 1;
                    Log("aim_lock: head bone works (index %d, %.2f m above the body position)", idx, h.z - base.z);
                }
                *out = h;
                return true;
            }
            if (bones_ == 0 && ++boneFails_ >= 2) {
                bones_ = -1;
                Log("aim_lock: no head bone (index %d); using the head height", idx);
            }
        }
        // The body position is ~1.06 m over the ground standing (lower
        // crouching): the head top is ~1.68 times that. Someone down (dying,
        // fatally hurt, a limp ragdoll) lies on the ground: aim just above it.
        // Their body position stays where they stood, so height can't tell.
        const float hag = N::GET_ENTITY_HEIGHT_ABOVE_GROUND(p, true);
        const int health = N::GET_ENTITY_HEALTH(p);
        lying_ = N::IS_PED_FATALLY_INJURED(p) || N::IS_PED_RAGDOLL(p) || (health > 0 && health < 100);
        if (std::isfinite(hag) && hag > 0.02f && hag < 1.6f && HeadHeight() < 1.2f) {
            const float ground = base.z - hag;
            if (lying_) { *out = Vec3{base.x, base.y, ground + 0.2f, 0}; return true; }
            const float top = ground + std::clamp(hag * 1.68f, 0.4f, 1.95f);
            *out = Vec3{base.x, base.y, top - 0.12f, 0};
            return true;
        }
        float hh = HeadHeight();
        if (N::IS_PED_RAGDOLL(p)) hh = HeadHeight() > 1.2f ? 0.25f : -0.7f;
        else if (N::IS_PED_DUCKING(p)) hh = HeadHeight() > 1.2f ? HeadHeight() * 0.62f : HeadHeight() - 0.55f;
        *out = Vec3{base.x, base.y, base.z + hh, 0};
        return true;
    }

    // How good a target someone is (lower is better), or false when they
    // can't be one: dead, too far, off screen or outside the cone, down (unless
    // [lock] aim_downed), not fighting you with hostile_only, or (with
    // line_of_sight) their body hidden behind something. Order ([lock] order):
    // 0 nearest the crosshair, 1 nearest you first, 2 furthest first. People
    // fighting you come before everyone else (prefer_attackers).
    bool Score(const Ref& p, const Ref& me, const Vec3& cam, float* out) {
        if (!Valid(p) || Same(p, me) || !Alive(p)) return false;
        Vec3 h;
        if (!Head(p, &h)) return false;
        const float dist = Dist(h, cam);
        if (dist > s_.maxDistance) return false;
        if (!s_.aimDowned && Downed(p)) return false;
        float sx, sy;
        if (!Screen(h, &sx, &sy)) return false;
        const float d = std::hypot(sx - 0.5f, sy - 0.5f);
        if (d >= s_.cone) return false;
        const std::uint32_t rel = N::GET_RELATIONSHIP_BETWEEN_PEDS(p, me);
        const bool attacker = N::IS_PED_IN_COMBAT(p, me) || rel == 4 || rel == 5;
        if (s_.hostileOnly && !attacker) return false;
        if (s_.lineOfSight && !N::HAS_ENTITY_CLEAR_LOS_TO_ENTITY(me, p, true, true)) return false;
        float score = s_.order == 1 ? dist / s_.maxDistance : s_.order == 2 ? 1.0f - dist / s_.maxDistance : d;
        if (s_.preferAttackers && attacker) score -= 2.0f;
        *out = score;
        return true;
    }

    Ref Pick(const Ref& me, float* outScore = nullptr, bool log = true) {
        std::vector<Ref> all(512);
        int n = shvi::world_get_all(SHVI_ENTITY_PED, all.data(), static_cast<int>(all.size()));
        if (n <= 0) return {};
        all.resize(std::min<std::size_t>(static_cast<std::size_t>(n), all.size()));
        const Vec3 cam = N::GET_GAMEPLAY_CAM_COORD();
        Ref best{};
        float bestScore = 1e9f;
        for (const Ref& p : all) {
            float sc;
            if (!Score(p, me, cam, &sc) || sc >= bestScore) continue;
            best = p;
            bestScore = sc;
        }
        if (Valid(best) && log) Log("aim_lock: target at %.1f m", Dist(N::GET_ENTITY_COORDS(best, true), cam));
        if (outScore) *outScore = bestScore;
        return best;
    }

    Settings s_;
    Ref target_{};
    Axis x_, y_;
    int traced_ = 0;
    int bones_ = 0, boneFails_ = 0;
    unsigned repick_ = 0;
    bool lying_ = false;
    long long last_ = 0;
    Vec3 vel_{0, 0, 0, 0}, lastHead_{0, 0, 0, 0};
    float measured_ = 0;
    ULONGLONG lastShot_ = 0;
    bool silentChecked_ = false, silentBroken_ = false;
    int shots_ = 0;
    bool measuredLogged_ = false;
};

// ------------------------------------------------------------ recoil

// Less recoil while you shoot ([recoil] in aim_lock.ini): the camera shake is
// stopped, your accuracy held at 100, and when nothing is locked the stick
// pulls the view back down as far as the shots kicked it up.
class Recoil {
public:
    void Frame(const std::wstring& ini, float upSign, bool free, float* stickY) {
        if (frame_++ % 300 == 0) {
            on_ = GetPrivateProfileIntW(L"recoil", L"enabled", 1, ini.c_str()) != 0;
            pull_ = GetPrivateProfileIntW(L"recoil", L"pull_down", 1, ini.c_str()) != 0;
        }
        if (!on_) return;
        const Ref me = N::PLAYER_PED_ID();
        const ULONGLONG now = GetTickCount64();
        if (N::IS_PED_SHOOTING(me)) lastShot_ = now;
        const bool firing = lastShot_ && now - lastShot_ < 250;
        if (frame_ % 60 == 0) {
            N::SET_PED_ACCURACY(me, 100);
            // A tight reticle: the game's floor on your accuracy, held at full.
            // Only a guessed native: if the host logs it faulting, never again.
            if (floor_ == 0 && shvi::native_exists("_SET_PLAYER_LOCAL_ACCURACY_FLOOR_MODIFIER")) floor_ = 1;
            if (floor_ == 1) {
                N::_SET_PLAYER_LOCAL_ACCURACY_FLOOR_MODIFIER(static_cast<std::int32_t>(N::GET_PLAYER_INDEX()), 1.0f);
                if (!floorChecked_) {
                    floorChecked_ = true;
                    if (Faulted(shvi::sdk::EngineHash("_SET_PLAYER_LOCAL_ACCURACY_FLOOR_MODIFIER"))) {
                        floor_ = -1;
                        Log("aim_lock: the accuracy floor native faults here; reticle left alone");
                    } else {
                        Log("aim_lock: accuracy floor set to full");
                    }
                }
            }
        }
        if (!firing) { refSet_ = false; return; }
        N::STOP_GAMEPLAY_CAM_SHAKING(true);
        if (!pull_ || !free) { refSet_ = false; return; }
        const float pitch = N::GET_GAMEPLAY_CAM_ROT(2).x;  // radians in this build
        if (!refSet_ || pitch < ref_) { ref_ = pitch; refSet_ = true; }  // pulling down yourself moves the mark
        const float rise = (pitch - ref_) * kRad2Deg;
        if (rise > 0.15f) *stickY = -upSign * std::min(0.8f, 0.12f + rise / 3.0f);
    }

private:
    unsigned frame_ = 0;
    bool on_ = true, pull_ = true, refSet_ = false;
    float ref_ = 0;
    ULONGLONG lastShot_ = 0;
    int floor_ = 0;
    bool floorChecked_ = false;

    // Whether shvi.log (next to the plugins folder) says native `hash` faulted.
    static bool Faulted(std::uint64_t hash) {
        HMODULE self = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&Faulted), &self);
        wchar_t p[MAX_PATH];
        GetModuleFileNameW(self, p, MAX_PATH);
        std::wstring path = p;
        path = path.substr(0, path.find_last_of(L"\\/"));          // ...\plugins
        path = path.substr(0, path.find_last_of(L"\\/")) + L"\\shvi.log";
        HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, 0, nullptr);
        if (f == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size{};
        GetFileSizeEx(f, &size);
        const LONGLONG tail = std::min<LONGLONG>(size.QuadPart, 65536);
        LARGE_INTEGER at;
        at.QuadPart = size.QuadPart - tail;
        SetFilePointerEx(f, at, nullptr, FILE_BEGIN);
        std::string buf(static_cast<std::size_t>(tail), ' ');
        DWORD got = 0;
        ReadFile(f, buf.data(), static_cast<DWORD>(tail), &got, nullptr);
        CloseHandle(f);
        buf.resize(got);
        char needle[64];
        std::snprintf(needle, sizeof(needle), "native 0x%016llX faulted", static_cast<unsigned long long>(hash));
        return buf.find(needle) != std::string::npos;
    }
};

// ------------------------------------------------------------ main

void ScriptMain(void*) {
    const std::wstring ini = IniPath();
    AimNudge* nudge = FindNudge();
    if (!nudge) {
        Log("aim_lock: this ReVIctory has no VICTORY_AIM_NUDGE (needs the aim nudge patch); nothing to do");
        return;
    }
    Settings settings = LoadSettings(ini);
    Log("aim_lock: ready; hold a mouse side button to lock");
    Lock lock(settings);
    Recoil recoil;

    for (unsigned frame = 0;; ++frame) {
        if (frame % 300 == 0) { settings = LoadSettings(ini); lock.SetSettings(settings); }
        float x = 0, y = 0;
        lock.Frame(&x, &y);
        lock.Shoot();
        recoil.Frame(ini, lock.UpSign(), x == 0 && y == 0, &y);
        lock.Sent(y);
        Push(nudge, x, y);
        shvi::wait(0);
    }
}

}  // namespace

extern "C" SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* api) {
    if (!api || api->abi_major != SHVI_ABI_MAJOR || !SHVI_API_HAS(api, world_get_all)) return SHVI_E_ABI_MISMATCH;
    shvi::api() = api;
    return api->script_register(SHVI_THIS_MODULE, &ScriptMain, nullptr);
}
