// The scene scripts: waiting, lines, pictures, movies, camera, sound. Command and condition names are the original's.
#include "Components/SpotLightComponent.h"
#include "DGPlatform.h"
#include "DGCrumb.h"
#include "DGDirector.h"
#include "DGAssets.h"
#include "DynamicRHI.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "DGFemme.h"
#include "DGMatchUI.h"
#include "DGMenus.h"
#include "DGStage.h"
#include "DGFirefly.h"
#include "DGUI.h"
#include "DGTouch.h"
#include "DGMod.h"
#include "DGSearch.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Components/Image.h"
#include "Components/LightComponent.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Engine/PostProcessVolume.h"
#include "Materials/Material.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundSubmix.h"
#include "SubmixEffects/AudioMixerSubmixEffectReverb.h"
#include "AudioDevice.h"
#include "DGVoice.h"
#include "Widgets/Images/SImage.h"
using namespace dgr;

// ---------------------------------------------------------------- arguments
static FString Plain(const FJVal& V) { if (!V) return FString(); const FJObj* O; if (V->TryGetObject(O)) { FString S; if ((*O)->TryGetStringField(TEXT("asset"), S)) return S; } FString S; V->TryGetString(S); return S; }
FJVal FDGCmd::Get(int32 I, const TCHAR* Name) const { if (N) if (FJVal V = N->TryGetField(Name)) return V; return I >= 0 && P.IsValidIndex(I) ? P[I] : nullptr; }
float FDGCmd::F(int32 I, const TCHAR* Nm, float D) const { double X = D; if (FJVal V = Get(I, Nm)) V->TryGetNumber(X); return X; }
bool FDGCmd::B(int32 I, const TCHAR* Nm, bool D) const { FJVal V = Get(I, Nm); bool b = D; if (V && !V->TryGetBool(b)) { double X; if (V->TryGetNumber(X)) b = X != 0; } return b; }
FString FDGCmd::S(int32 I, const TCHAR* Nm) const { return Plain(Get(I, Nm)); }
static double Fld(const FJObj& O, const TCHAR* K, double D = 0) { double X = D; O->TryGetNumberField(K, X); return X; }
FVector FDGCmd::V(int32 I, const TCHAR* Nm, FVector D) const { FJVal X = Get(I, Nm); const FJObj* O; return X && X->TryGetObject(O) ? FVector(Fld(*O, TEXT("X")), Fld(*O, TEXT("Y")), Fld(*O, TEXT("Z"))) : D; }
FVector2D FDGCmd::V2(int32 I, const TCHAR* Nm, FVector2D D) const { FJVal X = Get(I, Nm); const FJObj* O; return X && X->TryGetObject(O) ? FVector2D(Fld(*O, TEXT("X")), Fld(*O, TEXT("Y"))) : D; }
FRotator FDGCmd::R(int32 I, const TCHAR* Nm) const { FJVal X = Get(I, Nm); const FJObj* O; return X && X->TryGetObject(O) ? FRotator(Fld(*O, TEXT("Pitch")), Fld(*O, TEXT("Yaw")), Fld(*O, TEXT("Roll"))) : FRotator::ZeroRotator; }
static FText TextArg(const FJVal& V, FString* Key)
{
	const FJObj* O; const TArray<FJVal>* A;
	if (V && V->TryGetObject(O) && (*O)->TryGetArrayField(TEXT("st"), A) && A->Num() == 2) { if (Key) *Key = (*A)[1]->AsString(); return FDGData::Text((*A)[0]->AsString(), (*A)[1]->AsString()); }
	FString S; if (V) V->TryGetString(S); return FText::FromString(S);
}
FText FDGCmd::T(int32 I, const TCHAR* Nm, FString* Key) const { return TextArg(Get(I, Nm), Key); }
TArray<FText> FDGCmd::Texts(int32 I, const TCHAR* Nm) const { TArray<FText> R; const TArray<FJVal>* A; if (FJVal X = Get(I, Nm)) if (X->TryGetArray(A)) for (const FJVal& E : *A) R.Add(TextArg(E, nullptr)); return R; }

// ---------------------------------------------------------------- running
void UDGDirector::Initialize(FSubsystemCollectionBase& C) { Super::Initialize(C); C.InitializeDependency(UDGUI::StaticClass()); bAuto = FParse::Param(FCommandLine::Get(), TEXT("DGAuto")); FParse::Value(FCommandLine::Get(), TEXT("DGSpeed="), Speed); rng_seed(FPlatformTime::Cycles()); int32 Sd; if (FParse::Value(FCommandLine::Get(), TEXT("DGSeed="), Sd)) rng_seed(Sd); }
void UDGDirector::Deinitialize() { bRunning = false; Tasks.Empty(); Super::Deinitialize(); }
UDGUI* UDGDirector::UI() const { return GetGameInstance()->GetSubsystem<UDGUI>(); }
int32 UDGDirector::Spawn(FDGCo&& C, const TCHAR* Name) { TUniquePtr<FDGTask> T = MakeUnique<FDGTask>(); T->Id = ++LastId; T->Name = Name; T->Start(MoveTemp(C)); Tasks.Add(MoveTemp(T)); return LastId; }
void UDGDirector::Kill(int32& Id) { for (auto& T : Tasks) if (T->Id == Id) T->bKill = true; Id = 0; }
bool UDGDirector::Alive(int32 Id) const { for (auto& T : Tasks) if (T->Id == Id) return !T->bDone && !T->bKill; return false; }
Until UDGDirector::Wait(float Sec) { const double E = Now + Sec; return Until([this, E] { return Now >= E; }); }
Until UDGDirector::ScriptWait(float Sec) { const double E = Now + Sec; return Until([this, E] { return bSkip || Now >= E; }); }
void UDGDirector::Tick(float Dt)
{
	if (!GetWorld() || !GetWorld()->HasBegunPlay()) return;
	PhoneResTick(Dt);
	Dt = FMath::Min(Dt, .1f) * Speed; Now += Dt;
	for (int32 I = 0; I < Tasks.Num(); ++I) { FDGTask* T = Tasks[I].Get(); T->Tick(); if (!bRunning) { Tasks.Empty(); return; } }
	Tasks.RemoveAll([](const TUniquePtr<FDGTask>& T) { return T->bDone || T->bKill; });
	if (IsValid(Fem)) Fem->Speak(VoiceLoud());
	Fade.Tick(Dt); White.Tick(Dt); Dark.Tick(Dt); Film0.Tick(Dt); Shades(); WallGlow(Dt); NumberSway(Dt);
	for (FDGTween* T : { &ComicShow, &ComicX, &ComicY, &ComicS, &Fov, &Vig, &Drunk, &Blur, &Fstop, &DofK, &TrayZ, &DarkAdd }) T->Tick(Dt);
	if (BlurOut > 0 && Blur.L <= 0) { Blur.To(0, BlurOut); BlurOut = 0; }
	SoftTick(Dt);
	if (Comic)
	{
		for (const TCHAR* N : { TEXT("ScaleBox_34"), TEXT("ScaleBox_0"), TEXT("KeyLayer"), TEXT("OverlayImage") }) if (UWidget* X = Comic->W(N)) X->SetRenderOpacity(ComicShow.V);
		if (UWidget* X = Comic->W(bFull ? TEXT("ImageFull") : TEXT("Image"))) { FWidgetTransform T; T.Translation = FVector2D(ComicX.V * 19.2, ComicY.V * 10.8); T.Scale = FVector2D(ComicS.V);
			// WB_ComicEvent, Add Move Input: a page leans a little with the mouse
			if (!bFull) { float Mx = 0, My = 0; if (APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController(); PC && PC->GetMousePosition(Mx, My)) { if (ComicMouse > -1e5) ComicLean = FMath::Clamp(ComicLean + Mx - ComicMouse, -300.f, 300.f); ComicMouse = Mx; } const float L = ComicLean / 300; T.Shear = FVector2D(0, L); T.Scale.X *= 1 - FMath::Abs(L) * .01f; }
			X->SetRenderTransform(T); }
	}
	Candles(); SearchTick(); Camera(Dt);
}
void UDGDirector::Begin(bool bNew) { Stop(); bRunning = true; Next = ENext::None; Spawn(Main(bNew), TEXT("main")); }
void UDGDirector::BeginScript(const FString& N) { Stop(); bRunning = true; Next = ENext::None; Spawn(MainScript(N), TEXT("main")); }
void UDGDirector::Stop()
{
	bRunning = false; for (auto& T : Tasks) T->bKill = true;
	bScene = false; LifeKeep = 0; LifeShown = -1; bSkip = bWantNext = bPicking = bControl = bAsking = bFull = false; Mode = EMode::None; FemTask = PickTask = 0; bTwo = bBell = false; Labels.Reset();
	for (auto& S : Overlays) if (S) { S->StopMovies(); S->RemoveFromParent(); } Overlays.Reset(); Soft.Reset(); Glows.Reset(); SoulSkip = Comic = Film = Hands = Ending = Skill = Shared = Toast = nullptr; bCheer = bStatusView = false; Extra.Reset(); Hud0 = nullptr; Pick = nullptr;
	for (auto& KV : Sounds) if (IsValid(KV.Value)) KV.Value->Stop(); Sounds.Reset(); for (auto& V : Voices) if (IsValid(V)) V->Stop(); Voices.Reset(); if (IsValid(Voice)) Voice->Stop(); Voice = nullptr; VoiceEnd = 0;
	Fade.To(0, 0); White.To(0, 0); Dark.To(0, 0); DarkAdd.Set(0); Film0.To(0, 0); Shades(); Off = Off0 = Off1 = FVector::ZeroVector; Rot = Rot0 = Rot1 = FRotator::ZeroRotator; OL = 0; Vig.Set(0); Drunk.Set(0); bDrunk = false; Blur.Set(0); BlurOut = 0; Fstop.Set(0); Fov.Set(0); ShakeT = 0; bVoiceFx = false;
	GlassesClear(); TrayHide(); PropsClear(); SearchClear();
	if (GetWorld() && GetWorld()->HasBegunPlay()) { if (IsValid(Cam)) Cam->Destroy(); } Cam = nullptr; if (!IsValid(Fem)) Fem = nullptr;
}
bool UDGDirector::Remark(const FString& K)
{
	if (IsValid(Voice) && Voice->IsPlaying()) return false;
	if (USoundBase* S = Cast<USoundBase>(FDGData::Asset(TEXT("/Game/Bacchus/Audio/Voice/") + K, true))) { UAudioComponent* V = UGameplayStatics::CreateSound2D(GetWorld(), S, 1, 1, 0, nullptr, false, true); if (V) { Voice = V; Voices.Add(V); V->bIsUISound = true; if (Mode != EMode::None && G.level == 4) VoiceEcho(V); V->FadeIn(0, FMath::Max(.0001f, UI()->Vol(EDGSet::VolVoice))); } }
	return true;
}
void UDGDirector::TitleRemark(const FString& N)
{
	Stop(); bRunning = true; Next = ENext::None;
	Spawn([](UDGDirector* D, FString S) -> FDGCo { co_await D->Run(S); for (;;) co_await D->Wait(10); }(this, N), TEXT("main"));
}
/** Voice effect "Abyss" (DefaultGame.ini: BCS_DeveloperSettings_VoiceEffect; SEP_VoiceAbyss_*): two echoes and a short reverb, both sent at -2 dB. Level 4 always has it. */
void UDGDirector::VoiceEcho(UAudioComponent* V)
{
	if (!Abyss.Num())
	{
		FAudioDeviceHandle A = GetWorld() ? GetWorld()->GetAudioDevice() : FAudioDeviceHandle(); if (!A) return;
		auto Echo = [this](std::initializer_list<FDGVoiceTap> T) { UDGVoiceEchoPreset* P = NewObject<UDGVoiceEchoPreset>(this); P->Settings.Taps = T; P->Init(); return P; };
		auto Tap = [](float D, float H, float L, float Db) { FDGVoiceTap T; T.DelayMs = D; T.HighPassHz = H; T.LowPassHz = L; T.GainDb = Db; return T; };
		USubmixEffectReverbPreset* R = NewObject<USubmixEffectReverbPreset>(this); FSubmixEffectReverbSettings& S = R->Settings;
		S.bBypassEarlyReflections = true; S.LateDelay = .035f; S.DecayTime = .95f; S.AirAbsorptionGainHF = .5f; S.DecayHFRatio = .4f; S.LateGain = 1; S.Gain = 1; S.WetLevel = .224f; R->Init();
		USoundSubmix* E = NewObject<USoundSubmix>(this, TEXT("SMX_VoiceAbyss_Reflections")), * B = NewObject<USoundSubmix>(this, TEXT("SMX_VoiceAbyss_Reverb"));
		E->SubmixEffectChain = { Echo({ Tap(83, 250, 3200, -15), Tap(149, 250, 2600, -19) }) }; B->SubmixEffectChain = { Echo({ Tap(0, 180, 3800, 0) }), R };
		for (USoundSubmix* X : { E, B }) { X->AutoDisableTime = .5f; A->RegisterSoundSubmix(X, true); Abyss.Add(X); }
	}
	for (auto& X : Abyss) V->SetSubmixSend(X, .7943f);
}
/** CameraShake_Common: noise to the side only, Amp cm wide, Hz new values a second (the engine camera's Perlin noise). */
void UDGDirector::Shake(float Sec, float Amp, float Hz) { ShakeT = Sec; ShakeAmp = Amp; ShakeHz = Hz; ShakeAt = 0; for (float& N : ShakeN) N = FMath::FRandRange(-1.f, 1.f); }
void UDGDirector::TitleLine(const FString& N, TFunction<void()> Done)
{
	Stop(); bRunning = true; Next = ENext::None;
	if (N.EndsWith(TEXT("_Exit"))) Shared = Overlay(TEXT("WB_GameMenu_QuitDialogue"), 60); // her goodbye stays readable while everything goes black
	Spawn([](UDGDirector* D, FString S, TFunction<void()> F) -> FDGCo { co_await D->Run(S); D->UI()->After(.01f, MoveTemp(F)); for (;;) co_await D->Wait(10); }(this, N, MoveTemp(Done)), TEXT("main"));
}
FDGArgsP UDGDirector::Args(std::initializer_list<TPair<const TCHAR*, float>> L) { FDGArgsP A = MakeShared<FDGArgs>(); for (const auto& X : L) A->V.Add(X.Key, X.Value); return A; }
FDGCo UDGDirector::MainScript(FString N)
{
	Mode = EMode::Event; DGCrumb(TEXT("scene: event")); FDGAssets::Tidy(); Hud(false); Layer(TEXT("Match"), true); Camera(0); FamIdle();
	co_await Run(N); UE_LOG(LogTemp, Display, TEXT("DG: script %s finished, next %d"), *N, (int32)Next);
	if (Next == ENext::None && FDGMod::Get().bScript) { SearchClear(); G.where = 0; G.lives = FMath::Max(G.lives, 1); Next = ENext::Match; } FDGMod::Get().bScript = false; // started from the test menu: never stuck behind the scene
	if (Next != ENext::None) co_await Main(false);
}
FDGCo UDGDirector::Main(bool bNew)
{
	{ int32 Sw; if (bNew && FParse::Value(FCommandLine::Get(), TEXT("DGSearch="), Sw)) { bNew = false; G.seen_opening = true; } } // tests: straight into the bar
	if (bNew) { if (G.challenge) Next = ENext::Match; else { Mode = EMode::Event; Hud(false); Layer(TEXT("Match"), true); co_await Run(TEXT("CS_EVENT_000_00")); G.seen_opening = true; if (Next == ENext::None) Next = ENext::Match; } }
	else if (Next == ENext::None) Next = G.where == 1 ? ENext::SearchResume : ENext::Match;
	for (;;)
	{
		const ENext N = Next; Next = ENext::None; bSkip = false; VoiceStop(); UE_LOG(LogTemp, Display, TEXT("DG: next part %d (level %d round %d, lives %d, coins %d)"), (int32)N, G.level, G.round, G.lives, G.coins);
		if (N == ENext::Match) co_await Match();
		else if (N == ENext::Search) co_await Search(bNextWin, false);
		else if (N == ENext::SearchResume) co_await Search(G.search_win, true);
		else break;
	}
	UDGUI* U = UI(); U->After(.01f, [U] { U->GoTitle(); });
	for (;;) co_await Wait(10);
}

