// qcommon/com_storage.h: the player's stats, as mp/playerdata.def lays them out.
#pragma once

struct StructuredDataBuffer
{
	unsigned char *data;
	unsigned int size;
};

// false until the stats are loaded
bool LiveStorage_OpenPersistentData(StructuredDataBuffer *buffer, int controllerIndex);

// A value by its path, e.g. {"challengeState", "ch_prestige"}. A name the .def doesn't have is a Com_Error.
int LiveStorage_DataGetInternalInt(const char *const *path, int count, const StructuredDataBuffer *buffer);
void LiveStorage_DataSetInternalInt(const char *const *path, int count, int value, StructuredDataBuffer *buffer,
                                    unsigned char *modifiedFlags);
bool LiveStorage_PlayerDataGetArrayBoolByName(const StructuredDataBuffer *buffer, const char *arrayName,
                                              const char *entry);
void LiveStorage_PlayerDataSetArrayBoolByName(StructuredDataBuffer *buffer, const char *arrayName, const char *entry,
                                              bool value);

void LiveStorage_StatsWriteNeeded(int controllerIndex);
void LiveStorage_SaveStats(int controllerIndex);

int CL_GetMaxXPMP();
void GamerProfile_UpdateProfileFromStats(int controllerIndex, int statsSource);
void GamerProfile_UpdateProfileAndSaveIfNeeded(int controllerIndex);
