// Faithful runtime copies of the three original sign-in routines.
// Keep these function bodies identical to src/gdk/gdk_player.cpp.
// No change to entitlement providers, decisions, or failure handling.
#include "gdk/gdk_player.h"
#include "qcommon/taskgroup.h"

extern GdkPlayerRecord s_gdkPlayerRecords[];
extern void *s_gdkStoreContext;
extern TaskGroup s_gdkStoreTasks;
extern TaskGroup s_gdkGamerPictureTasks;
extern unsigned char s_gdkStoreQueryCompletionLabel[];
extern "C" int XStoreQueryGameLicenseAsync(void *, void *);

extern "C" int XUserAddAsync(unsigned int, void *);
extern "C" int XUserAddResult(void *, void **);
extern "C" int XUserGetId(void *, unsigned long long *);
extern "C" void XUserCloseHandle(void *);
extern unsigned char s_gdkUserAddFailureLabel[];
extern int sub_1401A6100(int controllerIndex);

// Store 1401A4700: retry the original Store query on an existing context.
// Unlike 1401A4400, a missing context simply returns without a write.
void sub_1401A4700(int controllerIndex)
{
    if (!s_gdkStoreContext)
        return;
    if (sub_14027EC30(&s_gdkStoreTasks, 4, controllerIndex))
        return;
    TaskSlot *slot = sub_14027EAE0(&s_gdkStoreTasks, controllerIndex, 4);
    if (!slot)
        return;
    slot->fieldD0 = reinterpret_cast<unsigned long long>(s_gdkStoreQueryCompletionLabel);
    slot->fieldD8 = reinterpret_cast<unsigned long long>(&sub_1401A3F60);
    if (XStoreQueryGameLicenseAsync(s_gdkStoreContext, slot->asyncBlock) < 0)
    {
        sub_14027E860(slot);
        sub_1401A47A0(slot->selectorBD);
    }
}

// Store 1401A4DC0: original sign-in submission. A return of 1 indicates
// successful submission or an already-pending task, not entitlement.
unsigned char sub_1401A4DC0(int controllerIndex)
{
    GdkPlayerRecord *player = &s_gdkPlayerRecords[controllerIndex];
    if (player->userState == 0)
    {
        if (!sub_1401A43F0())
            sub_1401A4700(controllerIndex);
        return 0;
    }
    if (sub_14027EC30(&s_gdkGamerPictureTasks, 0, controllerIndex))
        return 1;

    TaskSlot *slot = sub_14027EAE0(&s_gdkGamerPictureTasks, controllerIndex, 0);
    if (!slot)
        return 0;

    __builtin_memcpy(slot->asyncBlock + 8, &player, sizeof(player));
    slot->fieldD0 = reinterpret_cast<unsigned long long>(&sub_1401A5EB0);
    slot->fieldD8 = reinterpret_cast<unsigned long long>(s_gdkUserAddFailureLabel);
    const int hr = XUserAddAsync(1, slot->asyncBlock);
    if (hr < 0)
        sub_14027E860(slot);
    return hr >= 0;
}

// Store 1401A5EB0: retrieve the real user handle, validate the ID using
// the provider, and invoke the original fallback or initialization.
// The add-result HRESULT itself is not tested by the original.
void sub_1401A5EB0(TaskSlot *slot)
{
    void *user = nullptr;
    XUserAddResult(slot->asyncBlock, &user);

    GdkPlayerRecord *player;
    __builtin_memcpy(&player, slot->asyncBlock + 8, sizeof(player));
    unsigned long long userId = 0;
    if (XUserGetId(user, &userId) < 0)
    {
        XUserCloseHandle(user);
        user = nullptr;
        sub_1401A6100(player->controllerIndex);
        return;
    }
    sub_1401A5A10(player->controllerIndex, user);
}
