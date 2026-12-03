#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace ffxv {
struct Vec3 { float x{}, y{}, z{}; };

class CoordinateResolver {
public:
    CoordinateResolver() = default;
    ~CoordinateResolver();

    bool read(Vec3& out);
    void shutdown();

    const std::string& status() const { return status_; }
    const std::string& source() const { return source_; }

private:
    bool installCapture();
    bool readCaptured(Vec3& out);
    bool sane(const Vec3& v) const;
    std::uintptr_t findPositionWrite(std::uint32_t& vectorOffset) const;
    bool installCapturePatch(std::uintptr_t target, std::uint32_t vectorOffset);

    std::string status_ = "not ready";
    std::string source_ = "none";
    bool captureTried_{};
    bool captureInstalled_{};
    std::uintptr_t captureTarget_{};
    std::uint32_t captureVectorOffset_{};
    void* captureCave_{};
    volatile std::uintptr_t* capturedObject_{};
    volatile float* capturedVector_{};
    std::array<std::uint8_t, 18> originalBytes_{};
};
}
