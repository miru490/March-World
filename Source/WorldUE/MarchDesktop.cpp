#include "StudyCharacter.h"
#include "DormScene.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/StrongObjectPtr.h"
#include "WebBrowserModule.h"
#include "IWebBrowserSingleton.h"
#include "IWebBrowserWindow.h"
#include "WebBrowserViewport.h"
#include "Widgets/SViewport.h"
#include "Slate/WidgetRenderer.h"
#include "RenderingThread.h"
#include <atomic>

// Only the isolated, packaged page is loaded. The browser has no game input,
// no native parent window, no bound game objects, and no Slate focus path.
struct FMarchDesktop
{
    const FIntPoint Size{1280,720};
    TSharedPtr<IWebBrowserWindow> Browser;
    TSharedPtr<FWebBrowserViewport> View;
    TSharedPtr<SViewport> Widget;
    TStrongObjectPtr<UTextureRenderTarget2D> Target;
    FWidgetRenderer* Renderer=nullptr;
    double LastDraw=0., FirstPaint=0., LastReport=0., LastTry=0.;
    int32 Rendered=0, Tries=0, LastFrame=0;
    TSharedPtr<std::atomic<int32>> Paints=MakeShared<std::atomic<int32>>(0);
    int32 Drawn=0;
    bool Ready=false, Standby=false, SentPower=false;

    ~FMarchDesktop()
    {
        Stop();
        if(Renderer) BeginCleanup(Renderer);
    }

    void Stop()
    {
        Widget.Reset();
        View.Reset();
        if(Browser && Browser->IsValid()) Browser->CloseBrowser(true);
        Browser.Reset();
    }

    void Start(double Now)
    {
        LastTry=Now;
        SentPower=false;
        ++Tries;

        FString Page;
        if(!FFileHelper::LoadFileToString(Page,*(FPaths::ProjectContentDir()/TEXT("MarchScreen/index.html"))) ||
            !Page.Contains(TEXT("MARCH-LIVE-")))
        {
            UE_LOG(LogTemp,Warning,TEXT("MarchScreen page unavailable"));
            return;
        }
        IWebBrowserModule& Module=IWebBrowserModule::Get();
        IWebBrowserSingleton* Factory=Module.IsWebModuleAvailable()?Module.GetSingleton():nullptr;
        if(!Factory) return;
        FCreateBrowserWindowSettings Settings;
        Settings.InitialURL=TEXT("https://march.invalid/desktop");
        Settings.ContentsToLoad=MoveTemp(Page);
        Settings.bInterceptLoadRequests=true;
        Settings.BrowserFrameRate=30;
        Settings.bShowErrorMessage=false;
        Settings.BackgroundColor=FColor::Black;
        Settings.Context=FBrowserContextSettings(TEXT("MarchOffline"));
        Browser=Factory->CreateBrowserWindow(Settings);
        if(!Browser) return;
        Browser->OnBeforePopup().BindLambda([](FString,FString){return true;});
        Browser->OnConsoleMessage().BindLambda([](const FString& Message,const FString&,int32 Line,EWebBrowserConsoleLogSeverity){
            UE_LOG(LogTemp,Display,TEXT("MarchCanvas line=%d %s"),Line,*Message.Left(256));
        });
        Browser->OnNeedsRedraw().AddLambda([Count=Paints](){ ++(*Count); });
        Browser->SetViewportSize(Size);
        View=MakeShared<FWebBrowserViewport>(Browser,false);
// Keep Slate construction metadata independent of the build directory.
        Widget=MakeTDecl<SViewport>("SViewport","WorldUE/MarchDesktop.cpp",__LINE__,RequiredArgs::MakeRequiredArgs()) <<= SViewport::FArguments().EnableGammaCorrection(false).EnableBlending(false).IgnoreTextureAlpha(true);
        Widget->SetViewportInterface(View.ToSharedRef());
        if(!Renderer)
        {
            Renderer=new FWidgetRenderer(false,true);
            Target.Reset(FWidgetRenderer::CreateTargetFor(FVector2D(Size),TF_Bilinear,false));
        }
        UE_LOG(LogTemp,Display,TEXT("MarchScreenPrepared try=%d size=%dx%d frame=%llu"),Tries,Size.X,Size.Y,GFrameCounter);
    }

