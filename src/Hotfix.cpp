#include "CKAll.h"

#include "Hotfix.h"
#include "Logger.h"
#include "ScriptUtils.h"
#include "InterfaceManager.h"
#include "GameConfig.h"
#include "PlayerOptions.h"
#include "Utils.h"

static bool PatchReplacePathRoot(CKBehavior *defaultLevel, const char *resolvedFile)
{
    CKBehavior *getSystemVersion = scriptutils::GetBehavior(defaultLevel, "GetSystemVersion");
    if (!getSystemVersion)
        return false;

    CKBehavior *replacePath = scriptutils::GetBehavior(getSystemVersion, "TT_ReplacePath");
    if (!replacePath || replacePath->GetInputParameterCount() <= 2)
        return false;

    XString compositionDir = utils::GetFileDirectory(resolvedFile, false);
    if (compositionDir.IsEmpty())
        return false;

    scriptutils::GenerateInputParameter(getSystemVersion, replacePath, 2, compositionDir.CStr());
    return true;
}

static bool PatchPlayerActiveRoot(CKBehavior *defaultLevel, const char *resolvedFile)
{
    CKBehavior *playerActive = scriptutils::GetBehavior(defaultLevel, "Player Active?");
    if (!playerActive)
        return false;

    XString compositionDir = utils::GetFileDirectory(resolvedFile, true);
    if (compositionDir.IsEmpty())
        return false;

    for (int i = 0; i < playerActive->GetLocalParameterCount(); ++i)
    {
        CKParameterLocal *param = playerActive->GetLocalParameter(i);
        if (param && param->GetName() && strcmp(param->GetName(), "pIn 1") == 0)
        {
            scriptutils::SetParameterString(param, compositionDir.CStr());
            return true;
        }
    }

    return false;
}

static bool SetDebugMode(CKBehavior *setDebugMode)
{
    if (!setDebugMode)
        return false;

    CKBehavior *bs = scriptutils::GetBehavior(setDebugMode, "Binary Switch");
    if (!bs)
        return false;

    CKBOOL debug = TRUE;
    scriptutils::GenerateInputParameter(setDebugMode, bs, 0, debug);

    return true;
}

static bool SetLanguage(CKBehavior *setLanguage, int langId)
{
    if (!setLanguage)
        return false;

    CKBehavior *gc = scriptutils::GetBehavior(setLanguage, "Get Cell");
    if (!gc)
        return false;

    CKBehaviorLink *linkIn0 = NULL;
    const int linkCount = setLanguage->GetSubBehaviorLinkCount();
    for (int i = 0; i < linkCount; ++i)
    {
        CKBehaviorLink *link = setLanguage->GetSubBehaviorLink(i);
        CKBehaviorIO *outIO = link->GetOutBehaviorIO();
        if (outIO->GetOwner() == gc && gc->GetInput(0) == outIO)
            linkIn0 = link;
    }
    if (!linkIn0)
        return false;

    CKBehaviorLink *linkRrOp = scriptutils::RemoveBehaviorLink(setLanguage, "TT_ReadRegistry", "Op", 0, 0);
    if (!linkRrOp)
        return false;

    CKBehavior *op2 = linkRrOp->GetOutBehaviorIO()->GetOwner();
    scriptutils::SetInputParameterValue(op2, 0, langId);
    CKDestroyObject(linkRrOp);

    linkIn0->SetOutBehaviorIO(op2->GetInput(0));

    return true;
}

