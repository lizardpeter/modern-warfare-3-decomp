// enhanced/DW/local_demonware.cpp: the local DemonWare service (docs/online.md, "Local DemonWare").
//
// - Auth: the game posts {"auth_task":"44","iv_seed":"N","title_id":"2310"}. The reply issues the
//   service's own tickets ({"auth_task":45,"code":700,...}, tools/demonware/auth.py): a client ticket the game's
//   ticket decoder (1404049D0) reads (magic EFBDADDE, title 906, account, name, a fresh 24-byte session key) and a
//   128-byte server ticket the game hands back to the lobby. The service remembers which session key each server
//   ticket was issued with.
// - Lobby: TCP on a loopback port of its own. Each connection does the protocol 210 handshake
//   (tools/demonware/lobby210.py): the client's 28-byte hello, the service's challenge, the client's auth frame
//   carrying the server ticket and a proof; the proof must match the session key issued with that ticket, then
//   both sides derive the record keys (BDDATA) and exchange AES-128-CBC records with truncated HMAC-SHA1 and a
//   sequence counter per direction (tools/demonware/records210.py).
// - After the handshake the service sends the connection ID header; then each task the game sends gets a reply in
//   order, every record traced to iw5_enhanced.log. Tasks are answered as they're identified (HandleTask); the
//   rest get BD_SERVICE_NOT_AVAILABLE.
#include "enhanced/local_demonware.h"
#include "enhanced/local_identity.h"
#include "enhanced/local_json_number.h"

#include <windows.h>

WINBASEAPI HANDLE WINAPI CreateFileA(const char *name, DWORD access, DWORD share, void *security, DWORD disposition,
                                     DWORD flags, HANDLE templ);
WINBASEAPI BOOL WINAPI GetModuleHandleExA(DWORD flags, const char *name, HINSTANCE *module);
WINBASEAPI DWORD WINAPI GetModuleFileNameA(HINSTANCE module, char *path, DWORD size);
WINBASEAPI BOOL WINAPI ReadFile(HANDLE file, void *buffer, DWORD bytes, DWORD *read, void *overlapped);
WINBASEAPI DWORD WINAPI GetFileSize(HANDLE file, DWORD *high);
WINBASEAPI BOOL WINAPI CreateDirectoryA(const char *path, void *security);
WINBASEAPI BOOL WINAPI MoveFileExA(const char *from, const char *to, DWORD flags);
WINBASEAPI BOOL WINAPI DeleteFileA(const char *path);
WINBASEAPI void WINAPI InitializeCriticalSection(LPCRITICAL_SECTION section);
WINBASEAPI void *WINAPI LocalAlloc(UINT flags, size_t bytes);
WINBASEAPI void *WINAPI LocalFree(void *mem);
struct FileTime
{
	DWORD dwLowDateTime, dwHighDateTime;
};
WINBASEAPI void WINAPI GetSystemTimeAsFileTime(FileTime *time);

// Winsock (the exe's imports, plus ws2_32.def)
typedef u64 SOCKET;
struct sockaddr_in4
{
	unsigned short family;
	unsigned short port;
	u32 address;
	u8 zero[8];
};
struct WSADATA_
{
	u8 raw[408];
};
extern "C" __declspec(dllimport) int __stdcall WSAStartup(unsigned short, WSADATA_ *);
extern "C" __declspec(dllimport) SOCKET __stdcall socket(int, int, int);
extern "C" __declspec(dllimport) int __stdcall bind(SOCKET, const void *, int);
extern "C" __declspec(dllimport) int __stdcall listen(SOCKET, int);
extern "C" __declspec(dllimport) SOCKET __stdcall accept(SOCKET, void *, int *);
extern "C" __declspec(dllimport) int __stdcall recv(SOCKET, char *, int, int);
extern "C" __declspec(dllimport) int __stdcall send(SOCKET, const char *, int, int);
extern "C" __declspec(dllimport) int __stdcall closesocket(SOCKET);
extern "C" __declspec(dllimport) int __stdcall getsockname(SOCKET, void *, int *);
extern "C" __declspec(dllimport) unsigned short __stdcall htons(unsigned short);
extern "C" __declspec(dllimport) unsigned short __stdcall ntohs(unsigned short);
extern "C" __declspec(dllimport) int __stdcall WSAGetLastError();

extern "C" bool IW5_DemonWare210Verify(const unsigned char *hello, unsigned helloLength,
                                      const unsigned char *challenge, unsigned challengeLength,
                                      const unsigned char *auth, unsigned authLength,
                                      const unsigned char *sessionKey, unsigned char *reply,
                                      unsigned char *recordKeys);

