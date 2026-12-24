// enhanced/gdk/player_name.cpp: the player's name is a setting (P0048), as black-ops-2-decomp's P0025 and P0035.
//
// The Store build takes the player's name from the Xbox user, once, at sign-in (1401A5A10 reads the gamertag into the
// player's record), and everything else reads that record: the lobby, the scoreboard, the DemonWare log-on. The enhanced
// build's local user had one fixed name. Now it is the `name` setting: "Unknown Soldier" until it is set, archived, so
// config_mp.cfg keeps it. A new name reaches the record in the next frame.
//
// The saves and the stats belong to the local account's number, not to the name, so changing it keeps them.
#include "enhanced/player_name.h"

#include "gdk/gdk_player.h"
#include "qcommon/dvar.h"

extern GdkPlayerRecord s_gdkPlayerRecords[];

namespace
{
const char kDefaultName[] = "Unknown Soldier";
const dvar_t *s_name;

// The setting as the record holds it: 15 characters, and none that ends or splits the places a name is put into (info
// strings, console commands, format strings).
void Clean(const char *text, char (&out)[16])
{
	int n = 0;
	for (; *text && n < 15; ++text)
	{
		const char c = *text;
		if (c < ' ' || c > '~' || c == '\\' || c == '"' || c == ';' || c == '%')
			continue;
		if (c == ' ' && n == 0)
			continue;
		out[n++] = c;
	}
	while (n && out[n - 1] == ' ')
		--n;
	if (!n)
		for (; kDefaultName[n]; ++n)
			out[n] = kDefaultName[n];
	out[n] = 0;
}
}  // namespace

void PlayerName_Init()
{
	s_name = Dvar_RegisterString("name", kDefaultName, DVAR_ARCHIVE, "Your name, as other players see it (up to 15 characters)");
}

const char *PlayerName_Get()
{
	static char name[16];
	Clean(s_name ? s_name->current.string : "", name);
	return name;
}

void PlayerName_Frame()
{
	GdkPlayerRecord *const player = &s_gdkPlayerRecords[0];
	if (!player->user)
		return;  // nobody signed in: the sign-in reads the name
	const char *const name = PlayerName_Get();
	for (int i = 0; i < 16; ++i)
	{
		player->gamertag[i] = name[i];
		if (!name[i])
			break;
	}
}
