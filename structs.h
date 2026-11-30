#pragma once
#include <iostream>
#include <string>
#include <vector>

// 此头文件用于声明结构体，按首次在非main文件的cpp文件中出现的顺序排列



// readfile.cpp
//
struct RawGnssPoint
{
    // 接收机平面坐标，单位：米
    // [0] 北坐标 N，[1] 东坐标 E，[2] 高程 H
    double NEH[3]{};

    // WGS84 纬度、经度和大地高
    // [0] 纬度 B，单位：十进制度
    // [1] 经度 L，单位：十进制度
    // [2] 大地高 H，单位：米
    double BLH[3]{};

    // 定位精度因子，无量纲
    double pdop = 0.0;
    double hdop = 0.0;
    double vdop = 0.0;

    // 卫星数量
    int observedSatellites = 0; // 观测卫星数
    int usedSatellites = 0;     // 使用卫星数

    // 定位解状态，例如“固定”“浮动”
    std::string solutionStatus;

    // 接收机报告的误差指标，单位：米
    double rmsError = 0.0;
    double xError = 0.0;
    double yError = 0.0;
    double horizontalError = 0.0;
    double verticalError = 0.0;

    // 地面点坐标，单位和分量顺序与 NEH 相同
    // [0] 地面北坐标 N，[1] 地面东坐标 E，[2] 地面高程 H
    // 好像数值和NEH一样的，不知道有什么用
    double G_NEH[3]{};

    // UTC Unix 时间戳，单位：毫秒
    double startTimeMs = 0;
    double endTimeMs = 0;

    // 后续预处理是否保留该点
    // 读取时默认为 false，由后续质量检查决定是否设为 true
    bool valid = false;

    // 原始数据来源
    std::string sourceFile;
    int sourceLine = 0;
};


struct TopologyEdge
{
    int startNodeId;
    int endNodeId;

    // 按路径顺序保存骨架格的一维编号：row * colCount + col。
    std::vector<int> cellIndices;

    // 与 cellIndices 一一对应的格心北、东坐标，单位：米。
    std::vector<double> northCoordinates;
    std::vector<double> eastCoordinates;
    double length = 0.0;
};

struct TopologyNode
{
    int id = -1;
    std::string type;
    // 所属骨架格的格心平均坐标，仅表示节点代表位置。
    double north = 0.0;
    double east = 0.0;
    std::vector<int> cellIndices;
};

// 简化结果只保存原边中保留的点序号，不替换原始坐标或栅格路径。
struct SimplifiedEdge
{
    std::vector<int> pointIndices;
    double length = 0.0;
    double maxDeviation = 0.0;
    std::string status;
};

struct TrackFitPoint
{
    int batchIndex = 0;
    int segmentIndex = 0;
    int shapePointIndex = 0;
    int sourceLine = 0;
    int nearestEdgeId = -1;
    double distance = 0.0;
};

struct TrackFitSummary
{
    int batchIndex = 0;
    int pointCount = 0;
    bool hasPoints = false;
    double medianDistance = 0.0;
    double p95Distance = 0.0;
    double maxDistance = 0.0;
};