static int ListDriver(const CKBehaviorContext &behcontext)
{
    CKBehavior *beh = behcontext.Behavior;
    CKContext *context = behcontext.Context;

    CKDataArray *drivers = (CKDataArray *)beh->GetInputParameterObject(0);
    if (!drivers)
    {
        context->OutputToConsoleExBeep("ListDriver: No DataArray Object is found.");
        beh->ActivateOutput(1);
        return CKBR_OK;
    }

    drivers->GetColumnCount();
    drivers->Clear();
    while (drivers->GetColumnCount() > 0)
        drivers->RemoveColumn(0);

    InterfaceManager *man = InterfaceManager::GetManager(context);
    if (!man)
    {
        context->OutputToConsoleExBeep("ListDriver: im == NULL");
        beh->ActivateOutput(1);
        return CKBR_OK;
    }

    drivers->InsertColumn(-1, CKARRAYTYPE_STRING, "DriverDesc");
    drivers->InsertColumn(0, CKARRAYTYPE_STRING, "DriverName");
    drivers->InsertColumn(1, CKARRAYTYPE_INT, "DriverID");

    const int driverCount = context->GetRenderManager()->GetRenderDriverCount();
    for (int i = 0; i < driverCount; ++i)
    {
        VxDriverDesc *drDesc = context->GetRenderManager()->GetRenderDriverDescription(i);
        drivers->InsertRow();
#if CKVERSION == 0x13022002
        // The game lists display labels, while DriverName holds the selector.
        drivers->SetElementStringValue(i, 0, playeroptions::IsRasterizerName(drDesc->DriverName)
            ? drDesc->DriverDesc : drDesc->DriverName);
#else
        drivers->SetElementStringValue(i, 0, drDesc->DriverName.Str());
#endif
        drivers->SetElementValue(i, 1, &i, sizeof(int));
#if CKVERSION == 0x13022002
        drivers->SetElementStringValue(i, 2, drDesc->DriverDesc);
#else
        drivers->SetElementStringValue(i, 2, drDesc->DriverDesc.Str());
#endif
    }

    int driver = man->GetDriver();
    beh->SetOutputParameterValue(0, &driver, sizeof(int));
    beh->ActivateOutput(0);
    return CKBR_OK;
}

static bool ReplaceListDriver(CKBehavior *screenModes)
{
    if (!screenModes)
        return false;

    CKBehavior *ld = scriptutils::GetBehavior(screenModes, "TT List Driver");
    if (!ld)
        return false;

    ld->SetFunction(ListDriver);
    return true;
}

static int ListScreenModes(const CKBehaviorContext &behcontext)
{
    CKBehavior *beh = behcontext.Behavior;
    CKContext *context = behcontext.Context;

    int driverId = 0;
    beh->GetInputParameterValue(0, &driverId);

    CKDataArray *screenModes = (CKDataArray *)beh->GetInputParameterObject(1);
    if (!screenModes)
    {
        context->OutputToConsoleExBeep("ListScreenModes: No DataArray Object is found.");
        beh->ActivateOutput(1);
        return CKBR_OK;
    }

    screenModes->Clear();
    while (screenModes->GetColumnCount() > 0)
        screenModes->RemoveColumn(0);

    screenModes->InsertColumn(-1, CKARRAYTYPE_INT, "Bpp");
    screenModes->InsertColumn(0, CKARRAYTYPE_INT, "Mode");
    screenModes->InsertColumn(1, CKARRAYTYPE_INT, "Width");
    screenModes->InsertColumn(2, CKARRAYTYPE_INT, "Height");

    VxDriverDesc *drDesc = context->GetRenderManager()->GetRenderDriverDescription(driverId);
    if (!drDesc)
    {
        context->OutputToConsoleExBeep("ListScreenModes: No Driver Description for Driver-ID '%d' is found", driverId);
        beh->ActivateOutput(1);
        return CKBR_OK;
    }

#if CKVERSION == 0x13022002
    VxDisplayMode *dm = drDesc->DisplayModes;
    const int dmCount = drDesc->DisplayModeCount;
#else
    XArray<VxDisplayMode> &dm = drDesc->DisplayModes;
    const int dmCount = dm.Size();
#endif
    int i = 0, row = 0;
    while (i < dmCount)
    {
        int width = dm[i].Width;
        int height = dm[i].Height;

        int maxRefreshRate = 0;
        for (int j = i; j < dmCount && dm[j].Width == width && dm[j].Height == height; ++j)
        {
            if (dm[j].Bpp > 8 && dm[j].RefreshRate > maxRefreshRate)
                maxRefreshRate = dm[j].RefreshRate;
        }

        while (i < dmCount && dm[i].Width == width && dm[i].Height == height)
        {
            if (dm[i].Bpp > 8 && dm[i].RefreshRate == maxRefreshRate)
            {
                screenModes->InsertRow();
                screenModes->SetElementValue(row, 0, &i, sizeof(int));
                screenModes->SetElementValue(row, 1, &dm[i].Width, sizeof(int));
                screenModes->SetElementValue(row, 2, &dm[i].Height, sizeof(int));
                screenModes->SetElementValue(row, 3, &dm[i].Bpp, sizeof(int));
                ++row;
            }
            ++i;
        }
    }

    InterfaceManager *man = InterfaceManager::GetManager(context);
    if (!man)
    {
        context->OutputToConsoleExBeep("ListScreenModes: im == NULL");
        beh->ActivateOutput(1);
        return CKBR_OK;
    }

    int screenMode = man->GetScreenMode();
    beh->SetOutputParameterValue(0, &screenMode, sizeof(int));
    beh->ActivateOutput(0);
    return CKBR_OK;
}