// ---------------------------------------------------------------- scripts
static const TArray<FJVal>* Script(const FString& N) { static FJObj All = FDGData::LoadJson(TEXT("Scripts.json")); const TArray<FJVal>* A; return All && All->TryGetArrayField(N, A) ? A : nullptr; }
FDGCo UDGDirector::Run(FString Name, FDGArgsP A)
{
	const TArray<FJVal>* S = Script(Name); if (!S) { UE_LOG(LogTemp, Warning, TEXT("DG: no script %s"), *Name); co_return; }
	UE_LOG(LogTemp, Display, TEXT("DG: script %s"), *Name);
	if (!A) A = MakeShared<FDGArgs>(); A->Start = Now; static uint32 Runs = 0; if (!A->bInner) A->Run = ++Runs;
	struct FEnd { TWeakObjectPtr<UDGUI> U; uint32 Id; ~FEnd() { if (Id && U.IsValid()) U->ScriptEnds(Id); } } AtEnd{ UI(), A->bInner ? 0 : A->Run }; // also when it is broken off
	for (int32 I = 0; I < S->Num();)
	{
		const TArray<FJVal>& O = (*S)[I]->AsArray(); const FString K = O[0]->AsString();
		if (K == TEXT("goto")) { I = (int32)O[1]->AsNumber(); continue; }
		if (K == TEXT("unless")) { I = Cond(O[1]->AsString(), A) ? I + 1 : (int32)O[2]->AsNumber(); continue; }
		if (K == TEXT("pick"))
		{
			float Sum = 0; for (const FJVal& X : O[1]->AsArray()) Sum += X->AsArray()[0]->AsNumber();
			float R = frand() * Sum; int32 To = I + 1; for (const FJVal& X : O[1]->AsArray()) { To = (int32)X->AsArray()[1]->AsNumber(); R -= X->AsArray()[0]->AsNumber(); if (R < 0) break; }
			I = To; continue;
		}
		TSharedRef<FDGCmd> C = MakeShared<FDGCmd>(); C->C = O[1]->AsString(); C->P = O[2]->AsArray(); C->N = O[3]->AsObject();
		if (!DoNow(*C, A)) co_await Do(C, A);
		++I;
	}
}
bool UDGDirector::Cond(const FString& E, const FDGArgsP& A)
{
	// tokens
	TArray<FString> T; for (int32 I = 0; I < E.Len();)
	{
		const TCHAR C = E[I]; if (FChar::IsWhitespace(C)) { ++I; continue; }
		if (FChar::IsAlnum(C) || C == '_' || C == '.') { int32 J = I; while (J < E.Len() && (FChar::IsAlnum(E[J]) || E[J] == '_' || E[J] == '.')) ++J; T.Add(E.Mid(I, J - I)); I = J; continue; }
		if (I + 1 < E.Len() && (E.Mid(I, 2) == TEXT("&&") || E.Mid(I, 2) == TEXT("||") || E.Mid(I, 2) == TEXT("==") || E.Mid(I, 2) == TEXT(">=") || E.Mid(I, 2) == TEXT("<=") || E.Mid(I, 2) == TEXT("!="))) { T.Add(E.Mid(I, 2)); I += 2; continue; }
		T.Add(FString(1, &C)); ++I;
	}
	int32 P = 0; auto Is = [&](const TCHAR* S) { if (T.IsValidIndex(P) && T[P] == S) { ++P; return true; } return false; };
	TFunction<FVal()> Or;
	auto Atom = [&]() -> FVal
	{
		if (Is(TEXT("("))) { FVal V = Or(); Is(TEXT(")")); return V; }
		if (!T.IsValidIndex(P)) return FVal();
		const FString Id = T[P++]; if (FChar::IsDigit(Id[0])) return { FCString::Atod(*Id) };
		TArray<FString> L; if (Is(TEXT("("))) { while (T.IsValidIndex(P) && T[P] != TEXT(")")) { if (T[P] != TEXT(",")) L.Add(T[P]); ++P; } ++P; }
		return Value(Id, L, A);
	};
	TFunction<FVal()> Not = [&]() -> FVal { if (Is(TEXT("!"))) { return { Not().True() ? 0. : 1. }; } return Atom(); };
	auto Cmp = [&]() -> FVal
	{
		FVal L = Not();
		for (const TCHAR* Op : { TEXT("=="), TEXT(">="), TEXT("<="), TEXT("!="), TEXT(">"), TEXT("<") }) if (Is(Op))
		{
			const FVal R = Not(); const FString O = Op; if (L.bS || R.bS) return { double((L.S == R.S) == (O == TEXT("=="))) };
			return { double(O == TEXT("==") ? L.N == R.N : O == TEXT("!=") ? L.N != R.N : O == TEXT(">=") ? L.N >= R.N : O == TEXT("<=") ? L.N <= R.N : O == TEXT(">") ? L.N > R.N : L.N < R.N) };
		}
		return L;
	};
	auto And = [&]() -> FVal { FVal V = Cmp(); while (Is(TEXT("&&"))) { const FVal R = Cmp(); V = { double(V.True() && R.True()) }; } return V; };
	Or = [&]() -> FVal { FVal V = And(); while (Is(TEXT("||"))) { const FVal R = And(); V = { double(V.True() || R.True()) }; } return V; };
	return Or().True();
}
/** Where the middle of a key's picture is when its actor stands at P: BP_EVE110_Key_Gold / _Silver, BP_EVE_GoddessFragment (KeyImagePivot 3.6 up, KeyImage relative to it, a 30 x 54 plane leaning 18 degrees). */
static FVector KeyAt(int32 Bit, const FVector& P, float Scale) { return P + FVector(0, 0, 3.6f * Scale) + Scale * (Bit == K_GOLD ? FVector(7.77f, 0, 24.28f) : Bit == K_SILVER ? FVector(7.38f, 0, 23.95f) : FVector(-6.84f, 0, 21.06f)); }
static int32 KeyBit(const FString& K) { return K == TEXT("KEY_GOLD") ? K_GOLD : K == TEXT("KEY_SILVER") ? K_SILVER : K_FRAGMENT; }
UDGDirector::FVal UDGDirector::Value(const FString& I, const TArray<FString>& P, const FDGArgsP& A)
{
	auto N = [](double X) { return FVal{ X }; }; const FString P0 = P.Num() ? P[0] : FString(); const int32 N0 = FCString::Atoi(*P0);
	if (I == TEXT("ArgInt") || I == TEXT("ArgBool")) return N(A ? A->V.FindRef(P0) : 0);
	if (I == TEXT("ResultIndex")) return N(Result);
	if (I == TEXT("ChallengeMode")) return N(G.challenge);
	if (I == TEXT("DemoBuild")) return N(0);
	if (I == TEXT("GameLevel")) return N(G.level);
	if (I == TEXT("FamTableLevel")) return N(fam_table_level());
	if (I == TEXT("CurrentPhase")) return N(G.f_phase);
	if (I == TEXT("CurrentTurn")) return N(G.turn);
	if (I == TEXT("FamAlcoholPercent")) return N(G.f_max > 0 ? 100. * G.f_alc / G.f_max : 0);
	if (I == TEXT("RemainLife")) return N(G.lives);
	if (I == TEXT("EndingAchieved")) return N(G.endings >> N0 & 1);
	if (I == TEXT("EndingReachedThisRun")) return N(G.endings_run >> N0 & 1);
	if (I == TEXT("HasKey")) return N((G.keys & KeyBit(P0)) != 0);
	if (I == TEXT("EverAcquiredKey")) return N((G.keys_ever & KeyBit(P0)) != 0);
	if (I == TEXT("LevelAdvanced")) return N(G.level_advanced);
	if (I == TEXT("AfterRetry")) return N(G.retry);
	if (I == TEXT("SeenFirstPlayHelp")) return N(G.seen_opening || bAuto);
	if (I == TEXT("FamInRoom")) return N(G.fam_in_room);
	if (I == TEXT("FamRoomMorningTalk")) return N(G.morning_talk);
	if (I == TEXT("TrickOveruse")) return N(G.cooloff_uses >= 3);
	if (I == TEXT("FamOverkill")) return N(bOverkill);
	if (I == TEXT("FamDefeatSealedOnCheer")) return N(bSealed);
	if (I == TEXT("AdvanceConditionMetOnWin") || I == TEXT("FamRetreatOnWin")) return N(I[0] == 'F' ? G.level >= 3 && !G.challenge && bOverkill : final_win_next());
	if (I == TEXT("KeyItemSpitOnWin")) return N(G.fragment && !(G.keys & K_FRAGMENT));
	if (I == TEXT("KeyItemsReturnOnWin")) return N(G.level == 3 && G.level_wins == 2 && (G.keys_ever & (K_SILVER | K_GOLD)) && !(G.keys & (K_SILVER | K_GOLD)));
	if (I == TEXT("OneNightEnding")) return N(G.one_nights + 1 >= 3); /* 0x144d928d0: "is the next night the ending": OneNightCount + 1 >= OneNightEndingCount (3, constructor 0x144de837e), checked before RecordOneNight */
	if (I == TEXT("BarDrinkUsed")) return N(G.bar_drink_used);
	if (I == TEXT("ChallengeCanAdvance5")) return N(challenge_can_skip(5));
	if (I == TEXT("ChallengeCanAdvance10")) return N(challenge_can_skip(10));
	if (I == TEXT("ChallengeBGMLevel")) return N(G.challenge ? (G.ch_l4 ? 4 : 0) : 0);
	if (I == TEXT("TipAcquired")) return N(P0 == TEXT("LustSoul") ? G.tip_lust : P0.StartsWith(TEXT("Memo")) ? G.memos >> (FCString::Atoi(*P0 + 4) / 10) & 1 : UI()->Progress->Tips.Contains(P0));
	if (I == TEXT("FamTrickCutIn")) { FVal V; V.bS = true; V.S = CutIn(); return V; }
	if (A) if (const float* X = A->V.Find(I)) return N(*X);
	bool bKnown = false; FVal V = SearchValue(I, P, bKnown); if (bKnown) return V;
	V = FVal(); V.bS = true; V.S = I; return V; // a plain word, e.g. "Bottle"
}

// ---------------------------------------------------------------- lines and sound
USoundBase* UDGDirector::Sound(const FString& N0)
{
	FString N = N0; N.ReplaceInline(TEXT("-"), TEXT("_")); N.RemoveFromStart(TEXT("SC_"));
	if (N == TEXT("MainGame_Board_Count_Up")) N = TEXT("RoundCountUp");
	for (const TCHAR* D : { TEXT("SE/"), TEXT("Voice/"), TEXT("ME/"), TEXT("BGM/") }) if (USoundBase* S = Cast<USoundBase>(FDGData::Asset(FString(TEXT("/Game/Bacchus/Audio/")) + D + N, true))) return S;
	return nullptr;
}
UAudioComponent* UDGDirector::PlaySE(const FString& N, float V, const FString& As, bool bLoop, float In)
{
	if (bSkip) return nullptr; USoundBase* S = Sound(N); if (!S) { UE_LOG(LogTemp, Warning, TEXT("DG: no sound %s"), *N); return nullptr; }
	const bool bVoice = S->GetPathName().Contains(TEXT("/Voice/"));
	UAudioComponent* C = UGameplayStatics::CreateSound2D(GetWorld(), S, 1, 1, 0, nullptr, false, true); if (!C) return nullptr;
	if (bLoop) if (USoundWave* W = Cast<USoundWave>(S)) W->bLooping = true;
	C->bIsUISound = true; C->FadeIn(In, FMath::Max(.0001f, V * UI()->Vol(bVoice ? EDGSet::VolVoice : EDGSet::VolSE)));
	if (bVoice && As.IsEmpty()) { Voices.RemoveAll([](const TObjectPtr<UAudioComponent>& X) { return !IsValid(X) || !X->IsPlaying(); }); Voices.Add(C); Voice = C; VoiceEnd = Now + S->GetDuration() * Speed; }
	if (!As.IsEmpty()) Sounds.Add(As, C); if (SoulSkip) Effects.Add(C);
	return C;
}
static TWeakObjectPtr<USoundWave> GDGDeaf; // tests without sound: -DGMouth moves her mouth to the line that would be heard
/** How loud the voice is at this moment, against its loudest one (the wave's baked loudness curve). */
float UDGDirector::VoiceLoud()
{
	USoundWave* W = nullptr; if (GDGDeaf.IsValid()) { if (Now < VoiceEnd) W = GDGDeaf.Get(); } else if (IsValid(Voice) && Voice->IsPlaying()) W = Cast<USoundWave>(Voice->Sound); if (!W) { VoiceWave = nullptr; return 0; } const UDGPcmWave* Pk = Cast<UDGPcmWave>(W); const TArray<FSoundWaveEnvelopeTimeData>& E = Pk ? Pk->Env : W->CookedEnvelopeTimeData;
	if (VoiceWave != W) { VoiceWave = W; VoiceAt = Now; VoicePeak = 0; } if (VoicePeak <= 0) for (const auto& X : E) VoicePeak = FMath::Max(VoicePeak, X.Amplitude); /* a pack voice's curve comes a moment after it starts */ if (E.Num() < 2 || VoicePeak <= 0) return 0;
	const float T = (Now - VoiceAt) / FMath::Max(Speed, .01f) * (IsValid(Voice) ? Voice->PitchMultiplier : 1.f), St = E[1].TimeSec - E[0].TimeSec; const int32 I = FMath::FloorToInt32(T / FMath::Max(St, .001f)); if (I < 0 || I + 1 >= E.Num()) return 0;
	return FMath::Clamp(FMath::Lerp(E[I].Amplitude, E[I + 1].Amplitude, FMath::Clamp(T / St - I, 0.f, 1.f)) / VoicePeak, 0.f, 1.f);
}
UDGDialogue* UDGDirector::Line()
{
	if (Comic) return Comic->W<UDGDialogue>(TEXT("WB_MainGame_DialogueText"));
	// the title and the settings page show what she says on a line of their own
	if (Mode == EMode::None && !Shared) if (UDGScreen* F = UI()->Front()) if (F->Name == TEXT("WB_Title") || F->Name == TEXT("WB_Setting")) if (UDGDialogue* D = F->W<UDGDialogue>(TEXT("WB_MainGame_DialogueText"))) return D;
	if (!Shared) { Shared = Overlay(TEXT("WB_SharedDialogue"), 60); Shared->Show(TEXT("BK"), false); Shared->Show(TEXT("WBLetterBox"), false); Shared->Show(TEXT("WB_ApproachMessage"), false); }
	return Shared->W<UDGDialogue>(TEXT("WB_MainGame_DialogueText"));
}
void UDGDirector::Hush() { if (UDGDialogue* D = Line()) D->Hide(); VoiceStop(); }
void UDGDirector::VoiceStop(bool bNamed)
{
	for (auto& V : Voices) if (IsValid(V)) V->FadeOut(.1f, 0); Voices.Reset(); if (IsValid(Voice)) Voice->FadeOut(.1f, 0); Voice = nullptr; VoiceEnd = 0;
	if (bNamed) for (auto It = Sounds.CreateIterator(); It; ++It) if (!IsValid(It.Value()) || (It.Value()->Sound && It.Value()->Sound->GetPathName().Contains(TEXT("/Voice/")))) { if (IsValid(It.Value())) It.Value()->FadeOut(.1f, 0); It.RemoveCurrent(); }
}
void UDGDirector::Speak(FString Vo)
{
	if (!Vo.IsEmpty()) { Vo.ReplaceInline(TEXT("-"), TEXT("_")); if (USoundBase* S = Cast<USoundBase>(FDGData::Asset(TEXT("/Game/Bacchus/Audio/Voice/") + Vo, true))) { Voice = UGameplayStatics::CreateSound2D(GetWorld(), S, 1, 1, 0, nullptr, false, true); if (Voice) { Voices.Add(Voice); Voice->bIsUISound = true; if (bVoiceFx || (Mode != EMode::None && G.level == 4)) VoiceEcho(Voice); Voice->FadeIn(0, FMath::Max(.0001f, UI()->Vol(EDGSet::VolVoice))); VoiceEnd = Now + S->GetDuration() * Speed; }
		static const bool bDeaf = FParse::Param(FCommandLine::Get(), TEXT("DGMouth")); if (!Voice && bDeaf) { GDGDeaf = Cast<USoundWave>(S); VoiceWave = nullptr; VoiceEnd = Now + S->GetDuration() * Speed; } } }
}
FDGCo UDGDirector::Say(FText T, FString Vo, bool bAutoNext, float After, float Max)
{
	if (T.IsEmpty()) { if (UDGDialogue* D = Line()) D->Hide(); co_return; }
	if (bSkip) co_return;
	if (bHoldLine) { bHoldLine = false; bAutoNext = false; }
	VoiceStop(false);
	Speak(Vo);
	TWeakObjectPtr<UDGDialogue> D = Line(); if (!D.IsValid()) co_return;
	D->Say(T, bAutoNext ? 1e9f : -1.f); /* it stays until the next line or @Dialogue "" */ bNext = false; bWantNext = true; const double T0 = Now;
	bool bCut = false; // sent on by the player: her voice ends with the line (BCS_ChobiCommand_Dialogue stops its VoiceComponent when it finishes, is replaced or is broken off)
	if (bAutoNext)
	{
		co_await Until([this, D, T0, Max, &bCut] { if (bSkip || !D.IsValid() || !D->Top()->IsInViewport() || (Max > 0 && Now > T0 + Max)) return true; if (bNext) { bNext = false; if (D->Typing()) D->Complete(); else { bCut = true; return true; } } return (Speed > 1 ? !D->Typing() : D->Read()) && Now >= VoiceEnd; });
		if (!bSkip && After > 0) co_await ScriptWait(After);
	}
	else
		for (;;)
		{
			co_await Until([this, D, T0] { return bSkip || bNext || !D.IsValid() || !D->Top()->IsInViewport() || (bAuto && Now > T0 + .4); }); if (bSkip || bAuto || !D.IsValid()) break;
			bNext = false; if (!D->Typing()) { UI()->SE(TEXT("TextNext")); break; } D->Complete();
		}
	bWantNext = false; if (bSkip && D.IsValid()) D->Hide(); if (!bAutoNext || bCut || bSkip) VoiceStop(false);
}
/** Choices are the only thing that still needs an answer while a scene is skipped. */
bool UDGDirector::Key(const FKey& K)
{
	if (!bRunning) return false; UDGScreen* F = UI()->Front();
	if (GrowthSkip && F && F->Name == TEXT("WB_GameOver") && (K == EKeys::Escape || K == EKeys::Gamepad_FaceButton_Right)) { GrowthSkip(); return true; }
	const bool bIdle = !F || F->Name == TEXT("WB_MainGame") || F->Name == TEXT("WB_SearchMode") || F->Name == TEXT("DG_Pick");
	const bool bMouse = K == EKeys::LeftMouseButton; const bool bYes = bMouse || K == EKeys::Enter || K == EKeys::SpaceBar || K == EKeys::Gamepad_FaceButton_Bottom;
	// Heaven and Hell's coin: its button ignores the pointer in the original's layout (Visibility 3), so Enter or a pad stopped it but a click or a tap never did (a phone was stuck, issue #8)
	if (bMouse && F && F->Name == TEXT("WB_CoinFlip")) { if (UDGButton* B = F->Btn(TEXT("Button_24"))) B->Press(); return true; }
	if (!bIdle) return false;
	if (SoulSkip && !bSkip && (K == EKeys::Escape || K == EKeys::Gamepad_FaceButton_Right)) { if (UDGButton* B = SoulSkip->Btn(TEXT("SkipButton"))) B->Press(); return true; }
	if (bMouse && SoulSkip && SoulSkip->Btn(TEXT("SkipButton")) && FDGTouch::Over(SoulSkip->Btn(TEXT("SkipButton")))) return false;
	if (Comic && bComicSkip && !bSkip && (K == EKeys::Escape || K == EKeys::Gamepad_FaceButton_Right)) { UDGButton* B = Comic->Btn(TEXT("SkipButton")); if (B) B->Press(); return true; }
	if (bMouse && Comic && Comic->Btn(TEXT("SkipButton")) && FDGTouch::Over(Comic->Btn(TEXT("SkipButton")))) return false;
	if (bWantNext && bYes && !bPicking && !bControl) { bNext = true; return !bMouse; }
	if (bControl && Walker) return Walker->Key(K);
	return false;
}

