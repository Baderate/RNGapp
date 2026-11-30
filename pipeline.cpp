#include "pipeline.h"
#include "head.h"
#include <chrono>
#include <fstream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <streambuf>

namespace fs = std::filesystem;

std::string PathUtf8(const fs::path& path)
{
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
}

const std::vector<std::string>& OutputFileNames()
{
    static const std::vector<std::string> names = {
        "road_network.csv", "road_network.json", "road_nodes.csv", "road_edges.csv",
        "road_edge_points.csv", "road_coverage.bmp", "road_coverage_closed.bmp",
        "road_skeleton.bmp", "road_topology.svg", "road_edges_simplified.csv",
        "road_edge_points_simplified.csv", "road_geometry_comparison.svg",
        "road_track_fit_points.csv", "road_track_fit_summary.csv"
    };
    return names;
}

namespace
{
    void Require(bool ok, const std::string& message)
    {
        if (!ok) throw std::runtime_error(message);
    }

    struct Grids
    {
        int rows = 0, cols = 0;
        int** counts = nullptr;
        int** coverage = nullptr;
        int** closed = nullptr;
        int** skeleton = nullptr;
        ~Grids()
        {
            for (int** grid : {counts, coverage, closed, skeleton})
            {
                if (!grid) continue;
                for (int row = 0; row < rows; ++row) delete[] grid[row];
                delete[] grid;
            }
        }
    };

    // Capture existing algorithm diagnostics without changing their logic.
    class DiagnosticCapture : public std::streambuf
    {
        std::streambuf* old_;
        std::string line_;
        std::function<void(const std::string&)> emit_;
        int_type overflow(int_type ch) override
        {
            if (!traits_type::eq_int_type(ch, traits_type::eof()))
            {
                char c = traits_type::to_char_type(ch);
                if (c == '\n') { emit_(line_); line_.clear(); }
                else if (c != '\r') line_ += c;
            }
            return traits_type::not_eof(ch);
        }
        int sync() override { return 0; }
    public:
        explicit DiagnosticCapture(std::function<void(const std::string&)> emit)
            : old_(std::cout.rdbuf()), emit_(std::move(emit)) { std::cout.rdbuf(this); }
        ~DiagnosticCapture()
        {
            std::cout.rdbuf(old_);
            if (!line_.empty()) emit_(line_);
        }
    };

    struct StagingDirectory
    {
        fs::path path;
        fs::path parent;
        bool preserve = false;
        explicit StagingDirectory(const fs::path& output) : parent(output)
        {
            const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
            for (int attempt = 0; attempt < 100; ++attempt)
            {
                path = parent / (".rng-run-" + std::to_string(tick) + "-" + std::to_string(attempt));
                if (fs::create_directory(path)) return;
            }
            throw std::runtime_error("无法创建本次运行的临时输出目录");
        }
        ~StagingDirectory()
        {
            // Delete only the unique child directory owned by this invocation.
            if (!preserve && path.parent_path() == parent)
            {
                std::error_code ignored;
                fs::remove_all(path, ignored);
            }
        }
    };

    void Publish(StagingDirectory& stage, const fs::path& output)
    {
        // Validate the complete set before moving anything.
        for (const auto& name : OutputFileNames())
        {
            Require(fs::is_regular_file(stage.path / name) && fs::file_size(stage.path / name) > 0,
                "输出文件缺失或为空：" + name);
            Require(!fs::exists(output / name) || fs::is_regular_file(output / name),
                "目标输出名称被非普通文件占用：" + name);
        }
        const auto backup = stage.path / "backup";
        fs::create_directory(backup);
        std::vector<std::string> saved, published;
        try
        {
            for (const auto& name : OutputFileNames())
            {
                if (fs::exists(output / name))
                {
                    fs::rename(output / name, backup / name);
                    saved.push_back(name);
                }
                fs::rename(stage.path / name, output / name);
                published.push_back(name);
            }
        }
        catch (...)
        {
            bool restored = true;
            for (const auto& name : published)
            {
                std::error_code error;
                fs::remove(output / name, error);
                restored &= !error;
            }
            for (const auto& name : saved)
            {
                std::error_code error;
                fs::rename(backup / name, output / name, error);
                restored &= !error;
            }
            if (!restored)
            {
                stage.preserve = true;
                throw std::runtime_error("保存失败且部分旧文件未能恢复，备份保留在：" + PathUtf8(backup));
            }
            throw std::runtime_error("无法保存结果（可能文件正被占用）；已恢复原有输出文件");
        }
    }
}

