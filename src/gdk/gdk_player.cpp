// Faithful Store x64 candidates from the SHA-256 pinned iw5mp_ship PE.
// Original symbol names and some helper types remain unresolved.
#include "gdk/gdk_player.h"
#include "qcommon/taskgroup.h"

// Descriptive data names; original data must be bound by the hybrid linker.
extern GdkPlayerRecord s_gdkPlayerRecords[];
extern void *s_gdkStoreContext;
extern unsigned char s_gdkStoreLicenseActive;
extern TaskGroup s_gdkStoreTasks;
extern unsigned long long s_gdkUserChangeRegistration;

using UserChangeCallback = void (*)(void *, unsigned long long, unsigned int);
extern "C" int XUserGetGamertag(void *, unsigned int, unsigned long long, char *, unsigned long long *);
extern "C" int XUserGetState(void *, unsigned int *);
extern "C" int XUserGetAgeGroup(void *, unsigned int *);
extern "C" int XUserGetIsGuest(void *, bool *);
extern "C" int XUserRegisterForChangeEvent(void *, void *, UserChangeCallback, unsigned long long *);
extern "C" int XStoreCreateContext(void *, void **);
extern "C" int XStoreQueryGameLicenseAsync(void *, void *);

extern unsigned char s_gdkStoreQueryCompletionLabel[];
extern void sub_14030E340(void *, int, unsigned long long);
extern void sub_1401A3F60(TaskSlot *);
extern void sub_1401A47A0(unsigned int);
extern void sub_1401A2A80();
extern int sub_14036A090(void *, unsigned long long *);
extern int sub_14036A250(unsigned long long, unsigned long long *);
extern void sub_1401A6250(int, unsigned int, unsigned int);
extern int sub_1401A5B90(int);
extern void sub_1401A5C20(TaskSlot *);
extern void sub_1401A63E0(void *, unsigned long long, unsigned int);
extern void sub_140277840(int);
extern void sub_1401A3600(int);
extern void sub_1402C7C60(int);
extern void sub_1401A2500(int);
extern void sub_1401A6020(int);

