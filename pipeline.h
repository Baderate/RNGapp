#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

struct GenerationProgress
{
    int percent = 0;
    std::string stage;   // UTF-8
    std::string message; // UTF-8; diagnostic line or stage explanation
};

struct GenerationResult
{
    bool succeeded = false;
    std::string error; // UTF-8
    std::vector<std::filesystem::path> files; // Only this run's published outputs
};

using ProgressCallback = std::function<void(const GenerationProgress&)>;
GenerationResult RunGeneration(
    const std::vector<std::filesystem::path>& inputs,
    const std::filesystem::path& output,
    const ProgressCallback& progress = {});

std::string PathUtf8(const std::filesystem::path& path);
const std::vector<std::string>& OutputFileNames();
