#include "StudyBuilder.h"
#include "WoodPivot.h"
#include "MarchSession.h"
#include "RoomStudio.h"
#include "RoomUI.h"
#include "Components/BoxComponent.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "RoomVault.h"
#include "StudyPresetStore.h"
#include "StudyPlanStore.h"
#include "SceneRates.inl"
#include "DormMapK.h"

#include "StudyCharacter.h"
#include "StudyUnits.h"
#include "HAL/PlatformProcess.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "StudyGameMode.h"
#include "StudyWood.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Windows/WindowsHWrapper.h"

static bool SafeEntry(const FString& Path, bool Directory = true)
        {
            const DWORD Attr = ::GetFileAttributesW(*Path);
            if (Attr == INVALID_FILE_ATTRIBUTES)
            {
                const DWORD Error = ::GetLastError();
                return !Directory && Error == ERROR_FILE_NOT_FOUND;
            }
            if ((Attr & FILE_ATTRIBUTE_REPARSE_POINT) || ((Attr & FILE_ATTRIBUTE_DIRECTORY) != 0) != Directory)
                return false;
            if (Directory) return true;
            // Refuse a hard link as well as a junction or symlink. In
            // particular, CREATE_ALWAYS must not truncate a linked pending file.
            HANDLE File = ::CreateFileW(*Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
            if (File == INVALID_HANDLE_VALUE) return false;
            BY_HANDLE_FILE_INFORMATION Info{};
            const bool Single = ::GetFileInformationByHandle(File, &Info) && Info.nNumberOfLinks == 1 &&
                !(Info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT);
            ::CloseHandle(File);
            return Single;
        }

// One synchronous writer per world. The commit point is the same-directory
// replacement of Study.world. No step reads a pending file as a candidate.
namespace StudyStore
{
    constexpr double UnitsPerMM = StudyUnits::UUPerCm / 10.;
    constexpr int64 MaxSequence = 9000000000000000LL;
    constexpr int32 MaxBytes = 1024 * 1024;
    using StudyUnits::NanometresPerMM;
    // Centred 6000 x 3000 x 2900 mm room. ValidateScene checks each face
    // against the individual axis limit, including the floor and the ceiling.
    constexpr int64 MaxCentre = 6000LL * NanometresPerMM;
    static constexpr const TCHAR* HarborGeometry=TEXT("2618FCD790F1D4F91059BDA4EFCA9DC7179528D73722725B9EED392C3F35C617");

    struct FPiece
    {
        int32 Id;
        FIntVector Size;
        FVector Center;
        int32 Group = 0;
        bool Gallery = false;
    };

    struct FSnapshot
    {
        FString World;
        int64 Seq = 0, Stock = 0;
        uint64 Removed = 0;
        FStudyTypedLine Keyboard;
        int32 Next = 1, NextGroup = 1, Version = 0, NextLink=1;
        TArray<FPiece> Pieces;
        TArray<FWoodAxis> Links;
        TArray<int32> Unfixed;
        FAssemblyState Rig;
        TMap<int32,FVector> Observed;
        int Format() const{return 9;}
        bool Study=false,Unlocked=false,Night=false;
        int Light=0;
    };

    FString Digest(const uint8* Bytes, int32 Size)
    {
        // An accidental-corruption check, not an authentication mechanism.
        return FSHA1::HashBuffer(Bytes, Size).ToString();
    }

    // Parse decimal integers directly, with no conversions through float or
    // permissive string-to-number casts. Every field has a bounded domain.
    bool Number(const FString& Text, int64 Min, int64 Max, int64& Out)
    {
        const bool Neg = Text.StartsWith(TEXT("-"));
        const int32 Start = Neg ? 1 : 0;
        if (Text.Len() <= Start || Text.Len() > 18 || (Neg && Min >= 0)) return false;
        int64 V = 0;
        for (int32 I = Start; I < Text.Len(); ++I)
        {
            const int32 Digit = Text[I] - '0';
            if (Digit < 0 || Digit > 9) return false;
            V = V * 10 + Digit;
        }
        Out = Neg ? -V : V;
        return Out >= Min && Out <= Max;
    }

    bool Decode(const TArray<uint8>& Raw, int32 Limit, FSnapshot& Data, FString& Error)
    {
        Error = TEXT("Truncated");
        if (Raw.IsEmpty() || Raw.Num() > MaxBytes) return false;
        // Recognize an unfamiliar format before making any assumptions about
        // its encoding, checksum or block layout.
        const bool AxisFile=Raw.Num()>=9 && (Raw[8]=='7'||Raw[8]=='8'||Raw[8]=='9') && FWoodPivot::Enabled();
        if (Raw.Num() >= 9 && !FMemory::Memcmp(Raw.GetData(), "WORLDUE ", 8) &&
            ((Raw[8] != '4' && Raw[8] != '5' && Raw[8] != '6' && !AxisFile) || (Raw.Num() >= 10 && Raw[9] != ' ')))
        {
            Error = TEXT("Incompatible");
            return false;
        }
        if (Raw.Last() != '\n') return false;
        int32 Lines = 0, Width = 0;
        for (uint8 C : Raw)
        {
            if (C == '\n') { ++Lines; Width = 0; }
            else if (C < 32 || C > 126 || ++Width > MaxBytes) return false;
        }
        constexpr int32 UnitCount = UE_ARRAY_COUNT(SceneRates::Units);
        static_assert(UnitCount == 40);
        if (Lines > MaxBytes/8 || Lines < 4) return false;
        const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Raw.GetData()), Raw.Num());
        FString Text(Converted.Length(), Converted.Get());
        TArray<FString> Rows, Fields;
        Text.LeftChop(1).ParseIntoArray(Rows, TEXT("\n"), false);
        if (Rows.Num() != Lines) return false;
        Rows[0].ParseIntoArray(Fields, TEXT(" "), false);
        Error = TEXT("Header");
        if (Fields.Num() < 4 || !Fields[0].Equals(TEXT("WORLDUE"))) return false;
        Error = TEXT("Incompatible");
        if ((Fields[1] != TEXT("4") && Fields[1] != TEXT("5") && Fields[1] != TEXT("6") && !(AxisFile&&(Fields[1]==TEXT("7")||Fields[1]==TEXT("8")||Fields[1]==TEXT("9")))) ||
            !Fields[2].Equals(TEXT("DORM"),ESearchCase::CaseSensitive) || Fields[3] != TEXT("1"))
            return false;
        Data.Version = FCString::Atoi(*Fields[1]);
        const bool Linked=Data.Version>=5;
        Error = TEXT("Header");
        if (Fields.Num() != (Data.Version==9?13:12) || !Fields[10].Equals(TEXT("nm"))) return false;
        Error = TEXT("Checksum");
        const int32 Payload = Raw.Num() - Rows.Last().Len() - 1;
        if (Rows.Last() != TEXT("SHA1 ") + Digest(Raw.GetData(), Payload)) return false;

        FGuid Guid;
        int64 Total, Next, Count;
        Error = TEXT("Header");
        if (!FGuid::ParseExact(Fields[4], EGuidFormats::Digits, Guid) || !Guid.IsValid() ||
            !Number(Fields[5], 1, MaxSequence, Data.Seq) ||
            !Number(Fields[6], 0, MAX_int64, Total) ||
            !Number(Fields[7], 0, MAX_int64, Data.Stock) ||
            !Number(Fields[8], 1, MAX_int32, Next) ||
            !Number(Fields[9], 0, Limit, Count)) return false;
        Data.World = Guid.ToString(EGuidFormats::Digits);
        Data.Next = int32(Next);
        int64 GroupLimit = 1;
        Error = TEXT("NextGroup");
        if (!Number(Fields[11], 1, MAX_int32, GroupLimit)) return false;
        Data.NextGroup = int32(GroupLimit);
        int64 LinkLimit=1;
        if(Data.Version==9&&!Number(Fields[12],1,MAX_int32,LinkLimit))return false;
        Data.NextLink=int32(LinkLimit);

        // The stable scene IDs are a separate domain from numbered player
        // pieces. Never trust or persist a caller-supplied unit price.
        Rows[1].ParseIntoArray(Fields, TEXT(" "), false);
        Error = TEXT("SceneHeader");
        if (Fields.Num() != 5 || !Fields[0].Equals(TEXT("SCENE"))) return false;
        Error = TEXT("Incompatible");
        if (Total != SceneRates::P || !Fields[1].Equals(SceneRates::Version, ESearchCase::CaseSensitive) ||
            !Fields[2].Equals(SceneRates::Digest, ESearchCase::CaseSensitive) ||
            !Fields[4].Equals(DormMapK::Digest, ESearchCase::CaseSensitive)) return false;
        int64 Taken;
        Error = TEXT("SceneCount");
        if(!Number(Fields[3],0,UnitCount,Taken))return false;
        const int32 Extra=Lines-4-int(Linked)-int32(Taken)-int32(Count);
        if(Extra<0||(Data.Version<9&&Extra>Count)||(Data.Version<8&&Extra!=int(AxisFile)))return false;
        if(Linked)
        {
            Rows[2].ParseIntoArray(Fields,TEXT(" "),false);
            Error=TEXT("Incompatible");
            if(Fields.Num()!=7||!Fields[0].Equals(TEXT("ROOMS"),ESearchCase::CaseSensitive)||
                Fields[1]!=TEXT("1")||!Fields[2].Equals(HarborGeometry,ESearchCase::CaseSensitive))return false;
            int64 Room,Ever,Climate,Evening;
            Error=TEXT("Visit");
            if(!Number(Fields[3],0,1,Room)||!Number(Fields[4],0,1,Ever)||
               !Number(Fields[5],0,5,Climate)||!Number(Fields[6],0,1,Evening)||(Room&&!Ever))return false;
            Data.Study=Room!=0;Data.Unlocked=Ever!=0;Data.Light=int(Climate);Data.Night=Evening!=0;
        }
        Data.Removed = 0;
        for (int32 I = 2+int(Linked); I < 2+int(Linked)+Taken; ++I)
        {
            Rows[I].ParseIntoArray(Fields, TEXT(" "), false);
            Error = TEXT("SceneId");
            if (Fields.Num() != 2 || !Fields[0].Equals(TEXT("TAKEN"))) return false;
            int32 Unit = 0;
            while (Unit < UnitCount && !Fields[1].Equals(SceneRates::Units[Unit].Id, ESearchCase::CaseSensitive))
                ++Unit;
            if (Unit == UnitCount) return false;
            const uint64 Bit = uint64(1) << Unit;
            Error = TEXT("SceneDuplicate");
            if (Data.Removed & Bit) return false;
            Data.Removed |= Bit;
        }
        Error = TEXT("SceneConflict");
        if (!SceneRates::Valid(Data.Removed)) return false;
        TSet<int32> Used;
        TMap<int32, int32> Members;
        int64 Balance = SceneRates::Credit(Data.Removed);
        TMap<int32,bool> Locations;
        for (int32 I = 2 + int(Linked) + int32(Taken); I < Lines - 2 - Extra; ++I)
        {
            Rows[I].ParseIntoArray(Fields, TEXT(" "), false);
            Error = TEXT("Piece");
            if (Fields.Num() != 10+int(Linked) || !Fields[0].Equals(TEXT("BLOCK")) ||
                !Fields[2].Equals(TEXT("WOOD_FIXED"))) return false;
            int64 Id;
            Error = TEXT("Id");
            if (!Number(Fields[1], 1, Next - 1, Id) || Used.Contains(int32(Id))) return false;
            Used.Add(int32(Id));
            FPiece P;
            P.Id = int32(Id);
            int64 Owner=0;
            if(Linked && (!Number(Fields[10],0,1,Owner) || (Owner&&!Data.Unlocked))){Error=TEXT("Room");return false;}
            P.Gallery=Owner==1;
            int64 Group;
            Error = TEXT("Group");
            if (!Number(Fields[9], 0, GroupLimit - 1, Group)) return false;
            P.Group = int32(Group);
            if(P.Group)
            {
                if(const bool* Place=Locations.Find(P.Group);Place&&*Place!=P.Gallery){Error=TEXT("GroupRooms");return false;}
                Locations.Add(P.Group,P.Gallery);++Members.FindOrAdd(P.Group);
            }
            for (int32 Axis = 0; Axis < 3; ++Axis)
            {
                int64 Edge, Coord;
                Error = TEXT("Size");
                if (!Number(Fields[3+Axis], 1, 2000, Edge)) return false;
                Error = TEXT("Coordinate");
                if (!Number(Fields[6+Axis], -MaxCentre, MaxCentre, Coord)) return false;
                P.Size[Axis] = int32(Edge);
                P.Center[Axis] = double(Coord) * UnitsPerMM / NanometresPerMM;
            }
            const int64 Volume = int64(P.Size.X) * P.Size.Y * P.Size.Z;
            Error = TEXT("Balance");
            if (Volume > Balance) return false;
            Balance -= Volume;
            Data.Pieces.Add(P);
        }
        // One group field on each uniquely numbered block makes membership
        // exclusive. IDs need not be dense after ungrouping or recycling.
        Error = TEXT("Singleton");
        for (const auto& Pair : Members)
            if (Pair.Value < 2) return false;
        Error = TEXT("Balance");
        if (Data.Stock != Balance) return false;

        // A linked board is always encoded as the same WOOD_FIXED at its
        // legal closed position. Only identity and mounting choices follow.
        TSet<int32> Roles,LinkKeys;
        Data.Links.Reset();Data.Unfixed.Reset();Data.Observed.Reset();Data.Rig=FAssemblyState();
        for(int32 Row=Lines-2-Extra;Row<Lines-2;++Row)
        {
            Error=TEXT("Axis");
            Rows[Row].ParseIntoArray(Fields,TEXT(" "),false);
            if(Data.Version>=9&&Fields.Num()>0&&(Fields[0]==TEXT("POSE")||Fields[0]==TEXT("BOND")||Fields[0]==TEXT("CROSS")||Fields[0]==TEXT("OPEN")))
            {
                if(!Data.Rig.Read(Fields))return false;
                continue;
            }
            if(Data.Version>=8&&Fields.Num()==6&&Fields[0]==TEXT("FREE")&&Fields[1]==TEXT("1"))
            {
                int64 RawId;
                if(!Number(Fields[2],1,Next-1,RawId)||Roles.Contains(int32(RawId)))return false;
                const auto* Piece=Data.Pieces.FindByPredicate([&](const FPiece& X){return X.Id==RawId;});
                if(!Piece||Piece->Group)return false;
                FVector C;
                for(int J=0;J<3;++J)
                {
                    int64 V;
                    if(!Number(Fields[3+J],-MaxCentre*10,MaxCentre*10,V))return false;
                    C[J]=double(V)*UnitsPerMM/NanometresPerMM;
                }
                Roles.Add(int32(RawId));Data.Unfixed.Add(int32(RawId));Data.Observed.Add(int32(RawId),C);continue;
            }
            const bool Current=Data.Version==9;
            if(Current&&Fields.Num()>=15&&Fields[0]==TEXT("AXIS")&&(Fields[1]==TEXT("6")||Fields[1]==TEXT("9")))
            {
                const int StrideM=Fields[1]==TEXT("9")?6:5;
                FWoodAxis A;
                int CountM=0;
                int* Values[]={&A.Post,&A.Board,&A.Axis,&A.Span,&A.Edge,&A.Face,&A.Assembly,&A.Lower,&A.Upper,&A.Pin,&A.LinkId,&A.StationUM,&CountM};
                for(int J=0;J<13;++J)if(!LexTryParseString(*Values[J],*Fields[J+2]))return false;
                if(CountM<=0||CountM>(Fields.Num()-15)/StrideM||Fields.Num()!=15+CountM*StrideM||
                   A.LinkId<=0||A.LinkId>=Data.NextLink||LinkKeys.Contains(A.LinkId)||A.StationUM < -1000000||A.StationUM>1000000)return false;
                for(int J=0;J<CountM;++J)
                {
                    auto& C=A.Mounts.AddDefaulted_GetRef();
                    int* D[]={&C.Id,&C.X,&C.Y,&C.Z,&C.Degrees,&C.Form};
                    for(int K=0;K<StrideM;++K)if(!LexTryParseString(*D[K],*Fields[15+J*StrideM+K]))return false;
                }
                if(!A.Valid()||A.Pack()!=Rows[Row])return false;
                Data.Links.Add(A);LinkKeys.Add(A.LinkId);continue;
            }
            if(Current&&Fields.Num()>=12&&Fields[0]==TEXT("AXIS")&&(Fields[1]==TEXT("4")||Fields[1]==TEXT("5")||Fields[1]==TEXT("7")||Fields[1]==TEXT("8")))
            {
                FWoodAxis A;A.Continuous=true;
                int32 CountM=0;
                int32* Keys[]={&A.Post,&A.Board,&A.Axis,&A.Face,&A.LinkId,&A.Along,&A.Across,&A.Height,&A.PivotMember,&CountM};
                for(int J=0;J<10;++J)if(!LexTryParseString(*Keys[J],*Fields[J+2]))return false;
                const int StartM=(Fields[1]==TEXT("5")||Fields[1]==TEXT("8"))?15:12;
                const int StrideM=(Fields[1]==TEXT("7")||Fields[1]==TEXT("8"))?6:5;
                if(StartM==15&&(Fields.Num()<15||!LexTryParseString(A.Port,*Fields[12])||!LexTryParseString(A.Lean,*Fields[13])||
                    !LexTryParseString(A.BearingYaw,*Fields[14])||!A.Port))return false;
                if(A.Axis<0||A.Axis>2||CountM<0||CountM>(Fields.Num()-StartM)/StrideM||Fields.Num()!=StartM+CountM*StrideM||
                    A.LinkId<=0||A.LinkId>=Data.NextLink||LinkKeys.Contains(A.LinkId))return false;
                A.Span=(A.Axis+1)%3;
                for(int J=0;J<CountM;++J)
                {
                    auto& C=A.Mounts.AddDefaulted_GetRef();
                    int32* D[]={&C.Id,&C.X,&C.Y,&C.Z,&C.Degrees,&C.Form};
                    for(int K=0;K<StrideM;++K)if(!LexTryParseString(*D[K],*Fields[StartM+J*StrideM+K]))return false;
                }
                if(!A.Valid()||A.Pack()!=Rows[Row])return false;
                TArray<int> MembersHere={A.Post,A.Board};
                for(const auto& C:A.Mounts)MembersHere.Add(C.Id);
                for(int Id:MembersHere)
                {
                    const auto* Part=Data.Pieces.FindByPredicate([Id](const FPiece& X){return X.Id==Id;});
                    if(!Part||Part->Gallery||Data.Unfixed.Contains(Id))return false;
                    Roles.Add(Id);
                }
                Data.Links.Add(A);LinkKeys.Add(A.LinkId);continue;
            }
            const bool Shaft=Current&&Fields.Num()==15&&Fields[1]==TEXT("3");
            if(Fields.Num()!=(Shaft?15:Current?14:12)||!Fields[0].Equals(TEXT("AXIS"),ESearchCase::CaseSensitive)||Fields[1]!=(Shaft?TEXT("3"):Current?TEXT("2"):TEXT("1")))return false;
            auto& A=Data.Links.AddDefaulted_GetRef();
            int32* Out[]={&A.Post,&A.Board,&A.Axis,&A.Span,&A.Edge,&A.Face,&A.Assembly,&A.Lower,&A.Upper,&A.Pin};
            for(int I=0;I<10;++I)
            {
                int64 Value=0;
                if(!Number(Fields[2+I],I<2?1:-1,I<2?Next-1:2,Value)||FString::FromInt(int(Value))!=Fields[2+I])return false;
                *Out[I]=int32(Value);
            }
            if(Shaft)
            {
                int64 PieceId;
                if(!Number(Fields[14],0,Next-1,PieceId))return false;
                A.Continuous=true;if(PieceId)A.Mounts.Add(FTimberClip{int32(PieceId)});
                const auto* Seat=Data.Pieces.FindByPredicate([&](const FPiece& X){return X.Id==A.Post;});
                const auto* Axle=Data.Pieces.FindByPredicate([&](const FPiece& X){return X.Id==A.Board;});
                if(!Seat||!Axle)return false;
                const auto Delta=(Axle->Center-Seat->Center)/UnitsPerMM;
                A.Along=FMath::RoundToInt(Delta.X);A.Across=FMath::RoundToInt(Delta.Y);
            }
            if(!A.Valid())return false;
            if(Current)
            {
                int64 Key,Position;
                if(!Number(Fields[12],1,Data.NextLink-1,Key)||!Number(Fields[13],-1000000,1000000,Position)||
                   LinkKeys.Contains(int32(Key))||FCString::Atoi(*Fields[12])!=Key)return false;
                A.LinkId=int32(Key);A.StationUM=int32(Position);if(!A.Valid())return false;
            }
            else A.LinkId=Data.NextLink++;
            LinkKeys.Add(A.LinkId);
            for(int Id:{A.Post,A.Board})
            {
                const auto* Piece=Data.Pieces.FindByPredicate([Id](const FPiece& X){return X.Id==Id;});
                if(!Piece||(Piece->Group&&Id==A.Board)||Piece->Gallery||(Data.Version<9&&Roles.Contains(Id))||Data.Unfixed.Contains(Id))return false;
                Roles.Add(Id);
            }
        }

        TSet<int> FrameIds;
        for(auto& N:Data.Rig.Nodes)
        {
            const auto* Part=Data.Pieces.FindByPredicate([&](const FPiece& X){return X.Id==N.Id;});
            if(!Part||Part->Gallery||Data.Unfixed.Contains(N.Id)||
               Data.Links.ContainsByPredicate([&](const auto& A){return A.Clamped(N.Id)||(N.Free&&A.Board==N.Id);}))return false;
            FrameIds.Add(N.Id);
        }
        for(auto Pair:Data.Rig.Bonds)if(!FrameIds.Contains(Pair.X)||!FrameIds.Contains(Pair.Y))return false;
        for(int Id:Data.Rig.Opened)if(!LinkKeys.Contains(Id))return false;
        for(const auto& Edge:Data.Rig.Extra)
            if(Edge.Key>=Data.NextLink||LinkKeys.Contains(Edge.Key)||!FrameIds.Contains(Edge.Left)||!FrameIds.Contains(Edge.Right))return false;
        Data.Links.Sort([](const auto& A,const auto& B){return A.LinkId<B.LinkId;});
        // The keyboard always belongs to this exact scene/ledger revision.
        Error = TEXT("Keyboard");
        Rows[Lines-2].ParseIntoArray(Fields, TEXT(" "), false);
        if (Fields.Num()!=6 || !Fields[0].Equals(TEXT("KEYBOARD"))) return false;
        for (int32 I=1; I<=4; ++I)
            if (Fields[I]!=TEXT("0") && Fields[I]!=TEXT("1")) return false;
        auto& K=Data.Keyboard;
        K.bCaps=Fields[1]==TEXT("1");
        K.bNum=Fields[2]==TEXT("1");
        K.bScroll=Fields[3]==TEXT("1");
        K.bSuccess=Fields[4]==TEXT("1");
        // Only v6 can store a correctly spelled line awaiting Enter.
        if (!K.ParseHex(Fields[5]) || (K.bSuccess && !K.Matches()) ||
            (Data.Version<6 && K.Matches()!=K.bSuccess)) return false;
        if(!Linked)Data.Unlocked=K.bSuccess;
        if(K.bSuccess&&!Data.Unlocked){Error=TEXT("UncommittedGate");return false;}
        Error = TEXT("OK");
        return true;
    }

    TArray<uint8> Encode(const FSnapshot& Data)
    {
        FString Text = FString::Printf(TEXT("WORLDUE %d DORM 1 %s %lld %lld %lld %d %d nm %d %d\n"),
            Data.Format(),*Data.World, Data.Seq, SceneRates::P, Data.Stock, Data.Next, Data.Pieces.Num(), Data.NextGroup, Data.NextLink);
        int32 Taken = 0;
        FString Entries;
        for (int32 I = 0; I < int32(UE_ARRAY_COUNT(SceneRates::Units)); ++I)
            if ((Data.Removed & (uint64(1) << I)) != 0)
            {
                ++Taken;
                Entries += FString::Printf(TEXT("TAKEN %s\n"), SceneRates::Units[I].Id);
            }
        Text += FString::Printf(TEXT("SCENE %s %s %d %s\n"), SceneRates::Version, SceneRates::Digest, Taken, DormMapK::Digest);
        Text+=FString::Printf(TEXT("ROOMS 1 %s %d %d %d %d\n"),HarborGeometry,int(Data.Study),int(Data.Unlocked),Data.Light,int(Data.Night));
        Text += Entries;
        using StudyUnits::ToNanometres;
        for (const FPiece& P : Data.Pieces)
            Text += FString::Printf(TEXT("BLOCK %d WOOD_FIXED %d %d %d %lld %lld %lld %d %d\n"), P.Id,
                P.Size.X, P.Size.Y, P.Size.Z, ToNanometres(P.Center.X), ToNanometres(P.Center.Y),
                ToNanometres(P.Center.Z), P.Group,int(P.Gallery));
        for(const auto& A:Data.Links)
            if(A.Continuous||A.Mounts.Num())Text+=A.Pack()+TEXT("\n");
            else Text+=FString::Printf(TEXT("AXIS 2 %d %d %d %d %d %d %d %d %d %d %d %d\n"),
                A.Post,A.Board,A.Axis,A.Span,A.Edge,A.Face,A.Assembly,A.Lower,A.Upper,A.Pin,A.LinkId,A.StationUM);
        Text+=Data.Rig.Pack();
        for(int32 Id:Data.Unfixed)
        {
            const auto& C=Data.Observed.FindChecked(Id);
            Text+=FString::Printf(TEXT("FREE 1 %d %lld %lld %lld\n"),Id,ToNanometres(C.X),ToNanometres(C.Y),ToNanometres(C.Z));
        }
        const FStudyTypedLine& K=Data.Keyboard;
        Text += FString::Printf(TEXT("KEYBOARD %d %d %d %d %s\n"), int(K.bCaps), int(K.bNum),
            int(K.bScroll), int(K.bSuccess), *K.Hex());
        FTCHARToUTF8 Payload(*Text);
        Text += TEXT("SHA1 ") + Digest(reinterpret_cast<const uint8*>(Payload.Get()), Payload.Length()) + TEXT("\n");
        FTCHARToUTF8 Encoded(*Text);
        TArray<uint8> Raw;
        Raw.Append(reinterpret_cast<const uint8*>(Encoded.Get()), Encoded.Length());
        return Raw;
    }

    bool Read(const FString& Path, TArray<uint8>& Out, FString& Error, int32 ByteLimit = MaxBytes)
    {
        HANDLE H = ::CreateFileW(*Path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (H == INVALID_HANDLE_VALUE)
        {
            Error = ::GetLastError() == ERROR_FILE_NOT_FOUND ? TEXT("Missing") : TEXT("IO");
            return false;
        }
        LARGE_INTEGER Length;
        Error = TEXT("IO");
        bool Ok = false;
        if (::GetFileSizeEx(H, &Length))
        {
            if (Length.QuadPart > ByteLimit) Error = TEXT("Oversize");
            else
            {
                Out.SetNumUninitialized(int32(Length.QuadPart));
                DWORD Done = 0;
                Ok = Out.IsEmpty() || (::ReadFile(H, Out.GetData(), Out.Num(), &Done, nullptr) &&
                    Done == DWORD(Out.Num()));
            }
        }
        ::CloseHandle(H);
        return Ok;
    }

    bool Stage(const FString& Path, const TArray<uint8>& Data, FString& Error, int32 ByteLimit = MaxBytes)
    {
        Error = TEXT("OpenTemp");
        HANDLE H = ::CreateFileW(*Path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
        if (H == INVALID_HANDLE_VALUE) return false;
        DWORD Done = 0;
        const bool Written = ::WriteFile(H, Data.GetData(), Data.Num(), &Done, nullptr) &&
            Done == DWORD(Data.Num()) && ::FlushFileBuffers(H);
        const bool Closed = ::CloseHandle(H) != 0;
        Error = TEXT("Flush");
        if (!Written || !Closed) return false;
        TArray<uint8> ReadBack;
        Error = TEXT("ReadBack");
        return Read(Path, ReadBack, Error, ByteLimit) && ReadBack == Data;
    }

    bool Replace(const FString& From, const FString& To)
    {
        return ::MoveFileExW(*From, *To, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    }

    bool Archive(const FString& Path, bool& Needed)
    {
        if (!Needed) return true;
        const FString Keep = Path + TEXT(".rejected-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        if (!::CopyFileW(*Path, *Keep, true)) return false;
        Needed = false;
        return true;
    }
}

namespace StudyStore
{
    struct FPresetSnapshot
    {
        FIntVector Sizes[3] = {FIntVector(0), FIntVector(0), FIntVector(0)};
        int64 Seq = 0;
        TArray<uint8> Bytes;
        FString Status;
    };

    FString DescribeSlots(const FIntVector* Sizes)
    {
        return FString::Printf(TEXT("%d,%d,%d|%d,%d,%d|%d,%d,%d"),
            Sizes[0].X, Sizes[0].Y, Sizes[0].Z, Sizes[1].X, Sizes[1].Y, Sizes[1].Z,
            Sizes[2].X, Sizes[2].Y, Sizes[2].Z);
    }

    TArray<uint8> EncodePresets(const FIntVector* Sizes, int64 Seq)
    {
        FString Text = FString::Printf(TEXT("PRESETS 1 %lld mm\n"), Seq);
        for (int32 I = 0; I < 3; ++I)
        {
            const FIntVector& V = Sizes[I];
            if (V == FIntVector::ZeroValue)
                Text += FString::Printf(TEXT("SLOT %d EMPTY\n"), I + 4);
            else
                Text += FString::Printf(TEXT("SLOT %d WOOD_FIXED BOX %d %d %d\n"), I + 4, V.X, V.Y, V.Z);
        }
        FTCHARToUTF8 Payload(*Text);
        Text += TEXT("SHA1 ") + Digest(reinterpret_cast<const uint8*>(Payload.Get()), Payload.Length()) + TEXT("\n");
        FTCHARToUTF8 Encoded(*Text);
        TArray<uint8> Raw;
        Raw.Append(reinterpret_cast<const uint8*>(Encoded.Get()), Encoded.Length());
        return Raw;
    }

    bool DecodePresets(FPresetSnapshot& Data)
    {
        const TArray<uint8>& Raw = Data.Bytes;
        FString& Error = Data.Status;
        // Keep unknown writers' data safe even if the new checksum/layout differs.
        Error = TEXT("Incompatible");
        if (Raw.Num() >= 9 && !FMemory::Memcmp(Raw.GetData(), "PRESETS ", 8)
            && (Raw[8] != '1' || (Raw.Num() >= 10 && Raw[9] != ' '))) return false;
        Error = TEXT("Truncated");
        if (Raw.IsEmpty() || Raw.Num() > 512 || Raw.Last() != '\n') return false;
        for (uint8 C : Raw)
            if (C != '\n' && (C < 32 || C > 126)) return false;
        const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Raw.GetData()), Raw.Num());
        TArray<FString> Rows, Fields;
        FString(Converted.Length(), Converted.Get()).LeftChop(1).ParseIntoArray(Rows, TEXT("\n"), false);
        if (Rows.Num() != 5) return false;
        Error = TEXT("Checksum");
        const int32 Payload = Raw.Num() - Rows.Last().Len() - 1;
        if (!Rows.Last().Equals(TEXT("SHA1 ") + Digest(Raw.GetData(), Payload))) return false;
        Error = TEXT("Header");
        Rows[0].ParseIntoArray(Fields, TEXT(" "), false);
        if (Fields.Num() != 4 || !Fields[0].Equals(TEXT("PRESETS")) || Fields[1] != TEXT("1") ||
            !Fields[3].Equals(TEXT("mm")) || !Number(Fields[2], 1, MaxSequence, Data.Seq)) return false;
        bool Seen[3] = {};
        for (int32 I = 1; I <= 3; ++I)
        {
            Rows[I].ParseIntoArray(Fields, TEXT(" "), false);
            Error = TEXT("Slot");
            int64 Key = 0;
            if (Fields.Num() < 3 || !Fields[0].Equals(TEXT("SLOT")) || !Number(Fields[1], 4, 6, Key) ||
                Seen[Key - 4]) return false;
            Seen[Key - 4] = true;
            if (Fields.Num() == 3 && Fields[2].Equals(TEXT("EMPTY"))) continue;
            Error = TEXT("Type");
            if (Fields.Num() != 7 || !Fields[2].Equals(TEXT("WOOD_FIXED")) || !Fields[3].Equals(TEXT("BOX")))
                return false;
            Error = TEXT("Size");
            for (int32 Axis = 0; Axis < 3; ++Axis)
            {
                int64 Edge = 0;
                if (!Number(Fields[4 + Axis], 1, 2000, Edge)) return false;
                Data.Sizes[Key - 4][Axis] = int32(Edge);
            }
        }
        Error = TEXT("OK");
        return true;
    }
}

void FStudyPresetStore::Open(const FString& LockedDirectory, bool bWorldReadOnly)
{
    using namespace StudyStore;
    const double Begin = FPlatformTime::Seconds();
    *this = FStudyPresetStore{};
    Directory = LockedDirectory;
    const TCHAR* Source = TEXT("None");
    if (!Directory.IsEmpty())
    {
        auto InspectPreset = [this](FPresetSnapshot& Data, const TCHAR* Name, const TCHAR* File)
        {
            const bool Valid = Read(Directory / File, Data.Bytes, Data.Status) && DecodePresets(Data);
            UE_LOG(LogTemp, Display, TEXT("PresetCandidate slot=%s status=%s seq=%lld"), Name, *Data.Status, Data.Seq);
            return Valid;
        };
        FPresetSnapshot Primary, Backup;
        const bool MainOK = InspectPreset(Primary, TEXT("Primary"), TEXT("Presets.dat"));
        const bool BackupOK = InspectPreset(Backup, TEXT("Backup"), TEXT("Presets.bak"));
        const bool Missing = Primary.Status == TEXT("Missing") && Backup.Status == TEXT("Missing");
        const bool Conflict = MainOK && BackupOK && Primary.Seq == Backup.Seq && Primary.Bytes != Backup.Bytes;
        const bool Unknown = Primary.Status == TEXT("Incompatible") || Backup.Status == TEXT("Incompatible");
        const bool Unreadable = Primary.Status == TEXT("IO") || Backup.Status == TEXT("IO") ||
            Primary.Status == TEXT("Oversize") || Backup.Status == TEXT("Oversize");
        bPreserveMain = !MainOK && Primary.Status != TEXT("Missing");
        bPreserveBackup = !BackupOK && Backup.Status != TEXT("Missing");
        FPresetSnapshot* Best = MainOK ? &Primary : nullptr;
        if (BackupOK && (!Best || Backup.Seq > Best->Seq)) Best = &Backup;
        bReadOnly = bWorldReadOnly || Unknown || Unreadable || Conflict || (!Best && !Missing);
        if (Best && !Conflict)
        {
            for (int32 I = 0; I < 3; ++I) Values[I] = Best->Sizes[I];
            Sequence = Best->Seq;
            if (Best == &Primary)
            {
                Source = TEXT("Primary");
                PrimaryBytes = MoveTemp(Primary.Bytes);
            }
            else
            {
                Source = TEXT("Backup");
                Warning = TEXT("方案已回退至备份");
            }
        }
        else if (Missing) Source = TEXT("New");
        if (Unknown) Warning = Best == &Backup && !Conflict
            ? TEXT("方案版本不兼容 · 备份只读") : TEXT("方案版本不兼容 · 只读");
        else if (Unreadable) Warning = TEXT("方案读取失败 · 只读");
        else if (Conflict) Warning = TEXT("方案序号冲突 · 只读");
        else if (!Best && !Missing) Warning = TEXT("方案损坏 · 已保护原件");
    }
    UE_LOG(LogTemp, Display, TEXT("PresetLoad pid=%u seq=%lld source=%s readonly=%d slots=%s ms=%.4f"),
        FPlatformProcess::GetCurrentProcessId(), Sequence, Source, int(bReadOnly), *DescribeSlots(Values),
        (FPlatformTime::Seconds() - Begin) * 1000.);
}

bool FStudyPresetStore::Save(int32 Index, FIntVector Value)
{
    using namespace StudyStore;
    if (bReadOnly || Directory.IsEmpty() || Index < 0 || Index > 2) return false;
    if (Values[Index] == Value) return true;
    const double Begin = FPlatformTime::Seconds();
    FString Result;
    auto Write = [&]() -> bool
    {
        Result = TEXT("Sequence");
        if (Sequence >= MaxSequence) return false;
        FIntVector Next[3] = {Values[0], Values[1], Values[2]};
        Next[Index] = Value;
        FPresetSnapshot Check;
        Check.Bytes = EncodePresets(Next, Sequence + 1);
        if (!DecodePresets(Check)) { Result = Check.Status; return false; }
        const FString Main = Directory / TEXT("Presets.dat");
        const FString Backup = Directory / TEXT("Presets.bak");
        const FString Pending = Main + TEXT(".pending");
        const FString Prior = Backup + TEXT(".pending");
        if (!Stage(Pending, Check.Bytes, Result)) return false;
        Result = TEXT("KeepOriginal");
        if (!Archive(Main, bPreserveMain)) return false;
        // On recovery the backup is already our last known-good version.
        if (!PrimaryBytes.IsEmpty())
        {
            if (!Archive(Backup, bPreserveBackup) || !Stage(Prior, PrimaryBytes, Result)) return false;
            Result = TEXT("BackupReplace");
            if (!Replace(Prior, Backup)) return false;
        }
        Result = TEXT("PrimaryReplace");
        if (!Replace(Pending, Main)) return false;
        PrimaryBytes = MoveTemp(Check.Bytes);
        Sequence = Check.Seq;
        Values[Index] = Value;
        Warning.Reset();
        Result = TEXT("Saved");
        return true;
    };
    const bool Saved = Write();
    UE_LOG(LogTemp, Display, TEXT("PresetCommit pid=%u slot=%d seq=%lld result=%s slots=%s ms=%.4f"),
        FPlatformProcess::GetCurrentProcessId(), Index + 4, Sequence, *Result, *DescribeSlots(Values),
        (FPlatformTime::Seconds() - Begin) * 1000.);
    return Saved;
}

namespace StudyStore
{
    // Up to 12,288 members. Even a 128-byte record per member leaves ample header space.
    constexpr int32 MaxPlanBytes = 2 * 1024 * 1024;
    constexpr int32 MaxPlanPieces = 4096;
    constexpr int64 PlanHalf = NanometresPerMM / 2;
    constexpr int64 PlanContact = NanometresPerMM / 100;
    constexpr int64 MaxOffset = 2 * MaxCentre;
    constexpr int64 Span[3] = {6000LL * NanometresPerMM, 3000LL * NanometresPerMM, 2900LL * NanometresPerMM};

    struct FPlanFile
    {
        FStudyPlan Slots[3];
        int64 Seq = 0;
        TArray<uint8> Bytes;
        FString Status;
    };

    FString PartRows(const FStudyPlan& Plan)
    {
        FString Rows;
        for (const FStudyPlanPart& P : Plan.Parts)
            Rows += FString::Printf(TEXT("PART WOOD_FIXED BOX %d %d %d %lld %lld %lld\n"),
                P.Size.X, P.Size.Y, P.Size.Z, P.X, P.Y, P.Z);
        return Rows;
    }

    FString PlanHash(const FString& Rows)
    {
        FTCHARToUTF8 Payload(*Rows);
        return Digest(reinterpret_cast<const uint8*>(Payload.Get()), Payload.Length());
    }

    TArray<uint8> EncodePlans(const FStudyPlan* Slots, int64 Seq)
    {
        FString Text = FString::Printf(TEXT("BLUEPRINTS 1 %lld mm nm\n"), Seq);
        for (int32 I = 0; I < 3; ++I)
        {
            Text += FString::Printf(TEXT("SLOT %d %d\n"), I + 7, Slots[I].Parts.Num());
            Text += PartRows(Slots[I]);
        }
        Text += TEXT("SHA1 ") + PlanHash(Text) + TEXT("\n");
        FTCHARToUTF8 Bytes(*Text);
        TArray<uint8> Raw;
        Raw.Append(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
        return Raw;
    }

    struct FPlanBox
    {
        int64 Lo[3], Hi[3];
    };

    // Validate before sorting or any subtraction, including for caller-supplied records.
    bool CanonicalPlan(FStudyPlan& Plan, FString& Error, bool bRelative)
    {
        Error = TEXT("Count");
        if (Plan.Parts.Num() < 2 || Plan.Parts.Num() > MaxPlanPieces) return false;
        int64 Cost = 0;
        for (const FStudyPlanPart& P : Plan.Parts)
        {
            Error = TEXT("Offset");
            if (P.X < -MaxOffset || P.X > MaxOffset || P.Y < -MaxOffset || P.Y > MaxOffset ||
                P.Z < -MaxOffset || P.Z > MaxOffset) return false;
            Error = TEXT("Size");
            for (int32 A = 0; A < 3; ++A)
                if (P.Size[A] < 1 || P.Size[A] > 2000) return false;
            const int64 Volume = int64(P.Size.X) * P.Size.Y * P.Size.Z;
            Error = TEXT("Volume");
            if (Volume > FStudyBuilder::StartMM3 - Cost) return false;
            Cost += Volume;
        }
        Plan.Parts.Sort(FStudyPlanStore::Less);
        const FStudyPlanPart Base = Plan.Parts[0];
        const int64 Foot = Base.Z - PlanHalf * Base.Size.Z;
        Error = TEXT("Anchor");
        if (bRelative && (Base.X || Base.Y || Foot)) return false;

        TArray<FPlanBox> Boxes;
        Boxes.Reserve(Plan.Parts.Num());
        FPlanBox Extent = {};
        for (FStudyPlanPart& P : Plan.Parts)
        {
            P.X -= Base.X;
            P.Y -= Base.Y;
            P.Z -= Foot;
            const int64 C[3] = {P.X, P.Y, P.Z};
            FPlanBox& Box = Boxes.AddDefaulted_GetRef();
            for (int32 I = 0; I < 3; ++I)
            {
                const int64 Half = PlanHalf * P.Size[I];
                Box.Lo[I] = C[I] - Half;
                Box.Hi[I] = C[I] + Half;
                Extent.Lo[I] = FMath::Min(Extent.Lo[I], Box.Lo[I]);
                Extent.Hi[I] = FMath::Max(Extent.Hi[I], Box.Hi[I]);
                Error = TEXT("Bounds");
                if (Extent.Hi[I] - Extent.Lo[I] > Span[I] + 2 * PlanContact) return false;
            }
        }
        // Validate only the internal volume test here. Support is contextual at placement.
        Boxes.Sort([](const FPlanBox& A, const FPlanBox& B){ return A.Lo[0] < B.Lo[0]; });
        Error = TEXT("Overlap");
        for (int32 I = 0; I < Boxes.Num(); ++I)
        {
            const FPlanBox& L = Boxes[I];
            for (int32 J = I+1; J < Boxes.Num(); ++J)
            {
                const FPlanBox& R = Boxes[J];
                if (R.Lo[0] > L.Hi[0] + PlanContact) break;
                bool Overlap = true;
                for (int32 K = 0; K < 3; ++K)
                    if (FMath::Min(L.Hi[K], R.Hi[K]) - FMath::Max(L.Lo[K], R.Lo[K]) <= PlanContact)
                    {
                        Overlap = false;
                        break;
                    }
                if (Overlap) return false;
            }
        }
        Plan.Cost = Cost;
        Plan.Digest = PlanHash(PartRows(Plan));
        Error = TEXT("OK");
        return true;
    }

    bool DecodePlans(FPlanFile& Data)
    {
        const TArray<uint8>& Raw = Data.Bytes;
        FString& Error = Data.Status;
        Error = TEXT("Incompatible");
        if (Raw.Num() >= 12 && !FMemory::Memcmp(Raw.GetData(), "BLUEPRINTS ", 11) &&
            (Raw[11] != '1' || (Raw.Num() >= 13 && Raw[12] != ' '))) return false;
        Error = TEXT("Truncated");
        if (Raw.IsEmpty() || Raw.Num() > MaxPlanBytes || Raw.Last() != '\n') return false;
        int32 Lines = 0, Width = 0;
        for (uint8 C : Raw)
        {
            if (C == '\n') { ++Lines; Width = 0; }
            else if (C < 32 || C > 126 || ++Width > 128) return false;
        }
        if (Lines < 5 || Lines > 5 + 3 * MaxPlanPieces) return false;
        const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Raw.GetData()), Raw.Num());
        TArray<FString> Rows, Fields;
        FString(Converted.Length(), Converted.Get()).LeftChop(1).ParseIntoArray(Rows, TEXT("\n"), false);
        if (Rows.Num() != Lines) return false;
        Error = TEXT("Checksum");
        const int32 Payload = Raw.Num() - Rows.Last().Len() - 1;
        if (!Rows.Last().Equals(TEXT("SHA1 ") + Digest(Raw.GetData(), Payload))) return false;
        Error = TEXT("Header");
        Rows[0].ParseIntoArray(Fields, TEXT(" "), false);
        if (Fields.Num() != 5 || !Fields[0].Equals(TEXT("BLUEPRINTS")) || Fields[1] != TEXT("1") ||
            !Number(Fields[2], 1, MaxSequence, Data.Seq) || !Fields[3].Equals(TEXT("mm")) ||
            !Fields[4].Equals(TEXT("nm"))) return false;
        int32 Row = 1;
        bool Seen[3] = {};
        for (int32 I = 0; I < 3; ++I)
        {
            Error = TEXT("Slot");
            if (Row >= Lines-1) return false;
            Rows[Row++].ParseIntoArray(Fields, TEXT(" "), false);
            int64 Slot = 0, Count = 0;
            if (Fields.Num() != 3 || !Fields[0].Equals(TEXT("SLOT")) ||
                !Number(Fields[1], 7, 9, Slot) || Seen[Slot-7]) return false;
            Seen[Slot-7] = true;
            Error = TEXT("Count");
            if (!Number(Fields[2], 0, MaxPlanPieces, Count) || Count == 1 || Count > Lines-Row-1) return false;
            FStudyPlan& Plan = Data.Slots[Slot-7];
            for (int32 J = 0; J < Count; ++J)
            {
                Rows[Row++].ParseIntoArray(Fields, TEXT(" "), false);
                Error = TEXT("Material");
                if (Fields.Num() != 9 || !Fields[0].Equals(TEXT("PART")) ||
                    !Fields[1].Equals(TEXT("WOOD_FIXED")) || !Fields[2].Equals(TEXT("BOX"))) return false;
                FStudyPlanPart& Part = Plan.Parts.AddDefaulted_GetRef();
                Error = TEXT("Size");
                for (int32 Axis = 0; Axis < 3; ++Axis)
                {
                    int64 Size;
                    if (!Number(Fields[3+Axis], 1, 2000, Size)) return false;
                    Part.Size[Axis] = int32(Size);
                }
                Error = TEXT("Offset");
                if (!Number(Fields[6], -MaxOffset, MaxOffset, Part.X) ||
                    !Number(Fields[7], -MaxOffset, MaxOffset, Part.Y) ||
                    !Number(Fields[8], -MaxOffset, MaxOffset, Part.Z)) return false;
            }
            if (Count && !CanonicalPlan(Plan, Error, true)) return false;
        }
        Error = TEXT("Count");
        if (Row != Lines-1) return false;
        Error = TEXT("OK");
        return true;
    }
}

