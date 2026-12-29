// GTA6 Auto-ZH 启动前汉化工具
// 读取与 GTA6AutoZh.asi 相同的社区语言包（pack/manifest.json + packs/*.json），
// 在启动游戏之前直接对用户选择的游戏运行器目录（含 mods / plugins 的那一层）做离线汉化。
// 支持：Kerosene 语言注入、VISE 词条合并、Luau 文件补丁、二进制等长补丁（含 DuoMP duomp.asi/duomp.dll）、
// DuoMP 菜单中文字体修复（shvi_core.dll）。所有被改文件首次修改前备份为 *.autozh.bak，可一键恢复。
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Net;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Web.Script.Serialization;
using System.Windows.Forms;

namespace AutoZhTool
{
    static class Program
    {
        [STAThread]
        static int Main(string[] args)
        {
            if (args.Length >= 2 && args[0].Equals("/apply", StringComparison.OrdinalIgnoreCase))
            {
                try { Console.OutputEncoding = Encoding.UTF8; } catch { }
                Localizer loc = new Localizer(args[1]);
                string result = loc.ApplyAll();
                Console.WriteLine(result);
                Console.WriteLine("LOG:");
                Console.WriteLine(loc.LogText);
                return 0;
            }
            if (args.Length >= 2 && args[0].Equals("/restore", StringComparison.OrdinalIgnoreCase))
            {
                try { Console.OutputEncoding = Encoding.UTF8; } catch { }
                Console.WriteLine(Localizer.Restore(args[1]));
                return 0;
            }
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new MainForm());
            return 0;
        }
    }

    static class PackStore
    {
        public static string ExeDir { get { return AppDomain.CurrentDomain.BaseDirectory; } }
        public static string LocalPackDir { get { return Path.Combine(ExeDir, "pack"); } }
        public static string AppDataDir
        {
            get
            {
                string d = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "GTA6AutoZhTool");
                Directory.CreateDirectory(d);
                return d;
            }
        }
        public static string DownloadPackDir { get { return Path.Combine(AppDataDir, "pack"); } }
        public static string ConfigFile { get { return Path.Combine(AppDataDir, "config.txt"); } }
        public const string RawBase = "https://raw.githubusercontent.com/jerryjackc/gta6-auto-zh/main/pack/";

        public static string FindPackDir()
        {
            if (File.Exists(Path.Combine(DownloadPackDir, "manifest.json"))) return DownloadPackDir;
            if (File.Exists(Path.Combine(LocalPackDir, "manifest.json"))) return LocalPackDir;
            return LocalPackDir;
        }

        public static string GetPackVersion()
        {
            try
            {
                string dir = FindPackDir();
                string mf = Path.Combine(dir, "manifest.json");
                if (!File.Exists(mf)) return "未找到语言包";
                Dictionary<string, object> m = Json.ParseObject(File.ReadAllText(mf, Encoding.UTF8));
                return Json.Str(m, "version", "未知");
            }
            catch { return "未找到语言包"; }
        }

        // 从 GitHub 下载最新语言包到本地 pack 目录，返回 "OK 版本号" 或错误信息。
        public static string UpdateOnline(Action<string> log)
        {
            try
            {
                ServicePointManager.SecurityProtocol = (SecurityProtocolType)3072; // Tls12
                string tmpDir = Path.Combine(AppDataDir, "pack_download");
                if (Directory.Exists(tmpDir)) Directory.Delete(tmpDir, true);
                Directory.CreateDirectory(Path.Combine(tmpDir, "packs"));
                using (WebClient wc = new WebClient())
                {
                    wc.Encoding = Encoding.UTF8;
                    wc.Headers.Add("User-Agent", "GTA6AutoZhTool");
                    string mfText = wc.DownloadString(RawBase + "manifest.json");
                    Dictionary<string, object> m = Json.ParseObject(mfText);
                    string version = Json.Str(m, "version", "");
                    List<object> files = Json.Arr(m, "files");
                    if (files == null) throw new Exception("manifest.json 缺少 files");
                    File.WriteAllText(Path.Combine(tmpDir, "manifest.json"), mfText, new UTF8Encoding(false));
                    int n = 0;
                    foreach (object f in files)
                    {
                        string rel = Convert.ToString(f);
                        if (string.IsNullOrEmpty(rel) || rel.Contains("..")) continue;
                        string dst = Path.Combine(tmpDir, rel.Replace('/', '\\'));
                        Directory.CreateDirectory(Path.GetDirectoryName(dst));
                        if (log != null) log("下载 " + rel + " ...");
                        wc.DownloadFile(RawBase + rel, dst);
                        n++;
                    }
                    // 下载完成后替换本地 pack 目录
                    if (Directory.Exists(DownloadPackDir)) Directory.Delete(DownloadPackDir, true);
                    CopyDir(tmpDir, DownloadPackDir);
                    Directory.Delete(tmpDir, true);
                    return version + "（" + n + " 个文件）";
                }
            }
            catch (Exception ex)
            {
                return "更新失败: " + ex.Message;
            }
        }

        static void CopyDir(string src, string dst)
        {
            Directory.CreateDirectory(dst);
            foreach (string d in Directory.GetDirectories(src))
                CopyDir(d, Path.Combine(dst, Path.GetFileName(d)));
            foreach (string f in Directory.GetFiles(src))
                File.Copy(f, Path.Combine(dst, Path.GetFileName(f)), true);
        }
    }

    static class Json
    {
        static JavaScriptSerializer _s = new JavaScriptSerializer();
        public static Dictionary<string, object> ParseObject(string text)
        {
            string t = text;
            if (t.Length > 0 && t[0] == '\uFEFF') t = t.Substring(1);
            return _s.Deserialize<Dictionary<string, object>>(t);
        }
        public static object ParseAny(string text)
        {
            string t = text;
            if (t.Length > 0 && t[0] == '\uFEFF') t = t.Substring(1);
            return _s.DeserializeObject(t);
        }
        public static string Str(Dictionary<string, object> d, string key, string def)
        {
            if (d == null) return def;
            object v;
            if (!d.TryGetValue(key, out v) || v == null) return def;
            return Convert.ToString(v, System.Globalization.CultureInfo.InvariantCulture);
        }
        public static List<object> Arr(Dictionary<string, object> d, string key)
        {
            object v;
            if (d == null || !d.TryGetValue(key, out v) || v == null) return null;
            if (v is string) return null;
            System.Collections.IEnumerable en = v as System.Collections.IEnumerable;
            if (en == null) return null;
            List<object> list = new List<object>();
            foreach (object o in en) list.Add(o);
            return list;
        }
        public static Dictionary<string, object> Obj(Dictionary<string, object> d, string key)
        {
            object v;
            if (d == null || !d.TryGetValue(key, out v) || v == null) return null;
            return v as Dictionary<string, object>;
        }
        public static bool Flag(Dictionary<string, object> d, string key, bool def)
        {
            object v;
            if (d == null || !d.TryGetValue(key, out v) || v == null) return def;
            if (v is bool) return (bool)v;
            return Convert.ToInt32(v) != 0;
        }
        public static bool HasNumber(Dictionary<string, object> d, string key, out long val)
        {
            val = 0;
            object v;
            if (d == null || !d.TryGetValue(key, out v) || v == null) return false;
            try { val = Convert.ToInt64(v, System.Globalization.CultureInfo.InvariantCulture); return val >= 0; }
            catch { return false; }
        }
        public static string Escape(string s)
        {
            if (s == null) return "";
            StringBuilder sb = new StringBuilder();
            foreach (char c in s)
            {
                switch (c)
                {
                    case '"': sb.Append("\\\""); break;
                    case '\\': sb.Append("\\\\"); break;
                    case '\b': sb.Append("\\b"); break;
                    case '\f': sb.Append("\\f"); break;
                    case '\n': sb.Append("\\n"); break;
                    case '\r': sb.Append("\\r"); break;
                    case '\t': sb.Append("\\t"); break;
                    default:
                        if (c < 32) sb.Append("\\u").Append(((int)c).ToString("x4"));
                        else sb.Append(c);
                        break;
                }
            }
            return sb.ToString();
        }
    }

    class Localizer
    {
        readonly string gameDir;
        readonly string packDir;
        readonly StringBuilder log = new StringBuilder();
        readonly List<string> createdFiles = new List<string>();
        int totalKerosene, totalVise, totalPatch, totalSkipped;

        public Localizer(string gameDir)
        {
            this.gameDir = Path.GetFullPath(gameDir);
            this.packDir = PackStore.FindPackDir();
        }
        public string LogText { get { return log.ToString(); } }

        void Log(string s) { log.AppendLine(s); }

        public static bool LooksLikeGameDir(string dir)
        {
            try
            {
                if (!Directory.Exists(dir)) return false;
                bool hasMods = Directory.Exists(Path.Combine(dir, "mods"));
                if (!hasMods) return false;
                // 运行器根目录典型特征：plugins 目录 / ViceHook.log / Kerosene / GTA6AutoZh.asi / vise.log
                string[] marks = new string[] {
                    "plugins", "mods\\ViceHook.log", "mods\\Kerosene", "mods\\GTA6AutoZh.asi",
                    "vise.log", "vodka-continued.exe", "mods\\duomp", "mods\\x3GPS.dll", "mods\\Multi"
                };
                foreach (string m in marks)
                    if (File.Exists(Path.Combine(dir, m)) || Directory.Exists(Path.Combine(dir, m))) return true;
                return false;
            }
            catch { return false; }
        }

        string Resolve(string rel)
        {
            if (string.IsNullOrEmpty(rel)) return null;
            string norm = rel.Replace('/', '\\');
            if (norm.StartsWith("\\") || Regex.IsMatch(norm, "^[A-Za-z]:")) return null;
            foreach (string part in norm.Split('\\'))
                if (part == "..") return null;
            return Path.Combine(gameDir, norm);
        }

        static byte[] ReadBytes(string path) { return File.ReadAllBytes(path); }
        static bool WriteBytes(string path, byte[] data)
        {
            try
            {
                string dir = Path.GetDirectoryName(path);
                if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
                File.WriteAllBytes(path, data);
                return true;
            }
            catch { return false; }
        }
        static bool BackupOnce(string path)
        {
            try
            {
                if (!File.Exists(path)) return false;
                string bak = path + ".autozh.bak";
                if (!File.Exists(bak)) File.Copy(path, bak, true);
                return true;
            }
            catch { return false; }
        }
        void RecordCreated(string path)
        {
            try
            {
                string rel = path.Substring(gameDir.Length).TrimStart('\\');
                createdFiles.Add(rel);
            }
            catch { }
        }

        public string ApplyAll()
        {
            log.Length = 0;
            totalKerosene = totalVise = totalPatch = totalSkipped = 0;
            if (!LooksLikeGameDir(gameDir))
                return "选择的目录不像是 VODKA 运行器根目录（应包含 mods 和 plugins 文件夹）。";
            string manifestPath = Path.Combine(packDir, "manifest.json");
            if (!File.Exists(manifestPath))
                return "未找到语言包 manifest.json（请把工具目录下的 pack 文件夹放在 exe 旁边，或点“在线更新语言包”）。";
            Dictionary<string, object> manifest = Json.ParseObject(File.ReadAllText(manifestPath, Encoding.UTF8));
            string version = Json.Str(manifest, "version", "未知");
            List<object> files = Json.Arr(manifest, "files");
            Log("语言包版本: " + version + "    游戏目录: " + gameDir);
            if (files == null) return "manifest.json 缺少 files 列表。";
            foreach (object fo in files)
            {
                string rel = Convert.ToString(fo);
                string p = Path.Combine(packDir, rel.Replace('/', '\\'));
                if (!File.Exists(p)) { Log("警告: 缺少语言包文件 " + rel); continue; }
                Dictionary<string, object> pack;
                try { pack = Json.ParseObject(File.ReadAllText(p, Encoding.UTF8)); }
                catch (Exception ex) { Log("警告: 解析失败 " + rel + ": " + ex.Message); continue; }
                string type = Json.Str(pack, "type", "");
                try
                {
                    if (type == "kerosene-locale") ApplyKerosene(pack);
                    else if (type == "vise-locale") ApplyVise(pack);
                    else if (type == "file-patch") ApplyFilePatch(pack);
                    else if (type == "binary-patch") ApplyBinaryPatch(pack);
                    else if (type == "game-labels") { totalSkipped++; Log("跳过 " + Json.Str(pack, "name", "game-labels") + "（游戏文本标签只能由游戏内 Auto-ZH 插件在运行时替换）"); }
                }
                catch (Exception ex) { Log("错误: 应用 " + rel + " 失败: " + ex.Message); }
            }
            PatchShviFonts();
            SaveCreatedList();
            string summary = string.Format("完成: Kerosene +{0} 条, VISE +{1} 条, 补丁 {2} 处, 跳过 {3} 项", totalKerosene, totalVise, totalPatch, totalSkipped);
            Log(summary);
            return summary;
        }

        void SaveCreatedList()
        {
            try
            {
                if (createdFiles.Count == 0) return;
                string dir = Path.Combine(gameDir, "mods\\AutoZh");
                Directory.CreateDirectory(dir);
                File.AppendAllLines(Path.Combine(dir, "tool-created.txt"), createdFiles.ToArray(), new UTF8Encoding(false));
            }
            catch { }
        }

        // ---------------- Kerosene ----------------
        static ulong Fnv1a64(byte[] data)
        {
            ulong h = 14695981039346656037UL;
            foreach (byte b in data) { h ^= b; h *= 1099511628211UL; }
            return h;
        }

        void ApplyKerosene(Dictionary<string, object> pack)
        {
            Dictionary<string, object> strings = Json.Obj(pack, "strings");
            if (strings == null) return;
            string localePath = Path.Combine(gameDir, "mods\\Kerosene\\locales\\zh-CN.ini");
            if (!File.Exists(localePath))
            {
                Log("跳过 Kerosene 词条（未找到 mods\\Kerosene\\locales\\zh-CN.ini）");
                return;
            }
            string content;
            try { content = Encoding.UTF8.GetString(ReadBytes(localePath)); }
            catch (Exception ex) { Log("警告: 无法读取 Kerosene zh-CN.ini: " + ex.Message); return; }
            StringBuilder addition = new StringBuilder();
            int count = 0;
            foreach (KeyValuePair<string, object> kv in strings)
            {
                if (!(kv.Value is string)) continue;
                string en = kv.Key;
                string zh = ((string)kv.Value).Replace("\r", " ").Replace("\n", " ");
                string key = "text." + Fnv1a64(Encoding.UTF8.GetBytes(en)).ToString("X16") + "=";
                if (content.Contains("\n" + key)) continue;
                if (content.StartsWith(key)) continue;
                addition.Append(key).Append(zh).Append('\n');
                count++;
            }
            if (count > 0)
            {
                if (!BackupOnce(localePath)) { Log("警告: 无法备份 Kerosene zh-CN.ini"); return; }
                if (content.Length == 0 || content[content.Length - 1] != '\n') content += "\n";
                content += "# --- GTA6 Auto-ZH 语言包自动注入（可删除本段） ---\n";
                content += addition.ToString();
                if (WriteBytes(localePath, Encoding.UTF8.GetBytes(content))) totalKerosene += count;
                else Log("警告: 无法写入 Kerosene zh-CN.ini");
            }
            Log("Kerosene 词条: 新增 " + count + " 条" + (count == 0 ? "（已是最新）" : ""));

            // 强制 Kerosene 使用简体中文
            string settingsPath = Path.Combine(gameDir, "mods\\Kerosene\\settings.ini");
            if (File.Exists(settingsPath))
            {
                string settings = Encoding.UTF8.GetString(ReadBytes(settingsPath));
                string[] lines = Regex.Split(settings, "(?<=\n)");
                StringBuilder outSb = new StringBuilder();
                bool found = false;
                foreach (string line in lines)
                {
                    if (line.Length == 0) continue;
                    string trimmed = line.TrimEnd('\r', '\n');
                    if (trimmed.StartsWith("language="))
                    {
                        found = true;
                        bool crlf = line.EndsWith("\r\n");
                        outSb.Append("language=zh-CN").Append(crlf ? "\r\n" : "\n");
                    }
                    else outSb.Append(line);
                }
                if (!found)
                {
                    if (outSb.Length > 0 && outSb[outSb.Length - 1] != '\n') outSb.Append('\n');
                    outSb.Append("language=zh-CN\n");
                }
                if (outSb.ToString() != settings)
                {
                    if (BackupOnce(settingsPath)) WriteBytes(settingsPath, Encoding.UTF8.GetBytes(outSb.ToString()));
                }
            }
            else
            {
                RecordCreated(settingsPath);
                WriteBytes(settingsPath, Encoding.UTF8.GetBytes("language=zh-CN\n"));
            }
        }

        // ---------------- VISE ----------------
        static bool JsonHasKey(string json, string key)
        {
            string token = "\"" + Json.Escape(key) + "\"";
            int pos = 0;
            while ((pos = json.IndexOf(token, pos, StringComparison.Ordinal)) >= 0)
            {
                int p = pos + token.Length;
                while (p < json.Length && (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' || json[p] == '\n')) p++;
                if (p < json.Length && json[p] == ':') return true;
                pos += token.Length;
            }
            return false;
        }

        void ApplyVise(Dictionary<string, object> pack)
        {
            Dictionary<string, object> strings = Json.Obj(pack, "strings");
            if (strings == null) return;
            string localePath = Path.Combine(gameDir, "plugins\\locales\\zh-CN.json");
            if (!File.Exists(localePath))
            {
                Log("跳过 VISE 词条（未找到 plugins\\locales\\zh-CN.json）");
                return;
            }
            string content = Encoding.UTF8.GetString(ReadBytes(localePath));
            StringBuilder addition = new StringBuilder();
            int count = 0;
            foreach (KeyValuePair<string, object> kv in strings)
            {
                if (!(kv.Value is string)) continue;
                if (JsonHasKey(content, kv.Key)) continue;
                if (addition.Length > 0) addition.Append(',');
                addition.Append('"').Append(Json.Escape(kv.Key)).Append("\":\"").Append(Json.Escape((string)kv.Value)).Append('"');
                count++;
            }
            if (count == 0) { Log("VISE 词条: 无需新增（已是最新）"); return; }
            int last = content.LastIndexOf('}');
            if (last < 0) { Log("警告: VISE zh-CN.json 格式异常"); return; }
            string head = content.Substring(0, last).TrimEnd(' ', '\t', '\r', '\n');
            string tail = content.Substring(last + 1);
            if (!(head.Length > 0 && head[head.Length - 1] == '{')) head += ",";
            string merged = head + addition.ToString() + "}" + tail;
            // 验证 JSON 合法性
            try { Json.ParseAny(merged); }
            catch (Exception ex) { Log("警告: VISE zh-CN.json 合并结果无效，已跳过: " + ex.Message); return; }
            if (!BackupOnce(localePath)) { Log("警告: 无法备份 VISE zh-CN.json"); return; }
            if (WriteBytes(localePath, Encoding.UTF8.GetBytes(merged))) { totalVise += count; Log("VISE 词条: 新增 " + count + " 条"); }
            else Log("警告: 无法写入 VISE zh-CN.json");
        }

        // ---------------- file-patch ----------------
        static bool ReplaceFlexible(ref string content, string from, string to, bool replaceAll)
        {
            if (string.IsNullOrEmpty(from)) return false;
            for (int variant = 0; variant < 2; variant++)
            {
                string f = variant == 0 ? from : from.Replace("\n", "\r\n");
                string t = variant == 0 ? to : to.Replace("\n", "\r\n");
                int pos = content.IndexOf(f, StringComparison.Ordinal);
                if (pos < 0) continue;
                if (replaceAll)
                {
                    while (pos >= 0)
                    {
                        content = content.Substring(0, pos) + t + content.Substring(pos + f.Length);
                        pos = content.IndexOf(f, pos + t.Length, StringComparison.Ordinal);
                    }
                }
                else content = content.Substring(0, pos) + t + content.Substring(pos + f.Length);
                return true;
            }
            return false;
        }

        bool DetectPass(Dictionary<string, object> pack, out string skippedAt)
        {
            skippedAt = null;
            List<object> detect = Json.Arr(pack, "detect");
            if (detect == null) return true;
            foreach (object d in detect)
            {
                string rel = Convert.ToString(d);
                string p = Resolve(rel);
                if (p == null || !File.Exists(p)) { skippedAt = rel; return false; }
            }
            return true;
        }

        void ApplyFilePatch(Dictionary<string, object> pack)
        {
            string name = Json.Str(pack, "name", Json.Str(pack, "id", "file-patch"));
            string skippedAt;
            if (!DetectPass(pack, out skippedAt)) { totalSkipped++; Log("跳过 " + name + "（未检测到 " + skippedAt + "）"); return; }
            int count = 0;
            List<object> files = Json.Arr(pack, "files");
            if (files != null)
            {
                foreach (object fo in files)
                {
                    Dictionary<string, object> f = fo as Dictionary<string, object>;
                    if (f == null) continue;
                    string rel = Json.Str(f, "path", "");
                    string content = Json.Str(f, "content", "");
                    string target = Resolve(rel);
                    if (target == null || rel.Length == 0) continue;
                    bool exists = File.Exists(target);
                    if (exists)
                    {
                        string existing = Encoding.UTF8.GetString(ReadBytes(target));
                        if (existing == content) continue;
                        if (!BackupOnce(target)) { Log("警告: 无法备份 " + rel); continue; }
                    }
                    else RecordCreated(target);
                    if (WriteBytes(target, Encoding.UTF8.GetBytes(content))) count++;
                    else Log("警告: 无法写入 " + rel);
                }
            }
            List<object> patches = Json.Arr(pack, "patches");
            if (patches != null)
            {
                foreach (object po in patches)
                {
                    Dictionary<string, object> patch = po as Dictionary<string, object>;
                    if (patch == null) continue;
                    string rel = Json.Str(patch, "path", "");
                    string from = Json.Str(patch, "from", "");
                    string to = Json.Str(patch, "to", "");
                    bool all = Json.Flag(patch, "all", false);
                    if (rel.Length == 0 || from.Length == 0) continue;
                    string target = Resolve(rel);
                    if (target == null || !File.Exists(target)) { Log("警告: 未找到待修改文件 " + rel); continue; }
                    string content = Encoding.UTF8.GetString(ReadBytes(target));
                    if (to.Length > 0 && content.IndexOf(to, StringComparison.Ordinal) >= 0) continue;
                    string original = content;
                    bool ok = ReplaceFlexible(ref content, from, to, all);
                    if (!ok)
                    {
                        if (content.IndexOf(to, StringComparison.Ordinal) < 0) Log("提示: 补丁未匹配（模组版本可能不同） " + rel);
                        continue;
                    }
                    if (content == original) continue;
                    if (!BackupOnce(target)) { Log("警告: 无法备份 " + rel); continue; }
                    if (WriteBytes(target, Encoding.UTF8.GetBytes(content))) count++;
                    else Log("警告: 无法写入 " + rel);
                }
            }
            if (count > 0) totalPatch += count;
            Log((count > 0 ? "已应用 " : "无需修改 ") + name + "（" + count + " 处）");
        }

        // ---------------- binary-patch ----------------
        static byte[] B64(string s)
        {
            if (string.IsNullOrEmpty(s)) return new byte[0];
            return Convert.FromBase64String(s);
        }
        static int IndexOfBytes(byte[] hay, byte[] needle, int start)
        {
            if (needle.Length == 0) return -1;
            int end = hay.Length - needle.Length;
            for (int i = start; i <= end; i++)
            {
                bool ok = true;
                for (int j = 0; j < needle.Length; j++) { if (hay[i + j] != needle[j]) { ok = false; break; } }
                if (ok) return i;
            }
            return -1;
        }
        static int IndexOfBytes(byte[] hay, byte[] needle) { return IndexOfBytes(hay, needle, 0); }

        class BinRule { public bool HasOffset; public long Offset; public byte[] From; public byte[] To; }

        void ApplyBinaryPatch(Dictionary<string, object> pack)
        {
            string name = Json.Str(pack, "name", Json.Str(pack, "id", "binary-patch"));
            string skippedAt;
            if (!DetectPass(pack, out skippedAt)) { totalSkipped++; Log("跳过 " + name + "（未检测到 " + skippedAt + "）"); return; }
            List<object> patches = Json.Arr(pack, "patches");
            if (patches == null) return;
            bool memoryOnly = Json.Flag(pack, "memory_only", false);

            // 按路径分组，保持出现顺序
            List<string> order = new List<string>();
            Dictionary<string, List<BinRule>> byPath = new Dictionary<string, List<BinRule>>();
            foreach (object po in patches)
            {
                Dictionary<string, object> p = po as Dictionary<string, object>;
                if (p == null) continue;
                string rel = Json.Str(p, "path", "");
                string from64 = Json.Str(p, "from_base64", "");
                string to64 = Json.Str(p, "to_base64", "");
                if (rel.Length == 0 || from64.Length == 0 || to64.Length == 0) continue;
                BinRule r = new BinRule();
                try { r.From = B64(from64); r.To = B64(to64); }
                catch { Log("警告: 二进制补丁 base64 无效: " + rel); continue; }
                if (r.From.Length == 0 || r.From.Length != r.To.Length) { Log("警告: 二进制补丁长度不一致，已跳过: " + rel); continue; }
                long off;
                if (Json.HasNumber(p, "offset", out off)) { r.HasOffset = true; r.Offset = off; }
                if (!byPath.ContainsKey(rel)) { byPath[rel] = new List<BinRule>(); order.Add(rel); }
                byPath[rel].Add(r);
            }
            int total = 0;
            foreach (string rel in order)
            {
                int n = PatchOneBinary(rel, byPath[rel], memoryOnly);
                if (n > 0) total += n;
            }
            if (total > 0) totalPatch += total;
            Log((total > 0 ? "已应用 " : "无需修改/不匹配 ") + name + "（" + total + " 处）");
        }

        int PatchOneBinary(string rel, List<BinRule> rules, bool mirrorDll)
        {
            string target = Resolve(rel);
            if (target == null || !File.Exists(target)) { Log("警告: 未找到待修改文件 " + rel); return 0; }
            string content;
            try { content = AsLatin1(ReadBytes(target)); }
            catch (Exception ex) { Log("警告: 无法读取 " + rel + ": " + ex.Message); return 0; }
            int applied = 0;
            int mismatches = 0;
            foreach (BinRule r in rules)
            {
                string from = AsLatin1(r.From);
                string to = AsLatin1(r.To);
                if (r.HasOffset)
                {
                    if (r.Offset + from.Length > content.Length) { mismatches++; continue; }
                    string seg = content.Substring((int)r.Offset, from.Length);
                    if (seg == from) { content = content.Substring(0, (int)r.Offset) + to + content.Substring((int)r.Offset + from.Length); applied++; }
                    else if (seg == to) { }
                    else mismatches++;
                }
                else
                {
                    int hasTo = content.IndexOf(to, StringComparison.Ordinal);
                    int hasFrom = content.IndexOf(from, StringComparison.Ordinal);
                    if (hasTo >= 0 && hasFrom < 0) continue;
                    if (hasFrom < 0) { mismatches++; continue; }
                    int pos = hasFrom;
                    while (pos >= 0)
                    {
                        content = content.Substring(0, pos) + to + content.Substring(pos + from.Length);
                        applied++;
                        pos = content.IndexOf(from, pos + to.Length, StringComparison.Ordinal);
                    }
                }
            }
            if (applied == 0)
            {
                if (mismatches > 0) Log("提示: " + rel + " 有 " + mismatches + " 条补丁未匹配（模组版本可能不同或已汉化）");
                return 0;
            }
            if (IsLocked(target))
            {
                Log("警告: " + rel + " 正被占用（请先完全关闭游戏再运行本工具）");
                return 0;
            }
            if (!BackupOnce(target)) { Log("警告: 无法备份 " + rel); return 0; }
            if (!WriteBytes(target, Latin1.GetBytes(content))) { Log("警告: 无法写入 " + rel); return 0; }
            Log("已修改: " + rel + "（" + applied + " 处）");
            // DuoMP：duomp.asi 与 duomp.dll 必须保持字节一致，启动器才认为模组完整。
            if (mirrorDll)
            {
                string dllRel = "mods/duomp.dll";
                string dllPath = Resolve(dllRel);
                if (File.Exists(dllPath))
                {
                    try
                    {
                        string dll = AsLatin1(ReadBytes(dllPath));
                        int dn = 0;
                        foreach (BinRule r in rules)
                        {
                            if (r.HasOffset) continue;
                            string from = AsLatin1(r.From);
                            string to = AsLatin1(r.To);
                            int pos = dll.IndexOf(from, StringComparison.Ordinal);
                            while (pos >= 0)
                            {
                                dll = dll.Substring(0, pos) + to + dll.Substring(pos + from.Length);
                                dn++;
                                pos = dll.IndexOf(from, pos + to.Length, StringComparison.Ordinal);
                            }
                        }
                        if (dn > 0)
                        {
                            if (BackupOnce(dllPath) && WriteBytes(dllPath, Latin1.GetBytes(dll))) Log("已同步修改: " + dllRel + "（" + dn + " 处，保持与 duomp.asi 一致）");
                            else Log("警告: 无法写入 " + dllRel);
                        }
                    }
                    catch (Exception ex) { Log("警告: 同步修改 duomp.dll 失败: " + ex.Message); }
                }
            }
            return applied;
        }

        static readonly Encoding Latin1 = Encoding.GetEncoding(28591);
        static string AsLatin1(byte[] b) { return Latin1.GetString(b); }

        static bool SameAt(byte[] data, byte[] pat, int off)
        {
            if (off < 0 || off + pat.Length > data.Length) return false;
            for (int i = 0; i < pat.Length; i++) if (data[off + i] != pat[i]) return false;
            return true;
        }

        static bool IsLocked(string path)
        {
            try
            {
                using (FileStream fs = new FileStream(path, FileMode.Open, FileAccess.ReadWrite, FileShare.None)) { }
                return false;
            }
            catch { return true; }
        }

        // ---------------- DuoMP SHVI 中文字体 ----------------
        void PatchShviFonts()
        {
            string shvi = Path.Combine(gameDir, "mods\\duomp\\shvi\\shvi_core.dll");
            if (!File.Exists(shvi)) return;
            string winFonts = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), "Fonts");
            string reg = PickFont(winFonts, new string[] { "Deng.ttf", "simhei.ttf", "msyh.ttc", "simsun.ttc", "Dengb.ttf", "msyhbd.ttc" }, 11);
            string bold = PickFont(winFonts, new string[] { "Dengb.ttf", "Deng.ttf", "simhei.ttf", "msyhbd.ttc", "msyh.ttc", "simsun.ttc" }, 12);
            string disp = PickFont(winFonts, new string[] { "Dengb.ttf", "Deng.ttf", "simhei.ttf", "msyhbd.ttc", "msyh.ttc", "simsun.ttc" }, 14);
            if (reg == "" || bold == "" || disp == "") { Log("提示: 系统未找到可用的中文字体（Deng.ttf/simhei.ttf/msyh.ttc），跳过 DuoMP 字体修复"); return; }
            byte[] data = ReadBytes(shvi);
            string[][] map = new string[][] { new string[] { "segoeui.ttf", reg }, new string[] { "segoeuib.ttf", bold }, new string[] { "bahnschrift.ttf", disp } };
            bool changed = false;
            StringBuilder applied = new StringBuilder();
            foreach (string[] pair in map)
            {
                byte[] from = Encoding.ASCII.GetBytes(pair[0] + "\0");
                byte[] to = new byte[from.Length];
                byte[] name = Encoding.ASCII.GetBytes(pair[1] + "\0");
                Buffer.BlockCopy(name, 0, to, 0, Math.Min(name.Length, to.Length));
                int pos = IndexOfBytes(data, from);
                if (pos < 0)
                {
                    if (IndexOfBytes(data, Encoding.ASCII.GetBytes(pair[1] + "\0")) >= 0) applied.Append(pair[0]).Append("→").Append(pair[1]).Append(' ');
                    continue;
                }
                while (pos >= 0)
                {
                    Buffer.BlockCopy(to, 0, data, pos, to.Length);
                    changed = true;
                    pos = IndexOfBytes(data, from, pos + to.Length);
                }
                applied.Append(pair[0]).Append("→").Append(pair[1]).Append(' ');
            }
            if (!changed)
            {
                if (applied.Length > 0) Log("DuoMP 菜单字体已指向: " + applied.ToString());
                return;
            }
            if (IsLocked(shvi)) { Log("警告: shvi_core.dll 正被占用，请先完全关闭游戏"); return; }
            if (!BackupOnce(shvi)) { Log("警告: 无法备份 shvi_core.dll"); return; }
            if (WriteBytes(shvi, data)) Log("已修复 DuoMP 菜单中文字体: " + applied.ToString());
            else Log("警告: 无法写入 shvi_core.dll");
        }

        static string PickFont(string fontDir, string[] cands, int maxLen)
        {
            foreach (string c in cands)
            {
                if (c.Length > maxLen) continue;
                if (File.Exists(Path.Combine(fontDir, c))) return c;
            }
            return "";
        }

        // ---------------- 恢复备份 ----------------
        public static string Restore(string gameDir)
        {
            int restored = 0, removed = 0, failed = 0;
            StringBuilder sb = new StringBuilder();
            foreach (string sub in new string[] { "mods", "plugins" })
            {
                string root = Path.Combine(gameDir, sub);
                if (!Directory.Exists(root)) continue;
                string[] baks = Directory.GetFiles(root, "*.autozh.bak", SearchOption.AllDirectories);
                foreach (string bak in baks)
                {
                    string target = bak.Substring(0, bak.Length - ".autozh.bak".Length);
                    try
                    {
                        if (File.Exists(target)) { File.SetAttributes(target, FileAttributes.Normal); File.Copy(bak, target, true); }
                        else { File.Copy(bak, target, true); }
                        File.Delete(bak);
                        restored++;
                        sb.AppendLine("已恢复: " + target.Substring(gameDir.Length).TrimStart('\\'));
                    }
                    catch (Exception ex) { failed++; sb.AppendLine("恢复失败: " + target + " (" + ex.Message + ")"); }
                }
            }
            string created = Path.Combine(gameDir, "mods\\AutoZh\\tool-created.txt");
            if (File.Exists(created))
            {
                foreach (string line in File.ReadAllLines(created))
                {
                    string rel = line.Trim();
                    if (rel.Length == 0) continue;
                    string p = Path.Combine(gameDir, rel);
                    try { if (File.Exists(p)) { File.Delete(p); removed++; sb.AppendLine("已删除新增文件: " + rel); } }
                    catch { failed++; }
                }
                try { File.Delete(created); } catch { }
            }
            string summary = "恢复完成: 还原 " + restored + " 个文件, 删除新增 " + removed + " 个" + (failed > 0 ? ", 失败 " + failed + " 个" : "");
            return sb.ToString() + summary;
        }
    }

    class MainForm : Form
    {
        TextBox txtDir;
        Button btnBrowse, btnDetect, btnUpdate, btnApply, btnRestore;
        Label lblPack, lblDetect;
        TextBox txtLog;
        readonly string[] knownFonts = new string[] { "Deng.ttf", "Dengb.ttf", "simhei.ttf", "msyh.ttc" };

        public MainForm()
        {
            Text = "GTA6 Auto-ZH 启动前汉化工具 v1.0";
            Width = 900;
            Height = 640;
            StartPosition = FormStartPosition.CenterScreen;
            Font = new Font("Microsoft YaHei UI", 9.5f);
            MinimumSize = new Size(760, 480);

            Label lbl1 = new Label();
            lbl1.Text = "游戏目录（VODKA 运行器根目录，即包含 mods 和 plugins 文件夹的那一层）：";
            lbl1.Location = new Point(14, 14);
            lbl1.AutoSize = true;

            txtDir = new TextBox();
            txtDir.Location = new Point(16, 40);
            txtDir.Width = 640;
            txtDir.Anchor = AnchorStyles.Top | AnchorStyles.Left | AnchorStyles.Right;

            btnBrowse = new Button();
            btnBrowse.Text = "浏览选择...";
            btnBrowse.Location = new Point(664, 38);
            btnBrowse.Width = 100;
            btnBrowse.Anchor = AnchorStyles.Top | AnchorStyles.Right;
            btnBrowse.Click += delegate { BrowseDir(); };

            btnDetect = new Button();
            btnDetect.Text = "自动检测";
            btnDetect.Location = new Point(772, 38);
            btnDetect.Width = 100;
            btnDetect.Anchor = AnchorStyles.Top | AnchorStyles.Right;
            btnDetect.Click += delegate { AutoDetect(); };

            lblDetect = new Label();
            lblDetect.Location = new Point(16, 70);
            lblDetect.AutoSize = true;
            lblDetect.ForeColor = Color.DimGray;
            lblDetect.Text = "尚未选择目录";

            lblPack = new Label();
            lblPack.Location = new Point(16, 96);
            lblPack.AutoSize = true;
            lblPack.Text = "语言包版本: " + PackStore.GetPackVersion();

            btnUpdate = new Button();
            btnUpdate.Text = "在线更新语言包";
            btnUpdate.Location = new Point(16, 122);
            btnUpdate.Width = 130;
            btnUpdate.Click += delegate { DoUpdate(); };

            btnApply = new Button();
            btnApply.Text = "开始汉化（启动游戏前）";
            btnApply.Location = new Point(156, 120);
            btnApply.Width = 190;
            btnApply.Height = 30;
            btnApply.BackColor = Color.FromArgb(46, 125, 50);
            btnApply.ForeColor = Color.White;
            btnApply.FlatStyle = FlatStyle.Flat;
            btnApply.Click += delegate { DoApply(); };

            btnRestore = new Button();
            btnRestore.Text = "恢复备份（还原为原文件）";
            btnRestore.Location = new Point(356, 120);
            btnRestore.Width = 190;
            btnRestore.Height = 30;
            btnRestore.Click += delegate { DoRestore(); };

            txtLog = new TextBox();
            txtLog.Multiline = true;
            txtLog.ReadOnly = true;
            txtLog.ScrollBars = ScrollBars.Both;
            txtLog.WordWrap = false;
            txtLog.Font = new Font("Consolas", 9.5f);
            txtLog.Location = new Point(16, 160);
            txtLog.Width = 856;
            txtLog.Height = 430;
            txtLog.Anchor = AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right;
            txtLog.BackColor = Color.FromArgb(20, 20, 24);
            txtLog.ForeColor = Color.Gainsboro;

            Controls.AddRange(new Control[] { lbl1, txtDir, btnBrowse, btnDetect, lblDetect, lblPack, btnUpdate, btnApply, btnRestore, txtLog });

            Load += delegate
            {
                string saved = "";
                try { if (File.Exists(PackStore.ConfigFile)) saved = File.ReadAllText(PackStore.ConfigFile, Encoding.UTF8).Trim(); }
                catch { }
                if (saved.Length > 0 && Directory.Exists(saved)) { txtDir.Text = saved; UpdateDetectLabel(); }
                else if (!Directory.Exists(PackStore.LocalPackDir) && PackStore.GetPackVersion() == "未找到语言包")
                    AppendLog("提示: 工具目录下没有 pack 文件夹，请点击“在线更新语言包”下载最新语言包（需要联网）。");
            };
        }

        void AppendLog(string s)
        {
            txtLog.AppendText("[" + DateTime.Now.ToString("HH:mm:ss") + "] " + s + "\r\n");
        }

        void SaveConfig()
        {
            try { File.WriteAllText(PackStore.ConfigFile, txtDir.Text.Trim(), new UTF8Encoding(false)); }
            catch { }
        }

        void BrowseDir()
        {
            using (FolderBrowserDialog dlg = new FolderBrowserDialog())
            {
                dlg.Description = "请选择 VODKA 运行器根目录（包含 mods 和 plugins 文件夹的那一层，例如 D:\\XDGameBox\\Download\\Vodka Continued）";
                if (Directory.Exists(txtDir.Text.Trim())) dlg.SelectedPath = txtDir.Text.Trim();
                if (dlg.ShowDialog(this) == DialogResult.OK)
                {
                    txtDir.Text = dlg.SelectedPath;
                    SaveConfig();
                    UpdateDetectLabel();
                }
            }
        }

        void AutoDetect()
        {
            // 尝试从已选目录、桌面/开始菜单快捷方式、常见目录中查找
            List<string> cands = new List<string>();
            if (txtDir.Text.Trim().Length > 0) cands.Add(txtDir.Text.Trim());
            foreach (string drive in new string[] { "C:\\", "D:\\", "E:\\" })
            {
                foreach (string sub in new string[] {
                    "XDGameBox\\Download\\Vodka Continued", "Games\\Vodka Continued", "Vodka Continued",
                    "XDGameBox\\Download\\Vodka", "Program Files\\Vodka Continued" })
                {
                    try { if (Directory.Exists(Path.Combine(drive, sub))) cands.Add(Path.Combine(drive, sub)); } catch { }
                }
            }
            foreach (string c in cands)
            {
                if (Localizer.LooksLikeGameDir(c)) { txtDir.Text = c; SaveConfig(); UpdateDetectLabel(); AppendLog("已自动检测到游戏目录: " + c); return; }
            }
            AppendLog("未自动找到游戏目录，请点“浏览选择...”手动选择包含 mods 和 plugins 的那一层文件夹。");
        }

        void UpdateDetectLabel()
        {
            string dir = txtDir.Text.Trim();
            if (!Localizer.LooksLikeGameDir(dir)) { lblDetect.Text = "目录无效：请选择包含 mods 和 plugins 的 VODKA 运行器根目录"; lblDetect.ForeColor = Color.Firebrick; return; }
            List<string> found = new List<string>();
            if (File.Exists(Path.Combine(dir, "mods\\Kerosene\\locales\\zh-CN.ini"))) found.Add("Kerosene");
            if (File.Exists(Path.Combine(dir, "plugins\\locales\\zh-CN.json"))) found.Add("VISE");
            if (File.Exists(Path.Combine(dir, "mods\\x3GPS.dll"))) found.Add("x3GPS");
            if (File.Exists(Path.Combine(dir, "mods\\Florinida FR.dll"))) found.Add("Florinida FR");
            if (File.Exists(Path.Combine(dir, "plugins\\VIronMan.asi"))) found.Add("VIronMan");
            if (File.Exists(Path.Combine(dir, "mods\\duomp\\shvi\\plugins\\duomp.asi"))) found.Add("DuoMP");
            if (File.Exists(Path.Combine(dir, "scripts\\bhm.luau"))) found.Add("Bank Heist");
            if (File.Exists(Path.Combine(dir, "scripts\\Redline.luau"))) found.Add("Redline");
            lblDetect.ForeColor = Color.DarkGreen;
            lblDetect.Text = "已检测到 (" + found.Count + "): " + (found.Count > 0 ? string.Join(" / ", found.ToArray()) : "无已知可汉化模组");
        }

        void DoUpdate()
        {
            btnUpdate.Enabled = false;
            AppendLog("正在从 GitHub 检查并更新语言包...");
            Application.DoEvents();
            string r = PackStore.UpdateOnline(delegate(string m) { AppendLog(m); Application.DoEvents(); });
            lblPack.Text = "语言包版本: " + PackStore.GetPackVersion();
            if (r.StartsWith("更新失败")) AppendLog(r);
            else AppendLog("语言包已更新到 " + r);
            btnUpdate.Enabled = true;
        }

        void DoApply()
        {
            string dir = txtDir.Text.Trim();
            if (!Localizer.LooksLikeGameDir(dir)) { MessageBox.Show(this, "请先选择正确的游戏目录（包含 mods 和 plugins 的 VODKA 运行器根目录）。", "目录无效", MessageBoxButtons.OK, MessageBoxIcon.Warning); return; }
            SaveConfig();
            // 检查游戏是否在运行
            string[] procs = new string[] { "game_scarlett_master", "vodka-continued" };
            foreach (string pn in procs)
            {
                Process[] ps = Process.GetProcessesByName(pn);
                if (ps.Length > 0) { MessageBox.Show(this, "检测到游戏正在运行，请先完全退出游戏后再运行本工具。", "游戏正在运行", MessageBoxButtons.OK, MessageBoxIcon.Warning); return; }
            }
            btnApply.Enabled = false;
            AppendLog("==========================================");
            AppendLog("开始启动前汉化...");
            Application.DoEvents();
            try
            {
                Localizer loc = new Localizer(dir);
                string summary = loc.ApplyAll();
                string[] lines = loc.LogText.Replace("\r", "").Split('\n');
                foreach (string l in lines) if (l.Trim().Length > 0) AppendLog(l);
                AppendLog(">>> " + summary);
                MessageBox.Show(this, summary + "\r\n\r\n现在可以正常启动游戏了（若之前装过 DuoMP，请确保 DuoMP 启动器显示“准备就绪”）。", "汉化完成", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
            catch (Exception ex)
            {
                AppendLog("发生错误: " + ex.ToString());
                MessageBox.Show(this, "汉化出错: " + ex.Message, "错误", MessageBoxButtons.OK, MessageBoxIcon.Error);
            }
            btnApply.Enabled = true;
        }

        void DoRestore()
        {
            string dir = txtDir.Text.Trim();
            if (!Localizer.LooksLikeGameDir(dir)) { MessageBox.Show(this, "请先选择正确的游戏目录。", "目录无效", MessageBoxButtons.OK, MessageBoxIcon.Warning); return; }
            if (MessageBox.Show(this, "将把所有 *.autozh.bak 备份还原为原文件，并删除本工具新增的文件。确定继续？", "恢复备份", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) return;
            AppendLog("==========================================");
            AppendLog(Localizer.Restore(dir));
        }
    }
}
