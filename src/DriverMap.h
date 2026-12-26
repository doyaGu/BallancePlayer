#pragma once
#include "GameConfig.h"
#include <algorithm>
#include <string>
#include <vector>

// Public display and config calls use CK driver indices. Only INI and CLI
// numeric selectors use the historical order (ordinary, GL, then WebGPU).
class DriverMap
{
    struct Driver { int index; std::string name; int rank; };
    std::vector<Driver> m_Legacy;

public:
    void Add(int native, const char *name, bool gl)
    {
        const std::string id = name ? name : "";
        const int rank = id == "webgpu" ? 2 : gl ? 1 : 0;
        auto pos = std::find_if(m_Legacy.begin(), m_Legacy.end(),
                                [rank](const Driver &d) { return d.rank > rank; });
        m_Legacy.insert(pos, {native, id, rank});
    }

    int Resolve(const CGameConfig &saved, int automatic) const
    {
        if (m_Legacy.empty()) return saved.driver;
        if (saved.rasterizer.IsEmpty())
            return saved.driver >= 0 && static_cast<size_t>(saved.driver) < m_Legacy.size()
                ? m_Legacy[saved.driver].index : -1;
        if (saved.rasterizer.Compare("auto") == 0) return automatic;
        for (const auto &d : m_Legacy)
            if (d.name == saved.rasterizer.CStr()) return d.index;
        return -1;
    }

    bool Encode(int native, CGameConfig &saved) const
    {
        if (m_Legacy.empty())
        {
            saved.driver = native;
            saved.rasterizer.Clear();
            return true;
        }
        for (size_t i = 0; i < m_Legacy.size(); ++i)
        {
            const auto &d = m_Legacy[i];
            if (d.index != native) continue;
            saved.driver = static_cast<int>(i);
            // Prefer a unique provider name, retaining a compatible numeric
            // fallback for old configurations and duplicate driver names.
            saved.rasterizer.Clear();
            if (d.name != "auto" && std::count_if(m_Legacy.begin(), m_Legacy.end(),
                    [&](const Driver &candidate) { return candidate.name == d.name; }) == 1)
                saved.rasterizer = d.name.c_str();
            return true;
        }
        return false;
    }
};
