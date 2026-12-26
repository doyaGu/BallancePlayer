#ifndef BALLANCE_PLAYER_HOST_API_H
#define BALLANCE_PLAYER_HOST_API_H

#include <stddef.h>

#if defined(_MSC_VER) && (_MSC_VER < 1600)
typedef signed short       bp_int16_t;
typedef unsigned short     bp_uint16_t;
typedef signed int         bp_int32_t;
typedef unsigned int       bp_uint32_t;
typedef signed __int64     bp_int64_t;
typedef unsigned __int64   bp_uint64_t;
#else
#include <stdint.h>
typedef int16_t            bp_int16_t;
typedef uint16_t           bp_uint16_t;
typedef int32_t            bp_int32_t;
typedef uint32_t           bp_uint32_t;
typedef int64_t            bp_int64_t;
typedef uint64_t           bp_uint64_t;
#endif

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define BP_CDECL __cdecl
#ifdef BALLANCE_PLAYER_HOST_EXPORTS
#define BP_HOST_EXPORT __declspec(dllexport)
#else
#define BP_HOST_EXPORT
#endif
#else
#define BP_CDECL
#define BP_HOST_EXPORT
#endif

#pragma pack(push, 8)

/* ============================================================================
 * Entry Point & Interface Versioning
 * ============================================================================ */

#define BP_HOST_ENTRY_SYMBOL       "BP_GetHostInterface"

#define BP_HOST_INTERFACE_ID       "player.host"
#define BP_HOST_INTERFACE_MAJOR    1
#define BP_HOST_INTERFACE_MINOR    1

#define BP_CONFIG_INTERFACE_ID     "player.config"
#define BP_CONFIG_INTERFACE_MAJOR  1
#define BP_CONFIG_INTERFACE_MINOR  0

#define BP_DISPLAY_INTERFACE_ID    "player.display"
#define BP_DISPLAY_INTERFACE_MAJOR 1
#define BP_DISPLAY_INTERFACE_MINOR 0

#define BP_WINDOW_COORD_AUTO       2147483647

#define BP_STRUCT_END(type, lastMember) \
    (offsetof(type, lastMember) + sizeof(((type *)0)->lastMember))

typedef enum BP_Status {
    BP_OK                     =  0,
    BP_ERROR_INVALID_ARGUMENT = -1,
    BP_ERROR_NOT_FOUND        = -2,
    BP_ERROR_VERSION_MISMATCH = -3,
    BP_ERROR_NOT_READY        = -4,
    BP_ERROR_WRONG_THREAD     = -5,
    BP_ERROR_TYPE_MISMATCH    = -6,
    BP_ERROR_OUT_OF_RANGE     = -7,
    BP_ERROR_CONFLICT         = -8,
    BP_ERROR_IO_FAILED        = -9,
    BP_ERROR_UNSUPPORTED      = -10,
    BP_ERROR_BUSY             = -11,
    BP_ERROR_BUFFER_TOO_SMALL = -12,
    BP_ERROR_INTERNAL         = -13,
    BP_STATUS_FORCE_32BIT     = 0x7fffffff
} BP_Status;

typedef struct BP_InterfaceHeader {
    size_t StructSize;
    bp_uint16_t MajorVersion;
    bp_uint16_t MinorVersion;
    const char *InterfaceId;
} BP_InterfaceHeader;

#define BP_IFACE_HEADER(type, id, major, minor) \
    { sizeof(type), (major), (minor), (id) }

#define BP_IFACE_HAS(iface, type, member)                                \
    ((iface) != NULL &&                                                  \
     (iface)->Header.StructSize >= BP_STRUCT_END(type, member) &&        \
     (iface)->member != NULL)

/* Exported by Player.exe. Available from end of CGamePlayer::Init() until
 * CGamePlayer::ShutdownEngine() completes. Main-thread only. */
typedef bp_int32_t (BP_CDECL *BP_GetHostInterfaceFn)(
    const char *interfaceId,
    bp_uint16_t majorVersion,
    const void **outInterface);

BP_HOST_EXPORT bp_int32_t BP_CDECL BP_GetHostInterface(
    const char *interfaceId,
    bp_uint16_t majorVersion,
    const void **outInterface);

/* ============================================================================
 * 1. player.host (v1.1)
 * ============================================================================ */