// ---------------------------------------------------------------- picture
void UDGDirector::Shades()
{
	int32 I = 0; for (FDGShade* S : { &Fade, &Dark, &White, &Film0 })
	{
		S->Z = I == 0 ? 5 : I == 1 ? 4 : I == 2 ? 90 /* the original's layer 80; widgets get 10 more than their number */ : 45; ++I;
		if (S->A > 0 && !S->W && GetGameInstance()->GetGameViewportClient()) { S->W = SNew(SImage).Image(FCoreStyle::Get().GetBrush("GenericWhiteBox")).Visibility(EVisibility::HitTestInvisible); GetGameInstance()->GetGameViewportClient()->AddViewportWidgetContent(S->W.ToSharedRef(), S->Z); }
		if (S->W) { FLinearColor C = S->C; C.A = S->A; S->W->SetColorAndOpacity(C); if (S->A <= 0 && !S->Busy()) { if (UGameViewportClient* V = GetGameInstance()->GetGameViewportClient()) V->RemoveViewportWidgetContent(S->W.ToSharedRef()); S->W.Reset(); } }
	}
}
UDGScreen* UDGDirector::Overlay(const FString& N, int32 Z) { UDGScreen* S = UDGScreen::Make(GetGameInstance(), N); if (S) { S->AddToViewport(Z); Overlays.Add(S); } return S; }
void UDGDirector::Drop(TObjectPtr<UDGScreen>& S) { if (S) { S->StopMovies(); S->RemoveFromParent(); Overlays.Remove(S); } S = nullptr; }
void UDGDirector::SoftShow(UDGScreen* S, float Sec) { if (!S || Sec <= 0 || bSkip) return; S->SetRenderOpacity(0); Soft.Add({ S, 0, 1, 0, Sec, false }); }
void UDGDirector::SoftHide(TObjectPtr<UDGScreen>& S, float Sec)
{
	if (!S) return; if (Sec <= 0 || bSkip) { Drop(S); return; }
	Soft.RemoveAll([&S](const FSoft& F) { return F.S == S; }); Soft.Add({ S.Get(), S->GetRenderOpacity(), 0, 0, Sec, true }); S = nullptr;
}
void UDGDirector::SoftTick(float Dt)
{
	for (FSoft& F : Soft) if (UDGScreen* S = F.S.Get())
	{
		F.T = bSkip ? F.L : F.T + Dt; S->SetRenderOpacity(FMath::Lerp(F.From, F.To, FMath::Clamp(F.T / F.L, 0.f, 1.f)));
		if (F.T >= F.L && F.bDrop) { TObjectPtr<UDGScreen> P = S; Drop(P); }
	}
	Soft.RemoveAll([](const FSoft& F) { return !F.S.IsValid() || F.T >= F.L; });
	for (FGlow& G0 : Glows) if (G0.I.IsValid() && G0.Halo.IsValid())
	{
		G0.T += Dt; const float S = FMath::Sin(UE_TWO_PI * G0.T / G0.Pulse), B = 1.075f + .075f * S; G0.I->SetColorAndOpacity(FLinearColor(B, B, B, 1));
		G0.Halo->SetRenderScale(FVector2D(1.025f + .075f * S)); FLinearColor C = G0.C; C.A *= .675f + .325f * S; G0.Halo->SetColorAndOpacity(C);
	}
	Glows.RemoveAll([](const FGlow& G0) { return !G0.I.IsValid(); });
	if (Extra.Contains(TEXT("Noise")) && (NoiseT += Dt) >= 1 / 24.f) { NoiseT = FMath::Fmod(NoiseT, 1 / 24.f); NoiseDraw(); }
	if (UTextBlock* B = DeathText.Get())
	{
		DeathT += Dt; const float K = FMath::Clamp(DeathT / 2.5f, 0.f, 1.f), G1 = 1 - FMath::Clamp(DeathT / 6, 0.f, 1.f); B->SetRenderOpacity(K * K * (3 - 2 * K)); B->SetRenderScale(FVector2D(1 + .1f * (1 - G1 * G1 * G1)));
	}
}
static UTexture2D* DGDraw(UTexture2D* T, int32 W, int32 H, bool bSoft, TFunctionRef<void(FColor*)> Fill)
{
	if (!T) { T = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8); if (!T) return nullptr; T->Filter = bSoft ? TF_Bilinear : TF_Nearest; T->SRGB = !bSoft; T->AddressX = T->AddressY = TA_Clamp; T->NeverStream = true; }
	FByteBulkData& D = T->GetPlatformData()->Mips[0].BulkData; Fill(static_cast<FColor*>(D.Lock(LOCK_READ_WRITE))); D.Unlock(); T->UpdateResource(); return T;
}
void UDGDirector::NoiseDraw()
{
	NoiseTex = DGDraw(NoiseTex, 320, 180, false, [](FColor* P)
	{
		for (int32 Y = 0; Y < 180; ++Y)
		{
			const float Row = FMath::FRand() * 50, Dy = Y - 89.5f;
			for (int32 X = 0; X < 320; ++X) { const float Dx = X - 159.5f; const uint8 V = (uint8)FMath::Clamp((FMath::FRand() * 155 + Row + 65) * FMath::Clamp(1 - Dx * Dx * 2.9297e-5f - Dy * Dy * 9.2593e-5f, .08f, 1.f), 0.f, 255.f); *P++ = FColor(V, V, V); }
		}
	});
}
void UDGDirector::GlowOn(UDGScreen* S, UImage* I, FVector2D Size, float Pulse)
{
	UCanvasPanel* C = Cast<UCanvasPanel>(I->GetParent()); UCanvasPanelSlot* At = Cast<UCanvasPanelSlot>(I->Slot); if (!C || !At) return;
	if (!HaloTex) HaloTex = DGDraw(nullptr, 128, 128, true, [](FColor* P) { for (int32 Y = 0; Y < 128; ++Y) for (int32 X = 0; X < 128; ++X) { const float A = FMath::Max(0.f, 1 - FMath::Sqrt(FMath::Square(X - 63.5f) + FMath::Square(Y - 63.5f)) / 64); *P++ = FColor(255, 255, 255, (uint8)(A * A * 255)); } });
	UImage* H = S->WidgetTree->ConstructWidget<UImage>(); FSlateBrush B; B.SetResourceObject(HaloTex); B.DrawAs = ESlateBrushDrawType::Image; B.ImageSize = FVector2f(Size * 1.95f); H->SetBrush(B); H->SetVisibility(ESlateVisibility::HitTestInvisible); At->SetZOrder(1);
	UCanvasPanelSlot* Sl = C->AddChildToCanvas(H); Sl->SetAnchors(At->GetAnchors()); Sl->SetAlignment(FVector2D(.5, .5)); Sl->SetOffsets(FMargin(0, 0, Size.X * 1.95f, Size.Y * 1.95f)); Sl->SetZOrder(0); Glows.Add({ I, H, FLinearColor(1, .85f, .5f, 1), 0, Pulse });
}
void UDGDirector::ComicOpen(bool bSk)
{
	if (Comic) { bComicSkip = bSk; return; }
	Hush(); Comic = Overlay(TEXT("WB_ComicEvent"), 40); ComicShow.Set(1); ComicX.Set(0); ComicY.Set(0); ComicS.Set(1); bFull = false; bComicSkip = bSk; bComicFilmDone = true;
	for (const TCHAR* N : { TEXT("Image"), TEXT("ImageFull"), TEXT("KeyLayer"), TEXT("DialogueShadow"), TEXT("SkipConfirmDim") }) Comic->Show(N, false);
	Comic->Show(TEXT("SkipButton"), bSk); if (UDGButton* B = Comic->Btn(TEXT("SkipButton"))) B->OnPress = [this] { if (!bSkip && !(UI()->Front() && UI()->Front()->Name.StartsWith(TEXT("WB_Setting")))) UI()->Confirm(TEXT("UI"), TEXT("SYS_CONTINUE_EVE_SKIP_NORMAL"), [this](bool b) { if (b) { bSkip = true; Hush(); } }); };
}
void UDGDirector::ComicImage(const FString& I0, bool bF)
{
	if (!Comic) ComicOpen(true); bFull = bF; ComicLean = 0; if (!bSkip) Comic->Play(TEXT("ChangeImage")); ComicX.Set(0); ComicY.Set(0); ComicS.Set(1);
	Comic->Show(TEXT("OverlayImage"), false); Comic->Show(TEXT("Image"), !bF); Comic->Show(TEXT("ImageFull"), bF); Comic->Show(TEXT("DialogueShadow"), bF); const TCHAR* W = bF ? TEXT("ImageFull") : TEXT("Image");
	if (I0 == TEXT("MT_Comic_Movie")) { Comic->Movie(W, ComicMovie, false, false, [this] { bComicFilmDone = true; }); return; }
	UTexture2D* T = nullptr; for (const TCHAR* D : { TEXT("/Game/Bacchus/EventScript/Event/"), TEXT("/Game/Bacchus/Art/UI/Ending/"), TEXT("/Game/Bacchus/Gameplay/MainGame/KeyItem/") })
	{
		const FString Dir = I0.Mid(2, 9); // T_EVENT_000_020 -> EVENT_000
		T = Cast<UTexture2D>(FDGData::Asset(FString(D) + Dir + TEXT("/") + I0, true)); if (!T) T = Cast<UTexture2D>(FDGData::Asset(FString(D) + I0, true)); if (T) break;
	}
	if (!T && I0 == TEXT("Black")) { if (UImage* X = Comic->W<UImage>(W)) { FSlateBrush B; B.ImageSize = FVector2f(1920, 1080); B.TintColor = FLinearColor::Black; B.DrawAs = ESlateBrushDrawType::Image; X->SetBrush(B); } return; } if (!T) T = Cast<UTexture2D>(DGFindTexture(I0)); if (!T) { UE_LOG(LogTemp, Warning, TEXT("DG: no picture %s"), *I0); return; }
	if (UImage* X = Comic->W<UImage>(W)) { FSlateBrush B; B.SetResourceObject(T); B.ImageSize = FVector2f(T->GetSizeX(), T->GetSizeY()); B.DrawAs = ESlateBrushDrawType::Image; X->SetBrush(B); }
}
/** The page, the black behind it and the frame fade, then the screen goes. */
void UDGDirector::ComicEnd()
{
	VoiceStop(); if (!Comic || bSkip) { ComicClose(); return; } TWeakObjectPtr<UDGScreen> S = Comic; Comic = nullptr; ComicClose(); S->Play(TEXT("FadeOut")); if (UDGScreen* Fr = S->Sub(TEXT("WB_Common_Frame"))) Fr->Play(TEXT("FadeOut"));
	UI()->After(.3f, [this, S] { if (S.IsValid()) { TObjectPtr<UDGScreen> P = S.Get(); Drop(P); } });
}
void UDGDirector::ComicClose()
{
	if (bSkip) { VoiceStop(); for (auto& T : Tasks) if (T->Name == TEXT("fam") || T->Name == TEXT("fam2")) T->bKill = true; } // what her animations were still going to say, too
	Drop(Comic); ComicMovie.Reset(); bSkip = false; bFull = false; for (const TCHAR* K : { TEXT("Flip"), TEXT("Obi"), TEXT("Noise") }) if (TObjectPtr<UDGScreen>* S = Extra.Find(K)) { Drop(*S); Extra.Remove(K); }
}
static FString FilmPath(const FString& M)
{
	static const TMap<FString, FString> C = { {TEXT("DA_ComicMovie_EV010_090"),TEXT("Event/T_EVENT_010_090")},{TEXT("DA_ComicMovie_EV030_030"),TEXT("Event/T_EVENT_030_030")},{TEXT("DA_ComicMovie_Painful"),TEXT("Event/T_PRERENDER_PAINFUL")},{TEXT("DA_ComicMovie_Corrido"),TEXT("Event/T_PRERENDER_CORRIDO")},{TEXT("DA_ComicMovie_Title"),TEXT("Event/T_PRERENDER_TITLE")},{TEXT("DA_ComicMovie_PlayerBloodVomit"),TEXT("Player/T_PLAYER_BLOODVOMIT_A")},{TEXT("DA_ComicMovie_PukeyCorrido"),TEXT("Event/T_PRERENDER_PUKEY_CORRIDO")},{TEXT("DA_ComicMovie_SpecialArt000"),TEXT("Event/T_SPECIALART_000")},{TEXT("DA_ComicMovie_SpecialArt010"),TEXT("Event/T_SPECIALART_010")},{TEXT("DA_ComicMovie_SpecialArt020"),TEXT("Event/T_SPECIALART_020")},{TEXT("DA_ComicMovie_SpecialArt030"),TEXT("Event/T_SPECIALART_030")} };
	if (const FString* S = C.Find(M)) return *S;
	for (const TCHAR* D : { TEXT("Event/"), TEXT("Player/"), TEXT("Fam/"), TEXT("Logo/") }) if (FPaths::FileExists(FDGAssets::MovieFile(D + M + TEXT(".mp4")))) return D + M;
	return M;
}
FDGCo UDGDirector::PlayFilm(FString M, bool bWait, bool bKeep, bool bChroma, float Max)
{
	if (bSkip) co_return; if (!Film) Film = Overlay(TEXT("DG_Movie"), 55); bFilmDone = false; bKeepFilm = bKeep; FilmStart = Now;
	Film->Movie(TEXT("Image"), FilmPath(M), false, bChroma, [this] { bFilmDone = true; if (!bKeepFilm) UI()->After(.01f, [this] { if (bFilmDone) Drop(Film); }); });
	if (USoundBase* S = Cast<USoundBase>(FDGData::Asset(TEXT("/Game/Bacchus/Audio/SE/") + M, true))) if (bChroma) PlaySE(M);
	if (bWait) { const double T0 = Now; co_await Until([this, T0, Max] { return bSkip || bFilmDone || Speed > 1 || (Max > 0 && Now > T0 + Max); }); }
}
/** Opening: only Femme's arm, waving from behind the pillar. A 70 x 70 cm card with a sheet of 7 x 4 pictures; gone after four waves. */
FDGCo UDGDirector::WaveArm(FVector At)
{
	TWeakObjectPtr<AStaticMeshActor> A = GetWorld()->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator); if (!A.IsValid()) co_return;
	UStaticMeshComponent* C = A->GetStaticMeshComponent(); C->SetMobility(EComponentMobility::Movable); C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"))); C->SetCollisionEnabled(ECollisionEnabled::NoCollision); C->SetCastShadow(false);
	A->SetActorRotation(FRotator(0, -90, 0)); C->SetWorldRotation((FQuat(FRotator(0, -90, 0)) * FQuat(FRotator(0, 0, 90)))); A->SetActorScale3D(FVector(.7, .7, 1));
	UMaterialInstanceDynamic* M = FDGAssets::Fill(C->CreateDynamicMaterialInstance(0, FDGAssets::Mat(TEXT("/Game/DG/Materials/M_DG_Wave.M_DG_Wave")))); TWeakObjectPtr<UMaterialInstanceDynamic> W = M;
	const double T0 = Now; co_await Until([this, T0, A, W] { if (!A.IsValid() || !W.IsValid() || bSkip) return true; const int32 F = (Now - T0) * WaveFps; W->SetScalarParameterValue(TEXT("Frame"), FMath::Min(F, 27)); return F >= 28; });
	if (A.IsValid()) A->Destroy();
}
void UDGDirector::Layer(const FString& L0, bool bOn)
{
	if (FParse::Param(FCommandLine::Get(), TEXT("DGTrace"))) UE_LOG(LogTemp, Display, TEXT("DG: layer %s %d"), *L0, bOn);
	FString L = L0; L.RemoveFromStart(TEXT("LV_Sandbox_")); L.RemoveFromStart(TEXT("MainGame_"));
	if (L == TEXT("SearchMode_Fam")) { if (Femme()) Femme()->SetActorHiddenInGame(!bOn); return; }
	// the scenes switch the fog by itself, apart from the lights
	if (L.StartsWith(TEXT("Fog_"))) { if (bOn) FogNow = L; else if (FogNow == L) FogNow.Reset(); return; }
	auto Set = [this](const FString& Tag, bool b) { const FName T(*(TEXT("L.") + Tag)); for (TActorIterator<AActor> It(GetWorld()); It; ++It) if (It->ActorHasTag(T)) { It->SetActorHiddenInGame(!b); It->SetActorEnableCollision(b); if (APostProcessVolume* V = Cast<APostProcessVolume>(*It)) V->bEnabled = b; TArray<ULightComponent*> Ls; It->GetComponents(Ls); for (ULightComponent* X : Ls) X->SetVisibility(b); } PhoneShadows(GetWorld(), UI() ? UI()->Get(EDGSet::Quality) : 0); };
	if (bOn && (L == TEXT("Match") || L == TEXT("Win") || L == TEXT("Lose"))) bOpening = false;
	if (L == TEXT("Match") || L == TEXT("Win") || L == TEXT("Lose") || L == TEXT("Event"))
	{
		if (!bOn) return; FogNow = L == TEXT("Match") ? TEXT("Fog_MainGame") : L == TEXT("Win") ? TEXT("Fog_Seach_Win") : L == TEXT("Lose") ? TEXT("") : TEXT("Fog_Event000"); // Lose: CS_Search_StartFromLose brings Fog_Seach_Lose itself, after the toilet scene: with fog the floor turns white
		Set(TEXT("Light_MainGame"), L == TEXT("Match")); Set(TEXT("Light_Search_Backup"), L == TEXT("Win") || L == TEXT("Lose")); Set(TEXT("Light_Event000"), L == TEXT("Event")); return;
	}
	if (L == TEXT("Light_MainGame_Backup")) L = TEXT("Light_MainGame"); if (L == TEXT("Light_Event000")) bOpening = bOn; if (L == TEXT("Light_Search")) L = TEXT("Light_Search_Backup"); // the game only ever shows the "Backup" lights
	if (L.StartsWith(TEXT("Light"))) Set(L, bOn);
}

