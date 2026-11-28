// Original Store connection state processing, from the pinned x64 PE.
// Preserve the original timing, service queries, cleanup, and error paths.
#include "gdk/gdk_player.h"
#include "universal/q_shared.h"

extern unsigned int s_connectionState;
extern unsigned char *s_connectionModeDvar;
extern int s_connectionReason;
extern unsigned int s_connectionStartTime;
extern void *s_connectionTextDvar;
extern void *s_connectionResetDvar;
extern unsigned char s_connectionObjectA[];
extern unsigned char s_connectionObjectB[];
extern unsigned char s_connectionFlagA;
extern unsigned char s_connectionFlagB;
extern unsigned int s_connectionResetWord;
extern unsigned char s_connectionErrorSelector;

extern unsigned char sub_1400B4EF0();
extern unsigned char sub_14026D800();
extern int sub_1400D75F0();
extern unsigned int sub_14033CFE0();
extern void sub_140315DE0(void *, const char *);
extern void sub_140114650(unsigned char);
extern void sub_14011C0A0(int);
extern int sub_140338740(int);
extern unsigned char sub_14027D960();
extern void sub_1402F2C50(int);
extern int dwGetLogOnStatus(int);
extern int sub_14011B110(int);
extern void sub_1402E4A30();
extern void sub_140315310(void *, int);
extern void sub_1400ED0F0(void *);
extern unsigned char sub_1400D7440();
extern int sub_140054890();
extern void sub_14025E800(int, const char *);
extern void *sub_1400D74F0();
extern void sub_1400E19D0(void *);
extern void sub_140276C00(int, int);
extern void *sub_14011AE30(int);
extern void sub_14027B680(int);
extern void sub_140274490(int);
extern void sub_14001DC20(int);
extern void sub_14020E3C0(int);
extern void sub_140113E00(int);
extern void sub_1403F3A10(void *);
extern void sub_14011C070(int);

// Store 1403390D0 (CL_Live_SignInAny's work): request the connection, then
// submit sign-in. A 0 from the submission is not a failure: it is also what an
// already signed-in player returns, and state 1 is what makes sub_1402202B0
// wait for online services and resume the menu action that asked.
unsigned int sub_1403390D0(int controllerIndex)
{
    s_connectionState = 1;
    return sub_1401A4DC0(controllerIndex);
}

// Store 1402202B0. Return 0 for inactive/reset and 3 for the
// original connecting/disconnect-processing state.
int sub_1402202B0()
{
    if (!sub_1400B4EF0())
        return 0;
    if (s_connectionModeDvar[0x10])
    {
        if (!sub_14026D800())
            return 0;
    }
    else if (sub_1400D75F0())
        return 0;

    const unsigned int state = s_connectionState;
    const int reason = s_connectionReason;
    if (state == 1)
    {
        s_connectionState = 2;
        s_connectionStartTime = sub_14033CFE0();
        sub_140315DE0(s_connectionTextDvar, "");
        sub_140114650(0);
        sub_14011C0A0(reason);
    }
    else if (state != 2)
        return 0;

    const int elapsed = static_cast<int>(sub_14033CFE0() - s_connectionStartTime);
    if (elapsed > 1500 && !sub_140338740(0))
    {
        if (sub_14027D960())
            return 3;
        s_connectionReason = -1;
        s_connectionState = 0;
        sub_1402F2C50(0);
        return 0;
    }
    if (!(sub_140338740(0) && elapsed > 60000))
    {
        if (dwGetLogOnStatus(0))
            return 3;
        if (sub_14011B110(0) < 3)
        {
            if (elapsed <= 60000 || sub_14011B110(0) < 1)
                return 3;
        }
    }

    sub_1402E4A30();
    sub_140114650(1);
    sub_140315310(s_connectionResetDvar, 0);
    sub_1400ED0F0(s_connectionObjectA);
    bool migration = false;
    if (sub_1400D7440() && s_connectionModeDvar[0x10])
    {
        sub_14025E800(sub_140054890(), "hostmigration_start\n");
        migration = true;
    }
    else
    {
        sub_1400E19D0(sub_1400D74F0());
        sub_1400E19D0(s_connectionObjectB);
    }
    sub_140276C00(0, 0);
    void *service = sub_14011AE30(0);
    if (service)
    {
        sub_14027B680(0);
        sub_140274490(0);
        sub_14001DC20(0);
        sub_14020E3C0(0);
        sub_140113E00(0);
        sub_1403F3A10(service);
        sub_14011C070(0);
    }
    if (!migration)
    {
        sub_1400ED0F0(s_connectionObjectA);
        s_connectionFlagA = 0;
        s_connectionFlagB = 0;
        s_connectionResetWord = 0;
        sub_1402E4A30();
        const unsigned char errorSelector = s_connectionErrorSelector;
        s_connectionState = 0;
        s_connectionReason = -1;
        Com_Error(static_cast<errorParm_t>(1),
                  errorSelector ? "XBOXLIVE_NETCONNECTION" : "EXE_DEMONWARE_DISCONNECT");
    }
    return 3;
}
