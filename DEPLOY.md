# 部署说明 — FFXV Native Environment Editor v1.1.1

本文说明如何把构建产物安装到《最终幻想15》Windows 版，以及常见问题。

## 1. 前提

- 已成功构建，得到：
  - `dinput8.dll`
  - `FFXVNative\` 文件夹（内含 `ffxv_native.ini`、`scripts\` 等）
- 游戏为 **FINAL FANTASY XV Windows Edition**（Steam / 其他正版 PC 版均可）
- 游戏主程序一般为：`ffxv_s.exe`（与之同目录即为「游戏根目录」）

默认构建产物位置：

```
build\dist\dinput8.dll
build\dist\FFXVNative\
```

## 2. 安装步骤

1. **完全退出游戏**（含托盘、启动器残留进程）。
2. 打开游戏根目录（含 `ffxv_s.exe` 的文件夹）。
3. 将以下内容复制到该目录：
   - `dinput8.dll` → 与 `ffxv_s.exe` **同级**
   - 整个 `FFXVNative` 文件夹 → 与 `ffxv_s.exe` **同级**
4. 最终结构示例：

```
<游戏根目录>\
  ffxv_s.exe
  dinput8.dll              ← 本工具
  FFXVNative\
    ffxv_native.ini
    scripts\
      00_weather_hotkeys.lua
    logs\
    presets\
    plugins\
  （其他原有游戏文件…）
```

5. 正常启动游戏。加载成功后，游戏内应出现本工具界面（默认热键以 `ffxv_native.ini` / 程序内设置为准；紧急重置一般为 **Ctrl+F10**）。

## 3. 配置与数据位置

| 路径 | 用途 |
|------|------|
| `FFXVNative\ffxv_native.ini` | 热键、开关等配置 |
| `FFXVNative\presets\` | 预设保存目录 |
| `FFXVNative\scripts\` | Lua 脚本（如热键示例） |
| `FFXVNative\plugins\` | 可选插件 DLL |
| `FFXVNative\logs\` | 运行日志（自动轮转，数量有上限） |

修改 `ini` 或脚本后，一般需重启游戏或按工具内说明重新加载。

## 4. 卸载

1. 退出游戏。
2. 删除游戏根目录下的：
   - `dinput8.dll`
   - 整个 `FFXVNative\` 文件夹  
3. 不要删除游戏自带的其他文件。

若曾使用过其他也占用 `dinput8.dll` 的注入型 MOD，卸载本工具后如需恢复其他 MOD，请按其说明重新放置对应的 `dinput8.dll`。

## 5. 与其他 MOD 共存

- 本工具通过 **dinput8 代理** 注入。同一时刻游戏根目录通常只能有一个 `dinput8.dll`。
- 若需与其他 dinput8 类工具链合，需自行做加载链或使用支持链式加载的方案；本仓库不附带通用链式加载器。
- 资源替换类 MOD（如 Flagrum 包体）一般可与本工具同时使用；若出现冲突，可尝试只保留一侧排查。

## 6. 常见问题

**游戏启动后没有界面**

- 确认 `dinput8.dll` 与 `FFXVNative` 都在 `ffxv_s.exe` 同级目录。
- 查看 `FFXVNative\logs\` 是否有新日志；无日志可能表示 DLL 未被加载（路径错误或被安全软件拦截）。
- 以管理员身份运行一次游戏，或将游戏目录加入杀软排除。

**构建能过，游戏崩溃**

- 确认是 64 位游戏 + 本工具的 x64 构建，不要混用 32 位。
- 更新显卡驱动；关闭其他注入工具后再试。
- 保留 `logs` 便于排查。

**杀毒软件报毒**

- 注入型 DLL 容易被启发式误报。可添加信任后使用；请从你自己构建的产物安装，勿随意运行来路不明的 `dinput8.dll`。

## 7. 版本

当前文档对应：**v1.1.1**（Weather Catalog Hotfix）。

使用条款见 `NON_COMMERCIAL_NOTICE.md`。仅供非商业、个人与 MOD 创作使用。
