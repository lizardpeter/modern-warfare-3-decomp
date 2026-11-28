// Store x64 readiness and status aggregation, from original instructions.
// Descriptive file grouping; no original PDB source identity is asserted.
#include "online/online_readiness.h"
#include "gdk/gdk_player.h"

extern unsigned char sub_1400B1770(int controllerIndex);
extern int sub_140338740(int controllerIndex);
extern unsigned char sub_140277480();
extern unsigned char sub_140274C90();
extern int sub_140116FF0();
extern unsigned char sub_1402774D0(int controllerIndex);
extern unsigned char sub_14026ECB0();
extern unsigned char sub_14026FE30();
extern unsigned char sub_14026FE40();
extern unsigned char sub_140279870(int controllerIndex);
extern unsigned char sub_1402C6AB0();

// Store 1403386A0: preserve all original prerequisites and short-circuit order.
bool sub_1403386A0(int controllerIndex)
{
    return sub_1401A4D80(controllerIndex) &&
           sub_1401A43F0() &&
           sub_1400B1770(controllerIndex);
}

// Store 140220CD0: preserve the independent status checks, bit assignments
// and call order. Every check executes; no early exit on a nonzero mask.
unsigned int sub_140220CD0(int controllerIndex)
{
    unsigned int flags = sub_1403386A0(controllerIndex) ? 0u : 1u;
    if (sub_140338740(controllerIndex))
        flags |= 0x2;
    if (!sub_140277480())
        flags |= 0x10;
    if (!sub_140274C90())
        flags |= 0x4;
    if (sub_140116FF0())
        flags |= 0x200;
    if (sub_1402774D0(controllerIndex))
        flags |= 0x20;
    if (!sub_14026ECB0())
        flags |= 0x400;
    if (!sub_14026FE30())
        flags |= 0x800;
    if (!sub_14026FE40())
        flags |= 0x40;
    if (sub_140279870(controllerIndex))
        flags |= 0x80;
    if (!sub_1402C6AB0())
        flags |= 0x100;
    return flags;
}