typedef enum BP_HostCapability {
    BP_HOST_CAP_NONE           = 0,
    BP_HOST_CAP_CONFIG         = 1u << 0,
    BP_HOST_CAP_DISPLAY        = 1u << 1,
    BP_HOST_CAP_RESTART        = 1u << 2,
    BP_HOST_CAP_STATIC_MODULES = 1u << 3,
    BP_HOST_CAP_FORCE_32BIT    = 0x7fffffff
} BP_HostCapability;

typedef enum BP_PathKind {
    BP_PATH_CONFIG          = 0,
    BP_PATH_LOG             = 1,
    BP_PATH_CMO             = 2,
    BP_PATH_ROOT            = 3,
    BP_PATH_PLUGINS         = 4,
    BP_PATH_RENDER_ENGINES  = 5,
    BP_PATH_MANAGERS        = 6,
    BP_PATH_BUILDING_BLOCKS = 7,
    BP_PATH_SOUNDS          = 8,
    BP_PATH_BITMAPS         = 9,
    BP_PATH_DATA            = 10,
    BP_PATH_EXECUTABLE      = 11,
    BP_PATH_FORCE_32BIT     = 0x7fffffff
} BP_PathKind;

typedef enum BP_RestartFlags {
    BP_RESTART_DEFAULT               = 0,
    /* Keep explicit path CLI args (--config, --root-path, etc.) and drop
     * runtime override args (--fullscreen, --width, etc.) so Player.ini wins. */
    BP_RESTART_DROP_RUNTIME_CLI_ARGS = 1u << 0,
    BP_RESTART_FLAGS_FORCE_32BIT     = 0x7fffffff
} BP_RestartFlags;

typedef struct BP_HostInfo {
    size_t StructSize;
    const char *HostName;        /* Static UTF-8, e.g. "BallancePlayer" */
    const char *VersionString;   /* Static UTF-8, e.g. "1.0.0.0" */
    const char *Author;          /* Static UTF-8 */
    const char *Description;     /* Static UTF-8 */
    void *MainWindowHandle;      /* HWND */
    void *RenderWindowHandle;    /* HWND (may equal MainWindowHandle) */
    bp_uint16_t VersionMajor;
    bp_uint16_t VersionMinor;
    bp_uint16_t VersionPatch;
    bp_uint16_t VersionTweak;
    bp_uint32_t Capabilities;    /* Bitmask of BP_HostCapability */
    bp_uint32_t MainThreadId;
} BP_HostInfo;
#define BP_HOST_INFO_1_0_SIZE BP_STRUCT_END(BP_HostInfo, MainThreadId)

typedef struct BP_RestartState {
    size_t StructSize;
    bp_int32_t RestartSupported;
    bp_int32_t RestartRequired;
    bp_int32_t RestartScheduled;
    bp_uint32_t PendingSettingCount;
} BP_RestartState;
#define BP_RESTART_STATE_1_0_SIZE BP_STRUCT_END(BP_RestartState, PendingSettingCount)

typedef struct BP_RestartRequest {
    size_t StructSize;
    bp_uint32_t Flags;           /* Bitmask of BP_RestartFlags */
} BP_RestartRequest;
#define BP_RESTART_REQUEST_1_0_SIZE BP_STRUCT_END(BP_RestartRequest, Flags)

typedef struct BP_HostInterface {
    BP_InterfaceHeader Header;

    bp_int32_t (BP_CDECL *GetHostInfo)(BP_HostInfo *outInfo);

    /* Writes a NUL-terminated UTF-8 path.
     * - buffer == NULL && capacity == 0: writes *outRequiredLength (excl. NUL), returns BP_OK.
     * - buffer == NULL && capacity > 0: returns BP_ERROR_INVALID_ARGUMENT.
     * - buffer != NULL && capacity <= required: writes truncated NUL-terminated string,
     *   writes *outRequiredLength, returns BP_ERROR_BUFFER_TOO_SMALL. */
    bp_int32_t (BP_CDECL *GetPath)(
        BP_PathKind kind,
        char *buffer,
        size_t capacity,
        size_t *outRequiredLength);

    bp_int32_t (BP_CDECL *GetRestartState)(BP_RestartState *outState);

    /* Schedules graceful shutdown and relaunch after releasing the instance mutex.
     * Returns BP_ERROR_BUSY if a restart is already scheduled. */
    bp_int32_t (BP_CDECL *RequestRestart)(const BP_RestartRequest *request);
    /* v1.1. Static UTF-8 JSON from .bphost. Installation state is main-thread only. */
    const char *(BP_CDECL *GetCapabilities)(void);
    bp_int32_t (BP_CDECL *HasInstallationLock)(void);
    /* Main thread. Step returns BP_ERROR_BUSY to keep pumping events without
       advancing CK. NotifyExit runs once, before engine shutdown. */
    bp_int32_t (BP_CDECL *RegisterCleanup)(void *owner,
        bp_int32_t (BP_CDECL *step)(void *), void (BP_CDECL *notifyExit)(void *));
    bp_int32_t (BP_CDECL *CompleteCleanup)(void *owner);
} BP_HostInterface;
#define BP_HOST_INTERFACE_1_1_SIZE BP_STRUCT_END(BP_HostInterface, CompleteCleanup)
#define BP_HOST_INTERFACE_1_0_SIZE BP_STRUCT_END(BP_HostInterface, RequestRestart)

