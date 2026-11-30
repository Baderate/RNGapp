#include "head.h"

// 执行 Zhang–Suen 细化的一个子步骤。
// skeleton 为已补一格背景的二值工作数组，本函数会修改它。
// deleteMarks 为同尺寸、独立分配的标记数组，不需要提前清零。
// pass 必须为 0 或 1；数组及尺寸由阶段主函数保证有效。
// 先标记再统一删除，返回本次是否删除了格子，不表示成功或失败。
// 本函数不分配或释放内存，外围一圈不参与删除。
static bool ThinOnePass(
    int** skeleton,
    int rowCount, int colCount,
    int pass,
    int** deleteMarks)
{
    // 清除上一个子步骤留下的删除标记。
    for (int row = 0; row < rowCount; ++row)
    {
        for (int col = 0; col < colCount; ++col)
            deleteMarks[row][col] = 0;
    }

    bool changed = false;

    for (int row = 1; row < rowCount - 1; ++row)
    {
        for (int col = 1; col < colCount - 1; ++col)
        {
            if (skeleton[row][col] != 1)
                continue;

            // 当前栅格行号增大为北，列号增大为东。
            // 从北侧开始，顺时针读取八邻域。
            const int p2 = skeleton[row + 1][col];
            const int p3 = skeleton[row + 1][col + 1];
            const int p4 = skeleton[row][col + 1];
            const int p5 = skeleton[row - 1][col + 1];
            const int p6 = skeleton[row - 1][col];
            const int p7 = skeleton[row - 1][col - 1];
            const int p8 = skeleton[row][col - 1];
            const int p9 = skeleton[row + 1][col - 1];

            // 覆盖邻格数量必须在 2 到 6 之间。
            // 只有一个邻格的端点不会在此被删除。
            const int neighborCount =
                p2 + p3 + p4 + p5 + p6 + p7 + p8 + p9;

            if (neighborCount < 2 || neighborCount > 6)
                continue;

            // 统计环绕一周时，0 -> 1 的跳变次数。
            const int neighbors[9] =
            {
                p2, p3, p4, p5, p6, p7, p8, p9, p2
            };

            int transitionCount = 0;

            for (int i = 0; i < 8; ++i)
            {
                if (neighbors[i] == 0 && neighbors[i + 1] == 1)
                    ++transitionCount;
            }

            if (transitionCount != 1)
                continue;

            // 两个子步骤使用不同的方向约束。
            if (pass == 0)
            {
                if (p2 * p4 * p6 != 0 ||
                    p4 * p6 * p8 != 0)
                {
                    continue;
                }
            }
            else
            {
                if (p2 * p4 * p8 != 0 ||
                    p2 * p6 * p8 != 0)
                {
                    continue;
                }
            }

            deleteMarks[row][col] = 1;
            changed = true;
        }
    }

    // 所有判断完成后再统一删除，避免扫描顺序影响结果。
    for (int row = 1; row < rowCount - 1; ++row)
    {
        for (int col = 1; col < colCount - 1; ++col)
        {
            if (deleteMarks[row][col] == 1)
                skeleton[row][col] = 0;
        }
    }

    return changed;
}

// 将闭运算后的二值覆盖栅格细化为骨架。
// closedCoverage 为输入，尺寸为 rowCount × colCount，只允许 0、1。
// skeleton 返回相同尺寸的结果，调用前必须为 nullptr。
// 输入不修改；内部补一格背景，反复执行两个细化子步骤直到稳定。
// 行列数加 2 后应仍在 int 范围内。
// 成功返回 true，由调用方逐行 delete[]，再释放结果行指针数组。
// 失败返回 false，释放本次分配的内存，不改变输出指针。
bool GenerateSkeleton(
    const int* const* closedCoverage,
    int rowCount, int colCount,
    int**& skeleton)
{
    if (closedCoverage == nullptr ||
        skeleton != nullptr ||
        rowCount <= 0 || colCount <= 0)
    {
        std::cout << "GenerateSkeleton failed: invalid input or output.\n";
        return false;
    }

    // 在分配内存前检查输入行指针和二值内容。
    for (int row = 0; row < rowCount; ++row)
    {
        if (closedCoverage[row] == nullptr)
        {
            std::cout << "GenerateSkeleton failed: null grid row.\n";
            return false;
        }

        for (int col = 0; col < colCount; ++col)
        {
            if (closedCoverage[row][col] != 0 &&
                closedCoverage[row][col] != 1)
            {
                std::cout << "GenerateSkeleton failed: input is not binary.\n";
                return false;
            }
        }
    }

    const int paddedRows = rowCount + 2;
    const int paddedCols = colCount + 2;

    int** work = nullptr;
    int** deleteMarks = nullptr;
    int** result = nullptr;
    bool succeeded = true;

    try
    {
        // 行指针清零，保证部分分配失败后仍可安全释放。
        work = new int* [paddedRows] {};
        deleteMarks = new int* [paddedRows] {};
        result = new int* [rowCount] {};

        for (int row = 0; row < paddedRows; ++row)
        {
            work[row] = new int[paddedCols] {};
            deleteMarks[row] = new int[paddedCols];
        }

        for (int row = 0; row < rowCount; ++row)
            result[row] = new int[colCount];
    }
    catch (...)
    {
        std::cout << "GenerateSkeleton failed: memory allocation failed.\n";
        succeeded = false;
    }

    if (succeeded)
    {
        // 复制原图，外围一圈保持为 0。
        // 原图边缘格也因此具有完整的八邻域，可以参与细化。
        for (int row = 0; row < rowCount; ++row)
        {
            for (int col = 0; col < colCount; ++col)
                work[row + 1][col + 1] = closedCoverage[row][col];
        }

        bool changed = false;

        do
        {
            // 两个子步骤都必须执行，不能用短路表达式合并调用。
            const bool changedFirst = ThinOnePass(
                work, paddedRows, paddedCols, 0, deleteMarks);

            const bool changedSecond = ThinOnePass(
                work, paddedRows, paddedCols, 1, deleteMarks);

            changed = changedFirst || changedSecond;
        } while (changed);

        // 去掉补边，结果行列位置与原始覆盖图保持一致。
        for (int row = 0; row < rowCount; ++row)
        {
            for (int col = 0; col < colCount; ++col)
                result[row][col] = work[row + 1][col + 1];
        }
    }

    // 成功或失败，都释放工作数组和删除标记数组。
    for (int row = 0; row < paddedRows; ++row)
    {
        if (work != nullptr)
            delete[] work[row];

        if (deleteMarks != nullptr)
            delete[] deleteMarks[row];
    }

    delete[] work;
    delete[] deleteMarks;

    if (!succeeded)
    {
        if (result != nullptr)
        {
            for (int row = 0; row < rowCount; ++row)
                delete[] result[row];
        }

        delete[] result;
        return false;
    }

    skeleton = result;
    return true;
}