namespace
{
constexpr SOCKET kInvalidSocket = ~SOCKET(0);
constexpr u32 kTitle = 0x906;
constexpr u32 kProtocol = 210;
constexpr size_t kTicketSize = 128;
constexpr size_t kAuthBody = (83 + kTicketSize * 8 + 7) / 8;  // 139
constexpr int kMaxTickets = 64;
constexpr u64 kAccount = iw5::local_identity::AccountId;  // private service account, not an Xbox identity

CRITICAL_SECTION s_lock;
bool s_started;
unsigned short s_port;
SOCKET s_listener = kInvalidSocket;
HANDLE s_log = INVALID_HANDLE_VALUE;

struct Ticket
{
	u8 server[kTicketSize];
	u8 sessionKey[24];
	bool used;
};
Ticket s_tickets[kMaxTickets];
int s_nextTicket;

// --- small helpers: no CRT here ------------------------------------------------------------------------------------

void Copy(void *d, const void *s, size_t n)
{
	u8 *a = static_cast<u8 *>(d);
	const u8 *b = static_cast<const u8 *>(s);
	while (n--)
		*a++ = *b++;
}

bool Equal(const void *x, const void *y, size_t n)
{
	const u8 *a = static_cast<const u8 *>(x), *b = static_cast<const u8 *>(y);
	u8 diff = 0;
	while (n--)
		diff |= *a++ ^ *b++;
	return !diff;
}

size_t Length(const char *s)
{
	size_t n = 0;
	while (s && s[n])
		++n;
	return n;
}

bool SameText(const char *a, const char *b)
{
	for (;; ++a, ++b)
	{
		char x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a, y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b;
		if (x != y)
			return false;
		if (!x)
			return true;
	}
}

bool EndsWith(const char *s, const char *suffix)
{
	size_t n = Length(s), m = Length(suffix);
	return n >= m && SameText(s + n - m, suffix);
}

bool StartsWithText(const char *s, const char *prefix)
{
	for (; *prefix; ++s, ++prefix)
	{
		char x = *s >= 'A' && *s <= 'Z' ? *s + 32 : *s;
		if (x != *prefix)
			return false;
	}
	return true;
}

void Put32(u8 *p, u32 v)
{
	p[0] = (u8)v, p[1] = (u8)(v >> 8), p[2] = (u8)(v >> 16), p[3] = (u8)(v >> 24);
}

void Put64(u8 *p, u64 v)
{
	Put32(p, (u32)v);
	Put32(p + 4, (u32)(v >> 32));
}

u32 UnixTime()
{
	FileTime now;
	GetSystemTimeAsFileTime(&now);
	u64 ticks = (u64)now.dwHighDateTime << 32 | now.dwLowDateTime;  // 100 ns since 1601
	return (u32)(ticks / 10000000ull - 11644473600ull);
}

u32 Get32(const u8 *p)
{
	return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24;
}

// --- the trace -------------------------------------------------------------------------------------------------------

struct Out
{
	char *p, *end;
	void Char(char c)
	{
		if (p < end)
			*p++ = c;
	}
	void Text(const char *s)
	{
		while (s && *s)
			Char(*s++);
	}
	void Unsigned(u64 v, int base, int width = 0)
	{
		char digits[24];
		int n = 0;
		do
			digits[n++] = "0123456789abcdef"[v % base];
		while ((v /= base) && n < 24);
		while (n < width)
			digits[n++] = '0';
		while (n)
			Char(digits[--n]);
	}
};

size_t ModuleDirectory(char (&path)[MAX_PATH])
{
	HINSTANCE self = nullptr;
	if (!GetModuleHandleExA(4 | 2, reinterpret_cast<const char *>(&ModuleDirectory), &self))
		return 0;
	DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
	if (n == MAX_PATH)
		return 0;
	while (n && path[n - 1] != '\\' && path[n - 1] != '/')
		--n;
	return n;
}

void OpenLog()
{
	if (s_log != INVALID_HANDLE_VALUE)
		return;
	char path[MAX_PATH];
	const size_t n = ModuleDirectory(path);
	if (!n || n + 17 > sizeof(path))
		return;
	Copy(path + n, "iw5_enhanced.log", 17);
	constexpr DWORD appendData = 4, openAlways = 4;  // FILE_APPEND_DATA, OPEN_ALWAYS
	s_log = CreateFileA(path, appendData, FILE_SHARE_READ | 2, nullptr, openAlways, 0, nullptr);
}

// --- tickets ---------------------------------------------------------------------------------------------------------

const Ticket *FindTicket(const u8 *server)
{
	for (const Ticket &t : s_tickets)
		if (t.used && Equal(t.server, server, kTicketSize))
			return &t;
	return nullptr;
}

// --- base64 and the auth JSON ----------------------------------------------------------------------------------------

size_t Base64(const u8 *in, size_t n, char *out)
{
	static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	size_t o = 0;
	for (size_t i = 0; i < n; i += 3)
	{
		u32 v = in[i] << 16 | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
		out[o++] = alphabet[v >> 18 & 63];
		out[o++] = alphabet[v >> 12 & 63];
		out[o++] = i + 1 < n ? alphabet[v >> 6 & 63] : '=';
		out[o++] = i + 2 < n ? alphabet[v & 63] : '=';
	}
	return o;
}

// The unsigned decimal value after "key": in the Store auth JSON object.
bool JsonNumber(const char *body, size_t size, const char *key, u64 *value)
{
	size_t k = Length(key);
	for (size_t i = 0; i + k + 2 < size; ++i)
	{
		if (body[i] != '"' || !Equal(body + i + 1, key, k) || body[i + 1 + k] != '"')
			continue;
		return iw5::local_json::ReadUnsignedMemberValue(body, size, i + 2 + k, value);
	}
	return false;
}

struct Writer
{
	char *p, *end;
	bool ok = true;
	void Text(const char *s, size_t n)
	{
		if ((size_t)(end - p) < n)
		{
			ok = false;
			return;
		}
		Copy(p, s, n);
		p += n;
	}
	void Text(const char *s)
	{
		Text(s, Length(s));
	}
	void Number(u64 v)
	{
		char buf[24];
		int n = 0;
		do
			buf[n++] = '0' + v % 10;
		while ((v /= 10) && n < 24);
		while (n)
			Text(&buf[--n], 1);
	}
};

// --- the lobby -------------------------------------------------------------------------------------------------------

bool ReadAll(SOCKET s, u8 *p, size_t n)
{
	while (n)
	{
		int got = recv(s, reinterpret_cast<char *>(p), (int)n, 0);
		if (got <= 0)
			return false;
		p += got;
		n -= got;
	}
	return true;
}

bool WriteAll(SOCKET s, const u8 *p, size_t n)
{
	while (n)
	{
		int sent = send(s, reinterpret_cast<const char *>(p), (int)n, 0);
		if (sent <= 0)
			return false;
		p += sent;
		n -= sent;
	}
	return true;
}

struct Records
{
	u8 receiveMac[20], sendMac[20], receiveKey[16], sendKey[16];
	u32 receiveCounter = 1, sendCounter = 1;
	u32 frameLimit;
};

// One record from the game: size, AB 85, counter, IV, AES-CBC ciphertext, 8-byte MAC.
bool ReadRecord(SOCKET s, Records &r, u8 *type, u8 *payload, size_t capacity, size_t *size)
{
	u8 head[4];
	u32 length;
	for (;;)
	{
		if (!ReadAll(s, head, sizeof(head)))
			return false;
		length = Get32(head);
		if (length)
			break;
		// An unencrypted, empty keepalive does not consume a record sequence number.
		if (!WriteAll(s, head, sizeof(head)))
			return false;
	}
	if (length < 2 + 4 + 16 + 16 + 8 || length > r.frameLimit || length > 0x10000)
	{
		LocalDemonWare::Trace("lobby: record length %u rejected", length);
		return false;
	}
	u8 *frame = static_cast<u8 *>(LocalAlloc(0x40, length + 4));
	Copy(frame, head, 4);
	bool ok = ReadAll(s, frame + 4, length);
	size_t cipher = length - 2 - 4 - 16 - 8;
	u8 mac[20];
	ok = ok && frame[4] == 0xAB && frame[5] == 0x85 && Get32(frame + 6) == r.receiveCounter && cipher % 16 == 0 &&
	     LocalCrypto::HmacSha1(r.receiveMac, 20, frame, length + 4 - 8, mac) && Equal(mac, frame + length + 4 - 8, 8);
	u8 *plain = static_cast<u8 *>(LocalAlloc(0x40, cipher ? cipher : 16));
	ok = ok && LocalCrypto::Aes128Cbc(false, r.receiveKey, frame + 10, frame + 26, cipher, plain);
	u32 messageSize = ok ? Get32(plain) : 0;
	ok = ok && cipher >= 5 && messageSize <= cipher - 5 && messageSize <= capacity;
	if (ok)
	{
		*type = plain[4];
		Copy(payload, plain + 5, messageSize);
		*size = messageSize;
		++r.receiveCounter;
	}
	else
		LocalDemonWare::Trace("lobby: invalid record (counter %u)", r.receiveCounter);
	LocalFree(plain);
	LocalFree(frame);
	return ok;
}

bool WriteRecord(SOCKET s, Records &r, u8 type, const u8 *payload, size_t size)
{
	size_t plainSize = (size + 5 + 15) / 16 * 16;
	size_t wire = 2 + 4 + 16 + plainSize + 8;
	if (wire > r.frameLimit)
		return false;
	u8 *frame = static_cast<u8 *>(LocalAlloc(0x40, wire + 4));
	u8 *plain = static_cast<u8 *>(LocalAlloc(0x40, plainSize));
	Put32(plain, (u32)size);
	plain[4] = type;
	Copy(plain + 5, payload, size);
	Put32(frame, (u32)wire);
	frame[4] = 0xAB;
	frame[5] = 0x85;
	Put32(frame + 6, r.sendCounter);
	bool ok = LocalCrypto::Random(frame + 10, 16) &&
	          LocalCrypto::Aes128Cbc(true, r.sendKey, frame + 10, plain, plainSize, frame + 26);
	u8 mac[20];
	ok = ok && LocalCrypto::HmacSha1(r.sendMac, 20, frame, wire + 4 - 8, mac);
	if (ok)
	{
		Copy(frame + wire + 4 - 8, mac, 8);
		ok = WriteAll(s, frame, wire + 4);
		++r.sendCounter;
	}
	LocalFree(plain);
	LocalFree(frame);
	return ok;
}

void TraceBytes(const char *what, const u8 *p, size_t n)
{
	char hex[2 * 96 + 1];
	size_t shown = n < 96 ? n : 96;
	for (size_t i = 0; i < shown; ++i)
	{
		hex[2 * i] = "0123456789abcdef"[p[i] >> 4];
		hex[2 * i + 1] = "0123456789abcdef"[p[i] & 15];
	}
	hex[2 * shown] = 0;
	LocalDemonWare::Trace("%s (%u bytes): %s%s", what, (u32)n, hex, n > shown ? "..." : "");
}

// --- tasks -----------------------------------------------------------------------------------------------------------
//
// Each handler writes its results (count, count, then each result, typed) and returns the error code; services
// the game hasn't been seen to need answer BD_SERVICE_NOT_AVAILABLE, as an unavailable DemonWare service does.

constexpr u32 kServiceNotAvailable = 108;
constexpr u32 kHandleTaskFailed = 4;
constexpr u32 kNoFile = 1000;
constexpr size_t kMaxFileSize = 0xF000;

void Results(u8 *&p, u32 count)
{
	p[0] = 8;
	Put32(p + 1, count);
	p[5] = 8;
	Put32(p + 6, count);
	p += count ? 10 : 5;
}

bool PublisherName(const char *name)
{
	const size_t size = Length(name);
	if (name[0] == '.' || name[size - 1] == '.')
		return false;
	for (const char *c = name; *c; ++c)
		if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
		      *c == '_' || *c == '-' || *c == '.'))
			return false;
	// Reject Win32 devices even when they have extensions.
	static const char *const devices[] = {"con", "prn", "aux", "nul", "com", "lpt"};
	for (const char *device : devices)
	{
		if (!StartsWithText(name, device))
			continue;
		const bool numbered = device[2] == 'm' || device[2] == 't';
		if (!name[3] || name[3] == '.' ||
		    (numbered && name[3] >= '0' && name[3] <= '9' && (!name[4] || name[4] == '.')))
			return false;
	}
	return true;
}

