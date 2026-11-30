# RNGapp 路网生成工具

本项目是独立的 Windows C++ 图形界面工程。原工程 `D:\VS\VSfiles\RoadNetworkGeneration` 未修改，也不依赖原工程目录运行。

## 启动

直接双击 `x64\Release\RNGapp.exe`。

1. 将接收机 CSV 拖入窗口，或点击“添加 CSV…”（支持多选）。列表显示文件名和完整路径，同一文件不会重复添加。
2. 可选择列表中的项目后点击“删除选中”，或点击“清空列表”。这两个操作只调整待处理列表，不删除磁盘文件。
3. 点击“选择文件夹…”选择结果目录。程序将结果直接写入所选目录，不再额外创建一层 output。
4. 点击“开始生成路网”。后台处理时可查看阶段状态与日志；输入列表和目录暂时锁定。
5. 成功后显示本次生成的 14 个文件及大小。点击“打开输出文件夹”查看。

同名结果会在全部生成成功后替换，其他文件不受影响。处理失败时不把旧结果显示为本次新结果；保存遇到文件占用时会尝试恢复原有结果。若系统阻止恢复，会报告保留的备份位置。生成中暂不支持取消，请等待完成后关闭窗口。

## 输出文件

| 文件 | 内容 |
|---|---|
| road_network.csv / road_network.json | 完整路网 |
| road_nodes.csv | 节点 |
| road_edges.csv | 边 |
| road_edge_points.csv | 完整边路径点 |
| road_coverage.bmp | 原始覆盖栅格 |
| road_coverage_closed.bmp | 5×5 闭运算覆盖 |
| road_skeleton.bmp | 骨架 |
| road_topology.svg | 节点及边编号图 |
| road_edges_simplified.csv | 简化边统计 |
| road_edge_points_simplified.csv | 简化路径点 |
| road_geometry_comparison.svg | 几何简化前后对照 |
| road_track_fit_points.csv | 逐形状点贴合度验证 |
| road_track_fit_summary.csv | 按输入文件批次汇总的验证统计 |

## 保留的算法规则

每个 CSV 独立执行读取、重复时间调整、有效点检查、轨迹分段及形状点筛选；不会把不同文件的首尾相连。分段后共同生成路网覆盖栅格，位置重叠的道路仍按原算法合并。

- 原有效点规则：固定解、有限数值、RMS/水平误差不超过 0.05 m。
- 原分段规则：无效点、非正时间差、超过 4 s 或超过 3 m/s 时断开。
- 形状点间距 0.05 m；栅格大小 0.2 m。
- 5×5 闭运算、原骨架细化和拓扑提取；几何简化容差 0.1 m。
- 原坐标恢复及 CSV/JSON/BMP/SVG 内容格式。

改造只增加界面、流程封装、资源清理、中文路径、输入错误检查和统一输出目录。CSV 仍采用原接收机的固定列布局，至少 50 列；兼容原 GBK 和 UTF-8 的“固定/浮动”字段。未扩展为通用带引号/含逗号字段的 CSV 解析器。损坏字段会报告文件名和行号；无有效轨迹点的文件会明确报错，不会静默跳过。

## Visual Studio 编译

打开 `RNGapp.slnx`，选择 **Release | x64**，生成解决方案。当前工具集为 Visual Studio 2026 的 v145、Windows SDK 10.0、C++20；无需 Qt 或 MFC。支持 Debug/Release 和 x64/Win32 配置，已验证 x64 Debug/Release。

核心文件：`gui.cpp`（窗口/选择器/线程/日志）、`pipeline.cpp`（完整流程及输出）、`gui_layout.h`（紧凑布局）、其余同名 cpp 为原算法副本。

## 测试

- `tests\build-core.cmd`：使用本机 Visual Studio 路径编译并执行读取、中文路径、预处理、跨文件隔离、紧凑布局、损坏数字检查。
- `tests\integration.py`：使用 Python 3 执行真正的生成入口；需要本机三份原始接收机 CSV。覆盖 14 个输出、中文路径、空/错误文件、输入覆盖冲突、文件被占用时回滚、原工程哈希。
- `tests\prepare-reference.py` 和 `tests\build-reference.cmd`：将原源码复制到 tests/work/reference-src，只替换副本中的输出目录，然后运行原流程；integration.py 对比 14 个输出 SHA-256。
- `tests\verification.md`：本次验收记录。

可选批处理入口：`RNGapp.exe --generate <输出目录> <CSV路径1> <CSV路径2> ...`。返回 0 表示成功，1 表示生成失败，2 表示参数不足；GUI 子系统不创建控制台。日常使用 GUI 可查看详细错误。

Release 程序使用 Visual C++ 运行库；另一台电脑若未安装运行库，需要安装官方对应 x64 Visual C++ Redistributable。
