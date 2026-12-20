#pragma once
#include <string>
namespace ghovlz {
void beginLoading(void* window=nullptr,const std::string& name={});
void endLoading();
bool captureLoading(const std::string& path,bool project);
}