static bool ReplaceListScreenModes(CKBehavior *screenModes)
{
    if (!screenModes)
        return false;

    CKBehavior *ls = scriptutils::GetBehavior(screenModes, "TT List ScreenModes");
    if (!ls)
        return false;

    ls->SetFunction(ListScreenModes);
    return true;
}

static bool UnlockWidescreen(CKBehavior *screenModes, CKBehavior *minWidth)
{
    if (!screenModes || !minWidth)
        return false;

    CKBehavior *ic = scriptutils::GetBehavior(screenModes, "Insert Column", "ScreenModes");
    if (!ic)
        return false;

    CKBehaviorLink *linkScIc = scriptutils::RemoveBehaviorLink(screenModes, "Set Cell", ic, 0, 0);
    if (!linkScIc)
        return false;

    CKBehavior *sc = linkScIc->GetInBehaviorIO()->GetOwner();
    CKDestroyObject(linkScIc);

    scriptutils::RemoveBehaviorLink(screenModes, "Remove Column", minWidth, 0, 0, true);
    scriptutils::CreateBehaviorLink(screenModes, sc, minWidth, 0, 0);

    return true;
}

static bool UnlockHighResolution(CKBehavior *screenModes, CKBehavior *bppFilter, CKBehavior *minWidth, CKBehavior *maxWidth, bool unlockWidescreen)
{
    if (!screenModes || !bppFilter || !minWidth || !maxWidth)
        return false;

    const char *inBehName = (unlockWidescreen) ? "Set Cell" : "Remove Column";
    CKBehaviorLink *linkRri = scriptutils::RemoveBehaviorLink(screenModes, inBehName, minWidth, 0, 0);
    if (!linkRri)
        return false;

    CKBehavior *inBeh = linkRri->GetInBehaviorIO()->GetOwner();
    CKDestroyObject(linkRri);

    scriptutils::RemoveBehaviorLink(screenModes, maxWidth, bppFilter, 0, 0, true);
    scriptutils::CreateBehaviorLink(screenModes, inBeh, bppFilter, 0, 0);

    return true;
}

static bool UnlockFramerate(CKBehavior *synchToScreen)
{
    if (!synchToScreen)
        return false;

    bool changed = false;
    for (int i = 0; i < synchToScreen->GetSubBehaviorCount(); ++i)
    {
        CKBehavior *beh = synchToScreen->GetSubBehavior(i);
        if (strcmp(beh->GetName(), "Time Settings") == 0 && beh->GetInputParameterCount() > 0)
        {
            CKDWORD *frameRate = (CKDWORD *)beh->GetInputParameterReadDataPtr(0);
            if (frameRate && *frameRate != 1)
            {
                scriptutils::GenerateInputParameter(synchToScreen, beh, 0, 1);
                changed = true;
            }
        }
    }

    return changed;
}

