#include "MarchSession.h"
#include "Windows/WindowsHWrapper.h"
void UMarchSession::BeginEvidence(const FString&){}
void UMarchSession::EvidenceTick(){}
void UMarchSession::Still(){}
void UMarchSession::ClearTrip()
{
    Loading=Crossing=RollingBack=FailureInjected=false;
    History.Reset();Actions.Reset();Affected.Reset();WorldId.Reset();
}
void UMarchSession::Shutdown()
{
    CloseListener();

    if(Lease){::CloseHandle(Lease);Lease=nullptr;}
    Super::Shutdown();
}
