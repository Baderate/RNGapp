#include "head.h"

#include <cmath>

// 计算所有批次中有效点的共同北、东坐标范围，单位：米。
// 不修改输入轨迹；没有有效点时返回 false，四个输出值均为零。
bool CalculateCoordinateBounds(
    const std::vector<std::vector<RawGnssPoint>>& tracks,
    double& minNorth,
    double& maxNorth,
    double& minEast,
    double& maxEast)
{
    minNorth = 0.0;
    maxNorth = 0.0;
    minEast = 0.0;
    maxEast = 0.0;

    bool foundValidPoint = false;

    // 遍历全部批次，每批仍独立保存。
    for (const std::vector<RawGnssPoint>& track : tracks)
    {
        for (const RawGnssPoint& point : track)
        {
            if (!point.valid)
                continue;

            const double north = point.NEH[0];
            const double east = point.NEH[1];

            // 用第一个有效点初始化范围，避免零值干扰。
            if (!foundValidPoint)
            {
                minNorth = north;
                maxNorth = north;
                minEast = east;
                maxEast = east;
                foundValidPoint = true;
                continue;
            }

            // 更新所有批次共用的坐标范围。
            if (north < minNorth)
                minNorth = north;

            if (north > maxNorth)
                maxNorth = north;

            if (east < minEast)
                minEast = east;

            if (east > maxEast)
                maxEast = east;
        }
    }

    return foundValidPoint;
}

// 根据共同坐标范围和栅格边长计算行列数。
// 以 minNorth、minEast 为共同原点，包含最大坐标所在的格子。
// 参数无效时返回 false，行列数均为零。
bool CalculateGridSize(
    double minNorth, double maxNorth,
    double minEast, double maxEast,
    double cellSize,
    int& rowCount, int& colCount)
{
    rowCount = 0;
    colCount = 0;

    // 检查输入数值、坐标范围和栅格边长。
    if (!std::isfinite(minNorth) || !std::isfinite(maxNorth) ||
        !std::isfinite(minEast) || !std::isfinite(maxEast) ||
        !std::isfinite(cellSize) || cellSize <= 0.0 ||
        maxNorth < minNorth || maxEast < minEast)
    {
        return false;
    }

    // 最大行列号加一，得到需要的行列总数。
    rowCount = static_cast<int>(
        std::floor((maxNorth - minNorth) / cellSize)) + 1;

    colCount = static_cast<int>(
        std::floor((maxEast - minEast) / cellSize)) + 1;

    return true;
}

// 将北、东坐标转换为从 0 开始的栅格行列号。
// 转换成功时返回 true，失败时返回 false，行列号均为 -1。
bool PointToGridCell(
    double north, double east,
    double originNorth, double originEast,
    double cellSize,
    int rowCount, int colCount,
    int& row, int& col)
{
    row = -1;
    col = -1;

    if (!std::isfinite(cellSize) || cellSize <= 0.0)
        return false;

    const double gridRow = std::floor((north - originNorth) / cellSize);
    const double gridCol = std::floor((east - originEast) / cellSize);

    // 先确认行列号在栅格范围内，再转换成 int。
    if (!(gridRow >= 0.0 && gridRow < rowCount &&
        gridCol >= 0.0 && gridCol < colCount))
    {
        return false;
    }

    row = static_cast<int>(gridRow);
    col = static_cast<int>(gridCol);
    return true;
}