/** Phones: every shadowed spotlight draws the room once more each picture (about 26 ms of 130 on an Adreno 618 on foot).
    Only the brightest ones of the lights now shown keep their shadows: 2 at the lowest quality, 4 at the middle, all at the highest. */
void UDGDirector::PhoneShadows(UWorld* World, int32 Q)
{
#if PLATFORM_ANDROID || PLATFORM_IOS
	static TMap<TWeakObjectPtr<ULightComponent>, bool> Was; const int32 Keep = FDGAssets::Low() ? 0 : Q <= 0 ? 1 : Q == 1 ? 3 : 1000;
	TArray<USpotLightComponent*> On;
	for (TObjectIterator<USpotLightComponent> It; It; ++It)
	{
		USpotLightComponent* L = *It; if (!IsValid(L) || L->GetWorld() != World) continue;
		const bool* W = Was.Find(L); const bool bCast = W ? *W : (Was.Add(L, L->CastShadows), L->CastShadows);
		if (bCast && L->IsVisible() && L->GetOwner() && !L->GetOwner()->IsHidden()) On.Add(L); else if (L->CastShadows) L->SetCastShadows(false);
	}
	On.Sort([](const USpotLightComponent& A, const USpotLightComponent& B) { return A.Intensity > B.Intensity; });
	for (int32 I = 0; I < On.Num(); ++I) if (On[I]->CastShadows != (I < Keep)) On[I]->SetCastShadows(I < Keep);
#endif
}

/** Phones: the tablet needed 65 ms a picture at 40 % of the pixels and 130 ms at all of them, so the number of pixels is the strongest lever.
    The room (not the writing) is drawn smaller while the graphics chip is too slow for the chosen pictures a second, down to 80 % of the chosen size (60 % was too coarse on the Redmi), and larger again when there is time.
    Without the chip's own time (some phones do not give it) the length of a picture decides, more carefully. */
#if PLATFORM_ANDROID || PLATFORM_IOS
static float GResMax = -1, GResNow = -1, GResCeil = 1000, GResSlow = 0, GResFast = 0, GResAge = 0, GResBudget = 1000.f / 30;
static void ResApply() { if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))) V->Set(GResNow, ECVF_SetByCode); }
#endif
void UDGDirector::PhoneRes(float Pct, int32 Fps)
{
#if PLATFORM_ANDROID || PLATFORM_IOS
	GResBudget = 1000.f / FMath::Clamp(Fps > 0 ? Fps : 60, 20, 120); if (FMath::IsNearlyEqual(Pct, GResMax)) return;
	GResMax = Pct; GResNow = Pct; GResCeil = 1000; GResSlow = GResFast = 0; ResApply();
#endif
}
void UDGDirector::PhoneResTick(float Dt)
{
#if PLATFORM_ANDROID || PLATFORM_IOS
	if (GResMax <= 0 || Dt <= 0 || Dt > .25f) return; // loading or a stop: says nothing
	{ static double T0 = 0; static int32 N = 0; static float Worst = 0; ++N; Worst = FMath::Max(Worst, Dt); const double Now = FPlatformTime::Seconds(); if (T0 == 0) T0 = Now; // every 10 s: pictures a second, the slowest, the room's size
		if (Now - T0 >= 10) { UE_LOG(LogTemp, Display, TEXT("DG: %.1f pictures a second (slowest %.1f ms), room at %.0f%% of %.0f%%, aim %.1f ms"), N / (Now - T0), Worst * 1000, GResNow, GResMax, GResBudget); T0 = Now; N = 0; Worst = 0; } }
	const float Gpu = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0)), Ms = Gpu > 1 ? Gpu : Dt * 1000; const bool bChip = Gpu > 1;
	GResSlow = Ms > GResBudget * 1.08f ? GResSlow + Dt : 0; GResFast = Ms < GResBudget * (bChip ? .78f : 1.03f) ? GResFast + Dt : 0;
	const float Step = GResMax * .05f, Lo = GResMax * .8f; GResAge += Dt; if (GResAge > 20) { GResAge = 0; GResCeil += Step; } // now and then try larger again
	if (GResSlow > .5f && GResNow > Lo + .01f) { GResCeil = GResNow; GResNow = FMath::Max(Lo, GResNow - (Ms > GResBudget * 1.5f ? 2 : 1) * Step); GResSlow = GResFast = 0; GResAge = 0; ResApply(); }
	else if (GResFast > (bChip ? 1.5f : 5.f) && GResNow < GResMax - .01f && GResNow + Step < GResCeil - .01f) { GResNow = FMath::Min(GResMax, GResNow + Step); GResFast = 0; ResApply(); }
#endif
}

// ---------------------------------------------------------------- camera
void UDGDirector::MoveCam(FVector O, FRotator R, float Sec, bool bLoc, bool bRot) { Off0 = Off; Rot0 = Rot; Off1 = bLoc ? O : Off1; Rot1 = bRot ? R : Rot1; OT = 0; OL = Sec; if (Sec <= 0 || bSkip) { Off = Off1; Rot = Rot1; OL = 0; } }
static const FVector RigAt[] = { FVector(0, 40, 170), FVector(0, 40, 170), FVector(0, 2, 165), FVector(0, 40, 170), FVector(60, -35, 180) } /* CR_FirstPerson_MainGame: Near stands 38 closer and 5 lower than Far, Far_BeforeStart (the cards) is Far looking 15 down. The scripts come on top with their own SetCameraOffset: 20 closer for the cards, 20 closer and 20 lower for the glasses. Distances checked against the video. */; static const float RigPitch[] = { 0, 0, 0, -15, 0 };
void UDGDirector::View(EView V, float Sec) { if (bSkip) Sec = 0; if (V == Rig && RigL <= 0) return; Rig = V; RigP0 = RigP; RigA0 = RigA; RigT = 0; RigL = Sec; if (Sec <= 0) { RigP = RigAt[(int32)V]; RigA = RigPitch[(int32)V]; } }
void UDGDirector::Camera(float Dt)
{
	APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController(); if (!PC) return;
	if (!IsValid(Cam)) { Cam = GetWorld()->SpawnActor<ACameraActor>(RigP, FRotator(0, -90, 0)); Cam->GetCameraComponent()->SetFieldOfView(70); Cam->GetCameraComponent()->bConstrainAspectRatio = false; }
	if (OL > 0) { OT += Dt; const float K = FMath::Clamp(OT / OL, 0.f, 1.f), E = K * K * (3 - 2 * K); Off = FMath::Lerp(Off0, Off1, E); Rot = FMath::Lerp(Rot0, Rot1, E); if (K >= 1) OL = 0; }
	if (RigL > 0) { RigT += Dt; const float K = FMath::Clamp(RigT / RigL, 0.f, 1.f), E = K * K * (3 - 2 * K); RigP = FMath::Lerp(RigP0, RigAt[(int32)Rig], E); RigA = FMath::Lerp(RigA0, RigPitch[(int32)Rig], E); if (K >= 1) RigL = 0; }
	FVector B = RigP; FRotator R(RigA, -90, 0); float F = 70;
	if (Mode == EMode::Search && Walker) { B = Walker->Eye(); R = Walker->Aim(); F = FMath::Clamp(UI()->Get(EDGSet::SearchFOV), 70, 110); }
	if (Fov.V > 0) F = Fov.V;
	const FRotationMatrix M(FRotator(0, R.Yaw, 0)); FVector P = B + M.GetScaledAxis(EAxis::X) * Off.X + M.GetScaledAxis(EAxis::Y) * Off.Y + FVector(0, 0, Off.Z);
	if (ShakeT > 0)
	{
		ShakeT -= Dt; ShakeAt += Dt * ShakeHz; if (ShakeAt >= 1) { ShakeAt = FMath::Frac(ShakeAt); for (int32 I = 0; I < 3; ++I) ShakeN[I] = ShakeN[I + 1]; ShakeN[3] = FMath::FRandRange(-1.f, 1.f); }
		P += M.GetScaledAxis(EAxis::Y) * ShakeAmp * FMath::CubicInterp(ShakeN[1], .45f * (ShakeN[2] - ShakeN[0]), ShakeN[2], .45f * (ShakeN[3] - ShakeN[1]), ShakeAt);
	}
	FRotator Q = R + Rot; const FDGMod& Mod = FDGMod::Get(); if (Mod.bCam) { P = Mod.CamAt; Q = Mod.CamRot; F = 80; }
	if (bScene) { P = SceneAt; Q = SceneRot; F = SceneFov; }
	Cam->SetActorLocationAndRotation(P, Q); UCameraComponent* C = Cam->GetCameraComponent(); C->SetFieldOfView(F);
	FPostProcessSettings& S = C->PostProcessSettings; S.bOverride_VignetteIntensity = Vig.V > 0; S.VignetteIntensity = Vig.V;
	const float RoomDim = UI() && UI()->Board() ? UI()->Board()->Dim : 0; S.bOverride_ColorGain = RoomDim > 0; S.ColorGain = FVector4(1, 1, 1, 1 - .4f * RoomDim); // the room while Femme proposes a rule
	// BP of the focus: Bacchus.Chobi.DofMode 2 blurs only what lies behind the one in focus (sizes worked out as UBCS_ChobiCommand_SetDepthOfField's material does)
	auto Fx = [this](TObjectPtr<UMaterialInstanceDynamic>& X, const TCHAR* N) { if (!X) { X = FDGAssets::Dyn(FDGAssets::Mat(*FString::Printf(TEXT("/Game/DG/Materials/%s.%s"), N, N)), this); LookNow = -1; } return X.Get(); };
	const bool bDof = Fstop.V > 0 && DofK.V > .001f, bRadial = Blur.V > 0;
	if (UMaterialInstanceDynamic* X = Fx(DofFx, TEXT("M_DG_Dof")); X && bDof)
	{
		FVector2D Vp(1920, 1080); if (GEngine && GEngine->GameViewport) GEngine->GameViewport->GetViewportSize(Vp); const float Asp = Vp.Y > 0 ? Vp.X / Vp.Y : 16.f / 9;
		// BCS_GameplayCamerasPlayerCameraManager::UpdateViewTarget: how far the one in focus (always MainGameFam) is in front of the camera, taken anew every picture
		const float Focal = FMath::Max(float((Femme()->Spot() - P) | Q.Vector()), 1.f), Mm = 6.912f / (FMath::Tan(FMath::DegreesToRadians(F / 2)) / Asp), D10 = Focal * 10;
#if DG_PHONE
		X->SetScalarParameterValue(TEXT("SampleCount"), 8); // a phone has no time for 32
#endif
		static const int32 DofN = [] { int32 N = 0; FParse::Value(FCommandLine::Get(), TEXT("DGDofSamples="), N); return N; }(); // test switch: the phone's count on the Mac
		if (DofN > 0) X->SetScalarParameterValue(TEXT("SampleCount"), DofN);
		X->SetScalarParameterValue(TEXT("FocalDistance"), Focal); X->SetScalarParameterValue(TEXT("CocRadius"), Mm * Mm / FMath::Max(Fstop.V, .1f) / (FMath::Max(D10, Mm + 1) - Mm) * .036169f / Asp * 1.5f * DofK.V); // 1.5: the two best of the original's quality steps
	}
	if (UMaterialInstanceDynamic* X = Fx(RadialFx, TEXT("M_DG_Radial")); X && bRadial) X->SetScalarParameterValue(TEXT("Strength"), Blur.V);
	if (PC->GetViewTarget() != Cam) PC->SetViewTarget(Cam);
	PulseTick(Dt);
	// the bar changes its colours with the level
	const int32 Lv = Mod.LookLevel ? Mod.LookLevel : PresLevel ? PresLevel : FMath::Clamp(fam_table_level(), 1, 4); const bool bS = Mode == EMode::Search; const bool bPulse = PulseT >= 0 && Pulsing(); static float FrostWas = 0; const bool bDrunkOn = !Mod.bDrunk ? false : DrunkVig > .002f || DrunkWave > .002f || bDrunk || (!bS && !bOpening) || (bS && !G.search_win), bFrostOn = bS && FrostWas > 0; // both give back the picture unchanged when off (Dark() returns at DarkEnable 0): a phone saves a full-screen pass for each
	const int32 Key = Lv + bS * 10 + bPulse * 100 + bDof * 200 + bRadial * 400 + bDrunkOn * 800 + bFrostOn * 1600;
	if (!DrunkFx) { DrunkFx = FDGAssets::Dyn(FDGAssets::Mat(TEXT("/Game/DG/Materials/M_DG_Drunk.M_DG_Drunk")), this); LookNow = -1; }
	if (DrunkFx)
	{
		// vignette of the match (DA_PPDark_MainGame) and the five drunk levels MI_PostProcess_Drunk_00..04
		static const float Wa[] = { .03f, .08f, .12f, .01f, .12f }, Br[] = { 1, 1.18f / 1.12f, 1.27f / 1.12f, 1.27f / 1.12f, 1.27f / 1.12f } /* our picture is matched to level 0 */, Fu[] = { 0, 0, 0, 1, 1 }, Sp[] = { .1f, .13f, .16f, .2f, .2f };
		// GA_MainGame_UpdateDrunkEffect: whenever the player's alcohol changes, over 60 % is level 2, over 20 % level 1, else 0. Scenes may set another level until then.
		if (bDrunk && (Mode == EMode::Match || Mode == EMode::Search) && G.p_max > 0 && DrunkAt != FIntPoint(G.p_alc, G.p_max)) { DrunkAt = FIntPoint(G.p_alc, G.p_max); const float Pc = float(G.p_alc) / G.p_max; Drunk.Set(Pc > .6f ? 2 : Pc > .2f ? 1 : 0); }
		const float L = FMath::Clamp(Drunk.V, 0.f, 4.f); const int32 I0 = FMath::Min((int32)L, 3); const float A = L - I0; auto Mix = [&](const float* X) { return FMath::Lerp(X[I0], X[I0 + 1], A); };
		// DA_PPDark_MainGame (Noise Add .165) and DA_PPDark_SearchLose (Dark Add .5) put the dark edge on; the drunk level its own wave, brightness and soft corners
		const bool bDim = !bS && !bOpening, bLost = bS && !G.search_win; DrunkVig = FMath::FInterpTo(DrunkVig, bDim || bLost ? 1.f : 0.f, Dt, 6); DrunkWave = FMath::FInterpTo(DrunkWave, bDrunk ? 1.f : 0.f, Dt, 4);
		const float Add = bLost ? .5f : FMath::Clamp(FMath::Max(DarkAdd.V, Lv == 3 && Mode == EMode::Match ? .55f * LookFade : 0.f) /* DA_LevelLook_L3: ScreenDarkAdd */, 0.f, 1.f);
		auto Dk = [this](const TCHAR* N, float V) { DrunkFx->SetScalarParameterValue(N, V); };
		Dk(TEXT("DarkEnable"), DrunkVig); Dk(TEXT("DarkAdd"), Add); Dk(TEXT("NoiseAdd"), bLost ? 0.f : .165f); Dk(TEXT("MaskOpacity"), .5f * DrunkWave); Dk(TEXT("WaveIntensity"), Mix(Wa) * DrunkWave); Dk(TEXT("BrightScale"), FMath::Lerp(1.f, Mix(Br), DrunkWave)); Dk(TEXT("FullScreenAmount"), Mix(Fu) * DrunkWave);
		if (!Mod.bDrunk) { Dk(TEXT("DarkEnable"), 0); Dk(TEXT("WaveIntensity"), 0); Dk(TEXT("MaskOpacity"), 0); Dk(TEXT("NoiseAdd"), 0); Dk(TEXT("BrightScale"), 1); Dk(TEXT("FullScreenAmount"), 0); }
		// another speed must not make the wave jump, so a new level's speed only counts once it is reached
		Dk(TEXT("SpeedX"), -Sp[FMath::RoundToInt(L)]); Dk(TEXT("SpeedY"), -Sp[FMath::RoundToInt(L)]);
	}
	if (!FrostFx) { FrostFx = FDGAssets::Dyn(FDGAssets::Mat(TEXT("/Game/DG/Materials/M_DG_Frost.M_DG_Frost")), this); LookNow = -1; }
	if (FrostFx)
	{
		// the cold restroom: a box turned by 30 degrees, fading over a metre around it (PostProcessVolume_2 of LV_Sandbox_MainGame_Light_Search)
		float A = 0; if (bS && IsValid(Walker)) { const FVector L = FRotator(0, 30, 0).UnrotateVector(Walker->Eye() - FVector(-1359.9, -604.8, -464)), H(140, 200, 220); const FVector Ou(FMath::Max(FMath::Abs(L.X) - H.X, 0.), FMath::Max(FMath::Abs(L.Y) - H.Y, 0.), FMath::Max(FMath::Abs(L.Z) - H.Z, 0.)); A = FMath::Clamp(1 - Ou.Size() / 100, 0., 1.); }
		FrostFx->SetScalarParameterValue(TEXT("Amount"), A); FrostWas = A;
	}
	// BCS_LevelLookSubsystem: another look starts from nothing and comes in over two seconds (FadeInDuration)
	if (Key % 100 != LookWas) { LookWas = Key % 100; LookFade = 0; } LookFade = FMath::Min(LookFade + Dt / 2, 1.f);
	if (Key != LookNow)
	{
		LookNow = Key; UMaterialInterface* Mi = FDGAssets::Mat(*FString::Printf(TEXT("/Game/DG/Materials/MI_DG_Look_L%d%s.MI_DG_Look_L%d%s"), Lv, bS ? TEXT("_Search") : TEXT(""), Lv, bS ? TEXT("_Search") : TEXT("")));
		LookFx = Mi ? FDGAssets::Dyn(Mi, this) : nullptr; if (LookFx) Mi = LookFx;
		for (TActorIterator<APostProcessVolume> It(GetWorld()); It; ++It) if (It->ActorHasTag(TEXT("LevelLook"))) { It->Settings.WeightedBlendables.Array.Reset(); if (DrunkFx && bDrunkOn) It->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1, DrunkFx)); if (DofFx && bDof) It->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1, DofFx)); if (RadialFx && bRadial) It->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1, RadialFx)); if (FrostFx && bFrostOn) It->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1, FrostFx)); if (Mi) It->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1, Mi)); if (NegaFx && bPulse) It->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1, NegaFx)); }
	}
	if (LookFx)
	{
		float V = 0; if (LookFx->Parent && LookFx->Parent->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("Strength")), V)) LookFx->SetScalarParameterValue(TEXT("Strength"), Mod.bLook ? V * LookFade : 0.f);
		// level 4's mosaic is off while the two drink, when one of them goes down, in the status view and when the camera has moved half a metre (DA_LevelLook_L4)
		V = 0; if (LookFx->Parent && LookFx->Parent->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("MosaicOn")), V)) LookFx->SetScalarParameterValue(TEXT("MosaicOn"), bCheer || bStatusView || Off.Size() > 50 ? 0.f : V);
	}
	// SrsTintScale: level 3 takes the bar's objects down to a tenth of their colour, so that only the lamp's pool and the candles bring them out (1 + (scale - 1) * fade)
	if (CelFx.ContainsByPredicate([](const TObjectPtr<UMaterialInstanceDynamic>& M) { return !IsValid(M); })) CelFx.Reset();
	if (!CelFx.Num()) for (TActorIterator<APostProcessVolume> It(GetWorld()); It; ++It) for (FWeightedBlendable& Wb : It->Settings.WeightedBlendables.Array)
		if (UMaterialInterface* Src = Cast<UMaterialInterface>(Wb.Object)) if (Src->GetBaseMaterial() && Src->GetBaseMaterial()->GetName() == TEXT("M_DG_Cel")) { UMaterialInstanceDynamic* D = Cast<UMaterialInstanceDynamic>(Src); if (!D) D = FDGAssets::Dyn(Src, this); Wb.Object = D; CelFx.Add(D); }
	for (UMaterialInstanceDynamic* D : CelFx)
	{
		D->SetScalarParameterValue(TEXT("Gain"), Lv == 3 ? 1 - .9f * LookFade : 1.f); D->SetScalarParameterValue(TEXT("Cel"), Mod.bCel ? 1.f : 0.f);
		// height, height over which it halves, distance: the materials inside the original's four fog levels. The restroom lies 5.5 m below the bar and has its own.
		const bool bBar = FogNow == TEXT("Fog_MainGame"), bEv = FogNow == TEXT("Fog_Event000"), bLow = FogNow == TEXT("Fog_Seach_Lose");
		D->SetScalarParameterValue(TEXT("FogH"), bBar ? 57.652092f : bLow ? -497.f : 40.f); D->SetScalarParameterValue(TEXT("FogHalf"), bBar ? 54.933964f : 35.28101f); D->SetScalarParameterValue(TEXT("FogDist"), bBar ? 830.001465f : 1226.44165f);
		FLinearColor Fo(2.478261f, 2.176559f, 2.381196f, 1); if (bEv) Fo = FLinearColor(1.858696f, 1.632419f, 1.785897f, 1); if (!Mod.bFog || FogNow.IsEmpty()) Fo.A = 0; D->SetVectorParameterValue(TEXT("FogCol"), Fo);
	}
}

