// GTA6 Auto-ZH (自动汉化): a ViceHook plugin + Kerosene addon that automatically applies
// community Simplified Chinese language packs to installed GTA VI mods (now and future ones).
//
// Inspired by CFPAOrg/Minecraft-Mod-Language-Package (community language packs) and
// CFPAOrg/I18nUpdateMod3 (in-game automatic loader / updater).
//
// Built with the ViceHook 0.27.0 SDK and the Kerosene addon interface 1.3.
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <map>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

#include "main.h"
#include "kerosene_addon.h"
#include "json.hpp"

#define MOD_ID "gta6.autozh"
#define MOD_NAME "自动汉化 Auto-ZH"
#define MOD_VERSION "1.0.6"

namespace fs = std::filesystem;
using autozh::Json;

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------

static HMODULE g_module = nullptr;
static const wchar_t* const kUpdateBase = L"https://raw.githubusercontent.com/jerryjackc/gta6-auto-zh/main/pack/";

struct Config {
    bool enabled = true;
    bool auto_apply = true;
    bool force_kerosene_zh = true;
};

static Config g_config;
static std::mutex g_configMu;

static std::wstring g_gameDir;
static std::wstring g_dataDir;
static std::wstring g_packDir;
static bool g_pathsReady = false;
static std::mutex g_pathMu;

static std::mutex g_stateMu;
static std::string g_status = "等待首次应用";
static std::string g_packVersion = "未加载";
static std::string g_pendingToast;
static std::atomic<bool> g_autoTried{false};
static std::atomic<bool> g_jobRunning{false};

static std::mutex g_applyMu;
static std::vector<std::pair<uint32_t, std::string>> g_labels;
static std::mutex g_labelMu;

// Kerosene front door
static const KeroseneApiV1* volatile g_kerosene = nullptr;
static KeroItem g_statusItem = 0;
static KeroItem g_versionItem = 0;

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------

static std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n);
    return out;
}

static std::string wideToUtf8(const std::wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), n, nullptr, nullptr);
    return out;
}

static void logMsg(const std::string& text) {
    // ViceHook's log is safe from any thread; Kerosene's UI API is only called on the menu fiber.
    logLine(("[AutoZh] " + text).c_str());
}

static void setStatus(const std::string& s) {
    std::lock_guard<std::mutex> lk(g_stateMu);
    g_status = s;
}

static std::string getStatus() {
    std::lock_guard<std::mutex> lk(g_stateMu);
    return g_status;
}

static std::string getPackVersion() {
    std::lock_guard<std::mutex> lk(g_stateMu);
    return g_packVersion;
}

static void setPackVersion(const std::string& v) {
    std::lock_guard<std::mutex> lk(g_stateMu);
    g_packVersion = v;
}

static void queueToast(const std::string& msg) {
    std::lock_guard<std::mutex> lk(g_stateMu);
    g_pendingToast = msg;
}

static void flushToast(bool fromKeroseneFiber) {
    std::string msg;
    {
        std::lock_guard<std::mutex> lk(g_stateMu);
        if (g_pendingToast.empty()) return;
        msg.swap(g_pendingToast);
    }
    const KeroseneApiV1* k = g_kerosene;
    if (fromKeroseneFiber && k && k->notify) k->notify(k->context, msg.c_str());
    else showNotification(msg.c_str());
}

static bool fileExists(const fs::path& p) {
    std::error_code ec;
    return fs::exists(p, ec) && fs::is_regular_file(p, ec);
}

static void ensureDir(const fs::path& p) {
    std::error_code ec;
    fs::create_directories(p, ec);
}

static bool readFile(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    std::streamoff size = f.tellg();
    if (size < 0) return false;
    f.seekg(0, std::ios::beg);
    out.resize((size_t)size);
    if (size > 0 && !f.read(out.data(), size)) return false;
    return true;
}

static bool writeFile(const fs::path& p, const std::string& data) {
    ensureDir(p.parent_path());
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    if (!data.empty()) f.write(data.data(), (std::streamsize)data.size());
    return (bool)f;
}

// ---------------------------------------------------------------------------
// Paths, config, backups
// ---------------------------------------------------------------------------

static void initPaths() {
    std::lock_guard<std::mutex> lk(g_pathMu);
    if (g_pathsReady) return;

    wchar_t modulePath[MAX_PATH * 4] = {};
    DWORD len = GetModuleFileNameW(g_module, modulePath, (DWORD)(sizeof(modulePath) / sizeof(modulePath[0])));
    if (len == 0 || len >= sizeof(modulePath) / sizeof(modulePath[0])) return;
    fs::path modPath(modulePath);
    fs::path moduleDir = modPath.parent_path();

    const wchar_t* overrideDir = _wgetenv(L"GTA6AUTOZH_GAME_DIR");
    if (overrideDir && *overrideDir) {
        g_gameDir = overrideDir;
        g_dataDir = (fs::path(g_gameDir) / L"mods" / L"AutoZh").wstring();
    } else {
        // Installed as <game>\mods\GTA6AutoZh.asi
        g_gameDir = moduleDir.parent_path().wstring();
        g_dataDir = (moduleDir / L"AutoZh").wstring();
    }
    g_packDir = (fs::path(g_dataDir) / L"pack").wstring();
    g_pathsReady = true;
}

static fs::path gamePath(const std::wstring& rel) {
    return fs::path(g_gameDir) / fs::path(rel);
}

static std::string relToGame(const fs::path& abs) {
    std::error_code ec;
    fs::path rel = fs::relative(abs, fs::path(g_gameDir), ec);
    if (ec || rel.empty()) return wideToUtf8(abs.wstring());
    return wideToUtf8(rel.generic_wstring());
}

static bool resolveGameRelative(const std::string& relUtf8, fs::path& out) {
    if (relUtf8.empty()) return false;
    std::wstring w = utf8ToWide(relUtf8);
    if (w.empty()) return false;
    fs::path rel(w);
    if (rel.is_absolute() || rel.has_root_name() || rel.has_root_directory()) return false;
    for (const auto& part : rel) {
        if (part == L"..") return false;
    }
    fs::path full = fs::path(g_gameDir) / rel;
    out = full.lexically_normal();
    return true;
}

static fs::path backupsListPath() {
    return fs::path(g_dataDir) / L"backups.txt";
}

static void recordLine(char kind, const fs::path& abs) {
    ensureDir(fs::path(g_dataDir));
    std::string rel = relToGame(abs);
    std::string line;
    line += kind;
    line += '\t';
    line += rel;
    line += '\n';
    std::string existing;
    readFile(backupsListPath(), existing);
    if (existing.find(line) != std::string::npos) return;
    std::ofstream f(backupsListPath(), std::ios::binary | std::ios::app);
    if (f) f.write(line.data(), (std::streamsize)line.size());
}

