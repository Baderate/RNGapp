#include "head.h"

#include <algorithm>
#include <cmath>
#include <limits>

// 计算北、东平面中的点到有限线段的最短距离，单位：米。
// 端点投影超出线段时使用最近端点；输入应为有限坐标，函数不修改输入。
static double PointToSegmentDistance(
    double north, double east,
    double startNorth, double startEast,
    double endNorth, double endEast)
{
    const double deltaNorth = endNorth - startNorth;
    const double deltaEast = endEast - startEast;
    const double pointNorth = north - startNorth;
    const double pointEast = east - startEast;
    const double lengthSquared =
        deltaNorth * deltaNorth + deltaEast * deltaEast;

    double fraction = 0.0;
    if (lengthSquared > 0.0)
    {
        fraction = (pointNorth * deltaNorth + pointEast * deltaEast) /
            lengthSquared;
        fraction = std::max(0.0, std::min(1.0, fraction));
    }

    return std::hypot(
        pointNorth - fraction * deltaNorth,
        pointEast - fraction * deltaEast);
}

// 对已排序距离按线性插值计算分位数，probability 范围为 [0, 1]。
// 样本不得为空；不修改输入，也不分配内存。
static double CalculateQuantile(
    const std::vector<double>& sortedDistances,
    double probability)
{
    const double position = probability *
        static_cast<double>(sortedDistances.size() - 1);
    const size_t lowerIndex = static_cast<size_t>(std::floor(position));
    const size_t upperIndex = static_cast<size_t>(std::ceil(position));
    const double fraction = position - lowerIndex;
    return sortedDistances[lowerIndex] * (1.0 - fraction) +
        sortedDistances[upperIndex] * fraction;
}

// 计算各批预处理形状点到所有未简化网络边的最近距离。
// 每批汇总中位数、线性插值 P95 和最大值；空批次保留空统计项。
// 输入轨迹和边只读；输出容器调用前必须为空，失败时保持为空。
// 最近距离针对边的每段折线线段计算，不是到折线顶点的距离。
// 成功返回 true；输入无效或内存分配失败返回 false。
// 局部结果由 vector 自动管理内存。
bool ValidateTrackFit(
    const std::vector<std::vector<std::vector<RawGnssPoint>>>& shapeSegments,
    const std::vector<TopologyEdge>& originalEdges,
    std::vector<TrackFitPoint>& pointResults,
    std::vector<TrackFitSummary>& batchSummaries)
{
    if (!pointResults.empty() || !batchSummaries.empty() ||
        originalEdges.empty())
    {
        std::cout << "ValidateTrackFit failed: invalid input or nonempty output.\n";
        return false;
    }

    try
    {
        for (const TopologyEdge& edge : originalEdges)
        {
            if (edge.northCoordinates.size() < 2 ||
                edge.eastCoordinates.size() != edge.northCoordinates.size())
            {
                std::cout << "ValidateTrackFit failed: invalid edge geometry.\n";
                return false;
            }

            for (int i = 0; i < static_cast<int>(edge.northCoordinates.size()); ++i)
            {
                if (!std::isfinite(edge.northCoordinates[i]) ||
                    !std::isfinite(edge.eastCoordinates[i]))
                {
                    std::cout << "ValidateTrackFit failed: nonfinite edge coordinate.\n";
                    return false;
                }
            }
        }

        std::vector<TrackFitPoint> localPointResults;
        std::vector<TrackFitSummary> localBatchSummaries;
        localBatchSummaries.reserve(shapeSegments.size());

        for (int batchIndex = 0;
            batchIndex < static_cast<int>(shapeSegments.size());
            ++batchIndex)
        {
            TrackFitSummary summary;
            summary.batchIndex = batchIndex;
            std::vector<double> batchDistances;

            for (int segmentIndex = 0;
                segmentIndex < static_cast<int>(shapeSegments[batchIndex].size());
                ++segmentIndex)
            {
                const std::vector<RawGnssPoint>& segment =
                    shapeSegments[batchIndex][segmentIndex];

                for (int pointIndex = 0;
                    pointIndex < static_cast<int>(segment.size());
                    ++pointIndex)
                {
                    const RawGnssPoint& point = segment[pointIndex];
                    const double north = point.NEH[0];
                    const double east = point.NEH[1];
                    if (!std::isfinite(north) || !std::isfinite(east))
                    {
                        std::cout << "ValidateTrackFit failed: nonfinite track coordinate.\n";
                        return false;
                    }

                    double nearestDistance =
                        std::numeric_limits<double>::infinity();
                    int nearestEdgeId = -1;

                    for (int edgeId = 0;
                        edgeId < static_cast<int>(originalEdges.size());
                        ++edgeId)
                    {
                        const TopologyEdge& edge = originalEdges[edgeId];
                        for (int i = 1;
                            i < static_cast<int>(edge.northCoordinates.size());
                            ++i)
                        {
                            const double distance = PointToSegmentDistance(
                                north, east,
                                edge.northCoordinates[i - 1],
                                edge.eastCoordinates[i - 1],
                                edge.northCoordinates[i],
                                edge.eastCoordinates[i]);

                            if (distance < nearestDistance)
                            {
                                nearestDistance = distance;
                                nearestEdgeId = edgeId;
                            }
                        }
                    }

                    if (nearestEdgeId < 0 || !std::isfinite(nearestDistance))
                    {
                        std::cout << "ValidateTrackFit failed: no nearest edge found.\n";
                        return false;
                    }

                    TrackFitPoint result;
                    result.batchIndex = batchIndex;
                    result.segmentIndex = segmentIndex;
                    result.shapePointIndex = pointIndex;
                    result.sourceLine = point.sourceLine;
                    result.nearestEdgeId = nearestEdgeId;
                    result.distance = nearestDistance;
                    localPointResults.push_back(result);
                    batchDistances.push_back(nearestDistance);
                }
            }

            summary.pointCount = static_cast<int>(batchDistances.size());
            summary.hasPoints = !batchDistances.empty();
            if (summary.hasPoints)
            {
                std::sort(batchDistances.begin(), batchDistances.end());
                summary.medianDistance = CalculateQuantile(batchDistances, 0.5);
                summary.p95Distance = CalculateQuantile(batchDistances, 0.95);
                summary.maxDistance = batchDistances.back();
            }
            localBatchSummaries.push_back(summary);
        }

        pointResults.swap(localPointResults);
        batchSummaries.swap(localBatchSummaries);
    }
    catch (...)
    {
        std::cout << "ValidateTrackFit failed: processing error.\n";
        return false;
    }

    return true;
}