static bool SkipResolutionCheck(CKBehavior *synchToScreen)
{
    if (!synchToScreen)
        return false;

    CKBehavior *ii = scriptutils::GetBehavior(synchToScreen, "Iterator If");
    CKBehavior *delayer = scriptutils::GetBehavior(synchToScreen, "Delayer");
    if (!(ii && delayer))
        return false;

    CKBehaviorLink *linkTsIi1 = scriptutils::GetBehaviorLink(synchToScreen, "Time Settings", ii, 0, 0);
    CKBehaviorLink *linkTsIi2 = scriptutils::GetBehaviorLink(synchToScreen, "Time Settings", ii, 0, 0, linkTsIi1);
    if (!(linkTsIi1 && linkTsIi2))
        return false;

    CKBehaviorLink *linkDelayerCsm = scriptutils::RemoveBehaviorLink(synchToScreen, delayer, "TT Change ScreenMode", 0, 0);
    if (!linkDelayerCsm)
        return false;

    linkTsIi1->SetOutBehaviorIO(linkDelayerCsm->GetOutBehaviorIO());
    linkTsIi2->SetOutBehaviorIO(linkDelayerCsm->GetOutBehaviorIO());
    CKDestroyObject(linkDelayerCsm);

    return true;
}

static bool SkipOpeningAnimation(CKBehavior *defaultLevel, CKBehavior *synchToScreen)
{
    if (!defaultLevel || !synchToScreen)
        return false;

    CKBehavior *is = scriptutils::GetBehavior(defaultLevel, "Intro Start");
    CKBehavior *ie = scriptutils::GetBehavior(defaultLevel, "Intro Ende");
    CKBehavior *ml = scriptutils::GetBehavior(defaultLevel, "Main Loading");
    CKBehavior *ps = scriptutils::GetBehavior(defaultLevel, "Preload Sound");
    if (!(is && ie && ml && ps))
        return false;

    CKBehaviorLink *linkStsIs = scriptutils::GetBehaviorLink(defaultLevel, synchToScreen, is, 0, 0);
    if (!linkStsIs)
        return false;

    linkStsIs->SetOutBehaviorIO(ml->GetInput(0));

    CKBehaviorLink *linkIeAs = scriptutils::GetBehaviorLink(defaultLevel, ie, "Activate Script", 0, 0);
    if (!linkIeAs)
        return false;

    CKBehaviorLink *linkPsWfa = scriptutils::GetBehaviorLink(defaultLevel, ps, "Wait For All", 0, 0);
    if (!linkPsWfa)
        return false;

    linkPsWfa->SetOutBehaviorIO(linkIeAs->GetOutBehaviorIO());
    return true;
}

static bool UsesPrototypeFunction(CKBehavior *behavior)
{
    CKBehaviorPrototype *prototype = behavior ? behavior->GetPrototype() : NULL;
    return prototype && prototype->GetFunction() && behavior->GetFunction() == prototype->GetFunction();
}

static int ReadLifeEndPosition(const CKBehaviorContext &ctx)
{
    CKBehavior *convert = ctx.Behavior;
    CKBehavior *setSprite = scriptutils::GetBehavior(convert->GetParent(), "TT Set_2DSprite");
    CKBeObject *target = setSprite ? setSprite->GetTarget() : NULL;
    Vx2DVector position;
    // The sprite's homogeneous coordinates can be relative to a parent or
    // viewport. Dividing its screen position by the window size causes drift.
    if (!CKIsChildClassOf(target, CKCID_2DENTITY) ||
        static_cast<CK2dEntity *>(target)->GetPosition(position, TRUE) != CK_OK)
        return convert->GetPrototype()->GetFunction()(ctx);

    convert->ActivateInput(0, FALSE);
    convert->SetOutputParameterValue(0, &position.x);
    convert->SetOutputParameterValue(1, &position.y);
    convert->SetOutputParameterValue(2, &position);
    convert->ActivateOutput(0);
    return CKBR_OK;
}

static int SetLoadingBarSize(const CKBehaviorContext &ctx)
{
    // The loading script restores the sprite before sending its first size update.
    CKBehavior *sprite = ctx.Behavior;
    CKBeObject *target = sprite->GetTarget();
    if (CKIsChildClassOf(target, CKCID_2DENTITY))
        static_cast<CK2dEntity *>(target)->ModifyFlags(CK_2DENTITY_IGNORECAMERAFIT);
    return sprite->GetPrototype()->GetFunction()(ctx);
}

