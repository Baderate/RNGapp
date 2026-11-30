#include "../head.h"
#include "../gui_layout.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>

static void Require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

int main()
{
    namespace fs = std::filesystem;
    try
    {
        bool rejected = false;
        try { ReadCSVFile("tests/work/does-not-exist.csv"); }
        catch (const std::exception&) { rejected = true; }
        Require(rejected, "FAIL: missing CSV must raise an error, not return an empty track");

        fs::create_directories("tests/work");
        { std::ofstream f("tests/work/short.csv"); f << "header\n1,2,3\n"; }
        rejected = false;
        try { ReadCSVFile("tests/work/short.csv"); }
        catch (const std::exception& ex)
        {
            rejected = std::string(ex.what()).find(":2:") != std::string::npos;
        }
        Require(rejected, "FAIL: malformed CSV must report source line 2");

        std::vector<std::string> fields(50, "0");
        fields[6] = "30 00 00 N"; fields[7] = "120 00 00 E";
        fields[21] = "\xB9\xCC\xB6\xA8";
        fields[39] = fields[40] = "2026-11-06 15:39:19";
        const fs::path chinese = fs::path(L"tests/work/接收机轨迹.csv");
        {
            std::ofstream f(chinese); f << "header\n";
            for (size_t i = 0; i < fields.size(); ++i) f << (i ? "," : "") << fields[i];
            f << '\n';
        }
        const auto u8 = chinese.u8string();
        auto points = ReadCSVFile(std::string(u8.begin(), u8.end()));
        Require(points.size() == 1 && points[0].solutionStatus == "FIXED", "FAIL: Chinese CSV path / legacy FIXED parsing");
        auto shape = PreprocessTrack(points);
        Require(points[0].valid && shape.size() == 1, "FAIL: existing valid point rule changed");

        // Two separate short tracks: joining file endpoints would incorrectly cover the middle.
        RawGnssPoint a{}, b{}, c{}, d{};
        a.valid = b.valid = c.valid = d.valid = true;
        a.NEH[1] = 0; b.NEH[1] = 1; c.NEH[1] = 9; d.NEH[1] = 10;
        std::vector<std::vector<RawGnssPoint>> tracks{{a, b}, {c, d}};
        std::vector<std::vector<std::vector<RawGnssPoint>>> segments{{{a, b}}, {{c, d}}};
        double north = 0, east = 0; int rows = 0, cols = 0;
        int** counts = nullptr; int** coverage = nullptr;
        Require(GenerateCommonGrid(tracks, segments, .2, north, east, rows, cols, counts, coverage), "FAIL: independent grid");
        const int middle = static_cast<int>((5.0 - east) / .2);
        bool emptyGap = true;
        for (int row = 0; row < rows; ++row)
        {
            emptyGap &= coverage[row][middle] == 0;
            delete[] counts[row]; delete[] coverage[row];
        }
        delete[] counts; delete[] coverage;
        Require(emptyGap, "FAIL: separate files have been connected");
        auto compact = MakeGuiVerticalLayout(600);
        Require(compact.bottomHeight >= 100 && compact.bottomTop + compact.bottomHeight <= 600,
            "FAIL: logs/results must remain accessible in a 600-DIP client area");

        fields[3] = "123garbage";
        {
            std::ofstream f("tests/work/bad-number.csv"); f << "header\n";
            for (size_t i = 0; i < fields.size(); ++i) f << (i ? "," : "") << fields[i];
        }
        rejected = false;
        try { ReadCSVFile("tests/work/bad-number.csv"); }
        catch (const std::exception& ex) { rejected = std::string(ex.what()).find(":2:") != std::string::npos; }
        Require(rejected, "FAIL: corrupted numeric token must not be silently accepted");
        std::cout << "PASS: missing input, malformed line, Unicode path, preprocessing, independent tracks\n";
        return 0;
    }
    catch (const std::exception& ex) { std::cerr << ex.what() << '\n'; return 1; }
}
