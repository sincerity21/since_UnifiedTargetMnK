#pragma once

// Minimal, zero-dependency x64 14-byte indirect-jump detour helper.
// Supports RIP-independent trampoline detours AND full-function leaf replacements
// (saves/restores exact overwritten bytes on Uninstall).

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hook {

static constexpr std::size_t kAbsJumpSize    = 14; // ff 25 00 00 00 00 <abs64>
static constexpr std::size_t kMaxStolenBytes = 32;
static constexpr std::size_t kSlotSize       = 64;

inline void WriteAbsJump(std::uint8_t* dst, const void* target) {
    dst[0] = 0xFF;
    dst[1] = 0x25;
    dst[2] = 0x00;
    dst[3] = 0x00;
    dst[4] = 0x00;
    dst[5] = 0x00;
    const std::uint64_t addr = reinterpret_cast<std::uint64_t>(target);
    std::memcpy(dst + 6, &addr, sizeof(addr));
}

inline bool IsCommittedReadable(const void* address, std::size_t length) {
    if (!address || length == 0) {
        return false;
    }
    const auto* cursor = static_cast<const std::uint8_t*>(address);
    const auto* end = cursor + length;
    while (cursor < end) {
        MEMORY_BASIC_INFORMATION info{};
        if (::VirtualQuery(cursor, &info, sizeof(info)) == 0 || info.State != MEM_COMMIT) {
            return false;
        }
        if ((info.Protect & PAGE_GUARD) != 0 || (info.Protect & 0xFFu) == PAGE_NOACCESS) {
            return false;
        }
        const auto* regionEnd = static_cast<const std::uint8_t*>(info.BaseAddress) + info.RegionSize;
        if (regionEnd <= cursor) {
            return false;
        }
        cursor = regionEnd;
    }
    return true;
}

class TrampolinePool {
public:
    bool Init(std::size_t maxHooks) {
        if (m_Base) {
            return true;
        }
        m_Capacity = maxHooks * kSlotSize;
        if (m_Capacity < 4096) {
            m_Capacity = 4096;
        }
        m_Base = static_cast<std::uint8_t*>(
            ::VirtualAlloc(nullptr, m_Capacity, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        m_Used = 0;
        return m_Base != nullptr;
    }

    std::uint8_t* AllocSlot() {
        if (!m_Base || m_Used + kSlotSize > m_Capacity) {
            return nullptr;
        }
        std::uint8_t* slot = m_Base + m_Used;
        std::memset(slot, 0xCC, kSlotSize);
        m_Used += kSlotSize;
        return slot;
    }

    bool LockReadExec() {
        if (!m_Base) {
            return false;
        }
        DWORD oldProt = 0;
        if (!::VirtualProtect(m_Base, m_Capacity, PAGE_EXECUTE_READ, &oldProt)) {
            return false;
        }
        ::FlushInstructionCache(::GetCurrentProcess(), m_Base, m_Capacity);
        return true;
    }

    void Destroy() {
        if (m_Base) {
            ::VirtualFree(m_Base, 0, MEM_RELEASE);
            m_Base = nullptr;
            m_Capacity = 0;
            m_Used = 0;
        }
    }

private:
    std::uint8_t* m_Base     = nullptr;
    std::size_t   m_Capacity = 0;
    std::size_t   m_Used     = 0;
};

class Detour {
public:
    // Two-phase strict W^X install:
    //   1. Prepare() verifies expectedBytes and emits the trampoline stub while pool is PAGE_READWRITE.
    //   2. Caller calls pool.LockReadExec() (PAGE_EXECUTE_READ — never RWX).
    //   3. Commit() patches the target entry point once its trampoline is already executable.
    bool Prepare(
        TrampolinePool& pool,
        std::uint8_t* target,
        void* detourFn,
        const std::uint8_t* expectedBytes,
        std::size_t stolenLen)
    {
        if (m_Installed || m_Prepared || !target || !detourFn || stolenLen < kAbsJumpSize || stolenLen > kMaxStolenBytes) {
            return false;
        }
        if (!IsCommittedReadable(target, stolenLen)) {
            return false;
        }
        if (expectedBytes && std::memcmp(target, expectedBytes, stolenLen) != 0) {
            return false;
        }
        std::uint8_t* stub = pool.AllocSlot();
        if (!stub) {
            return false;
        }
        std::memcpy(stub, target, stolenLen);
        WriteAbsJump(stub + stolenLen, target + stolenLen);
        m_Target = target;
        m_DetourFn = detourFn;
        m_Trampoline = stub;
        m_StolenLen = stolenLen;
        m_Prepared = true;
        return true;
    }

    bool Commit() {
        if (!m_Prepared || m_Installed) {
            return false;
        }
        m_Prepared = false;
        if (!PatchTarget(m_Target, m_DetourFn, m_StolenLen)) {
            m_Target = nullptr;
            m_DetourFn = nullptr;
            m_Trampoline = nullptr;
            m_StolenLen = 0;
            return false;
        }
        return true;
    }

    void DiscardPrepared() {
        if (m_Prepared && !m_Installed) {
            m_Prepared = false;
            m_Target = nullptr;
            m_DetourFn = nullptr;
            m_Trampoline = nullptr;
            m_StolenLen = 0;
        }
    }

    // Install a standard trampoline detour over a RIP-independent prologue.
    bool Install(
        TrampolinePool& pool,
        std::uint8_t* target,
        void* detourFn,
        const std::uint8_t* expectedBytes,
        std::size_t stolenLen)
    {
        return Prepare(pool, target, detourFn, expectedBytes, stolenLen) && Commit();
    }

    // Install a full-function replacement (no trampoline call-through; verifies `verifyLen` bytes,
    // overwrites `patchLen` bytes with abs jump + NOP padding, restores on Uninstall).
    bool InstallReplace(
        std::uint8_t* target,
        void* detourFn,
        const std::uint8_t* expectedFullBytes,
        std::size_t verifyLen,
        std::size_t patchLen)
    {
        if (m_Installed || !target || !detourFn || patchLen < kAbsJumpSize || patchLen > kMaxStolenBytes || verifyLen < patchLen) {
            return false;
        }
        if (!IsCommittedReadable(target, expectedFullBytes ? verifyLen : patchLen)) {
            return false;
        }
        if (expectedFullBytes && std::memcmp(target, expectedFullBytes, verifyLen) != 0) {
            return false;
        }
        if (!PatchTarget(target, detourFn, patchLen)) {
            return false;
        }
        m_Trampoline = nullptr;
        return true;
    }

    void Uninstall() {
        if (!m_Installed || !m_Target) {
            return;
        }
        DWORD oldProt = 0;
        if (::VirtualProtect(m_Target, m_StolenLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
            std::memcpy(m_Target, m_OriginalBytes, m_StolenLen);
            DWORD dummy = 0;
            ::VirtualProtect(m_Target, m_StolenLen, oldProt, &dummy);
            ::FlushInstructionCache(::GetCurrentProcess(), m_Target, m_StolenLen);
        }
        m_Installed = false;
        m_Prepared = false;
        m_Target = nullptr;
        m_DetourFn = nullptr;
        m_Trampoline = nullptr;
        m_StolenLen = 0;
    }

    bool IsInstalled() const { return m_Installed; }

    template <typename Fn>
    Fn Original() const {
        return reinterpret_cast<Fn>(m_Trampoline);
    }

private:
    bool PatchTarget(std::uint8_t* target, void* detourFn, std::size_t patchLen) {
        std::memcpy(m_OriginalBytes, target, patchLen);
        DWORD oldProt = 0;
        if (!::VirtualProtect(target, patchLen, PAGE_EXECUTE_READWRITE, &oldProt)) {
            return false;
        }
        WriteAbsJump(target, detourFn);
        for (std::size_t i = kAbsJumpSize; i < patchLen; ++i) {
            target[i] = 0x90; // NOP
        }
        DWORD dummy = 0;
        ::VirtualProtect(target, patchLen, oldProt, &dummy);
        ::FlushInstructionCache(::GetCurrentProcess(), target, patchLen);

        m_Target = target;
        m_StolenLen = patchLen;
        m_Installed = true;
        return true;
    }

    std::uint8_t* m_Target                        = nullptr;
    void*         m_DetourFn                      = nullptr;
    std::uint8_t* m_Trampoline                    = nullptr;
    std::uint8_t  m_OriginalBytes[kMaxStolenBytes] = {};
    std::size_t   m_StolenLen                     = 0;
    bool          m_Prepared                      = false;
    bool          m_Installed                     = false;
};

} // namespace hook