// 将所有批次的有效采样点累计到各格。
// 调用方分配 rowCount 行、每行 colCount 列的数组。
// 全部有效点成功落格时返回 true。返回 false 时，计数可能不完整。
bool CountSamplePoints(
    const std::vector<std::vector<RawGnssPoint>>& tracks,
    double originNorth, double originEast,
    double cellSize, int rowCount, int colCount,
    int** sampleCounts)
{
    if (sampleCounts == nullptr || rowCount <= 0 || colCount <= 0 ||
        !std::isfinite(cellSize) || cellSize <= 0.0)
    {
        return false;
    }

    // 每次重新统计前，把各格计数清零。
    for (int row = 0; row < rowCount; ++row)
    {
        for (int col = 0; col < colCount; ++col)
            sampleCounts[row][col] = 0;
    }

    for (const std::vector<RawGnssPoint>& track : tracks)
    {
        for (const RawGnssPoint& point : track)
        {
            if (!point.valid)
                continue;

            int row = 0;
            int col = 0;

            // 有效点应落在共同栅格内。转换失败时报告统计失败。
            if (!PointToGridCell(
                point.NEH[0], point.NEH[1],
                originNorth, originEast,
                cellSize, rowCount, colCount,
                row, col))
            {
                return false;
            }

            ++sampleCounts[row][col];
        }
    }

    return true;
}

// 将一条线段经过的格子标记为 1。
// roadCoverage 由调用方分配并在处理第一条线段前清零。
// 任一端点无法落格时返回 false。
static bool RasterizeLine(
    const RawGnssPoint& startPoint,
    const RawGnssPoint& endPoint,
    double originNorth, double originEast,
    double cellSize, int rowCount, int colCount,
    int** roadCoverage)
{
    int row = 0;
    int col = 0;
    int endRow = 0;
    int endCol = 0;

    if (roadCoverage == nullptr ||
        !PointToGridCell(
            startPoint.NEH[0], startPoint.NEH[1],
            originNorth, originEast,
            cellSize, rowCount, colCount, row, col) ||
        !PointToGridCell(
            endPoint.NEH[0], endPoint.NEH[1],
            originNorth, originEast,
            cellSize, rowCount, colCount, endRow, endCol))
    {
        return false;
    }

    // 把端点坐标换算成以格长为单位的坐标，保留格内小数位置。
    const double startRow = (startPoint.NEH[0] - originNorth) / cellSize;
    const double startCol = (startPoint.NEH[1] - originEast) / cellSize;
    const double deltaRow =
        (endPoint.NEH[0] - originNorth) / cellSize - startRow;
    const double deltaCol =
        (endPoint.NEH[1] - originEast) / cellSize - startCol;

    const int rowStep = endRow > row ? 1 : -1;
    const int colStep = endCol > col ? 1 : -1;

    roadCoverage[row][col] = 1;

    while (row != endRow || col != endCol)
    {
        // 一个方向已经到达终点所在行或列时，只沿另一个方向走。
        if (row == endRow)
        {
            col += colStep;
        }
        else if (col == endCol)
        {
            row += rowStep;
        }
        else
        {
            // 比较线段先穿过哪条格边。t 表示从起点到格边占整条线段的比例。
            const double nextRowBoundary = rowStep > 0 ? row + 1 : row;
            const double nextColBoundary = colStep > 0 ? col + 1 : col;

            const double rowT = (nextRowBoundary - startRow) / deltaRow;
            const double colT = (nextColBoundary - startCol) / deltaCol;

            // 两个比例相等时穿过格角，直接进入对角格。
            if (rowT <= colT)
                row += rowStep;

            if (colT <= rowT)
                col += colStep;
        }

        roadCoverage[row][col] = 1;
    }

    return true;
}

// 将所有批次的形状轨迹写入道路覆盖栅格。
// 覆盖数组由调用方分配并清零；失败时可能已有部分格子被标记。
bool RasterizeTrackSegments(
    const std::vector<std::vector<std::vector<RawGnssPoint>>>& shapeSegments,
    double originNorth, double originEast,
    double cellSize, int rowCount, int colCount,
    int** roadCoverage)
{
    if (roadCoverage == nullptr ||
        rowCount <= 0 || colCount <= 0 ||
        !std::isfinite(cellSize) || cellSize <= 0.0)
    {
        return false;
    }

    for (const std::vector<std::vector<RawGnssPoint>>& batch : shapeSegments)
    {
        for (const std::vector<RawGnssPoint>& segment : batch)
        {
            if (segment.empty())
                continue;

            // 单点段没有线段，直接标记该点所在格。
            if (segment.size() == 1)
            {
                int row = 0;
                int col = 0;

                if (!PointToGridCell(
                    segment[0].NEH[0], segment[0].NEH[1],
                    originNorth, originEast,
                    cellSize, rowCount, colCount,
                    row, col))
                {
                    return false;
                }

                roadCoverage[row][col] = 1;
                continue;
            }

            // 只连接当前段内相邻的形状点。
            for (int i = 0; i < static_cast<int>(segment.size()) - 1; ++i)
            {
                if (!RasterizeLine(
                    segment[i], segment[i + 1],
                    originNorth, originEast,
                    cellSize, rowCount, colCount,
                    roadCoverage))
                {
                    return false;
                }
            }
        }
    }

    return true;
}

