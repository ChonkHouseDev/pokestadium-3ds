#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "ship/resource/Resource.h"
namespace Ship {
struct File { bool IsLoaded = false; std::shared_ptr<std::vector<char>> Buffer; };
class ArchiveManager {
  public:
    const char* HashToCString(uint64_t) const { return nullptr; }
    std::shared_ptr<File> LoadFile(const std::string&) { return nullptr; }
};
class ResourceManager {
  public:
    uint32_t GetCacheGeneration() const { return 0; }
    std::shared_ptr<IResource> LoadResourceProcess(const char*) { return nullptr; }
    std::shared_ptr<IResource> LoadResourceProcess(const std::string&) { return nullptr; }
    std::shared_ptr<IResource> LoadResource(const std::string&) { return nullptr; }
    void* GetResourceRawPointer(uint64_t) { return nullptr; }
    void* GetResourceRawPointer(const char*) { return nullptr; }
    std::shared_ptr<ArchiveManager> GetArchiveManager() { return mArchiveManager; }
    bool OtrSignatureCheck(const char*) const { return false; }
  private:
    std::shared_ptr<ArchiveManager> mArchiveManager = std::make_shared<ArchiveManager>();
};
}