/* ============================================================================
 * 2. player.config (v1.0)
 * ============================================================================ */

typedef enum BP_ValueType {
    BP_VALUE_NONE        = 0,
    BP_VALUE_BOOL        = 1,
    BP_VALUE_INT         = 2,
    /* Reserved for future minor versions: FLOAT = 3, STRING = 4 */
    BP_VALUE_FORCE_32BIT = 0x7fffffff
} BP_ValueType;

typedef enum BP_SettingSemantic {
    BP_SEMANTIC_DEFAULT         = 0,
    BP_SEMANTIC_CHOICE          = 1, /* Discrete enum; query via GetChoiceInfo */
    BP_SEMANTIC_WINDOW_COORD    = 2, /* Signed pixel coord; BP_WINDOW_COORD_AUTO = center */
    BP_SEMANTIC_DISPLAY_COUPLED = 3, /* Coupled display surface setting */
    BP_SEMANTIC_FORCE_32BIT     = 0x7fffffff
} BP_SettingSemantic;

typedef enum BP_SettingFlags {
    BP_SETTING_NONE              = 0,
    BP_SETTING_LIVE_APPLY        = 1u << 0, /* Effective immediately or next Update() */
    BP_SETTING_DEFERRED_APPLY    = 1u << 1, /* Applied on next Update() safe point */
    BP_SETTING_REQUIRES_RESTART  = 1u << 2, /* Requires Player restart to take effect */
    BP_SETTING_ONE_SHOT          = 1u << 3, /* Auto-reset after next startup (ManualSetup) */
    BP_SETTING_HAS_RANGE         = 1u << 4, /* MinIntValue / MaxIntValue are valid */
    BP_SETTING_READ_ONLY         = 1u << 5, /* Cannot be modified via Config::ApplyEdits */
    BP_SETTING_DISPLAY_COUPLED   = 1u << 6, /* Prefer player.display for UX */
    BP_SETTING_FLAGS_FORCE_32BIT = 0x7fffffff
} BP_SettingFlags;

typedef enum BP_SettingStateFlags {
    BP_SETTING_STATE_NONE             = 0,
    BP_SETTING_STATE_CLI_OVERRIDDEN   = 1u << 0, /* Overridden by CLI argument */
    BP_SETTING_STATE_RESTART_PENDING  = 1u << 1, /* Persistent != Startup for restart-only item */
    BP_SETTING_STATE_DEFERRED_PENDING = 1u << 2, /* Queued for next Update() */
    BP_SETTING_STATE_FORCE_32BIT      = 0x7fffffff
} BP_SettingStateFlags;

/* Opt-out flags: zero-initialized (BP_APPLY_DEFAULT) validates, persists, and live-applies. */
typedef enum BP_ApplyFlags {
    BP_APPLY_DEFAULT           = 0,
    BP_APPLY_NO_PERSIST        = 1u << 0, /* Do not write Player.ini */
    BP_APPLY_NO_LIVE           = 1u << 1, /* Do not apply to live runtime state */
    BP_APPLY_VALIDATE_ONLY     = 1u << 2, /* Dry-run validation with no side effects */
    BP_APPLY_FLAGS_FORCE_32BIT = 0x7fffffff
} BP_ApplyFlags;

typedef struct BP_SettingValue {
    BP_ValueType Type;
    bp_uint32_t Reserved0;       /* Must be 0 (explicit 8-byte alignment padding) */
    union {
        bp_int32_t BoolValue;
        bp_int32_t IntValue;
        bp_int64_t ReservedInt64;
        double ReservedDouble;
    } Data;
} BP_SettingValue;