void UDGDirector::PulseTick(float Dt)
{
	if (!Pulsing()) return; const float Was = PulseT; PulseT += Dt; if (PulseT < 0) return;
	if (Was < 0) UI()->SE(TEXT("DrinkingReaction"), PulseScale >= 1 ? 1.f : .6f);
	if (!NegaFx) NegaFx = FDGAssets::Dyn(FDGAssets::Mat(TEXT("/Game/DG/Materials/M_DG_Nega.M_DG_Nega")), this); if (!NegaFx) return;
	NegaFx->SetScalarParameterValue(TEXT("Contrast"), .677f); NegaFx->SetVectorParameterValue(TEXT("LightColor"), FLinearColor(.675676f, .620891f, .641435f)); // DA_NegaPulse
	// how far each effect is: in, hold, out, with the original's easings
	auto Track = [T = PulseT](float In, float Hold, float Out, bool bSine) -> float
	{
		auto Sine = [](float X) { return 1 - FMath::Cos(X * PI / 2); };
		if (T < In) return bSine ? Sine(T / In) : 1 - FMath::Pow(1 - T / In, 3); if (T < In + Hold) return 1; const float X = (T - In - Hold) / Out; if (X >= 1) return 0; return bSine ? 1 - Sine(X) : FMath::Square(1 - X);
	};
	NegaFx->SetScalarParameterValue(TEXT("NegaAmount"), Track(.435f, .07f, .835f, true) * PulseScale); NegaFx->SetScalarParameterValue(TEXT("Zoom"), Track(.05f, 0, .5f, false) * .06f); NegaFx->SetScalarParameterValue(TEXT("ColorShift"), Track(.26f, .03f, .4f, false) * .012f);
}

// ---------------------------------------------------------------- Femme
ADGFemme* UDGDirector::Femme()
{
	if (!IsValid(Fem)) { if (TActorIterator<ADGFemme> It(GetWorld()); It) Fem = *It;
		if (!IsValid(Fem)) { UMaterialInterface* M = nullptr; for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It) if (It->ActorHasTag(TEXT("Femme"))) { M = It->GetStaticMeshComponent()->GetMaterial(0); It->Destroy(); break; }
			Fem = GetWorld()->SpawnActorDeferred<ADGFemme>(ADGFemme::StaticClass(), FTransform(FVector(0, -200, 170.1))); if (!M) M = FDGAssets::Mat(TEXT("/Game/DG/Materials/M_DG_Chroma.M_DG_Chroma")); Fem->Plane->SetMaterial(0, M); Fem->FinishSpawning(FTransform(FVector(0, -200, 170.1))); } }
	return Fem;
}
static FJObj FamData() { static FJObj J = FDGData::LoadJson(TEXT("FamAnim.json")); return J; }
/** The animation the original picks for a moment: by level, Femme's intoxication and whether it is a LEVEL 4 round of the 99. */
FString UDGDirector::ChooseFam(const FString& What)
{
	static const TCHAR* Pre = TEXT("Bacchus.Anim.Fam.MainGame."); if (!What.StartsWith(Pre)) return What;
	FString M = What.Mid(FCString::Strlen(Pre)); const TArray<FJVal>* L;
	const FJObj* C; if (!FamData()->TryGetObjectField(TEXT("choose"), C) || !(*C)->TryGetArrayField(M, L)) return FString();
	const int32 Lv = G.level; TArray<const FJObj*> Ok;
	for (const FJVal& V : *L)
	{
		const FJObj* O; V->TryGetObject(O); const int32 OL_ = (int32)Fld(*O, TEXT("level"), 0); if (OL_ && OL_ != Lv) continue; const int32 Ten = (int32)Fld(*O, TEXT("ten"), -1); if (Ten >= 0 && Ten != (G.ch_l4 ? 1 : 0)) continue;
		const TArray<FJVal>* R; if ((*O)->TryGetArrayField(TEXT("alc"), R) && R->Num() == 2) { double X; if ((*R)[0]->TryGetNumber(X) && G.f_alc < X) continue; if ((*R)[1]->TryGetNumber(X) && G.f_alc > X) continue; }
		Ok.Add(O);
	}
	if (!Ok.Num()) for (const FJVal& V : *L) { const FJObj* O; V->TryGetObject(O); Ok.Add(O); }
	if (!Ok.Num()) return FString(); const FJObj* O = Ok[rnd(Ok.Num())]; if (M == TEXT("Idle")) G.f_phase = (uint8)Fld(*O, TEXT("phase"), 0); FString S; (*O)->TryGetStringField(TEXT("anim"), S); return S;
}
FDGCo UDGDirector::PlayFam(FString What, bool bWait, float Max, bool bVo, float Hold)
{
	const int32 Turn = ++FamTurn; const FString A = ChooseFam(What); const FJObj *L, *O; FString Mv, Sc; bool bLoop = false;
	if (!FamData()->TryGetObjectField(TEXT("anims"), L) || !(*L)->TryGetObjectField(A, O)) { UE_LOG(LogTemp, Warning, TEXT("DG: no Femme animation %s (%s)"), *What, *A); co_return; }
	(*O)->TryGetStringField(TEXT("movie"), Mv); (*O)->TryGetBoolField(TEXT("loop"), bLoop); (*O)->TryGetStringField(TEXT("script"), Sc); Mv.RemoveFromStart(TEXT("Fam/"));
	ADGFemme* F = Femme(); F->SetActorHiddenInGame(Mode == EMode::Search && What.EndsWith(TEXT("MainGame.Idle"))); if (bLoop) F->StandbyMovies = { Mv }; F->Play(*Mv, bLoop, Hold);
	{ TArray<double> V[3]; const TCHAR* K[3] = { TEXT("off"), TEXT("slide"), TEXT("near") }; for (int32 I = 0; I < 3; ++I) if (const TArray<FJVal>* J; (*O)->TryGetArrayField(K[I], J)) for (const FJVal& X : *J) V[I].Add(X->AsNumber()); F->SetMove(V[0], V[1], V[2]); }
	Kill(FemTask); { const double T1 = Now; co_await Until([this, F, T1] { return bSkip || !IsValid(F) || !F->Pending() || Now > T1 + 1; }); } if (!IsValid(F) || Turn != FamTurn) co_return; // the first picture is out (the original waits for it even with Wait=false)
	if (!Sc.IsEmpty() && bVo) FemTask = Spawn(Run(Sc), TEXT("fam"));
	if (bWait && !bLoop) { const double T0 = Now; co_await Until([this, F, T0, Max] { return bSkip || !IsValid(F) || F->Finished() || Now > T0 + (Max > 0 ? Max : 30.f) /* MaxWaitSeconds 30 */ || (Speed > 1 && Now > T0 + 1); }); }
}
void UDGDirector::FamIdle() { Spawn(PlayFam(TEXT("Bacchus.Anim.Fam.MainGame.Idle"), false, 0, true), TEXT("idle")); }

// ---------------------------------------------------------------- questions
static TArray<FString> Strs(const FJVal& V) { TArray<FString> R; const TArray<FJVal>* A; if (V && V->TryGetArray(A)) for (const FJVal& X : *A) R.Add(X->AsString()); return R; }
FDGCo UDGDirector::Ask(TArray<FText> L, bool bHands, TArray<FString> Help)
{
	TSharedRef<int32> R = MakeShared<int32>(0); TWeakObjectPtr<UDGScreen> S; bAsking = true;
	if (bHands)
	{
		UDGChoice* C = Cast<UDGChoice>(UI()->Open(TEXT("WB_Choise"), 62)); S = C; C->Set(L[0], L.Num() > 1 ? L[1] : FText()); C->OnPick = [R](bool b) { *R = b ? 2 : 1; };
	}
	else
	{
		UDGScreen* C = UI()->Open(TEXT("WB_ChoiseSimple"), 62); S = C;
		for (int32 I = 0; I < L.Num(); ++I)
		{
			// an option with something to explain has a ? beside it (WaitChoiceWithHelp)
			UDGScreen* B = nullptr;
			if (Help.IsValidIndex(I) && Help[I] == TEXT("BarDrink"))
			{
				FJObj J; FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(FString::Printf(TEXT(R"({"n":"Row_%d","c":"Overlay","p":{},"ch":[{"n":"Opt_%d","c":"WB_ChoiseSimpleButton","p":{}},{"n":"Help_%d","c":"WB_Guide_Button","p":{"HelpKind":7,"RenderTransform":{"Scale":[0.8,0.8]}},"slot":{"Padding":{"Right":-120},"HorizontalAlignment":3,"VerticalAlignment":2}}]})"), I, I, I)), J);
				if (UWidget* Row = J ? C->Add(J, C->W<UPanelWidget>(TEXT("ChoicePanel"))) : nullptr) { B = C->Sub(*FString::Printf(TEXT("Opt_%d"), I)); if (UVerticalBoxSlot* V = Cast<UVerticalBoxSlot>(Row->Slot)) V->SetPadding(FMargin(0, 8)); }
			}
			if (!B) B = C->AddScreen(TEXT("ChoicePanel"), TEXT("WB_ChoiseSimpleButton")); if (!B) continue; B->SetText(TEXT("NavText"), L[I]);
			if (UVerticalBoxSlot* V = Cast<UVerticalBoxSlot>(B->Slot)) V->SetPadding(FMargin(0, 8)); if (UDGButton* X = B->Btn(TEXT("NavButton"))) { X->OnPress = [R, I] { if (!*R) *R = I + 1; }; X->SoundClick = TEXT("ClickButton_Important"); X->SoundFocus = TEXT("FocusButton"); if (!I) C->Focus(X, true); }
		}
	}
	const double T0 = Now; co_await Until([this, R, T0] { if (bAuto && Now > T0 + .4 && !*R) { int32 Pk = 0; *R = FParse::Value(FCommandLine::Get(), TEXT("DGPick="), Pk) ? Pk : 1 + rnd(2); } return *R != 0; });
	Result = *R; if (S.IsValid()) UI()->Close(S.Get()); bAsking = false;
}
FDGCo UDGDirector::AskYesNo(FString Tb, FString K)
{
	TSharedRef<int32> R = MakeShared<int32>(0); UI()->Confirm(Tb, K, [R](bool b) { *R = b ? 1 : 2; });
	const double T0 = Now; co_await Until([this, R, T0] { if (bAuto && Now > T0 + .4 && !*R) { if (UDGConfirm* C = Cast<UDGConfirm>(UI()->Front())) C->Give(true); else *R = 1; } return *R != 0; }); Result = *R;
}

