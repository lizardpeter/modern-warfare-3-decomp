// Local profile only. No Xbox identity, token, privilege or entitlement authority.
// Profile results complete locally; completion callbacks use the local queue.
#include "enhanced/gdk.h"
#include "enhanced/gdk_local_queue.h"
#include "enhanced/local_identity.h"
#include "enhanced/local_http_route.h"
HRESULT Gdk_QueryInterface(GdkInterface *, const GdkGuid *, void **);
u32 Gdk_AddRef(GdkInterface *);
u32 Gdk_Release(GdkInterface *);
namespace {
// Bounded result-level telemetry. No identities, tokens, URLs or handles.
u32 traceMask[24]{};
HRESULT Trace(u32 api, const char *name, HRESULT hr)
{
    u32 bit = hr == GDK_S_OK ? 1u : hr == GDK_E_NOINTERFACE ? 2u :
              hr == GDK_E_INVALIDARG ? 4u : hr == GDK_E_NOTIMPL ? 8u : 16u;
    if (__atomic_fetch_or(&traceMask[api], bit, __ATOMIC_RELAXED) & bit) return hr;
    char line[112], *p = line;
    const char prefix[] = "iw5_local_api ";
    for (const char *s = prefix; *s; ++s) *p++ = *s;
    for (; *name; ++name) *p++ = *name;
    const char sep[] = " result=0x";
    for (const char *s = sep; *s; ++s) *p++ = *s;
    const char hex[] = "0123456789abcdef";
    for (int i = 28; i >= 0; i -= 4) *p++ = hex[(static_cast<u32>(hr) >> i) & 15u];
    *p++ = '\n'; *p = 0;
    Gdk_Log(line);
    return hr;
}

constexpr u64 localId = iw5::local_identity::LocalId;
struct Profile { u32 references; };
Profile profile{};
using Handle = Profile *;
constexpr u64 marker = 0x4957354C4F43414Cull;
const char identity[] = "IW5LocalProfileAdd";
// The token the game attaches to its DemonWare auth request. It is only ever
// handed to the local DemonWare's in-process auth route (TokenAsync), which
// issues its own tickets and doesn't read it: a placeholder, not a credential
// for any real service.
const char tokenIdentity[] = "IW5LocalDemonWareToken";
const char securityIdentity[] = "IW5InProcessTransport";
constexpr char tokenText[] = "IW5-LOCAL-DEMONWARE-NOT-A-CREDENTIAL";
constexpr char signatureText[] = "IW5-LOCAL-DEMONWARE-NOT-A-SIGNATURE";
struct TokenData {
    size_t tokenSize, signatureSize;
    const char *token, *signature;
};
static_assert(sizeof(TokenData) == 32, "x64 result header");
constexpr size_t tokenBytes = sizeof(TokenData) + sizeof(tokenText) + sizeof(signatureText);
struct Completion {
    u64 tag;
    const void *identity;
    HRESULT result;
    u32 size;
    u64 payload;
};
static_assert(sizeof(Completion) == 32, "local completion ABI");
static_assert(sizeof(XAsyncBlock::internal) == 32, "XAsync ABI");
bool Read(XAsyncBlock *block, Completion &c)
{
    if (!block) return false;
    Gdk_Copy(&c, block->internal, sizeof(c));
    return c.tag == marker && (c.identity == identity
                              || c.identity == tokenIdentity || c.identity == securityIdentity
                              || c.identity == g_gdkSaveProviderIdentity || c.identity == g_gdkSaveReadIdentity
                              || c.identity == g_gdkSaveSubmitIdentity);
}
void AddCompleted(void *ctx, bool)
{
    // The profile operation is complete before notification is queued.
    // Queue termination must not retroactively change its published result.
    auto *block = static_cast<XAsyncBlock *>(ctx);
    if (block->callback) block->callback(block);
}
HRESULT BeginCompletion(XAsyncBlock *block, const void *kind, u32 size, u64 payload)
{
    if (!block) return GDK_E_POINTER;
    Completion old{};
    if (Read(block, old)) return GDK_E_INVALIDARG;
    Completion c{marker, kind, GDK_S_OK, size, payload};
    XTaskQueueHandle queue = nullptr;
    if (block->queue) {
        HRESULT hr = LocalQueueDuplicate(nullptr,block->queue,&queue);
        if (hr < 0) return hr;
    } else if (block->callback && !LocalQueueCurrent(nullptr,&queue)) {
        return GDK_E_NOTIMPL;
    }
    Gdk_Copy(block->internal, &c, sizeof(c));
    HRESULT hr = GDK_S_OK;
    if (block->callback) {
        hr = LocalQueueSubmit(nullptr,queue,1,block,AddCompleted);
        if (hr < 0) Gdk_Zero(block->internal,sizeof(block->internal));
    }
    if (queue) LocalQueueClose(nullptr,queue);
    return hr;
}
}  // namespace

