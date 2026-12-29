// GTA6 Auto-ZH 启动前汉化工具（Rust 版）
// 读取与游戏内自动汉化模组 GTA6 Auto-ZH 相同的社区语言包（pack/manifest.json + packs/*.json），
// 在启动游戏之前直接对用户选择的游戏运行器目录（含 mods / plugins 的那一层）做离线汉化。
// 目的：避免游戏内注入时机/文件占用导致的汉化失败，进入游戏前就把文件直接改好。
//
// 支持：Kerosene 词条注入、VISE 词条合并、Luau 文件补丁、二进制等长补丁（x3GPS / Florinida FR / VIronMan /
// DuoMP duomp.asi + duomp.dll 同步修改）、DuoMP 菜单中文字体修复（shvi_core.dll）。
// 所有被改文件首次修改前备份为 *.autozh.bak，可一键恢复。语言包可在线从 Gitee / GitHub 更新。

#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::fs;
use std::io::{Read, Write};
use std::path::{Path, PathBuf};

const APP_NAME: &str = "GTA6 Auto-ZH 启动前汉化工具";
const APP_VERSION: &str = "2.0.0";
const PACK_RAW_BASES: &[&str] = &[
    "https://gitee.com/jerryjackc/gta6-auto-zh/raw/main/pack/",
    "https://raw.githubusercontent.com/jerryjackc/gta6-auto-zh/main/pack/",
];

// ---------------------------------------------------------------------------
// 基础工具
// ---------------------------------------------------------------------------

fn exe_dir() -> PathBuf {
    std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(|p| p.to_path_buf()))
        .unwrap_or_else(|| PathBuf::from("."))
}

fn appdata_dir() -> PathBuf {
    let base = std::env::var_os("APPDATA")
        .map(PathBuf::from)
        .unwrap_or_else(|| exe_dir());
    let d = base.join("GTA6AutoZhTool");
    let _ = fs::create_dir_all(&d);
    d
}

fn local_pack_dir() -> PathBuf {
    exe_dir().join("pack")
}
fn downloaded_pack_dir() -> PathBuf {
    appdata_dir().join("pack")
}
fn config_file() -> PathBuf {
    appdata_dir().join("config.txt")
}

/// 优先使用在线更新下载到 AppData 的语言包，其次用 exe 旁边的 pack。
fn find_pack_dir() -> PathBuf {
    let dl = downloaded_pack_dir();
    if dl.join("manifest.json").is_file() {
        return dl;
    }
    local_pack_dir()
}

