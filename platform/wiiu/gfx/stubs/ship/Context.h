#pragma once
#include <memory>
#include "ship/config/ConsoleVariable.h"
#include "ship/resource/ResourceManager.h"
#include "fast/debug/GfxDebugger.h"
namespace Ship {
class Context {
  public:
    static std::shared_ptr<Context> GetInstance() {
        static std::shared_ptr<Context> instance = std::make_shared<Context>();
        return instance;
    }
    static Context* GetRawInstance() { return GetInstance().get(); }
    std::shared_ptr<ResourceManager> GetResourceManager() { return mResourceManager; }
    std::shared_ptr<ConsoleVariableStore> GetConsoleVariables() { return mConsoleVariables; }
    std::shared_ptr<Fast::GfxDebugger> GetGfxDebugger() { return mDbg; }
    std::shared_ptr<class Window> GetWindow() { return nullptr; }
  private:
    std::shared_ptr<ResourceManager> mResourceManager = std::make_shared<ResourceManager>();
    std::shared_ptr<ConsoleVariableStore> mConsoleVariables = std::make_shared<ConsoleVariableStore>();
    std::shared_ptr<Fast::GfxDebugger> mDbg = std::make_shared<Fast::GfxDebugger>();
};
}
