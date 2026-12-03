#include "CoordinateResolver.h"
#include "FFXVRuntime.h"
#include <Windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace ffxv {
namespace {
constexpr std::size_t kCoordinateWriteLength = 18;

bool looksPtr(std::uintptr_t p) {
    return p >= 0x10000ull && p < 0x0000800000000000ull;
}

bool matchCoordinateWrite(const std::uint8_t* p) {
    static constexpr std::array<std::uint8_t, 10> a{0x0F,0x11,0x81,0x66,0x0F,0x14,0xCA,0x0F,0x11,0x89};
    return p[0] == a[0] && p[1] == a[1] && p[2] == a[2]
        && p[7] == a[3] && p[8] == a[4] && p[9] == a[5] && p[10] == a[6]
        && p[11] == a[7] && p[12] == a[8] && p[13] == a[9];
}

void writeAbsoluteJump(std::uint8_t* out, std::uintptr_t destination) {
    // jmp qword ptr [rip+0] ; <absolute 64-bit target>
    out[0] = 0xFF; out[1] = 0x25;
    out[2] = out[3] = out[4] = out[5] = 0;
    std::memcpy(out + 6, &destination, sizeof(destination));
}
}

CoordinateResolver::~CoordinateResolver() { shutdown(); }

bool CoordinateResolver::sane(const Vec3& v) const {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z)
        && std::fabs(v.x) < 1.0e8f && std::fabs(v.y) < 1.0e8f && std::fabs(v.z) < 1.0e8f;
}

std::uintptr_t CoordinateResolver::findPositionWrite(std::uint32_t& vectorOffset) const {
    vectorOffset = 0;
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (!base || !FFXVRuntime::readable(base, sizeof(IMAGE_DOS_HEADER))) return 0;

    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    const auto ntAddress = base + static_cast<std::uintptr_t>(dos->e_lfanew);
    if (!FFXVRuntime::readable(ntAddress, sizeof(IMAGE_NT_HEADERS64))) return 0;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(ntAddress);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return 0;

    const auto* section = IMAGE_FIRST_SECTION(nt);
    std::uintptr_t firstPreferred{};
    std::uint32_t firstOffset{};

    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (!(section[i].Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        const auto sectionBegin = base + section[i].VirtualAddress;
        const auto sectionEnd = sectionBegin + static_cast<std::size_t>(section[i].Misc.VirtualSize);
        auto cursor = sectionBegin;

        while (cursor < sectionEnd) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (!VirtualQuery(reinterpret_cast<const void*>(cursor), &mbi, sizeof(mbi))) break;
            const auto regionBegin = std::max(cursor, reinterpret_cast<std::uintptr_t>(mbi.BaseAddress));
            const auto regionEnd = std::min(sectionEnd, reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize);
            const bool readable = mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));

            if (readable && regionEnd > regionBegin + kCoordinateWriteLength) {
                const auto regionSize = static_cast<std::size_t>(regionEnd - regionBegin);
                const auto* bytes = reinterpret_cast<const std::uint8_t*>(regionBegin);
                for (std::size_t off = 0; off + kCoordinateWriteLength <= regionSize; ++off) {
                    const auto* q = bytes + off;
                    if (!matchCoordinateWrite(q)) continue;
                    std::int32_t disp{};
                    std::memcpy(&disp, q + 3, sizeof(disp));
                    if (disp != 0x238 && disp != 0x248) continue;
                    if (!firstPreferred) {
                        firstPreferred = regionBegin + off;
                        firstOffset = static_cast<std::uint32_t>(disp);
                    }
                }
            }
            if (regionEnd <= cursor) break;
            cursor = regionEnd;
        }
    }

    if (firstPreferred) vectorOffset = firstOffset;
    return firstPreferred;
}