static int ConvertHighscoreOffset(const CKBehaviorContext &ctx)
{
    // The name column uses a distance from the row's left edge, not a screen position.
    CKBehavior *convert = ctx.Behavior;
    Vx2DVector offset;
    convert->GetInputParameterValue(0, &offset);
    offset *= ctx.CurrentRenderContext->Get2dRect().GetSize();
    convert->ActivateInput(0, FALSE);
    convert->SetOutputParameterValue(0, &offset.x);
    convert->SetOutputParameterValue(1, &offset.y);
    convert->SetOutputParameterValue(2, &offset);
    convert->ActivateOutput(0);
    return CKBR_OK;
}

float GetMenuScale(CKRenderContext *render)
{
    const VxRect layout = render->Get2dRect();
    if (layout.GetWidth() <= 0)
        return 1;

    // Expand the menu up to a 16:9 composition. Keep the original row centers.
    const float width = XMin((float)render->GetWidth(), layout.GetHeight() * 16.0f / 9.0f);
    return XMax(1.0f, width / layout.GetWidth());
}

void ResizeMenu(CKRenderContext *render, float previousScale, float scale)
{
    if (previousScale == scale)
        return;
    const float ratio = scale / previousScale;
    const XObjectPointerArray &entities = render->GetCKContext()->GetObjectListByType(CKCID_2DENTITY, FALSE);
    for (int i = 0; i < entities.Size(); ++i)
    {
        CK2dEntity *entity = static_cast<CK2dEntity *>(entities[i]);
        const XString name(entity->GetName());
        if (entity->GetParent())
            continue;
        VxRect rect;
        // The end-of-level script positions its highlight at the original row coordinates.
        if (!name.StartsWith("M_") || name.StartsWith("M_Score_") ||
            entity->GetHomogeneousRect(rect) != CK_OK)
            continue;
        const float center = .5f + (rect.GetHCenter() - .5f) * ratio;
        float sx = ratio, sy = 1;
        if (name.StartsWith("M_Main_But_") || name.StartsWith("M_Options_But_") ||
            name.StartsWith("M_Pause_But_") || name.EndsWith("_Back"))
            sy = ratio;
        else if (name.StartsWith("M_Start_But_"))
            sy = XMin(scale, 1.1f) / XMin(previousScale, 1.1f);
        else if (name.StartsWith("M_Highscore_Number") || name.StartsWith("M_Highscore_But_") ||
                 name.StartsWith("M_Credits_Logo"))
            sx = 1;
        rect.SetCenter(center, rect.GetVCenter(), rect.GetWidth() * sx * .5f, rect.GetHeight() * sy * .5f);
        entity->SetHomogeneousRect(rect);
    }
}

static void FitOverlay(CKContext *context, const char *name)
{
    CKObject *overlay = context->GetObjectByNameAndClass((CKSTRING)name, CKCID_2DENTITY);
    if (overlay)
        static_cast<CK2dEntity *>(overlay)->ModifyFlags(CK_2DENTITY_IGNORECAMERAFIT);
}

static void FitIntro(CKContext *context)
{
    FitOverlay(context, "Blackfade");
    FitOverlay(context, "Black");
    FitOverlay(context, "White");

    // The clouds travel outside the 4:3 frame. Give each side mask a full
    // frame of coverage without moving its inner edge or scaling the logo.
    const char *sides[] = {"Rand_links", "Rand_rechts"};
    for (int i = 0; i < 2; ++i)
    {
        CK2dEntity *side = static_cast<CK2dEntity *>(
            context->GetObjectByNameAndClass((CKSTRING)sides[i], CKCID_2DENTITY));
        VxRect rect;
        if (!side || side->GetHomogeneousRect(rect) != CK_OK)
            continue;
        if (i == 0)
            rect.left = rect.right - 1.0f;
        else
            rect.right = rect.left + 1.0f;
        side->SetHomogeneousRect(rect);
    }
}

static void FitMenu(const CKBehaviorContext &ctx)
{
    ResizeMenu(ctx.CurrentRenderContext, 1.0f, GetMenuScale(ctx.CurrentRenderContext));
    FitOverlay(ctx.Context, "Blackfade");
    FitOverlay(ctx.Context, "Menu_Zone_Black");

    CKBehavior *scores = static_cast<CKBehavior *>(
        ctx.Context->GetObjectByNameAndClass("Menu_Highscore", CKCID_BEHAVIOR));
    CKBehavior *init = scores ? scriptutils::GetBehavior(scores, "Init") : NULL;
    CKBehavior *convert = init ? scriptutils::GetBehavior(init, "TT ConvertPixel-Homogen") : NULL;
    if (UsesPrototypeFunction(convert) && convert->GetOutputParameterCount() == 3)
        convert->SetFunction(ConvertHighscoreOffset);
}

