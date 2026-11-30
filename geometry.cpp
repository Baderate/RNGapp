#include "head.h"
#include <cmath>
#include <algorithm>

// 计算原边第 p 个点到 a、b 两点构成的有限线段的距离，单位：米。
// 输入点序号须有效；不修改输入，不分配内存。
static double DistanceToChord(const TopologyEdge& edge, int p, int a, int b)
{
    const double dn = edge.northCoordinates[b] - edge.northCoordinates[a];
    const double de = edge.eastCoordinates[b] - edge.eastCoordinates[a];
    const double pn = edge.northCoordinates[p] - edge.northCoordinates[a];
    const double pe = edge.eastCoordinates[p] - edge.eastCoordinates[a];
    const double lengthSquared = dn * dn + de * de;
    double t = lengthSquared > 0.0 ? (pn * dn + pe * de) / lengthSquared : 0.0;
    t = std::max(0.0, std::min(1.0, t));
    return std::hypot(pn - t * dn, pe - t * de);
}

// 检查两条有限线段是否接触，包括端点、共线重叠和交叉。
// 点序号须有效，坐标单位为米；输入不修改，不分配内存。
static bool SegmentsTouch(const TopologyEdge& a, int a0, int a1,
    const TopologyEdge& b, int b0, int b1)
{
    const double eps = 1e-9;
    const double ax = a.eastCoordinates[a0], ay = a.northCoordinates[a0];
    const double bx = a.eastCoordinates[a1], by = a.northCoordinates[a1];
    const double cx = b.eastCoordinates[b0], cy = b.northCoordinates[b0];
    const double dx = b.eastCoordinates[b1], dy = b.northCoordinates[b1];
    if (std::max(ax, bx) + eps < std::min(cx, dx) ||
        std::max(cx, dx) + eps < std::min(ax, bx) ||
        std::max(ay, by) + eps < std::min(cy, dy) ||
        std::max(cy, dy) + eps < std::min(ay, by))
        return false;
    const double u = (bx-ax)*(cy-ay) - (by-ay)*(cx-ax);
    const double v = (bx-ax)*(dy-ay) - (by-ay)*(dx-ax);
    const double w = (dx-cx)*(ay-cy) - (dy-cy)*(ax-cx);
    const double z = (dx-cx)*(by-cy) - (dy-cy)*(bx-cx);
    return !((u > eps && v > eps) || (u < -eps && v < -eps) ||
        (w > eps && z > eps) || (w < -eps && z < -eps));
}

// 接触只发生在同一拓扑节点的真实边端点时允许，沿同方向重叠不允许。
// 用于已经确认接触的两段；输入不修改，不分配内存。
static bool IsSharedNodeContact(const TopologyEdge& a, int a0, int a1,
    const TopologyEdge& b, int b0, int b1)
{
    const int ap[2] = {a0,a1}, bp[2] = {b0,b1};
    for (int i = 0; i < 2; ++i)
    {
        const int ai = ap[i];
        const int an = ai == 0 ? a.startNodeId :
            ai == static_cast<int>(a.northCoordinates.size())-1 ? a.endNodeId : -1;
        if (an < 0) continue;
        for (int j = 0; j < 2; ++j)
        {
            const int bi = bp[j];
            const int bn = bi == 0 ? b.startNodeId :
                bi == static_cast<int>(b.northCoordinates.size())-1 ? b.endNodeId : -1;
            if (an != bn || std::hypot(a.northCoordinates[ai]-b.northCoordinates[bi],
                a.eastCoordinates[ai]-b.eastCoordinates[bi]) > 1e-9) continue;
            const double ax = a.eastCoordinates[ap[1-i]]-a.eastCoordinates[ai];
            const double ay = a.northCoordinates[ap[1-i]]-a.northCoordinates[ai];
            const double bx = b.eastCoordinates[bp[1-j]]-b.eastCoordinates[bi];
            const double by = b.northCoordinates[bp[1-j]]-b.northCoordinates[bi];
            return !(std::abs(ax*by-ay*bx) <= 1e-9 && ax*bx+ay*by > 0.0);
        }
    }
    return false;
}

// 计算保留点折线长度及原始各点到其对应简化段的最大距离。
// pointIndices 须严格递增并包含首尾；不修改原边，不分配内存。
static void MeasureSimplifiedEdge(const TopologyEdge& edge, SimplifiedEdge& result)
{
    result.length = 0.0;
    result.maxDeviation = 0.0;
    for (int i = 1; i < static_cast<int>(result.pointIndices.size()); ++i)
    {
        const int a = result.pointIndices[i-1], b = result.pointIndices[i];
        result.length += std::hypot(edge.northCoordinates[b]-edge.northCoordinates[a],
            edge.eastCoordinates[b]-edge.eastCoordinates[a]);
        for (int p = a+1; p < b; ++p)
            result.maxDeviation = std::max(result.maxDeviation, DistanceToChord(edge,p,a,b));
    }
}

