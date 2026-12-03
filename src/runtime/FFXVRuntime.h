#pragma once
#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace ffxv {
struct RuntimeParameterOverride { int domain{}; int family{}; int parameter{}; float value{}; int operationMode{}; };

struct RuntimeContext {
    std::uintptr_t moduleBase{};
    std::uintptr_t globalSlot{};
    std::uintptr_t serviceRoot{};
    std::uintptr_t weatherMgr{};
    std::uintptr_t generalMgr{};
    std::uint32_t currentWeatherId{};
    std::uint8_t weatherGeneration{};
    int generalActiveCount{};
};

class FFXVRuntime {
public:
    bool resolve();
    bool refresh();
    bool ready() const { return ready_; }
    const RuntimeContext& context() const { return ctx_; }
    const std::string& status() const { return status_; }

    bool applyParameter(int domain, int family, int parameter, float value, float transition, int& outHandle);
    bool applyBatch(const std::vector<RuntimeParameterOverride>& items, float transition, int& outHandle);
    bool cancelHandle(int handle, float transition);

    static bool readable(std::uintptr_t address, std::size_t bytes);
    template<class T> static std::optional<T> read(std::uintptr_t address) {
        if (!readable(address, sizeof(T))) return std::nullopt;
        T v{}; std::memcpy(&v, reinterpret_cast<const void*>(address), sizeof(T)); return v;
    }
private:
    bool validatePrefix(std::uintptr_t address, const unsigned char* bytes, std::size_t n);
    bool validateHookablePrefix(std::uintptr_t address, const unsigned char* bytes, std::size_t n);
    bool operationLayoutValidated_ = false;
    bool ready_ = false;
    RuntimeContext ctx_{};
    std::string status_ = "not resolved";
};
}
