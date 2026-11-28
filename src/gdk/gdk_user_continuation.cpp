// Original alternate user-add and UI resolution continuation.
// All actual user validation and Store queries remain provider-owned.
#include "gdk/gdk_player.h"
#include "qcommon/taskgroup.h"

extern GdkPlayerRecord s_gdkPlayerRecords[];
extern TaskGroup s_gdkGamerPictureTasks;
extern unsigned int s_connectionState;
extern "C" int XUserAddAsync(unsigned int, void *);
extern "C" int XUserAddResult(void *, void **);
extern "C" int XUserGetId(void *, unsigned long long *);
extern "C" void XUserCloseHandle(void *);
extern "C" int XUserResolveIssueWithUiAsync(void *, const char *, void *);
extern unsigned char sub_1403372E0(int, unsigned int *);
extern void sub_1402205F0(unsigned int, unsigned int, unsigned int, unsigned int);

void sub_1401A59C0(TaskSlot *slot);
void sub_1401A5F30(TaskSlot *slot);

// Store 1401A6100: alternate original user-add task.
int sub_1401A6100(int controllerIndex)
{
    TaskSlot *slot = sub_14027EAE0(&s_gdkGamerPictureTasks, controllerIndex, 1);
    if (!slot)
        return static_cast<int>(0x80004005u);
    GdkPlayerRecord *player = &s_gdkPlayerRecords[controllerIndex];
    slot->fieldD0 = reinterpret_cast<unsigned long long>(&sub_1401A5F30);
    __builtin_memcpy(slot->asyncBlock + 8, &player, sizeof(player));
    slot->fieldD8 = reinterpret_cast<unsigned long long>(&sub_1401A59C0);
    const int hr = XUserAddAsync(4, slot->asyncBlock);
    if (hr < 0)
        sub_14027E860(slot);
    return hr;
}

// Store 1401A59C0: preserve the original terminal error reporting.
void sub_1401A59C0(TaskSlot *slot)
{
    GdkPlayerRecord *player;
    __builtin_memcpy(&player, slot->asyncBlock + 8, sizeof(player));
    if (!player)
        return;
    const int controllerIndex = player->controllerIndex;
    s_connectionState = 0;
    unsigned int reason = 0;
    if (!sub_1403372E0(controllerIndex, &reason))
        sub_1402205F0(controllerIndex, reason, 1, 0);
}

// Store 1401A5F30: real provider result, original issue-resolution UI
// on failure, or original initialization on success.
void sub_1401A5F30(TaskSlot *slot)
{
    void *user = nullptr;
    XUserAddResult(slot->asyncBlock, &user);
    GdkPlayerRecord *player;
    __builtin_memcpy(&player, slot->asyncBlock + 8, sizeof(player));
    unsigned long long userId = 0;
    if (XUserGetId(user, &userId) >= 0)
    {
        sub_1401A5A10(player->controllerIndex, user);
        return;
    }
    if (user)
    {
        const int controllerIndex = player->controllerIndex;
        TaskSlot *resolution = sub_14027EAE0(&s_gdkGamerPictureTasks, controllerIndex, 2);
        if (resolution)
        {
            GdkPlayerRecord *record = &s_gdkPlayerRecords[controllerIndex];
            __builtin_memcpy(resolution->asyncBlock + 8, &record, sizeof(record));
            resolution->fieldD8 = reinterpret_cast<unsigned long long>(&sub_1401A59C0);
            if (XUserResolveIssueWithUiAsync(user, "https://www.xboxlive.com",
                                            resolution->asyncBlock) >= 0)
                return;
            sub_14027E860(resolution);
        }
    }
    XUserCloseHandle(user);
}