static void AnchorHud(CKContext *context)
{
    const XObjectPointerArray &entities = context->GetObjectListByType(CKCID_2DENTITY, FALSE);
    for (int i = 0; i < entities.Size(); ++i)
    {
        CK2dEntity *entity = static_cast<CK2dEntity *>(entities[i]);
        const XString name(entity->GetName());
        if (entity->GetParent())
            continue;
        if (name.StartsWith("Interface_Points_"))
            entity->ModifyFlags(CK_2DENTITY_ANCHORCAMERAFIT | CK_2DENTITY_STICKLEFT, CK_2DENTITY_STICKRIGHT);
        else if (name.StartsWith("Interface_Life_"))
            entity->ModifyFlags(CK_2DENTITY_ANCHORCAMERAFIT | CK_2DENTITY_STICKRIGHT, CK_2DENTITY_STICKLEFT);
    }
}

template <bool FixLifeHud>
static int LoadWithHudFix(const CKBehaviorContext &ctx)
{
    CKBehavior *load = ctx.Behavior;
    const int result = load->GetPrototype()->GetFunction()(ctx);
    if (!load->IsOutputActive(0))
        return result;

    const char *path = static_cast<const char *>(load->GetInputParameterReadDataPtr(0));
    if (!path)
        return result;
    const char *separator = utils::FindLastPathSeparator(path);
    const XString file(separator ? separator + 1 : path);
    const bool fit = ctx.CurrentRenderContext &&
        (ctx.CurrentRenderContext->GetCurrentRenderOptions() & CK_RENDER_FIT2DTOCAMERA);
    if (fit && file.ICompare("Intro.nmo") == 0)
        FitIntro(ctx.Context);
    if (fit && file.ICompare("Menu.nmo") == 0)
        FitMenu(ctx);
    if (fit && file.ICompare("Camera.nmo") == 0)
        AnchorHud(ctx.Context);
    if (!FixLifeHud || file.ICompare("Gameplay.nmo") != 0)
        return result;

    CKBehavior *energy = static_cast<CKBehavior *>(
        ctx.Context->GetObjectByNameAndClass("Gameplay_Energy", CKCID_BEHAVIOR));
    if (!energy)
        return result;

    // Both gaining and losing a life run a graph with this name.
    CKBehavior *move = NULL;
    while ((move = scriptutils::GetBehavior(energy, "Move LifeEnd", move)) != NULL)
    {
        CKBehavior *convert = scriptutils::GetBehavior(move, "TT ConvertPixel-Homogen");
        if (UsesPrototypeFunction(convert) && convert->GetOutputParameterCount() == 3)
            convert->SetFunction(ReadLifeEndPosition);
    }
    return result;
}

