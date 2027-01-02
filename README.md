# GTA6 Auto-ZH（GTA6 模组自动汉化）

为 GTA VI 打造的“模组自动简体中文”项目：**一个常驻模组 + 一个社区语言包仓库**，灵感来自我的世界社区的
[CFPAOrg/Minecraft-Mod-Language-Package](https://github.com/CFPAOrg/Minecraft-Mod-Language-Package)（社区维护的语言包）
与 [CFPAOrg/I18nUpdateMod3](https://github.com/CFPAOrg/I18nUpdateMod3)（游戏内自动加载与更新语言包）。

> 本项目只包含原创代码与翻译数据，不包含任何游戏文件、模组二进制或原模组代码。非 Rockstar / Take-Two 官方项目。

## 它能做什么

安装一次后，`GTA6AutoZh.asi` 会在每次游戏启动时自动扫描当前已安装的模组，并把社区语言包应用到能安全汉化的位置：

| 目标 | 方式 |
|---|---|
| **Kerosene 本体与 Kerosene Addon 页面**（如 Better Speedometer 的设置页） | 计算英文原串的 FNV-1a 64 位哈希，向 `mods\Kerosene\locales\zh-CN.ini` 注入 `text.<哈希>=中文` 词条；可选自动把 Kerosene 语言设为 `zh-CN` |
| **VISE 菜单 / VISE 插件页面** | 把英文→中文词条合并进 `plugins\locales\zh-CN.json`（已有键不覆盖） |
| **Luau 脚本类模组**（如 Redline） | 以 `file-patch` 规则替换脚本内的界面文本（或写入只含译文的覆盖层并做一行接入补丁）；支持备份与一键还原 |
| **二进制内嵌文本 / 字体名**（如 x3GPS、Florinida FR、VIronMan） | 以 `binary-patch` 规则原地替换等长 ASCII/UTF-16LE 字符串（支持 `offset` 偏移直写，不改变文件长度与偏移；自动备份 `*.autozh.bak`） |
| **DuoMP 联机模组 F6 菜单** | 以 `memory_only` 的 `binary-patch` 规则只在进程内等长替换 `mods\duomp\shvi\plugins\duomp.asi` 的界面文本（不改磁盘文件，不影响 DuoMP 启动器校验；按文本模式匹配，DuoMP 自动更新后仍尽量生效）；同时把 `mods\duomp\shvi\shvi_core.dll` 里写死的三个西文字体文件名等长改成系统中文字体，让 SHVI 覆盖层能渲染中文 |
| **游戏文本标签** | 运行时通过 ViceHook `textLabelSet` 替换语言包中的标签（`game-labels` 类型） |
| **以后新装的模组** | 语言包按“模组/文件是否存在”自动检测；模组重装后下次启动或点“立即应用”即可重新套用中文 |

- 不占用任何快捷键，只在 **Kerosene 菜单（默认 F4）> Addons > 自动汉化 Auto-ZH** 增加一个页面（没有 Kerosene 时在 ViceHook 菜单里）。
- 所有被修改的文件第一次修改前都会生成 `*.autozh.bak` 备份，并在 `mods\AutoZh\backups.txt` 记录；菜单里可一键“恢复模组原文件备份”。
- 支持游戏内从 GitHub 检查并下载最新语言包（`pack/manifest.json` + `pack/packs/*.json`），再用新语言包重新应用。
- 当前语言包（`2027.01.02.2`）已包含：**Kerosene 0.15.7-alpha 补齐文本（443 条，含新增的 109 条“拦截已知恶意文件 / 恶意软件警告”流程、EngineHook / CNF 冲突提示、剧情任务提示等；已清理 0.15.7 中不存在的 231 条旧词条）**、**VISE 1.3.0 新功能词条（影棚 2D 预览抓取 / 自动抓拍等 47 条）与 Redline 页面词条（共 84 条）**、**Redline 套件 1.1.3（VISE 扩展页 43 处规则 + 手机面板全中文）**、**Redline 音频 / Spool 原生快速菜单（Ctrl+F7 设置页 106 条界面文本，173 条规则）**、**ViceGarage 0.6.1 手机应用（内嵌繁体语言资源转简体 + 资源名改为 `LANG_ZH_CN`，126 条）**、**x3GPS 0.5.0 原生菜单全量中文（148 条）**、**Florinida FR 1.0.0（2374 条界面文本 + HUD 中文字体）**、**VIronMan 0.3.0（109 条 HUD/轮盘文本 + 6 对按键提示 + 6 个中文字体）**、**DuoMP 0.4.8 F6 菜单（110 条菜单/状态/错误提示内存补丁 + SHVI 覆盖层中文字体支持）**。此外，**Bank Heist Mod 1.1.6**、**Real Garages VI 0.35.0**、**Homestead 0.6.1**、**Airlift 1.2** 已由模组自身内置简体中文，本语言包不再覆盖它们的文件。

## 安装

1. 关闭游戏。
2. 从本仓库 Releases 下载 `GTA6AutoZh-v*-pack-*.zip`。
3. 解压到 GTA VI 运行器根目录（即 `mods` 文件夹所在目录，例如
   `D:\XDGameBox\Download\Vodka Continued\`），确保得到：
   - `mods\GTA6AutoZh.asi`
   - `mods\AutoZh\pack\manifest.json`
   - `mods\AutoZh\README.txt`
4. 启动游戏。首次安装后建议进一次游戏再重启（或按 ViceHook 重载键）让 Kerosene 重新读取 `zh-CN.ini`。
   如果装了 DuoMP：SHVI 覆盖层（`mods\duomp\shvi\shvi_core.dll`）写死从 `C:\Windows\Fonts\` 加载 `segoeui.ttf` / `segoeuib.ttf` / `bahnschrift.ttf`（西文字体，没有中文字形，中文会变成方框乱码）。v1.0.6 起 Auto-ZH 会在游戏启动早期（ViceHook 加载插件时）把 `shvi_core.dll` 里这三个文件名等长改成系统中文字体（等线 `Deng.ttf` / `Dengb.ttf`，其次 `simhei.ttf`、`msyh.ttc`），并自动备份为 `shvi_core.dll.autozh.bak`；改完重启一次游戏即可，之后每次启动（以及 DuoMP 更新后）都会自动重新检查并打补丁。

### 依赖

- GTA VI 1.0.2.1 + VODKA 等兼容层
- **ViceHook 0.27 或更新**（本模组为 ViceHook `.asi` 插件）
- 推荐 **Kerosene 0.14+**（提供设置页面；没有 Kerosene 时使用 ViceHook 菜单页）
- VISE（如果要让 VISE 语言包词条生效）

## 游戏内菜单

`Kerosene 菜单 (F4) > Addons > 自动汉化 Auto-ZH`：

- **状态**：最近一次应用/更新结果
- **语言包版本**：当前 `mods\AutoZh\pack\manifest.json` 的版本
- **启用自动汉化**（默认开）：关闭后不读写任何文件、不替换文本标签
- **启动时自动应用**（默认开）：每次启动自动套用语言包
- **强制 Kerosene 中文**（默认开）：把 `mods\Kerosene\settings.ini` 的 `language` 设为 `zh-CN`
- **立即应用语言包**：手动重新扫描并应用（适合新装/更新模组后）
- **检查并更新语言包**：从 GitHub 下载最新社区语言包并应用
- **恢复模组原文件备份**：还原所有被本模组改过的文件，并删除新增的覆盖层文件
- **打开数据文件夹**：打开 `mods\AutoZh`

配置文件：`mods\AutoZh\config.ini`；备份：`mods\AutoZh\backups.txt`。

## 语言包结构与贡献

语言包是纯 JSON（UTF-8），放在 `pack/` 下，`pack/manifest.json` 列出所有包文件。仓库 CI 会用
`node tools/validate-pack.js` 校验格式、占位符（`%s/%d/%%`）和路径安全。

```jsonc
// pack/manifest.json
{
  "schema": 1,
  "name": "GTA6 模组自动汉化语言包",
  "version": "2027.01.02.2",
  "files": ["packs/kerosene-addons.json", "packs/vise-ui.json", "packs/redline.json", "packs/x3gps.json"]
}
```

### 1. `kerosene-locale`（Kerosene 本体 / 任何 Kerosene Addon）

```json
{
  "schema": 1,
  "type": "kerosene-locale",
  "id": "kerosene-core-and-addons",
  "name": "Kerosene 0.15.7 核心与扩展界面",
  "strings": {
    "Body Presets": "体型预设",
    "Wheel Speed": "车轮速度"
  }
}
```

不需要手写哈希：模组运行时自动对英文原文计算 FNV-1a 64 位哈希并写入 `zh-CN.ini`。
因此只要某个新模组使用 Kerosene Addon API，把它的英文界面文本加进这里就能自动汉化，而不用改它的 `.asi`。

### 2. `vise-locale`（VISE 菜单 / VISE 插件）

```json
{ "schema": 1, "type": "vise-locale", "id": "vise-mod-ui", "name": "VISE 1.3.0 新功能与模组页面通用词条", "strings": { "Redline Suite": "Redline 套件", "Studio 2D Preview Capture": "影棚 2D 预览抓取" } }
```

运行时合并到 `plugins\locales\zh-CN.json`（已存在的键跳过）。

### 3. `file-patch`（Luau 脚本 / HTML / 配置等文本文件）

```json
{
  "schema": 1,
  "type": "file-patch",
  "id": "redline-suite-zh",
  "name": "Redline 套件 1.1.3 简体中文",
  "detect": ["scripts/Redline.luau"],
  "patches": [
    {
      "path": "scripts/Redline.luau",
      "from": "p:add_action(\"home\",\"<  Redline Suite\",\"Return to all sections.\"",
      "to": "p:add_action(\"home\",\"<  Redline 套件\",\"返回全部分组。\""
    }
  ]
}
```

- `detect` 中任意文件不存在就跳过（视为未安装该模组）。
- `files` 可新增或更新文件（例如只含译文数据的 Lua 覆盖层）；`patches` 做精确字符串替换（自动兼容 CRLF），若 `to` 已存在则跳过（幂等）。
- 覆盖层只放译文数据，不复制原模组代码；路径必须是游戏目录内的相对路径且不能含 `..`。

### 4. `binary-patch`（二进制内嵌字符串，如 x3GPS 菜单）

```json
{
  "schema": 1,
  "type": "binary-patch",
  "id": "x3gps-zh",
  "name": "x3GPS 0.5.0 简体中文（原生菜单二进制补丁）",
  "detect": ["mods/x3GPS.dll"],
  "patches": [
    { "path": "mods/x3GPS.dll", "offset": 413584, "from_base64": "...", "to_base64": "..." }
  ]
}
```

- 只替换二进制中原有的 UTF-16LE / ASCII 字符串，`from_base64` 与 `to_base64` 解码后**必须等长**（中文译文较短时用 `\0\0` 补齐），因此不会改变文件大小和内部偏移。
- 可选 `"offset": 字节偏移`：先校验该偏移处的原始字节，再原地写入（适合 Florinida FR 这类 99MB、两千多条字符串的 DLL，读取/写入各一次完成）；偏移不匹配则视为模组版本不同并跳过。
- 不带 `offset` 的规则会搜索 `from` 字节并替换（如 DuoMP 的字符串规则）；x3GPS 0.5.0 的 148 条文本均带 `offset` 精确写入（`Off`、`style` 等短词在文件中有重复出现，按偏移只改界面槽位）。
- 若文件里已存在 `to` 字节则视为已应用；找不到 `from` 时跳过并提示，不会破坏原文件。
- 第一次修改前会备份原文件（如 `mods\x3GPS.dll.autozh.bak`、`mods\Florinida FR.dll.autozh.bak`、`plugins\VIronMan.asi.autozh.bak`），可一键恢复。
- **文件被游戏占用时的内存补丁（v1.0.3+）**：已加载的 DLL/ASI 会被 Windows 锁定，无法写回磁盘。此时 Auto-ZH 会按 PE 节区把文件偏移换算成内存地址，对已加载模块直接打内存补丁，当前这一局立即生效（例如 x3GPS、VIronMan、Florinida FR 的 DLL 字符串）；状态会记录“文件被占用，已通过内存补丁立即生效”。这类模组每次启动都会自动在内存里应用中文，无需额外操作。需要持久化到磁盘（或在模组未加载时）只要先关游戏再运行一次外部补丁脚本/语言包即可。
- 注意：`FlorinidaHud.renderer` 是独立进程，若它已启动并锁住文件，内存补丁无法跨进程；请关闭游戏后运行 `florinida-fr/tools/patch-florinida.js` 持久化，或让 Auto-ZH 在启动早期写入成功。

### 5. `game-labels`（游戏文本标签）

```json
{
  "schema": 1,
  "type": "game-labels",
  "id": "some-mod-labels",
  "name": "示例标签",
  "labels": [
    { "label": "APP_TITLE_KEY", "text": "中文标题" },
    { "hash": "0x2AA4BEB8", "text": "中文标题" }
  ]
}
```

运行时通过 `textLabelSet(hash, text)` 替换；最多 256 个（ViceHook 上限）。

## 当前语言包覆盖

- `packs/kerosene-addons.json`：443 条（Kerosene 0.15.7-alpha：新增 109 条，覆盖“已知恶意文件”拦截与恶意软件警告流程、EngineHook / CNF 冲突提示、剧情任务提示等；保留核心与 Addon 既有 334 条；清理 231 条 0.15.7 中已不存在的旧词条，如旧版 Better Speedometer、Kerosene Multi 等）
- `packs/vise-ui.json`：84 条（Redline 相关 VISE 页面词条 37 条 + VISE 1.3.0 新增的影棚 2D 预览抓取、自动抓拍、预览缓存清理等 47 条）
- `packs/redline.json`：Redline 套件 1.1.3 43 条补丁规则（VISE 扩展页 7 个分组/设置说明/恢复默认 + 手机面板标题/名称/提示/确认页/按键提示，含 12 项风格设置与新增开关；1.1.3 仅改动内部计时与日志，界面文本与 1.1.2 相同）
- `packs/x3gps.json`：x3GPS 0.5.0 原生菜单 148 条 UTF-16 文本（带 `offset` 精确写入：标签页、路线/站点/风格/外观设置、兴趣点 20 项、语音导航、自动转向、缩放与地图位置、自动驾驶提示等）
- `packs/florinida-fr.json`：Florinida FR 1.0.0 共 2374 条界面文本（UTF-16LE 原位替换，2382 条偏移规则，含完整长句优先去重）+ `FlorinidaHud.renderer` 3 处 ImGui 字体替换为微软雅黑（`msyh.ttc` / `msyhbd.ttc`）；译文数据来自本仓库的 GPL-3.0-or-later 译文对照表（原作者 ItsMK1，GPL-3.0）
- `packs/ironman.json`：VIronMan 0.3.0 共 109 条 HUD/武器轮盘/扫描器文本 + 6 对 `CLICK`/`RIGHT CLICK` 提示键 + 6 个内嵌字体名改为微软雅黑/等线（127 条偏移规则）；仅包含译文差异，作用于用户自己的官方 0.3.0 文件，原作版权归 ApolloVulpez（All rights reserved），仅供个人本地使用，与本项目无关联或背书
- `packs/duomp.json`：DuoMP 0.4.8 F6 菜单与 SHVI 覆盖层中文字体支持（`memory_only` 内存补丁）
- `packs/vicegarage.json`：ViceGarage 0.6.1 手机应用（`plugins/ViceGarage.asi`，126 条偏移规则：内嵌 `LANG_ZH_TW` 资源名等长改为 `LANG_ZH_CN`，RT_RCDATA 内 134 条 JSON 译文中 125 条繁转简，其余 9 条繁简同形）——简中游戏（`zh-hans`/`zh-cn`）直接命中内嵌简体资源，不再回退英文；文件长度与偏移不变，备份 `ViceGarage.asi.autozh.bak`
- `packs/spool-redline.json`：Spool（Redline 音频，`plugins/Spool.asi` 0.47-road.8-diag）原生快速菜单（Ctrl+F7）与设置页 106 条界面文本（分组标题、开关名、说明句、底部按键提示）汉化，173 条偏移规则：在 5 个原字符串区块内紧缩重排译文并填零，同步更新 130 个 8 字节字符串指针与 27 处 RIP 相对代码引用；文件长度不变，备份 `Spool.asi.autozh.bak`

**已由模组官方内置简体中文、不再需要语言包覆盖的模组：**

- **Bank Heist Mod 1.1.6**：`scripts/lib/bhm_words.luau` 自带 244 条文本的简体中文列，设置页可选语言或跟随游戏简中；旧的 `bank-heist.json` 覆盖层已移除（否则会用旧译文覆盖官方译文）。
- **Real Garages VI 0.35.0**：官方自带 `real_garages_lang_zh.luau`（1618 条）与 Sunshine 手机端 `lang/zh.json`（319 条），并支持游戏简中自动识别；`packs/real-garages-zh.json` 已移除。若手机应用语言仍显示英文，可把官方 `lang/zh.json` 按 `WORDS['zh'] = {...};` 的格式另存为同目录 `lang/zh.js`（网页加载的是 `.js`）。
- **Homestead 0.6.1**：原生插件内置 12 种语言（含简体中文），跟随系统/游戏语言。
- **Airlift 1.2**：`scripts/lib/airlift_woorden.luau` 内置 13 种语言（含简体中文），`LANGUAGE = "AUTO"` 跟随游戏语言。它同时依赖 **phone-kit 0.3.0** 运行时（`plugins/phone-kit.asi`、`plugins/PhoneKit/phone-kit-host.exe`、`scripts/phone_kit_runtime.luau`、`scripts/phone_kit/sdk/`）；缺少时进游戏会提示缺少组件、手机里也没有 Airlift 应用。该运行时不属于语言包，请从 phone-kit 官方发布页单独安装。
- **Real Garages VI 0.35.0 Sunshine 手机端**：手机浏览器界面需要 `scripts/real_garages_phone/sdk/phone.js`（以及同目录 `phone.css`）；该文件缺失时 Sunshine 应用打不开（`real_garages_phone.log` 会写 `cannot read sdk/phone.js`），从官方模组压缩包补回即可，官方 `lang/zh.js` 已是简体。
- **LeonidaMap**：`mods/LeonidaMap/data/lang/zh.txt` 官方完整中文（en/zh 各 611 键，缺失 0）。

## 限制（诚实说明）

- 只能自动汉化“有文本入口”的模组：Kerosene Addon 页面、VISE 语言表、可替换的脚本/HTML/配置文本、游戏文本标签。
- 纯二进制中硬编码英文且不经过 Kerosene/VISE 文本查找的模组（例如 Better Exhaust Flames 菜单、CodeTap 叠加提示、Better Speedometer 自绘 HUD 文字），需要作者提供语言接口，或由社区以 `file-patch` / `binary-patch` 方式补充；x3GPS、Florinida FR、VIronMan、ViceGarage、Spool（Redline 音频）已通过 `binary-patch` 完成汉化。
- Real Garages VI 0.35.0 与 Bank Heist Mod 1.1.6 起官方已内置简体中文，本语言包不再修改它们的文件；其 C++/ASI 插件（rgvi-loadout / rgvi-perf / rgvi-jammer / rgvi-pictures / rgvi-phone）只输出英文日志与底层功能，不在语言表范围内。
- 原生 C++ 插件（Homestead 0.6.1、Airlift 1.2 等）若官方已内置中文则直接使用官方译文；纯硬编码英文且无语言接口的插件（如 Better Exhaust Flames 菜单、CodeTap 叠加提示、MFGUnlocker、BetterExhaustFlames、VI-CopBlips 等）仍需作者提供语言接口，或由社区以 `binary-patch` 方式逐个补充。
- Spool（Redline 音频）的汉化为“区块内重排”：把 106 条超长于原文的中文译文压缩到原英文字符串区块容量内，并同步修正全部指针与代码引用；若作者更新 `Spool.asi` 改变字符串或布局，补丁会整体不匹配并跳过（不会破坏文件），需随新版本重做。
- VISE 1.3.0 自带社区简体中文包（`plugins/locales/zh-CN.json`，本语言包再合入 47 条新功能词条）；VISE 内置训练器/生成器等深层页面仍有部分词条未被社区包翻译（缺失约 280 条），不影响主要菜单与模组页面。
- `binary-patch` 仅适用于字符串独立的 ASCII/UTF-16LE 文本且中文长度不超过原串；若模组更新改变了字符串或布局，补丁会自动跳过而不会破坏文件。Florinida FR 的译文对照表仍缺 1 条（`Hamlet City`，疑为拼接/地名）以及 236 处属于长句后缀的重复文本（由完整长句条目覆盖）；HUD 中文排版若在特定分辨率下偏宽，属于 FlorinidaHud.renderer 固定布局限制。
- 版权：`packs/florinida-fr.json` 的译文数据沿用 GPL-3.0-or-later（Florinida FR © ItsMK1，GPL-3.0）；`packs/ironman.json` 仅含译文差异，VIronMan © ApolloVulpez（All rights reserved），仅供用户在本机对自己合法下载的官方 0.3.0 文件做个人使用，请勿分发修改后的 ASI；本项目与两位作者均无关联或背书。
- 覆盖层补丁依赖模组版本；模组更新后如 `from` 文本变化会记录“补丁未匹配”并跳过，不会破坏模组。
- 修改 Kerosene/VISE 语言文件后若当前已在运行，需重载插件（ViceHook Insert）或重启游戏让语言表重新读取；Kerosene-multiplayer 的语言条目写入 `mods\Kerosene\locales\zh-CN.ini` 后请在下一局查看生效。

### 排障：为什么某模组没自动汉化？

1. 确认使用最新 Release（v1.0.6+，语言包 `2027.01.02.2`）；检查 `mods\AutoZh\pack\manifest.json` 的 `version` 是否最新。旧版压缩包没有 x3GPS 等语言包。
2. 检查 `vise.log` 里的 `[AutoZh]` 行：会写明 `语言包 ... 已应用: ...` 与 `跳过 XXX（未检测到 路径）`、`内存补丁 ...` 或 `版本不匹配`。
3. 确认模组文件位置：
   - x3GPS：`mods\x3GPS.dll`（0.5.0）
   - Kerosene：`mods\Kerosene.asi` + `mods\Kerosene\locales\en-US.ini`（0.15.7-alpha，7195 条可译文本）
   - VISE：`plugins\vise-menu.asi` + `plugins\locales\zh-CN.json`（1.3.0）
   - VIronMan：`plugins\VIronMan.asi`（0.3.0）
   - Florinida FR：`mods\Florinida FR.dll` + `mods\FlorinidaHud.renderer`（1.0.0）
   - Redline：`scripts\Redline.luau`（1.1.3）；Redline 音频（Spool）：`plugins\Spool.asi`（0.47-road.8-diag）
   - ViceGarage：`plugins\ViceGarage.asi`（0.6.1，手机应用界面语言取自该文件内嵌资源）
   - Bank Heist Mod：`scripts\bhm.luau`（1.1.6，官方内置中文）、Real Garages VI：`scripts\lib\real_garages_lang.luau`（0.35.0，官方内置中文）、Homestead 0.6.1、Airlift 1.2（均官方内置中文，无需语言包）
4. 若从旧版升级：覆盖解压后先启动一次（Auto-ZH 会写入新词条/执行内存补丁），再重启一次或按 ViceHook 重载键让 Kerosene 重新读取 `zh-CN.ini`。

## 启动前汉化工具（Rust，独立软件）

除了游戏内插件，本仓库还提供一个用 **Rust** 编写的独立 GUI 软件 **GTA6AutoZhTool.exe**（源码在 `tool-rs/`，后续更新都用 Rust）：
在启动游戏之前，由用户自己选择游戏目录，把已安装模组的文件直接改好——避免进入游戏后才注入、文件被占用或加载时机不确定造成的汉化失败。

- 下载：Releases 中的 `GTA6AutoZhTool-v2.0.1-rust.zip`（含 exe + pack + 使用说明.txt，无需安装，需要 Windows 10/11）。
- Gitee 镜像：<https://gitee.com/jerryjackc/gta6-auto-zh>（国内下载/检索更快；工具的“在线更新语言包”会**优先从 Gitee** 拉取 `pack/`，失败再自动回退 GitHub）。
- 功能：Kerosene 词条注入并设为 zh-CN、VISE 词条合并、Luau 文件补丁（Redline）、x3GPS / Florinida FR / VIronMan / ViceGarage / Spool（Redline 音频）二进制等长替换、
  DuoMP F6 菜单（`duomp.asi` 与 `duomp.dll` 同步修改保持字节一致，启动器仍显示“准备就绪”）+ `shvi_core.dll` 菜单中文字体修复、
  所有被改文件首次修改前自动备份 `*.autozh.bak`、可一键“恢复备份”，可反复运行（已汉化的不会重复改）。
- 从源码构建：`cd tool-rs && cargo build --release`（需要 Rust 工具链 + MSVC 链接器），产物 `tool-rs/target/release/gta6-auto-zh-tool.exe`，打包时改名为 `GTA6AutoZhTool.exe` 并和 `pack/` 放一起。
- 在线语言包源：Gitee `https://gitee.com/jerryjackc/gta6-auto-zh/raw/main/pack/` 优先，GitHub `https://raw.githubusercontent.com/jerryjackc/gta6-auto-zh/main/pack/` 备用。

## 从源码构建

需要 Windows + Visual Studio 2022（含 C++ 桌面生成工具）与 CMake 3.21+：

```bat
build.cmd
```

产物：`build\Release\GTA6AutoZh.asi`，同时构建 ViceHook 插件模拟器 `build\vhsim\vhsim.exe` 并跑冒烟测试。
打包发布：

```bat
node tools\validate-pack.js
node tools\build-release.js
```

## 致谢与许可

- 本仓库原创部分：**GPL-3.0-or-later**（见 `LICENSE`）。
- 开发模板与 SDK 参考：[vilaherba-design/gta6-mod-team](https://github.com/vilaherba-design/gta6-mod-team)（ModDev kit）。
- 第三方组件许可见 [THIRD_PARTY.md](THIRD_PARTY.md)：ViceHook SDK（MIT）、Kerosene Addon 接口头文件（MIT）。
- 灵感来源：CFPA Org 的 Minecraft 模组语言包与 I18nUpdateMod3。
- 许多现有模组的中文翻译数据来自本机社区/作者公开文本，欢迎提交 PR 扩充 `pack/`。