// ---------------------------------------------------------------- commands that take no time
bool UDGDirector::DoNow(const FDGCmd& O, FDGArgsP A)
{
	const FString& C = O.C; UDGUI* U = UI(); const float Q = bSkip ? 0 : 1; // no fades while skipping
	if (SearchDo(O, A)) return true;
	if (C == TEXT("StopBGM")) { U->EventBGMEnd(O.F(0, TEXT("FadeOutTime"), 1)); return true; }
	if (C == TEXT("PlayBGM")) { FString B = O.S(0, TEXT("Sound")); const bool bOnce = B.RemoveFromEnd(TEXT("_Once")); B.RemoveFromStart(TEXT("SC_")); U->EventBGM(B, O.F(1, TEXT("FadeInTime"), 1), O.F(2, TEXT("FadeOutTime"), 1), !bOnce, O.B(3, TEXT("bKeepAfterScriptEnd")) || !A ? 0 : A->Run); return true; }
	if (C == TEXT("SetBGMVolume")) { U->MusicLevel(O.F(0, TEXT("Volume"), 1), O.F(1, TEXT("Duration"), .5f) * Q, A ? A->Run : 0); return true; }
	if (C == TEXT("PlaySE")) { PlaySE(O.S(0, TEXT("Sound")), O.F(1, TEXT("Volume"), 1), O.S(2, TEXT("Name")), O.B(3, TEXT("Loop")), O.F(4, TEXT("FadeInTime"), 0)); return true; }
	if (C == TEXT("StopSE")) { TObjectPtr<UAudioComponent> S; if (Sounds.RemoveAndCopyValue(O.S(0, TEXT("Name")), S) && IsValid(S)) S->FadeOut(FMath::Max(.02f, O.F(1, TEXT("FadeOutTime"), .5f)), 0); return true; }
	if (C == TEXT("SetVoiceEffect")) { bVoiceFx = true; return true; } if (C == TEXT("ClearVoiceEffect")) { bVoiceFx = false; return true; }
	if (C == TEXT("StartComic") || C == TEXT("StartComicNoSkip")) { const bool bNew = !Comic; ComicOpen(C == TEXT("StartComic")); if (bNew && Comic && !bSkip) { Comic->Play(TEXT("FadeIn")); if (UDGScreen* Fr = Comic->Sub(TEXT("WB_Common_Frame"))) Fr->Play(TEXT("FadeIn")); } return true; }
	if (C == TEXT("EndComic")) { ComicEnd(); return true; }
	if (C == TEXT("MoveComicImage")) { const FVector2D P = O.V2(0, TEXT("Offset"), FVector2D(ComicX.B, ComicY.B)); const float S = O.F(1, TEXT("Scale"), 1), D = O.F(2, TEXT("Duration"), 0) * Q; ComicX.To(P.X, D); ComicY.To(P.Y, D); ComicS.To(S, D); return true; }
	if (C == TEXT("SetComicDialoguePosition"))
	{
		if (Comic) if (UDGDialogue* D = Line()) if (UCanvasPanelSlot* S = Cast<UCanvasPanelSlot>(D->Slot)) { const bool bR = O.B(1, TEXT("Reset")); const FVector2D P = O.V2(0, TEXT("Position"), FVector2D(50, 17)); S->SetAnchors(FAnchors(bR ? .5f : P.X / 100, bR ? 0 : P.Y / 100)); S->SetPosition(FVector2D(0, bR ? 250 : 0)); S->SetAlignment(FVector2D(.5, bR ? 1 : .5)); }
		return true;
	}
	if (C == TEXT("SetCameraOffset")) { MoveCam(O.V(0, TEXT("Location")), O.R(1, TEXT("Rotation")), O.F(4, TEXT("Duration"), 0), O.B(2, TEXT("OverrideLocation"), true), O.B(3, TEXT("OverrideRotation"), true)); return true; }
	if (C == TEXT("ResetCameraOffset") || C == TEXT("ReleaseWinCamera")) { MoveCam(FVector::ZeroVector, FRotator::ZeroRotator, O.F(0, TEXT("Duration"), C == TEXT("ReleaseWinCamera") ? .3f : 0)); return true; }
	if (C == TEXT("SetCameraFOV")) { Fov.Set(O.F(0, TEXT("FOV"), 0)); return true; }
	if (C == TEXT("CameraShake")) { const FString R = O.S(0, TEXT("Rig")); const bool bSlow = R.Contains(TEXT("Slow")); Shake(O.F(1, TEXT("Duration"), .5f), bSlow ? 1 : 10, bSlow ? 1 : 10); return true; }
	if (C == TEXT("SetVignette")) { Vig.To(O.F(0, TEXT("Intensity"), .4f), O.F(1, TEXT("Duration"), .5f) * Q); return true; }
	if (C == TEXT("ResetVignette")) { Vig.To(0, O.F(0, TEXT("Duration"), .5f) * Q); return true; }
	if (C == TEXT("SetDepthOfField")) { const float F = O.F(1, TEXT("Fstop"), 1.4f), Dd = O.F(2, TEXT("Duration"), .5f) * Q; if (Fstop.V <= 0 || DofK.V <= .001f) { Fstop.Set(F); DofK.Set(0); } else Fstop.To(F, Dd); DofK.To(1, Dd); return true; } // eases in over Duration (.5)
	if (C == TEXT("ResetDepthOfField")) { DofK.To(0, O.F(0, TEXT("Duration"), .5f) * Q); return true; } // the blur eases away over Duration (.5)
	if (C == TEXT("RadialBlur")) { const float In = O.F(4, TEXT("In"), .05f); BlurOut = FMath::Max(O.F(5, TEXT("Duration"), .4f), .01f); Blur.Set(0); Blur.To(O.F(0, TEXT("Strength"), .8f), In); return true; } // rises in In, then fades over Duration
	if (C == TEXT("SetScreenDark")) { DarkAdd.To(FMath::Max(O.F(0, TEXT("DarkAdd"), .35f), 0.f), O.F(1, TEXT("Duration"), .5f) * Q); return true; } // it weakens the darkness at the edges: 1 all but removes it
	if (C == TEXT("ResetScreenDark")) { DarkAdd.To(0, O.F(0, TEXT("Duration"), .5f) * Q); return true; }
	if (C == TEXT("EnableDrunkEffect")) { bDrunk = O.B(0, TEXT("Enable"), true); if (bDrunk && Drunk.V <= 0) Drunk.Set(1); return true; }
	if (C == TEXT("SetDrunkEffectLevel")) { Drunk.Set(O.F(0, TEXT("Level"), 0)); return true; }
	if (C == TEXT("PlayPlayerAnim"))
	{
		if (!Hands) Hands = Overlay(TEXT("WB_PlayerAnimation"), 8); FString An = O.S(0, TEXT("Anim")); An.RemoveFromStart(TEXT("T2DArray_")); const bool bRemove = O.B(3, TEXT("AutoRemove"), true);
		if (UDGHandAnim* H = Cast<UDGHandAnim>(Hands.Get())) { H->Change(An, O.B(1, TEXT("Loop")), [this, bRemove] { if (bRemove) UI()->After(.01f, [this] { Drop(Hands); }); }); H->Rate = O.F(2, TEXT("MaxFrame"), 99) <= 1 ? 0 : 1; } return true;
	}
	if (C == TEXT("HidePlayerAnim")) { Drop(Hands); return true; }
	if (C == TEXT("StartMainGame") || C == TEXT("RestartMainGame"))
	{
		if (O.B(0, TEXT("EventScene"))) { SearchClear(); Mode = EMode::Event; Layer(TEXT("Match"), true); View(EView::Normal, 0); MoveCam(FVector::ZeroVector, FRotator::ZeroRotator, 0); Femme()->SetActorHiddenInGame(false); FamIdle(); U->Board()->SetActorHiddenInGame(false); }
		else Next = ENext::Match; return true;
	}
	if (C == TEXT("ShowSubLevel") || C == TEXT("HideSubLevel")) { Layer(O.S(0, TEXT("Level")), C[0] == 'S'); return true; }
	if (C == TEXT("AchieveEnding")) { const int32 N = O.F(0, TEXT("ID")); G.endings |= 1 << N; G.endings_run |= 1 << N; U->Progress->Endings.AddUnique(N); if (N >= 10 && !U->Progress->bChallengeUnlocked) U->Progress->bChallengeUnlocked = true; Sync(); U->Save(); return true; }
	if (C == TEXT("RetryFromLastBattleOnRetry")) { RetryFrom = 1; return true; } if (C == TEXT("RetryFromSearchOnRetry")) { RetryFrom = 2; return true; } if (C == TEXT("RetryFromPreviousSearchOnRetry")) { RetryFrom = 3; return true; }
	if (C == TEXT("SetFamInRoom")) { G.fam_in_room = O.B(0, TEXT("InRoom"), true); return true; } if (C == TEXT("SetPlayerInFamRoom")) { G.in_room = O.B(0, TEXT("InRoom"), true); return true; }
	if (C == TEXT("ClearFamRoomMorningTalk")) { G.morning_talk = false; return true; } if (C == TEXT("ApproveLevelAdvance")) { G.level_approved = true; return true; } if (C == TEXT("SetFamRoomDocumentsRead")) { G.docs_read = true; return true; }
	if (C == TEXT("AddCoin")) { add_coins(O.F(0, TEXT("Amount"), 0)); if (Hud0) if (UDGCoin* W = Hud0->W<UDGCoin>(TEXT("WB_Coin"))) W->Set(G.coins, true); U->SE(TEXT("GainCoins")); return true; }
	if (C == TEXT("AddCoinBattleWin")) { if (Hud0) { DGCoinPanel(Hud0, true); if (UDGCoin* W = Hud0->W<UDGCoin>(TEXT("WB_Coin"))) W->Set(G.coins, true); } if (WinCoins > 0) U->SE(TEXT("GainCoins")); return true; }
	if (C == TEXT("HideCoin")) { if (Hud0) DGCoinPanel(Hud0, false); return true; }
	if (C == TEXT("ApplyBattleStartBonus")) return true; // done by round_start
	if (C == TEXT("AdvanceChallengeRounds")) { challenge_skip(O.F(0, TEXT("Count"), 5)); Sync(); return true; }
	if (C.EndsWith(TEXT("BoardDrinkPreview"))) { U->Board()->Preview(C[0] == 'P' ? 0 : C[0] == 'S' ? 1 : -1); return true; }
	if (C == TEXT("ShowBoard") || C == TEXT("HideBoard")) { bBoard = C[0] == 'S'; U->Board()->Slide(bBoard, O.F(0, TEXT("SpeedRate"), 1)); return true; }
	if (C == TEXT("RemoveAllGlasses") || C == TEXT("BreakAllGlasses")) { if (C[0] == 'B') { for (auto& S : Glass) if (IsValid(S)) { /* as the Breakthrough card breaks a glass in a match: the hammer over it, the glass fading */ ADGSprite* X = ADGSprite::Make(GetWorld(), S->GetActorLocation() + FVector(0, 3, 30), 30); X->Anim(TEXT("PF_TRICKEFFECT_HAMMER_A"), 90, false, true); S->Fade(0, .15f, true); S = nullptr; } } GlassesClear(); return true; }
	if (C == TEXT("AddGlass"))
	{
		const int32 T = FMath::Clamp((int32)O.F(0, TEXT("DrinkID"), 10) / 10 - 1, 0, D_COUNT - 1); const int32 N = FreeGlass.Add(T); GlassesClear(); /* the drink multiplier of a rule stays: these glasses show the plain strength */
		const float X0[3][3] = { {0,0,0},{-18,18,0},{-27.5f,0,27.5f} }; const int32 K = FMath::Min(FreeGlass.Num(), 3);
		Glass.SetNum(3); GlassNo.SetNum(3); Ring.SetNum(3); for (int32 I = 0; I < 3; ++I) { G.glass[I] = glass_t{ (int16_t)(I < K ? FreeGlass[I] : 0), drinks[I < K ? FreeGlass[I] : 0].abv, false, I >= K, WHO_NONE, WHO_NONE }; GlassAt[I] = FVector(X0[K - 1][I], -142, 120.5); if (I < K) { Glass[I] = ADGSprite::Make(GetWorld(), GlassAt[I] + FVector(0, 0, 10.7), 20); if (I == N) { /* the glass just added comes in as in a match (GlassesMake): PF_GLASS_A_TYPEA_START, then the loop */ TWeakObjectPtr<ADGSprite> Sw = Glass[I]; Glass[I]->Anim(TEXT("PF_GLASS_A_TYPEA_START"), 30.f, false, false, [Sw] { if (Sw.IsValid()) Sw->Anim(TEXT("PF_GLASS_A_TYPEA_LOOP"), 30.f, true); }); } else Glass[I]->Anim(TEXT("PF_GLASS_A_TYPEA_LOOP"), 30.f, true); GlassLook(I); } }
		U->SE(TEXT("PutGlass"));
		return true;
	}
	if (C == TEXT("SetGlassLabel")) { Labels.Add(O.T(1, TEXT("Text"))); for (int32 I = 0; I < Labels.Num(); ++I) GlassLook(I); return true; } if (C == TEXT("ArrangeGlassesSymmetric")) return true;
	if (C == TEXT("ShowSelectGlassGuide") || C == TEXT("HideSelectGlassGuide")) { if (Hud0) { if (C[0] == 'S') Hud0->Show(TEXT("SelectGlassGuide"), true, ESlateVisibility::HitTestInvisible); if (UDGScreen* S = Hud0->Sub(TEXT("SelectGlassGuide"))) S->Play(C[0] == 'S' ? TEXT("In") : TEXT("Out")); } return true; }
	if (C == TEXT("PlayFamTrickCutIn"))
	{
		static const TMap<FString, FString> M = { {TEXT("Bottle"),TEXT("BOTTLE")},{TEXT("Rule"),TEXT("RULE")},{TEXT("Card"),TEXT("CARD")},{TEXT("BottleBottle"),TEXT("BOTTLE_BOTTLE")},{TEXT("BottleRule"),TEXT("BOTTLE_RULE")},{TEXT("BottleCard"),TEXT("BOTTLE_CARD")},{TEXT("RuleRule"),TEXT("RULE_RULE")},{TEXT("RuleCard"),TEXT("RULE_CARD")},{TEXT("CardCard"),TEXT("CARD_CARD")} };
		// BCS_ChobiCommand_PlayFamTrickCutIn: a flat flipbook over the screen, BCS_FamTrickCutInDataAsset.Height 100 (% of the screen height),
		// played once; the art fills only the middle of its 1280x720 frames
		const FString K = M.FindRef(CutIn()); if (K.IsEmpty()) return true; const TArray<TPair<FString, float>>& Fq = ADGSprite::Seq(TEXT("PF_FAM_TRICK_TYPE_") + K); if (!Fq.Num()) return true;
		TObjectPtr<UDGScreen>& Sc = Extra.FindOrAdd(TEXT("CutIn")); Drop(Sc); Sc = Overlay(TEXT("DG_Movie"), 58); UImage* I = Sc->W<UImage>(TEXT("Image")); UCanvasPanelSlot* Sl = I ? Cast<UCanvasPanelSlot>(I->Slot) : nullptr; if (!Sl) { Drop(Sc); return true; }
		UTexture2D* F0 = Cast<UTexture2D>(FDGData::Asset(Fq[0].Key)); const float Hc = 1080, Wc = F0 ? Hc * F0->GetSizeX() / FMath::Max(1, F0->GetSizeY()) : 1920;
		{ FSlateBrush B; B.SetResourceObject(F0); B.DrawAs = ESlateBrushDrawType::Image; B.ImageSize = FVector2f(Wc, Hc); I->SetBrush(B); } Sl->SetAnchors(FAnchors(.5f, .5f)); Sl->SetAlignment(FVector2D(.5, .5)); Sl->SetOffsets(FMargin(0, 0, Wc, Hc)); Sc->SetVisibility(ESlateVisibility::HitTestInvisible);
		Spawn([](UDGDirector* D, TArray<TPair<FString, float>> L, TWeakObjectPtr<UDGScreen> W1, TWeakObjectPtr<UImage> W2) -> FDGCo
		{
			float Tm = 0; for (int32 X = 0; X < L.Num() && W1.IsValid(); ++X) { if (W2.IsValid()) { FSlateBrush B = W2->GetBrush(); B.SetResourceObject(FDGData::Asset(L[X].Key)); W2->SetBrush(B); } const float E = L[X].Value - Tm; Tm = L[X].Value; co_await D->Wait(FMath::Max(.02f, E)); }
			if (W1.IsValid()) { TObjectPtr<UDGScreen> P = W1.Get(); D->Drop(P); }
		}(this, Fq, Sc, I), TEXT("cutinflip"));
		return true;
	}
	if (C == TEXT("ShowComicImageOverlay"))
	{
		UTexture2D* T = Cast<UTexture2D>(DGFindTexture(O.S(0, TEXT("Image")))); if (!Comic || !T) return true; UImage* I = Comic->W<UImage>(TEXT("OverlayImage")); UCanvasPanelSlot* Sl = I ? Cast<UCanvasPanelSlot>(I->Slot) : nullptr; if (!Sl) return true;
		const FVector2D P = O.V2(1, TEXT("Center"), FVector2D(50, 50)); float H = O.F(2, TEXT("Height"), 0) * 10.8f, W = H * T->GetSizeX() / FMath::Max(1, T->GetSizeY()); if (H <= 0) { W = 1920; H = W * T->GetSizeY() / FMath::Max(1, T->GetSizeX()); }
		FSlateBrush B; B.SetResourceObject(T); B.DrawAs = ESlateBrushDrawType::Image; B.ImageSize = FVector2f(W, H); I->SetBrush(B); Sl->SetAnchors(FAnchors(P.X / 100, P.Y / 100)); Sl->SetOffsets(FMargin(0, 0, W, H)); I->SetRenderTransformAngle(O.F(3, TEXT("Angle"), 0));
		Comic->Show(TEXT("Image"), false); Comic->Show(TEXT("ImageFull"), false); Comic->Show(TEXT("OverlayImage"), true, ESlateVisibility::HitTestInvisible); return true;
	}
	if (C == TEXT("ShowGlowImage") || C == TEXT("ShowScreenImage") || C == TEXT("ShowComicFlipbook") || C == TEXT("ShowComicImageOverlay") || C == TEXT("PlayFullscreenFlipbook"))
	{
		const bool bFlip = C.Contains(TEXT("Flipbook")); const FString K = C == TEXT("ShowGlowImage") ? TEXT("Glow") + O.S(0, TEXT("Image")) : C == TEXT("ShowScreenImage") ? TEXT("Screen") : bFlip ? TEXT("Flip") : TEXT("Obi");
		TObjectPtr<UDGScreen>& S = Extra.FindOrAdd(K); Drop(S); S = Overlay(TEXT("DG_Movie"), C == TEXT("ShowComicImageOverlay") ? 41 : C == TEXT("ShowScreenImage") ? 56 : C == TEXT("ShowGlowImage") ? 79 : C == TEXT("PlayFullscreenFlipbook") ? 58 : 42); UImage* I = S->W<UImage>(TEXT("Image")); UCanvasPanelSlot* Sl = Cast<UCanvasPanelSlot>(I->Slot);
		const bool bObi = C == TEXT("ShowComicImageOverlay"); UTexture2D* T = nullptr; if (bFlip) { TArray<TPair<FString, float>> Q0 = ADGSprite::Seq(O.S(0, TEXT("Image"))); if (Q0.Num()) T = Cast<UTexture2D>(FDGData::Asset(Q0[0].Key)); TWeakObjectPtr<UDGScreen> Ws = S; TWeakObjectPtr<UImage> Wi = I; Spawn([](UDGDirector* D, TArray<TPair<FString, float>> L, TWeakObjectPtr<UDGScreen> W1, TWeakObjectPtr<UImage> W2) -> FDGCo { float T0 = 0; for (int32 X = 0; L.Num() && W1.IsValid() && W1->IsInViewport(); X = (X + 1) % L.Num()) { if (!X) T0 = 0; if (W2.IsValid()) { FSlateBrush B = W2->GetBrush(); B.SetResourceObject(FDGData::Asset(L[X].Key)); W2->SetBrush(B); } const float E = L[X].Value - T0; T0 = L[X].Value; co_await D->Wait(FMath::Max(.02f, E)); } }(this, Q0, Ws, Wi), TEXT("flip")); }
		else T = Cast<UTexture2D>(DGFindTexture(O.S(0, TEXT("Image"))));
		if (T) { FSlateBrush B; B.SetResourceObject(T); B.DrawAs = ESlateBrushDrawType::Image; const FVector2D P = O.V2(bFlip ? 2 : 1, bFlip ? TEXT("Center") : TEXT("Position"), FVector2D(50, 50)); const float H = O.F(bFlip ? 3 : 2, TEXT("Height"), bObi ? 30 : 100) * 10.8f; const float W = bObi ? 1920 : H * T->GetSizeX() / FMath::Max(1, T->GetSizeY()); B.ImageSize = FVector2f(W, H); I->SetBrush(B); Sl->SetAnchors(FAnchors(P.X / 100, P.Y / 100)); Sl->SetAlignment(FVector2D(.5, .5)); Sl->SetOffsets(FMargin(0, 0, W, H)); I->SetRenderTransformAngle(O.F(bFlip ? 4 : 3, TEXT("Angle"), 0)); I->SetRenderOpacity(O.F(-1, TEXT("Opacity"), 1)); }
		if (C == TEXT("ShowGlowImage") && T) GlowOn(S, I, FVector2D(Sl->GetOffsets().Right, Sl->GetOffsets().Bottom), O.F(-1, TEXT("PulseSeconds"), 1.2f));
		SoftShow(S, C == TEXT("PlayFullscreenFlipbook") ? FlipOut = O.F(-1, TEXT("FadeOut"), 0), O.F(-1, TEXT("FadeIn"), 0) : O.F(-1, TEXT("FadeSeconds"), C == TEXT("ShowGlowImage") ? .5f : .3f));
		return true;
	}
	if (C == TEXT("HideGlowImages") || C == TEXT("HideScreenImage") || C == TEXT("StopFullscreenFlipbook")) { for (auto It = Extra.CreateIterator(); It; ++It) if (It.Key().StartsWith(C == TEXT("HideGlowImages") ? TEXT("Glow") : C == TEXT("HideScreenImage") ? TEXT("Screen") : TEXT("Flip"))) { float Sec = C[0] == 'S' ? O.F(0, TEXT("FadeOut"), -1) : O.F(0, TEXT("FadeSeconds"), C == TEXT("HideGlowImages") ? .3f : .2f); if (Sec < 0) Sec = FlipOut; /* its own */ SoftHide(It.Value(), Sec); It.RemoveCurrent(); } return true; }
	if (C == TEXT("ShowComicChromaKey"))
	{
		if (!Comic) return true; Comic->Show(TEXT("KeyLayer"), true); Comic->Show(TEXT("KeyCardImage"), false);
		if (O.S(1, TEXT("Backdrop")) == TEXT("Image")) { ComicImage(O.S(2, TEXT("BackdropImage")), true); if (!ComicMovie.IsEmpty()) Comic->Movie(TEXT("KeyMovieImage"), ComicMovie, false, true, [this] { bComicFilmDone = true; }); } else { Comic->Show(TEXT("Image"), false); Comic->Show(TEXT("ImageFull"), false); Comic->Show(TEXT("KeyMovieImage"), false); } return true;
	}
	if (C == TEXT("StopMovie") || C == TEXT("PauseMovie")) { if (Comic && C[0] == 'S') { Comic->StopMovies(); } return true; }
	if (C == TEXT("HideFullscreenMovie")) { Drop(Film); bFilmDone = true; return true; }
	if (C == TEXT("ShowMainGameHud")) { Hud(true); return true; } if (C == TEXT("EndMainGame")) { GlassesClear(); TrayHide(); return true; }
	if (C == TEXT("MarkTipAcquired")) { const FString T = O.S(0, TEXT("ID")); if (T == TEXT("LustSoul")) G.tip_lust = true; U->Progress->Tips.AddUnique(T); if (T.StartsWith(TEXT("PaintingMemo"))) U->Progress->Tips.AddUnique(TEXT("SYS_DIALOGUE_FEMMEART_") + T.Right(2)); /* the list of notes goes by the text */ SaveRun(); return true; }
	if (C == TEXT("LockInput")) { if (O.F(0, TEXT("Seconds"), 0) <= 0) return true; /* none without seconds */ U->LockInput(true); U->After(O.F(0, TEXT("Seconds"), 0) / Speed, [U] { U->LockInput(false); }); return true; }
	if (C == TEXT("ShowOverkillBonus")) { if (Hud0) { TObjectPtr<UDGScreen>& S = Extra.FindOrAdd(TEXT("Over")); Drop(S); S = Overlay(TEXT("WB_OverkillBonus"), 30); S->SetText(TEXT("BonusText"), O.T(0, TEXT("Text"))); S->Play(TEXT("In")); } return true; }
	if (C == TEXT("HideOverkillBonus")) { if (TObjectPtr<UDGScreen>* S = Extra.Find(TEXT("Over"))) { TWeakObjectPtr<UDGScreen> W = *S; Extra.Remove(TEXT("Over")); if (W.IsValid()) W->Play(TEXT("Out"), [this, W] { UI()->After(.01f, [this, W] { if (W.IsValid()) { TObjectPtr<UDGScreen> P = W.Get(); Drop(P); } }); }); } return true; }
	if (C == TEXT("SpawnActor"))
	{
		const FString K = O.S(0, TEXT("ActorClass")), N = O.S(3, TEXT("Name")); FString T;
		if (K == TEXT("BP_EVE110_Key_Gold")) T = TEXT("T_KEY_I_01_GoldKey"); else if (K == TEXT("BP_EVE110_Key_Silver")) T = TEXT("T_KEY_I_00_SilverKey"); else if (K == TEXT("BP_EVE_GoddessFragment")) T = TEXT("T_KEY_I_02_GoddessKey");
		if (K == TEXT("BP_Event000_FamWave")) { Femme()->SetActorHiddenInGame(true); Spawn(WaveArm(O.V(1, TEXT("Location")))); }
		else if (!T.IsEmpty()) { const int32 Kb = T.Contains(TEXT("Gold")) ? K_GOLD : T.Contains(TEXT("Silver")) ? K_SILVER : K_FRAGMENT; ADGSprite* S = ADGSprite::Make(GetWorld(), KeyAt(Kb, O.V(1, TEXT("Location")), 1), 25); S->Opacity = 0; S->Picture(Cast<UTexture2D>(DGFindTexture(T)), 54); S->Tilt = Kb == K_FRAGMENT ? 18 : -18; S->SetActorRotation(FRotator(S->Tilt, 0, 0)); Props.Add(N, S); } return true; // @WaitPickKeyItems lets it fall into the picture
	}
	if (C == TEXT("SetActorTexture")) { if (TObjectPtr<ADGSprite>* S = Props.Find(O.S(0, TEXT("Name")))) if (IsValid(*S)) (*S)->Picture(Cast<UTexture2D>(DGFindTexture(O.S(1, TEXT("Texture")))), 54); return true; }
	if (C == TEXT("VanishActor") || C == TEXT("DestroyActor")) { TObjectPtr<ADGSprite> S; if (Props.RemoveAndCopyValue(O.S(0, TEXT("Name")), S) && IsValid(S)) S->Fade(0, .3f, true); const FString Se = O.S(-1, TEXT("SE")); if (!Se.IsEmpty()) PlaySE(Se); return true; }
	if (C == TEXT("SpawnEffect")) { if (ADGFirefly* F = GetWorld()->SpawnActor<ADGFirefly>(O.V(1, TEXT("Location")), FRotator::ZeroRotator)) F->Tags.Add(FName(*O.S(3, TEXT("Name")))); return true; } // the scenes only use NS_Firefly_Fam
	if (C.StartsWith(TEXT("StopEffect"))) { const FName K(*O.S(0, TEXT("Name"))); for (TActorIterator<ADGFirefly> It(GetWorld()); It; ++It) if (It->ActorHasTag(K)) { if (C == TEXT("StopEffectImmediate")) It->Destroy(); else It->Stop(); } return true; }
	if (C == TEXT("HideFrame")) { return true; }
	if (C == TEXT("TiltBoard")) { U->Board()->Tilt(!O.B(0, TEXT("Reset"))); return true; }
	if (C == TEXT("BoardFaceToCamera") || C == TEXT("BoardEndFaceToCamera"))
	{ const bool bFlat = C == TEXT("BoardEndFaceToCamera") || O.B(0, TEXT("Reset")); U->Board()->Turn(!bFlat); return true; }
	if (C == TEXT("SetPresentationLevel")) { PresLevel = FMath::Clamp((int32)O.F(0, TEXT("Level"), 0), 0, 4); return true; }
	if (C.StartsWith(TEXT("Preload")) || C == TEXT("Log") || C == TEXT("Achievement") || C.EndsWith(TEXT("BoardDrinkPreview")) || C.EndsWith(TEXT("DisplayHidden")) || C == TEXT("SetChallengeBGMLevel")) return true;
	if (C == TEXT("ShowNoise")) { NoiseT = 0; NoiseDraw(); TObjectPtr<UDGScreen>& S = Extra.FindOrAdd(TEXT("Noise")); Drop(S); S = Overlay(TEXT("DG_Movie"), 81); /* one widget in the original: glow, white, static */ if (UImage* I = S->W<UImage>(TEXT("Image"))) { FSlateBrush B; B.SetResourceObject(NoiseTex); B.DrawAs = ESlateBrushDrawType::Image; B.ImageSize = FVector2f(320, 180); I->SetBrush(B); I->SetColorAndOpacity(FLinearColor::White); } SoftShow(S, O.F(0, TEXT("FadeSeconds"), .1f)); return true; }
	if (C == TEXT("HideNoise")) { if (TObjectPtr<UDGScreen>* S = Extra.Find(TEXT("Noise"))) { SoftHide(*S, O.F(0, TEXT("FadeSeconds"), .1f)); Extra.Remove(TEXT("Noise")); } return true; }
	return false;
}

