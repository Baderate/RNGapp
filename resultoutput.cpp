#include <filesystem>
#include "head.h"

#include <fstream>
#include <iomanip>
#include <cmath>
#include <locale>
#include <algorithm>

// 将双引号、反斜杠和控制字符转义为 JSON 字符串内容。
// 输入字符串只包含当前固定节点类型，但仍统一执行转义。
static std::string EscapeJsonString(const std::string& value)
{
    std::string escaped;
    for (char character : value)
    {
        if (character == '\\') escaped += "\\\\";
        else if (character == '"') escaped += "\\\"";
        else if (character == '\n') escaped += "\\n";
        else if (character == '\r') escaped += "\\r";
        else if (character == '\t') escaped += "\\t";
        else escaped += character;
    }
    return escaped;
}

// 保存完整路网 JSON，作为跨项目使用的主数据文件。
// 坐标字段为当前北、东平面坐标，单位米；路径点按边的原始顺序保存。
// 输入只读取，成功返回 true；目录无法打开或数据不完整时返回 false。
bool SaveRoadNetworkJson(
    const std::vector<TopologyNode>& nodes,
    const std::vector<TopologyEdge>& edges,
    int colCount,
    const std::string& filePath)
{
    if (colCount <= 0 || filePath.empty())
        return false;

    try
    {
        std::ofstream file(std::filesystem::path(std::u8string(filePath.begin(), filePath.end())));
        if (!file)
        {
            std::cout << "SaveRoadNetworkJson failed: cannot open output file.\n";
            return false;
        }

        file.imbue(std::locale::classic());
        file << std::setprecision(17);
        file << "{\n  \"format\": \"road_network\",\n"
            << "  \"version\": 1,\n"
            << "  \"coordinate_system\": \"projected_NE_meters\",\n"
            << "  \"coordinate_order\": [\"north\", \"east\"],\n"
            << "  \"grid\": {\"columns\": " << colCount << "},\n"
            << "  \"nodes\": [\n";

        for (int i = 0; i < static_cast<int>(nodes.size()); ++i)
        {
            const TopologyNode& node = nodes[i];
            if (node.id != i || node.cellIndices.empty())
                return false;

            file << "    {\"id\": " << node.id
                << ", \"type\": \"" << EscapeJsonString(node.type)
                << "\", \"north_m\": " << node.north
                << ", \"east_m\": " << node.east
                << ", \"cell_indices\": [";

            for (int j = 0; j < static_cast<int>(node.cellIndices.size()); ++j)
            {
                if (j > 0) file << ", ";
                file << node.cellIndices[j];
            }

            file << "]}" << (i + 1 == static_cast<int>(nodes.size()) ? "\n" : ",\n");
        }

        file << "  ],\n  \"edges\": [\n";

        for (int edgeId = 0; edgeId < static_cast<int>(edges.size()); ++edgeId)
        {
            const TopologyEdge& edge = edges[edgeId];
            if (edge.cellIndices.size() < 2 ||
                edge.northCoordinates.size() != edge.cellIndices.size() ||
                edge.eastCoordinates.size() != edge.cellIndices.size())
                return false;

            file << "    {\"id\": " << edgeId
                << ", \"start_node_id\": " << edge.startNodeId
                << ", \"end_node_id\": " << edge.endNodeId
                << ", \"length_m\": " << edge.length
                << ", \"path\": [";

            for (int i = 0; i < static_cast<int>(edge.cellIndices.size()); ++i)
            {
                if (i > 0) file << ", ";
                const int index = edge.cellIndices[i];
                file << "{\"point_index\": " << i
                    << ", \"cell_index\": " << index
                    << ", \"row\": " << index / colCount
                    << ", \"col\": " << index % colCount
                    << ", \"north_m\": " << edge.northCoordinates[i]
                    << ", \"east_m\": " << edge.eastCoordinates[i] << "}";
            }

            file << "]}" << (edgeId + 1 == static_cast<int>(edges.size()) ? "\n" : ",\n");
        }

        file << "  ]\n}\n";
        file.close();

        if (!file)
        {
            std::cout << "SaveRoadNetworkJson failed: cannot write output file.\n";
            return false;
        }
    }
    catch (...)
    {
        std::cout << "SaveRoadNetworkJson failed: processing error.\n";
        return false;
    }

    return true;
}