// 按米制容差对每条开放边做 DP 简化，节点编号、原格路径和坐标不修改。
// 输出仅保存保留点序号及简化指标，调用前须为空；容差为零时完整保留。
// 闭环保留原样；候选有自身接触或与当前其他边产生非节点接触时退回原线。
// 依边编号顺序检查，后续候选会检查已经接受的简化边，防止组合产生新交叉。
// 成功返回 true；输入无效或分配失败返回 false，输出不修改。
// 工作容器由 vector 自动管理内存。
bool SimplifyTopologyEdges(const std::vector<TopologyEdge>& edges,
    double tolerance, std::vector<SimplifiedEdge>& simplifiedEdges)
{
    if (!simplifiedEdges.empty() || !std::isfinite(tolerance) || tolerance < 0.0)
        return false;
    try
    {
        std::vector<SimplifiedEdge> results(edges.size());
        for (int id = 0; id < static_cast<int>(edges.size()); ++id)
        {
            const TopologyEdge& edge = edges[id];
            if (edge.northCoordinates.size() < 2 ||
                edge.eastCoordinates.size() != edge.northCoordinates.size() ||
                edge.cellIndices.size() != edge.northCoordinates.size() ||
                edge.startNodeId < 0 || edge.endNodeId < 0)
                return false;
            for (int i = 0; i < static_cast<int>(edge.northCoordinates.size()); ++i)
            {
                if (!std::isfinite(edge.northCoordinates[i]) ||
                    !std::isfinite(edge.eastCoordinates[i])) return false;
                results[id].pointIndices.push_back(i);
            }
            results[id].status = "unchanged";
        }

        for (int id = 0; id < static_cast<int>(edges.size()); ++id)
        {
            const TopologyEdge& edge = edges[id];
            const int count = static_cast<int>(edge.northCoordinates.size());
            if (edge.startNodeId == edge.endNodeId ||
                std::hypot(edge.northCoordinates.front()-edge.northCoordinates.back(),
                    edge.eastCoordinates.front()-edge.eastCoordinates.back()) <= 1e-9)
            {
                results[id].status = "kept_closed_loop";
                continue;
            }
            if (tolerance == 0.0 || count == 2) continue;

            std::vector<unsigned char> keep(count,0);
            keep[0] = keep[count-1] = 1;
            std::vector<std::pair<int,int>> pending = {{0,count-1}};
            while (!pending.empty())
            {
                const auto segment = pending.back(); pending.pop_back();
                double largest = tolerance; int split = -1;
                for (int p = segment.first+1; p < segment.second; ++p)
                {
                    const double distance = DistanceToChord(edge,p,segment.first,segment.second);
                    if (distance > largest) {largest = distance; split = p;}
                }
                if (split >= 0)
                {
                    keep[split] = 1;
                    pending.push_back({segment.first,split});
                    pending.push_back({split,segment.second});
                }
            }
            SimplifiedEdge candidate;
            for (int i = 0; i < count; ++i)
                if (keep[i]) candidate.pointIndices.push_back(i);
            if (candidate.pointIndices.size() == results[id].pointIndices.size()) continue;

            bool safe = true;
            const auto& points = candidate.pointIndices;
            // 非相邻段相交或接触时不接受候选。
            for (int i = 1; safe && i < static_cast<int>(points.size()); ++i)
                for (int j = i+2; safe && j < static_cast<int>(points.size()); ++j)
                    if (SegmentsTouch(edge,points[i-1],points[i],edge,points[j-1],points[j])) safe = false;
            for (int other = 0; safe && other < static_cast<int>(edges.size()); ++other)
            {
                if (other == id) continue;
                const auto& otherPoints = results[other].pointIndices;
                for (int i = 1; safe && i < static_cast<int>(points.size()); ++i)
                {
                    for (int j = 1; safe && j < static_cast<int>(otherPoints.size()); ++j)
                    {
                        const int a = points[i-1], b = points[i];
                        const int c = otherPoints[j-1], d = otherPoints[j];
                        if (SegmentsTouch(edge,a,b,edges[other],c,d) &&
                            !IsSharedNodeContact(edge,a,b,edges[other],c,d)) safe = false;
                    }
                }
            }
            if (safe)
            {
                candidate.status = "simplified";
                results[id] = candidate;
            }
            else results[id].status = "kept_intersection_risk";
        }
        for (int id = 0; id < static_cast<int>(edges.size()); ++id)
        {
            MeasureSimplifiedEdge(edges[id], results[id]);
            if (!std::isfinite(results[id].length) ||
                results[id].maxDeviation > tolerance+1e-9) return false;
        }
        simplifiedEdges.swap(results);
    }
    catch (...) {std::cout << "SimplifyTopologyEdges failed: processing error.\n";return false;}
    return true;
}