bool LocalFileOwner(const u8 *owner, size_t size)
{
	if (size < 9 || owner[0] != 10)
		return false;
	const u64 id = Get32(owner + 1) | (u64(Get32(owner + 5)) << 32);
	return id == 0 || id == kAccount;  // The Store client requests its own file with owner zero.
}

u32 ReadFileResult(const char *path, u8 *out, size_t capacity, size_t *size)
{
	constexpr DWORD shareDelete = 4;
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | shareDelete, nullptr, OPEN_EXISTING, 0, nullptr);
	if (file == INVALID_HANDLE_VALUE)
	{
		const DWORD error = GetLastError();
		return error == 2 || error == 3 ? kNoFile : kServiceNotAvailable;
	}
	DWORD high = 0;
	const DWORD length = GetFileSize(file, &high);
	DWORD read = 0;
	const bool ok = !high && length <= kMaxFileSize && capacity >= 16 + size_t(length) &&
	                (!length || (ReadFile(file, out + 16, length, &read, nullptr) && read == length));
	CloseHandle(file);
	if (!ok)
		return kServiceNotAvailable;
	Results(out, 1);
	out[0] = 19;
	out[1] = 8;
	Put32(out + 2, length);
	*size = 16 + length;
	return 0;
}

bool WriteProfileFile(const char *path, size_t pathLength, const u8 *data, DWORD size)
{
	char temporary[MAX_PATH];
	Copy(temporary, path, pathLength);
	Copy(temporary + pathLength, ".tmp", 5);
	EnterCriticalSection(&s_lock);
	HANDLE file = CreateFileA(temporary, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
	bool ok = false;
	if (file != INVALID_HANDLE_VALUE)
	{
		DWORD written = 0;
		const bool saved = !size || (WriteFile(file, data, size, &written, nullptr) && written == size);
		CloseHandle(file);
		ok = saved && MoveFileExA(temporary, path, 1 | 8);  // Replace existing and write through.
		if (!ok)
			DeleteFileA(temporary);
	}
	LeaveCriticalSection(&s_lock);
	return ok;
}

// Publisher files the game can't go online without, served when publisher\ next to the game has no file of that
// name (a file there always wins):
// - social_TU21.cfg (LiveStorage_ReadSocialConfigFile, 1402786A0): the social configuration. Until it has been read
//   SocialConfig_Ok (1402C6AB0) is false, Live_SyncOnlineDataFlags (140220CD0) reports 0x100 and the online menu's
//   "Fetching Online Profile" wait ends after 60 s in EXE_ERR_ONLINE_DATA. Empty: no Facebook app, no overrides
//   (its parser, 1402C6AC0, reads app_id, permissions and dvar lines, all optional).
// - playlists_tu21.aggr (140278260): u16 1 (zlib), u16 offset of the stream, u16 its size, then the playlist script
//   deflated; until it has been read the playlists flag (140274C90) stays clear (0x4). The script (parser 1402DD810)
//   defines gametypes ("gametype <id>", its "script" and "name"), then playlists ("playlist <1..40>", a "name", and
//   entries "<map>,<gametype id>,<weight>", comma-separated, no spaces: the parser reads an entry as one line split
//   at commas); a file without a playlist entry is an error the game stops on. The local one: Team Deathmatch and
//   Free-for-all on the 16 launch maps.
constexpr char kPlaylistScript[] =
	"version 1\n"
	"gametype tdm\nscript war\nname english \"Team Deathmatch\"\nteambased\n"
	"gametype dm\nscript dm\nname english \"Free-for-all\"\n"
	"playlist 1\nname english \"Team Deathmatch\"\n"
	"mp_alpha,tdm,1\nmp_bootleg,tdm,1\nmp_bravo,tdm,1\nmp_carbon,tdm,1\nmp_dome,tdm,1\nmp_exchange,tdm,1\n"
	"mp_hardhat,tdm,1\nmp_interchange,tdm,1\nmp_lambeth,tdm,1\nmp_mogadishu,tdm,1\nmp_paris,tdm,1\n"
	"mp_plaza2,tdm,1\nmp_radar,tdm,1\nmp_seatown,tdm,1\nmp_underground,tdm,1\nmp_village,tdm,1\n"
	"playlist 2\nname english \"Free-for-all\"\n"
	"mp_alpha,dm,1\nmp_bootleg,dm,1\nmp_bravo,dm,1\nmp_carbon,dm,1\nmp_dome,dm,1\nmp_exchange,dm,1\n"
	"mp_hardhat,dm,1\nmp_interchange,dm,1\nmp_lambeth,dm,1\nmp_mogadishu,dm,1\nmp_paris,dm,1\n"
	"mp_plaza2,dm,1\nmp_radar,dm,1\nmp_seatown,dm,1\nmp_underground,dm,1\nmp_village,dm,1\n";

// The aggregate: the script in one stored (uncompressed) deflate block, which the game's zlib inflates as any other.
size_t BuildPlaylists(u8 *out, size_t capacity)
{
	constexpr u32 text = sizeof(kPlaylistScript) - 1;
	constexpr u32 stream = 2 + 5 + text + 4;
	static_assert(text < 0x10000 && stream < 0x10000, "one stored block");
	if (capacity < 6 + stream)
		return 0;
	u8 *p = out;
	*p++ = 1, *p++ = 0, *p++ = 6, *p++ = 0, *p++ = u8(stream), *p++ = u8(stream >> 8);
	*p++ = 0x78, *p++ = 0x01;                                        // zlib: deflate, 32K window, no dictionary
	*p++ = 0x01;                                                     // final block, stored
	*p++ = u8(text), *p++ = u8(text >> 8), *p++ = u8(~text), *p++ = u8(~text >> 8);
	Copy(p, kPlaylistScript, text);
	u32 a = 1, b = 0;
	for (u32 i = 0; i < text; ++i)
		a = (a + u8(kPlaylistScript[i])) % 65521, b = (b + a) % 65521;
	p += text;
	const u32 adler = (b << 16) | a;
	*p++ = u8(adler >> 24), *p++ = u8(adler >> 16), *p++ = u8(adler >> 8), *p++ = u8(adler);
	return size_t(p - out);
}

u32 PublisherDefaultResult(const char *name, u8 *out, size_t capacity, size_t *size)
{
	const bool social = SameText(name, "social_TU21.cfg"), playlists = SameText(name, "playlists_tu21.aggr");
	if (!social && !playlists)
		return kNoFile;
	if (capacity < 16)
		return kServiceNotAvailable;
	Results(out, 1);
	const size_t length = playlists ? BuildPlaylists(out + 6, capacity - 16) : 0;
	if (playlists && !length)
		return kServiceNotAvailable;
	out[0] = 19;
	out[1] = 8;
	Put32(out + 2, (u32)length);
	*size = 16 + length;
	return 0;
}

u32 StorageTask(u8 task, const u8 *input, size_t inputSize, u8 *out, size_t capacity, size_t *size)
{
	if (inputSize < 3 || input[0] != 16)
		return kHandleTaskFailed;
	size_t nameSize = 0;
	while (nameSize + 1 < inputSize && nameSize < 128 && input[nameSize + 1])
		++nameSize;
	if (!nameSize || nameSize == 128 || nameSize + 1 == inputSize)
		return kHandleTaskFailed;
	const char *name = reinterpret_cast<const char *>(input + 1);
	const u8 *body = input + nameSize + 2;
	const size_t bodySize = inputSize - nameSize - 2;

	char path[MAX_PATH];
	const size_t base = ModuleDirectory(path);
	if (!base)
		return kServiceNotAvailable;
	if (task == 7) // bdStorage::getPublisherFile (1403F7F50)
	{
		static constexpr char folder[] = "publisher\\";
		if (!PublisherName(name) || base + sizeof(folder) + nameSize > sizeof(path))
			return kNoFile;
		Copy(path + base, folder, sizeof(folder) - 1);
		Copy(path + base + sizeof(folder) - 1, name, nameSize + 1);
		const u32 status = ReadFileResult(path, out, capacity, size);
		return status == kNoFile ? PublisherDefaultResult(name, out, capacity, size) : status;
	}
	static constexpr char profileFolder[] = "players2";
	static constexpr char storageFolder[] = "\\demonware";
	const size_t filename = base + sizeof(profileFolder) + sizeof(storageFolder) - 1;
	if (filename + 40 + sizeof(".tmp") > sizeof(path))
		return kServiceNotAvailable;
	if (task == 3 && !LocalFileOwner(body, bodySize))
		return kNoFile;

	// Encode the profile's filename as a fixed-length key, including all original bytes.
	u8 hash[20];
	if (!LocalCrypto::Sha1(input + 1, nameSize, hash))
		return kServiceNotAvailable;
	Copy(path + base, profileFolder, sizeof(profileFolder));
	if (task == 1)
		CreateDirectoryA(path, nullptr);
	Copy(path + base + sizeof(profileFolder) - 1, storageFolder, sizeof(storageFolder));
	if (task == 1)
		CreateDirectoryA(path, nullptr);
	path[filename - 1] = '\\';
	static constexpr char hex[] = "0123456789abcdef";
	for (size_t i = 0; i < sizeof(hash); ++i)
	{
		path[filename + 2 * i] = hex[hash[i] >> 4];
		path[filename + 2 * i + 1] = hex[hash[i] & 15];
	}
	const size_t pathLength = filename + 2 * sizeof(hash);
	path[pathLength] = '\0';
	if (task == 3) // bdStorage::getFile (1403F7D70)
		return ReadFileResult(path, out, capacity, size);
	// bdStorage::uploadFile (1403F8890): visibility, blob, optional owner, trailing padding.
	if (bodySize < 8 || body[0] != 1 || body[1] > 1 || body[2] != 19 || body[3] != 8)
		return kHandleTaskFailed;
	const DWORD length = Get32(body + 4);
	if (length > kMaxFileSize || length > bodySize - 8 ||
	    (bodySize - 8 - length >= 9 && !LocalFileOwner(body + 8 + length, bodySize - 8 - length)))
		return kHandleTaskFailed;
	if (!WriteProfileFile(path, pathLength, body + 8, length))
		return kServiceNotAvailable;
	Results(out, 0);
	*size = 5;
	return 0;
}

u32 HandleTask(u8 service, u8 task, const u8 *input, size_t inputSize, u8 *out, size_t capacity, size_t *size)
{
	u8 *p = out;
	*size = 0;
	if (service == 0x0C && task == 6)  // bdTitleUtilities::getServerTime: one typed uint32, the Unix time
	{
		Results(p, 1);
		p[0] = 8;
		Put32(p + 1, UnixTime());
		p += 5;
	}
	else if (service == 0x1B && task == 2)
	{
		// bdDMLInfo::deserialize (1403F6980): four typed strings and two float32s.
		static constexpr u8 location[] = {16, 'Z', 'Z', 0, 16, 'L', 'o', 'c', 'a', 'l', 0,
		                                  16, 'L', 'o', 'c', 'a', 'l', 0, 16, 'L', 'o', 'c', 'a', 'l', 0,
		                                  13, 0, 0, 0, 0, 13, 0, 0, 0, 0};
		Results(p, 1);
		Copy(p, location, sizeof(location));
		p += sizeof(location);
	}
	else if (service == 6 && task == 1)
	{
		// bdMessaging::getMailHeaders (1403F58D0): start, limit, and a boolean.
		if (inputSize < 12 || input[0] != 8 || input[5] != 8 || input[10] != 1 || input[11] > 1)
			return kHandleTaskFailed;
		Results(p, 0);  // The local account has an empty inbox.
	}
	else if (service == 0x0A && (task == 1 || task == 3 || task == 7))
		return StorageTask(task, input, inputSize, out, capacity, size);
	else
		return kServiceNotAvailable;
	*size = p - out;
	return 0;
}

// The protocol 210 handshake, then records until the game hangs up.
void Session(SOCKET s, u64 connectionId)
{
	u8 hello[28];
	if (!ReadAll(s, hello, sizeof(hello)) || Get32(hello) != 200 || Get32(hello + 4) != 200 ||
	    Get32(hello + 8) != kProtocol || Get32(hello + 12) != kProtocol)
	{
		LocalDemonWare::Trace("lobby: not a protocol 210 hello");
		return;
	}
	Records r;
	r.frameLimit = Get32(hello + 16);
	if (r.frameLimit < 2 + kAuthBody + 8 || r.frameLimit > 65535)
	{
		LocalDemonWare::Trace("lobby: frame limit %u rejected", r.frameLimit);
		return;
	}
	// Challenge: 16 00 00 00 AB 81, protocol, connection id, nonce.
	u8 challenge[26];
	Put32(challenge, 22);
	challenge[4] = 0xAB;
	challenge[5] = 0x81;
	Put32(challenge + 6, kProtocol);
	Put64(challenge + 10, connectionId);
	if (!LocalCrypto::Random(challenge + 18, 8) || !WriteAll(s, challenge, sizeof(challenge)))
		return;
	// Client auth: size, AB 82, the 139-byte bit-packed body (header, title, IV seed, ticket), 8-byte proof.
	u8 auth[4 + 2 + kAuthBody + 8];
	if (!ReadAll(s, auth, sizeof(auth)) || Get32(auth) != sizeof(auth) - 4 || auth[4] != 0xAB || auth[5] != 0x82)
	{
		LocalDemonWare::Trace("lobby: not a client auth frame");
		return;
	}
	const u8 *body = auth + 6;
	auto bits = [&](u32 at, u32 count) {
		u64 v = 0;
		for (u32 i = 0; i < count; ++i)
			v |= (u64)(body[(at + i) / 8] >> ((at + i) % 8) & 1) << i;
		return v;
	};
	u8 ticket[kTicketSize];
	for (u32 i = 0; i < kTicketSize; ++i)
		ticket[i] = (u8)bits(83 + 8 * i, 8);
	if (bits(0, 9) != 0x107 || bits(9, 5) != 8 || bits(46, 5) != 8 || bits(14, 32) != kTitle)
	{
		LocalDemonWare::Trace("lobby: client auth header rejected");
		return;
	}
	EnterCriticalSection(&s_lock);
	const Ticket *issued = FindTicket(ticket);
	u8 sessionKey[24];
	if (issued)
		Copy(sessionKey, issued->sessionKey, 24);
	LeaveCriticalSection(&s_lock);
	if (!issued)
	{
		LocalDemonWare::Trace("lobby: ticket not issued by this service");
		return;
	}
	// The proof check and the record keys: IW5_DemonWare210Verify (lobby210.cpp), checked against the pinned
	// Store-client vectors (tests/enhanced/test_demonware210.py).
	u8 done[14], material[72];
	if (!IW5_DemonWare210Verify(hello, sizeof(hello), challenge, sizeof(challenge), auth, sizeof(auth), sessionKey,
	                            done, material))
	{
		LocalDemonWare::Trace("lobby: client proof doesn't match the ticket's session key");
		return;
	}
	if (!WriteAll(s, done, sizeof(done)))
		return;
	Copy(r.receiveMac, material, 20);
	Copy(r.sendMac, material + 20, 20);
	Copy(r.receiveKey, material + 40, 16);
	Copy(r.sendKey, material + 56, 16);
	LocalDemonWare::Trace("lobby: connection %u authenticated (frame limit %u)", (u32)connectionId, r.frameLimit);

	// The connection ID header (type 4: a typed uint64), which the task manager needs before it sends tasks
	// (bdLobbyService::pump, 1403F5370).
	u8 id[9] = {10};
	Put64(id + 1, connectionId);
	if (!WriteRecord(s, r, 4, id, sizeof(id)))
		return;

	u8 *payload = static_cast<u8 *>(LocalAlloc(0x40, 0x10000));
	u8 *reply = static_cast<u8 *>(LocalAlloc(0x40, 0x10000));
	u64 transaction = 0;
	for (;;)
	{
		u8 type = 0;
		size_t size = 0;
		if (!ReadRecord(s, r, &type, payload, 0x10000, &size))
			break;
		char what[32] = "lobby: message type ";
		Out o = {what + 20, what + sizeof(what) - 1};
		o.Unsigned(type, 16, 2);
		*o.p = 0;
		if (type == 0x86 && size && payload[0] == 0x0A)
		{
			// the task and the file name; an upload's contents (the player's data) aren't traced
			char name[129] = "?";
			if (size > 4 && payload[3] == 16)
			{
				size_t n = 0;
				while (n < 128 && 4 + n < size && payload[4 + n])
				{
					const u8 c = payload[4 + n];
					name[n++] = c >= 32 && c < 127 ? (char)c : '?';
				}
				name[n] = 0;
			}
			LocalDemonWare::Trace("%s (storage task %u, %u bytes, file %s)", what, size > 2 ? payload[2] : 0u,
			                      (u32)size, name);
			if (size > 2 && payload[2] != 1)
				TraceBytes("lobby: storage request", payload, size);
		}
		else
			TraceBytes(what, payload, size);
		if (type != 0x86 || size < 2)
			continue;
		// The bandwidth probe sends raw IDs and still occupies a slot in the task FIFO.
		const bool bandwidthProbe = payload[0] == 0x12 && payload[1] == 1;
		if (!bandwidthProbe && (size < 3 || payload[1] != 3))
			continue;
		const size_t argumentOffset = bandwidthProbe ? 2 : 3;
		const u8 service = payload[0], task = payload[argumentOffset - 1];
		size_t replySize = 0;
		const size_t maxMessage = (r.frameLimit - 30) / 16 * 16 - 5;
		u32 status = HandleTask(service, task, payload + argumentOffset, size - argumentOffset, reply + 16,
		                        maxMessage - 16, &replySize);
		// The reply (type 1, bdRemoteTask::handleTaskReply 1403F18E0): typed transaction ID, typed error, and on
		// success the typed task id and the task's results (written by HandleTask after the header).
		u8 header[16];
		header[0] = 10;
		Put64(header + 1, ++transaction);
		header[9] = 8;
		Put32(header + 10, status);
		size_t headerSize = 14;
		if (status == 0)
		{
			header[14] = 3;
			header[15] = task;
			headerSize = 16;
		}
		u8 *out = reply + 16 - headerSize;
		Copy(out, header, headerSize);
		LocalDemonWare::Trace("lobby: service %x task %u: status %u, %u bytes of results", service, task, status,
		                      (u32)replySize);
		if (!WriteRecord(s, r, 1, out, headerSize + (status == 0 ? replySize : 0)))
			break;
	}
	LocalFree(reply);
	LocalFree(payload);
	LocalDemonWare::Trace("lobby: connection %u closed", (u32)connectionId);
}

struct SessionArgs
{
	SOCKET socket;
	u64 id;
};

DWORD WINAPI SessionThread(void *p)
{
	SessionArgs args = *static_cast<SessionArgs *>(p);
	LocalFree(p);
	Session(args.socket, args.id);
	closesocket(args.socket);
	return 0;
}

DWORD WINAPI AcceptThread(void *)
{
	for (u64 id = 1;; ++id)
	{
		SOCKET client = accept(s_listener, nullptr, nullptr);
		if (client == kInvalidSocket)
		{
			LocalDemonWare::Trace("lobby: accept failed (%u)", (u32)WSAGetLastError());
			Sleep(100);
			continue;
		}
		SessionArgs *args = static_cast<SessionArgs *>(LocalAlloc(0x40, sizeof(SessionArgs)));
		args->socket = client;
		args->id = id;
		CloseHandle(CreateThread(nullptr, 0, SessionThread, args, 0, nullptr));
	}
}
}  // namespace

