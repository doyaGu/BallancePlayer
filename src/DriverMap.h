#ifndef PLAYER_DRIVERMAP_H
#define PLAYER_DRIVERMAP_H

#include "GameConfig.h"
#include "XBuffer.h"
#include "XText.h"

// Public display and config calls use CK driver indices. Only INI and CLI
// numeric selectors use the historical order (ordinary, GL, then WebGPU).
class DriverMap
{
    struct Driver { int index; XText name; int rank; };
    XBuffer<Driver> m_Legacy;

public:
    void Add(int native, const char *name, bool gl)
    {
        const XText id = name ? name : "";
        const int rank = id == "webgpu" ? 2 : gl ? 1 : 0;
        Driver *pos = m_Legacy.begin();
        while (pos != m_Legacy.end() && pos->rank <= rank)
            ++pos;
        Driver driver = {native, id, rank};
        m_Legacy.Insert(pos, driver);
    }

    int Resolve(const CGameConfig &saved, int automatic) const
    {
        if (m_Legacy.IsEmpty()) return saved.driver;
        if (saved.rasterizer.IsEmpty())
            return saved.driver >= 0 && static_cast<size_t>(saved.driver) < m_Legacy.Size()
                ? m_Legacy[saved.driver].index : -1;
        if (saved.rasterizer.Compare("auto") == 0) return automatic;
        for (size_t i = 0; i < m_Legacy.Size(); ++i)
            if (m_Legacy[i].name == saved.rasterizer.CStr()) return m_Legacy[i].index;
        return -1;
    }

    bool Encode(int native, CGameConfig &saved) const
    {
        if (m_Legacy.IsEmpty())
        {
            saved.driver = native;
            saved.rasterizer.Clear();
            return true;
        }
        for (size_t i = 0; i < m_Legacy.Size(); ++i)
        {
            const Driver &d = m_Legacy[i];
            if (d.index != native) continue;
            saved.driver = static_cast<int>(i);
            // Prefer a unique provider name, retaining a compatible numeric
            // fallback for old configurations and duplicate driver names.
            saved.rasterizer.Clear();
            int matches = 0;
            for (size_t j = 0; j < m_Legacy.Size(); ++j)
                if (m_Legacy[j].name == d.name)
                    ++matches;
            if (d.name != "auto" && matches == 1)
                saved.rasterizer = d.name.CStr();
            return true;
        }
        return false;
    }
};

#endif // PLAYER_DRIVERMAP_H
