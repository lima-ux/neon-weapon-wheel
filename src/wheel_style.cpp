// Neon Weapon Wheel (VISE plugin): gives the game's own quick-select wheel a cleaner look. Everything the
// wheel does stays the game's own; only how it looks changes. The plugin ships no game file: it edits the player's
// own copies, from their own game, as the game runs.
//
// Two parts (the edits themselves are in wheel_core.hpp):
//  1. Layout: the wheel's UI layout (MV_HudQuickSelect, an RBF0 binary XML file in ui_content.rpf) reaches the game's
//     UI parser as a memory file ("memory:$<ptr>,<size>,<owner>:<name>", fiDeviceMemory::Open 0x028C7780). The first
//     time the game opens it, we copy the game's file, apply our edits and from then on hand the parser our copy.
//  2. Tile colours: the tile styles live in the style catalog (platform:/data/ui/styles_catalog.zmt), which vise-vfs
//     replaces from mods\platform\data\ui\styles_catalog.zmt. At start-up we build that file from the player's own
//     data.rpf plus our patch table (catalog_patch.h), checking the game's file and the result by SHA-256. vise-vfs
//     looks for files when it loads, so this plugin's file name must sort before "vise-vfs.asi"; if vise-vfs was
//     already loaded, the new file takes effect at the next start.
//
// If anything is not exactly the build 1.0.2.1 file this plugin knows, it leaves the game's own look alone.
#include <vise.h>

#include "wheel_core.hpp"

#include <shellapi.h>
#include <share.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