bool EditScript(CKLevel *level, const CGameConfig &config, const char *resolvedFile)
{
    if (!level || !resolvedFile || !*resolvedFile)
        return false;

    const XObjectPointerArray &behaviors = level->ComputeObjectList(CKCID_BEHAVIOR);
    CKBehavior *defaultLevel = scriptutils::GetBehavior(behaviors, "Default Level");
    if (!defaultLevel)
    {
        CLogger::Get().Warn("Unable to find Default Level");
        return false;
    }

    CKRenderContext *render = level->GetRenderContext(0);
    if (render && config.widescreen)
        render->ChangeCurrentRenderOptions(CK_RENDER_ADJUSTFOV | CK_RENDER_FIT2DTOCAMERA, CK_RENDER_USECAMERARATIO);
    const bool fit = render && (render->GetCurrentRenderOptions() & CK_RENDER_FIT2DTOCAMERA);
    if (fit)
    {
        CKBehavior *screen = scriptutils::GetBehavior(behaviors, "Loading_Screen");
        CKBehavior *bar = screen ? scriptutils::GetBehavior(screen, "TT Set_2DSprite") : NULL;
        if (UsesPrototypeFunction(bar))
            bar->SetFunction(SetLoadingBarSize);
    }
    if (config.fixLifeHud || fit)
    {
        // Menu, camera and gameplay objects are loaded after the base composition.
        CKBehavior *manager = scriptutils::GetBehavior(behaviors, "Loading_Manager");
        CKBehavior *graph = manager ? scriptutils::GetBehavior(manager, "Load_Object") : NULL;
        CKBehavior *load = graph ? scriptutils::GetBehavior(graph, "Object Load") : NULL;
        if (UsesPrototypeFunction(load))
            load->SetFunction(config.fixLifeHud ? LoadWithHudFix<true> : LoadWithHudFix<false>);
    }

    PatchReplacePathRoot(defaultLevel, resolvedFile);
    PatchPlayerActiveRoot(defaultLevel, resolvedFile);

    // Set debug mode
    if (config.debug)
    {
        if (!SetDebugMode(scriptutils::GetBehavior(defaultLevel, "set DebugMode")))
            CLogger::Get().Warn("Failed to set debug mode");
    }

    // Bypass "Set Language" script and set our language id
    if (!SetLanguage(scriptutils::GetBehavior(defaultLevel, "Set Language"), config.langId))
        CLogger::Get().Warn("Failed to set language id");

    int i;

    CKBehavior *sm = scriptutils::GetBehavior(defaultLevel, "Screen Modes");
    if (!sm)
    {
        CLogger::Get().Warn("Unable to find script Screen Modes");
        return false;
    }

    if (!ReplaceListDriver(sm))
    {
        CLogger::Get().Warn("Failed to set driver");
        return false;
    }

    if (!ReplaceListScreenModes(sm))
    {
        CLogger::Get().Warn("Failed to set screen mode");
        return false;
    }

    CKBehavior *bbpFilter = NULL;
    CKBehavior *minWidth = NULL;
    CKBehavior *maxWidth = NULL;
    for (i = 0; i < sm->GetSubBehaviorCount(); ++i)
    {
        CKBehavior *beh = sm->GetSubBehavior(i);
        if (strcmp(beh->GetName(), "Remove Row If") == 0)
        {
            switch (scriptutils::GetInputParameterValue<int>(beh, 2))
            {
                case 16: // BBP filter
                    bbpFilter = beh;
                    break;
                case 640: // Minimum width
                    minWidth = beh;
                    break;
                case 1600: // Maximum width
                    maxWidth = beh;
                    break;
                default:
                    break;
            }
        }
    }

    // Correct the bbp filter
    if (!bbpFilter)
    {
        CLogger::Get().Warn("Failed to correct the bbp filter");
    }
    else
    {
        scriptutils::SetInputParameterValue(bbpFilter, 2, config.bpp);
    }

    // Unlock widescreen (Not 4:3)
    const bool wideModes = config.unlockWidescreen || config.widescreen;
    if (wideModes)
    {
        if (!UnlockWidescreen(sm, minWidth))
            CLogger::Get().Warn("Failed to unlock widescreen");
    }

    // Unlock high resolution
    if (config.unlockHighResolution || config.widescreen)
    {
        if (!UnlockHighResolution(sm, bbpFilter, minWidth, maxWidth, wideModes))
            CLogger::Get().Warn("Failed to unlock high resolution");
    }

    CKBehavior *sts = scriptutils::GetBehavior(defaultLevel, "Synch to Screen");
    if (!sts)
    {
        CLogger::Get().Warn("Unable to find script Synch to Screen");
        return false;
    }

    // Unlock frame rate limitation
    if (config.unlockFramerate)
    {
        if (!UnlockFramerate(sts))
            CLogger::Get().Warn("Failed to unlock frame rate limitation");
    }

    // Make it not to test 640x480 resolution
    if (!SkipResolutionCheck(sts))
        CLogger::Get().Warn("Failed to bypass 640x480 resolution test");

    // Skip Opening Animation
    if (config.skipOpening)
    {
        if (!SkipOpeningAnimation(defaultLevel, sts))
            CLogger::Get().Warn("Failed to skip opening animation");
    }

    return true;
}
