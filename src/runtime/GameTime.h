#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace ffxv {

class GameTime {
public:
    static constexpr std::uint64_t OneHourTicks = 0x405F7E00ull;
    static constexpr std::uint64_t OneMinuteTicks = OneHourTicks / 60ull;
    static constexpr std::uint64_t OneSecondTicks = OneHourTicks / 3600ull;
    static constexpr std::uint64_t OneDayTicks = OneHourTicks * 24ull;

    GameTime() = default;
    ~GameTime();

    bool install();
    void shutdown();
    bool readClock(int& hour, int& minute, int& second) const;
    bool stepHours(int hours);
    bool setFrozen(bool frozen);
    bool frozen() const { return frozen_; }
    bool ready() const { return installed_; }

    bool queueNativeClimate(std::uintptr_t weatherMgr, const std::string& baseName,
                            std::uint32_t weatherType, float weight=1.0f,
                            std::uint32_t lane=0, std::uint8_t extraNotify=0);
    bool nativeClimateQueueReady() const { return nativeClimateSubmitReady_ && installed_; }
    bool nativeClimatePending() const { return nativeClimateState_ != 0; }

private:
    using ClockAccessorFn = void* (__fastcall*)();
    using ClockSetterFn = void (__fastcall*)(void*, float, bool);
    using RefreshAccessorFn = void* (__fastcall*)();
    using RefreshFn = void (__fastcall*)(void*);
    using WeatherApplyFn = void (__fastcall*)(void*, const void*, std::uint32_t, float, std::uint32_t, std::uint8_t);

    struct WeatherApplyRequest {
        std::uintptr_t manager{};
        std::uint32_t type{};
        float weight{1.0f};
        std::uint32_t lane{};
        std::uint8_t notify{};
        char name[96]{};
    };

    std::uintptr_t findPatternSite(std::uintptr_t& advanceSite) const;
    bool installCapture(std::uintptr_t hook, std::uintptr_t advanceSite);
    bool resolveClockBridge();
    bool readTicks(std::uint64_t& ticks) const;
    bool directWriteTicks(std::uintptr_t target, std::uint64_t ticks) const;
    static void __fastcall dispatchWeatherThunk(GameTime* self);

    bool installed_{};
    bool frozen_{};
    bool clockBridgeReady_{};
    bool nativeClimateSubmitReady_{};
    std::uintptr_t hook_{};
    std::uintptr_t advanceSite_{};
    void* cave_{};
    volatile std::uintptr_t* pointerSlot_{};
    alignas(4) volatile std::uint32_t nativeClimateState_{};
    WeatherApplyRequest nativeClimateRequest_{};
    std::array<std::uint8_t,14> original_{};

    ClockAccessorFn clockAccessor_{};
    ClockSetterFn clockSetter_{};
    RefreshAccessorFn refreshAccessor_{};
    RefreshFn refresh_{};
    WeatherApplyFn weatherApply_{};
};

}