    float Update(UMaterialInstanceDynamic* Panel,double Now,double StartTime)
    {
        const double Age=Now-StartTime;
        if(!Panel) return 0.f;
        if(LastTry<StartTime) LastTry=StartTime;
        if(!FirstPaint && Tries<2 && (!Tries || Now-LastTry>6.))
        {
            Stop();
            Start(Now);
        }
        if(Browser && Browser->IsValid() && Target.IsValid())
        {
            Browser->SetViewportSize(Size);
            const FString Title=Browser->GetTitle();
            if(!SentPower && Title==TEXT("MARCH-IDLE"))
            {
                SentPower=true;
                Browser->ExecuteJavascript(TEXT("window.dispatchEvent(new Event('march-power'))"));
                UE_LOG(LogTemp,Display,TEXT("DesktopLoad try=%d age=%.4f frame=%llu"),Tries,Age,GFrameCounter);
            }
            const int32 Number=Title.StartsWith(TEXT("MARCH-LIVE-"))?FCString::Atoi(*Title+11):0;
            const int32 Published=Paints->load();
            if(Number>0 && Browser->IsInitialized() && View->GetSize()==Size && Now-LastDraw>=.026 &&
               (Published!=Drawn || Now-LastDraw>.23))
            {
                Renderer->DrawWidget(Target.Get(),Widget.ToSharedRef(),FVector2D(Size),float(FMath::Min(.1,Now-LastDraw)));
                Drawn=Published;
                LastDraw=Now;
                ++Rendered;
                if(!FirstPaint)
                {
                    FirstPaint=Now;
                    Panel->SetTextureParameterValue(TEXT("Distant"),Target.Get());
                    if(Panel->K2_GetTextureParameterValue(TEXT("Distant"))!=Target.Get())
                    {
                        UE_LOG(LogTemp,Error,TEXT("MarchScreen invalid LCD texture parameter"));
                        Stop();
                        Standby=true;
                        return 0.f;
                    }
                    Panel->SetScalarParameterValue(TEXT("CanvasFeed"),1.f);
                    UE_LOG(LogTemp,Display,TEXT("DesktopPaint page=%d age=%.4f frame=%llu"),Number,Age,GFrameCounter);
                }
                if(Now-LastReport>=1. && LastFrame!=Number && FParse::Param(FCommandLine::Get(),TEXT("WorldProbe")))
                {
                    LastReport=Now;
                    LastFrame=Number;
                    UE_LOG(LogTemp,Display,TEXT("DesktopFrame page=%d render=%d age=%.4f frame=%llu paints=%d"),Number,Rendered,Age,GFrameCounter,Published);
                }
            }
        }
        if(!FirstPaint && Age>12.)
        {
            // The material defaults to a full frame captured from this exact
            // page. It can never substitute for a passing live-render test.
            Stop();
            Standby=true;
            FirstPaint=Now;
            UE_LOG(LogTemp,Warning,TEXT("DesktopStandby age=%.4f frame=%llu"),Age,GFrameCounter);
        }
        if(!FirstPaint) return 0.f;
        const double Fade=FMath::Max(StartTime+3.12,FirstPaint+.18);
        const float Mix=float(FMath::SmoothStep(Fade,Fade+.66,Now));
        if(!Ready && Mix>=1.f)
        {
            Ready=true;
            UE_LOG(LogTemp,Display,TEXT("DesktopReady age=%.4f frame=%llu render=%d live=%d"),Age,GFrameCounter,Rendered,int(!Standby));
        }
        return Mix;
    }
};

void AStudyCharacter::MonitorLight(int Environment)
{
    FDormScene* Room=FDormScene::Get(GetWorld());
    if(!Room) return;
    if(!Desktop)
    {
        Desktop=MakeShared<FMarchDesktop>();
        Desktop->Start(FPlatformTime::Seconds());
    }
    if(!Builder.PortalOpen)
    {
        if(RevealStart>0.) Desktop.Reset();
        bMonitorReady=false;
        RevealStart=0.;
        Room->Lighting(Environment,0,0.f,0.f);
        return;
    }
    const double Now=FPlatformTime::Seconds();
    if(!RevealStart)
    {
        RevealStart=Now;
        UE_LOG(LogTemp,Display,TEXT("SignalStart frame=%llu wall=%.9f seq=%lld"),GFrameCounter,RevealStart,Builder.Sequence);
    }
    const float Unfold=Desktop->Update(Room->Panel,Now,RevealStart);
    const double Elapsed=Now-RevealStart;
    // Never strand a save if the local web renderer cannot initialise.
    bMonitorReady=Desktop->Ready;
    Room->Lighting(Environment,Unfold>0.f?2:1,Unfold,Desktop->Ready?4.f:float(Elapsed));
}

void AStudyCharacter::VisualSignal()
{
    if(!bHarbor) MonitorLight(PreviewLight>=0?PreviewLight:Builder.DormLight);
}