bool CoordinateResolver::installCapturePatch(std::uintptr_t target, std::uint32_t vectorOffset) {
    if (!target || !FFXVRuntime::readable(target, kCoordinateWriteLength)) return false;
    const auto* original = reinterpret_cast<const std::uint8_t*>(target);
    if (!matchCoordinateWrite(original)) return false;
    std::memcpy(originalBytes_.data(), original, originalBytes_.size());

    constexpr std::size_t kCaveSize = 96;
    constexpr std::size_t kVectorSlot = 64;   // 16-byte aligned
    constexpr std::size_t kObjectSlot = 80;   // 8-byte aligned
    auto* cave = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, kCaveSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    if (!cave) return false;
    std::memset(cave, 0x90, kCaveSize);

    std::size_t cursor = 0;
    cave[cursor++] = 0x0F; cave[cursor++] = 0x11; cave[cursor++] = 0x05;
    const auto vecNext = reinterpret_cast<std::uintptr_t>(cave + cursor + 4);
    const auto vecAddress = reinterpret_cast<std::uintptr_t>(cave + kVectorSlot);
    const auto vecRel64 = static_cast<std::intptr_t>(vecAddress) - static_cast<std::intptr_t>(vecNext);
    if (vecRel64 < INT32_MIN || vecRel64 > INT32_MAX) { VirtualFree(cave, 0, MEM_RELEASE); return false; }
    const auto vecRel = static_cast<std::int32_t>(vecRel64);
    std::memcpy(cave + cursor, &vecRel, sizeof(vecRel)); cursor += 4;

    cave[cursor++] = 0x48; cave[cursor++] = 0x89; cave[cursor++] = 0x0D;
    const auto objNext = reinterpret_cast<std::uintptr_t>(cave + cursor + 4);
    const auto objAddress = reinterpret_cast<std::uintptr_t>(cave + kObjectSlot);
    const auto objRel64 = static_cast<std::intptr_t>(objAddress) - static_cast<std::intptr_t>(objNext);
    if (objRel64 < INT32_MIN || objRel64 > INT32_MAX) { VirtualFree(cave, 0, MEM_RELEASE); return false; }
    const auto objRel = static_cast<std::int32_t>(objRel64);
    std::memcpy(cave + cursor, &objRel, sizeof(objRel)); cursor += 4;

    // Execute the exact 18 bytes we replace in the game.
    std::memcpy(cave + cursor, originalBytes_.data(), originalBytes_.size());
    cursor += originalBytes_.size();

    // Return to the instruction immediately after the replaced sequence.
    std::array<std::uint8_t, 14> back{};
    writeAbsoluteJump(back.data(), target + kCoordinateWriteLength);
    std::memcpy(cave + cursor, back.data(), back.size());

    std::array<std::uint8_t, kCoordinateWriteLength> patch{};
    patch.fill(0x90);
    writeAbsoluteJump(patch.data(), reinterpret_cast<std::uintptr_t>(cave));

    DWORD oldProtect{};
    if (!VirtualProtect(reinterpret_cast<void*>(target), patch.size(), PAGE_EXECUTE_READWRITE, &oldProtect)) {
        VirtualFree(cave, 0, MEM_RELEASE);
        return false;
    }
    std::memcpy(reinterpret_cast<void*>(target), patch.data(), patch.size());
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(target), patch.size());
    DWORD ignored{};
    VirtualProtect(reinterpret_cast<void*>(target), patch.size(), oldProtect, &ignored);

    captureCave_ = cave;
    capturedObject_ = reinterpret_cast<volatile std::uintptr_t*>(cave + kObjectSlot);
    capturedVector_ = reinterpret_cast<volatile float*>(cave + kVectorSlot);
    captureTarget_ = target;
    captureVectorOffset_ = vectorOffset;
    captureInstalled_ = true;
    return true;
}

bool CoordinateResolver::installCapture() {
    if (captureInstalled_) return true;
    if (captureTried_) return false;
    captureTried_ = true;

    std::uint32_t vectorOffset{};
    const auto target = findPositionWrite(vectorOffset);
    if (!target) {
        status_ = "position service unavailable";
        source_ = "game";
        return false;
    }
    if (!installCapturePatch(target, vectorOffset)) {
        status_ = "position service unavailable";
        source_ = "game";
        return false;
    }

    status_ = "position service ready";
    source_ = "game";
    return true;
}

bool CoordinateResolver::readCaptured(Vec3& out) {
    if (!installCapture()) return false;
    if (!capturedObject_) return false;

    const auto object = *capturedObject_;
    if (!looksPtr(object)) {
        status_ = "position service waiting";
        source_ = "game";
        return false;
    }

    const auto address = object + captureVectorOffset_;
    bool haveValue = false;
    if (FFXVRuntime::readable(address, sizeof(Vec3))) {
        std::memcpy(&out, reinterpret_cast<const void*>(address), sizeof(out));
        haveValue = sane(out);
    }
    if (!haveValue && capturedVector_) {
        MemoryBarrier();
        out.x = capturedVector_[0];
        out.y = capturedVector_[1];
        out.z = capturedVector_[2];
        haveValue = sane(out);
    }
    if (!haveValue) {
        status_ = "position service waiting";
        return false;
    }

    if (!sane(out)) return false;

    source_ = "game";
    status_ = "position ready";
    return true;
}

bool CoordinateResolver::read(Vec3& out) {
    return readCaptured(out);
}

void CoordinateResolver::shutdown() {
    if (captureInstalled_ && captureTarget_) {
        DWORD oldProtect{};
        if (VirtualProtect(reinterpret_cast<void*>(captureTarget_), originalBytes_.size(), PAGE_EXECUTE_READWRITE, &oldProtect)) {
            std::memcpy(reinterpret_cast<void*>(captureTarget_), originalBytes_.data(), originalBytes_.size());
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(captureTarget_), originalBytes_.size());
            DWORD ignored{};
            VirtualProtect(reinterpret_cast<void*>(captureTarget_), originalBytes_.size(), oldProtect, &ignored);
        }
    }
    if (captureCave_) VirtualFree(captureCave_, 0, MEM_RELEASE);
    captureCave_ = nullptr;
    capturedObject_ = nullptr;
    capturedVector_ = nullptr;
    captureTarget_ = 0;
    captureInstalled_ = false;
}
}