fn windows_fonts_dir() -> PathBuf {
    let win = std::env::var_os("WINDIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from(r"C:\Windows"));
    win.join("Fonts")
}

fn pack_version() -> String {
    let mf = find_pack_dir().join("manifest.json");
    match fs::read_to_string(&mf).ok().and_then(|t| serde_json::from_str::<serde_json::Value>(&t).ok()) {
        Some(v) => v["version"].as_str().unwrap_or("未知").to_string(),
        None => "未找到语言包".to_string(),
    }
}

fn is_game_running() -> bool {
    let out = std::process::Command::new("tasklist").output();
    if let Ok(o) = out {
        let s = String::from_utf8_lossy(&o.stdout).to_lowercase();
        if s.contains("game_scarlett_master") || s.contains("vodka-continued.exe") {
            return true;
        }
    }
    false
}

fn looks_like_game_dir(dir: &Path) -> bool {
    if !dir.is_dir() || !dir.join("mods").is_dir() {
        return false;
    }
    let marks = [
        "plugins",
        "mods/ViceHook.log",
        "mods/Kerosene",
        "mods/GTA6AutoZh.asi",
        "vise.log",
        "vodka-continued.exe",
        "mods/duomp",
        "mods/x3GPS.dll",
        "mods/Multi",
    ];
    marks.iter().any(|m| dir.join(m).exists())
}

fn resolve_rel(game_dir: &Path, rel: &str) -> Option<PathBuf> {
    if rel.is_empty() {
        return None;
    }
    let norm = rel.replace('/', "\\");
    if norm.starts_with('\\') || norm.starts_with('/') {
        return None;
    }
    let b = norm.as_bytes();
    if b.len() >= 2 && b[1] == b':' {
        return None;
    }
    for part in norm.split('\\') {
        if part == ".." {
            return None;
        }
    }
    Some(game_dir.join(norm))
}

fn fnv1a64(data: &[u8]) -> u64 {
    let mut h: u64 = 14695981039346656037;
    for &b in data {
        h ^= b as u64;
        h = h.wrapping_mul(1099511628211);
    }
    h
}

fn is_locked(path: &Path) -> bool {
    match fs::OpenOptions::new().read(true).write(true).open(path) {
        Ok(_) => false,
        Err(_) => true,
    }
}

fn backup_once(path: &Path) -> bool {
    let mut bak = path.as_os_str().to_os_string();
    bak.push(".autozh.bak");
    let bak = PathBuf::from(bak);
    if !path.is_file() {
        return false;
    }
    if !bak.exists() && fs::copy(path, &bak).is_err() {
        return false;
    }
    true
}

fn json_str<'a>(v: &'a serde_json::Value, key: &str, def: &'a str) -> &'a str {
    v.get(key).and_then(|x| x.as_str()).unwrap_or(def)
}

struct BinRule {
    has_offset: bool,
    offset: usize,
    from: Vec<u8>,
    to: Vec<u8>,
}

// ---------------------------------------------------------------------------
// 汉化核心
// ---------------------------------------------------------------------------

pub struct Localizer {
    pub game_dir: PathBuf,
    pub pack_dir: PathBuf,
    pub log: String,
    created: Vec<String>,
    total_kerosene: usize,
    total_vise: usize,
    total_patch: usize,
    total_skipped: usize,
}

impl Localizer {
    pub fn new(game_dir: &Path) -> Self {
        Localizer {
            game_dir: game_dir.to_path_buf(),
            pack_dir: find_pack_dir(),
            log: String::new(),
            created: Vec::new(),
            total_kerosene: 0,
            total_vise: 0,
            total_patch: 0,
            total_skipped: 0,
        }
    }

    fn log(&mut self, s: &str) {
        self.log.push_str(s);
        self.log.push('\n');
    }

    fn record_created(&mut self, path: &Path) {
        if let Ok(rel) = path.strip_prefix(&self.game_dir) {
            self.created.push(rel.to_string_lossy().to_string());
        }
    }

    pub fn apply_all(&mut self) -> String {
        self.log.clear();
        self.total_kerosene = 0;
        self.total_vise = 0;
        self.total_patch = 0;
        self.total_skipped = 0;
        if !looks_like_game_dir(&self.game_dir) {
            return "选择的目录不像是 VODKA 运行器根目录（应包含 mods 和 plugins 文件夹）。".to_string();
        }
        let manifest_path = self.pack_dir.join("manifest.json");
        let manifest_text = match fs::read_to_string(&manifest_path) {
            Ok(t) => t,
            Err(_) => return "未找到语言包 manifest.json（请把 pack 文件夹放在 exe 旁边，或点“在线更新语言包”）。".to_string(),
        };
        let manifest: serde_json::Value = match serde_json::from_str(&manifest_text) {
            Ok(v) => v,
            Err(e) => return format!("manifest.json 解析失败: {}", e),
        };
        let version = json_str(&manifest, "version", "未知").to_string();
        self.log(&format!("语言包版本: {}    游戏目录: {}", version, self.game_dir.display()));
        let files: Vec<String> = manifest
            .get("files")
            .and_then(|f| f.as_array())
            .map(|a| a.iter().filter_map(|x| x.as_str().map(|s| s.to_string())).collect())
            .unwrap_or_default();
        if files.is_empty() {
            return "manifest.json 缺少 files 列表。".to_string();
        }
        for rel in files {
            let p = self.pack_dir.join(rel.replace('/', "\\"));
            let text = match fs::read_to_string(&p) {
                Ok(t) => t,
                Err(_) => {
                    self.log(&format!("警告: 缺少语言包文件 {}", rel));
                    continue;
                }
            };
            let pack: serde_json::Value = match serde_json::from_str(&text) {
                Ok(v) => v,
                Err(e) => {
                    self.log(&format!("警告: 解析失败 {}: {}", rel, e));
                    continue;
                }
            };
            let ty = json_str(&pack, "type", "").to_string();
            match ty.as_str() {
                "kerosene-locale" => self.apply_kerosene(&pack),
                "vise-locale" => self.apply_vise(&pack),
                "file-patch" => self.apply_file_patch(&pack),
                "binary-patch" => self.apply_binary_patch(&pack),
                "game-labels" => {
                    self.total_skipped += 1;
                    let name = json_str(&pack, "name", "game-labels").to_string();
                    self.log(&format!("跳过 {}（游戏文本标签只能由游戏内 Auto-ZH 插件在运行时替换）", name));
                }
                _ => {}
            }
        }
        self.patch_shvi_fonts();
        self.save_created();
        let summary = format!(
            "完成: Kerosene +{} 条, VISE +{} 条, 补丁 {} 处, 跳过 {} 项",
            self.total_kerosene, self.total_vise, self.total_patch, self.total_skipped
        );
        self.log(&summary);
        summary
    }

    fn save_created(&self) {
        if self.created.is_empty() {
            return;
        }
        let dir = self.game_dir.join("mods").join("AutoZh");
        let _ = fs::create_dir_all(&dir);
        if let Ok(mut f) = fs::OpenOptions::new().create(true).append(true).open(dir.join("tool-created.txt")) {
            for c in &self.created {
                let _ = writeln!(f, "{}", c);
            }
        }
    }

    // ---------------- Kerosene ----------------
    fn apply_kerosene(&mut self, pack: &serde_json::Value) {
        let strings = match pack.get("strings").and_then(|s| s.as_object()) {
            Some(o) => o,
            None => return,
        };
        let locale_path = self.game_dir.join("mods\\Kerosene\\locales\\zh-CN.ini");
        if !locale_path.is_file() {
            self.log("跳过 Kerosene 词条（未找到 mods\\Kerosene\\locales\\zh-CN.ini）");
            return;
        }
        let content = match fs::read(&locale_path) {
            Ok(b) => String::from_utf8_lossy(&b).to_string(),
            Err(e) => {
                self.log(&format!("警告: 无法读取 Kerosene zh-CN.ini: {}", e));
                return;
            }
        };
        let mut addition = String::new();
        let mut count = 0usize;
        for (en, val) in strings {
            let zh = match val.as_str() {
                Some(s) => s.replace(['\r', '\n'], " "),
                None => continue,
            };
            let key = format!("text.{:016X}=", fnv1a64(en.as_bytes()));
            if content.contains(&format!("\n{}", key)) || content.starts_with(&key) {
                continue;
            }
            addition.push_str(&key);
            addition.push_str(&zh);
            addition.push('\n');
            count += 1;
        }
        if count > 0 {
            if !backup_once(&locale_path) {
                self.log("警告: 无法备份 Kerosene zh-CN.ini");
                return;
            }
            let mut out = content.clone();
            if !out.ends_with('\n') {
                out.push('\n');
            }
            out.push_str("# --- GTA6 Auto-ZH 语言包自动注入（可删除本段） ---\n");
            out.push_str(&addition);
            if fs::write(&locale_path, out.as_bytes()).is_ok() {
                self.total_kerosene += count;
            } else {
                self.log("警告: 无法写入 Kerosene zh-CN.ini");
            }
        }
        self.log(&format!(
            "Kerosene 词条: 新增 {} 条{}",
            count,
            if count == 0 { "（已是最新）" } else { "" }
        ));

        // 强制 Kerosene 界面语言为简体中文
        let settings_path = self.game_dir.join("mods\\Kerosene\\settings.ini");
        if settings_path.is_file() {
            if let Ok(bytes) = fs::read(&settings_path) {
                let settings = String::from_utf8_lossy(&bytes).to_string();
                let mut out = String::new();
                let mut found = false;
                for piece in settings.split_inclusive('\n') {
                    let trimmed = piece.trim_end_matches(['\r', '\n']);
                    if trimmed.starts_with("language=") {
                        found = true;
                        out.push_str("language=zh-CN");
                        out.push_str(if piece.ends_with("\r\n") { "\r\n" } else { "\n" });
                    } else {
                        out.push_str(piece);
                    }
                }
                if !found {
                    if !out.is_empty() && !out.ends_with('\n') {
                        out.push('\n');
                    }
                    out.push_str("language=zh-CN\n");
                }
                if out != settings && backup_once(&settings_path) {
                    let _ = fs::write(&settings_path, out.as_bytes());
                }
            }
        } else {
            self.record_created(&settings_path);
            let _ = fs::write(&settings_path, b"language=zh-CN\n");
        }
    }

    // ---------------- VISE ----------------
    fn apply_vise(&mut self, pack: &serde_json::Value) {
        let strings = match pack.get("strings").and_then(|s| s.as_object()) {
            Some(o) => o,
            None => return,
        };
        let locale_path = self.game_dir.join("plugins\\locales\\zh-CN.json");
        if !locale_path.is_file() {
            self.log("跳过 VISE 词条（未找到 plugins\\locales\\zh-CN.json）");
            return;
        }
        let content = match fs::read(&locale_path) {
            Ok(b) => String::from_utf8_lossy(&b).to_string(),
            Err(_) => return,
        };
        let mut addition = String::new();
        let mut count = 0usize;
        for (k, val) in strings {
            let zh = match val.as_str() {
                Some(s) => s,
                None => continue,
            };
            if json_has_key(&content, k) {
                continue;
            }
            if !addition.is_empty() {
                addition.push(',');
            }
            addition.push('"');
            addition.push_str(&serde_json::to_string(k).unwrap_or_default().trim_matches('"'));
            addition.push_str("\":\"");
            addition.push_str(&serde_json::to_string(zh).unwrap_or_default().trim_matches('"'));
            addition.push('"');
            count += 1;
        }
        if count == 0 {
            self.log("VISE 词条: 无需新增（已是最新）");
            return;
        }
        let last = match content.rfind('}') {
            Some(i) => i,
            None => {
                self.log("警告: VISE zh-CN.json 格式异常");
                return;
            }
        };
        let mut head = content[..last].trim_end_matches([' ', '\t', '\r', '\n']).to_string();
        let tail = &content[last + 1..];
        if !head.ends_with('{') {
            head.push(',');
        }
        let merged = format!("{}{}}}{}", head, addition, tail);
        if serde_json::from_str::<serde_json::Value>(&merged).is_err() {
            self.log("警告: VISE zh-CN.json 合并结果无效，已跳过");
            return;
        }
        if !backup_once(&locale_path) {
            self.log("警告: 无法备份 VISE zh-CN.json");
            return;
        }
        if fs::write(&locale_path, merged.as_bytes()).is_ok() {
            self.total_vise += count;
            self.log(&format!("VISE 词条: 新增 {} 条", count));
        } else {
            self.log("警告: 无法写入 VISE zh-CN.json");
        }
    }

    // ---------------- file-patch ----------------
    fn detect_pass(&mut self, pack: &serde_json::Value) -> Result<(), String> {
        if let Some(arr) = pack.get("detect").and_then(|d| d.as_array()) {
            for d in arr {
                if let Some(rel) = d.as_str() {
                    match resolve_rel(&self.game_dir, rel) {
                        Some(p) if p.is_file() => {}
                        _ => return Err(rel.to_string()),
                    }
                }
            }
        }
        Ok(())
    }

    fn apply_file_patch(&mut self, pack: &serde_json::Value) {
        let name = json_str(pack, "name", json_str(pack, "id", "file-patch")).to_string();
        if let Err(missing) = self.detect_pass(pack) {
            self.total_skipped += 1;
            self.log(&format!("跳过 {}（未检测到 {}）", name, missing));
            return;
        }
        let mut count = 0usize;
        if let Some(files) = pack.get("files").and_then(|f| f.as_array()) {
            for f in files {
                let rel = json_str(f, "path", "");
                let content = json_str(f, "content", "");
                let target = match resolve_rel(&self.game_dir, rel) {
                    Some(p) if !rel.is_empty() => p,
                    _ => continue,
                };
                if target.is_file() {
                    let existing = fs::read(&target).map(|b| String::from_utf8_lossy(&b).to_string()).unwrap_or_default();
                    if existing == content {
                        continue;
                    }
                    if !backup_once(&target) {
                        self.log(&format!("警告: 无法备份 {}", rel));
                        continue;
                    }
                } else {
                    self.record_created(&target);
                }
                if fs::write(&target, content.as_bytes()).is_ok() {
                    count += 1;
                } else {
                    self.log(&format!("警告: 无法写入 {}", rel));
                }
            }
        }
        if let Some(patches) = pack.get("patches").and_then(|p| p.as_array()) {
            for p in patches {
                let rel = json_str(p, "path", "");
                let from = json_str(p, "from", "");
                let to = json_str(p, "to", "");
                let all = p.get("all").and_then(|x| x.as_bool()).unwrap_or(false);
                if rel.is_empty() || from.is_empty() {
                    continue;
                }
                let target = match resolve_rel(&self.game_dir, rel) {
                    Some(t) if t.is_file() => t,
                    _ => {
                        self.log(&format!("警告: 未找到待修改文件 {}", rel));
                        continue;
                    }
                };
                let bytes = fs::read(&target).unwrap_or_default();
                let content = String::from_utf8_lossy(&bytes).to_string();
                if !to.is_empty() && content.contains(to) {
                    continue;
                }
                let new_content = match replace_flexible(&content, from, to, all) {
                    Some(c) => c,
                    None => {
                        self.log(&format!("提示: 补丁未匹配（模组版本可能不同） {}", rel));
                        continue;
                    }
                };
                if new_content == content {
                    continue;
                }
                if !backup_once(&target) {
                    self.log(&format!("警告: 无法备份 {}", rel));
                    continue;
                }
                if fs::write(&target, new_content.as_bytes()).is_ok() {
                    count += 1;
                } else {
                    self.log(&format!("警告: 无法写入 {}", rel));
                }
            }
        }
        if count > 0 {
            self.total_patch += count;
            self.log(&format!("已应用 {}（{} 处）", name, count));
        } else {
            self.log(&format!("无需修改 {}", name));
        }
    }

    // ---------------- binary-patch ----------------
    fn apply_binary_patch(&mut self, pack: &serde_json::Value) {
        use base64::Engine;
        let name = json_str(pack, "name", json_str(pack, "id", "binary-patch")).to_string();
        if let Err(missing) = self.detect_pass(pack) {
            self.total_skipped += 1;
            self.log(&format!("跳过 {}（未检测到 {}）", name, missing));
            return;
        }
        let patches = match pack.get("patches").and_then(|p| p.as_array()) {
            Some(a) => a,
            None => return,
        };
        let mirror = pack.get("memory_only").and_then(|x| x.as_bool()).unwrap_or(false);
        let mut order: Vec<String> = Vec::new();
        let mut by_path: Vec<(String, Vec<BinRule>)> = Vec::new();
        for p in patches {
            let rel = json_str(p, "path", "").to_string();
            let f64s = json_str(p, "from_base64", "");
            let t64s = json_str(p, "to_base64", "");
            if rel.is_empty() || f64s.is_empty() || t64s.is_empty() {
                continue;
            }
            let from = match base64::engine::general_purpose::STANDARD.decode(f64s) {
                Ok(b) => b,
                Err(_) => {
                    self.log(&format!("警告: 二进制补丁 base64 无效: {}", rel));
                    continue;
                }
            };
            let to = match base64::engine::general_purpose::STANDARD.decode(t64s) {
                Ok(b) => b,
                Err(_) => {
                    self.log(&format!("警告: 二进制补丁 base64 无效: {}", rel));
                    continue;
                }
            };
            if from.is_empty() || from.len() != to.len() {
                self.log(&format!("警告: 二进制补丁长度不一致，已跳过: {}", rel));
                continue;
            }
            let mut has_offset = false;
            let mut offset = 0usize;
            if let Some(o) = p.get("offset").and_then(|x| x.as_u64()) {
                has_offset = true;
                offset = o as usize;
            }
            let rule = BinRule { has_offset, offset, from, to };
            if !order.contains(&rel) {
                order.push(rel.clone());
                by_path.push((rel.clone(), Vec::new()));
            }
            if let Some((_, v)) = by_path.iter_mut().find(|(r, _)| *r == rel) {
                v.push(rule);
            }
        }
        let mut total = 0usize;
        for rel in order {
            let rules = by_path.iter().find(|(r, _)| *r == rel).map(|(_, v)| v).unwrap();
            let n = self.patch_one_binary(&rel, rules, mirror);
            total += n;
        }
        if total > 0 {
            self.total_patch += total;
            self.log(&format!("已应用 {}（{} 处）", name, total));
        } else {
            self.log(&format!("无需修改/不匹配 {}（0 处）", name));
        }
    }

    fn patch_one_binary(&mut self, rel: &str, rules: &[BinRule], mirror: bool) -> usize {
        let target = match resolve_rel(&self.game_dir, rel) {
            Some(t) if t.is_file() => t,
            _ => {
                self.log(&format!("警告: 未找到待修改文件 {}", rel));
                return 0;
            }
        };
        let mut buf = match fs::read(&target) {
            Ok(b) => b,
            Err(e) => {
                self.log(&format!("警告: 无法读取 {}: {}", rel, e));
                return 0;
            }
        };
        let mut applied = 0usize;
        let mut mismatches = 0usize;
        for r in rules {
            let from: &[u8] = &r.from;
            let to: &[u8] = &r.to;
            if r.has_offset {
                let off = r.offset;
                if off + from.len() > buf.len() {
                    mismatches += 1;
                    continue;
                }
                let seg = &buf[off..off + from.len()];
                if seg == from {
                    buf[off..off + to.len()].copy_from_slice(to);
                    applied += 1;
                } else if seg == to {
                    // 已应用
                } else {
                    mismatches += 1;
                }
            } else {
                let has_to = memchr::memmem::find(&buf, to).is_some();
                let has_from = memchr::memmem::find(&buf, from).is_some();
                if has_to && !has_from {
                    continue;
                }
                if !has_from {
                    mismatches += 1;
                    continue;
                }
                applied += replace_all_in_place(&mut buf, from, to);
            }
        }
        if applied == 0 {
            if mismatches > 0 {
                self.log(&format!("提示: {} 有 {} 条补丁未匹配（模组版本可能不同或已汉化）", rel, mismatches));
            }
            return 0;
        }
        if is_locked(&target) {
            self.log(&format!("警告: {} 正被占用（请先完全关闭游戏再运行本工具）", rel));
            return 0;
        }
        if !backup_once(&target) {
            self.log(&format!("警告: 无法备份 {}", rel));
            return 0;
        }
        if fs::write(&target, &buf).is_err() {
            self.log(&format!("警告: 无法写入 {}", rel));
            return 0;
        }
        self.log(&format!("已修改: {}（{} 处）", rel, applied));

        // DuoMP：duomp.asi 与 duomp.dll 必须保持字节完全一致，启动器才认为模组完整。
        if mirror && rel.ends_with("duomp.asi") {
            if let Some(dll_path) = resolve_rel(&self.game_dir, "mods/duomp.dll") {
                if dll_path.is_file() {
                    if let Ok(mut dll) = fs::read(&dll_path) {
                        let mut dn = 0usize;
                        for r in rules {
                            if r.has_offset {
                                continue;
                            }
                            dn += replace_all_in_place(&mut dll, &r.from, &r.to);
                        }
                        if dn > 0 {
                            if backup_once(&dll_path) && fs::write(&dll_path, &dll).is_ok() {
                                self.log(&format!("已同步修改: mods/duomp.dll（{} 处，保持与 duomp.asi 一致）", dn));
                            } else {
                                self.log("警告: 无法写入 mods/duomp.dll");
                            }
                        }
                    }
                }
            }
        }
        applied
    }

    // ---------------- DuoMP SHVI 中文字体 ----------------
    fn patch_shvi_fonts(&mut self) {
        let shvi = self.game_dir.join("mods\\duomp\\shvi\\shvi_core.dll");
        if !shvi.is_file() {
            return;
        }
        let fd = windows_fonts_dir();
        let reg = pick_font(&fd, &["Deng.ttf", "simhei.ttf", "msyh.ttc", "simsun.ttc", "Dengb.ttf", "msyhbd.ttc"], 11);
        let bold = pick_font(&fd, &["Dengb.ttf", "Deng.ttf", "simhei.ttf", "msyhbd.ttc", "msyh.ttc", "simsun.ttc"], 12);
        let disp = pick_font(&fd, &["Dengb.ttf", "Deng.ttf", "simhei.ttf", "msyhbd.ttc", "msyh.ttc", "simsun.ttc"], 14);
        if reg.is_empty() || bold.is_empty() || disp.is_empty() {
            self.log("提示: 系统未找到可用的中文字体（Deng.ttf/simhei.ttf/msyh.ttc），跳过 DuoMP 字体修复");
            return;
        }
        let mut data = match fs::read(&shvi) {
            Ok(d) => d,
            Err(_) => return,
        };
        let pairs = [("segoeui.ttf", reg.as_str()), ("segoeuib.ttf", bold.as_str()), ("bahnschrift.ttf", disp.as_str())];
        let mut changed = false;
        let mut applied = String::new();
        for (orig, new_name) in pairs {
            let mut from = orig.as_bytes().to_vec();
            from.push(0);
            let mut to = new_name.as_bytes().to_vec();
            to.push(0);
            while to.len() < from.len() {
                to.push(0);
            }
            let mut pos = 0usize;
            let mut found = false;
            while pos + from.len() <= data.len() {
                match memchr::memmem::find(&data[pos..], &from) {
                    Some(i) => {
                        let at = pos + i;
                        data[at..at + to.len()].copy_from_slice(&to);
                        changed = true;
                        found = true;
                        pos = at + to.len();
                    }
                    None => break,
                }
            }
            if found {
                applied.push_str(&format!("{}→{} ", orig, new_name));
            } else {
                let mut name_nul = new_name.as_bytes().to_vec();
                name_nul.push(0);
                if memchr::memmem::find(&data, &name_nul).is_some() {
                    applied.push_str(&format!("{}→{} ", orig, new_name));
                }
            }
        }
        if !changed {
            if !applied.is_empty() {
                self.log(&format!("DuoMP 菜单字体已指向: {}", applied.trim_end()));
            }
            return;
        }
        if is_locked(&shvi) {
            self.log("警告: shvi_core.dll 正被占用（请先完全关闭游戏再运行本工具）");
            return;
        }
        if !backup_once(&shvi) {
            self.log("警告: 无法备份 shvi_core.dll");
            return;
        }
        if fs::write(&shvi, &data).is_ok() {
            self.log(&format!("已修复 DuoMP 菜单中文字体: {}", applied.trim_end()));
        } else {
            self.log("警告: 无法写入 shvi_core.dll");
        }
    }
}

// 在缓冲区中原地把所有 from 替换为等长的 to，返回替换次数。
fn replace_all_in_place(buf: &mut [u8], from: &[u8], to: &[u8]) -> usize {
    if from.is_empty() || from.len() != to.len() {
        return 0;
    }
    let mut count = 0usize;
    let mut pos = 0usize;
    while pos + from.len() <= buf.len() {
        match memchr::memmem::find(&buf[pos..], from) {
            Some(i) => {
                let at = pos + i;
                buf[at..at + to.len()].copy_from_slice(to);
                count += 1;
                pos = at + to.len();
            }
            None => break,
        }
    }
    count
}

fn json_has_key(json: &str, key: &str) -> bool {
    let escaped = serde_json::to_string(key).unwrap_or_default();
    let token = escaped.trim_matches('"');
    let needle = format!("\"{}\"", token);
    let bytes = json.as_bytes();
    let n = needle.as_bytes();
    let mut pos = 0usize;
    while let Some(i) = memchr::memmem::find(&bytes[pos..], n) {
        let mut p = pos + i + n.len();
        while p < bytes.len() && matches!(bytes[p], b' ' | b'\t' | b'\r' | b'\n') {
            p += 1;
        }
        if p < bytes.len() && bytes[p] == b':' {
            return true;
        }
        pos += i + 1;
    }
    false
}

fn replace_flexible(content: &str, from: &str, to: &str, all: bool) -> Option<String> {
    if from.is_empty() {
        return None;
    }
    for variant in 0..2 {
        let f = if variant == 0 { from.to_string() } else { from.replace('\n', "\r\n") };
        let t = if variant == 0 { to.to_string() } else { to.replace('\n', "\r\n") };
        if let Some(pos) = content.find(&f) {
            if all {
                return Some(content.replace(&f, &t));
            }
            let mut out = String::with_capacity(content.len());
            out.push_str(&content[..pos]);
            out.push_str(&t);
            out.push_str(&content[pos + f.len()..]);
            return Some(out);
        }
    }
    None
}

fn pick_font(dir: &Path, cands: &[&str], max_len: usize) -> String {
    for c in cands {
        if c.len() > max_len {
            continue;
        }
        if dir.join(c).is_file() {
            return c.to_string();
        }
    }
    String::new()
}

// ---------------------------------------------------------------------------
// 恢复备份
// ---------------------------------------------------------------------------

fn walk_baks(dir: &Path, out: &mut Vec<PathBuf>) {
    if let Ok(rd) = fs::read_dir(dir) {
        for e in rd.flatten() {
            let p = e.path();
            if p.is_dir() {
                walk_baks(&p, out);
            } else if p.file_name().and_then(|n| n.to_str()).map(|n| n.ends_with(".autozh.bak")).unwrap_or(false) {
                out.push(p);
            }
        }
    }
}

pub fn restore(game_dir: &Path) -> String {
    let mut msg = String::new();
    let mut restored = 0usize;
    let mut removed = 0usize;
    let mut failed = 0usize;
    for sub in ["mods", "plugins"] {
        let root = game_dir.join(sub);
        if !root.is_dir() {
            continue;
        }
        let mut baks = Vec::new();
        walk_baks(&root, &mut baks);
        for bak in baks {
            let name = bak.to_string_lossy().to_string();
            let target = PathBuf::from(name.trim_end_matches(".autozh.bak").to_string());
            match fs::copy(&bak, &target) {
                Ok(_) => {
                    let _ = fs::remove_file(&bak);
                    restored += 1;
                    msg.push_str(&format!("已恢复: {}\n", target.strip_prefix(game_dir).unwrap_or(&target).display()));
                }
                Err(e) => {
                    failed += 1;
                    msg.push_str(&format!("恢复失败: {} ({})\n", target.display(), e));
                }
            }
        }
    }
    let created = game_dir.join("mods\\AutoZh\\tool-created.txt");
    if created.is_file() {
        if let Ok(text) = fs::read_to_string(&created) {
            for rel in text.lines() {
                let rel = rel.trim();
                if rel.is_empty() {
                    continue;
                }
                let p = game_dir.join(rel);
                if p.is_file() && fs::remove_file(&p).is_ok() {
                    removed += 1;
                    msg.push_str(&format!("已删除新增文件: {}\n", rel));
                }
            }
        }
        let _ = fs::remove_file(&created);
    }
    msg.push_str(&format!(
        "恢复完成: 还原 {} 个文件, 删除新增 {} 个{}",
        restored,
        removed,
        if failed > 0 { format!(", 失败 {} 个", failed) } else { String::new() }
    ));
    msg
}

// ---------------------------------------------------------------------------
// 在线更新语言包（Gitee 优先，GitHub 备用）
// ---------------------------------------------------------------------------

fn http_get_bytes(url: &str, timeout_secs: u64) -> Result<Vec<u8>, String> {
    // 每次请求都新建 agent（独立连接）并加超时，避免某个源卡住或连接复用异常。
    let config = ureq::Agent::config_builder()
        .timeout_global(Some(std::time::Duration::from_secs(timeout_secs)))
        .timeout_connect(Some(std::time::Duration::from_secs(10)))
        .build();
    let agent: ureq::Agent = config.into();
    let mut res = agent
        .get(url)
        .header("User-Agent", "Mozilla/5.0 GTA6AutoZhTool/2.0")
        .header("Accept", "*/*")
        .call()
        .map_err(|e| format!("{}: {}", url, e))?;
    let mut out = Vec::new();
    res.body_mut().as_reader().read_to_end(&mut out).map_err(|e| e.to_string())?;
    Ok(out)
}

pub fn update_online(log: &mut dyn FnMut(&str)) -> String {
    // 1) 依次尝试各源获取 manifest.json（Gitee 优先，GitHub 备用）
    let mut last_err = String::new();
    let mut mf_text = String::new();
    let mut version = String::new();
    let mut files: Vec<String> = Vec::new();
    for base in PACK_RAW_BASES {
        let mf_url = format!("{}manifest.json", base);
        log(&format!("尝试语言包源: {}", base));
        let mf_bytes = match http_get_bytes(&mf_url, 20) {
            Ok(b) => b,
            Err(e) => {
                last_err = e;
                continue;
            }
        };
        let text = String::from_utf8_lossy(&mf_bytes).to_string();
        let manifest: serde_json::Value = match serde_json::from_str(&text) {
            Ok(v) => v,
            Err(e) => {
                last_err = format!("manifest 解析失败: {}", e);
                continue;
            }
        };
        let v = json_str(&manifest, "version", "").to_string();
        let fs: Vec<String> = manifest
            .get("files")
            .and_then(|f| f.as_array())
            .map(|a| a.iter().filter_map(|x| x.as_str().map(|s| s.to_string())).collect())
            .unwrap_or_default();
        if fs.is_empty() {
            last_err = "manifest 缺少 files".to_string();
            continue;
        }
        mf_text = text;
        version = v;
        files = fs;
        break;
    }
    if files.is_empty() {
        return format!("更新失败: {}", last_err);
    }
    {
        let tmp = appdata_dir().join("pack_download");
        let _ = fs::remove_dir_all(&tmp);
        let mut ok = fs::create_dir_all(tmp.join("packs")).is_ok();
        if ok {
            ok = fs::write(tmp.join("manifest.json"), mf_text.as_bytes()).is_ok();
        }
        let mut n = 0usize;
        if ok {
            for rel in &files {
                // 2) 每个文件都按源顺序尝试（每个源最多 2 轮），Gitee 失败自动回退 GitHub
                let mut done = false;
                let mut last_file_err = String::new();
                for attempt in 0..2 {
                    for (bi, base) in PACK_RAW_BASES.iter().enumerate() {
                        let url = format!("{}{}", base, rel);
                        if attempt == 0 && bi == 0 {
                            log(&format!("下载 {} ...", rel));
                        }
                        match http_get_bytes(&url, 30) {
                            Ok(bytes) => {
                                let dst = tmp.join(rel.replace('/', "\\"));
                                if let Some(parent) = dst.parent() {
                                    let _ = fs::create_dir_all(parent);
                                }
                                if fs::write(&dst, &bytes).is_err() {
                                    last_file_err = format!("写入失败 {}", rel);
                                } else {
                                    done = true;
                                }
                                break;
                            }
                            Err(e) => {
                                last_file_err = e;
                                if !(attempt == 0 && bi == 0) {
                                    log(&format!("  源失败，换下一个源: {}", rel));
                                }
                            }
                        }
                    }
                    if done {
                        break;
                    }
                    std::thread::sleep(std::time::Duration::from_millis(300));
                }
                if !done {
                    ok = false;
                    last_err = format!("{} ({})", last_file_err, rel);
                    break;
                }
                n += 1;
            }
        }
        if ok && n == files.len() {
            let dl = downloaded_pack_dir();
            let _ = fs::remove_dir_all(&dl);
            if copy_dir(&tmp, &dl).is_ok() {
                let _ = fs::remove_dir_all(&tmp);
                return format!("{}（{} 个文件）", version, n);
            }
            last_err = "复制语言包失败".to_string();
        } else if last_err.is_empty() {
            last_err = "部分文件下载失败".to_string();
        }
        let _ = fs::remove_dir_all(&tmp);
    }
    format!("更新失败: {}", last_err)
}

fn copy_dir(src: &Path, dst: &Path) -> std::io::Result<()> {
    fs::create_dir_all(dst)?;
    for e in fs::read_dir(src)? {
        let e = e?;
        let p = e.path();
        let d = dst.join(e.file_name());
        if p.is_dir() {
            copy_dir(&p, &d)?;
        } else {
            fs::copy(&p, &d)?;
        }
    }
    Ok(())
}

// ---------------------------------------------------------------------------
// GUI
// ---------------------------------------------------------------------------

struct App {
    game_dir: String,
    log: String,
    pack_version: String,
    detect_text: String,
    detect_ok: bool,
    busy: bool,
}

impl App {
    fn new(cc: &eframe::CreationContext<'_>) -> Self {
        // 加载系统自带中文字体，否则 egui 默认字体没有中文字形
        let mut fonts = egui::FontDefinitions::default();
        for cand in ["Deng.ttf", "simhei.ttf", "msyh.ttc", "Dengb.ttf"] {
            let p = windows_fonts_dir().join(cand);
            if let Ok(bytes) = fs::read(&p) {
                fonts.font_data.insert("cjk".into(), std::sync::Arc::new(egui::FontData::from_owned(bytes)));
                fonts.families.entry(egui::FontFamily::Proportional).or_default().insert(0, "cjk".into());
                fonts.families.entry(egui::FontFamily::Monospace).or_default().push("cjk".into());
                break;
            }
        }
        cc.egui_ctx.set_fonts(fonts);

        let mut saved = String::new();
        if let Ok(t) = fs::read_to_string(config_file()) {
            saved = t.trim().to_string();
        }
        let mut app = App {
            game_dir: saved.clone(),
            log: String::new(),
            pack_version: pack_version(),
            detect_text: String::new(),
            detect_ok: false,
            busy: false,
        };
        if !saved.is_empty() && Path::new(&saved).is_dir() {
            app.refresh_detect();
        } else {
            app.detect_ok = false;
            app.detect_text = "尚未选择目录".to_string();
            if pack_version() == "未找到语言包" {
                app.push_log("提示: 工具目录下没有 pack 文件夹，请点击“在线更新语言包”下载最新语言包（需要联网）。");
            }
        }
        app
    }

    fn push_log(&mut self, s: &str) {
        let now = chrono_now();
        self.log.push_str(&format!("[{}] {}\n", now, s));
    }

    fn save_config(&self) {
        let _ = fs::write(config_file(), self.game_dir.trim().as_bytes());
    }

    fn refresh_detect(&mut self) {
        let dir = PathBuf::from(self.game_dir.trim());
        if !looks_like_game_dir(&dir) {
            self.detect_ok = false;
            self.detect_text = "目录无效：请选择包含 mods 和 plugins 的 VODKA 运行器根目录".to_string();
            return;
        }
        let mut found: Vec<&str> = Vec::new();
        if dir.join("mods\\Kerosene\\locales\\zh-CN.ini").is_file() {
            found.push("Kerosene");
        }
        if dir.join("plugins\\locales\\zh-CN.json").is_file() {
            found.push("VISE");
        }
        if dir.join("mods\\x3GPS.dll").is_file() {
            found.push("x3GPS");
        }
        if dir.join("mods\\Florinida FR.dll").is_file() {
            found.push("Florinida FR");
        }
        if dir.join("plugins\\VIronMan.asi").is_file() {
            found.push("VIronMan");
        }
        if dir.join("mods\\duomp\\shvi\\plugins\\duomp.asi").is_file() {
            found.push("DuoMP");
        }
        if dir.join("scripts\\bhm.luau").is_file() {
            found.push("Bank Heist");
        }
        if dir.join("scripts\\Redline.luau").is_file() {
            found.push("Redline");
        }
        self.detect_ok = true;
        self.detect_text = format!(
            "已检测到 ({}): {}",
            found.len(),
            if found.is_empty() { "无已知可汉化模组".to_string() } else { found.join(" / ") }
        );
    }

    fn do_update(&mut self) {
        self.busy = true;
        let mut lines: Vec<String> = Vec::new();
        let r = update_online(&mut |m| lines.push(m.to_string()));
        for l in lines {
            self.push_log(&l);
        }
        self.pack_version = pack_version();
        if r.starts_with("更新失败") {
            self.push_log(&r);
        } else {
            self.push_log(&format!("语言包已更新到 {}", r));
        }
        self.busy = false;
    }

    fn do_apply(&mut self) {
        let dir = PathBuf::from(self.game_dir.trim());
        if !looks_like_game_dir(&dir) {
            self.push_log("请先选择正确的游戏目录（包含 mods 和 plugins 的 VODKA 运行器根目录）。");
            return;
        }
        self.save_config();
        if is_game_running() {
            self.push_log("检测到游戏正在运行，请先完全退出游戏后再运行本工具。");
            return;
        }
        self.busy = true;
        self.push_log("==========================================");
        self.push_log("开始启动前汉化...");
        let mut loc = Localizer::new(&dir);
        let summary = loc.apply_all();
        for l in loc.log.lines() {
            if !l.trim().is_empty() {
                self.push_log(l);
            }
        }
        self.push_log(&format!(">>> {}", summary));
        self.busy = false;
    }

    fn do_restore(&mut self) {
        let dir = PathBuf::from(self.game_dir.trim());
        if !looks_like_game_dir(&dir) {
            self.push_log("请先选择正确的游戏目录。");
            return;
        }
        self.busy = true;
        self.push_log("==========================================");
        let msg = restore(&dir);
        for l in msg.lines() {
            self.push_log(l);
        }
        self.busy = false;
    }
}

fn chrono_now() -> String {
    // 不引入额外依赖，用系统时间简单换算为 HH:MM:SS（本地时区近似用 UTC+8）
    use std::time::{SystemTime, UNIX_EPOCH};
    let secs = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0);
    let local = secs + 8 * 3600;
    format!("{:02}:{:02}:{:02}", (local / 3600) % 24, (local / 60) % 60, local % 60)
}