namespace LocalDemonWare
{
void Trace(const char *format, ...)
{
	char line[512];
	Out o = {line, line + sizeof(line) - 2};
	o.Text("dw: ");
	__builtin_va_list args;
	__builtin_va_start(args, format);
	for (const char *f = format; *f; ++f)
	{
		if (*f != '%')
		{
			o.Char(*f);
			continue;
		}
		switch (*++f)
		{
		case 's':
			o.Text(__builtin_va_arg(args, const char *));
			break;
		case 'u':
			o.Unsigned(__builtin_va_arg(args, u32), 10);
			break;
		case 'x':
			o.Unsigned(__builtin_va_arg(args, u32), 16);
			break;
		case '%':
			o.Char('%');
			break;
		default:
			o.Char('?');
			break;
		}
	}
	__builtin_va_end(args);
	o.Char('\r');
	o.Char('\n');
	OpenLog();
	DWORD written = 0;
	if (s_log != INVALID_HANDLE_VALUE)
		WriteFile(s_log, line, (DWORD)(o.p - line), &written, nullptr);
}

bool IsServiceHost(const char *name)
{
	if (!name)
		return false;
	// auth, the lobby (lsg.<title>), and bdNet's NAT traversal hosts: mw3-stun.{us,eu} (the game's,
	// 140257AB0) and stun.{us,eu,jp,au} (bdNetStartParams' defaults)
	return SameText(name, "auth3.prod.demonware.net") ||
	       (StartsWithText(name, "lsg.") && EndsWith(name, ".prod.demonware.net")) ||
	       SameText(name, "mw3-stun.us.demonware.net") || SameText(name, "mw3-stun.eu.demonware.net") ||
	       SameText(name, "stun.us.demonware.net") || SameText(name, "stun.eu.demonware.net") ||
	       SameText(name, "stun.jp.demonware.net") || SameText(name, "stun.au.demonware.net");
}

bool Start()
{
	static long once;
	if (__atomic_exchange_n(&once, 1, __ATOMIC_ACQ_REL))
	{
		while (!__atomic_load_n(&s_started, __ATOMIC_ACQUIRE) && __atomic_load_n(&once, __ATOMIC_ACQUIRE) == 1)
			Sleep(1);
		return s_port != 0;
	}
	InitializeCriticalSection(&s_lock);
	WSADATA_ data;
	WSAStartup(0x0202, &data);
	s_listener = socket(2, 1, 6);  // AF_INET, SOCK_STREAM, IPPROTO_TCP
	sockaddr_in4 at = {};
	at.family = 2;
	at.address = kLoopback;  // loopback only: nothing outside this PC can connect
	int size = sizeof(at);
	if (s_listener == kInvalidSocket || bind(s_listener, &at, sizeof(at)) != 0 || listen(s_listener, 8) != 0 ||
	    getsockname(s_listener, &at, &size) != 0)
	{
		Trace("could not open the lobby socket (%u)", (u32)WSAGetLastError());
		if (s_listener != kInvalidSocket)
			closesocket(s_listener);
		__atomic_store_n(&s_started, true, __ATOMIC_RELEASE);
		return false;
	}
	s_port = ntohs(at.port);
	CloseHandle(CreateThread(nullptr, 0, AcceptThread, nullptr, 0, nullptr));
	Trace("local DemonWare: lobby on 127.0.0.1:%u", s_port);
	StartDiscovery();
	__atomic_store_n(&s_started, true, __ATOMIC_RELEASE);
	return true;
}

unsigned short LobbyPort()
{
	return s_port;
}

u32 Authorize(const char *body, size_t size, const char *authorization, char *reply, size_t capacity,
              size_t *replySize)
{
	*replySize = 0;
	u64 task = 0, seed = 0, title = 0;
	const bool taskOk = JsonNumber(body, size, "auth_task", &task);
	const bool seedOk = JsonNumber(body, size, "iv_seed", &seed) && seed <= 0xffffffffu;
	const bool titleOk = JsonNumber(body, size, "title_id", &title);
	if (!taskOk || !seedOk || !titleOk || task != 44 || title != kTitle)
	{
		// Only report validation categories; never dump request bodies or credentials.
		Trace("auth: request rejected (task_field=%u seed_field=%u title_field=%u task_match=%u title_match=%u)",
		      (u32)taskOk, (u32)seedOk, (u32)titleOk, (u32)(taskOk && task == 44),
		      (u32)(titleOk && title == kTitle));
		return 400;
	}
	(void)authorization;  // the local player's token (enhanced/gdk/gdk_user.cpp); one player, nothing to check
	Start();
	EnterCriticalSection(&s_lock);
	Ticket &t = s_tickets[s_nextTicket++ % kMaxTickets];
	bool ok = LocalCrypto::Random(t.server, kTicketSize) && LocalCrypto::Random(t.sessionKey, 24);
	t.used = ok;
	u8 sessionKey[24], server[kTicketSize];
	Copy(sessionKey, t.sessionKey, 24);
	Copy(server, t.server, kTicketSize);
	LeaveCriticalSection(&s_lock);
	if (!ok)
		return 500;
	// The client ticket (1404049D0): magic, 0, title, 0, 0, 0, account, name[64], session key[24], padding[7].
	u8 client[128] = {};
	Put32(client, 0xEFBDADDE);
	Put32(client + 5, kTitle);
	Put64(client + 25, kAccount);
	const char *name = "Unknown Soldier";
	Copy(client + 33, name, Length(name));
	Copy(client + 97, sessionKey, 24);
	char clientText[176], serverText[176];
	size_t clientSize = Base64(client, sizeof(client), clientText);
	size_t serverSize = Base64(server, sizeof(server), serverText);
	Writer w = {reply, reply + capacity};
	w.Text("{\"auth_task\":45,\"code\":700,\"iv_seed\":");
	w.Number(seed);
	w.Text(",\"client_ticket\":\"");
	w.Text(clientText, clientSize);
	w.Text("\",\"server_ticket\":\"");
	w.Text(serverText, serverSize);
	w.Text("\",\"extra_data\":\"{\\\"sbx\\\":\\\"RETAIL\\\",\\\"dpi\\\":\\\"MW3\\\"}\"}");
	if (!w.ok)
		return 500;
	*replySize = w.p - reply;
	Trace("auth: tickets issued (iv seed %u)", (u32)seed);
	return 200;
}
}  // namespace LocalDemonWare
