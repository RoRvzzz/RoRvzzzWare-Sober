#pragma once

#include <string>
#include <vector>

namespace sober::port
{
struct ChooserFilter
{
    std::string label;
    std::vector<std::string> globs; 
};

struct ChooserRequest
{
    enum class Kind
    {
        Open,
        OpenMany,
        Folder,
        Save
    };
    Kind kind = Kind::Open;
    std::string title;
    std::vector<ChooserFilter> filters;
    std::string currentName;   
    std::string currentFolder; 
    int timeoutSeconds = 600;
};

enum class ChooserResult
{
    Picked,
    Cancelled,
    Failed
};

ChooserResult choose_files(const ChooserRequest& req, std::vector<std::string>& paths, std::string& error);

std::vector<ChooserFilter> filters_from_win32(const std::string& winFilter);

std::string file_uri_to_path(const std::string& uri);
} 