static bool backupOnce(const fs::path& original) {
    if (!fileExists(original)) return false;
    fs::path backup = original;
    backup += L".autozh.bak";
    std::error_code ec;
    if (!fileExists(backup)) {
        if (!fs::copy_file(original, backup, fs::copy_options::overwrite_existing, ec) || ec) {
            logMsg("备份失败: " + wideToUtf8(original.wstring()));
            return false;
        }
    }
    recordLine('B', original);
    return true;
}

static void recordCreated(const fs::path& abs) {
    recordLine('C', abs);
}

static fs::path configPath() {
    return fs::path(g_dataDir) / L"config.ini";
}

static void loadConfig() {
    std::lock_guard<std::mutex> lk(g_configMu);
    std::string data;
    if (!readFile(configPath(), data)) return;
    size_t pos = 0;
    while (pos < data.size()) {
        size_t end = data.find('\n', pos);
        if (end == std::string::npos) end = data.size();
        std::string line = data.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        pos = end + 1;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);
        bool on = (val == "1" || val == "true" || val == "on");
        if (key == "enabled") g_config.enabled = on;
        else if (key == "auto_apply") g_config.auto_apply = on;
        else if (key == "force_kerosene_zh") g_config.force_kerosene_zh = on;
    }
}

static void saveConfig() {
    std::lock_guard<std::mutex> lk(g_configMu);
    ensureDir(fs::path(g_dataDir));
    std::string data;
    data += "enabled=";
    data += g_config.enabled ? "1" : "0";
    data += "\nauto_apply=";
    data += g_config.auto_apply ? "1" : "0";
    data += "\nforce_kerosene_zh=";
    data += g_config.force_kerosene_zh ? "1" : "0";
    data += "\n";
    writeFile(configPath(), data);
}

// ---------------------------------------------------------------------------
// Hashes
// ---------------------------------------------------------------------------

static uint64_t fnv1a64(const std::string& s) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= (uint64_t)c;
        h *= 1099511628211ULL;
    }
    return h;
}

