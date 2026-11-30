#include "head.h"

#include <set>
#include <string>
#include <cmath>

// 获取指定骨架格的邻居，不修改输入骨架。
// skeleton 为二值骨架，尺寸为 rowCount × colCount。
// neighborRows、neighborCols 由调用方提供，各至少包含 8 个元素。
// 两个输出数组必须使用独立存储，且不能与输入骨架重叠。
// 返回邻居数量 0～8，只有输出数组前面对应数量的元素有效。
// 参数、局部行指针无效或当前格不是骨架时返回 -1，不修改输出。
// 正交方向直接连接；对角方向仅在两个中间正交格都为空时连接。
// 本函数不分配或释放内存。
static int GetSkeletonNeighbors(
    const int* const* skeleton,
    int rowCount, int colCount,
    int row, int col,
    int neighborRows[8],
    int neighborCols[8])
{
    if (skeleton == nullptr ||
        neighborRows == nullptr || neighborCols == nullptr ||
        neighborRows == neighborCols ||
        rowCount <= 0 || colCount <= 0 ||
        row < 0 || row >= rowCount ||
        col < 0 || col >= colCount)
    {
        return -1;
    }

    // 先检查本次可能读取的行，避免写入部分结果后才失败。
    for (int dr = -1; dr <= 1; ++dr)
    {
        const int nextRow = row + dr;

        if (nextRow < 0 || nextRow >= rowCount)
            continue;

        if (skeleton[nextRow] == nullptr)
            return -1;
    }

    if (skeleton[row][col] != 1)
        return -1;

    // 从北侧开始，按顺时针顺序检查八个方向。
    // 当前工程中，行号增大为北，列号增大为东。
    const int rowOffsets[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
    const int colOffsets[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };

    int neighborCount = 0;

    for (int i = 0; i < 8; ++i)
    {
        const int dr = rowOffsets[i];
        const int dc = colOffsets[i];
        const int nextRow = row + dr;
        const int nextCol = col + dc;

        if (nextRow < 0 || nextRow >= rowCount ||
            nextCol < 0 || nextCol >= colCount)
        {
            continue;
        }

        if (skeleton[nextRow][nextCol] != 1)
            continue;

        // 已有经过中间正交格的两步路径时，不再增加对角连接。
        // 对角目标在范围内时，两个中间格也必定在范围内。
        if (dr != 0 && dc != 0)
        {
            if (skeleton[row + dr][col] == 1 ||
                skeleton[row][col + dc] == 1)
            {
                continue;
            }
        }

        neighborRows[neighborCount] = nextRow;
        neighborCols[neighborCount] = nextCol;
        ++neighborCount;
    }

    return neighborCount;
}


// 统计每个骨架格按既定邻接规则连接的邻居数量。
// skeleton 为输入二值骨架，只读取，不修改。
// neighborCounts 为输出，尺寸同为 rowCount × colCount。
// 输出数组由调用方分配，必须与输入使用完全独立的存储空间。
// 背景格输出 -1，骨架格输出邻居数量 0～8，无需提前清零。
// 参数或二值内容无效时返回 false，不修改输出。
// 邻接辅助函数失败时返回 false，输出可能已部分写入。
// 成功返回 true；本函数不分配或释放内存。
static bool CountSkeletonNeighbors(
    const int* const* skeleton,
    int rowCount, int colCount,
    int** neighborCounts)
{
    if (skeleton == nullptr || neighborCounts == nullptr ||
        rowCount <= 0 || colCount <= 0 ||
        skeleton == neighborCounts)
    {
        return false;
    }

    // 写入前检查全部行指针和输入二值内容。
    for (int row = 0; row < rowCount; ++row)
    {
        if (skeleton[row] == nullptr ||
            neighborCounts[row] == nullptr)
        {
            return false;
        }

        for (int col = 0; col < colCount; ++col)
        {
            if (skeleton[row][col] != 0 &&
                skeleton[row][col] != 1)
            {
                return false;
            }
        }
    }

    for (int row = 0; row < rowCount; ++row)
    {
        for (int col = 0; col < colCount; ++col)
        {
            if (skeleton[row][col] == 0)
            {
                neighborCounts[row][col] = -1;
                continue;
            }

            int neighborRows[8];
            int neighborCols[8];

            // 统一使用已有邻接函数，不能直接数八邻域黑格。
            const int count = GetSkeletonNeighbors(
                skeleton, rowCount, colCount,
                row, col, neighborRows, neighborCols);

            if (count < 0)
            {
                std::cout << "GetSkeletonNeighbors failed.\n";
                return false;
            }

            neighborCounts[row][col] = count;
        }
    }

    return true;
}

// 按当前 floor 分格约定恢复节点及边的北、东坐标，单位：米。
// 输入骨架和节点编号只读取；nodes 须为空，edges 已包含提取的格路径。
// 行列数及其乘积应在现有 int 格编号范围内。
// 节点使用所属格心的平均位置，边首尾仍保留实际格心，不吸附到平均位置。
// 成功后返回节点并更新边坐标、长度；失败返回 false，输出均保持原样。
// 临时容器使用 vector 自动管理内存，不分配需要调用方释放的裸数组。
bool RestoreTopologyCoordinates(
    const int* const* skeleton,
    const std::vector<std::vector<int>>& nodeIds,
    int rowCount, int colCount,
    double originNorth, double originEast, double cellSize,
    std::vector<TopologyNode>& nodes,
    std::vector<TopologyEdge>& edges)
{
    if (skeleton == nullptr || !nodes.empty() ||
        rowCount <= 0 || colCount <= 0 ||
        nodeIds.size() != static_cast<size_t>(rowCount) ||
        !std::isfinite(originNorth) || !std::isfinite(originEast) ||
        !std::isfinite(cellSize) || cellSize <= 0.0)
    {
        std::cout << "RestoreTopologyCoordinates failed: invalid input.\n";
        return false;
    }

    try
    {
        const long long totalCells = static_cast<long long>(rowCount) * colCount;
        int maxNodeId = -1;
        for (int row = 0; row < rowCount; ++row)
        {
            if (skeleton[row] == nullptr ||
                nodeIds[row].size() != static_cast<size_t>(colCount))
                return false;

            for (int col = 0; col < colCount; ++col)
            {
                const int id = nodeIds[row][col];
                if ((skeleton[row][col] != 0 && skeleton[row][col] != 1) ||
                    id < -1 || id >= totalCells ||
                    (id >= 0 && skeleton[row][col] != 1))
                    return false;
                if (id > maxNodeId)
                    maxNodeId = id;
            }
        }

        std::vector<TopologyNode> restoredNodes(maxNodeId + 1);
        std::vector<TopologyEdge> restoredEdges = edges;

        for (int row = 0; row < rowCount; ++row)
        {
            for (int col = 0; col < colCount; ++col)
            {
                if (skeleton[row][col] != 1)
                    continue;

                int neighborRows[8];
                int neighborCols[8];
                const int count = GetSkeletonNeighbors(
                    skeleton, rowCount, colCount, row, col,
                    neighborRows, neighborCols);
                if (count < 0)
                    return false;

                const int id = nodeIds[row][col];
                if (id == -1)
                {
                    if (count != 2)
                        return false;
                    continue;
                }

                TopologyNode& node = restoredNodes[id];
                const std::string type = count == 0 ? "isolated" :
                    count == 1 ? "endpoint" :
                    count == 2 ? "loop_anchor" : "junction_candidate";
                if (!node.cellIndices.empty() && node.type != type)
                    return false;
                node.id = id;
                node.type = type;
                node.cellIndices.push_back(row * colCount + col);

                // 先累计格内相对坐标，最后加原点，避免反复累加大坐标。
                node.north += (row + 0.5) * cellSize;
                node.east += (col + 0.5) * cellSize;
            }
        }

        for (TopologyNode& node : restoredNodes)
        {
            if (node.cellIndices.empty())
                return false;
            node.north = originNorth + node.north / node.cellIndices.size();
            node.east = originEast + node.east / node.cellIndices.size();
            if (!std::isfinite(node.north) || !std::isfinite(node.east))
                return false;
        }

        for (TopologyEdge& edge : restoredEdges)
        {
            if (edge.startNodeId < 0 || edge.endNodeId < 0 ||
                static_cast<size_t>(edge.startNodeId) >= restoredNodes.size() ||
                static_cast<size_t>(edge.endNodeId) >= restoredNodes.size() ||
                edge.cellIndices.size() < 2)
                return false;

            edge.northCoordinates.clear();
            edge.eastCoordinates.clear();
            edge.length = 0.0;
            for (int i = 0; i < static_cast<int>(edge.cellIndices.size()); ++i)
            {
                const int index = edge.cellIndices[i];
                if (index < 0 || index >= totalCells)
                    return false;
                const int row = index / colCount;
                const int col = index % colCount;
                if (skeleton[row][col] != 1)
                    return false;

                // 首尾必须属于对应节点，内部只经过普通路径格。
                const int expectedId = i == 0 ? edge.startNodeId :
                    i == static_cast<int>(edge.cellIndices.size()) - 1 ?
                    edge.endNodeId : -1;
                if (nodeIds[row][col] != expectedId)
                    return false;

                const double north = originNorth + (row + 0.5) * cellSize;
                const double east = originEast + (col + 0.5) * cellSize;
                if (!std::isfinite(north) || !std::isfinite(east))
                    return false;
                edge.northCoordinates.push_back(north);
                edge.eastCoordinates.push_back(east);

                if (i > 0)
                {
                    const int previous = edge.cellIndices[i - 1];
                    int neighborRows[8];
                    int neighborCols[8];
                    const int count = GetSkeletonNeighbors(
                        skeleton, rowCount, colCount,
                        previous / colCount, previous % colCount,
                        neighborRows, neighborCols);
                    bool connected = false;
                    for (int j = 0; j < count; ++j)
                    {
                        if (neighborRows[j] == row && neighborCols[j] == col)
                            connected = true;
                    }
                    if (!connected)
                        return false;
                    edge.length += std::hypot(
                        north - edge.northCoordinates[i - 1],
                        east - edge.eastCoordinates[i - 1]);
                }
            }
            if (!std::isfinite(edge.length) || edge.length <= 0.0)
                return false;
        }

        nodes.swap(restoredNodes);
        edges.swap(restoredEdges);
    }
    catch (...)
    {
        std::cout << "RestoreTopologyCoordinates failed: processing error.\n";
        return false;
    }
    return true;
}

// 将相互连接的分叉候选格分组。
// neighborCounts 中，值 >= 3 的格为分叉候选格，-1 表示背景，0～2 表示非分叉格。
// branchGroupIds 为输出数组，尺寸为 rowCount × colCount。
// 背景格和非分叉格输出 -1；同一分叉区域使用同一个从 0 开始的编号。
// groupCount 返回分叉区域数量，调用前应为 0。
// 输入只读取，输出由调用方分配；本函数不分配或释放内存。
// 失败返回 false，输出可能已部分写入。
static bool GroupBranchCandidates(
    const int* const* skeleton,
    const int* const* neighborCounts,
    int rowCount, int colCount,
    int** branchGroupIds,
    int& groupCount)
{
    groupCount = 0;

    if (skeleton == nullptr ||
        neighborCounts == nullptr ||
        branchGroupIds == nullptr ||
        rowCount <= 0 || colCount <= 0)
    {
        return false;
    }

    // 检查全部行指针，并初始化分组数组。
    for (int row = 0; row < rowCount; ++row)
    {
        if (skeleton[row] == nullptr ||
            neighborCounts[row] == nullptr ||
            branchGroupIds[row] == nullptr)
        {
            return false;
        }

        for (int col = 0; col < colCount; ++col)
            branchGroupIds[row][col] = -1;
    }

    for (int row = 0; row < rowCount; ++row)
    {
        for (int col = 0; col < colCount; ++col)
        {
            // 只从尚未分组的分叉候选格开始搜索。
            if (skeleton[row][col] != 1 ||
                neighborCounts[row][col] < 3 ||
                branchGroupIds[row][col] != -1)
            {
                continue;
            }

            const int currentGroup = groupCount;
            ++groupCount;

            // 用一维编号保存待搜索的行列位置。
            std::vector<int> pending;
            pending.push_back(row * colCount + col);
            branchGroupIds[row][col] = currentGroup;

            for (int index = 0;
                index < static_cast<int>(pending.size());
                ++index)
            {
                const int current = pending[index];
                const int currentRow = current / colCount;
                const int currentCol = current % colCount;

                int neighborRows[8];
                int neighborCols[8];

                const int neighborCount = GetSkeletonNeighbors(
                    skeleton, rowCount, colCount,
                    currentRow, currentCol,
                    neighborRows, neighborCols);

                if (neighborCount < 0)
                {
                    std::cout << "GetSkeletonNeighbors failed.\n";
                    return false;
                }

                // 只沿分叉候选格继续扩展，不跨过普通二度路径格。
                for (int i = 0; i < neighborCount; ++i)
                {
                    const int nextRow = neighborRows[i];
                    const int nextCol = neighborCols[i];

                    if (neighborCounts[nextRow][nextCol] < 3 ||
                        branchGroupIds[nextRow][nextCol] != -1)
                    {
                        continue;
                    }

                    branchGroupIds[nextRow][nextCol] = currentGroup;
                    pending.push_back(nextRow * colCount + nextCol);
                }
            }
        }
    }

    return true;
}

// 在分叉区域编号的基础上，为端点和孤立点添加节点编号。
// neighborCounts 为已计算的邻居数量数组，只读取。
// nodeIds 使用上一阶段的 branchGroupIds 数组：
// 分叉格已有编号，其余格应为 -1；本函数直接更新该数组。
// branchGroupCount 为已有分叉区域数量，其编号为 0～branchGroupCount-1。
// nodeCount 返回添加端点、孤立点后的节点总数。
// 两个数组尺寸均为 rowCount × colCount，必须使用独立存储。
// 参数或输入内容无效时返回 false，nodeCount 为 0，数组不修改。
// 成功返回 true；本函数不分配或释放内存，不处理纯闭环锚点。
static bool AddEndpointNodes(
    const int* const* neighborCounts,
    int rowCount, int colCount,
    int branchGroupCount,
    int** nodeIds,
    int& nodeCount)
{
    nodeCount = 0;

    if (neighborCounts == nullptr || nodeIds == nullptr ||
        neighborCounts == nodeIds ||
        rowCount <= 0 || colCount <= 0 ||
        branchGroupCount < 0)
    {
        return false;
    }

    // 写入前检查全部行指针和上一阶段的编号结果。
    for (int row = 0; row < rowCount; ++row)
    {
        if (neighborCounts[row] == nullptr ||
            nodeIds[row] == nullptr)
        {
            return false;
        }

        for (int col = 0; col < colCount; ++col)
        {
            const int count = neighborCounts[row][col];
            const int id = nodeIds[row][col];

            if (count < -1 || count > 8)
                return false;

            if (count >= 3)
            {
                // 分叉候选格应已获得有效的区域编号。
                if (id < 0 || id >= branchGroupCount)
                    return false;
            }
            else
            {
                // 背景、普通路径、端点和孤立点目前应尚未编号。
                if (id != -1)
                    return false;
            }
        }
    }

    nodeCount = branchGroupCount;

    for (int row = 0; row < rowCount; ++row)
    {
        for (int col = 0; col < colCount; ++col)
        {
            const int count = neighborCounts[row][col];

            // 每个端点或孤立点单独建立一个节点。
            if (count == 0 || count == 1)
            {
                nodeIds[row][col] = nodeCount;
                ++nodeCount;
            }
        }
    }

    return true;
}

// 为纯闭环连通分量添加一个锚点节点。
// skeleton、neighborCounts 为输入，只读取。
// nodeIds 为前面已完成分叉、端点、孤立点编号的数组，本函数直接更新。
// 三个数组尺寸均为 rowCount × colCount，存储空间必须相互独立。
// nodeCount 输入已有节点数量，成功时更新为包含闭环锚点的节点总数。
// 纯闭环要求整个连通分量中每格邻居数均为 2，且尚未包含节点。
// 每个纯闭环选择行号最小、同行中列号最小的格作为锚点。
// 成功返回 true；失败返回 false，可能已添加部分锚点并更新 nodeCount。
// 内部使用 vector 保存访问标记和搜索队列，函数退出时自动释放。
// 输入骨架应为二值，邻居数量和节点编号应由前面的函数正确生成。
static bool AddLoopAnchorNodes(
    const int* const* skeleton,
    const int* const* neighborCounts,
    int rowCount, int colCount,
    int** nodeIds,
    int& nodeCount)
{
    if (skeleton == nullptr ||
        neighborCounts == nullptr || nodeIds == nullptr ||
        skeleton == nodeIds || neighborCounts == nodeIds ||
        rowCount <= 0 || colCount <= 0 || nodeCount < 0)
    {
        return false;
    }

    // 搜索开始前检查全部行指针。
    for (int row = 0; row < rowCount; ++row)
    {
        if (skeleton[row] == nullptr ||
            neighborCounts[row] == nullptr ||
            nodeIds[row] == nullptr)
        {
            return false;
        }
    }

    try
    {
        // visited 只表示是否搜索过，不修改原始骨架。
        std::vector<std::vector<unsigned char>> visited(
            rowCount, std::vector<unsigned char>(colCount, 0));

        // 同一位置的行列号分别保存，避免新建栅格位置结构体。
        std::vector<int> pendingRows;
        std::vector<int> pendingCols;

        for (int row = 0; row < rowCount; ++row)
        {
            for (int col = 0; col < colCount; ++col)
            {
                if (skeleton[row][col] != 1 || visited[row][col])
                    continue;

                pendingRows.clear();
                pendingCols.clear();
                pendingRows.push_back(row);
                pendingCols.push_back(col);
                visited[row][col] = 1;

                bool allDegreeTwo = true;
                bool hasNode = false;

                // 按既定邻接规则搜索整个骨架连通分量。
                for (int index = 0;
                    index < static_cast<int>(pendingRows.size());
                    ++index)
                {
                    const int currentRow = pendingRows[index];
                    const int currentCol = pendingCols[index];

                    if (neighborCounts[currentRow][currentCol] != 2)
                        allDegreeTwo = false;

                    if (nodeIds[currentRow][currentCol] >= 0)
                        hasNode = true;

                    int neighborRows[8];
                    int neighborCols[8];

                    const int count = GetSkeletonNeighbors(
                        skeleton, rowCount, colCount,
                        currentRow, currentCol,
                        neighborRows, neighborCols);

                    if (count < 0)
                    {
                        std::cout << "GetSkeletonNeighbors failed.\n";
                        return false;
                    }

                    for (int i = 0; i < count; ++i)
                    {
                        const int nextRow = neighborRows[i];
                        const int nextCol = neighborCols[i];

                        if (visited[nextRow][nextCol])
                            continue;

                        pendingRows.push_back(nextRow);
                        pendingCols.push_back(nextCol);
                        visited[nextRow][nextCol] = 1;
                    }
                }

                // 已有节点的分量不需要再添加纯闭环锚点。
                if (hasNode)
                    continue;

                // 非纯闭环却没有节点，说明前面的编号阶段存在问题。
                if (!allDegreeTwo)
                {
                    std::cout << "AddLoopAnchorNodes failed: "
                        << "non-loop component has no node.\n";
                    return false;
                }

                // 外层按行、列递增扫描，搜索起点就是本分量最小的格。
                nodeIds[row][col] = nodeCount;
                ++nodeCount;
            }
        }
    }
    catch (...)
    {
        std::cout << "AddLoopAnchorNodes failed: memory allocation failed.\n";
        return false;
    }

    return true;
}

// 沿骨架追踪节点之间的边，保留路径经过的全部骨架格。
// skeleton、neighborCounts 和 nodeIds 均为 rowCount × colCount 的输入数组，只读取。
// nodeIds 中非负值表示节点格所属节点；-1 表示普通路径格或背景格。
// edges 为输出，会先清空；每条边保存起终节点编号和按序排列的格编号。
// 格编号为 row * colCount + col，可用除法和取余还原行列号。
// 参数或数组内容无效、路径不能沿二度格唯一延伸、或连接重复时返回 false。
// 失败时 edges 可能包含已成功追踪的部分结果。
// 本函数不分配栅格数组；vector 和 set 的内存由其自身管理。
static bool TraceTopologyEdges(
    const int* const* skeleton,
    const int* const* neighborCounts,
    const int* const* nodeIds,
    int rowCount, int colCount,
    std::vector<TopologyEdge>& edges)
{
    edges.clear();

    if (skeleton == nullptr ||
        neighborCounts == nullptr ||
        nodeIds == nullptr ||
        rowCount <= 0 || colCount <= 0)
    {
        return false;
    }

    // 检查行指针，以及骨架、邻居数量和节点编号的基本对应关系。
    for (int row = 0; row < rowCount; ++row)
    {
        if (skeleton[row] == nullptr ||
            neighborCounts[row] == nullptr ||
            nodeIds[row] == nullptr)
        {
            return false;
        }

        for (int col = 0; col < colCount; ++col)
        {
            if (skeleton[row][col] != 0 &&
                skeleton[row][col] != 1)
            {
                return false;
            }

            if (skeleton[row][col] == 0)
            {
                if (neighborCounts[row][col] != -1 ||
                    nodeIds[row][col] != -1)
                {
                    return false;
                }
            }
            else
            {
                if (neighborCounts[row][col] < 0 ||
                    neighborCounts[row][col] > 8 ||
                    nodeIds[row][col] < -1)
                {
                    return false;
                }

                // 所有非普通路径格都应已分配节点编号。
                if (neighborCounts[row][col] != 2 &&
                    nodeIds[row][col] == -1)
                {
                    return false;
                }
            }
        }
    }

    // 用无向格间连接记录访问状态，避免同一条边被反向重复追踪。
    std::set<std::pair<int, int>> visitedLinks;

    for (int row = 0; row < rowCount; ++row)
    {
        for (int col = 0; col < colCount; ++col)
        {
            const int startNodeId = nodeIds[row][col];

            if (skeleton[row][col] != 1 || startNodeId < 0)
                continue;

            int neighborRows[8];
            int neighborCols[8];

            const int neighborCount = GetSkeletonNeighbors(
                skeleton, rowCount, colCount,
                row, col, neighborRows, neighborCols);

            if (neighborCount < 0)
            {
                std::cout << "GetSkeletonNeighbors failed.\n";
                return false;
            }

            const int startIndex = row * colCount + col;

            for (int i = 0; i < neighborCount; ++i)
            {
                const int nextRow = neighborRows[i];
                const int nextCol = neighborCols[i];
                const int nextIndex = nextRow * colCount + nextCol;

                // 分叉区域或节点区域内部的连接不作为独立边。
                if (nodeIds[nextRow][nextCol] == startNodeId)
                    continue;

                const std::pair<int, int> firstLink =
                {
                    startIndex < nextIndex ? startIndex : nextIndex,
                    startIndex < nextIndex ? nextIndex : startIndex
                };

                // 该连接已从另一端追踪过。
                if (visitedLinks.find(firstLink) != visitedLinks.end())
                    continue;

                visitedLinks.insert(firstLink);

                TopologyEdge edge;
                edge.startNodeId = startNodeId;
                edge.endNodeId = -1;
                edge.cellIndices.push_back(startIndex);
                edge.cellIndices.push_back(nextIndex);

                int previousIndex = startIndex;
                int currentIndex = nextIndex;

                // 普通路径格必须恰有两个邻居，沿非来路方向继续追踪。
                while (nodeIds[currentIndex / colCount]
                    [currentIndex % colCount] == -1)
                {
                    const int currentRow = currentIndex / colCount;
                    const int currentCol = currentIndex % colCount;

                    if (neighborCounts[currentRow][currentCol] != 2)
                    {
                        std::cout
                            << "TraceTopologyEdges failed: "
                            << "non-node path cell does not have degree 2.\n";
                        return false;
                    }

                    int pathNeighborRows[8];
                    int pathNeighborCols[8];

                    const int pathNeighborCount = GetSkeletonNeighbors(
                        skeleton, rowCount, colCount,
                        currentRow, currentCol,
                        pathNeighborRows, pathNeighborCols);

                    if (pathNeighborCount != 2)
                    {
                        std::cout
                            << "TraceTopologyEdges failed: "
                            << "unexpected path neighbor count.\n";
                        return false;
                    }

                    int followingIndex = -1;

                    for (int j = 0; j < pathNeighborCount; ++j)
                    {
                        const int candidateIndex =
                            pathNeighborRows[j] * colCount +
                            pathNeighborCols[j];

                        if (candidateIndex != previousIndex)
                            followingIndex = candidateIndex;
                    }

                    if (followingIndex < 0)
                    {
                        std::cout
                            << "TraceTopologyEdges failed: "
                            << "cannot continue path.\n";
                        return false;
                    }

                    const std::pair<int, int> link =
                    {
                        currentIndex < followingIndex
                            ? currentIndex : followingIndex,
                        currentIndex < followingIndex
                            ? followingIndex : currentIndex
                    };

                    if (!visitedLinks.insert(link).second)
                    {
                        std::cout
                            << "TraceTopologyEdges failed: "
                            << "path revisited a grid connection.\n";
                        return false;
                    }

                    edge.cellIndices.push_back(followingIndex);
                    previousIndex = currentIndex;
                    currentIndex = followingIndex;
                }

                edge.endNodeId =
                    nodeIds[currentIndex / colCount]
                    [currentIndex % colCount];

                if (edge.endNodeId < 0)
                {
                    std::cout
                        << "TraceTopologyEdges failed: "
                        << "path did not reach a node.\n";
                    return false;
                }

                edges.push_back(edge);
            }
        }
    }

    return true;
}


bool AnalyzeSkeletonTopology(
    const int* const* skeleton,
    int rowCount, int colCount,
    double cellSize,
    std::vector<std::vector<int>>& outputNodeIds,
    std::vector<TopologyEdge>& outputEdges)
{
    if (!outputNodeIds.empty() || !outputEdges.empty())
    {
        std::cout << "AnalyzeSkeletonTopology failed: "
            << "output containers must be empty.\n";
        return false;
    }

    if (skeleton == nullptr ||
        rowCount <= 0 || colCount <= 0 ||
        !std::isfinite(cellSize) || cellSize <= 0.0)
    {
        std::cout << "AnalyzeSkeletonTopology failed: invalid input.\n";
        return false;
    }

    try
    {
        // 先检查输入行指针和二值内容。
        for (int row = 0; row < rowCount; ++row)
        {
            if (skeleton[row] == nullptr)
            {
                std::cout << "AnalyzeSkeletonTopology failed: null grid row.\n";
                return false;
            }

            for (int col = 0; col < colCount; ++col)
            {
                if (skeleton[row][col] != 0 &&
                    skeleton[row][col] != 1)
                {
                    std::cout
                        << "AnalyzeSkeletonTopology failed: "
                        << "input is not binary.\n";
                    return false;
                }
            }
        }

        // 用 vector 管理邻居数量和节点编号栅格。
        std::vector<std::vector<int>> neighborStorage(
            rowCount, std::vector<int>(colCount, -1));

        std::vector<std::vector<int>> nodeIdStorage(
            rowCount, std::vector<int>(colCount, -1));

        std::vector<int*> neighborRows(rowCount);
        std::vector<int*> nodeIdRows(rowCount);

        for (int row = 0; row < rowCount; ++row)
        {
            neighborRows[row] = neighborStorage[row].data();
            nodeIdRows[row] = nodeIdStorage[row].data();
        }

        int** neighborCounts = neighborRows.data();
        int** nodeIds = nodeIdRows.data();

        if (!CountSkeletonNeighbors(
            skeleton, rowCount, colCount, neighborCounts))
        {
            std::cout << "CountSkeletonNeighbors failed.\n";
            return false;
        }

        int branchGroupCount = 0;

        if (!GroupBranchCandidates(
            skeleton, neighborCounts,
            rowCount, colCount,
            nodeIds, branchGroupCount))
        {
            std::cout << "GroupBranchCandidates failed.\n";
            return false;
        }

        int nodeCount = 0;

        if (!AddEndpointNodes(
            neighborCounts, rowCount, colCount,
            branchGroupCount, nodeIds, nodeCount))
        {
            std::cout << "AddEndpointNodes failed.\n";
            return false;
        }

        const int nodeCountBeforeLoopAnchors = nodeCount;

        if (!AddLoopAnchorNodes(
            skeleton, neighborCounts,
            rowCount, colCount,
            nodeIds, nodeCount))
        {
            std::cout << "AddLoopAnchorNodes failed.\n";
            return false;
        }

        std::vector<TopologyEdge> edges;

        if (!TraceTopologyEdges(
            skeleton, neighborCounts, nodeIds,
            rowCount, colCount, edges))
        {
            std::cout << "TraceTopologyEdges failed.\n";
            return false;
        }

        // 用每个节点的第一个骨架格确定其候选类型。
        std::vector<std::string> nodeTypes(
            nodeCount, "junction_candidate");

        std::vector<unsigned char> nodeFound(nodeCount, 0);

        for (int row = 0; row < rowCount; ++row)
        {
            for (int col = 0; col < colCount; ++col)
            {
                const int nodeId = nodeIds[row][col];

                if (nodeId < 0)
                    continue;

                if (nodeId >= nodeCount)
                {
                    std::cout
                        << "AnalyzeSkeletonTopology failed: "
                        << "node ID is out of range.\n";
                    return false;
                }

                if (nodeFound[nodeId])
                    continue;

                nodeFound[nodeId] = 1;

                const int degree = neighborCounts[row][col];

                if (degree == 0)
                    nodeTypes[nodeId] = "isolated";
                else if (degree == 1)
                    nodeTypes[nodeId] = "endpoint";
                else if (nodeId >= nodeCountBeforeLoopAnchors)
                    nodeTypes[nodeId] = "loop_anchor";
            }
        }

        int endpointCount = 0;
        int junctionCount = 0;
        int isolatedCount = 0;
        int loopAnchorCount = 0;

        for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
        {
            if (!nodeFound[nodeId])
            {
                std::cout
                    << "AnalyzeSkeletonTopology failed: "
                    << "node has no skeleton cell.\n";
                return false;
            }

            if (nodeTypes[nodeId] == "endpoint")
                ++endpointCount;
            else if (nodeTypes[nodeId] == "isolated")
                ++isolatedCount;
            else if (nodeTypes[nodeId] == "loop_anchor")
                ++loopAnchorCount;
            else
                ++junctionCount;
        }

        std::cout << "Topology node count: " << nodeCount << '\n'
            << "Junction candidates: " << junctionCount << '\n'
            << "Endpoint candidates: " << endpointCount << '\n'
            << "Isolated cells: " << isolatedCount << '\n'
            << "Loop anchors: " << loopAnchorCount << '\n'
            << "Topology edge count: " << edges.size() << '\n';

        for (int edgeIndex = 0;
            edgeIndex < static_cast<int>(edges.size());
            ++edgeIndex)
        {
            const TopologyEdge& edge = edges[edgeIndex];

            if (edge.cellIndices.size() < 2)
            {
                std::cout
                    << "AnalyzeSkeletonTopology failed: "
                    << "edge has fewer than two cells.\n";
                return false;
            }

            double length = 0.0;

            for (int i = 1;
                i < static_cast<int>(edge.cellIndices.size());
                ++i)
            {
                const int previous = edge.cellIndices[i - 1];
                const int current = edge.cellIndices[i];

                const int previousRow = previous / colCount;
                const int previousCol = previous % colCount;
                const int currentRow = current / colCount;
                const int currentCol = current % colCount;

                const int deltaRow = currentRow - previousRow;
                const int deltaCol = currentCol - previousCol;

                if (deltaRow < -1 || deltaRow > 1 ||
                    deltaCol < -1 || deltaCol > 1 ||
                    (deltaRow == 0 && deltaCol == 0))
                {
                    std::cout
                        << "AnalyzeSkeletonTopology failed: "
                        << "edge contains nonadjacent cells.\n";
                    return false;
                }

                length += cellSize * std::sqrt(
                    static_cast<double>(
                        deltaRow * deltaRow + deltaCol * deltaCol));
            }

            std::cout << "Edge " << edgeIndex
                << ": start node " << edge.startNodeId
                << ", end node " << edge.endNodeId
                << ", cells " << edge.cellIndices.size()
                << ", length (m) " << length;

            if (edge.startNodeId == edge.endNodeId)
                std::cout << ", closed loop";

            std::cout << '\n';
        }

        // SVG 文件由 pipeline.cpp 使用用户选择的输出目录保存。

        // 所有处理成功后，将结果交给调用方，不复制栅格和边路径。
        outputNodeIds.swap(nodeIdStorage);
        outputEdges.swap(edges);
    }
    catch (...)
    {
        std::cout
            << "AnalyzeSkeletonTopology failed: "
            << "memory allocation or processing error.\n";
        return false;
    }

    return true;
}
