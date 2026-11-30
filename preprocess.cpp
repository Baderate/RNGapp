// 本文件对单个 CSV 读取的轨迹进行预处理：
// 1. 相邻点的原始开始时间相同时，将后一个点的开始时间调整为
//    前一个点调整后的时间加 500 ms，endTimeMs 不变。
// 2. 只将通过数值和误差检查的固定解标记为 valid = true，
//    其余点标记为 false，不从原始向量中删除。
// 3. 遇到无效点、时间间隔超过 4 秒、时间差非正或速度超过 3 m/s 时
//    断开轨迹，不跨接；速度超限只断开连接，不修改端点的 valid。
// 4. 每个连续线段保留首点，后续点距最后一个保留形状点不足 5 cm 时跳过。
//
// 预处理会修改输入 points 的 startTimeMs 和 valid，
// 不修改坐标、原始顺序及来源信息。
// 返回值为分段后的折线形状点；栅格累计仍使用 points 中的全部有效点。
// 不同 CSV 分别处理，文件之间不连接。
#include "head.h"
#include "structs.h"

#include <cmath>

// 此函数对0.5s采样率的接收机数据进行调整，将相同时间的轨迹点中后者的时间改为原本时间加0.5s
void AdjustStartTimes(std::vector<RawGnssPoint>& points)
{
    if (points.empty())
    {
        std::cout << "调整时间失败：输入轨迹点为空" << std::endl;
        return;
    }

    double previousRawTimeMs = points[0].startTimeMs;

    for (int i = 1; i < points.size(); ++i)
    {
        const double currentRawTimeMs = points[i].startTimeMs;

        if (currentRawTimeMs == previousRawTimeMs)
            points[i].startTimeMs = points[i - 1].startTimeMs + 500.0;

        previousRawTimeMs = currentRawTimeMs;
    }
}

// 此函数筛选固定解并检查数值和误差指标，将符合条件的轨迹点标记为有效。
// 不删除原始轨迹点；未通过检查的点保持 valid = false。
void MarkValidPoints(std::vector<RawGnssPoint>& points)
{
    // 能接受的误差上限
    const double maxErrorM = 0.05;

    for (RawGnssPoint& point : points)
    {
        // 每次处理时先重置，避免重复调用后留下旧的有效标记。
        point.valid = false;

        // 检查是否为固定解
        if (point.solutionStatus != "FIXED")
            continue;

        // 检查坐标、精度指标、误差和时间字段是否为有限数值。
        bool numericValuesValid = true;

        for (double value : point.NEH)
            numericValuesValid &= std::isfinite(value);

        for (double value : point.BLH)
            numericValuesValid &= std::isfinite(value);

        for (double value : point.G_NEH)
            numericValuesValid &= std::isfinite(value);

        numericValuesValid &=
            std::isfinite(point.pdop) &&
            std::isfinite(point.hdop) &&
            std::isfinite(point.vdop) &&
            std::isfinite(point.rmsError) &&
            std::isfinite(point.xError) &&
            std::isfinite(point.yError) &&
            std::isfinite(point.horizontalError) &&
            std::isfinite(point.verticalError) &&
            std::isfinite(point.startTimeMs) &&
            std::isfinite(point.endTimeMs);

        if (!numericValuesValid)
            continue;

        // RMS 或水平误差为负数或超过暂定上限时，不标记为有效。
        if (point.rmsError < 0.0 ||
            point.horizontalError < 0.0 ||
            point.rmsError > maxErrorM ||
            point.horizontalError > maxErrorM)
        {
            continue;
        }

        // 通过解状态、数值和误差检查。
        point.valid = true;
    }
}

// 此函数将一条轨迹拆分为多个连续线段。
// 无效点、时间间隔超过 4 秒或相邻速度超过 3 m/s 时断开连接。
// 速度异常只断开相邻连接，不修改端点的 valid 标记。
std::vector<std::vector<RawGnssPoint>> SplitTrackSegments(const std::vector<RawGnssPoint>& points)
{
    std::vector<std::vector<RawGnssPoint>> segments;
    std::vector<RawGnssPoint> currentSegment;

    for (const RawGnssPoint& point : points)
    {
        // 无效点不进入线段，并阻止前后有效点跨接。
        if (!point.valid)
        {
            if (!currentSegment.empty())
            {
                segments.push_back(currentSegment);
                currentSegment.clear();
            }
            continue;
        }

        // 当前线段为空时，当前有效点作为线段起点。
        if (currentSegment.empty())
        {
            currentSegment.push_back(point);
            continue;
        }

        const RawGnssPoint& previousPoint = currentSegment.back();
        const double timeIntervalSeconds =
            (point.startTimeMs - previousPoint.startTimeMs) / 1000.0;

        bool shouldSplit =
            timeIntervalSeconds <= 0.0 ||
            timeIntervalSeconds > 4.0;

        // 时间间隔合适时，再检查相邻点的平面速度。
        if (!shouldSplit)
        {
            const double deltaNorth =
                point.NEH[0] - previousPoint.NEH[0];
            const double deltaEast =
                point.NEH[1] - previousPoint.NEH[1];
            const double distance =
                std::hypot(deltaNorth, deltaEast);
            const double speed =
                distance / timeIntervalSeconds;

            if (speed > 3.0)
                shouldSplit = true;
        }

        // 断开当前线段，再以当前有效点开始下一段。
        if (shouldSplit)
        {
            segments.push_back(currentSegment);
            currentSegment.clear();
        }

        currentSegment.push_back(point);
    }

    // 保存最后一段。
    if (!currentSegment.empty())
        segments.push_back(currentSegment);

    return segments;
}

// 此函数从连续线段中筛选折线形状点。
// 与上一个保留形状点的平面距离不足 5 cm 时跳过当前点。
std::vector<RawGnssPoint> SelectShapePoints(const std::vector<RawGnssPoint>& segment)
{
    std::vector<RawGnssPoint> shapePoints;

    for (const RawGnssPoint& point : segment)
    {
        // 线段首点始终作为形状点保留。
        if (shapePoints.empty())
        {
            shapePoints.push_back(point);
            continue;
        }

        const RawGnssPoint& lastShapePoint = shapePoints.back();
        const double deltaNorth =
            point.NEH[0] - lastShapePoint.NEH[0];
        const double deltaEast =
            point.NEH[1] - lastShapePoint.NEH[1];
        const double distance =
            std::hypot(deltaNorth, deltaEast);

        // 不足 5 cm 时不新增形状点。
        if (distance < 0.05)
            continue;

        shapePoints.push_back(point);
    }

    return shapePoints;
}

// 此函数完成单条轨迹的预处理，返回分段后的形状点。
// 输入 points 中的开始时间和 valid 会被调整，原始采样点不会删除。
std::vector<std::vector<RawGnssPoint>> PreprocessTrack(std::vector<RawGnssPoint>& points)
{
    // 按采样间隔调整重复的开始时间。
    AdjustStartTimes(points);

    // 检查解状态、数值和误差，设置每个点的 valid。
    MarkValidPoints(points);

    // 根据无效点、时间间隔和速度异常拆分线段。
    const std::vector<std::vector<RawGnssPoint>> segments =
        SplitTrackSegments(points);

    // 对每个线段筛选形状点。
    std::vector<std::vector<RawGnssPoint>> shapeSegments;

    for (const std::vector<RawGnssPoint>& segment : segments)
        shapeSegments.push_back(SelectShapePoints(segment));

    return shapeSegments;
}