static uint32_t joaat(const std::string& s) {
    uint32_t h = 0;
    for (unsigned char c : s) {
        h += (uint32_t)c;
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

static std::string hex64(uint64_t v) {
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llX", (unsigned long long)v);
    return buf;
}

// ---------------------------------------------------------------------------
// Applying: Kerosene locale, VISE locale, file patches, game labels
// ---------------------------------------------------------------------------

static bool jsonHasKey(const std::string& json, const std::string& key) {
    std::string token = "\"" + autozh::jsonEscape(key) + "\"";
    size_t pos = 0;
    while ((pos = json.find(token, pos)) != std::string::npos) {
        size_t p = pos + token.size();
        while (p < json.size() && (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' || json[p] == '\n')) p++;
        if (p < json.size() && json[p] == ':') return true;
        pos += token.size();
    }
    return false;
}

static size_t applyKeroseneLocale(const Json& strings, std::string& warn) {
    fs::path localePath = gamePath(L"mods\\Kerosene\\locales\\zh-CN.ini");
    if (!fileExists(localePath)) {
        warn += "未找到 Kerosene 中文语言文件（可能未安装 Kerosene）; ";
        return 0;
    }
    std::string content;
    if (!readFile(localePath, content)) {
        warn += "无法读取 Kerosene zh-CN.ini; ";
        return 0;
    }
    std::string addition;
    size_t count = 0;
    for (const auto& kv : strings.object) {
        if (!kv.second.isString()) continue;
        std::string en = kv.first;
        std::string zh = kv.second.string;
        for (char& c : zh) if (c == '\r' || c == '\n') c = ' ';
        std::string key = "text." + hex64(fnv1a64(en)) + "=";
        // Fast skip when the key already has a line in the file.
        std::string needle = "\n" + key;
        if (content.find(needle) != std::string::npos) continue;
        if (content.compare(0, key.size(), key) == 0) continue;
        addition += key;
        addition += zh;
        addition += "\n";
        count++;
    }
    if (count > 0) {
        if (!backupOnce(localePath)) {
            warn += "无法备份 Kerosene zh-CN.ini; ";
            return 0;
        }
        if (content.empty() || content.back() != '\n') content += "\n";
        content += "# --- GTA6 Auto-ZH 语言包自动注入（可删除本段） ---\n";
        content += addition;
        if (!writeFile(localePath, content)) {
            warn += "无法写入 Kerosene zh-CN.ini; ";
            return 0;
        }
    }

    // Optionally make Kerosene use Simplified Chinese.
    bool forceZh = false;
    {
        std::lock_guard<std::mutex> lk(g_configMu);
        forceZh = g_config.force_kerosene_zh;
    }
    if (forceZh) {
        fs::path settingsPath = gamePath(L"mods\\Kerosene\\settings.ini");
        if (fileExists(settingsPath)) {
            std::string settings;
            if (readFile(settingsPath, settings)) {
                size_t pos = 0;
                bool found = false;
                std::string out;
                while (pos <= settings.size()) {
                    size_t end = settings.find('\n', pos);
                    size_t next = (end == std::string::npos) ? settings.size() + 1 : end + 1;
                    std::string line = settings.substr(pos, (end == std::string::npos ? settings.size() : end) - pos);
                    std::string trimmed = line;
                    if (!trimmed.empty() && trimmed.back() == '\r') trimmed.pop_back();
                    if (trimmed.compare(0, 9, "language=") == 0) {
                        found = true;
                        out += "language=zh-CN";
                        if (!line.empty() && line.back() == '\r') out += '\r';
                        out += '\n';
                    } else {
                        out += line;
                        if (end != std::string::npos) out += '\n';
                    }
                    if (end == std::string::npos) break;
                    pos = next;
                }
                if (!found) {
                    if (!out.empty() && out.back() != '\n') out += "\n";
                    out += "language=zh-CN\n";
                }
                if (out != settings) {
                    if (backupOnce(settingsPath)) writeFile(settingsPath, out);
                }
            }
        } else {
            recordCreated(settingsPath);
            writeFile(settingsPath, "language=zh-CN\n");
        }
    }
    return count;
}

static size_t applyViseLocale(const Json& strings, std::string& warn) {
    fs::path localePath = gamePath(L"plugins\\locales\\zh-CN.json");
    if (!fileExists(localePath)) {
        warn += "未找到 VISE zh-CN.json（可能未安装 VISE）; ";
        return 0;
    }
    std::string content;
    if (!readFile(localePath, content)) {
        warn += "无法读取 VISE zh-CN.json; ";
        return 0;
    }
    std::string addition;
    size_t count = 0;
    for (const auto& kv : strings.object) {
        if (!kv.second.isString()) continue;
        if (jsonHasKey(content, kv.first)) continue;
        if (!addition.empty()) addition += ",";
        addition += "\"" + autozh::jsonEscape(kv.first) + "\":\"" + autozh::jsonEscape(kv.second.string) + "\"";
        count++;
    }
    if (count == 0) return 0;

    size_t last = content.find_last_of('}');
    if (last == std::string::npos) {
        warn += "VISE zh-CN.json 格式异常; ";
        return 0;
    }
    std::string head = content.substr(0, last);
    while (!head.empty() && (head.back() == ' ' || head.back() == '\t' || head.back() == '\r' || head.back() == '\n')) head.pop_back();
    std::string tail = content.substr(last + 1);
    if (!head.empty() && head.back() == '{') {
        // empty object
    } else {
        head += ",";
    }
    std::string merged = head + addition + "}" + tail;

    // Validate the generated JSON before touching the file.
    Json check;
    std::string err;
    if (!autozh::parseJson(merged, check, err)) {
        warn += "VISE zh-CN.json 合并结果无效，已跳过; ";
        return 0;
    }
    if (!backupOnce(localePath)) {
        warn += "无法备份 VISE zh-CN.json; ";
        return 0;
    }
    if (!writeFile(localePath, merged)) {
        warn += "无法写入 VISE zh-CN.json; ";
        return 0;
    }
    return count;
}

static bool decodeBase64(const std::string& in, std::string& out) {
    auto val = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    out.clear();
    int buf = 0, bits = 0;
    for (unsigned char c : in) {
        if (c == '=' || c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        int v = val(c);
        if (v < 0) return false;
        buf = (buf << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out += (char)((buf >> bits) & 0xFF);
        }
    }
    return true;
}

// Can the file be opened for writing right now? Loaded DLL/ASI files are locked by Windows,
// so binary patches for them must be applied to the loaded module memory instead.
static bool isFileWritable(const fs::path& p) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

static bool sameModulePath(HMODULE mod, const fs::path& target) {
    wchar_t buf[MAX_PATH * 4] = {};
    DWORD n = GetModuleFileNameW(mod, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    if (n == 0 || n >= sizeof(buf) / sizeof(buf[0])) return false;
    wchar_t full[MAX_PATH * 4] = {};
    DWORD m = GetFullPathNameW(target.c_str(), (DWORD)(sizeof(full) / sizeof(full[0])), full, nullptr);
    if (m == 0 || m >= sizeof(full) / sizeof(full[0])) return false;
    return _wcsicmp(buf, full) == 0;
}

// Map a file offset inside a loaded PE image to its virtual address in this process.
static bool fileOffsetToVA(HMODULE mod, uint64_t fileOff, uint64_t len, void*& va) {
    const auto* base = reinterpret_cast<const unsigned char*>(mod);
    if (!base || fileOff + len < fileOff) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; i++, sec++) {
        const uint64_t raw = sec->PointerToRawData;
        const uint64_t rawSize = sec->SizeOfRawData;
        if (fileOff >= raw && fileOff + len <= raw + rawSize) {
            const uint64_t delta = fileOff - raw;
            va = const_cast<unsigned char*>(base) + sec->VirtualAddress + delta;
            return true;
        }
    }
    return false;
}

template <typename RuleT>
static size_t patchLoadedModuleMemory(const fs::path& target, const std::vector<std::pair<uint64_t, const RuleT*>>& planned) {
    HMODULE mod = GetModuleHandleW(target.filename().c_str());
    if (!mod || !sameModulePath(mod, target)) return 0;
    size_t applied = 0;
    for (const auto& item : planned) {
        const RuleT& rule = *item.second;
        void* va = nullptr;
        if (!fileOffsetToVA(mod, item.first, rule.from.size(), va)) continue;
        if (std::memcmp(va, rule.from.data(), rule.from.size()) == 0) {
            DWORD oldProt = 0;
            if (!VirtualProtect(va, rule.to.size(), PAGE_EXECUTE_READWRITE, &oldProt)) continue;
            std::memcpy(va, rule.to.data(), rule.to.size());
            VirtualProtect(va, rule.to.size(), oldProt, &oldProt);
            FlushInstructionCache(GetCurrentProcess(), va, rule.to.size());
            applied++;
        } else if (std::memcmp(va, rule.to.data(), rule.to.size()) == 0) {
            applied++; // already patched in memory
        }
    }
    return applied;
}

// Patch binary files in place. from_base64/to_base64 must decode to the same byte length
// so internal offsets and string references inside the binary stay valid.
// Rules may carry an explicit byte `offset` (verified against from_bytes) so huge DLLs with
// thousands of strings only need one read and one write; otherwise `from_bytes` is searched.
static size_t applyBinaryPatch(const Json& pack, std::string& warn, std::string& info) {
    std::string packName = pack.str("name", pack.str("id", "binary-patch"));
    if (const Json* detect = pack.get("detect")) {
        if (detect->isArray()) {
            for (const auto& d : detect->array) {
                if (!d.isString()) continue;
                fs::path p;
                if (!resolveGameRelative(d.string, p) || !fileExists(p)) {
                    info += "跳过 " + packName + "（未检测到 " + d.string + "）; ";
                    return 0;
                }
            }
        }
    }
    const Json* patches = pack.get("patches");
    if (!patches || !patches->isArray()) return 0;
    const bool memoryOnly = pack.flag("memory_only", false);

    struct Rule {
        bool hasOffset = false;
        uint64_t offset = 0;
        std::string from;
        std::string to;
    };
    std::map<std::string, std::vector<Rule>> byPath;
    for (const auto& patch : patches->array) {
        std::string rel = patch.str("path");
        std::string from64 = patch.str("from_base64");
        std::string to64 = patch.str("to_base64");
        if (rel.empty() || from64.empty() || to64.empty()) continue;
        Rule rule;
        if (!decodeBase64(from64, rule.from) || !decodeBase64(to64, rule.to)) {
            warn += "二进制补丁 base64 无效: " + rel + "; ";
            continue;
        }
        if (rule.from.empty() || rule.from.size() != rule.to.size()) {
            warn += "二进制补丁长度不一致，已跳过: " + rel + "; ";
            continue;
        }
        if (const Json* off = patch.get("offset")) {
            if (off->isNumber() && off->number >= 0) {
                rule.hasOffset = true;
                rule.offset = (uint64_t)off->number;
            }
        }
        byPath[rel].push_back(std::move(rule));
    }

    size_t count = 0;
    int warnBudget = 4;
    auto addWarn = [&](const std::string& msg) {
        if (warnBudget > 0) {
            warn += msg;
            warnBudget--;
        } else if (warnBudget == 0) {
            warn += "（更多二进制补丁提示已省略）; ";
            warnBudget--;
        }
    };

    for (auto& kv : byPath) {
        const std::string& rel = kv.first;
        fs::path target;
        if (!resolveGameRelative(rel, target)) { addWarn("非法路径已跳过: " + rel + "; "); continue; }
        std::string content;
        if (!fileExists(target) || !readFile(target, content)) {
            addWarn("未找到待修改文件: " + rel + "; ");
            continue;
        }
        std::vector<std::pair<uint64_t, const Rule*>> planned;
        for (const Rule& rule : kv.second) {
            if (rule.hasOffset) {
                if (rule.offset + rule.from.size() > content.size()) {
                    addWarn("二进制补丁偏移越界: " + rel + "; ");
                    continue;
                }
                char* at = content.data() + rule.offset;
                if (std::memcmp(at, rule.from.data(), rule.from.size()) == 0) {
                    std::memcpy(at, rule.to.data(), rule.to.size());
                    planned.emplace_back(rule.offset, &rule);
                } else if (std::memcmp(at, rule.to.data(), rule.to.size()) == 0) {
                    // already applied
                } else {
                    addWarn("二进制补丁与当前文件版本不匹配（跳过）: " + rel + "; ");
                }
            } else {
                if (content.find(rule.to) != std::string::npos && content.find(rule.from) == std::string::npos) continue;
                size_t pos = content.find(rule.from);
                if (pos == std::string::npos) {
                    addWarn("二进制补丁未匹配（模组版本可能不同）: " + rel + "; ");
                    continue;
                }
                while (pos != std::string::npos) {
                    content.replace(pos, rule.from.size(), rule.to);
                    planned.emplace_back((uint64_t)pos, &rule);
                    pos = content.find(rule.from, pos + rule.to.size());
                }
            }
        }
        if (!planned.empty()) {
            if (memoryOnly) {
                // 仅修改进程内已加载模块，不写磁盘（避免破坏模组启动器的文件完整性校验）。
                size_t memCount = patchLoadedModuleMemory<Rule>(target, planned);
                if (memCount > 0) {
                    count += memCount;
                    logMsg("已通过内存补丁应用（不改动磁盘文件）: " + rel);
                    info += "内存补丁 " + rel + "; ";
                    if (memCount < planned.size()) addWarn("部分内存补丁未能应用（" + rel + "）; ");
                } else {
                    addWarn("内存补丁未应用（模块尚未加载或版本不同）: " + rel + "; ");
                }
            } else if (isFileWritable(target)) {
                if (!backupOnce(target)) { addWarn("无法备份 " + rel + "; "); continue; }
                if (writeFile(target, content)) count += planned.size();
                else addWarn("无法写入 " + rel + "; ");
            } else {
                // Loaded DLL/ASI files are locked by Windows while the game runs: patch the
                // loaded module image in memory so the translation still takes effect now.
                size_t memCount = patchLoadedModuleMemory<Rule>(target, planned);
                if (memCount > 0) {
                    count += memCount;
                    logMsg("文件被占用，已通过内存补丁立即生效: " + rel);
                    info += "内存补丁 " + rel + "; ";
                    if (memCount < planned.size()) addWarn("部分二进制补丁未能应用（" + rel + "）; ");
                } else {
                    addWarn("无法写入（文件被游戏占用，且未定位到已加载模块；关闭游戏后运行预处理或在下次启动前应用）: " + rel + "; ");
                }
            }
        }
    }
    return count;
}

static bool replaceFlexible(std::string& content, const std::string& from, const std::string& to, bool replaceAll) {
    if (from.empty()) return false;
    std::string f = from;
    std::string t = to;
    // Try exact match first, then Windows CRLF variant.
    std::string targetF = f, targetT = t;
    for (int variant = 0; variant < 2; variant++) {
        if (variant == 1) {
            targetF.clear();
            targetT.clear();
            for (char c : from) { if (c == '\n') targetF += "\r\n"; else targetF += c; }
            for (char c : to) { if (c == '\n') targetT += "\r\n"; else targetT += c; }
        }
        size_t pos = content.find(targetF);
        if (pos == std::string::npos) continue;
        if (replaceAll) {
            do {
                content.replace(pos, targetF.size(), targetT);
                pos = content.find(targetF, pos + targetT.size());
            } while (pos != std::string::npos);
        } else {
            content.replace(pos, targetF.size(), targetT);
        }
        return true;
    }
    return false;
}

static size_t applyFilePatch(const Json& pack, std::string& warn, std::string& info) {
    std::string packName = pack.str("name", pack.str("id", "file-patch"));
    // detect: if any listed file is missing, this mod is not installed.
    if (const Json* detect = pack.get("detect")) {
        if (detect->isArray()) {
            for (const auto& d : detect->array) {
                if (!d.isString()) continue;
                fs::path p;
                if (!resolveGameRelative(d.string, p) || !fileExists(p)) {
                    info += "跳过 " + packName + "（未检测到 " + d.string + "）; ";
                    return 0;
                }
            }
        }
    }

    size_t count = 0;
    if (const Json* files = pack.get("files")) {
        if (files->isArray()) {
            for (const auto& f : files->array) {
                std::string rel = f.str("path");
                std::string content = f.str("content");
                if (rel.empty()) continue;
                fs::path target;
                if (!resolveGameRelative(rel, target)) { warn += "非法路径已跳过: " + rel + "; "; continue; }
                std::string existing;
                bool exists = fileExists(target);
                if (exists && readFile(target, existing)) {
                    if (existing == content) continue;
                    if (!backupOnce(target)) { warn += "无法备份 " + rel + "; "; continue; }
                } else if (!exists) {
                    recordCreated(target);
                }
                if (writeFile(target, content)) count++;
                else warn += "无法写入 " + rel + "; ";
            }
        }
    }
    if (const Json* patches = pack.get("patches")) {
        if (patches->isArray()) {
            for (const auto& patch : patches->array) {
                std::string rel = patch.str("path");
                std::string from = patch.str("from");
                std::string to = patch.str("to");
                bool all = patch.flag("all", false);
                if (rel.empty() || from.empty()) continue;
                fs::path target;
                if (!resolveGameRelative(rel, target)) { warn += "非法路径已跳过: " + rel + "; "; continue; }
                std::string content;
                if (!fileExists(target) || !readFile(target, content)) {
                    warn += "未找到待修改文件: " + rel + "; ";
                    continue;
                }
                if (!to.empty() && content.find(to) != std::string::npos) {
                    continue; // already applied (also covers patches whose `from` is part of `to`)
                }
                std::string original = content;
                if (!replaceFlexible(content, from, to, all)) {
                    if (content.find(to) == std::string::npos) {
                        warn += "补丁未匹配（模组版本可能不同）: " + rel + "; ";
                    }
                    continue;
                }
                if (content == original) continue;
                if (!backupOnce(target)) { warn += "无法备份 " + rel + "; "; continue; }
                if (writeFile(target, content)) count++;
                else warn += "无法写入 " + rel + "; ";
            }
        }
    }
    return count;
}

static size_t applyGameLabels(const Json& pack, std::string& warn) {
    const Json* labels = pack.get("labels");
    if (!labels || !labels->isArray()) return 0;
    std::vector<std::pair<uint32_t, std::string>> fresh;
    for (const auto& item : labels->array) {
        if (!item.isObject()) continue;
        std::string text = item.str("text");
        if (text.empty()) continue;
        uint32_t hash = 0;
        bool haveHash = false;
        if (const Json* h = item.get("hash")) {
            if (h->isString()) {
                char* end = nullptr;
                unsigned long long v = std::strtoull(h->string.c_str(), &end, 0);
                if (end && *end == '\0') { hash = (uint32_t)v; haveHash = true; }
            } else if (h->isNumber()) {
                hash = (uint32_t)(uint64_t)h->number;
                haveHash = true;
            }
        }
        if (!haveHash) {
            std::string label = item.str("label");
            if (label.empty()) continue;
            hash = joaat(label);
        }
        if (text.size() > 500) { warn += "标签文本过长已跳过; "; continue; }
        fresh.emplace_back(hash, text);
    }
    if (fresh.empty()) return 0;

    {
        std::lock_guard<std::mutex> lk(g_labelMu);
        for (const auto& old : g_labels) textLabelClear(old.first);
        g_labels.clear();
    }
    size_t applied = 0;
    for (const auto& kv : fresh) {
        if (textLabelSet(kv.first, kv.second.c_str())) {
            applied++;
            std::lock_guard<std::mutex> lk(g_labelMu);
            g_labels.push_back(kv);
        } else {
            warn += "游戏文本标签设置失败; ";
            break;
        }
    }
    return applied;
}

static void clearGameLabels() {
    std::lock_guard<std::mutex> lk(g_labelMu);
    for (const auto& old : g_labels) textLabelClear(old.first);
    g_labels.clear();
}

// DuoMP 的 F6 菜单由 SHVI（mods\duomp\shvi\shvi_core.dll）的 ImGui 覆盖层绘制。
// 反汇编确认该 SHVI 版本只会从 %WINDIR%\Fonts\ 加载这三个写死的字体文件名：
//   segoeui.ttf（常规）、segoeuib.ttf（粗体）、bahnschrift.ttf（显示）——它们都是西文字体，没有中文字形，
// 所以中文全变成缺字方框（□）。这里把 shvi_core.dll 里这三个文件名字符串等长改成系统自带的
// 中文字体文件名（等线 Deng.ttf / Dengb.ttf，其次黑体 simhei.ttf、微软雅黑 msyh.ttc），
// SHVI 就会从 %WINDIR%\Fonts\ 加载中文字体。SHVI 在游戏标题映射后才加载（ViceHook 插件加载之后），
// 所以本函数在插件 DllMain 里由后台线程尽早执行，同一局启动就能生效。
static bool patchShviFontNames(std::string& info) {
    initPaths();
    fs::path shvi = gamePath(L"mods/duomp/shvi/shvi_core.dll");
    if (!fileExists(shvi)) return false;
    wchar_t winDir[MAX_PATH] = {};
    if (GetWindowsDirectoryW(winDir, MAX_PATH) == 0) return false;
    fs::path sysFonts = fs::path(winDir) / L"Fonts";
    auto pick = [&](std::initializer_list<const wchar_t*> cands, size_t maxLen) -> std::string {
        for (const wchar_t* c : cands) {
            std::wstring w(c);
            if (w.size() > maxLen) continue;
            if (fileExists(sysFonts / w)) return wideToUtf8(w);
        }
        return "";
    };
    // 文件名长度上限：segoeui.ttf=11、segoeuib.ttf=12、bahnschrift.ttf=14
    std::string reg = pick({L"Deng.ttf", L"simhei.ttf", L"msyh.ttc", L"simsun.ttc", L"Dengb.ttf", L"msyhbd.ttc"}, 11);
    std::string bold = pick({L"Dengb.ttf", L"Deng.ttf", L"simhei.ttf", L"msyhbd.ttc", L"msyh.ttc", L"simsun.ttc"}, 12);
    std::string disp = pick({L"Dengb.ttf", L"Deng.ttf", L"simhei.ttf", L"msyhbd.ttc", L"msyh.ttc", L"simsun.ttc"}, 14);
    if (reg.empty() || bold.empty() || disp.empty()) return false;

    std::string content;
    if (!readFile(shvi, content)) return false;
    struct NamePatch { const char* orig; std::string to; };
    const NamePatch namePatches[] = {
        {"segoeui.ttf", reg}, {"segoeuib.ttf", bold}, {"bahnschrift.ttf", disp},
    };
    bool changed = false;
    std::string applied;
    for (const auto& np : namePatches) {
        std::string from = std::string(np.orig) + '\0';
        std::string to = np.to;
        to.push_back('\0');
        while (to.size() < from.size()) to.push_back('\0');
        size_t pos = content.find(from);
        if (pos == std::string::npos) {
            if (content.find(np.to + '\0') != std::string::npos) applied += std::string(np.orig) + "→" + np.to + " ";
            continue;
        }
        while (pos != std::string::npos) {
            content.replace(pos, from.size(), to);
            changed = true;
            pos = content.find(from, pos + to.size());
        }
        applied += std::string(np.orig) + "→" + np.to + " ";
    }
    if (!changed) {
        if (!applied.empty()) info += "DuoMP 菜单字体已指向: " + applied;
        return false;
    }
    if (!isFileWritable(shvi)) {
        info += "DuoMP 字体补丁未能写入 shvi_core.dll（文件被占用，请重启游戏前重试）; ";
        return false;
    }
    if (!backupOnce(shvi)) { info += "无法备份 shvi_core.dll; "; return false; }
    if (!writeFile(shvi, content)) { info += "无法写入 shvi_core.dll; "; return false; }
    info += "已把 DuoMP 菜单字体改为系统中文字体: " + applied;
    return true;
}

static std::string applyAll(bool fromJob) {
    (void)fromJob;
    std::lock_guard<std::mutex> applyLk(g_applyMu);
    initPaths();
    {
        std::lock_guard<std::mutex> lk(g_configMu);
        if (!g_config.enabled) {
            setStatus("已禁用");
            return "已禁用";
        }
    }

    fs::path manifestPath = fs::path(g_packDir) / L"manifest.json";
    std::string manifestText;
    if (!fileExists(manifestPath) || !readFile(manifestPath, manifestText)) {
        setStatus("未找到语言包 manifest.json");
        logMsg("未找到语言包: " + wideToUtf8(manifestPath.wstring()));
        return "未找到语言包";
    }
    Json manifest;
    std::string err;
    if (!autozh::parseJson(manifestText, manifest, err)) {
        setStatus("manifest.json 解析失败");
        logMsg("manifest.json 解析失败: " + err);
        return "manifest.json 解析失败";
    }
    std::string version = manifest.str("version", "unknown");
    setPackVersion(version);

    size_t keroCount = 0, viseCount = 0, patchCount = 0, labelCount = 0;
    std::string warn;
    std::string info;
    patchShviFontNames(info);

    if (const Json* files = manifest.get("files")) {
        if (files->isArray()) {
            for (const auto& f : files->array) {
                if (!f.isString()) continue;
                fs::path rel = fs::path(utf8ToWide(f.string));
                if (rel.is_absolute()) continue;
                bool bad = false;
                for (const auto& part : rel) if (part == L"..") bad = true;
                if (bad) continue;
                fs::path packFile = fs::path(g_packDir) / rel;
                std::string text;
                if (!fileExists(packFile) || !readFile(packFile, text)) {
                    warn += "缺少语言包文件 " + f.string + "; ";
                    continue;
                }
                Json pack;
                std::string perr;
                if (!autozh::parseJson(text, pack, perr)) {
                    warn += "语言包文件解析失败 " + f.string + ": " + perr + "; ";
                    continue;
                }
                std::string type = pack.str("type");
                if (type == "kerosene-locale") {
                    if (const Json* strings = pack.get("strings")) keroCount += applyKeroseneLocale(*strings, warn);
                } else if (type == "vise-locale") {
                    if (const Json* strings = pack.get("strings")) viseCount += applyViseLocale(*strings, warn);
                } else if (type == "file-patch") {
                    patchCount += applyFilePatch(pack, warn, info);
                } else if (type == "binary-patch") {
                    patchCount += applyBinaryPatch(pack, warn, info);
                } else if (type == "game-labels") {
                    labelCount += applyGameLabels(pack, warn);
                } else {
                    warn += "未知语言包类型 " + type + "; ";
                }
            }
        }
    }

    std::string summary = "语言包 " + version + " 已应用: Kerosene +" + std::to_string(keroCount) +
                          ", VISE +" + std::to_string(viseCount) +
                          ", 文件补丁 " + std::to_string(patchCount) +
                          ", 游戏标签 " + std::to_string(labelCount);
    if (!warn.empty()) summary += " | 提示: " + warn;
    if (!info.empty()) summary += " | " + info;
    setStatus(summary);
    logMsg(summary);
    return summary;
}

// ---------------------------------------------------------------------------
// Backup restore
// ---------------------------------------------------------------------------

static std::string restoreBackups() {
    std::lock_guard<std::mutex> applyLk(g_applyMu);
    initPaths();
    clearGameLabels();
    fs::path listPath = backupsListPath();
    std::string data;
    if (!fileExists(listPath) || !readFile(listPath, data)) {
        setStatus("没有可恢复的备份");
        return "没有可恢复的备份";
    }
    size_t restored = 0, removed = 0, failed = 0;
    size_t pos = 0;
    while (pos < data.size()) {
        size_t end = data.find('\n', pos);
        if (end == std::string::npos) end = data.size();
        std::string line = data.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 3 || line[1] != '\t') continue;
        char kind = line[0];
        std::string rel = line.substr(2);
        fs::path target;
        if (!resolveGameRelative(rel, target)) { failed++; continue; }
        std::error_code ec;
        if (kind == 'B') {
            fs::path backup = target;
            backup += L".autozh.bak";
            if (fileExists(backup)) {
                fs::copy_file(backup, target, fs::copy_options::overwrite_existing, ec);
                if (ec) failed++;
                else {
                    fs::remove(backup, ec);
                    restored++;
                }
            }
        } else if (kind == 'C') {
            if (fileExists(target)) {
                fs::remove(target, ec);
                if (ec) failed++;
                else removed++;
            }
        }
    }
    std::error_code ec;
    fs::remove(listPath, ec);
    std::string summary = "已恢复备份 " + std::to_string(restored) + " 个，删除新增文件 " + std::to_string(removed) + " 个";
    if (failed) summary += "，失败 " + std::to_string(failed) + " 个";
    summary += "。请重启游戏或重载插件";
    setStatus(summary);
    logMsg(summary);
    return summary;
}

// ---------------------------------------------------------------------------
// Online language pack update (WinHTTP)
// ---------------------------------------------------------------------------

static bool httpGet(const std::wstring& url, std::string& out, std::string& err) {
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {};
    wchar_t pathBuf[4096] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = (DWORD)(sizeof(host) / sizeof(host[0]));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = (DWORD)(sizeof(pathBuf) / sizeof(pathBuf[0]));
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) {
        err = "URL 解析失败";
        return false;
    }
    HINTERNET session = WinHttpOpen(L"GTA6AutoZh/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) { err = "WinHTTP 初始化失败"; return false; }
    WinHttpSetTimeouts(session, 8000, 8000, 10000, 10000);
    HINTERNET connect = WinHttpConnect(session, host, uc.nPort, 0);
    if (!connect) { WinHttpCloseHandle(session); err = "连接失败"; return false; }
    DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET request = WinHttpOpenRequest(connect, L"GET", pathBuf, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!request) { WinHttpCloseHandle(connect); WinHttpCloseHandle(session); err = "创建请求失败"; return false; }
    bool ok = WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) != FALSE &&
              WinHttpReceiveResponse(request, nullptr) != FALSE;
    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (ok) WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
    if (!ok || status != 200) {
        err = "HTTP 请求失败 (" + std::to_string(status) + ")";
        WinHttpCloseHandle(request);
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return false;
    }
    out.clear();
    const size_t kMaxBytes = 8u * 1024u * 1024u;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) { ok = false; err = "读取响应失败"; break; }
        if (available == 0) break;
        if (out.size() + available > kMaxBytes) { ok = false; err = "语言包文件过大"; break; }
        std::string chunk(available, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request, chunk.data(), available, &read)) { ok = false; err = "读取响应失败"; break; }
        out.append(chunk.data(), read);
    }
    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return ok;
}