bool FStudyPlanStore::Less(const FStudyPlanPart& A, const FStudyPlanPart& B)
{
    const int64 AZ = A.Z - A.Size.Z * StudyStore::PlanHalf;
    const int64 BZ = B.Z - B.Size.Z * StudyStore::PlanHalf;
    if (AZ != BZ) return AZ < BZ;
    if (A.X != B.X) return A.X < B.X;
    if (A.Y != B.Y) return A.Y < B.Y;
    if (A.Size.X != B.Size.X) return A.Size.X < B.Size.X;
    if (A.Size.Y != B.Size.Y) return A.Size.Y < B.Size.Y;
    return A.Size.Z < B.Size.Z;
}

bool FStudyPlanStore::Normalize(FStudyPlan& Plan, FString& Error)
{
    return StudyStore::CanonicalPlan(Plan, Error, false);
}

namespace StudyStore
{
    void TracePlan(int32 Index, const FStudyPlan& Plan, int64 Seq, const TCHAR* Phase)
    {
        UE_LOG(LogTemp, Display, TEXT("PlanSlot phase=%s slot=%d seq=%lld count=%d cost=%lld digest=%s"),
            Phase, Index + 7, Seq, Plan.Parts.Num(), Plan.Cost,
            Plan.Digest.IsEmpty() ? TEXT("none") : *Plan.Digest);
        if (!FParse::Param(FCommandLine::Get(), TEXT("WorldTrace"))) return;
        for (int32 I = 0; I < Plan.Parts.Num(); ++I)
        {
            const FStudyPlanPart& P = Plan.Parts[I];
            UE_LOG(LogTemp, Display, TEXT("PlanPart phase=%s slot=%d seq=%lld index=%d size=%d,%d,%d nm=%lld,%lld,%lld"),
                Phase, Index + 7, Seq, I, P.Size.X, P.Size.Y, P.Size.Z, P.X, P.Y, P.Z);
        }
    }
}

