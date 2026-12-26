#include "PlayerOptions.h"

#include <string.h>

#include "CmdlineParser.h"

namespace
{
    bool OptionNameEquals(const char *lhs, const char *rhs)
    {
        if (!lhs || !rhs)
            return false;
        return strcmp(lhs, rhs) == 0;
    }

    bool ApplyBoolOption(CGameConfig &config, CmdlineParser &parser, const char *longopt, char shortopt,
                         bool CGameConfig::*member, bool value)
    {
        CmdlineArg arg;
        if (!longopt && shortopt == '\0')
            return false;
        if (!parser.Next(arg, longopt, shortopt))
            return false;

        config.*member = value;
        return true;
    }

    bool ApplyIntOption(CGameConfig &config, CmdlineParser &parser, const char *longopt, char shortopt,
                        int CGameConfig::*member, bool &applied)
    {
        CmdlineArg arg;
        long value = 0;
        if (!longopt && shortopt == '\0')
            return false;
        if (!parser.Next(arg, longopt, shortopt, 1))
            return false;

        applied = arg.GetValue(0, value);
        if (applied)
            config.*member = (int)value;
        return true;
    }
}

namespace playeroptions
{
    void ApplyPathOptions(CGameConfig &config, CmdlineParser &parser)
    {
        CmdlineArg arg;
        std::string path;
        bool explicitPaths[ePathCategoryCount] = { false };

        while (!parser.Done())
        {
            bool matched = false;
#define X_PATH(category, defaultPath, cliLong, validateDir) \
            if (parser.Next(arg, cliLong, '\0', 1)) \
            { \
                if (arg.GetValue(0, path)) \
                { \
                    config.SetPath(category, path.c_str()); \
                    explicitPaths[category] = true; \
                } \
                matched = true; \
            } \
            if (matched) \
                continue;
            GAMECONFIG_PATH_FIELDS
#undef X_PATH

            parser.Skip();
        }

        parser.Reset();

        if (explicitPaths[eRootPath])
        {
            for (int i = ePluginPath; i < ePathCategoryCount; ++i)
            {
                if (!explicitPaths[i])
                    config.ResetPath((PathCategory)i);
            }
        }
    }

    void ApplyConfigOptions(CGameConfig &config, CmdlineParser &parser)
    {
        ApplyConfigOptions(config, parser, NULL, 0);
    }

    void ApplyConfigOptions(CGameConfig &config, CmdlineParser &parser, bool *overriddenFlags, size_t flagCount)
    {
        if (overriddenFlags)
        {
            for (size_t i = 0; i < flagCount; ++i)
                overriddenFlags[i] = false;
        }

        while (!parser.Done())
        {
            bool applied;
#define X_BOOL(sec,key,member,def,cliLong,cliShort,cliValue) \
            if (ApplyBoolOption(config, parser, cliLong, cliShort, &CGameConfig::member, cliValue)) \
            { \
                if (overriddenFlags && (size_t)CGameConfig::eField_##member < flagCount) \
                    overriddenFlags[CGameConfig::eField_##member] = true; \
                continue; \
            }
#define X_INT(sec,key,member,def,cliLong,cliShort) \
            if (ApplyIntOption(config, parser, cliLong, cliShort, &CGameConfig::member, applied)) \
            { \
                if (applied && overriddenFlags && (size_t)CGameConfig::eField_##member < flagCount) \
                    overriddenFlags[CGameConfig::eField_##member] = true; \
                continue; \
            }
            GAMECONFIG_FIELDS
#undef X_BOOL
#undef X_INT

            parser.Skip();
        }

        parser.Reset();
    }

    void ApplyRuntimeOptions(CGameConfig &config, CmdlineParser &parser)
    {
        ApplyRuntimeOptions(config, parser, NULL, 0);
    }

    void ApplyRuntimeOptions(CGameConfig &config, CmdlineParser &parser, bool *overriddenFlags, size_t flagCount)
    {
        ApplyPathOptions(config, parser);
        ApplyConfigOptions(config, parser, overriddenFlags, flagCount);
    }

    std::string BuildPathOnlyCommandLine(const char *originalCmdLine)
    {
        if (!originalCmdLine || originalCmdLine[0] == '\0')
            return "";

        CmdlineParser parser(originalCmdLine);
        CmdlineArg arg;
        std::string value;
        std::string out;

        // Player strips quotes literally. Only join leading dashes with =, since
        // joined values use semicolons as separators and paths may contain them.
        while (!parser.Done())
        {
#define X_PATH(category, defaultPath, cliLong, validateDir) \
            if (parser.Next(arg, cliLong, '\0', 1)) \
            { \
                if (arg.GetValue(0, value)) \
                { \
                    if (!out.empty()) \
                        out += " "; \
                    out += cliLong; \
                    out += (!value.empty() && value[0] == '-' && value.find(';') == std::string::npos) ? "=" : " "; \
                    const bool quote = value.empty() || value.find_first_of(" \t\r\n\v\f") != std::string::npos; \
                    if (quote) out += '"'; \
                    out += value; \
                    if (quote) out += '"'; \
                } \
                continue; \
            }
            GAMECONFIG_PATH_FIELDS
#undef X_PATH

            parser.Skip();
        }

        return out;
    }

    int GetConfigOptionCount()
    {
        int count = 0;
#define X_BOOL(sec,key,member,def,cliLong,cliShort,cliValue) if (cliLong || cliShort != '\0') ++count;
#define X_INT(sec,key,member,def,cliLong,cliShort) if (cliLong || cliShort != '\0') ++count;
        GAMECONFIG_FIELDS
#undef X_BOOL
#undef X_INT
        return count;
    }

    int GetPathOptionCount()
    {
        int count = 0;
#define X_PATH(category, defaultPath, cliLong, validateDir) ++count;
        GAMECONFIG_PATH_FIELDS
#undef X_PATH
        return count;
    }

    bool HasConfigOption(const char *longopt, char shortopt)
    {
#define X_BOOL(sec,key,member,def,cliLong,cliShort,cliValue) \
        if ((OptionNameEquals(cliLong, longopt) || !longopt) && cliShort == shortopt) return true;
#define X_INT(sec,key,member,def,cliLong,cliShort) \
        if ((OptionNameEquals(cliLong, longopt) || !longopt) && cliShort == shortopt) return true;
        GAMECONFIG_FIELDS
#undef X_BOOL
#undef X_INT
        return false;
    }

    bool HasPathOption(const char *longopt)
    {
#define X_PATH(category, defaultPath, cliLong, validateDir) if (OptionNameEquals(cliLong, longopt)) return true;
        GAMECONFIG_PATH_FIELDS
#undef X_PATH
        return false;
    }
}
