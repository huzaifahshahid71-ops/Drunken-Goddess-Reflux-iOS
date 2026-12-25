#include "DGAssets.h"
#include "DGPlatform.h"
#if PLATFORM_IOS
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#endif
#include "Async/Async.h"
#include "DSP/EnvelopeFollower.h"
#include "AudioDecompress.h"
#include "Interfaces/IAudioFormat.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "DGData.h"
#include "Engine/Engine.h"
#include "HAL/PlatformFileManager.h"
#if PLATFORM_MAC
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#endif
#include "Containers/Ticker.h"
#include "Misc/CoreDelegates.h"
#include "Engine/PostProcessVolume.h"
#include "Components/DecalComponent.h"
#include "UObject/UObjectIterator.h"
#include "Engine/Texture2D.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"
#include "StaticMeshOperations.h"
#include "MeshDescription.h"
#include "Sound/SoundGenerator.h"
#include "Interfaces/IAudioFormat.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/** With a pack: every world gets the pack's models and pictures as soon as its actors are set up; -DGPackCheck logs leftovers every 5 s. */
static struct FDGPackHooks
{
	FDGPackHooks()
	{
		FWorldDelegates::OnWorldInitializedActors.AddLambda([](const FActorsInitializedParams& P) { if (P.World && P.World->IsGameWorld()) FDGAssets::ApplyLevel(P.World); });
		FCoreDelegates::OnPostEngineInit.AddLambda([] { if (FDGAssets::On() && FParse::Param(FCommandLine::Get(), TEXT("DGPackCheck")))
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { if (GEngine) for (const FWorldContext& C : GEngine->GetWorldContexts()) if (C.World() && C.World()->IsGameWorld()) FDGAssets::CheckLeft(C.World()); return true; }), 5.f); });
		// -DGSoundTest=<a.binka>[+<b.wav>]: decode a pack sound with the game's own generator and log its length and loudness (a development check)
		FCoreDelegates::OnPostEngineInit.AddLambda([] { FString T; if (!FParse::Value(FCommandLine::Get(), TEXT("DGSoundTest="), T)) return;
			TArray<FString> Fs; T.ParseIntoArray(Fs, TEXT("+"));
			for (const FString& F : Fs) if (UDGPcmWave* W = Cast<UDGPcmWave>(FDGAssets::Sound(F)))
			{
				FSoundGeneratorInitParams Ip; ISoundGeneratorPtr G = W->CreateSoundGenerator(Ip); TArray<float> B; B.SetNumUninitialized(4096); int64 Frames = 0; double Sq = 0; float Pk = 0; const double T0 = FPlatformTime::Seconds();
				while (!G->IsFinished() && Frames < 48000LL * 600) { G->OnGenerateAudio(B.GetData(), B.Num()); for (float V : B) { Sq += V * V; Pk = FMath::Max(Pk, FMath::Abs(V)); } Frames += B.Num() / FMath::Max(1, W->NumChannels); }
				UE_LOG(LogTemp, Display, TEXT("DG: sound test %s: %d ch %d Hz, %.2f s said, %.2f s made, rms %.4f peak %.4f, %.3f s to decode"), *F, W->NumChannels, (int32)W->GetSampleRateForCurrentPlatform(), W->Duration, double(Frames) / FMath::Max(1.f, W->GetSampleRateForCurrentPlatform()), FMath::Sqrt(Sq / FMath::Max<int64>(1, Frames * W->NumChannels)), Pk, FPlatformTime::Seconds() - T0);
			}
			else UE_LOG(LogTemp, Warning, TEXT("DG: sound test %s: not loaded"), *F); });
	}
} GDGPackHooks;
/** This project's own files (Content/Ours, laid out like a pack) come before the pack's: a player's pack can't contain them. */
static FString Ours(const FString& Rel) { const FString O = FPaths::ProjectContentDir() / TEXT("Ours") / Rel; return FPaths::FileExists(O) ? O : FString(); }
/** Mods sit beside the pack (Documents/Mods on iOS, so the Files app and Finder reach them): each folder mirrors the pack
    and holds only the files it changes. Test switch: -DGMods=<folder>. */
