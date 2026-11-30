#include "head.h"

// 对二值覆盖栅格进行一次 5×5 方形膨胀。
// inputCoverage 为输入，dilatedCoverage 为输出，尺寸均为 rowCount × colCount。
// 两个数组由调用方分配，必须使用完全独立的存储空间。
// 输入只读取，输出会先清零。
// 参数无效时返回 false，不修改输出；成功返回 true。
// 本函数不分配或释放内存，也不负责补边。
// 用于闭运算时，调用方应预先在原图四周补两格 0。
static bool DilateCoverage(
    const int* const* inputCoverage,
    int rowCount, int colCount,
    int** dilatedCoverage)
{
    if (inputCoverage == nullptr ||
        dilatedCoverage == nullptr ||
        rowCount <= 0 || colCount <= 0 ||
        inputCoverage == dilatedCoverage)
    {
        return false;
    }

    // 在写入之前，检查全部行指针。
    for (int row = 0; row < rowCount; ++row)
    {
        if (inputCoverage[row] == nullptr ||
            dilatedCoverage[row] == nullptr)
        {
            return false;
        }
    }

    // 每次调用都重新生成结果。
    for (int row = 0; row < rowCount; ++row)
    {
        for (int col = 0; col < colCount; ++col)
            dilatedCoverage[row][col] = 0;
    }

    for (int row = 0; row < rowCount; ++row)
    {
        for (int col = 0; col < colCount; ++col)
        {
            if (inputCoverage[row][col] != 1)
                continue;

            // 将以当前格为中心的 5×5 邻域标记为 1。
            for (int dr = -2; dr <= 2; ++dr)
            {
                const int nextRow = row + dr;

                if (nextRow < 0 || nextRow >= rowCount)
                    continue;

                for (int dc = -2; dc <= 2; ++dc)
                {
                    const int nextCol = col + dc;

                    if (nextCol < 0 || nextCol >= colCount)
                        continue;

                    dilatedCoverage[nextRow][nextCol] = 1;
                }
            }
        }
    }

    return true;
}

// 对二值覆盖栅格进行一次 5×5 方形腐蚀。
// inputCoverage 为输入，erodedCoverage 为输出，尺寸均为 rowCount × colCount。
// 两个数组由调用方分配，必须使用完全独立的存储空间。
// 输入只读取，输出全部重写，不需要提前清零。
// 参数无效时返回 false，不修改输出；成功返回 true。
// 本函数不分配或释放内存；数组范围之外按 0 处理。
static bool ErodeCoverage(
    const int* const* inputCoverage,
    int rowCount, int colCount,
    int** erodedCoverage)
{
    if (inputCoverage == nullptr ||
        erodedCoverage == nullptr ||
        rowCount <= 0 || colCount <= 0 ||
        inputCoverage == erodedCoverage)
    {
        return false;
    }

    // 在写入之前，检查全部行指针。
    for (int row = 0; row < rowCount; ++row)
    {
        if (inputCoverage[row] == nullptr ||
            erodedCoverage[row] == nullptr)
        {
            return false;
        }
    }

    for (int row = 0; row < rowCount; ++row)
    {
        for (int col = 0; col < colCount; ++col)
        {
            bool keepCovered = true;

            // 5×5 邻域内全部为 1，当前格才保留为 1。
            for (int dr = -2; dr <= 2; ++dr)
            {
                const int nextRow = row + dr;

                // 邻域超出数组范围，按背景 0 处理。
                if (nextRow < 0 || nextRow >= rowCount)
                {
                    keepCovered = false;
                    break;
                }

                for (int dc = -2; dc <= 2; ++dc)
                {
                    const int nextCol = col + dc;

                    if (nextCol < 0 || nextCol >= colCount)
                    {
                        keepCovered = false;
                        break;
                    }

                    if (inputCoverage[nextRow][nextCol] != 1)
                    {
                        keepCovered = false;
                        break;
                    }
                }

                // 已发现背景格，不再检查剩余邻域。
                if (!keepCovered)
                    break;
            }

            erodedCoverage[row][col] = keepCovered ? 1 : 0;
        }
    }

    return true;
}


