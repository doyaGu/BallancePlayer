#ifndef PLAYER_THREAD_SCHEDULING_H
#define PLAYER_THREAD_SCHEDULING_H

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#if defined(_WIN32_WINNT_WIN10) && _WIN32_WINNT >= _WIN32_WINNT_WIN10 && defined(SYSTEM_CPU_SET_INFORMATION_REALTIME)
#define BALLANCE_HAS_CPU_SETS

namespace player_scheduling
{
// Keep all equally ranked cores available. Narrowing to a single physical
// core can make stalls longer when another thread needs the same core.
struct PreferredCores
{
    static constexpr ULONG Capacity = 64;
    ULONG ids[Capacity] = {};
    ULONG count = 0;
};

inline PreferredCores SelectCores(const SYSTEM_CPU_SET_INFORMATION *sets, ULONG bytes)
{
    PreferredCores result;
    BYTE efficiency = 0, highest = 0, lowest = 255;
    const BYTE *cursor = reinterpret_cast<const BYTE *>(sets);
    while (bytes)
    {
        if (bytes < sizeof(*sets))
            return {};
        const auto *entry = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION *>(cursor);
        if (entry->Size < sizeof(*sets) || entry->Size > bytes ||
            entry->Size % alignof(SYSTEM_CPU_SET_INFORMATION))
            return {};
        bytes -= entry->Size;
        cursor += entry->Size;
        if (entry->Type != CpuSetInformation)
            continue;
        const auto &cpu = entry->CpuSet;
        if (cpu.Group || cpu.Allocated || cpu.RealTime)
            return {};
        if (cpu.EfficiencyClass < efficiency)
            continue;
        if (cpu.EfficiencyClass > efficiency)
        {
            efficiency = cpu.EfficiencyClass;
            highest = 0;
            lowest = 255;
            result.count = 0;
        }
        if (cpu.SchedulingClass < lowest)
            lowest = cpu.SchedulingClass;
        if (!result.count || cpu.SchedulingClass > highest)
        {
            highest = cpu.SchedulingClass;
            result.count = 0;
        }
        if (cpu.SchedulingClass == highest)
        {
            if (result.count == PreferredCores::Capacity)
                return {};
            result.ids[result.count++] = cpu.Id;
        }
    }
    return highest > lowest ? result : PreferredCores{};
}

class ScopedPreferredCores
{
public:
    ScopedPreferredCores() = default;
    ScopedPreferredCores(const ScopedPreferredCores &) = delete;
    ScopedPreferredCores &operator=(const ScopedPreferredCores &) = delete;

    bool Apply()
    {
        // Resolve at runtime so older Windows releases can still start Player.
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        if (!kernel || m_Set)
            return false;
        auto query = reinterpret_cast<decltype(&GetSystemCpuSetInformation)>(
            GetProcAddress(kernel, "GetSystemCpuSetInformation"));
        auto processSets = reinterpret_cast<decltype(&GetProcessDefaultCpuSets)>(
            GetProcAddress(kernel, "GetProcessDefaultCpuSets"));
        auto threadSets = reinterpret_cast<decltype(&GetThreadSelectedCpuSets)>(
            GetProcAddress(kernel, "GetThreadSelectedCpuSets"));
        auto select = reinterpret_cast<decltype(&SetThreadSelectedCpuSets)>(
            GetProcAddress(kernel, "SetThreadSelectedCpuSets"));
        if (!query || !processSets || !threadSets || !select)
            return false;

        HANDLE process = GetCurrentProcess(), thread = GetCurrentThread();
        DWORD_PTR allowed, system;
        GROUP_AFFINITY affinity = {};
        ULONG count = 0;
        if (!GetProcessAffinityMask(process, &allowed, &system) || allowed != system ||
            !GetThreadGroupAffinity(thread, &affinity) || affinity.Group || affinity.Mask != allowed ||
            !processSets(process, nullptr, 0, &count) || count ||
            !threadSets(thread, nullptr, 0, &count) || count)
            return false;

        SYSTEM_CPU_SET_INFORMATION sets[PreferredCores::Capacity];
        ULONG bytes = 0;
        if (!query(sets, sizeof(sets), &bytes, process, 0))
            return false;
        const PreferredCores cores = SelectCores(sets, bytes);
        if (!cores.count || !select(thread, cores.ids, cores.count))
            return false;
        m_Set = select;
        return true;
    }

    ~ScopedPreferredCores()
    {
        if (m_Set)
            m_Set(GetCurrentThread(), nullptr, 0);
    }

private:
    decltype(&SetThreadSelectedCpuSets) m_Set = nullptr;
};
}
#endif
#endif
#endif
