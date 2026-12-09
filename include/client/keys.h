// client/cl_keys.cpp: key names and bindings (Store layout).
#pragma once

struct keyname_t
{
	const char *name;
	int keynum;
};

extern keyname_t keynames[];  // terminated by a null name

int Key_StringToKeynum(const char *str);