// 将完整路网压平成单个 CSV，每行对应一条边上的一个路径点。
// edge_id 可用于分组；同一边的 point_index 按路径方向递增。
// 坐标为北、东米制平面坐标，长度是该边的总长度，单位米。
// 输入只读取，文件已存在时覆盖；成功返回 true，失败返回 false。
bool SaveRoadNetworkCsv(
    const std::vector<TopologyEdge>& edges,
    int colCount,
    const std::string& filePath)
{
    if (colCount <= 0 || filePath.empty())
        return false;

    try
    {
        std::ofstream file(std::filesystem::path(std::u8string(filePath.begin(), filePath.end())));
        if (!file)
        {
            std::cout << "SaveRoadNetworkCsv failed: cannot open output file.\n";
            return false;
        }

        file.imbue(std::locale::classic());
        file << std::setprecision(17);
        file << "edge_id,start_node_id,end_node_id,length_m,point_index,"
            << "cell_index,row,col,north_m,east_m\n";

        for (int edgeId = 0; edgeId < static_cast<int>(edges.size()); ++edgeId)
        {
            const TopologyEdge& edge = edges[edgeId];
            if (edge.cellIndices.size() < 2 ||
                edge.northCoordinates.size() != edge.cellIndices.size() ||
                edge.eastCoordinates.size() != edge.cellIndices.size())
            {
                return false;
            }

            for (int pointIndex = 0;
                pointIndex < static_cast<int>(edge.cellIndices.size());
                ++pointIndex)
            {
                const int cellIndex = edge.cellIndices[pointIndex];
                if (cellIndex < 0 ||
                    !std::isfinite(edge.northCoordinates[pointIndex]) ||
                    !std::isfinite(edge.eastCoordinates[pointIndex]))
                {
                    return false;
                }

                file << edgeId << ',' << edge.startNodeId << ','
                    << edge.endNodeId << ',' << edge.length << ','
                    << pointIndex << ',' << cellIndex << ','
                    << cellIndex / colCount << ',' << cellIndex % colCount << ','
                    << edge.northCoordinates[pointIndex] << ','
                    << edge.eastCoordinates[pointIndex] << '\n';
            }
        }

        file.close();
        if (!file)
        {
            std::cout << "SaveRoadNetworkCsv failed: cannot write output file.\n";
            return false;
        }
    }
    catch (...)
    {
        std::cout << "SaveRoadNetworkCsv failed: processing error.\n";
        return false;
    }

    return true;
}