static TArray<FString> GMods; static bool bModsFound = false;
FString FDGAssets::ModsHome()
{
	FString X; if (FParse::Value(FCommandLine::Get(), TEXT("DGMods="), X)) return FPaths::ConvertRelativePathToFull(X);
	return FPaths::GetPath(PackHome()) / TEXT("Mods");
}
TArray<FString> FDGAssets::Mods()
{
	if (bModsFound) return GMods;
	bModsFound = true; GMods.Reset();
	const FString Home = ModsHome();
	TArray<FString> Names; IFileManager::Get().FindFiles(Names, *(Home / TEXT("*")), false, true);
	Names.RemoveAll([](const FString& N) { return N.StartsWith(TEXT("_")) || N.StartsWith(TEXT(".")); });
	Names.Sort();
	// order.txt: one mod folder name per line, first line = highest priority; mods it does not name follow in folder-name order.
	FString Order; if (FFileHelper::LoadFileToString(Order, *(Home / TEXT("order.txt"))))
	{
		TArray<FString> Lines; Order.ParseIntoArrayLines(Lines);
		TArray<FString> First;
		for (FString& L : Lines) { L.TrimStartAndEndInline(); if (!L.IsEmpty() && !L.StartsWith(TEXT("#")) && Names.Contains(L) && !First.Contains(L)) First.Add(L); }
		for (const FString& N : First) Names.Remove(N);
		GMods = First;
	}
	GMods.Append(Names);
	if (GMods.Num()) UE_LOG(LogTemp, Display, TEXT("DG: mods on, in priority order: %s"), *FString::Join(GMods, TEXT(", ")));
	return GMods;
}
FString FDGAssets::ModFile(const FString& Rel)
{
	if (!On() || !FPaths::IsRelative(Rel)) return FString();
	for (const FString& M : Mods()) { const FString F = ModsHome() / M / Rel; if (FPaths::FileExists(F)) return F; }
	return FString();
}
FString FDGAssets::MovieFile(const FString& Rel) { const FString M = ModFile(TEXT("Movies") / Rel); return M.IsEmpty() ? MoviesDir() / Rel : M; }
static FString GDGPack; static bool bDGPackFound = false;
const FString& FDGAssets::Pack() { if (!bDGPackFound) Refresh(); return GDGPack; }
void FDGAssets::Refresh()
{
	bDGPackFound = true; bModsFound = false; FString X;
	if (FParse::Value(FCommandLine::Get(), TEXT("DGPack="), X)) GDGPack = FPaths::ConvertRelativePathToFull(X);
	else GDGPack = Public() && Check(PackHome()) == EPack::Ok ? PackHome() : FString();
	if (Public()) UE_LOG(LogTemp, Display, TEXT("DG: public app, pack %s"), GDGPack.IsEmpty() ? TEXT("not found") : *GDGPack);
}
bool FDGAssets::Public() { static const bool b = FParse::Param(FCommandLine::Get(), TEXT("DGPublic")) || FPaths::FileExists(FPaths::ProjectContentDir() / TEXT("Ours/public.json")); return b; }
FString FDGAssets::PackHome()
{
#if PLATFORM_ANDROID
	return FPaths::ProjectPersistentDownloadDir() / TEXT("Pack"); // the app's own folder on the phone's storage: the importer copies there by USB
#elif PLATFORM_MAC
	return FPlatformMisc::GetEnvironmentVariable(TEXT("HOME")) / TEXT("Library/Application Support/Reflux Player/Pack");
#elif PLATFORM_IOS
	// One app with the pack inside (Tools/package_ios.sh with PACK=...; for LiveContainer and plain installs): RefluxPlayer.app/Pack. Unreal's iOS file
	// layer only takes absolute paths in Documents or Library as they are, and the films go to Apple's player by path, so Documents/.AppPack is a link to it,
	// made again at each start (an update moves the app). Without one inside: Documents/Pack, which Finder and the Files app can reach (UIFileSharingEnabled).
	static const FString Home = [] {
		const FString Docs = FPlatformMisc::GetEnvironmentVariable(TEXT("HOME")) / TEXT("Documents"), InApp = FPaths::GetPath(FString(FPlatformProcess::ExecutablePath())) / TEXT("Pack"), Link = Docs / TEXT(".AppPack");
		FString Test; if (FParse::Value(FCommandLine::Get(), TEXT("DGPackHome="), Test)) return Docs / Test; // tests: another folder in Documents (an import beside the real pack)
		struct stat St; if (stat(TCHAR_TO_UTF8(*(InApp / TEXT("manifest.json"))), &St) != 0) return Docs / TEXT("Pack");
		char Was[4096] = {}; const ssize_t N = readlink(TCHAR_TO_UTF8(*Link), Was, sizeof(Was) - 1);
		if (N <= 0 || InApp != UTF8_TO_TCHAR(Was)) { unlink(TCHAR_TO_UTF8(*Link)); if (symlink(TCHAR_TO_UTF8(*InApp), TCHAR_TO_UTF8(*Link)) != 0) UE_LOG(LogTemp, Warning, TEXT("DG: no link to the pack inside the app (%d)"), errno); }
		UE_LOG(LogTemp, Display, TEXT("DG: the pack inside the app: %s"), *InApp); return Link;
	}();
	return Home;
#else
	return FPaths::Combine(FPlatformProcess::UserSettingsDir(), TEXT("Reflux Player"), TEXT("Pack"));
#endif
}
static const TSharedPtr<FJsonObject>& Index();
FDGAssets::EPack FDGAssets::Check(const FString& Dir)
{
	FString S; TSharedPtr<FJsonObject> M;
	if (!FFileHelper::LoadFileToString(S, *(Dir / TEXT("manifest.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(S), M) || !M) return EPack::Missing;
	const int32 Mine = (int32)Index()->GetNumberField(TEXT("version")), Its = (int32)M->GetNumberField(TEXT("index_version"));
	if ((int32)M->GetNumberField(TEXT("format")) != 1 || Its < Mine) return EPack::Older; // made by an older importer: import again
	if (Its > Mine) return EPack::Newer;                                                       // made for a newer app: update the app
	if (IFileManager::Get().FileSize(*(Dir / TEXT("Data/Scripts.json"))) < 100) return EPack::Older; // importers up to 0.2.3 found no scene scripts in game version 1.0.2 and wrote "{}"
	return M->GetStringField(TEXT("gpu")) == (DG_PHONE ? TEXT("astc") : TEXT("bc")) ? EPack::Ok : EPack::OtherDevice;
}
static FString Full(const FString& F) { if (!FPaths::IsRelative(F) || !FDGAssets::On()) return F; const FString O = Ours(F); if (!O.IsEmpty()) return O; const FString M = FDGAssets::ModFile(F); return M.IsEmpty() ? FDGAssets::Pack() / F : M; }
template<class T> static TMap<FString, TStrongObjectPtr<T>>& Cache() { static TMap<FString, TStrongObjectPtr<T>> C; return C; }
FString FDGAssets::DataFile(const FString& Rel) { if (On()) { const FString O = Ours(TEXT("Data") / Rel); if (!O.IsEmpty()) return O; const FString M = ModFile(TEXT("Data") / Rel); if (!M.IsEmpty()) return M; } return DataDir() / Rel; }
FString FDGAssets::DataDir() { return On() ? Pack() / TEXT("Data") : FPaths::ProjectContentDir() / TEXT("Data"); }
FString FDGAssets::MoviesDir() { return On() ? Pack() / TEXT("Movies") : FPaths::ProjectContentDir() / DG_MOVIES; } // a pack's films are made for its own device

static UMaterialInterface* Material(const FString& P);
/** The asset's own name when it is still free (code finds some models and pictures by name), else a numbered one. */
static FName FreeName(UClass* C, const FString& Base) { const FName N(*Base); return StaticFindObjectFast(nullptr, GetTransientPackage(), N) ? MakeUniqueObjectName(GetTransientPackage(), C, N) : N; }
// ---------------------------------------------------------------- the index
static const TSharedPtr<FJsonObject>& Index()
{
	static TSharedPtr<FJsonObject> I = [] { TSharedPtr<FJsonObject> J; FString S;
		if (!FFileHelper::LoadFileToString(S, *(FPaths::ProjectContentDir() / TEXT("Pack/Index.json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(S), J) || !J) { UE_LOG(LogTemp, Error, TEXT("DG: the pack index is missing")); J = MakeShared<FJsonObject>(); }
		return J; }();
	return I;
}
TArray<FString> FDGAssets::Paths(const TCHAR* Kind) { TArray<FString> R; const TSharedPtr<FJsonObject>* K; if (Index()->TryGetObjectField(Kind, K)) for (const auto& KV : (*K)->Values) R.Add(FString(KV.Key)); return R; }
static TSharedPtr<FJsonObject> Entry(const TCHAR* Kind, const FString& Path) { const TSharedPtr<FJsonObject>* K; const TSharedPtr<FJsonObject>* E; return Index()->TryGetObjectField(Kind, K) && (*K)->TryGetObjectField(Path, E) ? *E : nullptr; }
static FString File(const FString& Path, const TCHAR* Ext) { return TEXT("Game/") + Path.Mid(6) + Ext; } // "/Game/X" -> "Game/X.ext"

UObject* FDGAssets::Resolve(const FString& In)
{
	if (!On()) return nullptr;
	FString P = In; int32 Dot; if (P.FindLastChar('.', Dot) && Dot > P.Find(TEXT("/"), ESearchCase::CaseSensitive, ESearchDir::FromEnd)) P.LeftInline(Dot);
	if (TSharedPtr<FJsonObject> E = Entry(TEXT("tex"), P)) return Texture(File(P, TEXT(".dgt")), E);
	if (TSharedPtr<FJsonObject> E = Entry(TEXT("snd"), P))
	{
		const FString Bk = File(P, TEXT(".binka")), Wv = File(P, TEXT(".wav")); USoundWave* W = Sound(!ModFile(Wv).IsEmpty() ? Wv : FPaths::FileExists(Full(Bk)) ? Bk : Wv, E->GetBoolField(TEXT("loop"))); if (W) /* a mod may give a .wav where the pack has .binka */ { W->Volume = E->GetNumberField(TEXT("vol")); W->Pitch = E->GetNumberField(TEXT("pitch")); } return W;
	}
	if (TSharedPtr<FJsonObject> E = Entry(TEXT("mesh"), P))
	{
		TArray<UMaterialInterface*> Mt; for (const TSharedPtr<FJsonValue>& V : E->GetArrayField(TEXT("mats"))) Mt.Add(Material(V->AsString()));
		return Mesh(File(P, TEXT(".glb")), true, Mt);
	}
	if (Entry(TEXT("mi"), P) || Entry(TEXT("mat"), P)) return Fix(LoadObject<UMaterialInterface>(nullptr, *(P + TEXT(".") + FPaths::GetCleanFilename(P)), nullptr, LOAD_NoWarn | LOAD_Quiet));
	return nullptr;
}
static UMaterialInterface* Material(const FString& P) { return P.IsEmpty() ? nullptr : FDGAssets::Mat(*(P + TEXT(".") + FPaths::GetCleanFilename(P))); }
static FString NoObj(const FString& Path) { FString P = Path; int32 D; if (P.FindChar('.', D)) P.LeftInline(D); return P; }

// ---------------------------------------------------------------- materials: their original pictures come from the pack
// Our materials name the original's pictures as texture parameters (defaults in the base materials, overrides in the instances);
// the index lists them, and every material the game uses gets them set from the pack, nearest level first.
UMaterialInstanceDynamic* FDGAssets::Fill(UMaterialInstanceDynamic* D)
{
	if (!On() || !D) return D; TSet<FName> Done;
	for (UMaterialInterface* P = D; P; P = Cast<UMaterialInstance>(P) ? ToRawPtr(Cast<UMaterialInstance>(P)->Parent) : nullptr)
	{
		const FString Path = NoObj(P->GetPathName()); TSharedPtr<FJsonObject> E = Entry(TEXT("mi"), Path); if (!E) E = Entry(TEXT("mat"), Path);
		if (E && P != D) for (const auto& KV : E->GetObjectField(TEXT("tex"))->Values)
		{
			const FName N(*KV.Key); if (Done.Contains(N)) continue; Done.Add(N);
			if (UTexture* T = Cast<UTexture>(Resolve(KV.Value->AsString()))) D->SetTextureParameterValue(N, T);
		}
		if (UMaterialInstance* I = Cast<UMaterialInstance>(P)) for (const FTextureParameterValue& V : I->TextureParameterValues) Done.Add(V.ParameterInfo.Name); // set at this level: a farther default does not apply
	}
	return D;
}
static TMap<TWeakObjectPtr<UMaterialInterface>, TStrongObjectPtr<UMaterialInstanceDynamic>>& Fixed() { static TMap<TWeakObjectPtr<UMaterialInterface>, TStrongObjectPtr<UMaterialInstanceDynamic>> M; return M; }
UMaterialInterface* FDGAssets::Fix(UMaterialInterface* M)
{
	if (!On() || !M) return M; if (UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(M)) return Fill(D);
	if (TStrongObjectPtr<UMaterialInstanceDynamic>* C = Fixed().Find(M)) return C->Get();
	bool bAny = false; for (UMaterialInterface* P = M; P && !bAny; P = Cast<UMaterialInstance>(P) ? ToRawPtr(Cast<UMaterialInstance>(P)->Parent) : nullptr) { const FString Path = NoObj(P->GetPathName()); bAny = Entry(TEXT("mi"), Path) || Entry(TEXT("mat"), Path); }
	if (!bAny) return M;
	UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(M, GetTransientPackage(), FreeName(UMaterialInstanceDynamic::StaticClass(), M->GetName()));
	// Fill skips the instance itself, so the original instance's own pictures are applied from its index entry here
	Fixed().Add(M, TStrongObjectPtr<UMaterialInstanceDynamic>(D));
	TSet<FName> Done;
	for (UMaterialInterface* P = M; P; P = Cast<UMaterialInstance>(P) ? ToRawPtr(Cast<UMaterialInstance>(P)->Parent) : nullptr)
	{
		const FString Path = NoObj(P->GetPathName()); TSharedPtr<FJsonObject> E = Entry(TEXT("mi"), Path); if (!E) E = Entry(TEXT("mat"), Path);
		if (E) for (const auto& KV : E->GetObjectField(TEXT("tex"))->Values) { const FName N(*KV.Key); if (Done.Contains(N)) continue; Done.Add(N); if (UTexture* T = Cast<UTexture>(Resolve(KV.Value->AsString()))) D->SetTextureParameterValue(N, T); }
		if (UMaterialInstance* I = Cast<UMaterialInstance>(P)) for (const FTextureParameterValue& V : I->TextureParameterValues) Done.Add(V.ParameterInfo.Name);
	}
	return D;
}
UMaterialInterface* FDGAssets::Mat(const TCHAR* Path) { return Fix(LoadObject<UMaterialInterface>(nullptr, Path)); }
UMaterialInstanceDynamic* FDGAssets::Dyn(UMaterialInterface* Parent, UObject* Outer, FName Name)
{
	for (const auto& KV : Fixed()) if (KV.Value.Get() == Parent) { Parent = KV.Key.Get(); break; } // a new instance of the original, not of our filled copy
	return Fill(UMaterialInstanceDynamic::Create(Parent, Outer, Name));
}

void FDGAssets::CheckLeft(UWorld* World)
{
	// what a public build would be missing: original pictures that something on screen still takes from the app itself
	static const TCHAR* Orig[] = { TEXT("/Game/Bacchus/"), TEXT("/Game/DG/Num/"), TEXT("/Game/DG/Knight/"), TEXT("/Game/DG/T_"), TEXT("/Game/_Fab/") };
	TMap<FString, FString> Left;
	for (TObjectIterator<UPrimitiveComponent> It; It; ++It) if (It->GetWorld() == World && It->IsVisible()) for (int32 I = 0; I < It->GetNumMaterials(); ++I) if (UMaterialInterface* M = It->GetMaterial(I))
	{
		if (UStaticMeshComponent* S = Cast<UStaticMeshComponent>(*It)) if (S->GetStaticMesh()) for (const TCHAR* O : Orig) if (S->GetStaticMesh()->GetPathName().StartsWith(O)) Left.Add(S->GetStaticMesh()->GetPathName(), It->GetOwner() ? It->GetOwner()->GetName() : FString());
		TArray<UTexture*> T; M->GetUsedTextures(T); for (UTexture* X : T) if (X) for (const TCHAR* O : Orig) if (X->GetPathName().StartsWith(O)) Left.Add(X->GetPathName(), M->GetPathName());
	}
	extern double GDGPackSecs; extern int32 GDGPackLoads, GDGPackPlays; UE_LOG(LogTemp, Display, TEXT("DG: pack check: %d original assets still from the app; %d pictures loaded in %.2f s; %d pack sounds started"), Left.Num(), GDGPackLoads, GDGPackSecs, GDGPackPlays);
	int32 N = 0; for (const auto& KV : Left) if (N++ < 40) UE_LOG(LogTemp, Display, TEXT("DG:   left %s  (in %s)"), *KV.Key, *KV.Value);
}

void FDGAssets::ApplyLevel(UWorld* World)
{
	if (!On() || !World) return; const TSharedPtr<FJsonObject>* L; if (!Index()->TryGetObjectField(TEXT("level"), L)) return; int32 N = 0, Bad = 0;
	for (TActorIterator<AActor> It(World); It; ++It) for (UStaticMeshComponent* C : TInlineComponentArray<UStaticMeshComponent*>(*It))
	{
		const TSharedPtr<FJsonObject>* E; if (!(*L)->TryGetObjectField(It->GetName() + TEXT(".") + C->GetName(), E)) continue;
		const FString Mp = (*E)->GetStringField(TEXT("mesh")); UStaticMesh* M = Mp.StartsWith(TEXT("/Engine/")) ? (UStaticMesh*)C->GetStaticMesh() : (UStaticMesh*)Cast<UStaticMesh>(Resolve(Mp));
		if (!M) { ++Bad; continue; } if (M != C->GetStaticMesh()) C->SetStaticMesh(M);
		const TArray<TSharedPtr<FJsonValue>>& Mt = (*E)->GetArrayField(TEXT("mats")); for (int32 I = 0; I < Mt.Num(); ++I) if (UMaterialInterface* X = Material(Mt[I]->AsString())) C->SetMaterial(I, X);
		++N;
	}
	int32 F = 0;
	for (TObjectIterator<UPrimitiveComponent> It; It; ++It) if (It->GetWorld() == World) for (int32 I = 0; I < It->GetNumMaterials(); ++I) { UMaterialInterface* M = It->GetMaterial(I); UMaterialInterface* X = Fix(M); if (X != M) { It->SetMaterial(I, X); ++F; } }
	for (TActorIterator<APostProcessVolume> It(World); It; ++It) for (FWeightedBlendable& B : It->Settings.WeightedBlendables.Array) if (UMaterialInterface* M = Cast<UMaterialInterface>(B.Object)) B.Object = Fix(M);
	for (TObjectIterator<UDecalComponent> It; It; ++It) if (It->GetWorld() == World) It->SetDecalMaterial(Fix(It->GetDecalMaterial()));
	UE_LOG(LogTemp, Display, TEXT("DG: pack materials: %d slots filled"), F);
	CheckLeft(World);
	UE_LOG(LogTemp, Display, TEXT("DG: pack level: %d models set, %d not found"), N, Bad);
}

// ---------------------------------------------------------------- textures (PNG, with their mip levels made here)
static bool Has(const TSharedPtr<FJsonObject>& S, const TCHAR* K, const TCHAR* V) { FString X; return S && S->TryGetStringField(K, X) && X.StartsWith(V); }
double GDGPackSecs = 0; int32 GDGPackLoads = 0;
/** The main memory's copy is let go once the picture is on the graphics card. Without this Unreal keeps it for good (FBulkData::CanDiscardInternalData
    is false for data that came from no asset file), so every picture took its size twice: up to 508 MB too much with a phone's pack. */
static void Once(FTexture2DMipMap* M) { M->BulkData.SetBulkDataFlags(BULKDATA_AlwaysAllowDiscard); }
// ---- the pictures loaded so far. Usually all stay; in the low-memory mode only the LowKeep bytes used last, and what something on screen still holds.
struct FDGPic { TStrongObjectPtr<UTexture2D> Keep; TWeakObjectPtr<UTexture2D> Tex; int64 Size = 0; uint64 Used = 0; };
static TMap<FString, FDGPic>& Pics() { static TMap<FString, FDGPic> M; return M; }
static int64 GDGKept = 0; static uint64 GDGPicClock = 0; static const int64 LowKeep = 96ll << 20;
int32 FDGAssets::LowChoice = 0;
bool FDGAssets::Low()
{
	static const bool bArg = FParse::Param(FCommandLine::Get(), TEXT("DGLow")), bSmall = PLATFORM_IOS ? FPlatformMemory::GetConstants().TotalPhysicalGB <= 4 /* iOS gives the app's own share as TotalPhysical (3.3 GB on a 12 GB iPhone 17 Pro); TotalPhysicalGB is the device's */ : DG_PHONE && FPlatformMemory::GetConstants().TotalPhysical < 4700ull << 20; // "4 GB" phones report 3.6 to 3.9
	return bArg || LowChoice == 1 || (LowChoice == 0 && bSmall);
}
static void LetGo(int64 Most)
{
	if (GDGKept <= Most) return; TArray<FDGPic*> L; for (auto& KV : Pics()) if (KV.Value.Keep.IsValid()) L.Add(&KV.Value);
	L.Sort([](const FDGPic& A, const FDGPic& B) { return A.Used < B.Used; });
	for (FDGPic* P : L) { if (GDGKept <= Most) break; P->Keep.Reset(); GDGKept -= P->Size; }
}
void FDGAssets::Tidy(bool bAll)
{
	if (!On() || (!bAll && !Low())) return;
	LetGo(bAll ? 0 : LowKeep); if (GEngine) GEngine->ForceGarbageCollection(bAll);
}
FString FDGAssets::PicturesSay()
{
	int64 In = 0; int32 N = 0; for (const auto& KV : Pics()) if (KV.Value.Tex.IsValid()) { In += KV.Value.Size; ++N; }
	return FString::Printf(TEXT("%d pictures, %.0f MB, %.0f MB of them kept ready%s"), N, In / 1048576., GDGKept / 1048576., Low() ? TEXT(", low-memory mode") : TEXT(""));
}
/** A .dgt picture (Tools/dgt.py): mip levels already in the graphics card's format, copied as they are. */
static UTexture2D* LoadDgt(const FString& P, bool bMayHalve)
{
	TArray64<uint8> D; if (!FFileHelper::LoadFileToArray(D, *P) || D.Num() < 20 || FMemory::Memcmp(D.GetData(), "DGT1", 4)) return nullptr;
	const uint32* H = (const uint32*)(D.GetData() + 4); const uint32 Fmt = H[0], W = H[1], Hh = H[2], N = H[3];
	static const EPixelFormat Formats[] = { PF_B8G8R8A8, PF_BC7, PF_BC5, PF_ASTC_4x4, PF_ASTC_6x6, PF_ASTC_8x8, PF_DXT1, PF_DXT5, PF_G8, PF_FloatRGBA, PF_BC4 }; // the importer copies the original's own formats where the device can show them
	if (Fmt >= UE_ARRAY_COUNT(Formats) || !W || !Hh || !N || !GPixelFormats[Formats[Fmt]].Supported) { UE_LOG(LogTemp, Warning, TEXT("DG: pack picture %s is in a format this device cannot show (%u)"), *P, Fmt); return nullptr; }
	UTexture2D* T = NewObject<UTexture2D>(GetTransientPackage(), FreeName(UTexture2D::StaticClass(), FPaths::GetBaseFilename(P)), RF_Transient);
	FTexturePlatformData* PD = new FTexturePlatformData(); PD->SizeX = W; PD->SizeY = Hh; PD->PixelFormat = Formats[Fmt]; PD->SetNumSlices(1);
	int64 O = 20; const bool bHalve = bMayHalve && N > 1 && FMath::Max(W, Hh) > 512 && (W / 2) % 4 == 0 && (Hh / 2) % 4 == 0; if (bHalve) { PD->SizeX = W / 2; PD->SizeY = Hh / 2; }
	for (uint32 M = 0; M < N; ++M)
	{
		if (O + 4 > D.Num()) break; const uint32 Sz = *(const uint32*)(D.GetData() + O); O += 4; if (O + Sz > D.Num()) break; if (bHalve && M == 0) { O += Sz; continue; }
		FTexture2DMipMap* Mip = new FTexture2DMipMap(FMath::Max<int32>(W >> M, 1), FMath::Max<int32>(Hh >> M, 1), 1); PD->Mips.Add(Mip);
		Mip->BulkData.Lock(LOCK_READ_WRITE); FMemory::Memcpy(Mip->BulkData.Realloc(Sz), D.GetData() + O, Sz); Mip->BulkData.Unlock(); O += Sz; Once(Mip);
	}
	T->SetPlatformData(PD); return T;
}
UTexture2D* FDGAssets::Texture(const FString& File, const TSharedPtr<FJsonObject>& S)
{
	const FString P = Full(File); if (FDGPic* C = Pics().Find(P)) if (UTexture2D* X = C->Tex.Get())
	{
		C->Used = ++GDGPicClock; if (!C->Keep.IsValid()) { C->Keep = TStrongObjectPtr<UTexture2D>(X); GDGKept += C->Size; if (Low()) LetGo(LowKeep); } return X;
	}
	const double T0 = FPlatformTime::Seconds(); ON_SCOPE_EXIT { GDGPackSecs += FPlatformTime::Seconds() - T0; ++GDGPackLoads; };
	const bool bRoom = !Has(S, TEXT("group"), TEXT("TEXTUREGROUP_UI")) && !File.Contains(TEXT("/UI/")); // the size of the others decides how large they are shown
	UTexture2D* T = LoadDgt(FPaths::ChangeExtension(P, TEXT("dgt")), bRoom && Low()); if (!T) {
	TArray<uint8> D; IImageWrapperModule& IW = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> W = IW.CreateImageWrapper(EImageFormat::PNG); TArray64<uint8> Px;
	if (!FFileHelper::LoadFileToArray(D, *FPaths::ChangeExtension(P, TEXT("png"))) || !W->SetCompressed(D.GetData(), D.Num()) || !W->GetRaw(ERGBFormat::BGRA, 8, Px)) { UE_LOG(LogTemp, Warning, TEXT("DG: pack texture missing or unreadable %s"), *P); return nullptr; }
	int32 X = W->GetWidth(), Y = W->GetHeight();
	const bool bNoMips = Has(S, TEXT("mips"), TEXT("TMGS_NO_MIPMAPS")) || (Has(S, TEXT("mips"), TEXT("TMGS_FROM_TEXTURE_GROUP")) && Has(S, TEXT("group"), TEXT("TEXTUREGROUP_UI")));
	T = UTexture2D::CreateTransient(X, Y, PF_B8G8R8A8, FreeName(UTexture2D::StaticClass(), FPaths::GetBaseFilename(P)), Px); if (!T) return nullptr;
	FTexturePlatformData* PD = T->GetPlatformData();
	if (!bNoMips) while (X > 1 || Y > 1) // box filter, as Unreal's "simple average"
	{
		const int32 X2 = FMath::Max(X / 2, 1), Y2 = FMath::Max(Y / 2, 1); TArray64<uint8> N; N.SetNumUninitialized(int64(X2) * Y2 * 4);
		for (int32 j = 0; j < Y2; ++j) for (int32 i = 0; i < X2; ++i) for (int32 c = 0; c < 4; ++c)
		{
			const int32 x0 = FMath::Min(i * 2, X - 1), x1 = FMath::Min(i * 2 + 1, X - 1), y0 = FMath::Min(j * 2, Y - 1), y1 = FMath::Min(j * 2 + 1, Y - 1);
			N[(int64(j) * X2 + i) * 4 + c] = uint8((Px[(int64(y0) * X + x0) * 4 + c] + Px[(int64(y0) * X + x1) * 4 + c] + Px[(int64(y1) * X + x0) * 4 + c] + Px[(int64(y1) * X + x1) * 4 + c] + 2) / 4);
		}
		FTexture2DMipMap* M = new FTexture2DMipMap(X2, Y2, 1); PD->Mips.Add(M); M->BulkData.Lock(LOCK_READ_WRITE); FMemory::Memcpy(M->BulkData.Realloc(N.Num()), N.GetData(), N.Num()); M->BulkData.Unlock(); Once(M);
		Px = MoveTemp(N); X = X2; Y = Y2;
	}
	}
	bool bSRGB = true; if (S) S->TryGetBoolField(TEXT("srgb"), bSRGB);
	T->SRGB = bSRGB && !Has(S, TEXT("comp"), TEXT("TC_NORMALMAP"));
	if (Has(S, TEXT("comp"), TEXT("TC_NORMALMAP"))) T->CompressionSettings = TC_Normalmap; else if (Has(S, TEXT("comp"), TEXT("TC_MASKS"))) T->CompressionSettings = TC_Masks; else if (Has(S, TEXT("comp"), TEXT("TC_VECTOR"))) T->CompressionSettings = TC_VectorDisplacementmap;
	if (Has(S, TEXT("group"), TEXT("TEXTUREGROUP_UI"))) T->LODGroup = TEXTUREGROUP_UI;
	T->AddressX = Has(S, TEXT("ax"), TEXT("TA_CLAMP")) ? TA_Clamp : Has(S, TEXT("ax"), TEXT("TA_MIRROR")) ? TA_Mirror : TA_Wrap; T->AddressY = Has(S, TEXT("ay"), TEXT("TA_CLAMP")) ? TA_Clamp : Has(S, TEXT("ay"), TEXT("TA_MIRROR")) ? TA_Mirror : TA_Wrap;
	if (Has(S, TEXT("filter"), TEXT("TF_BILINEAR"))) T->Filter = TF_Bilinear; else if (Has(S, TEXT("filter"), TEXT("TF_NEAREST"))) T->Filter = TF_Nearest;
	int64 Size = 0; for (const FTexture2DMipMap& M : T->GetPlatformData()->Mips) Size += M.BulkData.GetBulkDataSize();
	T->NeverStream = true; T->UpdateResource();
	FDGPic& C = Pics().FindOrAdd(P); if (C.Keep.IsValid()) GDGKept -= C.Size; C.Keep = TStrongObjectPtr<UTexture2D>(T); C.Tex = T; C.Size = Size; C.Used = ++GDGPicClock; GDGKept += Size; if (Low()) LetGo(LowKeep);
	return T;
}

// ---------------------------------------------------------------- models (glTF binary)
namespace
{
	struct FGlb
	{
		TSharedPtr<FJsonObject> J; TArray<uint8> Bin; FString Why;
		bool Load(const FString& P)
		{
			TArray<uint8> D; if (!FFileHelper::LoadFileToArray(D, *P)) {
#if PLATFORM_MAC
				const int Fd = open(TCHAR_TO_UTF8(*P), O_RDONLY); const int E = errno; if (Fd >= 0) close(Fd);
				Why = FString::Printf(TEXT("not readable (raw open %s, errno %d %s; platform file %s)"), Fd >= 0 ? TEXT("works") : TEXT("fails"), E, UTF8_TO_TCHAR(strerror(E)), FPlatformFileManager::Get().GetPlatformFile().GetName());
#else
				Why = TEXT("not readable");
#endif
				return false; } if (D.Num() < 20 || FMemory::Memcmp(D.GetData(), "glTF", 4)) { Why = FString::Printf(TEXT("not glTF (%d bytes)"), D.Num()); return false; }
			const uint32 JL = *(const uint32*)(D.GetData() + 12); const FString S = FString(FUTF8ToTCHAR((const ANSICHAR*)D.GetData() + 20, JL));
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(S), J) || !J) { Why = FString::Printf(TEXT("JSON not read (%u bytes): %s"), JL, *S.Left(120)); return false; }
			const int64 B = 20 + JL; if (B + 8 <= D.Num()) { const uint32 BL = *(const uint32*)(D.GetData() + B); Bin.Append(D.GetData() + B + 8, FMath::Min<int64>(BL, D.Num() - B - 8)); }
			return true;
		}
		/** One accessor as floats (Comps per element) or indices. */
		bool Floats(int32 A, int32 Comps, TArray<float>& Out) const
		{
			const TArray<TSharedPtr<FJsonValue>>& Acc = J->GetArrayField(TEXT("accessors")); if (!Acc.IsValidIndex(A)) return false; const TSharedPtr<FJsonObject> X = Acc[A]->AsObject();
			if (X->GetIntegerField(TEXT("componentType")) != 5126) return false; const int32 N = X->GetIntegerField(TEXT("count"));
			const TSharedPtr<FJsonObject> V = J->GetArrayField(TEXT("bufferViews"))[X->GetIntegerField(TEXT("bufferView"))]->AsObject();
			const int64 Off = V->GetIntegerField(TEXT("byteOffset")) + X->GetIntegerField(TEXT("byteOffset")); int32 St = 0; V->TryGetNumberField(TEXT("byteStride"), St); if (!St) St = Comps * 4;
			if (Off + int64(N - 1) * St + Comps * 4 > Bin.Num()) return false;
			Out.SetNumUninitialized(N * Comps); for (int32 I = 0; I < N; ++I) FMemory::Memcpy(&Out[I * Comps], Bin.GetData() + Off + int64(I) * St, Comps * 4); return true;
		}
		bool Indices(int32 A, TArray<uint32>& Out) const
		{
			const TArray<TSharedPtr<FJsonValue>>& Acc = J->GetArrayField(TEXT("accessors")); if (!Acc.IsValidIndex(A)) return false; const TSharedPtr<FJsonObject> X = Acc[A]->AsObject();
			const int32 Ct = X->GetIntegerField(TEXT("componentType")), N = X->GetIntegerField(TEXT("count")), Sz = Ct == 5125 ? 4 : Ct == 5123 ? 2 : 1;
			const TSharedPtr<FJsonObject> V = J->GetArrayField(TEXT("bufferViews"))[X->GetIntegerField(TEXT("bufferView"))]->AsObject(); const int64 Off = V->GetIntegerField(TEXT("byteOffset")) + X->GetIntegerField(TEXT("byteOffset"));
			if (Off + int64(N) * Sz > Bin.Num()) return false; Out.SetNumUninitialized(N); const uint8* P = Bin.GetData() + Off;
			for (int32 I = 0; I < N; ++I) Out[I] = Sz == 4 ? ((const uint32*)P)[I] : Sz == 2 ? ((const uint16*)P)[I] : P[I]; return true;
		}
	};
}
/** glTF is metres, Y up, right-handed; Unreal is centimetres, Z up, left-handed (the exporter swapped Y and Z, so swapping back keeps the triangles' turn). */
static FVector3f FromGltf(const float* P) { return FVector3f(P[0], P[2], P[1]) * 100.f; }

UStaticMesh* FDGAssets::Mesh(const FString& File, bool bCollide, const TArray<UMaterialInterface*>& SlotMats)
{
	const FString P = Full(File); if (TStrongObjectPtr<UStaticMesh>* C = Cache<UStaticMesh>().Find(P)) return C->Get();
	FGlb G; if (!G.Load(P)) { UE_LOG(LogTemp, Warning, TEXT("DG: pack model missing or broken %s: %s"), *P, *G.Why); return nullptr; }
	FMeshDescription MD; FStaticMeshAttributes A(MD); A.Register();
	TVertexAttributesRef<FVector3f> Pos = A.GetVertexPositions(); TVertexInstanceAttributesRef<FVector2f> UV = A.GetVertexInstanceUVs(); UV.SetNumChannels(1);
	TPolygonGroupAttributesRef<FName> Slot = A.GetPolygonGroupMaterialSlotNames();
	const TArray<TSharedPtr<FJsonValue>>* Mats = nullptr; G.J->TryGetArrayField(TEXT("materials"), Mats);
	TArray<FName> Slots;
	for (const TSharedPtr<FJsonValue>& Me : G.J->GetArrayField(TEXT("meshes"))) for (const TSharedPtr<FJsonValue>& PrV : Me->AsObject()->GetArrayField(TEXT("primitives")))
	{
		const TSharedPtr<FJsonObject> Pr = PrV->AsObject(), At = Pr->GetObjectField(TEXT("attributes")); TArray<float> Ps, Uv; TArray<uint32> Ix;
		if (!G.Floats(At->GetIntegerField(TEXT("POSITION")), 3, Ps)) continue; const int32 NV = Ps.Num() / 3;
		if (At->HasField(TEXT("TEXCOORD_0"))) G.Floats(At->GetIntegerField(TEXT("TEXCOORD_0")), 2, Uv);
		if (Pr->HasField(TEXT("indices"))) G.Indices(Pr->GetIntegerField(TEXT("indices")), Ix); else { Ix.SetNum(NV); for (int32 I = 0; I < NV; ++I) Ix[I] = I; }
		int32 Mi = -1; Pr->TryGetNumberField(TEXT("material"), Mi); FString Mn = TEXT("mat"); if (Mats && Mats->IsValidIndex(Mi)) (*Mats)[Mi]->AsObject()->TryGetStringField(TEXT("name"), Mn);
		const FPolygonGroupID Gp = MD.CreatePolygonGroup(); Slot[Gp] = FName(*Mn); Slots.Add(FName(*Mn));
		TArray<FVertexID> Vs; Vs.SetNum(NV); for (int32 I = 0; I < NV; ++I) { Vs[I] = MD.CreateVertex(); Pos[Vs[I]] = FromGltf(&Ps[I * 3]); }
		for (int32 T = 0; T + 2 < Ix.Num(); T += 3)
		{
			if (Ix[T] >= (uint32)NV || Ix[T + 1] >= (uint32)NV || Ix[T + 2] >= (uint32)NV) continue;
			TArray<FVertexInstanceID, TInlineAllocator<3>> Tri;
			for (int32 K : { 0, 1, 2 }) // glTF turns front faces anticlockwise, Unreal clockwise; the axis swap (a mirror) turns them back
			{
				const uint32 I = Ix[T + K]; const FVertexInstanceID VI = MD.CreateVertexInstance(Vs[I]); UV.Set(VI, 0, Uv.Num() >= int32(I * 2 + 2) ? FVector2f(Uv[I * 2], Uv[I * 2 + 1]) : FVector2f::ZeroVector); Tri.Add(VI);
			}
			MD.CreateTriangle(Gp, Tri);
		}
	}
	if (!MD.Triangles().Num()) { UE_LOG(LogTemp, Warning, TEXT("DG: pack model without triangles %s"), *P); return nullptr; }
	// what Unreal's importer did with "recompute normals": smooth over the triangles that share a vertex of the file, MikkTSpace tangents
	FStaticMeshOperations::ComputeTriangleTangentsAndNormals(MD); FStaticMeshOperations::ComputeTangentsAndNormals(MD, EComputeNTBsFlags::Normals | EComputeNTBsFlags::Tangents | (DG_PHONE ? EComputeNTBsFlags::None : EComputeNTBsFlags::UseMikkTSpace) | EComputeNTBsFlags::WeightedNTBs); // phone builds of Unreal leave MikkTSpace out (no tangents at all, and an ensure): its own tangents instead
	// Collision is made only for a model whose owners lead to a game world (UBodySetup's IsRuntime); in the editor its cooker hid
	// that, in a packaged app the floor had none. The game instance lasts across maps and answers with the current world.
	UObject* Outer = GetTransientPackage();
	if (bCollide && GEngine) for (const FWorldContext& C : GEngine->GetWorldContexts()) if (C.OwningGameInstance && C.WorldType == EWorldType::Game) { Outer = C.OwningGameInstance; break; }
	const FName MName(*FPaths::GetBaseFilename(P));
	UStaticMesh* M = NewObject<UStaticMesh>(Outer, StaticFindObjectFast(nullptr, Outer, MName) ? MakeUniqueObjectName(Outer, UStaticMesh::StaticClass(), MName) : MName, RF_Transient);
	for (int32 I = 0; I < Slots.Num(); ++I) M->GetStaticMaterials().Add(FStaticMaterial(SlotMats.IsValidIndex(I) ? SlotMats[I] : nullptr, Slots[I]
#if WITH_EDITORONLY_DATA
		, Slots[I]
#endif
		)); // before building: changing them later throws the built model away
	M->bAllowCPUAccess = bCollide; // a packaged game builds collision only from a model flagged so (the editor does not check)
	UStaticMesh::FBuildMeshDescriptionsParams B; B.bFastBuild = true; B.bMarkPackageDirty = false; B.bCommitMeshDescription = false; B.bAllowCpuAccess = bCollide; B.bBuildSimpleCollision = false;
	if (!M->BuildFromMeshDescriptions({ &MD }, B)) { UE_LOG(LogTemp, Warning, TEXT("DG: pack model not built %s"), *P); return nullptr; }
	for (FStaticMaterial& SM : M->GetStaticMaterials()) if (!SM.UVChannelData.bInitialized) SM.UVChannelData = FMeshUVChannelInfo(1.f); // built here, not cooked: no texture-streaming data (the pack's pictures do not stream), which Unreal ensures on
	if (bCollide) { M->CreateBodySetup(); if (UBodySetup* BS = M->GetBodySetup()) { BS->CollisionTraceFlag = CTF_UseComplexAsSimple; BS->bNeverNeedsCookedCollisionData = false; BS->CreatePhysicsMeshes(); if (BS->TriMeshGeometries.IsEmpty()) UE_LOG(LogTemp, Warning, TEXT("DG: pack model %s has no collision (owner %s, game world %d)"), *FPaths::GetBaseFilename(P), *GetNameSafe(Outer), Outer->GetWorld() && Outer->GetWorld()->IsGameWorld()); } }
	Cache<UStaticMesh>().Add(P, TStrongObjectPtr<UStaticMesh>(M)); return M;
}

// ---------------------------------------------------------------- sounds
namespace
{
	/** A Bink Audio decoder from the engine (its module registers it when loaded; a run without sound may not have loaded it yet). */
	ICompressedAudioInfo* BinkInfo()
	{
		static const FName Binka(TEXT("BINKA"));
		if (!IAudioInfoFactoryRegistry::Get().Find(Binka)) FModuleManager::Get().LoadModule(TEXT("BinkAudioDecoder"));
		return IAudioInfoFactoryRegistry::Get().Create(Binka);
	}
	class FDGPcmGen : public ISoundGenerator
	{
		TSharedPtr<TArray<int16>, ESPMode::ThreadSafe> Pcm; int64 At = 0; bool bLoop; bool bDone = false;
	public:
		FDGPcmGen(TSharedPtr<TArray<int16>, ESPMode::ThreadSafe> P, bool L) : Pcm(P), bLoop(L) {}
		virtual int32 OnGenerateAudio(float* Out, int32 N) override
		{
			const int64 Len = Pcm->Num(); const int16* S = Pcm->GetData(); int32 W = 0;
			while (W < N && Len > 0) { if (At >= Len) { if (!bLoop) break; At = 0; } const int32 K = (int32)FMath::Min<int64>(N - W, Len - At); for (int32 I = 0; I < K; ++I) Out[W + I] = S[At + I] * (1.f / 32768.f); W += K; At += K; }
			if (W < N) { FMemory::Memzero(Out + W, (N - W) * sizeof(float)); bDone = true; }
			return N;
		}
		virtual bool IsFinished() const override { return bDone; }
	};
	/** Plays the original's Bink Audio data with the engine's own decoder, a block at a time. */
	class FDGBinkGen : public ISoundGenerator
	{
		TSharedPtr<TArray<uint8>, ESPMode::ThreadSafe> Data; TUniquePtr<ICompressedAudioInfo> Info; TArray<int16> Buf; bool bLoop; bool bDone = false;
	public:
		FDGBinkGen(TSharedPtr<TArray<uint8>, ESPMode::ThreadSafe> D, bool L) : Data(D), bLoop(L)
		{
			Info.Reset(BinkInfo());
			FSoundQualityInfo Q; if (!Info || !Info->ReadCompressedInfo(Data->GetData(), Data->Num(), &Q)) { Info.Reset(); bDone = true; }
		}
		virtual int32 OnGenerateAudio(float* Out, int32 N) override
		{
			if (!Info || bDone) { FMemory::Memzero(Out, N * sizeof(float)); bDone = true; return N; }
			Buf.SetNumUninitialized(N, EAllowShrinking::No);
			const bool bEnd = Info->ReadCompressedData((uint8*)Buf.GetData(), bLoop, N * sizeof(int16)); // pads with silence at the end of a sound that doesn't loop
			for (int32 I = 0; I < N; ++I) Out[I] = Buf[I] * (1.f / 32768.f);
			if (bEnd && !bLoop) bDone = true;
			return N;
		}
		virtual bool IsFinished() const override { return bDone; }
	};
}
/** The loudness curve of a voice, as USoundWave::BakeEnvelopeAnalysis makes it (the original's waves have it baked in, pack files don't). */
static void DGEnvelope(UDGPcmWave* Wv, TSharedPtr<ICompressedAudioInfo> Info)
{
	TWeakObjectPtr<UDGPcmWave> Weak = Wv; const int32 Ch = FMath::Max(1, (int32)Wv->NumChannels); const float Hz = Wv->GetSampleRateForCurrentPlatform(); const int64 Most = int64(Wv->Duration * Hz) + 4800;
	AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [Weak, Pcm = Wv->Pcm, Bink = Wv->Bink, Info, Ch, Hz, Most]
	{
		Audio::FInlineEnvelopeFollowerInitParams P; P.SampleRate = Hz; P.AttackTimeMsec = 10; P.ReleaseTimeMsec = 100; Audio::FInlineEnvelopeFollower F(P);
		TArray<FSoundWaveEnvelopeTimeData> E; int64 At = 0;
		auto Feed = [&](const int16* S, int64 N) { for (int64 I = 0; I < N && At < Most; ++I, ++At) { float V = 0; for (int32 C = 0; C < Ch; ++C) V += S[I * Ch + C] / 32767.f; const float O = FMath::Clamp(F.ProcessSample(V / Ch), 0.f, 1.f); if (At % 1024 == 0) { FSoundWaveEnvelopeTimeData D; D.Amplitude = O; D.TimeSec = At / Hz; E.Add(D); } } };
		if (Pcm.IsValid()) Feed(Pcm->GetData(), Pcm->Num() / Ch);
		else if (Info.IsValid()) { TArray<int16> B; B.SetNumZeroed(4096 * Ch); for (bool bEnd = false; !bEnd && At < Most;) { bEnd = Info->ReadCompressedData((uint8*)B.GetData(), false, B.Num() * sizeof(int16)); Feed(B.GetData(), 4096); } }
		AsyncTask(ENamedThreads::GameThread, [Weak, E = MoveTemp(E)]() mutable { if (UDGPcmWave* W = Weak.Get()) W->Env = MoveTemp(E); });
	});
}
int32 GDGPackPlays = 0;
ISoundGeneratorPtr UDGPcmWave::CreateSoundGenerator(const FSoundGeneratorInitParams&)
{
	++GDGPackPlays; const bool bL = !!bLooping;
	if (Bink.IsValid()) return MakeShared<FDGBinkGen, ESPMode::ThreadSafe>(Bink, bL);
	return MakeShared<FDGPcmGen, ESPMode::ThreadSafe>(Pcm, bL);
}

USoundWave* FDGAssets::Sound(const FString& File, bool bLoop)
{
	// short sounds stay loaded; long ones (music) are freed once nothing plays them, and loaded again when asked for
	static TMap<FString, TWeakObjectPtr<USoundWave>> Long;
	const FString P = Full(File), Key = P + (bLoop ? TEXT("#loop") : TEXT(""));
	if (TStrongObjectPtr<USoundWave>* C = Cache<USoundWave>().Find(Key)) return C->Get(); if (TWeakObjectPtr<USoundWave>* L = Long.Find(Key)) if (L->IsValid()) return L->Get();
	if (P.EndsWith(TEXT(".binka")))
	{
		auto B = MakeShared<TArray<uint8>, ESPMode::ThreadSafe>(); FSoundQualityInfo Q;
		TUniquePtr<ICompressedAudioInfo> I(BinkInfo());
		if (!FFileHelper::LoadFileToArray(*B, *P) || !I || !I->ReadCompressedInfo(B->GetData(), B->Num(), &Q)) { UE_LOG(LogTemp, Warning, TEXT("DG: pack sound missing or not Bink Audio %s"), *P); return nullptr; }
		UDGPcmWave* Wv = NewObject<UDGPcmWave>(GetTransientPackage(), FreeName(UDGPcmWave::StaticClass(), FPaths::GetBaseFilename(P)), RF_Transient);
		Wv->Bink = B; Wv->NumChannels = Q.NumChannels; Wv->SetSampleRate(Q.SampleRate); Wv->Duration = bLoop ? INDEFINITELY_LOOPING_DURATION : Q.Duration; Wv->bLooping = bLoop; Wv->SoundGroup = SOUNDGROUP_Default;
		if (P.Contains(TEXT("/Voice/"))) DGEnvelope(Wv, TSharedPtr<ICompressedAudioInfo>(I.Release()));
		Cache<USoundWave>().Add(Key, TStrongObjectPtr<USoundWave>(Wv)); // compressed, so small enough to keep
		return Wv;
	}
	TArray<uint8> D; FWaveModInfo W; if (!FFileHelper::LoadFileToArray(D, *P) || !W.ReadWaveInfo(D.GetData(), D.Num()) || *W.pBitsPerSample != 16) { UE_LOG(LogTemp, Warning, TEXT("DG: pack sound missing or not 16-bit WAV %s"), *P); return nullptr; }
	auto Pcm = MakeShared<TArray<int16>, ESPMode::ThreadSafe>(); const int32 N = W.SampleDataSize / 2; Pcm->SetNumUninitialized(N); FMemory::Memcpy(Pcm->GetData(), W.SampleDataStart, N * 2);
	UDGPcmWave* Wv = NewObject<UDGPcmWave>(GetTransientPackage(), FreeName(UDGPcmWave::StaticClass(), FPaths::GetBaseFilename(P)), RF_Transient);
	const float Secs = float(N / FMath::Max<int32>(1, *W.pChannels)) / FMath::Max<int32>(1, *W.pSamplesPerSec);
	Wv->Pcm = Pcm; Wv->NumChannels = *W.pChannels; Wv->SetSampleRate(*W.pSamplesPerSec); Wv->Duration = bLoop ? INDEFINITELY_LOOPING_DURATION : Secs; Wv->bLooping = bLoop; Wv->SoundGroup = SOUNDGROUP_Default;
	if (P.Contains(TEXT("/Voice/"))) DGEnvelope(Wv, nullptr);
	if (Secs > 10) Long.Add(Key, Wv); else Cache<USoundWave>().Add(Key, TStrongObjectPtr<USoundWave>(Wv));
	return Wv;
}

