#include "script/scr_stringlist.h"

struct scrMemTreePub_t
{
	char *mt_buffer;
};
extern scrMemTreePub_t scrMemTreePub;

// 82543268  script/scr_stringlist.cpp:176  Store 140294F10
const char *SL_ConvertToString(unsigned int stringValue)
{
	// String handles index 12-byte allocator nodes. The RefString header occupies the first four bytes.
	return stringValue ? scrMemTreePub.mt_buffer + 4 + 12u * stringValue : 0;
}

// 82543308  script/scr_stringlist.cpp:184  Store 140294F30
const char *SL_ConvertToStringSafe(unsigned int stringValue)
{
	return stringValue ? SL_ConvertToString(stringValue) : "(NULL)";
}
