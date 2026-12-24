// enhanced/player_name.h: the local player's name (P0048).
#pragma once

void PlayerName_Init();         // registers `name`, before the configs run
void PlayerName_Frame();        // gives a changed name to the signed-in player, once a frame
const char *PlayerName_Get();   // what XUserGetGamertag answers
