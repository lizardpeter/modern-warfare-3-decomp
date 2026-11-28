#pragma once

// Store x64 player layout. Field names describe observed accesses, not PDB names.
struct GdkPrivilegeRecord
{
    unsigned char allowed;
    unsigned char previousAllowed;
    unsigned char field02;
    unsigned char pending;
    unsigned int privilege;
};

struct GdkPeerPermission
{
    unsigned int permission;
    unsigned char value;
    unsigned char opaque05[3];
    unsigned long long timestamp;
    unsigned char pending;
    unsigned char batchPending;
    unsigned char opaque12[6];
};

struct GdkPeerPermissions
{
    GdkPeerPermission permissions[17];
    unsigned long long userId;
};

struct GdkPlayerRecord
{
    void *user;
    unsigned long long context;
    unsigned long long userId;
    unsigned int userState;
    unsigned int ageGroup;
    int controllerIndex;
    unsigned char opaque24[4];
    unsigned char gamerPicture[0x40000];
    unsigned char opaque40028[0x1c0000];
    GdkPrivilegeRecord privileges[15];
    GdkPeerPermissions peers[18];
    unsigned int changeEventFlags;
    char gamertag[16];
    unsigned char opaque201DF4[0x51];
    unsigned char field201E45;
    bool isGuest;
    unsigned char opaque201E47;
};

static_assert(sizeof(GdkPrivilegeRecord) == 8);
static_assert(__builtin_offsetof(GdkPrivilegeRecord, privilege) == 4);
static_assert(sizeof(GdkPeerPermission) == 0x18);
static_assert(__builtin_offsetof(GdkPeerPermission, value) == 4);
static_assert(__builtin_offsetof(GdkPeerPermission, timestamp) == 8);
static_assert(__builtin_offsetof(GdkPeerPermission, pending) == 0x10);
static_assert(__builtin_offsetof(GdkPeerPermission, batchPending) == 0x11);
static_assert(sizeof(GdkPeerPermissions) == 0x1a0);
static_assert(__builtin_offsetof(GdkPeerPermissions, userId) == 0x198);
static_assert(sizeof(GdkPlayerRecord) == 0x201e48);
static_assert(__builtin_offsetof(GdkPlayerRecord, user) == 0);
static_assert(__builtin_offsetof(GdkPlayerRecord, context) == 8);
static_assert(__builtin_offsetof(GdkPlayerRecord, userId) == 0x10);
static_assert(__builtin_offsetof(GdkPlayerRecord, userState) == 0x18);
static_assert(__builtin_offsetof(GdkPlayerRecord, ageGroup) == 0x1c);
static_assert(__builtin_offsetof(GdkPlayerRecord, controllerIndex) == 0x20);
static_assert(__builtin_offsetof(GdkPlayerRecord, gamerPicture) == 0x28);
static_assert(__builtin_offsetof(GdkPlayerRecord, privileges) == 0x200028);
static_assert(__builtin_offsetof(GdkPlayerRecord, peers) == 0x2000a0);
static_assert(__builtin_offsetof(GdkPlayerRecord, changeEventFlags) == 0x201de0);
static_assert(__builtin_offsetof(GdkPlayerRecord, gamertag) == 0x201de4);
static_assert(__builtin_offsetof(GdkPlayerRecord, field201E45) == 0x201e45);
static_assert(__builtin_offsetof(GdkPlayerRecord, isGuest) == 0x201e46);

void sub_1401A4400(int controllerIndex);
void *sub_1401A4CD0(int controllerIndex);
int sub_1401A5A10(int controllerIndex, void *user);
void sub_1401A5E40(int controllerIndex);

// Original Store state; storage is provided by the hybrid linker.
extern unsigned char s_gdkStoreLicenseActive;

// Store-only accessors and terminal failure routines; no enhanced policy.
unsigned char sub_1401A43F0();
bool sub_1401A4D80(int controllerIndex);
struct TaskSlot;
void sub_1401A3F60(TaskSlot *slot);
void sub_1401A47A0(unsigned int controllerIndex);

// Original profile-picture task submission and completion.
int sub_1401A5B90(int controllerIndex);
void sub_1401A5C20(TaskSlot *slot);

// Original sign-in submission and completion, and existing-context query retry.
void sub_1401A4700(int controllerIndex);
unsigned char sub_1401A4DC0(int controllerIndex);
void sub_1401A5EB0(TaskSlot *slot);

// Short original callback entry; not a runtime redirect target.
void sub_1401A3F50(TaskSlot *slot);
