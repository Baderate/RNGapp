#pragma once
// 此头文件用于声明函数

#include <vector>

#include "structs.h"

std::vector<RawGnssPoint> ReadCSVFile(const std::string& filePath);

std::vector<std::vector<RawGnssPoint>> PreprocessTrack(std::vector<RawGnssPoint>& points);

bool GenerateCommonGrid(
    const std::vector<std::vector<RawGnssPoint>>& tracks,
    const std::vector<std::vector<std::vector<RawGnssPoint>>>& shapeSegments,
    double cellSize,
    double& originNorth, double& originEast,
    int& rowCount, int& colCount,
    int**& sampleCounts, int**& roadCoverage);

// 将道路覆盖栅格保存为 BMP 图片，北向朝上、东向朝右。
bool SaveCoverageImage(
    int** roadCoverage,
    int rowCount, int colCount,
    const std::string& filePath);

bool SaveTopologySvg(
    const int* const* nodeIds,
    int rowCount, int colCount,
    int nodeCount,
    const std::vector<TopologyEdge>& edges,
    const std::string& filePath);

// 对覆盖栅格进行闭运算，输出指针调用前必须为 nullptr。
// 成功后由调用方释放结果数组，原始覆盖栅格不修改。
bool CloseRoadCoverage(
    const int* const* roadCoverage,
    int rowCount, int colCount,
    int**& closedCoverage);

bool GenerateSkeleton(
    const int* const* closedCoverage,
    int rowCount, int colCount,
    int**& skeleton);

// 从单格宽骨架提取候选拓扑并输出节点、边统计。
// 不修改输入骨架；输出容器须为空，成功后返回节点编号栅格和边路径。
bool AnalyzeSkeletonTopology(
    const int* const* skeleton,
    int rowCount, int colCount,
    double cellSize,
    std::vector<std::vector<int>>& outputNodeIds,
    std::vector<TopologyEdge>& outputEdges);

// 恢复格心坐标；nodes 调用前须为空，成功后更新边坐标和长度。
// 失败时 nodes 和 edges 均不修改，不修改输入骨架或编号栅格。
bool RestoreTopologyCoordinates(
    const int* const* skeleton,
    const std::vector<std::vector<int>>& nodeIds,
    int rowCount, int colCount,
    double originNorth, double originEast, double cellSize,
    std::vector<TopologyNode>& nodes,
    std::vector<TopologyEdge>& edges);

// 将恢复坐标后的节点、边和边路径分别保存为三个 CSV。
// 失败返回 false，可能已生成部分文件；输入不修改。
bool SaveTopologyCsv(
    const std::vector<TopologyNode>& nodes,
    const std::vector<TopologyEdge>& edges,
    int colCount,
    const std::string& nodePath,
    const std::string& edgePath,
    const std::string& pathPointPath);

// 每条边按指定米制容差做 DP 简化；闭环及有交叉风险的边保留原样。
// simplifiedEdges 须为空；失败时不修改输出，也不修改输入边。
bool SimplifyTopologyEdges(
    const std::vector<TopologyEdge>& edges,
    double tolerance,
    std::vector<SimplifiedEdge>& simplifiedEdges);

// 保存简化边统计、路径 CSV 和前后对照 SVG，输入不修改。
// 失败返回 false，可能留下部分文件。
bool SaveSimplifiedTopology(
    const std::vector<TopologyNode>& nodes,
    const std::vector<TopologyEdge>& edges,
    const std::vector<SimplifiedEdge>& simplifiedEdges,
    double tolerance,
    const std::string& edgePath,
    const std::string& pointPath,
    const std::string& svgPath);

// 统计每批形状点到未简化边折线的最近距离；输出容器调用前须为空。
// 成功返回逐点最近边和每批分位数；失败时输出保持不变。
bool ValidateTrackFit(
    const std::vector<std::vector<std::vector<RawGnssPoint>>>& shapeSegments,
    const std::vector<TopologyEdge>& originalEdges,
    std::vector<TrackFitPoint>& pointResults,
    std::vector<TrackFitSummary>& batchSummaries);

// 保存逐形状点最近距离和每批汇总；坐标距离单位为米。
bool SaveTrackFitCsv(
    const std::vector<TrackFitPoint>& pointResults,
    const std::vector<TrackFitSummary>& batchSummaries,
    const std::string& pointPath,
    const std::string& summaryPath);

// 保存可供其他项目读取的完整路网 JSON，坐标为北、东米制平面坐标。
// 包含节点、边、完整边路径和长度；输入只读取。
bool SaveRoadNetworkJson(
    const std::vector<TopologyNode>& nodes,
    const std::vector<TopologyEdge>& edges,
    int colCount,
    const std::string& filePath);

// 将完整路网压平成单个 CSV，每行对应一条边上的一个路径点。
// 输入只读取，成功返回 true。
bool SaveRoadNetworkCsv(
    const std::vector<TopologyEdge>& edges,
    int colCount,
    const std::string& filePath);
