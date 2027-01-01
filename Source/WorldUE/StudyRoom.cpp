#include "StudyRoom.h"
#include "StudyDesk.h"
#include "StudyUnits.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

void BuildStudyRoom(UWorld* World, UStaticMesh* Cube, UMaterialInterface* Paint)
{
    if (!ensure(World && Cube && Paint))
    {
        return;
    }

    AActor* Room = World->SpawnActor<AActor>();
    USceneComponent* Root = NewObject<USceneComponent>(Room);
    Room->SetRootComponent(Root);
    Root->SetMobility(EComponentMobility::Static);
    Root->RegisterComponent();

    // Centimetres. Combine pieces by finish, keeping the walking surfaces continuous.
    constexpr uint32 Trim = 0x1000000;
    // Visible accessories stop construction rays, but should not become walkable
    // supports or affect the character's existing floor and wall collision.
    constexpr uint32 Decor = 0x2000000;
    TMap<uint32, TArray<FTransform>> Groups;
    auto Box = [&Groups](uint32 Finish, FVector Centre, FVector Size)
    {
        Groups.FindOrAdd(Finish).Emplace(FQuat::Identity, Centre * StudyUnits::UUPerCm, Size * (StudyUnits::UUPerCm / 100.0));
    };
    constexpr uint32 Oak = 0xC78752, Walnut = 0x794434, Ink = 0x293E42, Brass = 0xF0B34F;
    constexpr uint32 Pine = 0x356567, Linen = 0xF1E1BF, Rust = 0xB54B35, Ivory = 0xFFECCB;
    constexpr uint32 Spines[] = { Rust, Brass, Pine, Ink, Linen, 0x638C91 };

    // Explicit unscaled shapes avoid cooking tiny collisions from a 1 m mesh.
    auto Collider = [Room, Root](FVector Centre, FVector Size)
    {
        UBoxComponent* Shape = NewObject<UBoxComponent>(Room);
        Shape->SetupAttachment(Root);
        Shape->SetMobility(EComponentMobility::Static);
        Shape->SetRelativeLocation(Centre * StudyUnits::UUPerCm);
        Shape->InitBoxExtent(Size * (StudyUnits::UUPerCm * .5));
        Shape->SetCollisionProfileName(TEXT("BlockAll"));
        Shape->SetGenerateOverlapEvents(false);
        Shape->SetCanEverAffectNavigation(false);
        Shape->RegisterComponent();
    };

    // One continuous floor. Inlay the rug in the boards: every top face is at Z=0.
    Collider({0, 0, -10}, {1040, 840, 20});
    auto Tile = [&Box](uint32 Tint, double X0, double X1, double Y0, double Y1)
    {
        Box(Tint | Trim, {(X0 + X1) * .5, (Y0 + Y1) * .5, -1}, {X1 - X0, Y1 - Y0, 2});
    };
    for (int32 Row = 0; Row < 32; ++Row)
    {
        constexpr uint32 Boards[] = { 0xB47D57, 0xBD8460, 0xB88059, 0xB47D57, 0xC38A5F };
        const double Y = -400. + 25 * Row;
        const uint32 Tint = Boards[Row % 5];
        if (Y >= 25 && Y < 325)
        {
            Tile(Tint, -500, -152, Y, Y + 25);
            Tile(Tint, 132, 500, Y, Y + 25);
        }
        else
        {
            Tile(Tint, -500, 500, Y, Y + 25);
        }
    }
    auto Border = [&Tile](uint32 Tint, double Inset, double Width)
    {
        const double Left = -152 + Inset, Right = 132 - Inset;
        const double NearY = 25 + Inset, FarY = 325 - Inset;
        Tile(Tint, Left, Right, NearY, NearY + Width);
        Tile(Tint, Left, Right, FarY - Width, FarY);
        Tile(Tint, Left, Left + Width, NearY + Width, FarY - Width);
        Tile(Tint, Right - Width, Right, NearY + Width, FarY - Width);
    };
    Border(Rust, 0, 9);
    Border(Brass, 9, 2.5);
    Tile(Rust, -140.5, 120.5, 36.5, 313.5);

    Box(Linen, {0, 0, 330}, {1040, 840, 20});
    for (double Sign : {-1., 1.})
    {
        Collider({Sign * 510, 0, 160}, {20, 840, 320});
        Collider({0, Sign * 410, 160}, {1000, 20, 320});
        auto Wall = [Sign, &Box](uint32 Tint, double Bottom, double Upper)
        {
            const double Z = (Bottom + Upper) * .5;
            Box(Tint | Trim, {Sign * 510, 0, Z}, {20, 840, Upper - Bottom});
            Box(Tint | Trim, {0, Sign * 410, Z}, {1000, 20, Upper - Bottom});
        };
        Wall(Walnut, 0, 8);
        Wall(Pine, 8, 79);
        Wall(Walnut, 79, 85);
        Wall(Linen, 85, 310);
        Wall(Walnut, 310, 316);
        Wall(Linen, 316, 320);
    }

    // Twin hardwood gauges. Inlays subdivide a solid rather than sitting on its face.
    // All dimensions are in cm, including the two clearances marked in millimetres.
    constexpr uint32 Jade = 0x007A70, Clay = 0xC54420, Maple = 0xEFB874;
    constexpr double Front = -150., Depth = 4., Mid = Front + Depth * .5;
    constexpr double Top = 3.5, HalfOpening = .45;
    auto Inlay = [&Box](uint32 Tint, double Y0, double Y1, double Z0, double Z1)
    {
        Box(Tint | Trim, {Mid, (Y0 + Y1) * .5, (Z0 + Z1) * .5}, {Depth, Y1 - Y0, Z1 - Z0});
    };
    auto Post = [&Collider, &Inlay](double Y0, double Y1)
    {
        Collider({Mid, (Y0 + Y1) * .5, Top * .5}, {Depth, Y1 - Y0, Top});
        Inlay(Walnut, Y0, Y1, 0, .18);
        Inlay(Maple, Y0, Y1, .18, .25);
        const bool HasLeftOpening = Y0 > 0.;
        const bool HasRightOpening = Y1 < 2.;
        const double Left = Y0 + (HasLeftOpening ? .11 : 0.);
        const double Right = Y1 - (HasRightOpening ? .11 : 0.);
        if (HasLeftOpening)
        {
            Inlay(Y0 < 1. ? Jade : Clay, Y0, Left, .25, 2.16);
        }
        Inlay(Oak, Left, Right, .25, 2.16);
        if (HasRightOpening)
        {
            Inlay(Y1 < 1. ? Jade : Clay, Right, Y1, .25, 2.16);
        }
    };
    Post(-1., -HalfOpening);
    Post(HalfOpening, 2. - HalfOpening);
    Post(2. + HalfOpening, 3.);
    for (double Y : {0., 2.})
    {
        const double Height = Y == 0. ? 2. : 1.2;
        const uint32 Tint = Y == 0. ? Jade : Clay;
        Collider({Mid, Y, (Top + Height) * .5}, {Depth, 2 * HalfOpening, Top - Height});
        Inlay(Tint, Y - HalfOpening, Y + HalfOpening, Height, 2.16);
        Inlay(Maple, Y - 1, Y + 1, 2.16, 2.24);
        Inlay(Tint, Y - 1, Y + 1, 2.24, 2.44);
        Inlay(Tint, Y - 1, Y + 1, 3.04, 3.24);
        Inlay(Maple, Y - 1, Y + 1, 3.24, 3.32);
        Inlay(Walnut, Y - 1, Y + 1, 3.32, Top);

        // Flush maple lettering on both ends. Its backing fills the remaining depth.
        constexpr uint8 Twenty[] = {0b1110111, 0b0010101, 0b1110101, 0b1000101, 0b1110111};
        constexpr uint8 Twelve[] = {0b0100111, 0b1100001, 0b0100111, 0b0100100, 0b1110111};
        Inlay(Tint, Y - 1, Y - .42, 2.44, 3.04);
        Inlay(Tint, Y + .42, Y + 1, 2.44, 3.04);
        Box(Tint | Trim, {Mid, Y, 2.74}, {Depth - .4, .84, .6});
        for (int32 Row = 0; Row < 5; ++Row)
        {
            const uint8 Mask = Y == 0. ? Twenty[Row] : Twelve[Row];
            for (int32 Col = 0; Col < 7; ++Col)
            {
                const uint32 Pixel = (Mask & (1 << (6 - Col))) ? Ivory : Tint;
                for (double Side : {-1., 1.})
                {
                    Box(Pixel | Trim, {Mid + Side * (Depth * .5 - .1), Y + Side * (3 - Col) * .12,
                        2.98 - Row * .12}, {.2, .12, .12});
                }
            }
        }
    }

    // Independent 2 mm and 8 mm steps with contrasting leading edges.
    for (double Y : {-3.5, -6.5})
    {
        const double H = Y == -3.5 ? .2 : .8;
        Collider({Mid, Y, H * .5}, {Depth, 2, H});
        Box((H < .5 ? Jade : Clay) | Trim, {Mid + .12, Y, H * .5}, {Depth - .24, 2, H});
        Box(Brass | Trim, {Front + .12, Y, H * .5}, {.24, 2, H});
    }

    // A full-size measuring stick makes the floor station easy to find from spawn.
    Box(Walnut, {Mid, -90, 3}, {32, 36, 6});
    Box(Oak, {Mid, -90, 58}, {7, 24, 104});
    Box(Ink, {Mid, -90, 123}, {8, 30, 26});
    for (int32 Mark = 1; Mark <= 20; ++Mark)
    {
        const double W = Mark % 2 ? 5. : 12.;
        Box((Mark % 2 ? Walnut : Ivory) | Trim | Decor, {Mid - 3.75, -78 - W * .5, 5. + Mark * 5},
            {.5, W, 1.});
    }
    Box(Jade | Trim | Decor, {Mid - 4.5, -96, 123}, {1, 9, 16});
    Box(Clay | Trim | Decor, {Mid - 4.5, -84, 120}, {1, 9, 10});
    Box(Ivory | Trim | Decor, {Mid - 5.5, -96, 121}, {1, 5, 12});
    Box(Ivory | Trim | Decor, {Mid - 5.5, -84, 118.5}, {1, 5, 7});

    // Deep window reveal with a stylised skyline, offset from the centre aisle.
    Box(Walnut | Trim | Decor, {497, -35, 177}, {6, 254, 184});
    Box(0xB0DCED | Trim | Decor, {492, -35, 177}, {4, 240, 170});
    Box(Ivory | Trim | Decor, {489, -88, 218}, {2, 33, 33});
    Box(Ivory | Trim | Decor, {489, 34, 206}, {2, 55, 6});
    for (int32 I = 0; I < 12; ++I)
    {
        const double Height = 20. + ((I * 23) % 41);
        Box((I % 2 ? 0x73A4B6 : 0x6491A4) | Trim | Decor, {488, -145. + I * 20, 92 + Height / 2}, {2, 20, Height});
    }
    for (double Y : {-155., -35., 85.})
    {
        Box(Oak | Trim | Decor, {484, Y, 177}, {8, 5, 171});
    }
    Box(Oak | Trim | Decor, {484, -35, 180}, {8, 245, 5});
    Box(Oak | Trim | Decor, {483, -35, 90}, {22, 266, 7});

    // Two small botanical prints above the panelling opposite the player.
    for (double Y : {199., 274.})
    {
        Box(Walnut | Trim | Decor, {498, Y, 180}, {4, 58, 82});
        Box(Ivory | Trim | Decor, {495, Y, 180}, {2, 52, 76});
        Box((Y < 250 ? Rust : Brass) | Trim | Decor, {493, Y - 9, 199}, {2, 13, 13});
        Box(Ink | Trim | Decor, {493, Y, 172}, {2, 2, 36});
        Box(Pine | Trim | Decor, {491, Y - 7, 170}, {2, 15, 10});
        Box(Pine | Trim | Decor, {491, Y + 6, 182}, {2, 13, 12});
        Box((Y < 250 ? Brass : Rust) | Trim | Decor, {491, Y, 155}, {2, 21, 12});
    }

    // Bookcase and book spines. The shelves themselves stop the player.
    Box(Walnut, {491, -275, 112}, {10, 152, 224});
    for (double Y : {-348., -202.})
    {
        Box(Oak, {468, Y, 112}, {40, 6, 224});
    }
    for (int32 Shelf = 0; Shelf <= 5; ++Shelf)
    {
        const double Z = 7. + Shelf * 43;
        Box(Oak, {468, -275, Z}, {44, 144, 4});
        if (Shelf == 5)
        {
            break;
        }
        for (int32 I = 0; I < 19; ++I)
        {
            if ((I + 3 * Shelf) % 19 < 5)
            {
                continue;
            }
            const double H = 20. + (I * 7 + Shelf * 5) % 16;
            Box(Spines[(I + Shelf * 3) % 6] | Trim | Decor, {466, -340. + I * 7, Z + 2 + H / 2}, {24, 6.8, H});
        }
    }

    // 75 cm writing desk and chair.
    const bool Old = FParse::Param(FCommandLine::Get(), TEXT("WorldTrace")) &&
                     FParse::Param(FCommandLine::Get(), TEXT("DeskControl"));
    if (Old)
    {
        Box(Oak, {30, 170, 72}, {88, 194, 6});
        Box(Walnut, {30, 170, 65}, {76, 182, 8});
    }
    Box(0x355957 | Trim | Decor, {19, 159, 75.3}, {50, 84, 0.6});
    Box(Ivory | Trim | Decor, {18, 157, 76}, {29, 43, 0.8});
    Box(Rust | Trim | Decor, {18, 157, 76.6}, {29, 0.8, 0.5});
    Box(Brass | Trim | Decor, {15, 185, 76}, {17, 1, 1});
    Box(Pine, {-65, 166, 45}, {49, 50, 7});
    Box(Walnut, {-87, 166, 69}, {5, 48, 45});
    Box(Pine, {-87, 166, 84}, {7, 51, 23});
    for (double A : {-1., 1.})
    {
        for (double B : {-1., 1.})
        {
            if (Old) Box(Walnut, {30 + A * 32, 170 + B * 84, 31}, {8, 8, 62});
            Box(Walnut, {-65 + A * 19, 166 + B * 19, 21}, {5, 5, 42});
        }
    }
    for (int32 I = 0; I < 3; ++I)
    {
        Box(Spines[I], {28. + I * 2, 234, 77.5 + I * 5}, {31, 23, 5});
        Box(Linen | Trim | Decor, {27. + I * 2, 234, 77.5 + I * 5}, {30, 21, 3});
    }
    Box(Ink, {50, 99, 77}, {21, 21, 4});
    Box(Brass, {50, 99, 101}, {3, 3, 44});
    Box(Brass, {36, 99, 122}, {31, 3, 3});
    Box(Pine, {21, 99, 115}, {24, 30, 14});
    Box(Ivory | Trim | Decor, {21, 99, 107.5}, {23, 29, 1});

    // A geometric framed print on the rear wall for orientation.
    Box(Walnut | Trim | Decor, {-498, 0, 176}, {4, 143, 110});
    Box(Ivory | Trim | Decor, {-495, 0, 176}, {2, 134, 101});
    Box(Rust | Trim | Decor, {-493, 14, 191}, {2, 40, 40});
    Box(Pine | Trim | Decor, {-491, -15, 162}, {2, 83, 29});
    Box(Brass | Trim | Decor, {-489, 24, 148}, {2, 65, 23});

    for (const auto& Batch : Groups)
    {
        UInstancedStaticMeshComponent* Mesh = NewObject<UInstancedStaticMeshComponent>(Room);
        Mesh->SetupAttachment(Root);
        Mesh->SetMobility(EComponentMobility::Static);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCollisionProfileName((Batch.Key & Trim) ? TEXT("NoCollision") : TEXT("BlockAll"));
        if (Batch.Key & Decor)
        {
            Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
            Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
            Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
            Mesh->SetGenerateOverlapEvents(false);
        }
        UMaterialInstanceDynamic* Finish = UMaterialInstanceDynamic::Create(Paint, Mesh);
        Finish->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(FColor(Batch.Key | 0xFF000000)));
        Finish->SetScalarParameterValue(TEXT("Roughness"), 0.78f);
        Mesh->SetMaterial(0, Finish);
        Mesh->AddInstances(Batch.Value, false);
        Mesh->RegisterComponent();
    }

    // Analytic fill keeps the corners legible without baked lighting or Lumen.
    auto Lamp = [Room, Root](FVector Position, FColor Tint, float Intensity, float Radius, bool Shadows, bool WoodOnly = false)
    {
        UPointLightComponent* Light = NewObject<UPointLightComponent>(Room);
        Light->SetupAttachment(Root);
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetRelativeLocation(Position * StudyUnits::UUPerCm);
        Light->SetLightColor(FLinearColor::FromSRGBColor(Tint));
        Light->SetUseInverseSquaredFalloff(false);
        Light->SetLightFalloffExponent(2.f);
        Light->SetAttenuationRadius(Radius * StudyUnits::UUPerCm);
        Light->SetIntensity(Intensity);
        Light->SetCastShadows(Shadows);
        if (WoodOnly) Light->SetLightingChannels(false, true, false);
        Light->RegisterComponent();
    };
    Lamp({-185, -100, 254}, FColor(255, 232, 203), 3.6f, 1050.f, true);
    Lamp({248, -80, 210}, FColor(207, 236, 255), 3.1f, 770.f, false);
    Lamp({-80, 265, 175}, FColor(255, 221, 186), 1.7f, 860.f, false);
    Lamp({21, 99, 101}, FColor(255, 193, 113), 7.5f, 117.f, true);
    // Local bounce from the pale floor so the underside of the lintels stays visible.
    Lamp({-153, 1, 2}, FColor(255, 239, 214), 1.7f, 8.f, false);
    Lamp({-148, 1, .36}, FColor(255, 222, 185), 1.25f, 5.f, false);
    // Bounce for arbitrary build faces, including the near side of a tall board.
    // Only player wood receives channel 1. Leave the study and door lighting alone.
    Lamp({-740, -500, -250}, FColor(255, 231, 202), 1.45f, 1900.f, false, true);
    Lamp({-690,  630, -120}, FColor(255, 240, 220), 1.05f, 1900.f, false, true);
    Lamp({ 760, -180, -340}, FColor(250, 237, 216), 1.30f, 1900.f, false, true);
    InstallStudyDesk(Room, Root, Old);
}