typedef struct BP_ConfigRevisions {
    size_t StructSize;
    bp_uint32_t Reserved0;       /* Must be 0 on 32-bit for 8-byte alignment */
    bp_uint64_t SchemaRevision;  /* Constant for one Player session */
    bp_uint64_t ValueRevision;   /* Increments on any runtime or persistent config change */
} BP_ConfigRevisions;
#define BP_CONFIG_REVISIONS_1_0_SIZE BP_STRUCT_END(BP_ConfigRevisions, ValueRevision)

typedef struct BP_CategoryInfo {
    size_t StructSize;
    bp_uint32_t CategoryIndex;
    const char *Id;              /* Static UTF-8 INI section name, e.g. "Window" */
    const char *Label;           /* Static UTF-8 display name */
    const char *Description;     /* Static UTF-8 description */
    bp_uint32_t SettingCount;
} BP_CategoryInfo;
#define BP_CATEGORY_INFO_1_0_SIZE BP_STRUCT_END(BP_CategoryInfo, SettingCount)

typedef struct BP_SettingChoice {
    size_t StructSize;
    bp_int32_t Value;
    const char *Key;             /* Static stable identifier, e.g. "overwrite", "en" */
    const char *Label;           /* Static UTF-8 display label, e.g. "Overwrite", "English" */
} BP_SettingChoice;
#define BP_SETTING_CHOICE_1_0_SIZE BP_STRUCT_END(BP_SettingChoice, Label)

typedef struct BP_SettingSchema {
    size_t StructSize;
    bp_uint32_t SettingIndex;
    const char *Section;         /* Static UTF-8, e.g. "Window" */
    const char *Key;             /* Static UTF-8, e.g. "Borderless" */
    const char *Label;           /* Static UTF-8, e.g. "Borderless Window" */
    const char *Description;     /* Static UTF-8 help text */
    bp_uint32_t CategoryIndex;
    BP_ValueType Type;
    BP_SettingSemantic Semantic;
    bp_uint32_t Flags;           /* Bitmask of BP_SettingFlags */
    BP_SettingValue DefaultValue;
    bp_int32_t MinIntValue;      /* Valid when BP_SETTING_HAS_RANGE is set */
    bp_int32_t MaxIntValue;      /* Valid when BP_SETTING_HAS_RANGE is set */
    bp_uint32_t ChoiceCount;     /* Non-zero when BP_SEMANTIC_CHOICE */
    bp_uint32_t Reserved0;       /* Must be 0 */
} BP_SettingSchema;
#define BP_SETTING_SCHEMA_1_0_SIZE BP_STRUCT_END(BP_SettingSchema, Reserved0)

typedef struct BP_SettingState {
    size_t StructSize;
    bp_uint32_t StateFlags;      /* Bitmask of BP_SettingStateFlags */
    BP_SettingValue RuntimeValue;
    BP_SettingValue PersistentValue;
    BP_SettingValue StartupValue;
} BP_SettingState;
#define BP_SETTING_STATE_1_0_SIZE BP_STRUCT_END(BP_SettingState, StartupValue)

typedef struct BP_ConfigEdit {
    size_t StructSize;
    bp_int32_t HasBaseValue;     /* When non-zero, validates against current PersistentValue */
    const char *Section;
    const char *Key;
    BP_SettingValue NewValue;
    BP_SettingValue BaseValue;
} BP_ConfigEdit;
#define BP_CONFIG_EDIT_1_0_SIZE BP_STRUCT_END(BP_ConfigEdit, BaseValue)

typedef struct BP_ConfigApplyRequest {
    size_t StructSize;
    bp_uint32_t Flags;                  /* Bitmask of BP_ApplyFlags (0 = persist + live) */
    bp_uint64_t ExpectedSchemaRevision; /* 0 disables schema revision check */
    bp_uint64_t ExpectedValueRevision;  /* 0 disables global value CAS (prefer per-edit BaseValue) */
    const BP_ConfigEdit *Edits;
    size_t EditCount;
} BP_ConfigApplyRequest;
#define BP_CONFIG_APPLY_REQUEST_1_0_SIZE BP_STRUCT_END(BP_ConfigApplyRequest, EditCount)

typedef struct BP_ConfigApplyResult {
    size_t StructSize;
    bp_uint32_t AppliedLiveCount;
    bp_uint64_t NewValueRevision;
    size_t FailedEditIndex;      /* Valid on error; (size_t)-1 if error is batch-global */
    bp_uint32_t DeferredCount;
    bp_uint32_t RestartPendingCount;
    bp_int32_t SavedToDisk;
    bp_int32_t RestartRequired;
    bp_uint32_t Reserved0;
} BP_ConfigApplyResult;
#define BP_CONFIG_APPLY_RESULT_1_0_SIZE BP_STRUCT_END(BP_ConfigApplyResult, Reserved0)

