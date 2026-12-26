// Store front-end command submission, synchronization and temporary buffer lifetime.
#pragma once

void R_InitRenderCommands();
void R_InitRenderThread();
void R_IssueRenderCommandsBegin(unsigned int drawType);
void R_IssueRenderCommandsShadow();
void R_IssueRenderCommandsOpaque();
void R_IssueRenderCommandsEnd();
void R_PreAbortRenderCommands();
void R_BeginSharedCmdList();
void R_EndFrame();
void R_BeginRemoteScreenUpdate();
void R_EndRemoteScreenUpdate();
