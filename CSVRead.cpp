// 本文件对接收机的CSV文件进行读取

#include <iostream>
#include <fstream>
#include <cmath>
#include <vector>
#include <string>
#include <sstream>
#include <iomanip>
#include <filesystem>
#include <cctype>
#include <type_traits>

#include "structs.h"

using namespace  std;

// Check CSV numeric tokens fully; the existing validity thresholds stay in preprocess.cpp.
template<typename T>
static T ParseNumber(const std::string& text)
{
    std::size_t consumed = 0;
    T value;
    if constexpr (std::is_same_v<T, double>) value = std::stod(text, &consumed);
    else value = std::stoi(text, &consumed);
    while (consumed < text.size() && std::isspace(static_cast<unsigned char>(text[consumed]))) ++consumed;
    if (consumed != text.size()) throw std::runtime_error("数值字段含有多余字符：" + text);
    return value;
}

// 将接收机输出的度、分、秒格式经纬度转换为十进制度。
// 北纬和东经返回正值，南纬和西经返回负值。
double DmsToDecimalDegrees(const std::string& text)
{
    double parts[3]{};
    int partCount = 0;

    // 从度分秒文本中依次提取度、分、秒三个数值
    for (std::size_t i = 0; i < text.size();)
    {
        if (!std::isdigit(static_cast<unsigned char>(text[i])) &&
            text[i] != '.')
        {
            ++i;
            continue;
        }

        const std::size_t begin = i;

        while (i < text.size() &&
            (std::isdigit(static_cast<unsigned char>(text[i])) ||
                text[i] == '.'))
        {
            ++i;
        }

        if (partCount >= 3)
            throw std::runtime_error("度分秒格式错误：" + text);

        parts[partCount++] = std::stod(text.substr(begin, i - begin));
    }

    if (partCount != 3)
        throw std::runtime_error("度分秒格式错误：" + text);

    char direction = '\0';

    for (char ch : text)
    {
        if (ch == 'N' || ch == 'S' || ch == 'E' || ch == 'W')
            direction = ch;
    }

    if (direction == '\0' || parts[1] >= 60.0 || parts[2] >= 60.0)
        throw std::runtime_error("度分秒数值或方向无效：" + text);

    double degrees = parts[0] + parts[1] / 60.0 + parts[2] / 3600.0;

    if (direction == 'S' || direction == 'W')
        degrees = -degrees;

    if ((direction == 'N' || direction == 'S') && std::abs(degrees) > 90.0)
        throw std::runtime_error("纬度超出范围：" + text);

    if ((direction == 'E' || direction == 'W') && std::abs(degrees) > 180.0)
        throw std::runtime_error("经度超出范围：" + text);

    return degrees;
}

// 将 CSV 中的北京时间转换为 UTC Unix 毫秒时间戳。
// CSV 时间精确到秒，因此返回的毫秒值末三位为 000。
double BeijingTimeToUtcUnixMs(const std::string& text)
{
    std::tm timeParts{};
    std::istringstream input(text);

    input >> std::get_time(&timeParts, "%Y-%m-%d %H:%M:%S");

    if (input.fail())
        throw std::runtime_error("时间格式错误：" + text);

    // Visual Studio CRT：将 tm 按 UTC 解释为 Unix 秒数
    const __time64_t fieldsAsUtc = _mkgmtime64(&timeParts);

    if (fieldsAsUtc == -1)
        throw std::runtime_error("无法转换时间：" + text);

    // CSV 中的时间是北京时间（UTC+8），转换到 UTC 需减去 8 小时
    constexpr std::int64_t beijingOffsetSeconds = 8 * 60 * 60;
    const std::int64_t utcSeconds =
        static_cast<std::int64_t>(fieldsAsUtc) - beijingOffsetSeconds;

    // CSV 时间精确到秒，因此毫秒位为 000
    return static_cast<double>(utcSeconds) * 1000.0;
}


std::vector<RawGnssPoint> ReadCSVFile(const std::string& filePath)
{
    std::vector<RawGnssPoint> points;
    std::ifstream file(std::filesystem::path(std::u8string(filePath.begin(), filePath.end())));
    if (!file.is_open())
        throw std::runtime_error(filePath + ": 无法打开 CSV 文件");
    std::string line;

    // 跳过表头
    std::getline(file, line);

    int sourceLine = 1;

    while (std::getline(file, line))
    {
        ++sourceLine;

        try
        {

            std::stringstream lineStream(line);
            std::string field;
            std::vector<std::string> fields;

            while (std::getline(lineStream, field, ','))
            {
                fields.push_back(field);
            }

            if (fields.size() < 50)
                throw std::runtime_error("CSV 列数不足，需要至少 50 列");

            RawGnssPoint point;

            point.NEH[0] = ParseNumber<double>(fields[3]);
            point.NEH[1] = ParseNumber<double>(fields[4]);
            point.NEH[2] = ParseNumber<double>(fields[5]);

            point.BLH[0] = DmsToDecimalDegrees(fields[6]);
            point.BLH[1] = DmsToDecimalDegrees(fields[7]);
            point.BLH[2] = ParseNumber<double>(fields[8]);

            point.pdop = ParseNumber<double>(fields[15]);
            point.hdop = ParseNumber<double>(fields[16]);
            point.vdop = ParseNumber<double>(fields[17]);

            point.observedSatellites = ParseNumber<int>(fields[18]);
            point.usedSatellites = ParseNumber<int>(fields[19]);

            if (fields[21] == "\xB9\xCC\xB6\xA8" || fields[21] == "固定")
                point.solutionStatus = "FIXED";
            else if (fields[21] == "\xB8\xA1\xB6\xAF" || fields[21] == "浮动")
                point.solutionStatus = "FLOAT";
            else
                point.solutionStatus = "OTHER";

            point.rmsError = ParseNumber<double>(fields[22]);
            point.xError = ParseNumber<double>(fields[23]);
            point.yError = ParseNumber<double>(fields[24]);
            point.horizontalError = ParseNumber<double>(fields[25]);
            point.verticalError = ParseNumber<double>(fields[26]);

            point.startTimeMs = BeijingTimeToUtcUnixMs(fields[39]);
            point.endTimeMs = BeijingTimeToUtcUnixMs(fields[40]);

            point.G_NEH[0] = ParseNumber<double>(fields[47]);
            point.G_NEH[1] = ParseNumber<double>(fields[48]);
            point.G_NEH[2] = ParseNumber<double>(fields[49]);

            point.valid = false;
            point.sourceFile = filePath;
            point.sourceLine = sourceLine;

            points.push_back(point);
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(filePath + ":" +
                std::to_string(sourceLine) + ": " + error.what());
        }
    }

    if (file.bad())
        throw std::runtime_error(filePath + ": 读取 CSV 失败");
    if (points.empty())
        throw std::runtime_error(filePath + ": CSV 没有轨迹数据行");

    return points;
}