typedef struct BP_ConfigInterface {
    BP_InterfaceHeader Header;

    bp_int32_t (BP_CDECL *GetRevisions)(BP_ConfigRevisions *outRevisions);

    bp_int32_t (BP_CDECL *GetCategoryCount)(bp_uint32_t *outCount);
    bp_int32_t (BP_CDECL *GetCategoryInfo)(
        bp_uint32_t categoryIndex,
        BP_CategoryInfo *outInfo);

    bp_int32_t (BP_CDECL *GetSettingCount)(bp_uint32_t *outCount);
    bp_int32_t (BP_CDECL *GetSettingSchema)(
        bp_uint32_t settingIndex,
        BP_SettingSchema *outSchema);

    bp_int32_t (BP_CDECL *FindSetting)(
        const char *section,
        const char *key,
        bp_uint32_t *outSettingIndex);

    bp_int32_t (BP_CDECL *GetChoiceInfo)(
        bp_uint32_t settingIndex,
        bp_uint32_t choiceIndex,
        BP_SettingChoice *outChoice);

    bp_int32_t (BP_CDECL *GetSettingState)(
        bp_uint32_t settingIndex,
        BP_SettingState *outState);

    /* Atomic validate -> persist (rollback on I/O error) -> apply/enqueue. */
    bp_int32_t (BP_CDECL *ApplyEdits)(
        const BP_ConfigApplyRequest *request,
        BP_ConfigApplyResult *outResult);

    /* Explicitly flushes m_PersistentConfig to Player.ini. */
    bp_int32_t (BP_CDECL *Save)(void);

    /* Resets all (section == NULL) or one category's settings to defaults.
     * Falls back to a driver-supported display mode if compiled default 640x480
     * is unavailable on the active monitor/driver. */
    bp_int32_t (BP_CDECL *ResetDefaults)(
        const char *section,
        bp_uint32_t applyFlags,
        BP_ConfigApplyResult *outResult);
} BP_ConfigInterface;

/* ============================================================================
 * 3. player.display (v1.0)
 * ============================================================================ */

typedef enum BP_DisplayModeFilter {
    BP_DISPLAY_MODE_FILTER_ALL              = 0,
    BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ = 1,
    BP_DISPLAY_MODE_FILTER_FORCE_32BIT      = 0x7fffffff
} BP_DisplayModeFilter;

typedef enum BP_DisplayModeFlags {
    BP_DISPLAY_MODE_NONE        = 0,
    BP_DISPLAY_MODE_WIDESCREEN  = 1u << 0, /* Aspect ratio != 4:3 */
    BP_DISPLAY_MODE_HIGH_RES    = 1u << 1, /* Width > 1600 */
    /* Active driver and live dimensions/depth. ALL matches the native index,
       DEDUP marks its group. A custom window need not match any entry. */
    BP_DISPLAY_MODE_CURRENT     = 1u << 2,
    BP_DISPLAY_MODE_FORCE_32BIT = 0x7fffffff
} BP_DisplayModeFlags;

typedef enum BP_DisplayFieldMask {
    BP_DISPLAY_FIELD_NONE        = 0,
    BP_DISPLAY_FIELD_DRIVER      = 1u << 0,
    BP_DISPLAY_FIELD_MODE        = 1u << 1, /* Width + Height + Bpp */
    BP_DISPLAY_FIELD_FULLSCREEN  = 1u << 2,
    BP_DISPLAY_FIELD_FORCE_32BIT = 0x7fffffff
} BP_DisplayFieldMask;

typedef struct BP_DriverInfo {
    size_t StructSize;
    bp_int32_t DriverIndex;
    bp_uint32_t RawModeCount;
    bp_uint32_t Flags;
    char Name[128];
    size_t NameLength;
    char Description[256];
    size_t DescriptionLength;
} BP_DriverInfo;
#define BP_DRIVER_INFO_1_0_SIZE BP_STRUCT_END(BP_DriverInfo, DescriptionLength)

