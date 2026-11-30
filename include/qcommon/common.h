// qcommon/common.h, as far as the reconstruction needs it: the dvars Com_InitDvars registers.
#pragma once

#include "qcommon/dvar.h"

extern const dvar_t *com_maxfps;
extern const dvar_t *sys_lockThreads;
extern const dvar_t *sys_smp_allowed;
extern const dvar_t *com_fixedtime;
extern const dvar_t *com_maxFrameTime;
extern const dvar_t *sv_paused;
extern const dvar_t *cl_paused;
extern const dvar_t *com_sv_running;
extern const dvar_t *com_filter_output;
extern const dvar_t *intro;
extern const dvar_t *com_animCheck;
extern const dvar_t *com_hiDef;
extern const dvar_t *com_wideScreen;
extern const dvar_t *com_cinematicEndInWhite;
extern const dvar_t *com_errorResolveCommand;
extern const dvar_t *com_completionResolveCommand;
extern const dvar_t *playlistFilename;
extern const dvar_t *playlistAggrFilename;
extern const dvar_t *playListUpdateCheckMinutes;
extern const dvar_t *band_2players;
extern const dvar_t *band_4players;
extern const dvar_t *band_8players;
extern const dvar_t *band_12players;
extern const dvar_t *band_18players;
extern const dvar_t *cpu_speed_8players;
extern const dvar_t *cpu_speed_12players;
extern const dvar_t *cpu_speed_18players;
extern const dvar_t *stringtable_debug;
extern const dvar_t *accessToSubscriberContent;
extern const dvar_t *ui_open_free_content_notice;

extern const char *s_lockThreadsNames[];  // sys_lockThreads' values (Store 140561338)
extern float com_timescaleValue;          // com_timescale * timescale, cached each frame

unsigned int Sys_GetCpuCount();
void PartyHost_InitDvars();
bool mjpeg_is_encoding();
int CL_Demo_GetMaxFps();

void Com_InitDvars();
