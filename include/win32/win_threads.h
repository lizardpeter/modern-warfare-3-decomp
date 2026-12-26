#pragma once

struct Sys_TempPriority
{
	void *threadHandle;
	int oldPriority;
};

void Sys_TempPriorityAtLeastNormalBegin(Sys_TempPriority *state);
void Sys_TempPriorityAtLeastNormalEnd(Sys_TempPriority *state);