typedef struct BP_DisplayModeInfo {
    size_t StructSize;
    bp_int32_t NativeModeIndex;  /* Index in VxDriverDesc::DisplayModes */
    bp_int32_t Width;
    bp_int32_t Height;
    bp_int32_t Bpp;
    bp_int32_t RefreshRate;
    bp_uint32_t Flags;           /* Bitmask of BP_DisplayModeFlags */
} BP_DisplayModeInfo;
#define BP_DISPLAY_MODE_INFO_1_0_SIZE BP_STRUCT_END(BP_DisplayModeInfo, Flags)

typedef struct BP_DisplayState {
    size_t StructSize;
    bp_uint32_t Reserved0;
    bp_uint64_t Revision;
    bp_int32_t Driver;           /* Active runtime driver */
    bp_int32_t PersistentDriver; /* Saved driver (may differ until restart) */
    bp_int32_t NativeScreenMode; /* May be a desktop fallback for a custom window */
    bp_int32_t Width;            /* Active dimensions, in logical window units on SDL */
    bp_int32_t Height;           /* Use player.config for saved dimensions and depth */
    bp_int32_t Bpp;              /* Resolved runtime color depth */
    bp_int32_t RefreshRate;
    bp_int32_t FullScreen;       /* Desired / persistent fullscreen state */
    bp_int32_t RenderFullScreen; /* Actual CKRenderContext::IsFullScreen() (0 during Alt+Tab suspend) */
    bp_int32_t TransitionPending;
    bp_int32_t LastApplyStatus;  /* BP_Status of last deferred transition */
    char LastApplyMessage[256];
    size_t LastApplyMessageLength;
} BP_DisplayState;
#define BP_DISPLAY_STATE_1_0_SIZE BP_STRUCT_END(BP_DisplayState, LastApplyMessageLength)

typedef struct BP_DisplayApplyRequest {
    size_t StructSize;
    bp_uint32_t FieldMask;        /* Bitmask of BP_DisplayFieldMask */
    bp_uint64_t ExpectedRevision; /* 0 disables revision check */
    bp_uint32_t ApplyFlags;       /* Bitmask of BP_ApplyFlags (0 = persist + live) */
    bp_int32_t Driver;
    bp_int32_t Width;
    bp_int32_t Height;
    bp_int32_t Bpp;
    bp_int32_t FullScreen;
} BP_DisplayApplyRequest;
#define BP_DISPLAY_APPLY_REQUEST_1_0_SIZE BP_STRUCT_END(BP_DisplayApplyRequest, FullScreen)

typedef struct BP_DisplayApplyResult {
    size_t StructSize;
    bp_int32_t ResolvedNativeModeIndex;
    bp_uint64_t NewDisplayRevision;
    bp_uint64_t NewConfigRevision;
    bp_int32_t Deferred;
    bp_int32_t SavedToDisk;
    bp_int32_t RestartRequired;  /* Non-zero when Driver changed windowed or Bpp changed */
    bp_uint32_t Reserved0;
} BP_DisplayApplyResult;
#define BP_DISPLAY_APPLY_RESULT_1_0_SIZE BP_STRUCT_END(BP_DisplayApplyResult, Reserved0)

typedef struct BP_DisplayInterface {
    BP_InterfaceHeader Header;

    bp_int32_t (BP_CDECL *GetRevision)(bp_uint64_t *outRevision);
    bp_int32_t (BP_CDECL *GetState)(BP_DisplayState *outState);

    bp_int32_t (BP_CDECL *GetDriverCount)(bp_uint32_t *outCount);
    bp_int32_t (BP_CDECL *GetDriverInfo)(
        bp_int32_t driverIndex,
        BP_DriverInfo *outInfo);

    bp_int32_t (BP_CDECL *GetDisplayModeCount)(
        bp_int32_t driverIndex,
        BP_DisplayModeFilter filter,
        bp_uint32_t *outCount);
    bp_int32_t (BP_CDECL *GetDisplayModeInfo)(
        bp_int32_t driverIndex,
        bp_uint32_t modeIndex,
        BP_DisplayModeFilter filter,
        BP_DisplayModeInfo *outInfo);

    /* Validates mode/driver synchronously, persists unless BP_APPLY_NO_PERSIST,
     * and queues the actual render/window transition for the next Update(). */
    bp_int32_t (BP_CDECL *ApplyDisplay)(
        const BP_DisplayApplyRequest *request,
        BP_DisplayApplyResult *outResult);
} BP_DisplayInterface;

#pragma pack(pop)

#ifdef __cplusplus
}
#endif

#endif /* BALLANCE_PLAYER_HOST_API_H */