static std::string updatePackAndApply() {
    std::lock_guard<std::mutex> applyLk(g_applyMu);
    initPaths();
    setStatus("正在检查语言包更新...");
    std::wstring base(kUpdateBase);
    std::string manifestText, err;
    if (!httpGet(base + L"manifest.json", manifestText, err)) {
        std::string s = "更新失败: " + err;
        setStatus(s);
        logMsg(s);
        return s;
    }
    Json manifest;
    if (!autozh::parseJson(manifestText, manifest, err)) {
        std::string s = "更新失败: 远程 manifest 解析错误";
        setStatus(s);
        logMsg(s);
        return s;
    }
    std::string version = manifest.str("version", "unknown");
    std::vector<std::pair<std::wstring, std::string>> downloaded;
    if (const Json* files = manifest.get("files")) {
        if (files->isArray()) {
            for (const auto& f : files->array) {
                if (!f.isString()) continue;
                std::wstring wrel = utf8ToWide(f.string);
                fs::path rel(wrel);
                bool bad = rel.is_absolute();
                for (const auto& part : rel) if (part == L"..") bad = true;
                if (bad || f.string.empty()) continue;
                std::wstring url = base + wrel;
                for (auto& c : url) if (c == L'\\') c = L'/';
                std::string text;
                std::string ferr;
                if (!httpGet(url, text, ferr)) {
                    std::string s = "更新失败: " + f.string + " (" + ferr + ")";
                    setStatus(s);
                    logMsg(s);
                    return s;
                }
                Json validate;
                std::string perr;
                if (!autozh::parseJson(text, validate, perr)) {
                    std::string s = "更新失败: " + f.string + " 不是有效 JSON";
                    setStatus(s);
                    logMsg(s);
                    return s;
                }
                downloaded.emplace_back(wrel, text);
            }
        }
    }
    ensureDir(fs::path(g_packDir));
    for (const auto& kv : downloaded) {
        fs::path target = fs::path(g_packDir) / kv.first;
        ensureDir(target.parent_path());
        if (!writeFile(target, kv.second)) {
            std::string s = "更新失败: 无法写入 " + wideToUtf8(target.wstring());
            setStatus(s);
            logMsg(s);
            return s;
        }
    }
    writeFile(fs::path(g_packDir) / L"manifest.json", manifestText);
    logMsg("语言包已更新到 " + version);
    // The caller runs applyAll() after this function returns and releases g_applyMu.
    return "UPDATE_OK:" + version;
}

