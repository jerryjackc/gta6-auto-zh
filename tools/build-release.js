#!/usr/bin/env node
// Build a release ZIP laid out for direct extraction into the GTA VI runner folder:
//   mods/GTA6AutoZh.asi
//   mods/AutoZh/pack/...
//   mods/AutoZh/README.txt
// Usage: node tools/build-release.js
'use strict';
const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');

const ROOT = path.resolve(__dirname, '..');
const manifest = JSON.parse(fs.readFileSync(path.join(ROOT, 'pack', 'manifest.json'), 'utf8'));
const pkg = JSON.parse(fs.readFileSync(path.join(ROOT, 'package.json'), 'utf8'));
const asi = path.join(ROOT, 'build', 'Release', 'GTA6AutoZh.asi');
if (!fs.existsSync(asi)) {
  console.error('Missing build/Release/GTA6AutoZh.asi. Run build.cmd first.');
  process.exit(1);
}
const dist = path.join(ROOT, 'dist');
const stage = path.join(dist, 'stage');
const zipName = `GTA6AutoZh-v${pkg.version}-pack-${manifest.version}.zip`;
const zipPath = path.join(dist, zipName);
fs.rmSync(stage, { recursive: true, force: true });
fs.mkdirSync(stage, { recursive: true });

function copyDir(src, dst) {
  fs.mkdirSync(dst, { recursive: true });
  for (const entry of fs.readdirSync(src, { withFileTypes: true })) {
    const s = path.join(src, entry.name);
    const d = path.join(dst, entry.name);
    if (entry.isDirectory()) copyDir(s, d);
    else fs.copyFileSync(s, d);
  }
}

fs.mkdirSync(path.join(stage, 'mods'), { recursive: true });
fs.copyFileSync(asi, path.join(stage, 'mods', 'GTA6AutoZh.asi'));
copyDir(path.join(ROOT, 'pack'), path.join(stage, 'mods', 'AutoZh', 'pack'));
fs.mkdirSync(path.join(stage, 'mods', 'AutoZh'), { recursive: true });
fs.writeFileSync(path.join(stage, 'mods', 'AutoZh', 'README.txt'), `GTA6 Auto-ZH（GTA6 自动汉化）v${pkg.version}
语言包版本：${manifest.version}

本模组会读取同目录下的 pack/manifest.json，并在游戏启动时自动扫描、应用语言包：
- Kerosene 及其扩展页面：向 mods\\Kerosene\\locales\\zh-CN.ini 注入中文词条
- VISE 界面：向 plugins\\locales\\zh-CN.json 合并中文词条
- 文件补丁：为自带英文字符串的 Luau 脚本写入中文覆盖层（如 Bank Heist Mod）
- 二进制补丁：等长替换模组 DLL/ASI 内嵌英文（x3GPS、Florinida FR、VIronMan 等；首次修改前备份为 *.autozh.bak）
- 内存补丁：DuoMP 联机的 F6 菜单中文（只改进程内 duomp.asi，不改磁盘文件、不影响 DuoMP 启动器校验）
- DuoMP 中文字体：把 mods\\duomp\\shvi\\shvi_core.dll 里写死的 segoeui.ttf / segoeuib.ttf / bahnschrift.ttf 等长改成系统中文字体（Deng.ttf / Dengb.ttf 等），启动早期自动执行并备份为 .autozh.bak
- 游戏文本标签：通过 ViceHook 的 textLabelSet 替换指定文本标签

游戏内菜单位置：Kerosene 菜单（默认 F4）> Addons > 自动汉化 Auto-ZH
若未安装 Kerosene：ViceHook 菜单内也有“自动汉化 Auto-ZH”页面。

配置与备份记录保存在本目录（mods\\AutoZh）：
- config.ini：启用自动汉化 / 启动时自动应用 / 强制 Kerosene 中文
- backups.txt：被修改文件的备份列表（原文件备份为 *.autozh.bak）
- pack/：语言包数据，可从菜单“检查并更新语言包”在线更新

卸载：删除 mods\\GTA6AutoZh.asi 与 mods\\AutoZh 文件夹；如需恢复被改过的模组文件，
请先在菜单里执行“恢复模组原文件备份”，再删除本模组。

开源仓库：https://github.com/jerryjackc/gta6-auto-zh
许可：GPL-3.0-or-later（第三方 SDK 见仓库 THIRD_PARTY.md）
`, 'utf8');

if (fs.existsSync(zipPath)) fs.rmSync(zipPath, { force: true });
const ps = `Compress-Archive -Path '${stage.replace(/'/g, "''")}\\*' -DestinationPath '${zipPath.replace(/'/g, "''")}' -Force`;
execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', ps], { stdio: 'inherit' });
fs.rmSync(stage, { recursive: true, force: true });
console.log('Release ZIP:', zipPath);
console.log('Size:', fs.statSync(zipPath).size, 'bytes');