// 生成所有采集批次共用的栅格。
// tracks 保存各批次原始采样点；shapeSegments 保存对应批次的分段形状点。
// sampleCounts 记录每格实际采到的有效点数；roadCoverage 标记每格是否被轨迹经过。
// 调用前两个数组指针都应为 nullptr；成功后由调用方逐行释放数组。
// 失败时返回 false，并释放本次已经分配的内存。
bool GenerateCommonGrid(
    const std::vector<std::vector<RawGnssPoint>>& tracks,
    const std::vector<std::vector<std::vector<RawGnssPoint>>>& shapeSegments,
    double cellSize,
    double& originNorth, double& originEast,
    int& rowCount, int& colCount,
    int**& sampleCounts, int**& roadCoverage)
{
    if (sampleCounts != nullptr || roadCoverage != nullptr)
    {
        std::cout << "GenerateCommonGrid failed: output arrays must be nullptr.\n";
        return false;
    }

    originNorth = 0.0;
    originEast = 0.0;
    rowCount = 0;
    colCount = 0;

    if (tracks.size() != shapeSegments.size())
    {
        std::cout << "GenerateCommonGrid failed: batch counts do not match.\n";
        return false;
    }

    double minNorth = 0.0;
    double maxNorth = 0.0;
    double minEast = 0.0;
    double maxEast = 0.0;

    if (!CalculateCoordinateBounds(
        tracks, minNorth, maxNorth, minEast, maxEast))
    {
        std::cout << "CalculateCoordinateBounds failed.\n";
        return false;
    }

    int rows = 0;
    int cols = 0;

    if (!CalculateGridSize(
        minNorth, maxNorth, minEast, maxEast,
        cellSize, rows, cols))
    {
        std::cout << "CalculateGridSize failed.\n";
        return false;
    }

    int** counts = nullptr;
    int** coverage = nullptr;
    bool allocated = true;

    try
    {
        // 先将行指针清零，便于分配失败时安全清理。
        counts = new int* [rows] {};
        coverage = new int* [rows] {};

        for (int row = 0; row < rows; ++row)
        {
            counts[row] = new int[cols];
            coverage[row] = new int[cols] {};
        }
    }
    catch (...)
    {
        allocated = false;
        std::cout << "GenerateCommonGrid failed: memory allocation failed.\n";
    }

    bool succeeded = allocated;

    if (succeeded)
    {
        if (!CountSamplePoints(
            tracks, minNorth, minEast, cellSize, rows, cols, counts))
        {
            std::cout << "CountSamplePoints failed.\n";
            succeeded = false;
        }
    }

    if (succeeded)
    {
        if (!RasterizeTrackSegments(
            shapeSegments, minNorth, minEast,
            cellSize, rows, cols, coverage))
        {
            std::cout << "RasterizeTrackSegments failed.\n";
            succeeded = false;
        }
    }

    if (!succeeded)
    {
        // 释放已分配的行和行指针数组。
        for (int row = 0; row < rows; ++row)
        {
            if (counts != nullptr)
                delete[] counts[row];

            if (coverage != nullptr)
                delete[] coverage[row];
        }

        delete[] counts;
        delete[] coverage;
        return false;
    }

    originNorth = minNorth;
    originEast = minEast;
    rowCount = rows;
    colCount = cols;
    sampleCounts = counts;
    roadCoverage = coverage;

    return true;
}