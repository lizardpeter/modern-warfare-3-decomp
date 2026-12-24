// enhanced/online/unlock_all.cpp: the unlockall console command (P0047), as black-ops-2-decomp's P0134.
//
// Nothing in MW3 is unlocked by a flag: mp/unlocktable.csv gives each item a level and a challenge, and
// LiveStorage_IsItemUnlockedFromTable (140276F10) compares them with the player's stats, weapon attachments with the
// weapon's rank. So the command raises the stats to what the game's own tables ask, through the game's own functions:
// - prestige 20 (the last prestigeReset gives) and the most experience mp/rankTable.csv has: level 80;
// - every weapon at the last rank and its experience (mp/weaponRankTable.csv by the weapon's class in
//   mp/statstable.csv): attachments, camouflage, proficiencies, reticles;
// - every challenge in mp/allChallengesTable.csv finished: its state one past its last tier, its progress that tier's
//   target. Perks' pro versions, titles and emblems hang on these;
// - every killstreak and deathstreak, which are bought with the tokens each level gives;
// - the prestige shop's ten class slots and three titles, for 13 of the 20 tokens the prestiges give. 7 are left.
// Values are only raised, never lowered.
//
// What the game itself can't be played for stays locked: the table's level 9999 (Call of Duty Elite's titles, emblems and
// two camouflages), and what the online service grants (class slots, reticles and camouflages by entitlement).
#include <stdlib.h>
#include <string.h>

#include "client_mp/client_mp.h"
#include "enhanced/console.h"
#include "enhanced/unlock_all.h"
#include "qcommon/cmd.h"
#include "qcommon/com_storage.h"
#include "universal/com_stringtable.h"

extern int g_clientConnectionState;

namespace
{
const int kController = 0;
const int kPrestige = 20;     // prestigeReset (140279E10) stops there
const int kClassSlots = 10;   // on top of the five everyone has; playerdata.def has room for fifteen in all
const int kTokensLeft = kPrestige - kClassSlots - 3;

// Raises the value at a path of one or two names.
void Raise(StructuredDataBuffer *stats, const char *name, const char *entry, int value)
{
	const char *const path[] = {name, entry};
	const int count = entry ? 2 : 1;
	if (LiveStorage_DataGetInternalInt(path, count, stats) < value)
		LiveStorage_DataSetInternalInt(path, count, value, stats, nullptr);
}

void RaiseBool(StructuredDataBuffer *stats, const char *arrayName, const char *entry)
{
	if (!LiveStorage_PlayerDataGetArrayBoolByName(stats, arrayName, entry))
		LiveStorage_PlayerDataSetArrayBoolByName(stats, arrayName, entry, true);
}

const char *Cell(const StringTable *table, int row, int column)
{
	const char *text = StringTable_GetColumnValueForRow(table, row, column);
	return text ? text : "";
}

void FinishChallenges(StructuredDataBuffer *stats)
{
	const StringTable *table;
	StringTable_GetAsset("mp/allChallengesTable.csv", &table);
	const int rows = StringTable_GetRowCount(table);
	for (int row = 0; row < rows; ++row)
	{
		const char *name = Cell(table, row, 0);
		if (!name[0])
			continue;
		// tiers: a target and its reward from column 6 on
		int tiers = 0, target = 0;
		for (const char *text; (text = Cell(table, row, 6 + 2 * tiers))[0]; ++tiers)
			target = atoi(text);
		if (!tiers)
			continue;
		Raise(stats, "challengeState", name, tiers + 1);
		Raise(stats, "challengeProgress", name, target);
	}
	// the prestige shop's titles, as PurchasePrestigeTitle (1402E3BB0) leaves them
	static const char *const s_titles[] = {"ch_prPurchase_title1", "ch_prPurchase_title2", "ch_prPurchase_title3"};
	for (const char *name : s_titles)
	{
		Raise(stats, "challengeState", name, 2);
		Raise(stats, "challengeProgress", name, 1);
	}
}

void FinishWeapons(StructuredDataBuffer *stats)
{
	const StringTable *weapons, *ranks;
	StringTable_GetAsset("mp/statstable.csv", &weapons);
	StringTable_GetAsset("mp/weaponRankTable.csv", &ranks);
	const int rows = StringTable_GetRowCount(weapons);
	for (int row = 0; row < rows; ++row)
	{
		const char *weaponClass = Cell(weapons, row, 2), *name = Cell(weapons, row, 4);
		if (strncmp(weaponClass, "weapon_", 7) != 0 || !name[0])
			continue;
		const char *lastRank = StringTable_Lookup(ranks, 0, weaponClass, 1);
		if (!lastRank || !lastRank[0])
			continue;  // equipment and killstreak weapons have no rank
		const char *experience = StringTable_Lookup(ranks, 0, lastRank, 1);
		Raise(stats, "weaponRank", name, atoi(lastRank));
		if (experience)
			Raise(stats, "weaponXP", name, atoi(experience));
	}
}

void BuyStreaks(StructuredDataBuffer *stats)
{
	const StringTable *table;
	StringTable_GetAsset("mp/killstreakTable.csv", &table);
	int rows = StringTable_GetRowCount(table);
	for (int row = 1; row < rows; ++row)  // row 0 names the columns
	{
		const char *name = Cell(table, row, 1);
		// the all perks bonus is what a specialist earns in a match, not in the stats
		if (name[0] && strcmp(name, "none") != 0 && strcmp(name, "all_perks_bonus") != 0)
			RaiseBool(stats, "killstreakUnlocked", name);
	}
	StringTable_GetAsset("mp/perkTable.csv", &table);
	rows = StringTable_GetRowCount(table);
	for (int row = 1; row < rows; ++row)
		if (strcmp(Cell(table, row, 5), "perk4") == 0)
			RaiseBool(stats, "deathstreakUnlocked", Cell(table, row, 1));
}
}  // namespace

void UnlockAll_f()
{
	if (g_clientConnectionState)
	{
		// the host's copy of the stats comes back when a match ends, over anything changed here
		Con_Print("unlockall works in the menus only: leave the match first.");
		return;
	}
	StructuredDataBuffer stats;
	if (!LiveStorage_OpenPersistentData(&stats, kController))
	{
		Con_Print("Your stats aren't loaded yet. Choose PLAY in the main menu first, then type unlockall again.");
		return;
	}
	Raise(&stats, "prestige", nullptr, kPrestige);
	Raise(&stats, "experience", nullptr, CL_GetMaxXPMP());
	FinishChallenges(&stats);
	FinishWeapons(&stats);
	BuyStreaks(&stats);
	const char *const granted[] = {"extraCustomClassesEntitlement"};
	Raise(&stats, "extraCustomClassesPrestige", nullptr, kClassSlots - LiveStorage_DataGetInternalInt(granted, 1, &stats));
	Raise(&stats, "prestigeShopTokens", nullptr, kTokensLeft);

	LiveStorage_StatsWriteNeeded(kController);
	GamerProfile_UpdateProfileFromStats(kController, 0);
	GamerProfile_UpdateProfileAndSaveIfNeeded(kController);
	LiveStorage_SaveStats(kController);
	Con_Print("Everything is unlocked: prestige 20, level 80, every weapon, attachment, perk, killstreak and challenge.");
}

void UnlockAll_Init()
{
	static cmd_function_s command;
	Cmd_AddCommandInternal("unlockall", UnlockAll_f, &command);
}
