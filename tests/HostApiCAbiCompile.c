#include "BallancePlayer/HostApi.h"

/* Verify every v1.0 struct size macro and fixed enum width under adverse C flags (/Gz /Zp1 /WX). */
typedef char bp_check_status_size[sizeof(BP_Status) == 4 ? 1 : -1];
typedef char bp_check_valtype_size[sizeof(BP_ValueType) == 4 ? 1 : -1];
typedef char bp_check_semantic_size[sizeof(BP_SettingSemantic) == 4 ? 1 : -1];
typedef char bp_check_setting_value_size[sizeof(BP_SettingValue) == 16 ? 1 : -1];
typedef char bp_check_setting_value_data_offset[offsetof(BP_SettingValue, Data) == 8 ? 1 : -1];
typedef char bp_check_host_info_1_0[sizeof(BP_HostInfo) >= BP_HOST_INFO_1_0_SIZE ? 1 : -1];
typedef char bp_check_restart_state_1_0[sizeof(BP_RestartState) >= BP_RESTART_STATE_1_0_SIZE ? 1 : -1];
typedef char bp_check_restart_req_1_0[sizeof(BP_RestartRequest) >= BP_RESTART_REQUEST_1_0_SIZE ? 1 : -1];
typedef char bp_check_revisions_1_0[sizeof(BP_ConfigRevisions) >= BP_CONFIG_REVISIONS_1_0_SIZE ? 1 : -1];
typedef char bp_check_cat_info_1_0[sizeof(BP_CategoryInfo) >= BP_CATEGORY_INFO_1_0_SIZE ? 1 : -1];
typedef char bp_check_choice_1_0[sizeof(BP_SettingChoice) >= BP_SETTING_CHOICE_1_0_SIZE ? 1 : -1];
typedef char bp_check_schema_1_0[sizeof(BP_SettingSchema) >= BP_SETTING_SCHEMA_1_0_SIZE ? 1 : -1];
typedef char bp_check_state_1_0[sizeof(BP_SettingState) >= BP_SETTING_STATE_1_0_SIZE ? 1 : -1];
typedef char bp_check_edit_1_0[sizeof(BP_ConfigEdit) >= BP_CONFIG_EDIT_1_0_SIZE ? 1 : -1];
typedef char bp_check_apply_req_1_0[sizeof(BP_ConfigApplyRequest) >= BP_CONFIG_APPLY_REQUEST_1_0_SIZE ? 1 : -1];
typedef char bp_check_apply_res_1_0[sizeof(BP_ConfigApplyResult) >= BP_CONFIG_APPLY_RESULT_1_0_SIZE ? 1 : -1];
typedef char bp_check_driver_info_1_0[sizeof(BP_DriverInfo) >= BP_DRIVER_INFO_1_0_SIZE ? 1 : -1];
typedef char bp_check_mode_info_1_0[sizeof(BP_DisplayModeInfo) >= BP_DISPLAY_MODE_INFO_1_0_SIZE ? 1 : -1];
typedef char bp_check_disp_state_1_0[sizeof(BP_DisplayState) >= BP_DISPLAY_STATE_1_0_SIZE ? 1 : -1];
typedef char bp_check_disp_req_1_0[sizeof(BP_DisplayApplyRequest) >= BP_DISPLAY_APPLY_REQUEST_1_0_SIZE ? 1 : -1];
typedef char bp_check_disp_res_1_0[sizeof(BP_DisplayApplyResult) >= BP_DISPLAY_APPLY_RESULT_1_0_SIZE ? 1 : -1];

/* Freeze the v1.0 prefix independently of the macros in the SDK under test. */
typedef char bp_check_host_prefix[BP_HOST_INTERFACE_1_0_SIZE == (sizeof(void *) == 8 ? 56 : 28) ? 1 : -1];
typedef char bp_check_host_append[offsetof(BP_HostInterface, GetCapabilities) == BP_HOST_INTERFACE_1_0_SIZE ? 1 : -1];
typedef char bp_check_host_cleanup[BP_HOST_INTERFACE_1_1_SIZE == (sizeof(void *) == 8 ? 88 : 44) ? 1 : -1];

int bp_c_abi_smoke_use(const BP_HostInterface *host,
                       const BP_ConfigInterface *cfg,
                       const BP_DisplayInterface *disp)
{
    int ok = 0;
    if (BP_IFACE_HAS(host, BP_HostInterface, GetHostInfo))
        ok += 1;
    if (BP_IFACE_HAS(cfg, BP_ConfigInterface, ApplyEdits))
        ok += 1;
    if (BP_IFACE_HAS(disp, BP_DisplayInterface, ApplyDisplay))
        ok += 1;
    return ok;
}
