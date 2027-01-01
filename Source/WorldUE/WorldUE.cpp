#include "Modules/ModuleManager.h"

#include "HAL/IConsoleManager.h"

// Chaos defaults to a cached overlapping-leaf query for movable/movable pairs.
// In this experiment use a fresh broad-phase query for every substep. No change
// to geometry, collision filtering, body transforms or engine installation.
class FKeyboardStudyModule final : public FDefaultGameModuleImpl
{
public:
    virtual void StartupModule() override
    {
        FDefaultGameModuleImpl::StartupModule();
        if(!IsRunningGame()) return;
        if(auto* Cache=IConsoleManager::Get().FindConsoleVariable(TEXT("p.Chaos.AccelerationStructureCacheOverlappingLeaves")))
        {
            const int32 Before=Cache->GetInt();
            Cache->Set(0, ECVF_SetByCode);
            UE_LOG(LogTemp,Display,TEXT("KeyBroadphase leafCache=%d previous=%d"),Cache->GetInt(),Before);
        }
    }
};

IMPLEMENT_PRIMARY_GAME_MODULE(FKeyboardStudyModule, WorldUE, "WorldUE");