static void applyJob(void*) {
    bool expected = false;
    if (!g_jobRunning.compare_exchange_strong(expected, true)) {
        queueToast("已有汉化任务在运行");
        return;
    }
    std::string summary = applyAll(true);
    g_jobRunning = false;
    queueToast("自动汉化: " + summary);
}

static void updateJob(void*) {
    bool expected = false;
    if (!g_jobRunning.compare_exchange_strong(expected, true)) {
        queueToast("已有汉化任务在运行");
        return;
    }
    std::string res = updatePackAndApply();
    g_jobRunning = false;
    if (res.rfind("UPDATE_OK:", 0) == 0) {
        std::string version = res.substr(10);
        std::string summary = applyAll(true);
        queueToast("语言包已更新到 " + version + "，" + summary);
    } else {
        queueToast(res);
    }
}

static void restoreJob(void*) {
    bool expected = false;
    if (!g_jobRunning.compare_exchange_strong(expected, true)) {
        queueToast("已有汉化任务在运行");
        return;
    }
    std::string summary = restoreBackups();
    g_jobRunning = false;
    queueToast(summary);
}

static void openDataFolder() {
    initPaths();
    ensureDir(fs::path(g_dataDir));
    ShellExecuteW(nullptr, L"open", g_dataDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

// ---------------------------------------------------------------------------
// Kerosene addon
// ---------------------------------------------------------------------------

static void KEROSENE_CALL onToggleEnabled(void*, int32_t value) {
    {
        std::lock_guard<std::mutex> lk(g_configMu);
        g_config.enabled = value != 0;
    }
    saveConfig();
    if (!g_kerosene) return;
    if (value) queueToast("自动汉化已开启");
    else queueToast("自动汉化已关闭");
}

static void KEROSENE_CALL onToggleAuto(void*, int32_t value) {
    {
        std::lock_guard<std::mutex> lk(g_configMu);
        g_config.auto_apply = value != 0;
    }
    saveConfig();
    queueToast(value ? "启动时自动应用已开启" : "启动时自动应用已关闭");
}

static void KEROSENE_CALL onToggleForceKero(void*, int32_t value) {
    {
        std::lock_guard<std::mutex> lk(g_configMu);
        g_config.force_kerosene_zh = value != 0;
    }
    saveConfig();
    queueToast(value ? "强制 Kerosene 中文已开启" : "强制 Kerosene 中文已关闭");
}

static void KEROSENE_CALL onActionApply(void*) {
    const KeroseneApiV1* k = g_kerosene;
    if (!k) return;
    if (k->post_job) {
        int32_t rc = k->post_job(k->context, "应用自动汉化语言包", applyJob, nullptr);
        if (rc != KEROSENE_OK) queueToast("任务队列已满，请稍后再试");
    } else {
        queueToast(applyAll(false));
    }
}

static void KEROSENE_CALL onActionUpdate(void*) {
    const KeroseneApiV1* k = g_kerosene;
    if (!k) return;
    if (k->post_job) {
        int32_t rc = k->post_job(k->context, "检查自动汉化语言包更新", updateJob, nullptr);
        if (rc != KEROSENE_OK) queueToast("任务队列已满，请稍后再试");
        else setStatus("正在检查语言包更新...");
    } else {
        queueToast("当前 Kerosene 不支持后台任务");
    }
}

static void KEROSENE_CALL onActionRestore(void*) {
    const KeroseneApiV1* k = g_kerosene;
    if (!k) return;
    if (k->post_job) {
        int32_t rc = k->post_job(k->context, "恢复自动汉化备份", restoreJob, nullptr);
        if (rc != KEROSENE_OK) queueToast("任务队列已满，请稍后再试");
        else setStatus("正在恢复备份...");
    } else {
        queueToast(restoreBackups());
    }
}

static void KEROSENE_CALL onActionOpenFolder(void*) {
    openDataFolder();
}

static void KEROSENE_CALL statusTextFn(void*, char* out, uint32_t capacity) {
    if (!out || capacity == 0) return;
    std::string s = getStatus();
    if (s.size() >= capacity) {
        size_t cut = (size_t)capacity - 1;
        while (cut > 0 && ((unsigned char)s[cut] & 0xC0) == 0x80) cut--;
        s.resize(cut);
    }
    std::memcpy(out, s.c_str(), s.size() + 1);
}

static void KEROSENE_CALL versionTextFn(void*, char* out, uint32_t capacity) {
    if (!out || capacity == 0) return;
    std::string s = getPackVersion();
    if (s.size() >= capacity) s.resize(capacity - 1);
    std::memcpy(out, s.c_str(), s.size() + 1);
}

static void KEROSENE_CALL addonTick(void*, double dt) {
    static double elapsed = 0.0;
    elapsed += dt;
    flushToast(true);

    // Safety net: if the ViceHook script did not run the auto-apply (e.g. load order), do it once shortly after.
    if (!g_autoTried.load() && elapsed > 0.4) {
        bool expected = false;
        if (g_autoTried.compare_exchange_strong(expected, true)) {
            bool doApply = false;
            {
                std::lock_guard<std::mutex> lk(g_configMu);
                doApply = g_config.enabled && g_config.auto_apply;
            }
            if (doApply && !g_jobRunning.load()) {
                const KeroseneApiV1* k = g_kerosene;
                if (k && k->post_job) k->post_job(k->context, "应用自动汉化语言包", applyJob, nullptr);
                else applyAll(true);
            }
        }
    }
}

KEROSENE_ADDON_MANIFEST(MOD_ID, MOD_NAME, MOD_VERSION, 3);

extern "C" {
KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_info(KeroseneAddonInfoV1* out) {
    if (!out) return KEROSENE_BAD_ARG;
    out->abi_major = KEROSENE_ADDON_ABI_MAJOR;
    out->abi_minor = 3;
    std::snprintf(out->id, sizeof out->id, "%s", MOD_ID);
    std::snprintf(out->name, sizeof out->name, "%s", MOD_NAME);
    std::snprintf(out->version, sizeof out->version, "%s", MOD_VERSION);
    return KEROSENE_OK;
}

KEROSENE_EXPORT int32_t KEROSENE_CALL kerosene_addon_init(const KeroseneApiV1* api) {
    if (!api || api->abi_major != KEROSENE_ADDON_ABI_MAJOR) return KEROSENE_UNSUPPORTED_ABI;
    if (!KEROSENE_API_HAS(api, add_hotkey_row)) return KEROSENE_UNSUPPORTED_ABI;

    initPaths();
    loadConfig();

    void* c = api->context;
    const KeroMenu page = api->menu_create(c, MOD_NAME);
    if (!page) return KEROSENE_ERROR;

    g_kerosene = api;

    api->add_header(c, page, "自动汉化语言包 / Auto-ZH");
    g_statusItem = api->add_info(c, page, "状态", "最近一次应用或更新的结果。", statusTextFn, nullptr);
    g_versionItem = api->add_info(c, page, "语言包版本", "当前 mods\\AutoZh\\pack 中的语言包版本。", versionTextFn, nullptr);

    bool enabled, autoApply, forceZh;
    {
        std::lock_guard<std::mutex> lk(g_configMu);
        enabled = g_config.enabled;
        autoApply = g_config.auto_apply;
        forceZh = g_config.force_kerosene_zh;
    }
    api->add_toggle(c, page, "启用自动汉化", "关闭后不会读写任何模组文件，也不会替换游戏文本标签。", enabled ? 1 : 0, onToggleEnabled, nullptr);
    api->add_toggle(c, page, "启动时自动应用", "游戏启动时自动扫描并应用语言包（包括以后新装的模组）。", autoApply ? 1 : 0, onToggleAuto, nullptr);
    api->add_toggle(c, page, "强制 Kerosene 中文", "自动把 Kerosene 的 language 设置为 zh-CN，使其界面与扩展页面显示中文。", forceZh ? 1 : 0, onToggleForceKero, nullptr);
    api->add_header(c, page, "操作");
    api->add_action(c, page, "立即应用语言包", "扫描已安装模组并应用 Kerosene/VISE 词条、文件补丁与游戏文本标签。", onActionApply, nullptr);
    api->add_action(c, page, "检查并更新语言包", "从 GitHub 下载最新社区语言包，然后重新应用。", onActionUpdate, nullptr);
    api->add_action(c, page, "恢复模组原文件备份", "把所有被自动补丁修改过的文件恢复为修改前的备份，并删除新增的覆盖层文件。", onActionRestore, nullptr);
    api->add_action(c, page, "打开数据文件夹", "打开 mods\\AutoZh（语言包、配置与备份记录所在位置）。", onActionOpenFolder, nullptr);

    if (api->register_tick) api->register_tick(c, addonTick, nullptr);
    api->log(c, KEROSENE_LOG_INFO, "addon loaded; page ready");
    return KEROSENE_OK;
}

KEROSENE_EXPORT void KEROSENE_CALL kerosene_addon_shutdown(void) {
    g_kerosene = nullptr;
    g_statusItem = 0;
    g_versionItem = 0;
}
}

// ---------------------------------------------------------------------------
// ViceHook fallback menu + script loop
// ---------------------------------------------------------------------------

static void onMenuApply(int, int, int, void*) {
    std::string summary = applyAll(false);
    showNotification(("自动汉化: " + summary).c_str());
}

static void onMenuUpdate(int, int, int, void*) {
    showNotification("自动汉化: 正在检查语言包更新...");
    std::string res = updatePackAndApply();
    if (res.rfind("UPDATE_OK:", 0) == 0) {
        std::string version = res.substr(10);
        std::string summary = applyAll(false);
        showNotification(("语言包已更新到 " + version + "，" + summary).c_str());
    } else {
        showNotification(("自动汉化: " + res).c_str());
    }
}

static void onMenuRestore(int, int, int, void*) {
    showNotification(("自动汉化: " + restoreBackups()).c_str());
}

static void onMenuOpenFolder(int, int, int, void*) {
    openDataFolder();
}

static void addFallbackItem(int page, const char* label, void (*cb)(int, int, int, void*)) {
    VhMenuItem row{sizeof(VhMenuItem)};
    row.kind = VH_ITEM_ACTION;
    row.label = label;
    row.callback = cb;
    row.ctx = nullptr;
    menuItemAdd(page, &row);
}

static void scriptMain() {
    initPaths();
    loadConfig();
    bool doApply = false;
    {
        std::lock_guard<std::mutex> lk(g_configMu);
        doApply = g_config.enabled && g_config.auto_apply;
    }
    bool expected = false;
    if (doApply && g_autoTried.compare_exchange_strong(expected, true)) {
        applyAll(false);
    }
    // Development / CI hook: test the online pack update without clicking the menu.
    if (_wgetenv(L"GTA6AUTOZH_UPDATE_TEST")) {
        std::string res = updatePackAndApply();
        logMsg("update test: " + res);
        if (res.rfind("UPDATE_OK:", 0) == 0) logMsg("update test apply: " + applyAll(false));
    }
    // Development / CI hook: test restoring backups without clicking the menu.
    if (_wgetenv(L"GTA6AUTOZH_RESTORE_TEST")) {
        logMsg("restore test: " + restoreBackups());
    }

    const int page = menuPageAdd(g_module, MOD_NAME);
    if (page) {
        addFallbackItem(page, "立即应用语言包", onMenuApply);
        addFallbackItem(page, "检查并更新语言包", onMenuUpdate);
        addFallbackItem(page, "恢复模组原文件备份", onMenuRestore);
        addFallbackItem(page, "打开数据文件夹", onMenuOpenFolder);
    }
    logMsg("ViceHook plugin loaded");

    for (;;) {
        flushToast(false); // show queued messages in the corner (ViceHook API, safe on the script thread)
        WAIT(0);
    }
}

// 尽早（ViceHook 加载插件时）在后台线程给 shvi_core.dll 打字体补丁：
// DuoMP 在游戏标题映射后才加载 SHVI，因此必须在脚本 tick（要等十几秒）之前完成写盘。
static DWORD WINAPI earlyFontPatchThread(LPVOID) {
    std::string info;
    if (patchShviFontNames(info)) logMsg("DuoMP 字体: " + info);
    return 0;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
        scriptRegister(module, scriptMain);
        HANDLE th = CreateThread(nullptr, 0, earlyFontPatchThread, nullptr, 0, nullptr);
        if (th) CloseHandle(th);
    } else if (reason == DLL_PROCESS_DETACH) {
        scriptUnregister(module);
    }
    return TRUE;
}