impl eframe::App for App {
    fn ui(&mut self, ui: &mut egui::Ui, _frame: &mut eframe::Frame) {
        let ctx = ui.ctx().clone();
        egui::Frame::central_panel(ui.style()).show(ui, |ui| {
            ui.set_min_size(ui.available_size());
            ui.heading(format!("{}  v{}", APP_NAME, APP_VERSION));
            ui.add_space(4.0);
            ui.label("游戏目录（VODKA 运行器根目录，即包含 mods 和 plugins 文件夹的那一层）：");
            ui.horizontal(|ui| {
                let w = ui.available_width() - 200.0;
                ui.add(egui::TextEdit::singleline(&mut self.game_dir).desired_width(w.max(200.0)));
                if ui.button("浏览选择...").clicked() && !self.busy {
                    let mut dlg = rfd::FileDialog::new().set_title("选择 VODKA 运行器根目录（包含 mods 和 plugins 的那一层）");
                    if Path::new(self.game_dir.trim()).is_dir() {
                        dlg = dlg.set_directory(self.game_dir.trim());
                    }
                    if let Some(p) = dlg.pick_folder() {
                        self.game_dir = p.to_string_lossy().to_string();
                        self.save_config();
                        self.refresh_detect();
                    }
                }
                if ui.button("自动检测").clicked() && !self.busy {
                    self.auto_detect();
                }
            });
            let color = if self.detect_ok { egui::Color32::from_rgb(30, 120, 50) } else { egui::Color32::from_rgb(180, 40, 40) };
            ui.colored_label(color, &self.detect_text);
            ui.add_space(4.0);
            ui.horizontal(|ui| {
                let green = egui::Color32::from_rgb(46, 125, 50);
                if ui.add_enabled(!self.busy, egui::Button::new(egui::RichText::new("开始汉化（启动游戏前）").color(egui::Color32::WHITE)).fill(green)).clicked() {
                    self.do_apply();
                }
                if ui.add_enabled(!self.busy, egui::Button::new("在线更新语言包")).clicked() {
                    self.do_update();
                }
                if ui.add_enabled(!self.busy, egui::Button::new("恢复备份（还原为原文件）")).clicked() {
                    self.do_restore();
                }
            });
            ui.add_space(4.0);
            ui.separator();
            let log_h = (ui.available_height() - 28.0).max(120.0);
            egui::ScrollArea::both().max_height(log_h).auto_shrink([false, false]).stick_to_bottom(true).show(ui, |ui| {
                ui.add(egui::Label::new(egui::RichText::new(&self.log).monospace().size(12.0)).wrap_mode(egui::TextWrapMode::Extend));
            });
            ui.add_space(4.0);
            ui.label(format!("语言包版本: {}", self.pack_version));
        });
        if self.busy {
            ctx.request_repaint();
        }
    }
}

