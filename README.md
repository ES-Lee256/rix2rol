# RIX → ROL 转换器
Converts SOFTSTAR RIX to AdLib ROL and BNK (or INS), which is the matching instrument file for ROL.

请先从本仓库的 **Releases** 页面下载发行版。发行版最新稳定版只支持DOS，请下载后于DOS环境(如DOSBox)中运行此程序。

- **`rixrol.exe`**： DOS 命令行版本。可在 DOS 系统或 DOSBox 下运行。建议使用v1.1稳定版本，v1.0版不支持导出bnk。

下载即可使用。

v1.0版本的README参阅[此处](./READMEv1.0.md)。

## 功能简介

本工具将大宇资讯的 `.RIX` 音乐文件转换为 AdLib Visual Composer 可读取的 `.ROL` 工程，并从 RIX 内嵌乐器库中导出对应的 `.INS` 音色文件，默认合并为 `.BNK` 。

- 还原音符、音色切换、音量和音高事件。
- 输出包含 45 条轨道结构的 ROL 工程及其 INS 音色文件。
- 默认使用适合 Composer 的时间轴设置；遇到过长的曲目时会调整时间网格，保留事件并提示量化误差。
- 转换完成后会对 ROL 结构进行校验。

有关 RIX、ROL、INS 文件结构和转换规则的详细分析，请参阅[格式分析报告](./ROL_RIX_分析报告.md)。

## 命令行

在DOS中运行 `rix2rol.exe`，将输入文件路径作为参数：

```text
rixrol.exe 曲子.RIX
```

默认会在输入文件旁生成 `<文件名>_ROL` 文件夹。也可以指定输出目录：

```text
rixrol.exe 曲子.RIX -o 输出目录
```

显示帮助信息：

```text
rixrol.exe -h
```
或

```text
rixrol.exe --help
```

进入交互式操作：

```text
rixrol.exe -intop
```

交互式操作的详情如下：
```test
Input .RIX Filename:(这里可直接免去文件扩展名输入,也可以带文件扩展名输入，也可输入文件完整路径名称)
The defalt config(Y/N):(Y可以直接进入转换流程而不再由用户输入参数,因为这是相当于命令行当中的rixrol xxx.rix，选N继续看下面)
Output Bank/Instrument Type(B=.BNK,I=.INS):
Output directory name:(可空，相当于直接放到根目录)
Console output to file(Y/N):(这一条就是打印日志输出到txt选项)
Else commands(use commands in help information)
-- max-ticks N      Max timeline ticks (default: 7500)
-- tick-ms MS       Force milliseconds per tick
-- bpm BPM          Specify BPM
-- tick-beat N      Specify ticks per beat
-- beat-measure N   Beats per measure (default: 4)
-- scale-x N        ROL editor X scale (default: 56)
-- scale-y N        ROL editor Y scale (default: 48)
Input here:(可以空置，输入其中任何一个参数都必须依照给定的格式)
```

常用参数：

| 参数 | 默认值 | 说明 |
|---|---:|---|
| `-o`, `--out DIR` | `<文件名>_ROL` | 指定输出目录 |
| `--max-ticks N` | `7500` | 时间轴上限；超出时会尝试使用更粗的时间网格 |
| `--tick-ms MS` | 自动 | 指定每个 tick 的毫秒数 |
| `--bpm BPM` | 自动 | 指定 BPM；需要同时指定 `--tick-beat` |
| `--tick-beat N` | 自动 | 指定每拍的 tick 数；需要同时指定 `--bpm` |
| `--beat-measure N` | `4` | 每小节拍数 |
| `--scale-x N` | `56` | ROL 编辑器横向缩放 |
| `--scale-y N` | `48` | ROL 编辑器纵向缩放 |
| `-ins` | 无需额外加值 | 输出.ins文件而非.bnk文件 |
| `-notxt` | 无需额外加值 | 不输出.txt格式的日志文件 |
| `-intop` | 无需额外加值 | 进入交互式操作 |
| `-h`, `--help` | 无需额外加值 | 显示帮助信息 |

例如，指定 BPM 和每拍 tick 数：

```text
rixrol.exe 曲子.RIX --bpm 120 --tick-beat 4
```

想要更长的精确时间轴，可将上限提高至 ROL tick 字段允许的范围：

```text
rixrol.exe 曲子.RIX --max-ticks 60000
```

提高上限可能生成超出 AdLib Visual Composer 常见可用范围的工程；如优先考虑 Composer 兼容性，请保留默认的 `7500`。

## 输出文件

转换后会生成：

- `<文件名>.ROL`：音乐工程文件，可在 AdLib Visual Composer 中打开。
- 一个 `<文件名>.BNK` 或多个 `ins<num>.INS` 文件：从 RIX 内嵌乐器记录导出的音色文件。
- `<文件名>.txt`：导出日志默认生成。

在 Composer 中打开 ROL 时，请将生成的 BNK 使用 Composer 的 Instrument bank file 选择此 `.BNK` 文件导入。或者把导出的 `.INS` 文件通过 OPL3 bank editor 这样的工具合并成一个 `.BNK` 文件，再导入 Composer。

## 转换说明与限制

- RIX 将音乐事件编码为按毫秒推进的指令流；ROL 则使用 tick 表示事件时间。程序会根据事件时刻选择时间网格。
- 默认上限为 `7500` tick，以兼顾 AdLib Visual Composer 的兼容性。曲目超出上限时会整体调整到更粗的网格，事件保留，但时间精度可能降低；日志会报告量化误差。
- RIX 不保存 ROL 的轨道名称、编辑器缩放等全部工程信息，因此输出 ROL 中这些无法从 RIX 恢复的字段会使用默认值。
- 生成的 `.INS` 来自 RIX 内嵌音色记录；原文件中未被引用的音色等无法通过音乐事件完整恢复的内容不保证保留。

## 支持的游戏

本工具面向使用 RIX 音乐文件的游戏资源，相关游戏包括：

- 仙剑奇侠传(DOS)
- 魔神战记2
- 妖魔道
- 魔法世纪2
- 天使帝国2
- 明星志愿
- 正宗台湾十六张麻将
- 正宗台湾十六张麻将2
- 大富翁3
- 格斗拳王
- 蜥蜴超人L-MAN
- 春秋争霸战2

实际转换取决于输入文件是否为有效且受支持的 RIX 文件。

如果上述对应游戏的`RIX`文件被打包进了游戏资源包内(如仙剑奇侠传(DOS)的`mus.mkf`文件)，则需要将`RIX`文件从对应游戏包中解包出来，并使用本工具进行转换。`rix`专解工具参见我的这个开源项目：[点此跳转](https://github.com/ES-Lee256/Cut-game-package-to-get-RIX)。当然`mkf`文件有专门的打包解包工具，也在Github上有开源项目，详情可以自己查找。
