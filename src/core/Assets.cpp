#include "core/Assets.h"
namespace ghovlz {
static std::string root=GHOVLZ_ASSETS_DIR;
void setAssetDirectory(const std::string& path) {root=path;}
const std::string& assetDirectory(){return root;}
}