GenerationResult RunGeneration(const std::vector<fs::path>& inputs, const fs::path& output,
    const ProgressCallback& progress)
{
    // std::cout is process-global; generation jobs must not overlap.
    static std::mutex generationMutex;
    std::lock_guard<std::mutex> jobLock(generationMutex);
    GenerationResult result;
    int percent = 0;
    std::string stageName = "准备";
    auto emit = [&](const std::string& message)
    {
        // A presentation callback must not break algorithm execution or cleanup.
        if (progress) { try { progress({percent, stageName, message}); } catch (...) {} }
    };
    auto stage = [&](int value, const std::string& name)
    {
        percent = value; stageName = name; emit(name);
    };
    DiagnosticCapture diagnostics(emit);
    try
    {
        Require(!inputs.empty(), "请先添加至少一个接收机 CSV 文件");
        Require(!output.empty(), "请选择输出文件夹");
        const fs::path destination = fs::absolute(output).lexically_normal();
        fs::create_directories(destination);
        Require(fs::is_directory(destination), "输出路径不是文件夹");
        for (const auto& input : inputs)
        {
            Require(fs::is_regular_file(input), "输入文件不存在或不可读取：" + PathUtf8(input));
            for (const auto& name : OutputFileNames())
            {
                if (fs::exists(destination / name))
                    Require(!fs::equivalent(input, destination / name),
                        "输出文件会覆盖输入 CSV，请选择其他输出文件夹：" + PathUtf8(input));
            }
        }
        StagingDirectory staging(destination);
        auto path = [&](const char* name) { return PathUtf8(staging.path / name); };
        constexpr double cellSize = 0.2;
        constexpr double simplifyTolerance = 0.1;
        std::vector<std::vector<RawGnssPoint>> tracks(inputs.size());
        std::vector<std::vector<std::vector<RawGnssPoint>>> shapeSegments(inputs.size());
        long long totalValid = 0;
        for (size_t i = 0; i < inputs.size(); ++i)
        {
            stage(5 + static_cast<int>(20 * i / inputs.size()), "读取和预处理 " +
                std::to_string(i + 1) + "/" + std::to_string(inputs.size()));
            emit(PathUtf8(inputs[i]));
            tracks[i] = ReadCSVFile(PathUtf8(inputs[i]));
            // Each file is processed separately; no concatenation of raw tracks or segments.
            shapeSegments[i] = PreprocessTrack(tracks[i]);
            size_t valid = 0;
            for (const auto& point : tracks[i]) if (point.valid) ++valid;
            totalValid += valid;
            Require(valid > 0, "文件没有符合现有预处理规则的有效点：" + PathUtf8(inputs[i]));
            emit("原始点 " + std::to_string(tracks[i].size()) + "，有效点 " +
                std::to_string(valid) + "，分段 " + std::to_string(shapeSegments[i].size()));
        }

        Grids grid;
        double originNorth = 0, originEast = 0;
        stage(28, "生成共同覆盖栅格");
        Require(GenerateCommonGrid(tracks, shapeSegments, cellSize, originNorth, originEast,
            grid.rows, grid.cols, grid.counts, grid.coverage), "GenerateCommonGrid：生成栅格失败");
        long long counted = 0;
        for (int row = 0; row < grid.rows; ++row)
            for (int col = 0; col < grid.cols; ++col) counted += grid.counts[row][col];
        Require(counted == totalValid, "有效采样点计数检查失败");
        emit("栅格 " + std::to_string(grid.rows) + " × " + std::to_string(grid.cols) +
            "，采样点计数检查通过：" + std::to_string(counted));
        Require(SaveCoverageImage(grid.coverage, grid.rows, grid.cols, path("road_coverage.bmp")),
            "保存覆盖 BMP 失败");

        stage(40, "5×5 闭运算");
        Require(CloseRoadCoverage(grid.coverage, grid.rows, grid.cols, grid.closed), "5×5 闭运算失败");
        Require(SaveCoverageImage(grid.closed, grid.rows, grid.cols, path("road_coverage_closed.bmp")),
            "保存闭运算 BMP 失败");

        stage(52, "骨架细化");
        Require(GenerateSkeleton(grid.closed, grid.rows, grid.cols, grid.skeleton), "骨架细化失败");
        long long closedCount = 0, skeletonCount = 0;
        bool binary = true, subset = true;
        for (int row = 0; row < grid.rows; ++row)
            for (int col = 0; col < grid.cols; ++col)
            {
                int value = grid.skeleton[row][col];
                closedCount += grid.closed[row][col] == 1;
                binary &= value == 0 || value == 1;
                if (value == 1) { ++skeletonCount; subset &= grid.closed[row][col] == 1; }
            }
        Require(binary && subset && (closedCount == 0 || skeletonCount > 0), "骨架二值/子集/非空检查失败");
        Require(SaveCoverageImage(grid.skeleton, grid.rows, grid.cols, path("road_skeleton.bmp")),
            "保存骨架 BMP 失败");

        stage(64, "提取路网拓扑");
        std::vector<std::vector<int>> nodeIds;
        std::vector<TopologyNode> nodes;
        std::vector<TopologyEdge> edges;
        Require(AnalyzeSkeletonTopology(grid.skeleton, grid.rows, grid.cols, cellSize, nodeIds, edges),
            "AnalyzeSkeletonTopology：拓扑提取失败");
        std::vector<const int*> nodeRows;
        int nodeCount = 0;
        for (const auto& row : nodeIds)
        {
            nodeRows.push_back(row.data());
            for (int id : row) if (id >= nodeCount) nodeCount = id + 1;
        }
        Require(SaveTopologySvg(nodeRows.data(), grid.rows, grid.cols, nodeCount, edges, path("road_topology.svg")),
            "保存拓扑 SVG 失败");

        stage(74, "恢复坐标并导出路网");
        Require(RestoreTopologyCoordinates(grid.skeleton, nodeIds, grid.rows, grid.cols,
            originNorth, originEast, cellSize, nodes, edges), "恢复拓扑坐标失败");
        Require(SaveTopologyCsv(nodes, edges, grid.cols, path("road_nodes.csv"), path("road_edges.csv"),
            path("road_edge_points.csv")), "保存节点/边 CSV 失败");
        Require(SaveRoadNetworkJson(nodes, edges, grid.cols, path("road_network.json")), "保存路网 JSON 失败");
        Require(SaveRoadNetworkCsv(edges, grid.cols, path("road_network.csv")), "保存路网 CSV 失败");

        stage(84, "导出几何简化结果");
        std::vector<SimplifiedEdge> simplified;
        Require(SimplifyTopologyEdges(edges, simplifyTolerance, simplified), "几何简化失败");
        Require(SaveSimplifiedTopology(nodes, edges, simplified, simplifyTolerance,
            path("road_edges_simplified.csv"), path("road_edge_points_simplified.csv"),
            path("road_geometry_comparison.svg")), "保存几何结果失败");

        stage(91, "验证轨迹与路网贴合度");
        std::vector<TrackFitPoint> fitPoints;
        std::vector<TrackFitSummary> summaries;
        Require(ValidateTrackFit(shapeSegments, edges, fitPoints, summaries), "轨迹贴合度验证失败");
        Require(SaveTrackFitCsv(fitPoints, summaries, path("road_track_fit_points.csv"),
            path("road_track_fit_summary.csv")), "保存验证 CSV 失败");
        emit("路网节点 " + std::to_string(nodes.size()) + "，边 " + std::to_string(edges.size()));
        stage(98, "保存结果文件");
        Publish(staging, destination);
        for (const auto& name : OutputFileNames()) result.files.push_back(destination / name);
        result.succeeded = true;
        stage(100, "生成完成");
    }
    catch (const fs::filesystem_error& error)
    {
        result.error = "文件访问失败：" + error.code().message();
        if (!error.path1().empty()) result.error += "\n" + PathUtf8(error.path1());
        if (!error.path2().empty()) result.error += "\n" + PathUtf8(error.path2());
    }
    catch (const std::exception& error) { result.error = error.what(); }
    catch (...) { result.error = "发生未知错误，本次生成未完成"; }
    if (!result.succeeded) { stageName = "生成失败"; emit(result.error); }
    return result;
}
