// enhanced/qcommon/common.cpp: com_maxfps up to 1000, kept in the config (P0022; B0008).
//
// The original caps com_maxfps at 100 and doesn't archive it, so config_mp.cfg (rewritten from the archived dvars)
// never keeps a value. Here it goes from 0 (uncapped) to 1000 and is archived; the default is 333
// instead of 85. The frame cap
// itself is waited for precisely in enhanced/gfx_d3d/r_init.cpp. Every other registration is the original's.
#include "qcommon/common.h"

#include "enhanced/player_name.h"

// Store 14026CCB0
void Com_InitDvars()
{
	PlayerName_Init();
	com_maxfps = Dvar_RegisterInt("com_maxfps", 333, 0, 1000, DVAR_ARCHIVE, "Cap frames per second");
	sys_lockThreads = Dvar_RegisterEnum("sys_lockThreads", s_lockThreadsNames, 0, 0,
	                                    "Prevents specified threads from changing CPUs; improves profiling and may fix "
	                                    "some bugs, but can hurt performance");
	sys_smp_allowed = Dvar_RegisterBool("sys_smp_allowed", Sys_GetCpuCount() > 1, 0x800, "Allow multi-threading");
	Dvar_RegisterFloat("com_timescale", 1.0f, 0.001f, 1000.0f, 0x204C, "Scale time of each frame");
	Dvar_RegisterFloat("timescale", 1.0f, 0.001f, 1000.0f, 0xC, "Scale time of each frame");
	com_fixedtime = Dvar_RegisterInt("fixedtime", 0, 0, 1000, 4, "Use a fixed time rate for each frame");
	com_maxFrameTime = Dvar_RegisterInt("com_maxFrameTime", 100, 50, 5000, 0,
	                                    "Time slows down if a frame takes longer than this many milliseconds");
	sv_paused = Dvar_RegisterInt("sv_paused", 0, 0, 2, 0x2000, "Pause the server");
	cl_paused = Dvar_RegisterInt("cl_paused", 0, 0, 2, 0x2000, "Pause the client");
	com_sv_running = Dvar_RegisterBool("sv_running", false, 0x2000, "Server is running");
	com_filter_output = Dvar_RegisterBool("com_filter_output", false, 0, "Use console filters for filtering output.");
	intro = Dvar_RegisterBool("intro", true, 1, "Intro movie should play");
	com_animCheck = Dvar_RegisterBool("com_animCheck", false, 0, "Check anim tree");
	com_hiDef = Dvar_RegisterBool("hiDef", true, 0x2000, "True if the game video is running in high-def.");
	com_wideScreen = Dvar_RegisterBool("wideScreen", true, 0x2000,
	                                   "True if the game video is running in 16x9 aspect, false if 4x3.");
	com_cinematicEndInWhite = Dvar_RegisterBool("com_cinematicEndInWhite", false, 0x40,
	                                            "Set by script. True if cinematic ends with a white screen.");
	com_errorResolveCommand = Dvar_RegisterString("com_errorResolveCommand", "", 0x2000,
	                                              "Command to run when they close the error box");
	com_completionResolveCommand = Dvar_RegisterString("com_completionResolveCommand", "", 0x2000,
	                                                   "Command to run when the message box successfully closes");
	playlistFilename = Dvar_RegisterString("playlistFilename", "playlists.info", 0, "Playlist filename");
	playlistAggrFilename = Dvar_RegisterString("playlistAggrFilename", "playlists_tu21.aggr", 0,
	                                           "Aggregated playlist filename");
	playListUpdateCheckMinutes = Dvar_RegisterInt("playListUpdateCheckMinutes", 5, 5, 0x7FFFFFFF, 0,
	                                              "Minutes to wait between checking for updated playlist.");
	band_2players = Dvar_RegisterInt("band_2players", 64000, 0, 0x7FFFFFFF, 0, "2 player bandwidth req'd");
	band_4players = Dvar_RegisterInt("band_4players", 128000, 0, 0x7FFFFFFF, 0, "4 player bandwidth req'd");
	band_8players = Dvar_RegisterInt("band_8players", 256000, 0, 0x7FFFFFFF, 0, "8 player bandwidth req'd");
	band_12players = Dvar_RegisterInt("band_12players", 384000, 0, 0x7FFFFFFF, 0, "12 player bandwidth req'd");
	band_18players = Dvar_RegisterInt("band_18players", 580000, 0, 0x7FFFFFFF, 0, "18 player bandwidth req'd");
	cpu_speed_8players = Dvar_RegisterFloat("cpu_speed_8players", 5.7f, 0.0f, 1000.0f, 0,
	                                        "8 player sys_configureGHz req'd");
	cpu_speed_12players = Dvar_RegisterFloat("cpu_speed_12players", 6.0f, 0.0f, 1000.0f, 0,
	                                         "12 player sys_configureGHz req'd");
	cpu_speed_18players = Dvar_RegisterFloat("cpu_speed_18players", 9.0f, 0.0f, 1000.0f, 0,
	                                         "18 player sys_configureGHz req'd");
	stringtable_debug = Dvar_RegisterInt("stringtable_debug", 0, 0, 2, 0, "spam debug info for stringtable lookups");
	PartyHost_InitDvars();
	accessToSubscriberContent = Dvar_RegisterBool("accessToSubscriberContent", true, 0,
	                                              "Whether to display the subscriber maps.");
	ui_open_free_content_notice = Dvar_RegisterBool("ui_open_free_content_notice", false, 0,
	                                                "flag to open the free content popup");
}