impl App {
    fn auto_detect(&mut self) {
        let mut cands: Vec<PathBuf> = Vec::new();
        if !self.game_dir.trim().is_empty() {
            cands.push(PathBuf::from(self.game_dir.trim()));
        }
        for drive in ["C:\\", "D:\\", "E:\\"] {
            for sub in [
                "XDGameBox\\Download\\Vodka Continued",
                "Games\\Vodka Continued",
                "Vodka Continued",
                "XDGameBox\\Download\\Vodka",
                "Program Files\\Vodka Continued",
            ] {
                let p = Path::new(drive).join(sub);
                if p.is_dir() {
                    cands.push(p);
                }
            }
        }
        for c in cands {
            if looks_like_game_dir(&c) {
                self.game_dir = c.to_string_lossy().to_string();
                self.save_config();
                self.refresh_detect();
                let s = self.game_dir.clone();
                self.push_log(&format!("已自动检测到游戏目录: {}", s));
                return;
            }
        }
        self.push_log("未自动找到游戏目录，请点“浏览选择...”手动选择包含 mods 和 plugins 的那一层文件夹。");
    }
}

// ---------------------------------------------------------------------------
// 入口
// ---------------------------------------------------------------------------

fn main() {
    let args: Vec<String> = std::env::args().collect();
    if args.len() >= 3 && args[1] == "--apply" {
        let mut loc = Localizer::new(Path::new(&args[2]));
        let result = loc.apply_all();
        println!("{}", result);
        println!("LOG:");
        println!("{}", loc.log);
        return;
    }
    if args.len() >= 3 && args[1] == "--restore" {
        println!("{}", restore(Path::new(&args[2])));
        return;
    }
    if args.len() >= 2 && args[1] == "--update" {
        let r = update_online(&mut |m| println!("{}", m));
        println!("{}", r);
        return;
    }

    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default().with_inner_size([960.0, 660.0]).with_min_inner_size([760.0, 480.0]),
        ..Default::default()
    };
    let _ = eframe::run_native(APP_NAME, options, Box::new(|cc| Ok(Box::new(App::new(cc)))));
}