// Store 1401A4400: submit the original asynchronous Store query.
// Preserve the original context check, callbacks and failure cleanup.
void sub_1401A4400(int controllerIndex)
{
    XStoreCreateContext(sub_1401A4CD0(controllerIndex), &s_gdkStoreContext);
    if (!s_gdkStoreContext)
    {
        s_gdkStoreLicenseActive = 0;
        return;
    }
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

// Store 1401A4CD0: original per-controller user handle accessor.
void *sub_1401A4CD0(int controllerIndex)
{
    return s_gdkPlayerRecords[controllerIndex].user;
}

// Store 1401A5A10: initialize the selected player and original services.
// Return signed HRESULT; the asynchronously delivered license is separate.
int sub_1401A5A10(int controllerIndex, void *user)
{
    GdkPlayerRecord *player = &s_gdkPlayerRecords[controllerIndex];
    sub_14030E340(player, 0, sizeof(*player));
    player->controllerIndex = controllerIndex;
    player->user = user;
    sub_1401A2A80();

    int hr = sub_14036A090(user, &player->context);
    if (hr < 0)
        return hr;
    hr = sub_14036A250(player->context, &player->userId);
    if (hr < 0)
        return hr;
    unsigned long long used = 0;
    hr = XUserGetGamertag(user, 0, sizeof(player->gamertag), player->gamertag, &used);
    if (hr < 0)
        return hr;
    hr = XUserGetState(user, &player->userState);
    if (hr < 0)
        return hr;
    hr = XUserGetAgeGroup(user, &player->ageGroup);
    if (hr < 0)
        return hr;
    hr = XUserGetIsGuest(user, &player->isGuest);
    if (hr < 0)
        return hr;
    player->field201E45 = 1;
    sub_1401A5E40(controllerIndex);
    for (unsigned int i = 0; i < 15; ++i)
        sub_1401A6250(controllerIndex, i, 0);
    sub_1401A4400(controllerIndex);
    hr = sub_1401A5B90(controllerIndex);
    if (hr < 0)
        return hr;
    if (s_gdkUserChangeRegistration)
        return static_cast<int>(0x8000ffffu);
    hr = XUserRegisterForChangeEvent(nullptr, nullptr, &sub_1401A63E0, &s_gdkUserChangeRegistration);
    if (hr >= 0)
    {
        sub_140277840(controllerIndex);
        sub_1401A3600(controllerIndex);
        sub_1402C7C60(controllerIndex);
        sub_1401A2500(controllerIndex);
        sub_1401A6020(controllerIndex);
    }
    return hr;
}

// Store 1401A5E40: original privilege descriptors, each initialized as a qword.
void sub_1401A5E40(int controllerIndex)
{
    const unsigned int privileges[] = {
        0xb9, 0xbc, 0xbd, 0xbe, 0xc4, 0xc6, 0xcb, 0xcf,
        0xd0, 0xd1, 0xdc, 0xf7, 0xfc, 0xfe, 0xff
    };
    for (unsigned int i = 0; i < 15; ++i)
        s_gdkPlayerRecords[controllerIndex].privileges[i] = {0, 0, 0, 0, privileges[i]};
}

// Store 1401A43F0: return the original byte without normalizing it.
unsigned char sub_1401A43F0()
{
    return s_gdkStoreLicenseActive;
}

// Store 1401A4D80: compare the original 32-bit user state to zero.
bool sub_1401A4D80(int controllerIndex)
{
    return s_gdkPlayerRecords[controllerIndex].userState == 0;
}

extern "C" long XAsyncGetStatus(void *async, unsigned char wait);
extern "C" unsigned char XUserIsStoreUser(void *user);
extern void sub_14021F4A0();
extern void sub_1402205F0(unsigned int controllerIndex, unsigned int reason,
                         unsigned int arg2, unsigned int arg3);

// Store 1401A47A0: preserve the original negative result and notification.
void sub_1401A47A0(unsigned int controllerIndex)
{
    s_gdkStoreLicenseActive = 0;
    sub_14021F4A0();
    void *user = sub_1401A4CD0(controllerIndex);
    const bool notStoreUser = user && !XUserIsStoreUser(user);
    sub_1402205F0(controllerIndex, 0x12u + notStoreUser, 1, 0);
}

// Store 1401A3F60: terminal failure callback. Wait before reading the
// selector, as the original reads it after XAsyncGetStatus returns.
void sub_1401A3F60(TaskSlot *slot)
{
    XAsyncGetStatus(slot->asyncBlock, 1);
    sub_1401A47A0(slot->selectorBD);
}


// Original gamer-picture task group and GDK thunks. This is ordinary
// profile-image retrieval; the provider and all status codes remain original.
extern TaskGroup s_gdkGamerPictureTasks;
extern "C" int XUserGetGamerPictureAsync(void *, unsigned int, void *);
extern "C" int XUserGetGamerPictureResultSize(void *, unsigned long long *);
extern "C" int XUserGetGamerPictureResult(void *, unsigned long long, void *, unsigned long long *);

// Store 1401A5B90: allocate category 5, bind the original record and
// completion callback, submit the request, release the slot on failure.
int sub_1401A5B90(int controllerIndex)
{
    TaskSlot *slot = sub_14027EAE0(&s_gdkGamerPictureTasks, controllerIndex, 5);
    if (!slot)
        return static_cast<int>(0x80004005u);

    GdkPlayerRecord *player = &s_gdkPlayerRecords[controllerIndex];
    __builtin_memcpy(slot->asyncBlock + 8, &player, sizeof(player));
    slot->fieldD0 = reinterpret_cast<unsigned long long>(&sub_1401A5C20);
    const int hr = XUserGetGamerPictureAsync(player->user, 0, slot->asyncBlock);
    if (hr < 0)
        sub_14027E860(slot);
    return hr;
}

// Store 1401A5C20: obtain the size, then read into the original fixed
// picture buffer. The Store build ignores both return codes and both
// output sizes; do not add a conditional or substitute a result.
void sub_1401A5C20(TaskSlot *slot)
{
    GdkPlayerRecord *player;
    __builtin_memcpy(&player, slot->asyncBlock + 8, sizeof(player));
    unsigned long long requiredSize;
    unsigned long long usedSize;
    XUserGetGamerPictureResultSize(slot->asyncBlock, &requiredSize);
    XUserGetGamerPictureResult(slot->asyncBlock, sizeof(player->gamerPicture),
                              player->gamerPicture, &usedSize);
}

// Original sign-in submission and callback. All actual user and Store
// decisions stay with the original provider; no runtime redirect is added.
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

// Store 1401A3F50: a ten-byte callback entry that tail-transfers to
// the original result processor. The processor and its provider remain
// original executable code. This is a faithful reconstruction only.
extern void sub_1401A3FD0(unsigned int, TaskSlot *);

void sub_1401A3F50(TaskSlot *slot)
{
    sub_1401A3FD0(0, slot);
}