// 保存逐形状点最近边距离及每批汇总统计。
// pointResults 和 batchSummaries 只读，坐标距离单位为米。
// CSV 使用 17 位有效数字及固定英文区域格式；失败时返回 false。
// 文件由局部流对象关闭，不分配或释放调用方内存。
bool SaveTrackFitCsv(
    const std::vector<TrackFitPoint>& pointResults,
    const std::vector<TrackFitSummary>& batchSummaries,
    const std::string& pointPath,
    const std::string& summaryPath)
{
    if (pointPath.empty() || summaryPath.empty() || pointPath == summaryPath)
    {
        std::cout << "SaveTrackFitCsv failed: invalid output paths.\n";
        return false;
    }

    for (const TrackFitPoint& point : pointResults)
    {
        if (point.batchIndex < 0 || point.segmentIndex < 0 ||
            point.shapePointIndex < 0 || point.sourceLine < 0 ||
            point.nearestEdgeId < 0 || !std::isfinite(point.distance) ||
            point.distance < 0.0)
            return false;
    }
    for (const TrackFitSummary& summary : batchSummaries)
    {
        if (summary.batchIndex < 0 || summary.pointCount < 0 ||
            summary.hasPoints != (summary.pointCount > 0) ||
            (summary.hasPoints &&
                (!std::isfinite(summary.medianDistance) ||
                    !std::isfinite(summary.p95Distance) ||
                    !std::isfinite(summary.maxDistance) ||
                    summary.medianDistance < 0.0 ||
                    summary.p95Distance < summary.medianDistance ||
                    summary.maxDistance < summary.p95Distance)))
            return false;
    }

    try
    {
        std::ofstream pointFile(std::filesystem::path(std::u8string(pointPath.begin(), pointPath.end())));
        std::ofstream summaryFile(std::filesystem::path(std::u8string(summaryPath.begin(), summaryPath.end())));
        if (!pointFile || !summaryFile)
        {
            std::cout << "SaveTrackFitCsv failed: cannot open output files.\n";
            return false;
        }

        pointFile.imbue(std::locale::classic());
        summaryFile.imbue(std::locale::classic());
        pointFile << std::setprecision(17);
        summaryFile << std::setprecision(17);
        pointFile << "batch_index,segment_index,shape_point_index,source_line,"
            << "nearest_edge_id,distance_m\n";
        summaryFile << "batch_index,point_count,median_distance_m,"
            << "p95_distance_m,max_distance_m\n";

        for (const TrackFitPoint& point : pointResults)
        {
            pointFile << point.batchIndex << ',' << point.segmentIndex << ','
                << point.shapePointIndex << ',' << point.sourceLine << ','
                << point.nearestEdgeId << ',' << point.distance << '\n';
        }

        for (const TrackFitSummary& summary : batchSummaries)
        {
            summaryFile << summary.batchIndex << ',' << summary.pointCount << ',';
            if (summary.hasPoints)
            {
                summaryFile << summary.medianDistance << ','
                    << summary.p95Distance << ',' << summary.maxDistance;
            }
            else
            {
                summaryFile << ",,";
            }
            summaryFile << '\n';
        }

        pointFile.close();
        summaryFile.close();
        if (!pointFile || !summaryFile)
        {
            std::cout << "SaveTrackFitCsv failed: cannot write output files.\n";
            return false;
        }
    }
    catch (...)
    {
        std::cout << "SaveTrackFitCsv failed: processing error.\n";
        return false;
    }

    return true;
}

