#ifndef PLAYER_HOTFIX_H
#define PLAYER_HOTFIX_H

class CKLevel;
class CKRenderContext;
class CGameConfig;

bool EditScript(CKLevel *level, const CGameConfig &config, const char *resolvedFile);
float GetMenuScale(CKRenderContext *render);
void ResizeMenu(CKRenderContext *render, float previousScale, float scale);

#endif