// ---------------------------------------------------------------- commands that wait
FDGCo UDGDirector::Do(TSharedRef<FDGCmd> O, FDGArgsP A)
{
	const FString C = O->C; UDGUI* U = UI(); const bool bW = O->B(-1, TEXT("Wait"), true);
	if (C == TEXT("Wait")) co_await ScriptWait(O->F(0, TEXT("Seconds"), 1));
	else if (C == TEXT("WaitScriptTime")) { const double E = A->Start + O->F(0, TEXT("Seconds")); co_await Until([this, E] { return bSkip || Now >= E; }); }
	else if (C == TEXT("RunScript")) { if (SoulSkip) SoulSkipEnd(); FDGArgsP B = MakeShared<FDGArgs>(); B->V = A->V; B->Run = A->Run; B->bInner = true; co_await Run(O->S(0, TEXT("Script")), B); }
	else if (C == TEXT("Dialogue") || C == TEXT("DialogueNoVoice") || C == TEXT("VoiceSyncDialogue"))
	{
		FString K; const FText T = O->T(0, TEXT("Text"), &K); if (C != TEXT("Dialogue")) K.Reset(); const FString V = O->S(-1, TEXT("Voice")); if (!V.IsEmpty()) K = V;
		if (C == TEXT("VoiceSyncDialogue")) { if (UDGDialogue* D = Line()) if (!bSkip) { D->Say(T, 30); if (O->F(-1, TEXT("TextSpeed"), 1) <= 0) D->Complete(); else D->bStandard = true; } } // the script itself times it
		else co_await Say(T, K, O->B(-1, TEXT("Auto")), O->F(-1, TEXT("WaitTimeAfterFinishTextAnimation"), 0), O->F(-1, TEXT("MaxWaitSeconds"), 0));
	}
	else if (C == TEXT("ShowDeathCall"))
	{
		TObjectPtr<UDGScreen>& S = Extra.FindOrAdd(TEXT("Death")); Drop(S); S = Overlay(TEXT("WB_MessageBlackBelt"), 57); S->SetText(TEXT("TextBlock_38"), O->T(0, TEXT("Text")));
		if (UImage* I = S->W<UImage>(TEXT("Image_23"))) { FSlateBrush B; B.DrawAs = ESlateBrushDrawType::Image; B.TintColor = FLinearColor::Black; I->SetBrush(B); if (UOverlaySlot* Sl = Cast<UOverlaySlot>(I->Slot)) { Sl->SetHorizontalAlignment(HAlign_Fill); Sl->SetVerticalAlignment(VAlign_Fill); } } // Background; the only one there is goes without the band
		if (UTextBlock* B = S->W<UTextBlock>(TEXT("TextBlock_38"))) { FSlateFontInfo Fn(FDGData::Font(TEXT("Font_Heading")), 57 /* 7 % of the height */, TEXT("Main")); Fn.LetterSpacing = 150; B->SetFont(Fn); B->SetColorAndOpacity(FLinearColor(1, 0, 0)); B->SetRenderOpacity(0); DeathText = B; DeathT = 0; }
		PlaySE(O->S(2, TEXT("Sound"))); if (bW) co_await ScriptWait(2.5f);
	}
	else if (C == TEXT("HideDeathCall")) { const float D = O->F(0, TEXT("FadeSeconds"), 1); if (TObjectPtr<UDGScreen>* S = Extra.Find(TEXT("Death"))) { SoftHide(*S, D); Extra.Remove(TEXT("Death")); } if (bW) co_await ScriptWait(D); }
	else if (C == TEXT("WaitNext")) { if (!bSkip) { bNext = false; bWantNext = true; const double T0 = Now; co_await Until([this, T0] { return bSkip || bNext || (bAuto && Now > T0 + .3); }); bWantNext = false; } }
	else if (C == TEXT("FadeIn")) { const float D = bSkip ? 0 : O->F(0, TEXT("Duration"), 1.f); Fade.To(0, D); if (bW) co_await ScriptWait(D); }
	else if (C == TEXT("FadeOut")) { const float D = bSkip ? 0 : O->F(0, TEXT("Duration"), 1.f); Fade.C = FLinearColor::Black; Fade.To(1, D); if (bW) co_await ScriptWait(D); }
	else if (C == TEXT("WhiteOut"))
	{
		const float D = bSkip ? 0 : O->F(0, TEXT("Duration"), .3f); FLinearColor K = FLinearColor::White; const FJObj* Ob; if (FJVal V = O->Get(1, TEXT("Color"))) if (V->TryGetObject(Ob)) K = FLinearColor(Fld(*Ob, TEXT("R")) / 255, Fld(*Ob, TEXT("G")) / 255, Fld(*Ob, TEXT("B")) / 255); White.C = K; White.To(1, D); if (bW) co_await ScriptWait(D);
	}
	else if (C == TEXT("HideWhiteOut")) { const float D = bSkip ? 0 : O->F(0, TEXT("Duration"), .5f); White.To(0, D); if (bW) co_await ScriptWait(D); }
	else if (C == TEXT("WaitCameraFade")) co_await Until([this] { return bSkip || !Fade.Busy(); });
	else if (C == TEXT("ComicBlackOut")) { const float D = bSkip ? 0 : O->F(0, TEXT("Duration"), .5f); ComicShow.To(0, D); if (bW) co_await ScriptWait(D); }
	else if (C == TEXT("HideComicBlackOut")) { const float D = bSkip ? 0 : O->F(0, TEXT("Duration"), .5f); ComicShow.To(1, D); if (O->B(1, TEXT("Wait"))) co_await ScriptWait(D); }
	else if (C == TEXT("ChangeComicImage")) ComicImage(O->S(0, TEXT("Image")), O->B(1, TEXT("FullMode")));
	else if (C == TEXT("PlayMovie")) { ComicMovie = FilmPath(O->S(0, TEXT("Movie"))); FilmStart = Now; bComicFilmDone = bSkip; if (Comic && !bSkip) ComicImage(TEXT("MT_Comic_Movie"), true); }
	else if (C == TEXT("WaitMovieTime")) { const double E = FilmStart + O->F(0, TEXT("Seconds")); co_await Until([this, E] { return bSkip || Now >= E; }); }
	else if (C == TEXT("WaitMovie")) { const double T0 = Now; co_await Until([this, T0] { return bSkip || bComicFilmDone || Now > T0 + 60 || Speed > 1; }); }
	else if (C == TEXT("PlayFullscreenMovie")) { const bool bC = O->B(3, TEXT("ChromaKey")); co_await PlayFilm(O->S(0, TEXT("Movie")), bW, O->B(2, TEXT("KeepOnEnd")), bC, O->F(4, TEXT("MaxWaitSeconds"), 0)); }
	else if (C == TEXT("WaitFullscreenMovie")) co_await Until([this] { return bSkip || bFilmDone || Speed > 1; });
	else if (C == TEXT("PlayFamAnim") || C == TEXT("PlaySearchFamAnim")) co_await PlayFam(O->S(0, TEXT("Anim")), bW, O->F(2, TEXT("MaxWaitSeconds"), 0), true, O->F(-1, TEXT("HoldFirstFrame"), 0));
	else if (C == TEXT("PlayFamAnimNoVoice") || C == TEXT("PlayFamAnimKeepCamera"))
	{
		const FString Sc = O->S(-1, TEXT("Script")), H = O->S(-1, TEXT("PlayerAnim")); if (O->B(-1, TEXT("CameraOffsetOnPlay"))) MoveCam(O->V(-1, TEXT("CameraOffset")), FRotator::ZeroRotator, 0);
		if (!H.IsEmpty()) { FDGCmd P; P.C = TEXT("PlayPlayerAnim"); P.N = MakeShared<FJsonObject>(); P.N->SetStringField(TEXT("Anim"), H); P.N->SetNumberField(TEXT("MaxFrame"), O->F(-1, TEXT("PlayerAnimMaxFrame"), 99)); P.N->SetBoolField(TEXT("AutoRemove"), O->B(-1, TEXT("PlayerAnimAutoRemove"), true)); DoNow(P, A); }
		if (!Sc.IsEmpty()) Spawn(Run(Sc), TEXT("fam2")); co_await PlayFam(O->S(0, TEXT("Anim")), bW, 0, C == TEXT("PlayFamAnimKeepCamera") && Sc.IsEmpty());
	}
	else if (C == TEXT("PlaySkillMovie"))
	{
		const FString M = O->S(0, TEXT("Movie")), Sc = O->S(1, TEXT("Script")); co_await FrontFilm(FilmPath(M), Sc, A, false);
	}
	else if (C == TEXT("WaitChoice") || C == TEXT("WaitChoiceWithHelp")) co_await Ask(O->Texts(0, TEXT("Choices")), O->S(-1, TEXT("Widget")).IsEmpty(), Strs(O->Get(-1, TEXT("Help"))));
	else if (C == TEXT("WaitConfirm")) { FString K; O->T(0, TEXT("Message"), &K); co_await AskYesNo(TEXT("UI"), K); }
	else if (C == TEXT("WaitSelectGlass"))
	{
		if (Mode == EMode::Match && !FreeGlass.Num()) co_await Until([this] { return !bPicking; }); // a match's own pick; glasses a scene put down (the last choice after a win, in the match) are picked here
		else { co_await PickGlass(FString(), false, { 0, 1, 2 }); Result = FreeGlass.IsValidIndex(Picked) ? (FreeGlass[Picked] + 1) * 10 : 0; UE_LOG(LogTemp, Display, TEXT("DG: scene glass %d picked, result %d"), Picked, Result); if (O->B(0, TEXT("Remove"), false)) { if (Glass.IsValidIndex(Picked) && IsValid(Glass[Picked])) Glass[Picked]->Fade(0, .2f); } FreeGlass.Reset(); Labels.Reset(); }
	}
	else if (C == TEXT("ShowEnding"))
	{
		bEndBack = false;
		Drop(Ending); Ending = Overlay(TEXT("WB_Ending"), 58); const bool bF = O->S(5, TEXT("Layout")) == TEXT("Full"); UTexture2D* T = Cast<UTexture2D>(DGFindTexture(O->S(0, TEXT("Image"))));
		for (const TCHAR* N : { TEXT("FullPictureScaleBox"), TEXT("FullVoiceBand"), TEXT("FullVoiceText"), TEXT("FullNameBand") }) Ending->Show(N, bF); Ending->Show(TEXT("PictureSizeBox"), !bF);
		if (UImage* I = Ending->W<UImage>(bF ? TEXT("FullPictureImage") : TEXT("PictureImage"))) if (T) { FSlateBrush B; B.SetResourceObject(T); B.ImageSize = FVector2f(T->GetSizeX(), T->GetSizeY()); B.DrawAs = ESlateBrushDrawType::Image; I->SetBrush(B); if (bF) { const float Z = O->F(6, TEXT("Zoom"), 1); I->SetRenderScale(FVector2D(Z)); I->SetRenderTransformPivot(FVector2D(O->F(7, TEXT("FocusX"), .5f), O->F(8, TEXT("FocusY"), .5f))); } }
		FString VK; const FText Vt = O->T(2, TEXT("Voice"), &VK); Ending->SetText(TEXT("FullVoiceText"), Vt); Ending->SetText(TEXT("NameText"), O->T(3, TEXT("Name"))); if (UDGScreen* F = Ending->Sub(TEXT("CommonFrame"))) { F->Show(TEXT("HeadingRoot"), true); F->SetText(TEXT("HeadingTextBlock"), O->T(1, TEXT("Heading"))); F->SetText(TEXT("HeadingSerifTextBlock"), Vt); F->Show(TEXT("HeadingSerifTextBlock"), !bF); }
		Ending->SetRenderOpacity(0); const float D = FMath::Max(.01f, O->F(4, TEXT("FadeSeconds"), .3f)); const double T0 = Now; while (Now < T0 + D) { if (Ending) Ending->SetRenderOpacity((Now - T0) / D); co_await Wait(0.001f); } if (Ending) Ending->SetRenderOpacity(1);
		PlaySE(VK);
		bNext = false; bWantNext = true; const double T1 = Now; co_await Until([this, T1] { return (bNext && Now > T1 + 1) || (bAuto && Now > T1 + 1) || Now > T1 + 600; }); bWantNext = false; Hush();
	}
	else if (C == TEXT("HideEnding"))
	{
		// picture and words go first; black and the picture frame stay until the next screen takes over
		static const TCHAR* Go[] = { TEXT("PictureSizeBox"), TEXT("FullPictureScaleBox"), TEXT("FullVoiceBand"), TEXT("FullVoiceText"), TEXT("FullNameBand"), TEXT("NameText") };
		const float D = FMath::Max(.01f, O->F(0, TEXT("FadeSeconds"), .3f)); const double T0 = Now; for (bool bEnd = false; !bEnd;) { bEnd = Now >= T0 + D; const float Al = bEnd ? 0.f : 1 - float(Now - T0) / D; if (Ending) { for (const TCHAR* N : Go) if (UWidget* X = Ending->W<UWidget>(N)) X->SetRenderOpacity(Al); if (UDGScreen* F = Ending->Sub(TEXT("CommonFrame"))) if (UWidget* X = F->W<UWidget>(TEXT("HeadingRoot"))) X->SetRenderOpacity(Al); } if (!bEnd) co_await Wait(.001f); }
		co_await Wait(O->F(1, TEXT("KeepBackSeconds"), 0)); Drop(Ending); bEndBack = true;
	}
	else if (C == TEXT("ShowBlackBelt")) { UDGScreen* S = Overlay(TEXT("WB_MessageBlackBelt"), 30); S->SetText(TEXT("TextBlock_38"), O->T(0, TEXT("Text"))); S->Play(TEXT("Start")); TObjectPtr<UDGScreen> K = S; co_await ScriptWait(2.3f); Drop(K); }
	else if (C == TEXT("ShowTutorial")) { if (!bAuto) { TSharedRef<bool> R = MakeShared<bool>(false); U->Tutorial(O->T(0, TEXT("Title")), O->T(1, TEXT("Text")), [R] { *R = true; }); co_await Until([R] { return *R; }); } }
	else if (C == TEXT("ShowItemGet"))
	{
		if (SoulSkip) { const bool bWas = bSkip; SoulSkipEnd(); if (bWas) PlaySE(TEXT("me006")); } // a skipped key scene still shows the key, and the event after it is not skipped with it
		TSharedRef<bool> R = MakeShared<bool>(false); TWeakObjectPtr<UDGScreen> S = U->Open(TEXT("WB_ItemGet"), 64); if (UImage* I = S->W<UImage>(TEXT("Image_Item"))) if (UTexture2D* T = Cast<UTexture2D>(DGFindTexture(O->S(2, TEXT("Image"))))) { FSlateBrush B; B.SetResourceObject(T); B.ImageSize = FVector2f(T->GetSizeX(), T->GetSizeY()); B.DrawAs = ESlateBrushDrawType::Image; I->SetBrush(B); }
		if (UDGScreen* F = S->Sub(TEXT("Dialogue_Frame"))) { F->SetText(TEXT("Text_Heading"), O->T(0, TEXT("Title"))); F->SetText(TEXT("Text_Sub"), O->T(1, TEXT("Text"))); F->Show(TEXT("SoulTrickHelpButton"), false); }
		S->OnClick(TEXT("OkButton"), [R] { *R = true; }); if (UDGButton* B = S->Btn(TEXT("OkButton"))) S->Focus(B, true); const double T0 = Now; co_await Until([this, R, S, T0] { return *R || !S.IsValid() || (bAuto && Now > T0 + .4); }); if (S.IsValid()) U->Close(S.Get());
	}
	else if (C == TEXT("ShowLevelUp")) { co_await Growth(FText(), false, false); }
	else if (C == TEXT("ShowGrowthScreen") || C == TEXT("ShowGrowthScreenLeftOnly")) { co_await Growth(O->T(0, TEXT("RetryText")), C.EndsWith(TEXT("LeftOnly")), true); }
	else if (C == TEXT("CountUpFamAlcoholMax") || C == TEXT("ShowBoardPlayerAlcoholMaxPreview"))
	{
		// hers goes from the limit of the level before to the new one once the picture is there, yours from what you have drunk to your limit; at most nine notes, each higher than the last
		const bool bYou = C[0] == 'S'; const int32 To = bYou ? G.p_max : G.f_max, From = bYou ? 0 : FamMaxWas > 0 ? FamMaxWas : 12, N = To - From; const float D = O->F(0, TEXT("Duration"), 1); FamMaxWas = To;
		if (bSkip || N <= 0) U->Board()->Count(bYou ? -1 : To, bYou ? To : -1);
		else
		{
			int32 Done = 0, Note = 0, Notes = 0; U->Board()->Count(bYou ? -1 : From, bYou ? From : -1);
			if (!bYou) { const double T0 = Now; co_await Until([this, T0] { return bSkip || (!Fade.Busy() && Fade.A1 <= 0) || Now > T0 + 10; }); }
			const double Began = Now;
			while (Done < N)
			{
				{ const double Last = Now; co_await Until([this, Last] { return bSkip || Now > Last; }); }
				const int32 Due = bSkip ? N : FMath::Clamp((int32)((Now - Began) * N / D), 0, N); if (Due <= Done) continue;
				Done = Due; U->Board()->Count(bYou ? -1 : From + Done, bYou ? From + Done : -1);
				if (const int32 K = N > 9 ? Done * 9 / N : Done; K > Note && !bSkip) { Note = K; U->SE(*FString::Printf(TEXT("Baccuhs_NumberUp_%d"), FMath::Min(++Notes, 9))); }
			}
		}
	}
	else if (C == TEXT("PlayStaffRoll"))
	{
		UDGStaffRoll::Asset = O->S(0, TEXT("Data")); TWeakObjectPtr<UDGStaffRoll> S = Cast<UDGStaffRoll>(U->Open(TEXT("DG_StaffRoll"), 70)); const double T0 = Now; co_await Until([this, S, T0] { return !S.IsValid() || !S->IsInViewport() || S->bDone || (bAuto && Now > T0 + 6); }); if (S.IsValid() && S->IsInViewport()) { U->Unstack(S.Get()); /* no longer the screen in front: the epilogue after it takes the clicks and keys again */ TObjectPtr<UDGScreen> X = S.Get(); const float Fs = O->F(-1, TEXT("FadeSeconds"), .5f); SoftHide(X, Fs); if (Fs > 0 && O->B(-1, TEXT("Wait"), true)) co_await ScriptWait(Fs); }
	}
	else if (C == TEXT("WaitPickKeyItems"))
	{
		// both fall at once from above the picture onto the counter, are taken one after the other, and each goes to its cake stand, where it stays until the scene clears it
		struct FKey { FString Name; int32 Bit = 0; FVector Land, To; float Scale = 1; TWeakObjectPtr<ADGSprite> S; };
		const TArray<FJVal>* L; FJVal V = O->Get(0, TEXT("Items")); TArray<UDGPick::FSpot> Sp; TArray<FKey> Ks; const float Move = O->F(-1, TEXT("MoveTime"), .35f), High = O->F(-1, TEXT("DropHeight"), 8.2f), Dt = FMath::Max(.01f, O->F(-1, TEXT("DropTime"), .0833f));
		if (V && V->TryGetArray(L)) for (const FJVal& X : *L)
		{
			const FJObj* I; X->TryGetObject(I); FKey K; FString Id; (*I)->TryGetStringField(TEXT("Name"), K.Name); (*I)->TryGetStringField(TEXT("KeyItemID"), Id); K.Bit = KeyBit(Id); K.Scale = Fld(*I, TEXT("Scale"), 1); const FJObj* P; FVector At(0); if ((*I)->TryGetObjectField(TEXT("Location"), P)) At = FVector(Fld(*P, TEXT("X")), Fld(*P, TEXT("Y")), Fld(*P, TEXT("Z")));
			K.To = KeyAt(K.Bit, At, K.Scale); TObjectPtr<ADGSprite>& S = Props.FindOrAdd(K.Name);
			if (!IsValid(S)) { S = ADGSprite::Make(GetWorld(), KeyAt(K.Bit, At, 1), 25); S->Picture(Cast<UTexture2D>(DGFindTexture(K.Bit == K_GOLD ? TEXT("T_KEY_I_01_GoldKey") : K.Bit == K_SILVER ? TEXT("T_KEY_I_00_SilverKey") : TEXT("T_KEY_I_02_GoddessKey"))), 54); S->Tilt = K.Bit == K_FRAGMENT ? 18 : -18; S->SetActorRotation(FRotator(S->Tilt, 0, 0)); }
			K.Land = S->GetActorLocation(); K.S = S; S->SetActorLocation(K.Land + FVector(0, 0, High)); S->Fade(1, 0); Sp.Add({ K.Land + FVector(-2, 0, -6), 22, 42, Ks.Num() }); Ks.Add(K);
		}
		{ const double T0 = Now; co_await Until([this, Ks, T0, High, Dt] { const float A = FMath::Clamp((Now - T0) / Dt, 0., 1.); for (const FKey& K : Ks) if (K.S.IsValid()) K.S->SetActorLocation(K.Land + FVector(0, 0, High * (1 - A * A))); return A >= 1; }); }
		U->SE(TEXT("PutGlass")); for (const FKey& K : Ks) if (K.S.IsValid()) K.S->SetActorScale3D(FVector(1.08f, 1, .95f)); co_await Wait(.0833f); for (const FKey& K : Ks) if (K.S.IsValid()) K.S->SetActorScale3D(FVector(1));
		UDGPick* K = Cast<UDGPick>(U->Open(TEXT("DG_Pick"), 15)); TSharedRef<int32> R = MakeShared<int32>(-1); K->OnPick = [R](int32 I) { *R = I; }; bPicking = true; TWeakObjectPtr<UDGPick> Kw = K;
		// hovered: the key grows by HoverScale and, with ShowInfo, WB_ItemGet shows its name and text at the bottom, without its backdrop and button (BCS_ItemGetWidget info only)
		const float Hover = O->F(-1, TEXT("HoverScale"), 1.15f); const bool bInfo = O->B(-1, TEXT("ShowInfo"), true); TSharedRef<TWeakObjectPtr<UDGScreen>> Card = MakeShared<TWeakObjectPtr<UDGScreen>>();
		auto Unhover = [this, Card, Ks](int32 I) { if (Ks.IsValidIndex(I) && Ks[I].S.IsValid() && !(G.keys & Ks[I].Bit)) Ks[I].S->SetActorScale3D(FVector(1)); if (Card->IsValid()) UI()->Close(Card->Get()); Card->Reset(); };
		K->OnLeave = Unhover; ON_SCOPE_EXIT { if (Card->IsValid()) UI()->Close(Card->Get()); };
		K->OnHover = [this, Card, Ks, Hover, bInfo, Unhover](int32 I) { Unhover(I); if (!Ks.IsValidIndex(I)) return; if (Ks[I].S.IsValid()) Ks[I].S->SetActorScale3D(FVector(Hover)); if (!bInfo) return;
			const TCHAR* Row = Ks[I].Bit == K_SILVER ? TEXT("SYS_00KEY_01") : Ks[I].Bit == K_GOLD ? TEXT("SYS_00KEY_02") : TEXT("SYS_00KEY_03");
			UDGScreen* S = UI()->Open(TEXT("WB_ItemGet"), 16); *Card = S; S->SetVisibility(ESlateVisibility::HitTestInvisible); S->Show(TEXT("Backdrop"), false); S->Show(TEXT("OkButton"), false); S->Show(TEXT("ScaleBox_0"), false);
			if (UDGScreen* F = S->Sub(TEXT("Dialogue_Frame"))) { F->SetText(TEXT("Text_Heading"), FDGData::Text(TEXT("Item"), FString(Row) + TEXT("_00"))); F->SetText(TEXT("Text_Sub"), FDGData::Text(TEXT("Item"), FString(Row) + TEXT("_01"))); F->Show(TEXT("SoulTrickHelpButton"), false);
				if (UCanvasPanelSlot* Sl = F->W<UWidget>(TEXT("SizeBox_DialogueFrame")) ? Cast<UCanvasPanelSlot>(F->W<UWidget>(TEXT("SizeBox_DialogueFrame"))->Slot) : nullptr) { FAnchors A = Sl->GetAnchors(); A.Minimum.Y = A.Maximum.Y = 1; Sl->SetAnchors(A); Sl->SetPosition(FVector2D(Sl->GetPosition().X, -40)); } } // InfoOnlyBottomMargin 40
			S->SetRenderOpacity(0); SoftShow(S, .2f); }; // FadeInSeconds .2
		while (Sp.Num() && Kw.IsValid())
		{
			K->Set(Sp); *R = -1; const double T0 = Now; if (bAuto && K->OnHover) K->OnHover(Sp[0].Id); /* test runs look at it first */ co_await Until([this, R, T0, &Sp] { if (bAuto && Now > T0 + 1.2) *R = Sp[0].Id; return *R >= 0; }); const int32 I = *R; if (!Ks.IsValidIndex(I)) continue; const int32 Bit = Ks[I].Bit; G.keys |= Bit; G.keys_ever |= Bit; if (Bit == K_FRAGMENT) G.unlocked |= 1 << D_ASTAQUILA;
			U->SE(TEXT("RewardKey")); if (Move > 0 && Ks[I].S.IsValid()) { Ks[I].S->MoveTo(Ks[I].To, Move); Ks[I].S->ScaleTo(Ks[I].Scale, Move); } Sp.RemoveAll([I](const UDGPick::FSpot& X) { return X.Id == I; });
		}
		bPicking = false; if (Kw.IsValid()) { Kw->OnHover = nullptr; Kw->OnLeave = nullptr; U->Close(Kw.Get()); }
	}
	else co_await SearchCo(O, A);
}
UObject* DGFindTexture(const FString& N)
{
	static TMap<FString, FString> M; if (!M.Num() && FDGAssets::On()) for (const FString& P : FDGAssets::Paths(TEXT("tex"))) { const FString Nm = FPaths::GetCleanFilename(P); if (Nm.StartsWith(TEXT("T_")) || P.StartsWith(TEXT("/Game/Bacchus/Art/UI/"))) M.Add(Nm, P); } // from the pack
	if (!M.Num() && FPlatformProperties::RequiresCookedData())
	{
		// The finished app has no loose files to look through, but it carries a list of its contents.
		TArray<FAssetData> L; IAssetRegistry::GetChecked().GetAssetsByPath(TEXT("/Game/Bacchus"), L, true);
		for (const FAssetData& X : L) { const FString Nm = X.AssetName.ToString(), Pk = X.PackageName.ToString(); if (Nm.StartsWith(TEXT("T_")) || Pk.StartsWith(TEXT("/Game/Bacchus/Art/UI/"))) M.Add(Nm, Pk); }
	}
	if (!M.Num())
	{
		TArray<FString> F; IFileManager::Get().FindFilesRecursive(F, *(FPaths::ProjectContentDir() / TEXT("Bacchus")), TEXT("T_*.uasset"), true, false); IFileManager::Get().FindFilesRecursive(F, *(FPaths::ProjectContentDir() / TEXT("Bacchus/Art/UI")), TEXT("*.uasset"), true, false, false);
		for (const FString& X : F) { FString R = X; int32 I = R.Find(TEXT("/Content/Bacchus/"), ESearchCase::IgnoreCase, ESearchDir::FromEnd); if (I >= 0) M.Add(FPaths::GetBaseFilename(X), TEXT("/Game/") + FPaths::ChangeExtension(R.Mid(I + 9), TEXT(""))); }
	}
	const FString* P = M.Find(N); return P ? FDGData::Asset(*P, true) : nullptr;
}