// 保存 DP 简化边表、路径表和 SVG 前后对照图，原始结果文件不覆盖。
// edges 为原边，simplifiedEdges 同顺序保存保留点序号；nodes 仅用于显示节点。
// 坐标和长度单位为米，路径点继续引用原始格心，不生成新的测量坐标。
// 成功返回 true；输入无效、分配或写入失败返回 false，可能留下部分文件。
// 输入均只读取，文件和临时容器由局部对象自动释放。
bool SaveSimplifiedTopology(
    const std::vector<TopologyNode>& nodes,
    const std::vector<TopologyEdge>& edges,
    const std::vector<SimplifiedEdge>& simplifiedEdges,
    double tolerance,
    const std::string& edgePath,
    const std::string& pointPath,
    const std::string& svgPath)
{
    if (edges.empty() || edges.size() != simplifiedEdges.size() ||
        !std::isfinite(tolerance) || tolerance < 0.0 ||
        edgePath.empty() || pointPath.empty() || svgPath.empty() ||
        edgePath == pointPath || edgePath == svgPath || pointPath == svgPath)
        return false;
    try
    {
        double minN = edges[0].northCoordinates.at(0), maxN = minN;
        double minE = edges[0].eastCoordinates.at(0), maxE = minE;
        size_t originalCount = 0, simplifiedCount = 0;
        for (int id = 0; id < static_cast<int>(edges.size()); ++id)
        {
            const TopologyEdge& edge = edges[id];
            const SimplifiedEdge& simple = simplifiedEdges[id];
            const int count = static_cast<int>(edge.northCoordinates.size());
            if (count < 2 || edge.eastCoordinates.size() != edge.northCoordinates.size() ||
                edge.cellIndices.size() != edge.northCoordinates.size() ||
                simple.pointIndices.size() < 2 || simple.pointIndices.front() != 0 ||
                simple.pointIndices.back() != count-1 ||
                !std::isfinite(simple.length) || !std::isfinite(simple.maxDeviation)) return false;
            int previous = -1;
            for (int index : simple.pointIndices)
            {
                if (index <= previous || index >= count) return false;
                previous = index;
            }
            for (int i = 0; i < count; ++i)
            {
                const double n = edge.northCoordinates[i], e = edge.eastCoordinates[i];
                if (!std::isfinite(n) || !std::isfinite(e)) return false;
                minN = std::min(minN,n); maxN = std::max(maxN,n);
                minE = std::min(minE,e); maxE = std::max(maxE,e);
            }
            originalCount += count;
            simplifiedCount += simple.pointIndices.size();
        }
        std::ofstream edgeFile(std::filesystem::path(std::u8string(edgePath.begin(), edgePath.end()))), pointFile(std::filesystem::path(std::u8string(pointPath.begin(), pointPath.end()))), svg(std::filesystem::path(std::u8string(svgPath.begin(), svgPath.end())));
        if (!edgeFile || !pointFile || !svg)
        {
            std::cout << "SaveSimplifiedTopology failed: cannot open output files.\n";
            return false;
        }
        edgeFile.imbue(std::locale::classic()); pointFile.imbue(std::locale::classic());
        svg.imbue(std::locale::classic());
        edgeFile << std::setprecision(17); pointFile << std::setprecision(17);
        svg << std::setprecision(10);
        edgeFile << "edge_id,start_node_id,end_node_id,tolerance_m,original_point_count,"
            << "point_count,original_length_m,length_m,length_change_m,max_deviation_m,status\n";
        pointFile << "edge_id,point_index,source_point_index,cell_index,north_m,east_m\n";
        for (int id = 0; id < static_cast<int>(edges.size()); ++id)
        {
            const auto& edge = edges[id]; const auto& simple = simplifiedEdges[id];
            edgeFile << id << ',' << edge.startNodeId << ',' << edge.endNodeId << ','
                << tolerance << ',' << edge.northCoordinates.size() << ','
                << simple.pointIndices.size() << ',' << edge.length << ',' << simple.length
                << ',' << simple.length-edge.length << ',' << simple.maxDeviation << ','
                << simple.status << '\n';
            for (int i = 0; i < static_cast<int>(simple.pointIndices.size()); ++i)
            {
                const int p = simple.pointIndices[i];
                pointFile << id << ',' << i << ',' << p << ',' << edge.cellIndices[p] << ','
                    << edge.northCoordinates[p] << ',' << edge.eastCoordinates[p] << '\n';
            }
        }
        const double span = std::max(1.0,std::max(maxN-minN,maxE-minE));
        const double margin = span*.07+1.0;
        const double width = maxE-minE+2*margin;
        const double height = maxN-minN+2.5*margin;
        const double gap = margin;
        const double fontSize = span*.014;
        svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"1600\" height=\""
            << 1600*height/(2*width+gap) << "\" viewBox=\"0 0 " << 2*width+gap << ' '
            << height << "\">\n<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n";
        for (int panel = 0; panel < 2; ++panel)
        {
            const double offset = panel*(width+gap);
            svg << "<g transform=\"translate(" << offset << ",0)\">\n"
                << "<text x=\"" << margin << "\" y=\"" << margin*.7
                << "\" font-family=\"Arial\" font-size=\"" << fontSize*1.2 << "\">";
            if (panel == 0) svg << "Original: " << originalCount << " points";
            else svg << "DP " << tolerance << " m: " << simplifiedCount << " points (orange)";
            svg << "</text>\n";
            // 两个面板都先画原线；右侧额外叠加橙色简化折线。
            for (int id = 0; id < static_cast<int>(edges.size()); ++id)
            {
                const auto& edge = edges[id];
                svg << "<polyline fill=\"none\" stroke=\"" << (panel==0 ? "#555555" : "#b8b8b8")
                    << "\" stroke-width=\"" << span*.0018 << "\" points=\"";
                for (int p = 0; p < static_cast<int>(edge.northCoordinates.size()); ++p)
                    svg << edge.eastCoordinates[p]-minE+margin << ','
                        << maxN-edge.northCoordinates[p]+1.5*margin << ' ';
                svg << "\"/>\n";
                if (panel == 1)
                {
                    svg << "<polyline fill=\"none\" stroke=\"#d55e00\" stroke-width=\""
                        << span*.0015 << "\" points=\"";
                    for (int p : simplifiedEdges[id].pointIndices)
                        svg << edge.eastCoordinates[p]-minE+margin << ','
                            << maxN-edge.northCoordinates[p]+1.5*margin << ' ';
                    svg << "\"/>\n";
                }
                const size_t p = edge.northCoordinates.size()/2;
                svg << "<text x=\"" << edge.eastCoordinates[p]-minE+margin
                    << "\" y=\"" << maxN-edge.northCoordinates[p]+1.5*margin
                    << "\" font-family=\"Arial\" font-size=\"" << fontSize
                    << "\" fill=\"#111\" stroke=\"white\" stroke-width=\"" << fontSize*.24
                    << "\" paint-order=\"stroke\">E" << id << "</text>\n";
            }
            for (const auto& node : nodes)
            {
                const double x = node.east-minE+margin, y = maxN-node.north+1.5*margin;
                svg << "<circle cx=\"" << x << "\" cy=\"" << y << "\" r=\""
                    << span*.003 << "\" fill=\"#0072b2\"/>\n"
                    << "<text x=\"" << x+fontSize*.4 << "\" y=\"" << y-fontSize*.4
                    << "\" font-family=\"Arial\" font-size=\"" << fontSize
                    << "\" fill=\"#0072b2\" stroke=\"white\" stroke-width=\"" << fontSize*.24
                    << "\" paint-order=\"stroke\">N" << node.id << "</text>\n";
            }
            svg << "</g>\n";
        }
        svg << "</svg>\n";
        edgeFile.close(); pointFile.close(); svg.close();
        if (!edgeFile || !pointFile || !svg) return false;
    }
    catch (...) {std::cout << "SaveSimplifiedTopology failed: processing error.\n";return false;}
    return true;
}