void FStudyPlanStore::Open(const FString& LockedDirectory, bool bWorldReadOnly)
{
    using namespace StudyStore;
    const double Begin = FPlatformTime::Seconds();
    *this = FStudyPlanStore{};
    Directory = LockedDirectory;
    const TCHAR* Source = TEXT("None");
    if (!Directory.IsEmpty())
    {
        auto Inspect = [this](FPlanFile& File, const TCHAR* Name, const TCHAR* Path)
        {
            const bool OK = Read(Directory / Path, File.Bytes, File.Status, MaxPlanBytes) && DecodePlans(File);
            UE_LOG(LogTemp, Display, TEXT("PlanCandidate slot=%s status=%s seq=%lld"), Name, *File.Status, File.Seq);
            return OK;
        };
        FPlanFile Main, Backup;
        const bool MainOK = Inspect(Main, TEXT("Primary"), TEXT("Blueprints.dat"));
        const bool BackupOK = Inspect(Backup, TEXT("Backup"), TEXT("Blueprints.bak"));
        const bool Missing = Main.Status == TEXT("Missing") && Backup.Status == TEXT("Missing");
        const bool Conflict = MainOK && BackupOK && Main.Seq == Backup.Seq && Main.Bytes != Backup.Bytes;
        const bool Unknown = Main.Status == TEXT("Incompatible") || Backup.Status == TEXT("Incompatible");
        const bool Unreadable = Main.Status == TEXT("IO") || Backup.Status == TEXT("IO") ||
            Main.Status == TEXT("Oversize") || Backup.Status == TEXT("Oversize");
        bPreserveMain = !MainOK && Main.Status != TEXT("Missing");
        bPreserveBackup = !BackupOK && Backup.Status != TEXT("Missing");
        FPlanFile* Best = MainOK ? &Main : nullptr;
        if (BackupOK && (!Best || Backup.Seq > Best->Seq)) Best = &Backup;
        bReadOnly = bWorldReadOnly || Unknown || Unreadable || Conflict || (!Best && !Missing);
        if (Best && !Conflict)
        {
            for (int32 I = 0; I < 3; ++I) Slots[I] = MoveTemp(Best->Slots[I]);
            Sequence = Best->Seq;
            if (Best == &Main)
            {
                Source = TEXT("Primary");
                PrimaryBytes = MoveTemp(Main.Bytes);
            }
            else
            {
                Source = TEXT("Backup");
                Message = TEXT("图纸已回退至备份");
            }
        }
        else if (Missing) Source = TEXT("New");
        if (Unknown) Message = Best == &Backup ? TEXT("图纸版本未知 · 备份只读") : TEXT("图纸版本未知 · 只读");
        else if (Unreadable) Message = TEXT("图纸读取失败 · 只读");
        else if (Conflict) Message = TEXT("图纸序号冲突 · 只读");
        else if (!Best && !Missing) Message = TEXT("图纸损坏 · 已保护原件");
    }
    UE_LOG(LogTemp, Display, TEXT("PlanLoad pid=%u seq=%lld source=%s readonly=%d slots=%d,%d,%d ms=%.4f"),
        FPlatformProcess::GetCurrentProcessId(), Sequence, Source, int(bReadOnly),
        Slots[0].Parts.Num(), Slots[1].Parts.Num(), Slots[2].Parts.Num(), (FPlatformTime::Seconds() - Begin)*1000.);
    for (int32 I = 0; I < 3; ++I) TracePlan(I, Slots[I], Sequence, TEXT("Load"));
}

