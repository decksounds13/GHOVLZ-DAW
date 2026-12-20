#pragma once
#include <string>
namespace ghovlz {
// Set the portable root before creating devices or canvases.
void setAssetDirectory(const std::string& path);
const std::string& assetDirectory();
}
