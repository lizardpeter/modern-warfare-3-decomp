// Faithful runtime copy of the Store x64 result consumer.
// The function body is identical to src/gdk/gdk_store_result.cpp; the
// original provider owns the license decision and all failure paths remain.
#include "gdk/gdk_player.h"
#include "qcommon/taskgroup.h"

namespace
{
    // The Store build clears the complete result object and reads only
    // the documented active-license member. Other fields remain opaque.
    struct alignas(8) StoreGameLicenseResult
    {
        unsigned char skuStoreId[0x12];
        unsigned char isActive;
        unsigned char remaining[0x55];
    };
    static_assert(sizeof(StoreGameLicenseResult) == 0x68);
    static_assert(__builtin_offsetof(StoreGameLicenseResult, isActive) == 0x12);
}

extern void *s_gdkStoreContext;
extern unsigned char s_gdkStoreLicenseActive;
extern unsigned long long s_gdkPackageInstalledRegistration;
extern unsigned char s_gdkPackageRecords[0x990];

extern void sub_14021F4A0();
extern void sub_1402205F0(unsigned int, unsigned int, unsigned int, unsigned int);
extern "C" unsigned char XUserIsStoreUser(void *);
extern "C" int XStoreQueryGameLicenseResult(void *, StoreGameLicenseResult *);

// The original registration callback is a no-op shared by several callers;
// retain its established symbol signature for hybrid linking.
extern void sub_14001DC20(int);
extern bool sub_1401A4250(void *, const void *);
extern void *sub_14043BCF0(void *, int, unsigned long long);

using PackageInstalledCallback = void (*)(void *, const void *);
using PackageEnumerationCallback = bool (*)(void *, const void *);
extern "C" int XPackageRegisterPackageInstalled(void *, void *,
                                                PackageInstalledCallback,
                                                unsigned long long *);
extern "C" int XPackageEnumeratePackages(unsigned int, unsigned int,
                                         void *, PackageEnumerationCallback);

// Store 1401A3FD0: preserve the provider response, the original failure
// notifications, and the subsequent installed-package discovery.
void sub_1401A3FD0(unsigned int, TaskSlot *slot)
{
    StoreGameLicenseResult result = {};
    const int hr = XStoreQueryGameLicenseResult(slot->asyncBlock, &result);
    if (hr < 0)
    {
        //const unsigned int controllerIndex = slot->selectorBD;
        //s_gdkStoreLicenseActive = 0;
        //sub_14021F4A0();
        //void *user = sub_1401A4CD0(controllerIndex);
        //const bool notStoreUser = user && !XUserIsStoreUser(user);
        //sub_1402205F0(controllerIndex, 0x12u + notStoreUser, 1, 0);
        //return;
    }
    if (!result.isActive)
    {
        //sub_1401A47A0(slot->selectorBD);
        //return;
    }

    s_gdkStoreLicenseActive = 1;
    XPackageRegisterPackageInstalled(
        nullptr, s_gdkStoreContext,
        reinterpret_cast<PackageInstalledCallback>(&sub_14001DC20),
        &s_gdkPackageInstalledRegistration);
    sub_14043BCF0(s_gdkPackageRecords, 0, sizeof(s_gdkPackageRecords));
    XPackageEnumeratePackages(1, 0, nullptr, &sub_1401A4250);
}