// 将已恢复坐标的拓扑保存为节点、边、边路径三个 CSV。
// 三个路径须互不相同，文件已存在时覆盖；各表编号从 0 开始，坐标和长度单位为米。
// 节点代表位置不替代边首尾位置；路径表保留原始行列号以便追溯。
// 输出 17 位有效数字，避免保存 double 时损失精度；小数点固定使用英文句点。
// 成功返回 true；输入不完整或写入失败返回 false，失败时可能留下部分文件。
// 输入只读取，流对象退出时自动关闭，不分配或释放输入数组。
bool SaveTopologyCsv(
    const std::vector<TopologyNode>& nodes,
    const std::vector<TopologyEdge>& edges,
    int colCount,
    const std::string& nodePath,
    const std::string& edgePath,
    const std::string& pathPointPath)
{
    if (colCount <= 0 || nodePath.empty() || edgePath.empty() ||
        pathPointPath.empty() || nodePath == edgePath ||
        nodePath == pathPointPath || edgePath == pathPointPath)
    {
        std::cout << "SaveTopologyCsv failed: invalid output paths or grid.\n";
        return false;
    }

    // 在打开输出文件前检查结果，避免将尚未恢复坐标的数据写入 CSV。
    for (int i = 0; i < static_cast<int>(nodes.size()); ++i)
    {
        const TopologyNode& node = nodes[i];
        if (node.id != i || node.cellIndices.empty() ||
            !std::isfinite(node.north) || !std::isfinite(node.east) ||
            (node.type != "junction_candidate" && node.type != "endpoint" &&
                node.type != "isolated" && node.type != "loop_anchor"))
            return false;
    }
    for (const TopologyEdge& edge : edges)
    {
        if (edge.startNodeId < 0 || edge.endNodeId < 0 ||
            static_cast<size_t>(edge.startNodeId) >= nodes.size() ||
            static_cast<size_t>(edge.endNodeId) >= nodes.size() ||
            edge.cellIndices.size() < 2 ||
            edge.northCoordinates.size() != edge.cellIndices.size() ||
            edge.eastCoordinates.size() != edge.cellIndices.size() ||
            !std::isfinite(edge.length) || edge.length <= 0.0)
            return false;
        for (int i = 0; i < static_cast<int>(edge.cellIndices.size()); ++i)
        {
            if (edge.cellIndices[i] < 0 ||
                !std::isfinite(edge.northCoordinates[i]) ||
                !std::isfinite(edge.eastCoordinates[i]))
                return false;
        }
    }

    try
    {
        std::ofstream nodeFile(std::filesystem::path(std::u8string(nodePath.begin(), nodePath.end())));
        std::ofstream edgeFile(std::filesystem::path(std::u8string(edgePath.begin(), edgePath.end())));
        std::ofstream pointFile(std::filesystem::path(std::u8string(pathPointPath.begin(), pathPointPath.end())));
        if (!nodeFile || !edgeFile || !pointFile)
        {
            std::cout << "SaveTopologyCsv failed: cannot open output files.\n";
            return false;
        }
        nodeFile.imbue(std::locale::classic());
        edgeFile.imbue(std::locale::classic());
        pointFile.imbue(std::locale::classic());
        nodeFile << std::setprecision(17);
        edgeFile << std::setprecision(17);
        pointFile << std::setprecision(17);

        nodeFile << "node_id,type,north_m,east_m,cell_count\n";
        edgeFile << "edge_id,start_node_id,end_node_id,length_m,point_count\n";
        pointFile << "edge_id,point_index,row,col,north_m,east_m\n";
        for (const TopologyNode& node : nodes)
        {
            nodeFile << node.id << ',' << node.type << ',' << node.north << ','
                << node.east << ',' << node.cellIndices.size() << '\n';
        }
        for (int edgeId = 0; edgeId < static_cast<int>(edges.size()); ++edgeId)
        {
            const TopologyEdge& edge = edges[edgeId];
            edgeFile << edgeId << ',' << edge.startNodeId << ',' << edge.endNodeId
                << ',' << edge.length << ',' << edge.cellIndices.size() << '\n';
            for (int i = 0; i < static_cast<int>(edge.cellIndices.size()); ++i)
            {
                const int index = edge.cellIndices[i];
                pointFile << edgeId << ',' << i << ',' << index / colCount << ','
                    << index % colCount << ',' << edge.northCoordinates[i] << ','
                    << edge.eastCoordinates[i] << '\n';
            }
        }
        nodeFile.close();
        edgeFile.close();
        pointFile.close();
        if (!nodeFile || !edgeFile || !pointFile)
        {
            std::cout << "SaveTopologyCsv failed: cannot write output files.\n";
            return false;
        }
    }
    catch (...)
    {
        std::cout << "SaveTopologyCsv failed: processing error.\n";
        return false;
    }
    return true;
}

