# GTA6 Auto-ZH 语言包

类似 CFPA 的 Minecraft 模组语言包：这里只有**纯翻译数据**，由 `GTA6AutoZh.asi` 自动加载并应用到已安装的模组。

## 目录

- `manifest.json`：版本与包文件列表
- `packs/*.json`：按模组/功能划分的语言包

## 添加或修改译文

1. 选择类型：
   - Kerosene 本体 / Kerosene Addon 页面文本 → `kerosene-locale`，把英文原句作为键、中文作为值加入 `strings`。
   - VISE 语言表 / VISE 扩展页 → `vise-locale`，同样是英文键 → 中文值。
   - 脚本/HTML/文本可替换的模组 → `file-patch`，用 `files` 写入纯译文覆盖层，用 `patches` 做最小接入替换。
   - 菜单文本以独立 ASCII/UTF-16LE 字符串存在于 DLL 内的模组 → `binary-patch`，`from_base64`/`to_base64` 必须解码后等长（中文更短时用 `\0\0` 补齐）；可加 `"offset"` 直接按字节偏移校验并写入（大文件推荐），不带 `offset` 则按字节搜索。每条规则可单独标注 `path`（如 `plugins/VIronMan.asi`、`mods/Florinida FR.dll`）。
   - 游戏文本标签 → `game-labels`。
2. 保留格式占位符：`%s`、`%d`、`%%` 的数量和顺序要和原文一致。
3. 运行校验与打包：

```bat
node tools\validate-pack.js
node tools\build-release.js
```

4. 发 PR 到 `pack/packs/` 与 `pack/manifest.json`（把新文件加入 `files`，并递增 `version`）。

## 注意事项

- 只提交你翻译的文本，不要复制原模组源码；`file-patch` 的覆盖层必须是纯译文数据。
- `file-patch` 的 `detect` 用来判断模组是否安装；`patches` 的 `from` 要尽量短且唯一，`to` 要包含 `from` 或不同文本以确保幂等。
- 不支持 `..`、绝对路径；不要写二进制文件。
- 硬编码在 `.asi` 里的英文（不经过 Kerosene/VISE 文本查找）可用 `binary-patch` 等长替换处理（参考 x3GPS / Florinida FR / VIronMan）；若字符串长度不够容纳中文或布局由固定贴图决定，则需作者提供语言接口。
- 版权：`florinida-fr.json` 的译文数据沿用 GPL-3.0-or-later（Florinida FR © ItsMK1，GPL-3.0）；`ironman.json` 仅含译文差异，VIronMan © ApolloVulpez（All rights reserved），仅供本机个人使用，请勿分发修改后的 ASI。