bool FStudyPlanStore::Save(int32 Slot, const FStudyPlan& Plan, FString& Error)
{
    using namespace StudyStore;
    Error = TEXT("ReadOnly");
    if (bReadOnly || Directory.IsEmpty() || Slot < 0 || Slot > 2) return false;
    if (Plan.Parts == Slots[Slot].Parts)
    {
        Error = TEXT("Same");
        return true;
    }
    const double Begin = FPlatformTime::Seconds();
    auto Write = [&]() -> bool
    {
        Error = TEXT("Sequence");
        if (Sequence >= MaxSequence) return false;
        FStudyPlan Next[3] = { Slots[0], Slots[1], Slots[2] };
        Next[Slot] = Plan;
        FPlanFile Check;
        Check.Bytes = EncodePlans(Next, Sequence + 1);
        if (!DecodePlans(Check)) { Error = Check.Status; return false; }
        const FString Main = Directory / TEXT("Blueprints.dat");
        const FString Backup = Directory / TEXT("Blueprints.bak");
        const FString Pending = Main + TEXT(".pending");
        const FString Prior = Backup + TEXT(".pending");
        if (!Stage(Pending, Check.Bytes, Error, MaxPlanBytes)) return false;
        Error = TEXT("KeepOriginal");
        if (!Archive(Main, bPreserveMain)) return false;
        if (!PrimaryBytes.IsEmpty())
        {
            if (!Archive(Backup, bPreserveBackup) || !Stage(Prior, PrimaryBytes, Error, MaxPlanBytes)) return false;
            // Detect a locked or read-only primary before rotating either committed file.
            Error = TEXT("PrimaryBlocked");
            const DWORD Attr = ::GetFileAttributesW(*Main);
            if (Attr == INVALID_FILE_ATTRIBUTES ||
                (Attr & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
            HANDLE Ready = ::CreateFileW(*Main, DELETE, FILE_SHARE_DELETE | FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (Ready == INVALID_HANDLE_VALUE) return false;
            ::CloseHandle(Ready);
            Error = TEXT("BackupReplace");
            if (!Replace(Prior, Backup)) return false;
        }
        // If the backup was selected on open it is already the previous valid generation.
        Error = TEXT("PrimaryReplace");
        if (!Replace(Pending, Main)) return false;
        PrimaryBytes = MoveTemp(Check.Bytes);
        Sequence = Check.Seq;
        Slots[Slot] = MoveTemp(Check.Slots[Slot]);
        Message.Reset();
        Error = TEXT("Saved");
        return true;
    };
    const bool Saved = Write();
    const FStudyPlan& Active = Slots[Slot];
    UE_LOG(LogTemp, Display, TEXT("PlanCommit pid=%u slot=%d seq=%lld result=%s count=%d cost=%lld digest=%s ms=%.4f"),
        FPlatformProcess::GetCurrentProcessId(), Slot+7, Sequence, *Error, Active.Parts.Num(), Active.Cost,
        Active.Digest.IsEmpty() ? TEXT("none") : *Active.Digest, (FPlatformTime::Seconds() - Begin)*1000.);
    TracePlan(Slot, Active, Sequence, Saved ? TEXT("Saved") : TEXT("Retained"));
    return Saved;
}

void FStudyBuilder::ReleaseWorld()
{
    Presets.bReadOnly = true;
    Plans.bReadOnly = true;
    // Session lease survives room travel and is closed at GameInstance shutdown.
    if (WriteLock && !bSessionLease) ::CloseHandle(WriteLock);
    WriteLock = nullptr;
    bQA = false; bPlayerProfile=false;
}

void FStudyBuilder::OpenWorld(AStudyCharacter& Player)
{
    using namespace StudyStore;
    const double Begin = FPlatformTime::Seconds();
    auto Protect = [this](const TCHAR* Text)
    {
        bReadOnly = true;
        SaveMessage = Text;
    };

    auto NoStorage = [&](const TCHAR* Text)
    {
        Protect(Text);
        UE_LOG(LogTemp, Display, TEXT("WorldLoad pid=%u world=none seq=0 source=None readonly=1 count=0 stock=%lld next=1 ms=%.4f nextgroup=1 version=0"),
            FPlatformProcess::GetCurrentProcessId(), int64(0), (FPlatformTime::Seconds()-Begin)*1000.);
        Presets.Open(FString(), true);
        Plans.Open(FString(), true);
        if (SceneOK(Player)) TraceState(Player, TEXT("Load"));
    };
    // Even an empty or malformed QA override must never fall back to the player's study.
    WorldDirectory.Reset();
    Typing = FStudyTyping();
    bQA = false; bPlayerProfile=false;
    if (!SceneOK(Player))
    {
        UE_LOG(LogTemp, Error, TEXT("WorldStorage state=MissingScene"));
        NoStorage(TEXT("房间原件登记不完整，无法打开存档"));
        return;
    }
    UE_LOG(LogTemp, Display, TEXT("SceneManifest version=%s digest=%s total=%lld mapping=%s"),
        SceneRates::Version, SceneRates::Digest, SceneRates::P, DormMapK::Digest);
    ::SetLastError(ERROR_SUCCESS);
    const bool IsTest = ::GetEnvironmentVariableW(TEXT("WORLDUE_QA_DIR"), nullptr, 0) != 0 ||
        ::GetLastError() != ERROR_ENVVAR_NOT_FOUND;
    if(!IsTest)
    {
        // Never interpret a profile name or command line as a filesystem path.
        FString Name=FPlatformMisc::GetEnvironmentVariable(TEXT("MARCH_WORLD_PROFILE"));
        bool Safe=Name.Len()<=36;
        for(TCHAR C:Name)
            Safe&=(C>='A'&&C<='Z')||(C>='a'&&C<='z')||(C>='0'&&C<='9')||C=='_';
        FString Root=FPlatformProcess::UserSettingsDir();
        FPaths::NormalizeDirectoryName(Root);
        Safe=Safe&&!FPaths::IsRelative(Root)&&SafeEntry(Root);
        auto Descend=[&](const FString& Part)
        {
            Root/=Part;
            if(!Safe)return;
            if(!::CreateDirectoryW(*Root,nullptr)&&::GetLastError()!=ERROR_ALREADY_EXISTS){Safe=false;return;}
            Safe=SafeEntry(Root);
        };
        Descend(TEXT("MarchWorld"));Descend(TEXT("Worlds"));
        Descend(Name.IsEmpty()?FString(TEXT("Player")):FString(TEXT("User_"))+Name);
        if(Safe&&SafeEntry(Root/TEXT("Study.lock"),false))WorldDirectory=Root;
    }
    UE_LOG(LogTemp, Display, TEXT("WorldStorage mode=%s path=%s"), IsTest ? TEXT("QA") : TEXT("Player"), *WorldDirectory);
    if (WorldDirectory.IsEmpty())
    {
        NoStorage(TEXT("无法打开存档目录   /   只读"));
        return;
    }
    const FString Lock = WorldDirectory / TEXT("Study.lock");
    auto* Session=Cast<UMarchSession>(Player.GetGameInstance());
    if(!Session || (Session->Lease&&Session->Folder!=WorldDirectory)){NoStorage(TEXT("会话根目录不匹配"));return;}
    HANDLE Writer = Session->Lease?Session->Lease : ::CreateFileW(*Lock, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (Writer == INVALID_HANDLE_VALUE)
    {
        NoStorage(TEXT("存档被占用或无法写入   /   只读"));
        UE_LOG(LogTemp, Display, TEXT("WorldStorage state=Locked"));
        return;
    }
    Session->Lease=Writer;Session->Folder=WorldDirectory;bSessionLease=true;
    WriteLock = Writer;
    bQA = IsTest; bPlayerProfile=!IsTest;
    UE_LOG(LogTemp, Display, TEXT("WorldStorage state=Acquired"));

    if(!Player.bHarbor&&FWoodPivot::Enabled())PivotTool=MakeShared<FWoodPivot>(Player);
    if(!Session->Loading)ScanWorlds(Player);
}
namespace
{
    FString SlotName(int Slot){return Slot?FString::Printf(TEXT("Room%d"),Slot):TEXT("Study");}
    bool SafePair(const FString& Stem)
    {
        return SafeEntry(Stem+TEXT(".world"),false) && SafeEntry(Stem+TEXT(".bak"),false)
            && SafeEntry(Stem+TEXT(".world.pending"),false) && SafeEntry(Stem+TEXT(".bak.pending"),false);
    }
}
namespace
{
    // Creating a new slot never truncates or rotates an existing save.
    bool NewWorldFile(const FString& Path,const TArray<uint8>& Bytes)
    {
        if(Bytes.IsEmpty()||!SafeEntry(Path,false))return false;
        HANDLE H=::CreateFileW(*Path,GENERIC_WRITE,0,nullptr,CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL|FILE_FLAG_WRITE_THROUGH|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(H==INVALID_HANDLE_VALUE)return false;
        DWORD Done=0;
        const bool OK=::WriteFile(H,Bytes.GetData(),Bytes.Num(),&Done,nullptr)&&Done==DWORD(Bytes.Num())&&::FlushFileBuffers(H);
        ::CloseHandle(H);
        return OK;
    }
}
int FStudyBuilder::OpenVehicle(AStudyCharacter& Player)
{
    if(!PlayerProfile()||Player.bHarbor||FreeSlot<0||FreeSlot>9999||!SafeEntry(WorldDirectory))return -1;
    const int Slot=FreeSlot;
    const auto Stem=WorldDirectory/SlotName(Slot);
    if(!SafePair(Stem)||::GetFileAttributesW(*(Stem+TEXT(".world")))!=INVALID_FILE_ATTRIBUTES||
        ::GetFileAttributesW(*(Stem+TEXT(".bak")))!=INVALID_FILE_ATTRIBUTES)return -1;
    const auto Path=FPaths::ProjectContentDir()/TEXT("Stories");
    TArray<uint8> Kit,Copper;
    if(!FFileHelper::LoadFileToArray(Kit,*(Path/TEXT("Workshop.seed")))||
       !FFileHelper::LoadFileToArray(Copper,*(Path/TEXT("Circuit.seed")))||
       StudyStore::Digest(Kit.GetData(),Kit.Num())!=TEXT("DAC11CEEF33CAE9856ED715A1694B709D83C4F69")||
       StudyStore::Digest(Copper.GetData(),Copper.Num())!=TEXT("9A7881AF2B5E1D6B69EB6307EDB5446E00E5B2F5"))return -1;
    StudyStore::FSnapshot Model;
    FString Why;
    if(!StudyStore::Decode(Kit,MaxPieces,Model,Why)||Model.Study||Model.Unlocked)return -1;
    Model.World=TEXT("ED01CA70")+FGuid::NewGuid().ToString(EGuidFormats::Digits).Mid(8);
    auto Bytes=StudyStore::Encode(Model);
    StudyStore::FSnapshot Test;
    if(!StudyStore::Decode(Bytes,MaxPieces,Test,Why)||Test.World!=Model.World||Test.Links!=Model.Links)return -1;
    const auto Kind=FString::Printf(TEXT("Copper02_%04d_Dorm_%s"),Slot,*Model.World);
    const auto Header=Kind+TEXT(" 1 1 ")+StudyStore::Digest(Copper.GetData(),Copper.Num())+TEXT("\n");
    FTCHARToUTF8 Head(*Header);
    TArray<uint8> Packed;
    Packed.Append(reinterpret_cast<const uint8*>(Head.Get()),Head.Length());Packed.Append(Copper);
    if(!NewWorldFile(WorldDirectory/(Kind+TEXT(".dat")),Packed))return -1;
    // Only the last rename can expose a new world to the catalog.
    auto Pending=Stem+TEXT(".world.")+Model.World+TEXT(".pending");
    if(!NewWorldFile(Pending,Bytes)||!::MoveFileExW(*Pending,*(Stem+TEXT(".world")),MOVEFILE_WRITE_THROUGH))return -1;
    ScanWorlds(Player);
    return Worlds.ContainsByPredicate([&](const auto& V){return V.Valid&&V.Vehicle&&V.Slot==Slot;})?Slot:-1;
}
bool FStudyBuilder::RetireVehicle(AStudyCharacter& Player,int Slot)
{
    if(!PlayerProfile()||Slot<0||Slot>9999||!SafeEntry(WorldDirectory)||
       !Worlds.ContainsByPredicate([&](const auto& V){return V.Vehicle&&V.Valid&&V.Slot==Slot;}))return false;
    const auto Stem=WorldDirectory/SlotName(Slot);
    StudyStore::FSnapshot Test;
    FString Why;TArray<uint8> Data;
    if(!SafePair(Stem)||!StudyStore::Read(Stem+TEXT(".world"),Data,Why)||
       !StudyStore::Decode(Data,MaxPieces,Test,Why)||!Test.World.StartsWith(TEXT("ED01CA70")))return false;
    FTCHARToUTF8 Mark(*Test.World);TArray<uint8> Flag;
    Flag.Append(reinterpret_cast<const uint8*>(Mark.Get()),Mark.Length());
    if(!NewWorldFile(Stem+TEXT(".retired"),Flag))return false;
    ScanWorlds(Player);
    return true;
}
void FStudyBuilder::ScanWorlds(AStudyCharacter& Player)
{
    using namespace StudyStore;
    check(Leased());
    auto& FS=IFileManager::Get();
    TArray<FString> Names;
    FS.FindFiles(Names,*(WorldDirectory / TEXT("*")),true,false);
    Worlds.Reset();
    TSet<int> Indices,Reserved;
    for(const auto& Name:Names)
    {
        FString Id=FPaths::GetBaseFilename(Name);
        if(PlayerProfile()&&Name.EndsWith(TEXT(".retired")))
        {
            int64 Number=0;
            if(Id==TEXT("Study"))Reserved.Add(0);
            else if(Id.StartsWith(TEXT("Room"))&&StudyStore::Number(Id.Mid(4),1,9999,Number))Reserved.Add(int(Number));
        }
        if(!Name.EndsWith(TEXT(".world")) && !Name.EndsWith(TEXT(".bak")))continue;
        if(Id==TEXT("Study"))Indices.Add(0);
        if(Id.StartsWith(TEXT("Room")))
        {
            int64 Num=0;
            if(StudyStore::Number(Id.Mid(4),1,9999,Num) && Id==SlotName(int(Num)))Indices.Add(int(Num));
        }
    }
    FreeSlot=0;
    while(Indices.Contains(FreeSlot)||Reserved.Contains(FreeSlot))++FreeSlot;
    for(int Slot:Indices)
    {
        const auto Stem=WorldDirectory/SlotName(Slot);
        auto& Entry=Worlds.AddDefaulted_GetRef();
        Entry.Slot=Slot;
        Entry.Label=FString::Printf(TEXT("世界 %02d"),Slot+1);
        if(!SafePair(Stem))continue;
        for(const TCHAR* Suffix:{TEXT(".world"),TEXT(".bak")})
        {
            FString Path=Stem+Suffix;
            FSnapshot Data;TArray<uint8> Bytes;FString Error;
            if(!Read(Path,Bytes,Error)||!Decode(Bytes,MaxPieces,Data,Error) || (Entry.Valid && Data.Seq<=Entry.Seq))continue;
            TMap<int32,FPart> Layout,Other;
            for(const FPiece& Q:Data.Pieces)
            {
                auto& V=(Q.Gallery?Other:Layout).Add(Q.Id);
                V.Size=Q.Size;V.Group=Q.Group;V.VolumeMM3=int64(Q.Size.X)*Q.Size.Y*Q.Size.Z;
                V.Box=FBox::BuildAABB(Q.Center,FVector(Q.Size.X,Q.Size.Y,Q.Size.Z)*(UnitsPerMM*.5));
            }
            if(!ValidateLayout(Player,Layout,Error,nullptr,Data.Removed,0)||!ValidateLayout(Player,Other,Error,nullptr,Data.Removed,1))continue;
            Entry.Harbor=Data.Study;
            Entry.Vehicle=PlayerProfile()&&Data.World.StartsWith(TEXT("ED01CA70"));
            Entry.Label=FString::Printf(TEXT("%s %02d · %s"),Entry.Vehicle?TEXT("试车"):TEXT("世界"),Slot+1,Data.Study?TEXT("书房"):TEXT("寝室"));
            Entry.Seq=Data.Seq;Entry.Stock=Data.Stock;Entry.Count=Data.Pieces.Num();
            Entry.Time=FS.GetTimeStamp(*Path);Entry.Valid=true;
        }
        if(Entry.Vehicle&&Reserved.Contains(Slot))Worlds.Pop();
    }
    Worlds.Sort([](const auto& A,const auto& D){return A.Valid!=D.Valid?A.Valid:A.Time>D.Time;});
    UE_LOG(LogTemp,Display,TEXT("WorldCatalog count=%d free=%d recent=%d"),Worlds.Num(),FreeSlot,Worlds.Num()?Worlds[0].Slot:-1);
}
void FStudyBuilder::EnterWorld(AStudyCharacter& Player,int Slot)
{
    using namespace StudyStore;
    const double Begin=FPlatformTime::Seconds();
    check(Leased());
    auto Protect=[this](const TCHAR* Text){bReadOnly=true;SaveMessage=Text;};
    CurrentSlot=Slot;Prefix=SlotName(Slot);
    if(Slot<0 || Slot>9999 || !SafePair(WorldDirectory/Prefix))
    {
        Protect(TEXT("进度路径异常，已停止加载"));
        FPlatformMisc::RequestExit(false);
        return;
    }
    UE_LOG(LogTemp,Display,TEXT("WorldChoice slot=%d file=%s frame=%llu"),Slot,*Prefix,GFrameCounter);
    struct FCandidate
    {
        FString Name, Error;
        FSnapshot Data;
        TArray<uint8> Bytes;
        TMap<int32, FPart> Layout,Other;
        bool Good = false;
    };
    auto Inspect = [&](FCandidate& C, const TCHAR* Name, const TCHAR* File)
    {
        C.Name = Name;
        if (Read(WorldDirectory / File, C.Bytes, C.Error) && Decode(C.Bytes, MaxPieces, C.Data, C.Error))
        {
            for (const FPiece& P : C.Data.Pieces)
            {
                FPart& Part = (P.Gallery==Player.bHarbor?C.Layout:C.Other).Add(P.Id);
                Part.Size = P.Size;
                Part.Group = P.Group;
                Part.VolumeMM3 = int64(P.Size.X) * P.Size.Y * P.Size.Z;
                Part.Box = FBox::BuildAABB(P.Center, FVector(P.Size.X, P.Size.Y, P.Size.Z) * (UnitsPerMM * .5));
            }
            C.Good = ValidateScene(Player, C.Layout, C.Data.Removed, false, C.Error)
                && ValidateLayout(Player,C.Other,C.Error,nullptr,C.Data.Removed,int(!Player.bHarbor));
            if(C.Good)
            {
                auto& Dorm=Player.bHarbor?C.Other:C.Layout;
                TArray<int32> HereFree,ThereFree;
                for(int32 Id:C.Data.Unfixed)(C.Layout.Contains(Id)?HereFree:ThereFree).Add(Id);
                const TArray<FWoodAxis> None;
                for(const auto& Axis:C.Data.Links)if(!MountCompatible(Dorm,Axis))C.Good=false;
                if(!StableGraph(C.Layout,Player.bHarbor?None:C.Data.Links,HereFree)||
                   !StableGraph(C.Other,Player.bHarbor?C.Data.Links:None,ThereFree))C.Good=false;
                if(!C.Good)C.Error=TEXT("AxisLayout");
            }
            if (C.Good) C.Error = TEXT("OK");
        }
        UE_LOG(LogTemp, Display, TEXT("WorldCandidate slot=%s status=%s seq=%lld count=%d stock=%lld nextgroup=%d version=%d removed=%lld"),
            *C.Name, *C.Error, C.Data.Seq, C.Data.Pieces.Num(), C.Data.Stock, C.Data.NextGroup, C.Data.Version,
            int64(C.Data.Removed));
    };
    FCandidate Primary, Backup;
    Inspect(Primary, TEXT("Primary"), *(Prefix+TEXT(".world")));
    Inspect(Backup, TEXT("Backup"), *(Prefix+TEXT(".bak")));
    FCandidate* Best = Primary.Good ? &Primary : nullptr;
    if (Backup.Good && (!Best || Backup.Data.Seq > Best->Data.Seq)) Best = &Backup;
    const bool Incompatible = Primary.Error == TEXT("Incompatible") || Backup.Error == TEXT("Incompatible");
    const bool Unreadable = Primary.Error == TEXT("IO") || Backup.Error == TEXT("IO") ||
        Primary.Error == TEXT("Oversize") || Backup.Error == TEXT("Oversize");
    const bool WorldConflict = Primary.Good && Backup.Good && (Primary.Data.World != Backup.Data.World ||
        (Primary.Data.Seq == Backup.Data.Seq && Primary.Bytes != Backup.Bytes));
    bPreserveMain = !Primary.Good && Primary.Error != TEXT("Missing");
    bPreserveBackup = !Backup.Good && Backup.Error != TEXT("Missing");
    ActiveSource = TEXT("None");
    int32 LoadedVersion = 0;
    if (WorldConflict)
    {
        Protect(TEXT("存档世界或序号冲突   /   只读"));
    }
    else if (Best)
    {
        FString Error;
        if (!InstallLayout(Player, Best->Layout, Error))
        {
            UE_LOG(LogTemp, Display, TEXT("WorldInstall failed=%s"), *Error);
            Protect(TEXT("恢复失败，已保护存档   /   只读"));
        }
        else
        {
            Away=MoveTemp(Best->Other);AwayMM3=0;
            for(const auto& It:Away)AwayMM3+=It.Value.VolumeMM3;
            PortalOpen=Best->Data.Unlocked;
            SavedRoom=Best->Data.Study;
            DormLight=Best->Data.Light;StudyNight=Best->Data.Night;
            WorldId = Best->Data.World;
            Sequence = Best->Data.Seq;
            NextId = Best->Data.Next;
            NextGroup = Best->Data.NextGroup;
            NextLink = Best->Data.NextLink;
            LoadedVersion = Best->Data.Version;
            BalanceMM3 = Best->Data.Stock;
            static_cast<FStudyTypedLine&>(Typing) = Best->Data.Keyboard;
            ApplyScene(Player, Best->Data.Removed);
            if (bReadOnly || Removed != Best->Data.Removed)
            {
                // ApplyScene already requested a safe exit. Never expose a
                // partly installed world or allow any file to be written.
                ReleaseWorld();
                return;
            }
            CommittedBytes = MoveTemp(Best->Bytes);
            ActiveSource = Best->Name;
            Audit();
            SaveMessage = Best == &Backup ?
                FString::Printf(TEXT("已回退至备份   /   恢复 %d 块"), Count) :
                FString::Printf(TEXT("已恢复%s   /   本房自建 %d 块"),Player.bHarbor?TEXT("书房"):TEXT("寝室"),Count);
            SaveUntil = FPlatformTime::Seconds() + (Best == &Backup ? 9. : 5.);
        }
    }
    else if (Primary.Error == TEXT("Missing") && Backup.Error == TEXT("Missing"))
    {
        do{WorldId = FGuid::NewGuid().ToString(EGuidFormats::Digits);}while(WorldId.StartsWith(TEXT("ED01CA70")));
        ActiveSource = TEXT("New");
        SaveMessage = Player.bHarbor?TEXT("书房 · 夕照"):TEXT("新寝室   /   木材为零，请先取材");
        SaveUntil = FPlatformTime::Seconds() + 4.;
    }
    else
    {
        Protect(TEXT("存档损坏，已保护原件   /   只读"));
    }
    if(Best&&!bReadOnly)
    {
        FString Why;
        bool OK=SyncHinges(Player,Best->Data.Links,Why,true);
        if(OK)OK=ApplyFrame(Player,Best->Data.Rig,Why);
        // FREE is an explicit reversible release. Recorded centres are evidence,
        // never a licence to teleport a body through a changed support or hinge.
        for(int32 Id:Best->Data.Unfixed)
        {
            if(!Parts.Contains(Id)){RemoteFree.Add(Id);continue;}
            if(!OK||!ActivateFree(Player,Id)){OK=false;Why=TEXT("FreeBody");break;}
            UE_LOG(LogTemp,Display,TEXT("MultiRestore id=%d previous=%s home=%s"),Id,
                *(Best->Data.Observed.FindChecked(Id)/6.4).ToString(),*(OriginBox.GetCenter()/6.4).ToString());
            Flight.Reset();LooseId=0;
        }
        if(!OK)
        {
            Protect(TEXT("活动木件恢复失败，已保护原存档，请重新载入"));
            UE_LOG(LogTemp,Warning,TEXT("PivotLoad protected=1 why=%s"),*Why);
        }
        else if(Released.Num())SaveMessage=FString::Printf(TEXT("已恢复 %d 套轴 · %d 件散木在原位重新释放"),Hinges.Num(),Released.Num());
        Audit();
    }
    if (Incompatible) Protect(TEXT("场景清单或存档版本不兼容，已保护原件   /   只读"));
    else if (Unreadable) Protect(TEXT("存档读取失败，已保护原件   /   只读"));

    UE_LOG(LogTemp, Display, TEXT("WorldLoad pid=%u world=%s seq=%lld source=%s readonly=%d count=%d stock=%lld next=%d ms=%.4f nextgroup=%d version=%d removed=%lld remaining=%lld"),
        FPlatformProcess::GetCurrentProcessId(), WorldId.IsEmpty() ? TEXT("none") : *WorldId, Sequence,
        *ActiveSource, int(bReadOnly), Count, BalanceMM3, NextId, (FPlatformTime::Seconds()-Begin)*1000.,
        NextGroup, LoadedVersion, int64(Removed), SceneRates::P - SceneRates::Credit(Removed));
    UE_LOG(LogTemp, Display, TEXT("KeyLoad world=%s seq=%lld source=%s line=%s caps=%d num=%d scroll=%d success=%d shift=0 held=-"),
        WorldId.IsEmpty()?TEXT("none"):*WorldId, Sequence, *ActiveSource, *Typing.Hex(), int(Typing.bCaps), int(Typing.bNum),
        int(Typing.bScroll), int(Typing.bSuccess));
    Journal.Reset();
    Journal.Add(FVersion{CommittedBytes,TEXT("进入世界"),0});
    Cursor=0;
    PendingCursor=-1;
    PendingTitle.Reset();
    PendingCount=0;
    HistoryTrace(TEXT("Start"),TEXT("OK"),0,0);
    Presets.Open(WorldDirectory, bReadOnly);
    Plans.Open(WorldDirectory, bReadOnly);
    TraceState(Player, TEXT("Load"));
    Summary(Player,TEXT("Load"));
    if(Player.bHarbor && false)GalleryReview(Player);
    if(LoadedVersion==4 && !bReadOnly && !Player.bHarbor)
    {
        UE_LOG(LogTemp,Display,TEXT("UpgradeStart world=%s seq=%lld exactSuccess=%d"),*WorldId,Sequence,int(PortalOpen));
        SaveNow(Player);
    }
}

void FStudyBuilder::SaveNow(AStudyCharacter& Player)
{
    if(bReadOnly||!Leased())return;
    if(!bDirty)bExplicitSave=true;
    Commit(Player);
}
void FStudyBuilder::RetrySave(AStudyCharacter& Player)
{
    if (bDirty && !bReadOnly) Commit(Player);
}

void FStudyBuilder::Commit(AStudyCharacter& Player,const TCHAR* Operation,int32 Affected)
{
    using namespace StudyStore;
    // A keyboard-only transaction can persist an in-flight wood piece, but
    // records only its original fixed box, leaving the live body unchanged.
    const bool TypeOnly=Typing.bSavePending||bExplicitSave;
    if ((IsLoose() && !TypeOnly) || bReadOnly || !WriteLock) return;
    if(!bDirty && !TypeOnly){PendingTitle=Operation;PendingCount=Affected;}
    bDirty = true;
    const double Begin = FPlatformTime::Seconds();
    const FString Main = WorldDirectory / (Prefix+TEXT(".world"));
    const FString Backup = WorldDirectory / (Prefix+TEXT(".bak"));
    const FString Pending = Main + TEXT(".pending");
    const FString Prior = Backup + TEXT(".pending");
    FString WriteStatus;
    auto Write = [&]() -> bool
    {
        if(!SafePair(WorldDirectory/Prefix)){WriteStatus=TEXT("Path");return false;}
        WriteStatus = TEXT("Scene");
        if (!SceneOK(Player) || !SceneRates::Valid(Removed)) return false;
        WriteStatus = TEXT("Ledger");
        if (Sequence >= MaxSequence || Count != Parts.Num() || BalanceMM3 < 0 ||
            BalanceMM3 > SceneRates::P || Measure() != SceneRates::Credit(Removed) - BalanceMM3) return false;
        FSnapshot Next;
        Next.NextLink=NextLink;Next.Links=Axes();Next.Unfixed=FreeIds();Next.Rig=FrameState(Player.bHarbor);
        for(const auto& Link:Next.Links)
            if(!FWoodPivot::Enabled()||!MountCompatible(Player.bHarbor?Away:Parts,Link))
            {WriteStatus=TEXT("AxisLayout");return false;}
        TArray<int32> LocalFree;Released.GetKeys(LocalFree);
        if(!StableGraph(Parts,Player.bHarbor?TArray<FWoodAxis>{}:Next.Links,LocalFree)||
           !StableGraph(Away,Player.bHarbor?Next.Links:TArray<FWoodAxis>{},RemoteFree))
        {WriteStatus=TEXT("MovingSupport");return false;}
        for(int32 Id:Next.Unfixed)
        {
            const auto* Part=Parts.Find(Id);
            FVector At=Part&&Part->Body.IsValid()?Part->Body->GetComponentLocation():Away.FindChecked(Id).Box.GetCenter();
            if(At.ContainsNaN()||At.GetAbsMax()>60000.*6.4)At=Part?Part->Box.GetCenter():Away.FindChecked(Id).Box.GetCenter();
            Next.Observed.Add(Id,At);
        }
        Next.World = WorldId;
        Next.Seq = Sequence + 1;
        Next.Next = NextId;
        Next.NextGroup = NextGroup;
        Next.Stock = BalanceMM3;
        Next.Removed = Removed;
        Next.Keyboard = Typing;
        Next.Study=Player.bHarbor;
        Next.Unlocked=PortalOpen||Typing.bSuccess;
        Next.Light=DormLight;Next.Night=StudyNight;
        if(Next.Study&&!Next.Unlocked){WriteStatus=TEXT("LockedStudy");return false;}
        for(const auto& Pair:Away)
            Next.Pieces.Add(FPiece{Pair.Key,Pair.Value.Size,Pair.Value.Box.GetCenter(),Pair.Value.Group,!Player.bHarbor});
        for (const auto& Pair : Parts)
            Next.Pieces.Add(FPiece{Pair.Key, Pair.Value.Size, Pair.Key==LooseId ?
                OriginBox.GetCenter() : Pair.Value.Box.GetCenter(), Pair.Value.Group,Player.bHarbor});
        Next.Pieces.Sort([](const FPiece& A, const FPiece& B) { return A.Id < B.Id; });
        TArray<uint8> Bytes = Encode(Next);
        FSnapshot Check;
        if (!Decode(Bytes, MaxPieces, Check, WriteStatus)) return false;
        WriteStatus = TEXT("SceneRoundTrip");
        if (Check.Rig.Extra.Num()!=Next.Rig.Extra.Num()||Check.Rig.Opened!=Next.Rig.Opened||Check.Rig.Nodes.Num()!=Next.Rig.Nodes.Num()||Check.Rig.Bonds!=Next.Rig.Bonds||Check.NextLink!=Next.NextLink||Check.Links!=Next.Links||Check.Unfixed!=Next.Unfixed || Check.Removed != Removed || Check.Stock != BalanceMM3 || Check.Unlocked!=Next.Unlocked || Check.Study!=Next.Study || !(Check.Keyboard==Next.Keyboard) ||
            !Stage(Pending, Bytes, WriteStatus)) return false;
        // A fallback must never rotate a damaged primary into the last good slot.
        // Preserve rejected originals first. A failed replacement leaves the primary intact.
        WriteStatus = TEXT("KeepOriginal");
        if (!Archive(Main, bPreserveMain)) return false;
        if (ActiveSource == TEXT("Primary"))
        {
            if (!Archive(Backup, bPreserveBackup) || !Stage(Prior, CommittedBytes, WriteStatus)) return false;
            WriteStatus = TEXT("BackupReplace");
            if (!Replace(Prior, Backup)) return false;
        }
        WriteStatus = TEXT("PrimaryReplace");
        auto* Trip=Cast<UMarchSession>(Player.GetGameInstance());
        if(Trip&&Trip->Crossing&&!Trip->RollingBack&&false){WriteStatus=TEXT("DestinationWrite");return false;}
        auto InterruptWindow=[&](const TCHAR* StageName)
        {

        };
        InterruptWindow(TEXT("Before"));
        if (!Replace(Pending, Main)) return false;
        InterruptWindow(TEXT("After"));
        CommittedBytes = MoveTemp(Bytes);
        Sequence = Next.Seq;
        SavedRoom=Next.Study;
        if(Next.Unlocked&&!PortalOpen)
        {
            PortalOpen=true;
            Player.Armed=false;Player.HoldSeconds=0; // Release the successful stroke before advancing.
            UE_LOG(LogTemp,Display,TEXT("PassageUnlocked world=%s seq=%lld line=%s frame=%llu wall=%.9f"),*WorldId,Sequence,*Typing.Hex(),GFrameCounter,FPlatformTime::Seconds());
        }
        ActiveSource = TEXT("Primary");
        WriteStatus = TEXT("Saved");
        return true;
    };

    bDirty = !Write();
    const double End = FPlatformTime::Seconds();
    SaveMessage = bDirty ? TEXT("世界未保存   /   F5 重试") : TEXT("已保存");
    SaveUntil = End + 2.;
    UE_LOG(LogTemp, Display, TEXT("WorldCommit pid=%u world=%s seq=%lld result=%s dirty=%d count=%d stock=%lld next=%d ms=%.4f nextgroup=%d version=%d history=%s removed=%lld remaining=%lld line=%s caps=%d num=%d scroll=%d success=%d loose=%d frame=%llu cursor=%d depth=%d"),
        FPlatformProcess::GetCurrentProcessId(), *WorldId, Sequence, *WriteStatus, int(bDirty),
        Count, BalanceMM3, NextId, (End-Begin)*1000., NextGroup, 9,bExplicitSave?TEXT("Manual"):TypeOnly?TEXT("Typing"):HistoryIntent(),
        int64(Removed), SceneRates::P - SceneRates::Credit(Removed), *Typing.Hex(), int(Typing.bCaps), int(Typing.bNum),
        int(Typing.bScroll), int(Typing.bSuccess), LooseId, GFrameCounter, Cursor, FMath::Max(0,Journal.Num()-1));
    if (!TypeOnly) SealHistory();
    if(bExplicitSave && !bDirty)
    {
        if(Journal.IsValidIndex(Cursor))Journal[Cursor].Logical=CommittedBytes;
        bExplicitSave=false;
    }
    if (!bDirty) Typing.bSavePending=false;
    TraceState(Player, bDirty ? TEXT("Dirty") : TEXT("Saved"));
    Summary(Player,bDirty?TEXT("Dirty"):TEXT("Saved"));
}

void FStudyBuilder::TypeStep(AStudyCharacter& Player, int64 Step, const TArray<FString>& Down,
    const TArray<FString>& Up, const FString& Source)
{
    check(IsInGameThread());
    const FStudyTypedLine Before=Typing;
    const TCHAR* Result=Typing.Advance(Down, Up, Leased() && !bReadOnly && !bExitPrompt);
    const bool Changed=!(Before==Typing);
    if (Changed && ScenePick)
    {
        BlockSceneEnter=true;
        ClearScenePreview();
        Message(TEXT("击键更新了进度，请重新预选"));
        UE_LOG(LogTemp,Display,TEXT("DormStale cause=Typing seq=%lld frame=%llu"),Sequence,GFrameCounter);
    }
    // Keep any failed wood edit and its intended history transition untouched.
    // On F5 both pending changes commit together, exactly once.
    if (Changed && !bDirty)
    {
        Typing.bSavePending=true;
        Commit(Player, TEXT("键盘"), 0);
    }
    UE_LOG(LogTemp,Display,TEXT("KeyEdit frame=%llu step=%lld source=%s down=%s up=%s held=%s result=%s before=%s after=%s shift=%d caps=%d num=%d scroll=%d success=%d seq=%lld dirty=%d loose=%d time=%.9f"),
        GFrameCounter,Step,Source.IsEmpty()?TEXT("-"):*Source,
        Down.IsEmpty()?TEXT("-"):*FString::Join(Down,TEXT(",")),
        Up.IsEmpty()?TEXT("-"):*FString::Join(Up,TEXT(",")),
        Typing.HeldKeys.IsEmpty()?TEXT("-"):*Typing.HeldKeys,Result,*Before.Hex(),*Typing.Hex(),
        int(Typing.bShift),int(Typing.bCaps),int(Typing.bNum),int(Typing.bScroll),int(Typing.bSuccess),
        Sequence,int(bDirty),LooseId,FPlatformTime::Seconds());
    if (!Before.bSuccess && Typing.bSuccess)
    {
        UE_LOG(LogTemp,Display,TEXT("KeySuccess frame=%llu step=%lld source=%s line=%s seq=%lld dirty=%d"),
            GFrameCounter,Step,*Source,*Typing.Hex(),Sequence,int(bDirty));
    }
}

#include "StudyTimeline.inl"

namespace RoomFiles
{
    constexpr int Limit=8*1024*1024;
    struct Record
    {
        TArray<uint8> Raw;
        int64 Seq=0;
        FString Why,Payload;
        bool OK=false;
        void Inspect(const FString& File,const FString& Type)
        {
            if(!SafeEntry(File,false)){Why=TEXT("IO");return;}
            if(!StudyStore::Read(File,Raw,Why,Limit))return;
            Why=TEXT("Corrupt");
            int End=-1;
            if(!Raw.Find(uint8('\n'),End)||End>128||End<8||End+1>=Raw.Num())return;
            FUTF8ToTCHAR Header(reinterpret_cast<const ANSICHAR*>(Raw.GetData()),End);
            TArray<FString> Words;
            FString(Header.Length(),Header.Get()).ParseIntoArrayWS(Words);
            if(Words.Num()!=4 || Words[0]!=Type)return;
            if(Words[1]!=TEXT("1")){Why=TEXT("Incompatible");return;}
            if(!StudyStore::Number(Words[2],1,StudyStore::MaxSequence,Seq))return;
            auto* Start=Raw.GetData()+End+1;
            const int Size=Raw.Num()-End-1;
            if(StudyStore::Digest(Start,Size)!=Words[3])return;
            FUTF8ToTCHAR Data(reinterpret_cast<const ANSICHAR*>(Start),Size);
            Payload=FString(Data.Length(),Data.Get());
            if(!Payload.RemoveFromStart(Words[2]+TEXT("\n")))return;
            Why=TEXT("OK");OK=true;
        }
    };
}
void FRoomVault::Open(const FString& LockedDirectory,const FString& Type,TFunctionRef<bool(const FString&)> Decode)
{
    *this={};
    Directory=LockedDirectory;Kind=Type;
    RoomFiles::Record A,B;
    A.Inspect(Directory/(Kind+TEXT(".dat")),Kind);
    B.Inspect(Directory/(Kind+TEXT(".bak")),Kind);
    auto Unsafe=[](const FString& W){return W==TEXT("IO")||W==TEXT("Incompatible")||W==TEXT("Oversize");};
    ReadOnly=Unsafe(A.Why)||Unsafe(B.Why)||(A.OK&&B.OK&&A.Seq==B.Seq&&A.Raw!=B.Raw);
    RoomFiles::Record* First=&A;
    RoomFiles::Record* Other=&B;
    if(B.OK && (!A.OK || B.Seq>A.Seq))Swap(First,Other);
    Source=A.Why==TEXT("Missing")&&B.Why==TEXT("Missing")?TEXT("New"):TEXT("Protected");
    for(auto* R:{First,Other})
    {
        if(!R->OK)continue;
        if(!Decode(R->Payload)){R->OK=false;R->Why=TEXT("Invalid");continue;}
        Committed=R->Raw;Sequence=R->Seq;
        Source=R==&A?TEXT("Primary"):TEXT("Backup");break;
    }
    BadMain=!A.OK&&A.Why!=TEXT("Missing");
    BadBackup=!B.OK&&B.Why!=TEXT("Missing");
    UE_LOG(LogTemp,Display,TEXT("RoomLoad kind=%s source=%s sequence=%lld main=%s backup=%s readonly=%d"),
        *Kind,*Source,Sequence,*A.Why,*B.Why,int(ReadOnly));
}
bool FRoomVault::Save(const FString& Text)
{
    Dirty=true;
    if(ReadOnly||Directory.IsEmpty()||Sequence>=StudyStore::MaxSequence)return false;
    const double At=FPlatformTime::Seconds();
    FString Main=Directory/(Kind+TEXT(".dat")),Backup=Directory/(Kind+TEXT(".bak"));
    FString Temp=Main+TEXT(".pending"),Old=Backup+TEXT(".pending");
    FString S=FString::Printf(TEXT("%lld"),Sequence+1);
    FTCHARToUTF8 Body(*(S+TEXT("\n")+Text));
    if(Body.Length()>RoomFiles::Limit-128)return false;
    const auto* Ptr=reinterpret_cast<const uint8*>(Body.Get());
    FTCHARToUTF8 Header(*(Kind+TEXT(" 1 ")+S+TEXT(" ")+StudyStore::Digest(Ptr,Body.Length())+TEXT("\n")));
    TArray<uint8> Bytes;
    Bytes.Append(reinterpret_cast<const uint8*>(Header.Get()),Header.Length());Bytes.Append(Ptr,Body.Length());
    FString Why;
    auto Submit=[&]()
    {
        for(const auto& D:{Main,Backup,Temp,Old})if(!SafeEntry(D,false))return false;
        if(!StudyStore::Stage(Temp,Bytes,Why,RoomFiles::Limit))return false;
        if(!StudyStore::Archive(Main,BadMain)||!StudyStore::Archive(Backup,BadBackup))return false;
        if(!Committed.IsEmpty() && Source!=TEXT("Backup"))
        {
            if(!StudyStore::Stage(Old,Committed,Why,RoomFiles::Limit)||!StudyStore::Replace(Old,Backup))return false;
        }
        if(!StudyStore::Replace(Temp,Main))return false;
        ++Sequence;Committed=MoveTemp(Bytes);Source=TEXT("Primary");
        return true;
    };
    Dirty=!Submit();
    UE_LOG(LogTemp,Display,TEXT("RoomSave kind=%s result=%s sequence=%lld ms=%.5f"),*Kind,Dirty?TEXT("Failed"):TEXT("Saved"),Sequence,1000.*(FPlatformTime::Seconds()-At));
    return !Dirty;
}


// Both layouts are decoded as a single transaction. Only the current room has actors.
void FStudyBuilder::Summary(AStudyCharacter& Player,const TCHAR* Tag) const
{
    if(!Leased())return;
    UE_LOG(LogTemp,Display,TEXT("LinkedWorld tag=%s frame=%llu world=%s seq=%lld current=%d saved=%d unlock=%d keyboard=%d dirty=%d readonly=%d light=%d night=%d removed=%lld available=%lld here=%lld there=%lld local=%d remote=%d limit=%d next=%d nextgroup=%d cursor=%d total=%lld wall=%.9f"),
        Tag,GFrameCounter,*WorldId,Sequence,int(Player.bHarbor),int(SavedRoom),int(PortalOpen),int(Typing.bSuccess),int(bDirty),int(bReadOnly),DormLight,int(StudyNight),
        int64(Removed),BalanceMM3,Measure()-AwayMM3,AwayMM3,Count,Away.Num(),FreeCount(),NextId,NextGroup,Cursor,
        SceneRates::P-SceneRates::Credit(Removed)+BalanceMM3+Measure(),FPlatformTime::Seconds());
    if(!FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))return;
    for(int Other=0;Other<2;++Other)
        for(const auto& E:Other?Away:Parts)
        {
            const auto& Part=E.Value;
            FVector Center=(!Other&&LooseId==E.Key)?OriginBox.GetCenter():Part.Box.GetCenter();
            UE_LOG(LogTemp,Display,TEXT("LinkedPiece tag=%s seq=%lld room=%d id=%d group=%d dim=%d,%d,%d nm=%lld,%lld,%lld cost=%lld root=%d remote=%d"),
                Tag,Sequence,int(Player.bHarbor)!=Other,E.Key,Part.Group,Part.Size.X,Part.Size.Y,Part.Size.Z,
                StudyUnits::ToNanometres(Center.X),StudyUnits::ToNanometres(Center.Y),StudyUnits::ToNanometres(Center.Z),Part.VolumeMM3,int(Part.bFoundation),Other);
        }
}
bool FStudyBuilder::VerifyDestination(AStudyCharacter& Player,bool ToStudy,FString& Why) const
{
    using namespace StudyStore;
    if(CommittedBytes.IsEmpty()||!PortalOpen||!Leased()||bDirty||bReadOnly||IsLoose()||!SafePair(WorldDirectory/Prefix)) {Why=TEXT("NotReady");return false;}
    TArray<uint8> Raw;
    FString Path=WorldDirectory/(Prefix+(ActiveSource==TEXT("Backup")?TEXT(".bak"):TEXT(".world")));
    FSnapshot Parsed;
    if(!Read(Path,Raw,Why)||Raw!=CommittedBytes||!Decode(Raw,MaxPieces,Parsed,Why)||!Parsed.Unlocked||Parsed.Seq!=Sequence||
        Parsed.World!=WorldId||Parsed.Stock!=BalanceMM3||Parsed.Study!=Player.bHarbor||Parsed.Pieces.Num()!=Count+Away.Num())
    {
        Why=TEXT("NotCommitted");return false;
    }
    auto Copy=Away;
    if(false||!ValidateLayout(Player,Copy,Why,nullptr,Removed,int(ToStudy)))return false;
    Why=TEXT("Verified");
    return true;
}

