# DNF Buff 登记换装插件

DNF 86JP S4A21 客户端插件，提供 Buff 装备登记面板。在已适配 Buff 的施放或指定重算阶段，按登记方案读取装备并复用原生计算。作者：兮颜。许可证：MIT。

## 功能

- 当前默认启用41个登记技能，支持多 Buff 职业独立方案。
- 24个界面槽位：装备/称号、装扮、宠物。
- 拖入对应槽位即登记并保存，点击有登记的槽位即清除。支持关闭面板、重启后继续使用方案。
- 默认F11打开/关闭面板，快捷键通过INI修改。
- 施放或指定重算开始时确定逐槽来源；登记缺失或匹配不到时沿用实际穿戴，同次计算继续使用其快照。
- 波动刻印在每次自然／技能产印时读取登记，满印调用也会更新；生成间隔在开启时读取，修改后需重新开启。关联技能的额外产印条件和数量仍按实际穿戴判断。

## 本次更新

v1.1.2补齐群体Buff的登记参数／等级同步，并修复男女烈日自身光强、远古魔法书本机状态回调的模式对象读取。默认仍41项技能，不包含圣骑士三项祝福。所有参与组队的客户端应使用同一更新版本；已完成离线回归，真实联机仍待验收。详见[群体Buff说明](docs/PARTY_BUFFS.md)及[更新说明](CHANGELOG.md)。

v1.1.2同时包含v1.1.1的金玉等装备事件参数累计修复。可下载配套Win32预编译包直接使用，或下载源码自行编译。

## 直接使用 Release

下载预编译Release包，将其中的 `BuffRegistrationPlugin.dll`、`BuffRegistration.ini`、`BuffRegistration.xui` 放入兼容客户端根目录。安装和加载顺序见[使用说明](docs/USAGE.txt)。INI仅提供快捷键配置：

```ini
[BuffRegistration]
WindowHotkey=F11
```

支持字母、数字、F1–F24、常用键名、小键盘、OEM符号键，以及十进制或十六进制Windows虚拟键码。修改后正常重启客户端。

## 自行编译

需要Windows、Visual Studio 2022或Build Tools 2022、MSVC v143 x86/x64工具及Windows 10/11 SDK。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```

产物在 `Release/`。也可以打开 `BuffRegistrationPlugin.sln`，选择 `Release | Win32` 编译；VS直接编译的DLL在 `build/Win32/Release/`，需同时取用 `config/` 的INI和 `resources/` 的XUI。详见[构建说明](docs/BUILD.md)。

## 调整启用技能

编辑 `src/core/BuffSupportConfig.h` 中 `BuffSupportConfig` 表每行的 `enabled` 字段（名称后的 `true/false`），再重新编译。保持行顺序、技能ID、职业ID和专精值不变。关闭技能不会删除它已保存的方案；重新启用后可以继续使用。[技能清单与开关说明](docs/SKILLS.md)

追加尚未适配的技能需要实现其计算/施放入口和图标等配套，不能仅新增一行配置。

## 兼容范围

针对86JP S4A21的特定原生地址布局及GameNative API v1。不是跨版本通用插件。不同客户端、加载器或PVF不保证兼容；现有技能对登记装的收益，以手动穿Buff装施放后换回输出装的表现为准。

运行需要兼容的 `GameGaurd.dll` 插件加载器和 `GameNative.dll`，其中GameNative必须先于本插件加载。本仓库及Release包不附带游戏客户端、PVF、上述外部模块或游戏图片资源。

## 目录

- `src/`：生产源码。
- `build-config/` 与解决方案：Win32 DLL工程。
- `config/`：面板快捷键配置。
- `resources/`：登记面板XUI，引用客户端已有界面资源。
- `docs/`：构建、使用、技能配置和结构说明。
- `build.ps1`：编译并整理当前Release文件。

`build/`、`Release/`、运行日志和玩家方案不纳入Git。源代码上传仓库，预编译ZIP通过仓库的Releases单独分发。

## 许可

[MIT License](LICENSE)，Copyright © 2026 兮颜。项目许可不涵盖外部游戏文件或第三方模块。