// An operation that completes at submission, for the other local interfaces (XGameSave): its result, the result
// size XAsyncGetResultSize reports, and a payload the interface's own result function reads back.
HRESULT Gdk_LocalComplete(XAsyncBlock *block, const void *kind, HRESULT result, u32 size, u64 payload)
{
    if (!block) return GDK_E_POINTER;
    Completion c{marker, kind, result, size, payload};
    XTaskQueueHandle queue = nullptr;
    if (block->queue) {
        HRESULT hr = LocalQueueDuplicate(nullptr,block->queue,&queue);
        if (hr < 0) return hr;
    } else if (block->callback && !LocalQueueCurrent(nullptr,&queue)) {
        return GDK_E_NOTIMPL;
    }
    Gdk_Copy(block->internal, &c, sizeof(c));
    HRESULT hr = GDK_S_OK;
    if (block->callback) {
        hr = LocalQueueSubmit(nullptr,queue,1,block,AddCompleted);
        if (hr < 0) Gdk_Zero(block->internal,sizeof(block->internal));
    }
    if (queue) LocalQueueClose(nullptr,queue);
    return hr;
}

// The completion of `kind` on `block`, taken (false if there is none): the result is handed back once.
bool Gdk_LocalTake(XAsyncBlock *block, const void *kind, HRESULT *result, u32 *size, u64 *payload)
{
    Completion c{};
    if (!Read(block, c) || c.identity != kind) return false;
    if (result) *result = c.result;
    if (size) *size = c.size;
    if (payload) *payload = c.payload;
    Gdk_Zero(block->internal, sizeof(block->internal));
    return true;
}