// 对原始道路覆盖栅格进行一次 5×5 方形闭运算。
// roadCoverage 为输入，尺寸为 rowCount × colCount，不修改。
// closedCoverage 返回相同尺寸的处理结果，调用前必须为 nullptr。
// 内部先补两格 0，再依次膨胀、腐蚀，最后裁回原尺寸。
// 行列数加 4 后应仍在 int 范围内。
// 成功返回 true，结果由调用方逐行 delete[]，再释放行指针数组。
// 失败返回 false，释放本次分配的全部内存，不改变输出指针。
bool CloseRoadCoverage(
    const int* const* roadCoverage,
    int rowCount, int colCount,
    int**& closedCoverage)
{
    if (roadCoverage == nullptr ||
        closedCoverage != nullptr ||
        rowCount <= 0 || colCount <= 0)
    {
        std::cout << "CloseRoadCoverage failed: invalid input or output.\n";
        return false;
    }

    // 在分配内存前，检查输入数组的全部行指针。
    for (int row = 0; row < rowCount; ++row)
    {
        if (roadCoverage[row] == nullptr)
        {
            std::cout << "CloseRoadCoverage failed: null grid row.\n";
            return false;
        }
    }

    const int paddedRows = rowCount + 4;
    const int paddedCols = colCount + 4;

    int** paddedCoverage = nullptr;
    int** dilatedCoverage = nullptr;
    int** result = nullptr;
    bool succeeded = true;

    try
    {
        // 行指针初始化为 nullptr，便于部分分配失败后清理。
        paddedCoverage = new int* [paddedRows] {};
        dilatedCoverage = new int* [paddedRows] {};
        result = new int* [rowCount] {};

        for (int row = 0; row < paddedRows; ++row)
        {
            paddedCoverage[row] = new int[paddedCols] {};
            dilatedCoverage[row] = new int[paddedCols];
        }

        for (int row = 0; row < rowCount; ++row)
            result[row] = new int[colCount];
    }
    catch (...)
    {
        std::cout << "CloseRoadCoverage failed: memory allocation failed.\n";
        succeeded = false;
    }

    if (succeeded)
    {
        // 原图向内偏移两格复制，外围保持为 0。
        for (int row = 0; row < rowCount; ++row)
        {
            for (int col = 0; col < colCount; ++col)
            {
                paddedCoverage[row + 2][col + 2] =
                    roadCoverage[row][col];
            }
        }

        if (!DilateCoverage(
            paddedCoverage, paddedRows, paddedCols,
            dilatedCoverage))
        {
            std::cout << "DilateCoverage failed.\n";
            succeeded = false;
        }
    }

    if (succeeded)
    {
        // 复用补边数组存放腐蚀结果，输入和输出仍为独立数组。
        if (!ErodeCoverage(
            dilatedCoverage, paddedRows, paddedCols,
            paddedCoverage))
        {
            std::cout << "ErodeCoverage failed.\n";
            succeeded = false;
        }
    }

    if (succeeded)
    {
        // 去掉外围补边，恢复原图尺寸和行列对应关系。
        for (int row = 0; row < rowCount; ++row)
        {
            for (int col = 0; col < colCount; ++col)
            {
                result[row][col] =
                    paddedCoverage[row + 2][col + 2];
            }
        }
    }

    // 无论成功与否，都释放两个临时数组。
    for (int row = 0; row < paddedRows; ++row)
    {
        if (paddedCoverage != nullptr)
            delete[] paddedCoverage[row];

        if (dilatedCoverage != nullptr)
            delete[] dilatedCoverage[row];
    }

    delete[] paddedCoverage;
    delete[] dilatedCoverage;

    if (!succeeded)
    {
        // 失败时释放结果数组，不向调用方返回部分结果。
        if (result != nullptr)
        {
            for (int row = 0; row < rowCount; ++row)
                delete[] result[row];
        }

        delete[] result;
        return false;
    }

    closedCoverage = result;
    return true;
}