// Controller vibration. Kept in its own file so the Windows headers don't leak into the rest of the mod.
#include "rumble.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <Xinput.h>
#include <chrono>
#include <thread>

static void setAll(WORD strength) {
    XINPUT_VIBRATION v{ strength, strength };
    for (DWORD i = 0; i < XUSER_MAX_COUNT; i++) XInputSetState(i, &v);
}

void hhRumble(float strength, int ms) {
    if (strength <= 0.f || ms <= 0) return;
    if (strength > 1.f) strength = 1.f;
    setAll(static_cast<WORD>(strength * 65535.f));
    std::thread([ms] {
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        setAll(0);
    }).detach();
}
#else
void hhRumble(float, int) {}
#endif