namespace {
HRESULT AddAsyncImpl(GdkInterface *, u32 options, XAsyncBlock *block)
{
    if (!block) return GDK_E_POINTER;
    if ((options & ~7u) || ((options & 1u) && (options & 6u))) return GDK_E_INVALIDARG;
    return BeginCompletion(block, identity, sizeof(Handle), reinterpret_cast<u64>(&profile));
}
HRESULT Status(GdkInterface *, XAsyncBlock *block, bool)
{
    Completion c{};
    return Read(block, c) ? c.result : GDK_E_INVALIDARG;
}
HRESULT Size(GdkInterface *, XAsyncBlock *block, size_t *out)
{
    if (!out) return GDK_E_POINTER;
    *out = 0;
    Completion c{};
    if (!Read(block, c)) return GDK_E_INVALIDARG;
    *out = c.size;
    return c.result;
}
void Cancel(GdkInterface *, XAsyncBlock *block)
{
    // The operation completed at submission; cancellation is not retroactive.
    (void)block;
}
bool Retain(bool existing)
{
    u32 n = __atomic_load_n(&profile.references, __ATOMIC_ACQUIRE);
    do {
        if ((existing && !n) || n == 0xffffffffu) return false;
    } while (!__atomic_compare_exchange_n(&profile.references, &n, n+1,
                                           false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    return true;
}
bool Valid(Handle h)
{
    return h == &profile && __atomic_load_n(&profile.references, __ATOMIC_ACQUIRE);
}
HRESULT AddResultImpl(GdkInterface *, XAsyncBlock *block, Handle *out)
{
    if (!out) return GDK_E_POINTER;
    *out = nullptr;
    Completion c{};
    if (!Read(block, c) || c.identity != identity) return GDK_E_INVALIDARG;
    if (c.result < 0) { Gdk_Zero(block->internal,sizeof(block->internal)); return c.result; }
    if (c.size != sizeof(Handle)) return GDK_E_INVALIDARG;
    if (!Retain(false)) return GDK_E_FAIL;
    *out = &profile;
    Gdk_Zero(block->internal, sizeof(block->internal));
    return GDK_S_OK;
}
HRESULT Duplicate(GdkInterface *, Handle h, Handle *out)
{
    if (!out) return GDK_E_POINTER;
    *out = nullptr;
    if (h != &profile || !Retain(true)) return GDK_E_INVALIDARG;
    *out = h;
    return GDK_S_OK;
}
void Close(GdkInterface *, Handle h)
{
    if (h != &profile) return;
    u32 n = __atomic_load_n(&profile.references, __ATOMIC_ACQUIRE);
    while (n && !__atomic_compare_exchange_n(&profile.references, &n, n-1,
                                            false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
}
int Compare(GdkInterface *, Handle a, Handle b)
{
    auto x = reinterpret_cast<u64>(a), y = reinterpret_cast<u64>(b);
    return x == y ? 0 : x < y ? -1 : 1;
}
HRESULT LocalIdImpl(GdkInterface *, Handle h, u64 *out)
{
    if (!out) return GDK_E_POINTER;
    *out = 0;
    if (!Valid(h)) return GDK_E_INVALIDARG;
    *out = localId;
    return GDK_S_OK;
}
HRESULT MaxUsers(GdkInterface *, u32 *out)
{
    if (!out) return GDK_E_POINTER;
    *out = 1;
    return GDK_S_OK;
}
HRESULT FindLocal(GdkInterface *, u64 id, Handle *out)
{
    if (!out) return GDK_E_POINTER;
    *out = nullptr;
    if (id != localId || !Retain(true)) return GDK_E_NOT_FOUND;
    *out = &profile;
    return GDK_S_OK;
}
// XUserGetId's numeric ABI is used by the original game as a player key.
// Only this process-local compatibility handle is recognized. The value is
// the private service's existing account key, never an Xbox credential.
HRESULT FindAccount(GdkInterface *, u64 id, Handle *out)
{
    if (!out) return GDK_E_POINTER;
    *out = nullptr;
    if (id != iw5::local_identity::AccountId || !Retain(true)) return GDK_E_NOT_FOUND;
    *out = &profile;
    return GDK_S_OK;
}
HRESULT AccountIdImpl(GdkInterface *, Handle h, u64 *out)
{
    if (!out) return GDK_E_POINTER;
    *out = 0;
    if (!Valid(h)) return GDK_E_INVALIDARG;
    *out = iw5::local_identity::AccountId;
    return GDK_S_OK;
}
HRESULT Guest(GdkInterface *, Handle h, bool *out)
{
    if (!out) return GDK_E_POINTER;
    *out = false;
    return Valid(h) ? GDK_S_OK : GDK_E_INVALIDARG;
}
HRESULT StateImpl(GdkInterface *, Handle h, u32 *out)
{
    if (!out) return GDK_E_POINTER;
    // SignedIn: the local profile the game added (XUserAddAsync) is signed in
    // locally for as long as its handle lives. It is not an Xbox account; the
    // game only reaches the local DemonWare with it. The player record keeps
    // this (1401A5A10) and every "signed in" check reads it (1401A4D80).
    *out = 0;
    return Valid(h) ? GDK_S_OK : GDK_E_INVALIDARG;
}
HRESULT Age(GdkInterface *, Handle h, u32 *out)
{
    if (!out) return GDK_E_POINTER;
    *out = 0; // Unknown.
    return Valid(h) ? GDK_S_OK : GDK_E_INVALIDARG;
}
HRESULT GamertagImpl(GdkInterface *, Handle h, u32 kind, size_t capacity, char *out, size_t *used)
{
    if (used) *used = 0;
    if (!Valid(h) || kind > 3) return GDK_E_INVALIDARG;
    // This local classic name has no modern suffix; kind 2 requests only that suffix.
    const char *name = kind == 2 ? "" : Gdk_Gamertag();
    size_t count = Gdk_StrLen(name) + 1;
    if (used) *used = count;
    if (capacity < count) return GDK_E_NOT_SUFFICIENT_BUFFER;
    if (!out) return GDK_E_POINTER;
    Gdk_Copy(out, name, count);
    return GDK_S_OK;
}
// Xbox account privileges (multiplayer, communications, user-generated
// content, ...) are restrictions an Xbox account's settings impose; the local
// profile has none, so each is allowed (reason None). The game checks the 15
// it uses at player setup (1401A6250) and refuses multiplayer without 0xFE.
HRESULT PrivilegeImpl(GdkInterface *, Handle h, u32, u32, bool *allowed, u32 *reason)
{
    if (!allowed) return GDK_E_POINTER;
    *allowed = false;
    if (reason) *reason = 0;
    if (!Valid(h)) return GDK_E_INVALIDARG;
    *allowed = true;
    return GDK_S_OK;
}
HRESULT AddAsync(GdkInterface *i, u32 options, XAsyncBlock *block)
{
    return Trace(0, "XUserAddAsync", AddAsyncImpl(i,options,block));
}
HRESULT AddResult(GdkInterface *i, XAsyncBlock *block, Handle *out)
{
    return Trace(1, "XUserAddResult", AddResultImpl(i,block,out));
}
HRESULT LocalId(GdkInterface *i, Handle h, u64 *out)
{
    return Trace(2, "XUserGetLocalId", LocalIdImpl(i,h,out));
}
HRESULT AccountId(GdkInterface *i, Handle h, u64 *out)
{
    return Trace(3, "XUserGetId", AccountIdImpl(i,h,out));
}
HRESULT State(GdkInterface *i, Handle h, u32 *out)
{
    return Trace(4, "XUserGetState", StateImpl(i,h,out));
}
HRESULT Gamertag(GdkInterface *i, Handle h, u32 kind, size_t capacity, char *out, size_t *used)
{
    return Trace(5, "XUserGetGamertag", GamertagImpl(i,h,kind,capacity,out,used));
}
HRESULT Privilege(GdkInterface *i, Handle h, u32 options, u32 privilege, bool *allowed, u32 *reason)
{
    return Trace(6, "XUserCheckPrivilege", PrivilegeImpl(i,h,options,privilege,allowed,reason));
}
HRESULT TokenAsync(GdkInterface *, Handle h, u32, const char *method, const char *url, size_t, const void *, size_t, const void *, XAsyncBlock *block)
{
    // Only the DemonWare auth request gets a token: it is answered in process
    // by the local DemonWare (enhanced/win32/win_vendor_network.cpp). Any other
    // URL has no token.
    const char target[] = "https://auth3.prod.demonware.net";
    if (Valid(h) && method && url && Gdk_StrLen(method)==4 &&
        Gdk_StartsWith(method,"POST") && Gdk_StrLen(url)==sizeof(target)-1 &&
        Gdk_StartsWith(url,target))
        return Trace(7, "XUserGetTokenAndSignatureAsync",
                     BeginCompletion(block,tokenIdentity,static_cast<u32>(tokenBytes),0));
    return Trace(7, "XUserGetTokenAndSignatureAsync", GDK_E_NOINTERFACE);
}
HRESULT TokenSize(GdkInterface *, XAsyncBlock *block, size_t *out)
{
    if (out) *out = 0;
    Completion c{};
    if (!out) return GDK_E_POINTER;
    if (!Read(block,c) || c.identity != tokenIdentity) return GDK_E_INVALIDARG;
    *out = c.size;
    return Trace(8, "XUserGetTokenAndSignatureResultSize", c.result);
}
HRESULT TokenResult(GdkInterface *, XAsyncBlock *block, size_t capacity, void *buffer, void **out, size_t *used)
{
    if (out) *out = nullptr;
    if (used) *used = 0;
    Completion c{};
    if (!out) return GDK_E_POINTER;
    if (!Read(block,c) || c.identity != tokenIdentity) return GDK_E_INVALIDARG;
    if (c.result != GDK_S_OK) return c.result;
    if (capacity < tokenBytes) return GDK_E_NOT_SUFFICIENT_BUFFER;
    if (!buffer) return GDK_E_POINTER;
    char *bytes = static_cast<char *>(buffer);
    char *t = bytes + sizeof(TokenData), *s = t + sizeof(tokenText);
    TokenData data{sizeof(tokenText),sizeof(signatureText),t,s};
    Gdk_Copy(bytes,&data,sizeof(data));
    Gdk_Copy(t,tokenText,sizeof(tokenText));
    Gdk_Copy(s,signatureText,sizeof(signatureText));
    *out = buffer;
    if (used) *used = tokenBytes;
    Gdk_Zero(block->internal,sizeof(block->internal));
    return Trace(9, "XUserGetTokenAndSignatureResult", GDK_S_OK);
}
// The private route has no TLS connection, peer certificate or thumbprints.
// Return an empty local metadata result only for the exact route serviced
// by the in-process handler. All other URLs and verification calls fail.
HRESULT SecurityBegin(GdkInterface *, const wchar_t *url, XAsyncBlock *block)
{
    if (!iw5::local_http::IsAuthRoute(url))
        return Trace(12,"LocalHttpSecurityQuery",GDK_E_NOINTERFACE);
    return Trace(12,"LocalHttpSecurityQuery",
                 BeginCompletion(block,securityIdentity,0,0));
}
HRESULT SecuritySize(GdkInterface *, XAsyncBlock *block, size_t *out)
{
    if (!out) return GDK_E_POINTER;
    *out = 0;
    Completion c{};
    if (!Read(block,c) || c.identity != securityIdentity) return GDK_E_INVALIDARG;
    return Trace(13,"LocalHttpSecurityResultSize",c.result);
}
HRESULT SecurityResult(GdkInterface *, XAsyncBlock *block, size_t, size_t *used, void *, void **out)
{
    if (used) *used = 0;
    if (!out) return GDK_E_POINTER;
    *out = nullptr;
    Completion c{};
    if (!Read(block,c) || c.identity != securityIdentity) return GDK_E_INVALIDARG;
    Gdk_Zero(block->internal,sizeof(block->internal));
    return Trace(14,"LocalHttpSecurityResult",c.result);
}
// XNetworkingConnectivityHint. The game's services are the local DemonWare
// on loopback, always reachable: InternetAccess, unrestricted, initialized.
// bdHTTPWorkerWinHTTPImpl's callback (1403EA350) sets the "network
// connected" flag the online readiness check (140338740) needs from
// connectivityLevel > LocalAccess.
struct ConnectivityHint {
    u32 connectivityLevel, connectivityCost, ianaInterfaceType;
    bool networkInitialized, approachingDataLimit, overDataLimit, roaming;
};
static_assert(sizeof(ConnectivityHint) == 16, "XNetworkingConnectivityHint");
constexpr ConnectivityHint localHint = {3, 1, 24, true, false, false, false};  // InternetAccess, Unrestricted, loopback
using HintCallback = void(void *context, const ConnectivityHint *hint);
HRESULT GetConnectivityHint(GdkInterface *, ConnectivityHint *out)
{
    if (!out) return Trace(15, "XNetworkingGetConnectivityHint", GDK_E_POINTER);
    *out = localHint;
    return Trace(15, "XNetworkingGetConnectivityHint", GDK_S_OK);
}
// Registration sends an initial notification (the GDK's documented
// behaviour): on the caller's queue's completion port, or the process queue
// when none is given, else at once. The hint never changes afterwards.
struct HintRegistration { HintCallback *callback; void *context; u64 token; };
HintRegistration hintRegistrations[8];
u32 hintRegistrationCount;
u64 hintTokens;
void HintNotify(void *p, bool canceled)
{
    auto *r = static_cast<HintRegistration *>(p);
    if (!canceled && __atomic_load_n(&r->token, __ATOMIC_ACQUIRE))
        r->callback(r->context, &localHint);
}
HRESULT RegisterHint(GdkInterface *, XTaskQueueHandle queue, void *context, HintCallback *callback,
                     XTaskQueueRegistrationToken *token)
{
    if (!callback || !token) return Trace(16, "XNetworkingRegisterConnectivityHintChanged", GDK_E_INVALIDARG);
    token->token = 0;
    const u32 i = __atomic_fetch_add(&hintRegistrationCount, 1u, __ATOMIC_ACQ_REL);
    if (i >= sizeof(hintRegistrations) / sizeof(*hintRegistrations))
        return Trace(16, "XNetworkingRegisterConnectivityHintChanged", GDK_E_OUTOFMEMORY);
    HintRegistration &r = hintRegistrations[i];
    r.callback = callback;
    r.context = context;
    const u64 id = __atomic_add_fetch(&hintTokens, 1u, __ATOMIC_ACQ_REL);
    __atomic_store_n(&r.token, id, __ATOMIC_RELEASE);
    token->token = id;
    XTaskQueueHandle process = nullptr;
    if (!queue && LocalQueueCurrent(nullptr, &process)) queue = process;
    if (!queue || LocalQueueSubmit(nullptr, queue, 1u /* XTaskQueuePort::Completion */, &r, &HintNotify) < 0)
        HintNotify(&r, false);
    if (process) LocalQueueClose(nullptr, process);
    return Trace(16, "XNetworkingRegisterConnectivityHintChanged", GDK_S_OK);
}
bool UnregisterHint(GdkInterface *, u64 token, bool)
{
    const u32 n = __atomic_load_n(&hintRegistrationCount, __ATOMIC_ACQUIRE);
    for (u32 i = 0; i < n && i < sizeof(hintRegistrations) / sizeof(*hintRegistrations); ++i) {
        u64 expected = token;
        if (token && __atomic_compare_exchange_n(&hintRegistrations[i].token, &expected, 0ull, false,
                                                 __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return true;
    }
    return true;
}
// XGameRuntimeIsFeatureAvailable: only XNetworking (10) is provided locally.
bool FeatureAvailable(GdkInterface *, u32 feature)
{
    Trace(17, "XGameRuntimeIsFeatureAvailable", feature == 10 ? GDK_S_OK : GDK_E_NOINTERFACE);
    return feature == 10;
}
// The local profile never changes (no sign-out, gamertag or privilege
// change), so a registration is accepted and never called. The player setup
// (1401A5A10) only finishes, setting the active profile and loading its
// stats (1401A6020), once this succeeds.
u64 changeTokens;
HRESULT RegisterChange(GdkInterface *, XTaskQueueHandle, void *, void *callback, XTaskQueueRegistrationToken *out)
{
    if (!out || !callback) {
        if (out) out->token = 0;
        return Trace(10, "XUserRegisterForChangeEvent", GDK_E_INVALIDARG);
    }
    out->token = __atomic_add_fetch(&changeTokens, 1u, __ATOMIC_ACQ_REL);
    return Trace(10, "XUserRegisterForChangeEvent", GDK_S_OK);
}
void UnregisterChange(GdkInterface *, u64) {}
bool StoreUser(GdkInterface *, Handle)
{
    Trace(11, "XUserIsStoreUser", GDK_S_FALSE);
    return false;
}
HRESULT Unavailable() { return GDK_E_NOINTERFACE; }
void Noop() {}
bool False() { return false; }
#define V(f) reinterpret_cast<void *>(f)
#define U V(Unavailable)
static void *const userSlots[] = {
    V(Gdk_QueryInterface), V(Gdk_AddRef), V(Gdk_Release),
    V(Duplicate), V(Close), V(Compare), V(MaxUsers), V(AddAsync), V(AddResult),
    V(LocalId), V(FindLocal), V(AccountId), V(FindAccount), V(Guest), V(State), U,
    U, U, U, V(Age), V(Privilege), U, U, V(TokenAsync), V(TokenSize), V(TokenResult),
    U, U, U, U, U, U, U, V(RegisterChange), V(UnregisterChange), U, U, U, U, U, U, U, V(StoreUser)
};
static_assert(sizeof(userSlots)/sizeof(*userSlots) == 0x150/8+1, "XUser slot count");
static void *const tagSlots[] = {V(Gdk_QueryInterface), V(Gdk_AddRef), V(Gdk_Release), V(Gamertag)};
static void *const asyncSlots[] = {
    V(Gdk_QueryInterface), V(Gdk_AddRef), V(Gdk_Release),
    V(Status), V(Size), V(Cancel), U, U, U, U, V(Noop), U,
    V(LocalQueueCreate), V(LocalQueueComposite), V(LocalQueuePort), V(LocalQueueDuplicate), V(LocalQueueDispatch),
    V(LocalQueueClose), V(LocalQueueSubmit), V(LocalQueueDelay), U, U, V(LocalQueueTerminate), U, U,
    V(LocalQueueCurrent), V(LocalQueueSetCurrent), U, U, V(Noop)
};
static_assert(sizeof(asyncSlots)/sizeof(*asyncSlots) == 0xe8/8+1, "XAsync slot count");
static void *const localNetworkSlots[] = {
    V(Gdk_QueryInterface), V(Gdk_AddRef), V(Gdk_Release),
    U, U, U, U, U, U, U, U,
    V(SecurityBegin), V(SecuritySize), V(SecurityResult), U, V(GetConnectivityHint), V(RegisterHint),
    V(UnregisterHint)
};
static_assert(sizeof(localNetworkSlots)/sizeof(*localNetworkSlots) == 0x88/8+1,
              "network interface slots");
static void *const featureSlots[] = {V(Gdk_QueryInterface), V(Gdk_AddRef), V(Gdk_Release), V(FeatureAvailable)};
#undef U
#undef V
}
GdkInterface g_iw5LocalUser = {userSlots};
GdkInterface g_iw5LocalGamertag = {tagSlots};
GdkInterface g_iw5LocalAsync = {asyncSlots};

GdkInterface g_iw5LocalNetwork = {localNetworkSlots};
GdkInterface g_iw5LocalFeatures = {featureSlots};
