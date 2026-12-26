#ifndef PLAYER_PLAYEROPTIONS_H
#define PLAYER_PLAYEROPTIONS_H

#include "GameConfig.h"

class CmdlineParser;

namespace playeroptions
{
    void ApplyPathOptions(CGameConfig &config, CmdlineParser &parser);
    void ApplyConfigOptions(CGameConfig &config, CmdlineParser &parser);
    void ApplyConfigOptions(CGameConfig &config, CmdlineParser &parser, bool *overriddenFlags, size_t flagCount);
    void ApplyRuntimeOptions(CGameConfig &config, CmdlineParser &parser);
    void ApplyRuntimeOptions(CGameConfig &config, CmdlineParser &parser, bool *overriddenFlags, size_t flagCount);
    std::string BuildPathOnlyCommandLine(const char *originalCmdLine);

    int GetConfigOptionCount();
    int GetPathOptionCount();
    bool HasConfigOption(const char *longopt, char shortopt);
    bool HasPathOption(const char *longopt);
}

#endif // PLAYER_PLAYEROPTIONS_H