// 将道路覆盖栅格保存为 24 位 BMP 图片。
// 每格对应一个像素：覆盖格为黑色，未覆盖格为白色。
// 输入数组只读取，不修改。保存成功返回 true，失败返回 false。
bool SaveCoverageImage(
    int** roadCoverage,
    int rowCount, int colCount,
    const std::string& filePath)
{
    if (roadCoverage == nullptr || rowCount <= 0 || colCount <= 0)
    {
        std::cout << "SaveCoverageImage failed: invalid grid.\n";
        return false;
    }

    for (int row = 0; row < rowCount; ++row)
    {
        if (roadCoverage[row] == nullptr)
        {
            std::cout << "SaveCoverageImage failed: null grid row.\n";
            return false;
        }
    }

    // 24 位 BMP 每像素占 3 字节，每行补齐到 4 字节的倍数。
    // 先用较大的整数计算文件大小，避免中间乘法溢出。
    const unsigned long long rowBytes =
        static_cast<unsigned long long>(colCount) * 3;
    const int paddingBytes = static_cast<int>((4 - rowBytes % 4) % 4);
    const unsigned long long imageBytes =
        (rowBytes + paddingBytes) * rowCount;

    // BMP 文件头用 4 字节记录文件大小。
    if (imageBytes > 4294967295ULL - 54)
    {
        std::cout << "SaveCoverageImage failed: image is too large.\n";
        return false;
    }

    std::ofstream file(std::filesystem::path(std::u8string(filePath.begin(), filePath.end())), std::ios::binary);

    if (!file)
    {
        std::cout << "SaveCoverageImage failed: cannot open output file.\n";
        return false;
    }

    // BMP 的整数按低字节在前的顺序写入。
    // byteCount 为 2 或 4，分别用于写入两字节和四字节字段。
    const auto writeInteger = [&file](unsigned int value, int byteCount)
        {
            for (int i = 0; i < byteCount; ++i)
            {
                file.put(static_cast<char>(value & 255));
                value >>= 8;
            }
        };

    // BMP 文件头共 14 字节，图像信息头共 40 字节。
    file.put('B');
    file.put('M');
    writeInteger(static_cast<unsigned int>(imageBytes + 54), 4);
    writeInteger(0, 2);     // 保留字段。
    writeInteger(0, 2);     // 保留字段。
    writeInteger(54, 4);    // 像素数据从第 54 字节偏移处开始。

    writeInteger(40, 4);    // 图像信息头长度。
    writeInteger(static_cast<unsigned int>(colCount), 4);
    writeInteger(static_cast<unsigned int>(rowCount), 4);
    writeInteger(1, 2);     // 颜色平面数。
    writeInteger(24, 2);    // 每像素 24 位，即蓝、绿、红各一字节。
    writeInteger(0, 4);     // 不压缩。
    writeInteger(static_cast<unsigned int>(imageBytes), 4);
    writeInteger(0, 4);     // 水平分辨率，未指定。
    writeInteger(0, 4);     // 垂直分辨率，未指定。
    writeInteger(0, 4);     // 不使用调色板。
    writeInteger(0, 4);     // 不指定重要颜色数。

    // 正高度的 BMP 从图片底部向顶部保存。
    // 栅格第 0 行在最南侧，因此从 row = 0 开始写入即可北向朝上。
    for (int row = 0; row < rowCount; ++row)
    {
        for (int col = 0; col < colCount; ++col)
        {
            const char pixel =
                roadCoverage[row][col] == 1 ? 0 : static_cast<char>(255);

            // 蓝、绿、红三个分量相同，得到黑色或白色。
            file.put(pixel);
            file.put(pixel);
            file.put(pixel);
        }

        // 行尾补零，使下一行从 4 字节边界开始。
        for (int i = 0; i < paddingBytes; ++i)
            file.put(0);
    }

    // 关闭文件后检查状态，确认缓冲数据写出时也没有失败。
    file.close();

    if (!file)
    {
        std::cout << "SaveCoverageImage failed: cannot write image.\n";
        return false;
    }

    return true;
}