namespace {

constexpr char kVersion[] = "1.1.0";

const vise_host_api_v1* g_host = nullptr;
std::mutex* g_mu = nullptr; // leaked on purpose: a detour may run after shutdown
FILE* g_file = nullptr;
ULONGLONG g_t0 = 0;

// our edited layout, made from the game's on first open; kept for the life of the process (the game reads it in place)
std::vector<uint8_t>* g_layout = nullptr;
bool g_layout_tried = false;
bool g_ring = true; // NeonWeaponWheel.ini [Wheel] style: ring (default) or cards
volatile LONG g_swaps = 0;

using MemOpenFn = int64_t (*)(void*, const char*, bool);
MemOpenFn g_mem_open = nullptr;
constexpr uint32_t kMemOpenRva = 0x028C7780u;
const uint8_t kMemOpenBytes[] = {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x20};

void logf(const char* fmt, ...)
{
    if (!g_mu || !g_file)
        return;
    char line[600];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    std::lock_guard<std::mutex> lock(*g_mu);
    std::fprintf(g_file, "%8.2f %s\n", (GetTickCount64() - g_t0) / 1000.0, line);
    std::fflush(g_file);
}

void host_log(vise_log_level_t level, const char* fmt, ...)
{
    char line[600];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    logf("%s", line);
    if (g_host && g_host->log) {
        std::string s = std::string("Neon Weapon Wheel: ") + line;
        g_host->log(g_host->ctx, level, vise_str_view_t{s.c_str(), s.size()});
    }
}

// "memory:$[0x]<hex ptr>,<size>,<owner>:<name>" -> ptr, size and the name after the colon
bool parse_memory_name(const char* name, uintptr_t* ptr, uint32_t* size, const char** tail)
{
    __try {
        if (std::strncmp(name, "memory:$", 8) != 0)
            return false;
        const char* s = name + 8;
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
            s += 2;
        char* end = nullptr;
        *ptr = static_cast<uintptr_t>(std::strtoull(s, &end, 16));
        if (!end || *end != ',')
            return false;
        *size = static_cast<uint32_t>(std::strtoul(end + 1, &end, 10));
        const char* colon = std::strchr(end, ':');
        *tail = colon ? colon + 1 : "";
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool copy_guarded(void* dst, uintptr_t src, size_t n)
{
    __try {
        std::memcpy(dst, reinterpret_cast<const void*>(src), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Our layout for this game file, made on first use; nullptr if it is not the wheel or cannot be edited.
const std::vector<uint8_t>* layout_for(uintptr_t ptr, uint32_t size)
{
    if (size != wheel::kWheelLayoutSize)
        return nullptr;
    std::lock_guard<std::mutex> lock(*g_mu);
    if (g_layout_tried)
        return g_layout;
    g_layout_tried = true;
    std::vector<uint8_t> game(size);
    if (!copy_guarded(game.data(), ptr, size) || std::memcmp(game.data(), "RBF0", 4) != 0)
        return nullptr;
    auto* ours = new std::vector<uint8_t>();
    wheel::EditCounts c;
    std::string ring_err;
    const std::string err = wheel::edit_layout(game.data(), game.size(), *ours, &c, g_ring, &ring_err);
    if (!ring_err.empty() && g_file) {
        std::fprintf(g_file, "%8.2f ring style left out (%s): the cards are used\n", (GetTickCount64() - g_t0) / 1000.0, ring_err.c_str());
        std::fflush(g_file);
    }
    if (!err.empty()) {
        delete ours;
        // logf takes g_mu: write directly
        if (g_file) {
            std::fprintf(g_file, "%8.2f wheel layout left as the game has it: %s\n", (GetTickCount64() - g_t0) / 1000.0, err.c_str());
            std::fflush(g_file);
        }
        return nullptr;
    }
    g_layout = ours;
    if (g_file) {
        std::fprintf(g_file, "%8.2f wheel layout edited: %u -> %zu bytes\n", (GetTickCount64() - g_t0) / 1000.0, size, ours->size());
        std::fflush(g_file);
    }
    return g_layout;
}

int64_t mem_open_detour(void* self, const char* name, bool read_only)
{
    uintptr_t ptr = 0;
    uint32_t size = 0;
    const char* tail = nullptr;
    if (read_only && name && g_mu && parse_memory_name(name, &ptr, &size, &tail)) {
        if (const std::vector<uint8_t>* l = layout_for(ptr, size)) {
            // same file name, our bytes; owner 0: the memory device never frees our buffer
            char swapped[512];
            std::snprintf(swapped, sizeof swapped, "memory:$0x%llX,%zu,0:%.200s",
                          static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(l->data())), l->size(), tail);
            const int64_t r = g_mem_open(self, swapped, read_only);
            const LONG n = InterlockedIncrement(&g_swaps);
            if (n <= 4)
                logf("game opened the wheel layout; gave it ours -> %s [%ld]", r < 0 ? "refused" : "ok", n);
            if (r >= 0)
                return r;
        }
    }
    return g_mem_open(self, name, read_only);
}

// ---------------------------------------------------------------- the style catalog
bool read_file(const std::wstring& path, std::vector<uint8_t>& out, uint64_t offset = 0, size_t len = 0)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER sz{};
    GetFileSizeEx(h, &sz);
    if (!len) {
        if (sz.QuadPart > 64ll * 1024 * 1024) {
            CloseHandle(h);
            return false;
        }
        len = size_t(sz.QuadPart);
    }
    bool ok = uint64_t(sz.QuadPart) >= offset + len;
    LARGE_INTEGER at;
    at.QuadPart = int64_t(offset);
    out.resize(len);
    DWORD got = 0;
    ok = ok && SetFilePointerEx(h, at, nullptr, FILE_BEGIN) && ReadFile(h, out.data(), DWORD(len), &got, nullptr) && got == len;
    CloseHandle(h);
    return ok;
}

bool exists(const std::wstring& p)
{
    return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring dir_of(const std::wstring& p)
{
    const size_t s = p.find_last_of(L"\\/");
    return s == std::wstring::npos ? std::wstring() : p.substr(0, s);
}

// The game's folder (with data.rpf): from the mapped game image, Vodka's LARP_GAME_DIR, or the command line.
std::wstring find_game_dir(uint64_t base)
{
    std::vector<std::wstring> tries;
    wchar_t buf[MAX_PATH * 2] = {};
    if (GetModuleFileNameW(reinterpret_cast<HMODULE>(base), buf, MAX_PATH * 2))
        tries.push_back(dir_of(buf));
    if (GetEnvironmentVariableW(L"LARP_GAME_DIR", buf, MAX_PATH * 2))
        tries.push_back(buf);
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i < argc; i++) {
            const std::wstring a = argv[i];
            tries.push_back(a);
            tries.push_back(dir_of(a));
        }
        LocalFree(argv);
    }
    for (const std::wstring& d : tries)
        if (!d.empty() && exists(d + L"\\data.rpf"))
            return d;
    return L"";
}

bool write_file(const std::wstring& path, const std::vector<uint8_t>& data)
{
    std::wstring d = dir_of(path);
    for (size_t at = 3; at <= d.size(); at++) // make every missing folder on the way
        if (at == d.size() || d[at] == L'\\' || d[at] == L'/')
            CreateDirectoryW(d.substr(0, at).c_str(), nullptr);
    const std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD put = 0;
    const bool ok = WriteFile(h, data.data(), DWORD(data.size()), &put, nullptr) && put == data.size();
    CloseHandle(h);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

// Puts our catalog at <root>\mods\platform\data\ui\styles_catalog.zmt unless it is there already. Never overwrites a
// catalog another mod put there (only the game's own or one this plugin made).
void ensure_catalog(const std::wstring& root, uint64_t base)
{
    const std::wstring target = root + L"\\mods\\platform\\data\\ui\\styles_catalog.zmt";
    std::vector<uint8_t> cur;
    uint8_t h[32];
    if (read_file(target, cur)) {
        if (wheel::sha256(cur.data(), cur.size(), h) && std::memcmp(h, kCatalogPatchedSha, 32) == 0) {
            logf("tile colours: our style catalog is in place");
            return;
        }
        if (std::memcmp(h, kCatalogOriginalSha, 32) != 0) {
            host_log(VISE_LOG_WARN, "another mod replaces styles_catalog.zmt (%ls); tile colours left to it", target.c_str());
            return;
        }
    }
    const std::wstring game = find_game_dir(base);
    if (game.empty()) {
        host_log(VISE_LOG_WARN, "game folder (data.rpf) not found; tile colours stay the game's");
        return;
    }
    std::vector<uint8_t> stored, cat;
    if (!read_file(game + L"\\data.rpf", stored, wheel::kCatalogRpfOffset, wheel::kCatalogStoredSize)) {
        host_log(VISE_LOG_WARN, "could not read %ls\\data.rpf; tile colours stay the game's", game.c_str());
        return;
    }
    const std::string err = wheel::build_catalog(stored, cat);
    if (!err.empty()) {
        host_log(VISE_LOG_WARN, "tile colours stay the game's: %s", err.c_str());
        return;
    }
    if (!write_file(target, cat)) {
        host_log(VISE_LOG_WARN, "could not write %ls", target.c_str());
        return;
    }
    const bool late = GetModuleHandleW(L"vise-vfs.asi") != nullptr;
    host_log(VISE_LOG_INFO, "made our style catalog from %ls\\data.rpf%s", game.c_str(),
             late ? " (vise-vfs was already running: the tile colours show from the next start)" : "");
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info)
{
    // hooks came in ABI 1.6; the host may be older than this SDK
    if (!host || host->abi_major != 1 || host->abi_minor < 6 ||
        host->size < offsetof(vise_host_api_v1, unregister_hook) + sizeof(void*))
        return VISE_ERR_ABI_MISMATCH;
    static const char kName[] = "Neon Weapon Wheel", kAuthor[] = "Neon Weapon Wheel";
    info->size = sizeof(vise_plugin_info_v1);
    info->abi_major = 1;
    info->abi_minor = host->abi_minor < VISE_ABI_MINOR ? host->abi_minor : VISE_ABI_MINOR;
    info->name = vise_str_view_t{kName, sizeof kName - 1};
    info->version = vise_str_view_t{kVersion, sizeof kVersion - 1};
    info->author = vise_str_view_t{kAuthor, sizeof kAuthor - 1};
    g_host = host;

    vise_target_image_info_v1 img{};
    img.size = sizeof img;
    if (!host->target_image || host->target_image(host->ctx, &img) != VISE_OK || !img.base_address) {
        host_log(VISE_LOG_WARN, "no game image matched; doing nothing");
        return VISE_OK;
    }
    g_mu = new std::mutex();
    g_t0 = GetTickCount64();

    // <root>\plugins\<this>.asi: log beside it, catalog under <root>\mods
    wchar_t path[MAX_PATH * 2] = {};
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&mem_open_detour), &self);
    GetModuleFileNameW(self, path, MAX_PATH * 2);
    std::wstring me = path;
    const std::wstring plugins = dir_of(me), root = dir_of(plugins);
    const std::wstring stem = me.substr(plugins.size() + 1, me.rfind(L'.') - plugins.size() - 1);
    g_file = _wfsopen((plugins + L"\\" + stem + L".log").c_str(), L"w", _SH_DENYWR);
    logf("Neon Weapon Wheel %s: the game's own wheel with a cleaner look", kVersion);

    ensure_catalog(root, img.base_address);

    {
        // NeonWeaponWheel.ini beside the plugin: [Wheel] style=ring|cards; written with the default if missing
        const std::wstring ini = plugins + L"\\" + stem + L".ini";
        if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES) {
            if (FILE* f = _wfsopen(ini.c_str(), L"w", _SH_DENYWR)) {
                std::fputs("; Neon Weapon Wheel\n"
                           "; style=ring   the wheel as a ring of rounded slices (default)\n"
                           "; style=cards  the game's card layout with our cleaner look\n"
                           "; Takes effect at the next game start.\n"
                           "[Wheel]\n"
                           "style=ring\n", f);
                std::fclose(f);
            }
        }
        wchar_t v[32] = {};
        GetPrivateProfileStringW(L"Wheel", L"style", L"ring", v, 32, ini.c_str());
        g_ring = _wcsicmp(v, L"cards") != 0;
        logf("wheel style: %s", g_ring ? "ring" : "cards");
    }

    vise_hook_desc_v1 d{};
    d.size = sizeof d;
    d.target_rva = kMemOpenRva;
    d.detour = reinterpret_cast<void*>(&mem_open_detour);
    d.original = reinterpret_cast<void**>(&g_mem_open);
    d.expected = kMemOpenBytes;
    d.expected_len = sizeof kMemOpenBytes;
    vise_handle_t h{};
    const vise_status_t st = host->register_hook(host->ctx, &d, &h);
    host_log(st == VISE_OK ? VISE_LOG_INFO : VISE_LOG_WARN, "%s, layout hook at 0x%08X: %s", kVersion, kMemOpenRva,
             vise_status_name(st));
    return VISE_OK;
}