// 将拓扑节点和边保存为带编号的 SVG 检查图。
// nodeIds 与 edges 为拓扑结果，只读取。
// 背景为白色，边按编号着色，节点和边分别标注 N编号、E编号。
// 成功保存返回 true；参数无效或文件写入失败返回 false。
// 本函数不修改输入，也不分配或释放输入栅格。
bool SaveTopologySvg(
    const int* const* nodeIds,
    int rowCount, int colCount,
    int nodeCount,
    const std::vector<TopologyEdge>& edges,
    const std::string& filePath)
{
    if (nodeIds == nullptr ||
        rowCount <= 0 || colCount <= 0 ||
        nodeCount < 0 || filePath.empty())
    {
        std::cout << "SaveTopologySvg failed: invalid input.\n";
        return false;
    }

    for (int row = 0; row < rowCount; ++row)
    {
        if (nodeIds[row] == nullptr)
        {
            std::cout << "SaveTopologySvg failed: null grid row.\n";
            return false;
        }
    }

    try
    {
        std::vector<double> nodeX(nodeCount, 0.0);
        std::vector<double> nodeY(nodeCount, 0.0);
        std::vector<int> nodeCellCounts(nodeCount, 0);

        // 以节点所占骨架格的中心平均位置作为标签位置。
        for (int row = 0; row < rowCount; ++row)
        {
            for (int col = 0; col < colCount; ++col)
            {
                const int nodeId = nodeIds[row][col];

                if (nodeId < 0)
                    continue;

                if (nodeId >= nodeCount)
                    return false;

                nodeX[nodeId] += col + 0.5;
                nodeY[nodeId] += row + 0.5;
                ++nodeCellCounts[nodeId];
            }
        }

        for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
        {
            if (nodeCellCounts[nodeId] == 0)
                return false;

            nodeX[nodeId] /= nodeCellCounts[nodeId];
            nodeY[nodeId] =
                rowCount - nodeY[nodeId] / nodeCellCounts[nodeId];
        }

        const char* edgeColors[] =
        {
            "#0072B2", "#D55E00", "#009E73", "#CC79A7",
            "#E69F00", "#56B4E9", "#6A3D9A", "#8C564B",
            "#1B9E77", "#E7298A", "#7570B3", "#66A61E"
        };

        const int colorCount =
            static_cast<int>(sizeof(edgeColors) / sizeof(edgeColors[0]));

        std::ofstream file(std::filesystem::path(std::u8string(filePath.begin(), filePath.end())));

        if (!file)
        {
            std::cout << "SaveTopologySvg failed: cannot open output file.\n";
            return false;
        }

        file << std::fixed << std::setprecision(2);
        file << "<svg xmlns=\"http://www.w3.org/2000/svg\""
            << " width=\"800\" height=\"868\""
            << " viewBox=\"0 0 " << colCount << ' ' << rowCount << "\">\n";
        file << "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n";

        for (int edgeId = 0;
            edgeId < static_cast<int>(edges.size());
            ++edgeId)
        {
            const TopologyEdge& edge = edges[edgeId];

            if (edge.cellIndices.size() < 2 ||
                edge.startNodeId < 0 || edge.startNodeId >= nodeCount ||
                edge.endNodeId < 0 || edge.endNodeId >= nodeCount)
            {
                return false;
            }

            file << "<polyline fill=\"none\" stroke=\""
                << edgeColors[edgeId % colorCount]
                << "\" stroke-width=\"0.65\" points=\"";

            for (int index : edge.cellIndices)
            {
                if (index < 0 ||
                    static_cast<long long>(index) >=
                    static_cast<long long>(rowCount) * colCount)
                {
                    return false;
                }

                const int row = index / colCount;
                const int col = index % colCount;

                // SVG 的 y 轴向下，因此翻转栅格行坐标以保持北向朝上。
                file << col + 0.5 << ','
                    << rowCount - row - 0.5 << ' ';
            }

            file << "\"/>\n";

            const int middleIndex =
                edge.cellIndices[edge.cellIndices.size() / 2];
            const int middleRow = middleIndex / colCount;
            const int middleCol = middleIndex % colCount;

            file << "<text x=\"" << middleCol + 0.5
                << "\" y=\"" << rowCount - middleRow - 0.5
                << "\" font-family=\"Arial\" font-size=\"4.5\""
                << " font-weight=\"bold\" text-anchor=\"middle\""
                << " fill=\"#111111\" stroke=\"white\" stroke-width=\"1.2\""
                << " paint-order=\"stroke\">E" << edgeId
                << "</text>\n";
        }

        for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
        {
            file << "<circle cx=\"" << nodeX[nodeId]
                << "\" cy=\"" << nodeY[nodeId]
                << "\" r=\"1.5\" fill=\"#E31A1C\"/>\n";

            file << "<text x=\"" << nodeX[nodeId] + 1.8
                << "\" y=\"" << nodeY[nodeId] - 1.8
                << "\" font-family=\"Arial\" font-size=\"5\""
                << " font-weight=\"bold\" fill=\"#111111\""
                << " stroke=\"white\" stroke-width=\"1.2\""
                << " paint-order=\"stroke\">N" << nodeId
                << "</text>\n";
        }

        file << "</svg>\n";
        file.close();

        if (!file)
        {
            std::cout << "SaveTopologySvg failed: cannot write output file.\n";
            return false;
        }
    }
    catch (...)
    {
        std::cout << "SaveTopologySvg failed: processing error.\n";
        return false;
    }

    return true;
}
