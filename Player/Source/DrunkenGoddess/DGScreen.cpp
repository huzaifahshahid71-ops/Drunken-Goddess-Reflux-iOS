#include "DGScreen.h"
#include "DGAssets.h"
#include "DGUI.h"
#include "Blueprint/WidgetTree.h"
#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/HorizontalBox.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelSlot.h"
#include "Components/ProgressBar.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/Slider.h"
#include "Components/Spacer.h"
#include "Components/UniformGridPanel.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/GameInstance.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MediaPlayer.h"
#include "MediaTexture.h"
#include "Misc/Paths.h"
#include "DGTouch.h"
#include "DGHaptics.h"

// ---------------------------------------------------------------- button
void UDGButton::Setup(UDGScreen* S)
{
	Screen = S;
	InitIsFocusable(false);
	SetClickMethod(EButtonClickMethod::MouseDown);
	OnClicked.AddDynamic(this, &UDGButton::HClicked);
	OnHovered.AddDynamic(this, &UDGButton::HHovered);
	OnUnhovered.AddDynamic(this, &UDGButton::HUnhovered);
	SetBase(GetStyle());
}
void UDGButton::SetBase(const FButtonStyle& S)
{
	BaseStyle = S;
	auto Snd = [](FSlateSound& X, FString& Out) { if (UObject* O = X.GetResourceObject()) Out = O->GetName(); X = FSlateSound(); };
	Snd(BaseStyle.ClickedSlateSound, SoundClick); Snd(BaseStyle.PressedSlateSound, SoundClick); Snd(BaseStyle.HoveredSlateSound, SoundFocus);
	bBase = true;
	const bool b = bNavigated; bNavigated = !b; SetNavigated(b);
}
void UDGButton::SetNavigated(bool b)
{
	if (b == bNavigated) return;
	bNavigated = b;
	FButtonStyle S = BaseStyle;
	if (b) { S.Normal = S.Hovered; S.NormalForeground = S.HoveredForeground; } else { S.Hovered = S.Normal; S.HoveredForeground = S.NormalForeground; }
	SetStyle(S);
	if (b ? OnFocusGained != nullptr : OnFocusLost != nullptr) (b ? OnFocusGained : OnFocusLost)();
}
void UDGButton::Press()
{
	if (!GetIsEnabled() || !OnPress) return;
	if (UDGScreen* S = Screen.Get()) if (UDGUI* U = S->UI()) { if (U->InputLocked()) return; U->SE(SoundClick.IsEmpty() ? TEXT("ClickButton") : *SoundClick); }
	DGHaptics::Tap(); TFunction<void()> F = OnPress; F();
}
void UDGButton::HClicked()
{
	// nothing can be pointed at with a finger: the first tap chooses a card, glass or hand, the second takes it
	if (FDGTouch::On() && bDrops && GetIsEnabled()) if (UDGScreen* S = Screen.Get()) if (S->Top()->Focused() != this) { if (UDGUI* U = S->UI(); U && !U->InputLocked()) S->Top()->Focus(this); DGHaptics::Tap(); return; }
	Press();
}
void UDGButton::HHovered() { if (FDGTouch::On() && bDrops) return; if (UDGScreen* S = Screen.Get()) if (bNavigable && GetIsEnabled()) S->Top()->Focus(this); }

void UDGButton::HUnhovered() { if (!bDrops || UDGUI::bPad || FDGTouch::On()) return; if (UDGScreen* S = Screen.Get()) if (S->Top()->Focused() == this) S->Top()->Focus(nullptr, true); }

// ---------------------------------------------------------------- fitted text
void UDGFitText::Fit()
{
	if (FullSize <= 0) FullSize = GetFont().Size;
	const FVector2f Room = FVector2f(GetCachedGeometry().GetLocalSize());
	if (Room.X < 2 || !FSlateApplication::IsInitialized()) return;
	FSlateFontInfo F = GetFont(); F.Size = FullSize;
	TSharedRef<FSlateFontMeasure> M = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const float Pad = Margin.Left + Margin.Right;
	const float WantW = M->Measure(GetText(), F).X + Pad + 1;
	float Scale = FMath::Clamp(Room.X / WantW, NoWrapMinScale, 1.f);
	const bool bWrap = Room.X / WantW < NoWrapMinScale || (GetText().ToString().Contains(TEXT("\n")) == false && Room.Y > FullSize * 3 && WantW > Room.X);
	if (bWrap != GetAutoWrapText()) SetAutoWrapText(bWrap);
	if (bWrap) // largest size at which the wrapped lines fit in height
		for (Scale = 1.f; Scale > MinScale; Scale -= .05f)
		{
			const float LineH = FullSize * Scale * 1.75f * LineHeightPercentage;
			if (FMath::CeilToFloat(WantW * Scale * 1.08f / Room.X) * LineH <= Room.Y) break;
		}
	F.Size = FMath::RoundToFloat(FullSize * FMath::Max(Scale, MinScale) * 4) / 4;
	if (!FMath::IsNearlyEqual(F.Size, GetFont().Size, .2f)) SetFont(F);
}

// ---------------------------------------------------------------- key prompts
void UDGGlyph::Refresh() { SetText(FText::FromString(UDGUI::Glyph(Action))); }

// ---------------------------------------------------------------- building
static TMap<FString, TSubclassOf<UDGScreen>>& Registry() { static TMap<FString, TSubclassOf<UDGScreen>> R; return R; }
void UDGScreen::Register(const FString& N, UClass* C) { Registry().Add(N, C); }

UDGScreen* UDGScreen::AddScreen(const TCHAR* Pn, const FString& N)
{
	UPanelWidget* P = W<UPanelWidget>(Pn); UDGScreen* S = P ? Make(this, N) : nullptr; if (!S) return nullptr;
	Children.Add(S); P->AddChild(S); return S;
}
UDGScreen* UDGScreen::Make(UObject* Owner, const FString& N, const FJObj& Overrides)
{
	TSubclassOf<UDGScreen> C = UDGScreen::StaticClass();
	if (auto* F = Registry().Find(N)) C = *F;
	UDGScreen* S = nullptr;
	if (UUserWidget* P = Cast<UUserWidget>(Owner)) S = CreateWidget<UDGScreen>(P, C);
	else if (UGameInstance* G = Cast<UGameInstance>(Owner)) S = CreateWidget<UDGScreen>(G, C);
	if (S) S->Build(N, Overrides);
	return S;
}

static UClass* ClassOf(const FString& C)
{
	static const TMap<FString, UClass*> M = {
		{TEXT("Image"),UImage::StaticClass()},{TEXT("TextBlock"),UTextBlock::StaticClass()},{TEXT("Overlay"),UOverlay::StaticClass()},{TEXT("SizeBox"),USizeBox::StaticClass()},
		{TEXT("VerticalBox"),UVerticalBox::StaticClass()},{TEXT("HorizontalBox"),UHorizontalBox::StaticClass()},{TEXT("CanvasPanel"),UCanvasPanel::StaticClass()},{TEXT("Spacer"),USpacer::StaticClass()},
		{TEXT("ScaleBox"),UScaleBox::StaticClass()},{TEXT("Button"),UDGButton::StaticClass()},{TEXT("UINavButtonBase"),UDGButton::StaticClass()},{TEXT("WidgetSwitcher"),UWidgetSwitcher::StaticClass()},
		{TEXT("BCS_FitTextBlock"),UDGFitText::StaticClass()},{TEXT("BCS_ButtonGuideGlyph"),UDGGlyph::StaticClass()},{TEXT("BackgroundBlur"),UBackgroundBlur::StaticClass()},{TEXT("Border"),UBorder::StaticClass()},
		{TEXT("UniformGridPanel"),UUniformGridPanel::StaticClass()},{TEXT("Slider"),USlider::StaticClass()},{TEXT("ProgressBar"),UProgressBar::StaticClass()},{TEXT("ScrollBox"),UScrollBox::StaticClass()}};
	UClass* const* F = M.Find(C); return F ? *F : nullptr;
}

void UDGScreen::Build(const FString& InName, const FJObj& Overrides)
{
	Name = InName;
	Vars = MakeShared<FJsonObject>();
	const FJObj D = FDGData::Screen(Name);
	if (!D) { UE_LOG(LogTemp, Error, TEXT("DG: no layout for %s"), *Name); return; }
	const FJObj* Def;
	if (D->TryGetObjectField(TEXT("defaults"), Def)) { Vars->Values = (*Def)->Values; FDGData::ApplyObj(this, *Def); }
	if (Overrides) { for (const auto& KV : Overrides->Values) Vars->Values.Add(KV.Key, KV.Value); FDGData::ApplyObj(this, Overrides); }
	for (const FJVal& A : D->GetArrayField(TEXT("anims"))) Anims.Add(A->AsObject()->GetStringField(TEXT("n")), A->AsObject());
	const FJObj* T;
	if (D->TryGetObjectField(TEXT("tree"), T)) WidgetTree->RootWidget = Add(*T, nullptr);
	BlueprintSetup();
	Ready();
}

UWidget* UDGScreen::Add(const FJObj& Node, UPanelWidget* Parent)
{
	const FString N = Node->GetStringField(TEXT("n"));
	FString C; Node->TryGetStringField(TEXT("c"), C);
	const FJObj P = Node->GetObjectField(TEXT("p"));
	UWidget* X = nullptr;
	if (C.StartsWith(TEXT("WB_")))
	{
		UDGScreen* S = Make(this, C, P);
		Children.Add(S); X = S;
	}
	else if (UClass* K = ClassOf(C))
	{
		X = WidgetTree->ConstructWidget<UWidget>(K, NAME_None);
		static const TSet<FString> NoNav = { TEXT("Navigation"), TEXT("IsFocusable"), TEXT("bIsVariable") };
		FDGData::ApplyObj(X, P, &NoNav);
	}
	else { UE_LOG(LogTemp, Warning, TEXT("DG: %s: unknown part %s of type %s"), *Name, *N, *C); return nullptr; }
	ByName.Add(N, X);
	if (UDGButton* B = Cast<UDGButton>(X)) B->Setup(this);
	if (UDGFitText* F = Cast<UDGFitText>(X)) Fits.Add(F);
	if (UDGGlyph* G = Cast<UDGGlyph>(X))
	{
		if (!P->HasField(TEXT("Font"))) { G->SetFont(FSlateFontInfo(FDGData::Font(TEXT("promptfont_Font")), 28, TEXT("Main"))); G->SetColorAndOpacity(FLinearColor(.02f, .02f, .02f)); }
		G->Refresh();
	}
	if (UTextBlock* B = Cast<UTextBlock>(X))
	{
		FString T, Key;
		if (FJVal V = P->TryGetField(TEXT("Text"))) { FDGData::TextOf(V, &T, &Key); if (!Key.IsEmpty() && !T.IsEmpty()) Locs.Add({ B, T, Key }); }
	}
	if (Parent)
	{
		UPanelSlot* S = Parent->AddChild(X);
		const FJObj* Sl;
		if (S && Node->TryGetObjectField(TEXT("slot"), Sl)) { FDGData::ApplyObj(S, *Sl); S->SynchronizeProperties(); }
	}
	const TArray<FJVal>* Ch;
	if (Node->TryGetArrayField(TEXT("ch"), Ch)) if (UPanelWidget* Pn = Cast<UPanelWidget>(X)) for (const FJVal& V : *Ch) Add(V->AsObject(), Pn);
	return X;
}

void UDGScreen::BlueprintSetup()
{
	// What the small shared Blueprints did in their PreConstruct: put their values on their parts.
	auto Loc = [&](const TCHAR* VarName, const TCHAR* Part)
	{
		FJVal V = Var(VarName); UTextBlock* B = W<UTextBlock>(Part);
		if (!V || !B) return;
		FString T, K; const FText X = FDGData::TextOf(V, &T, &K);
		Locs.RemoveAll([&](const FLoc& L) { return L.B == B; });
		B->SetText(X); if (!K.IsEmpty() && !T.IsEmpty()) Locs.Add({ B, T, K });
	};
	Loc(TEXT("ComponentText"), TEXT("NavText")); Loc(TEXT("LabelText"), TEXT("Label")); Loc(TEXT("In Text"), TEXT("TextBlock")); Loc(TEXT("In Text"), TEXT("Text"));
	Loc(TEXT("TitleText"), TEXT("Text_Title")); Loc(TEXT("DescriptionText"), TEXT("Text_Description"));
	Loc(TEXT("HeadingText"), TEXT("HeadingTextBlock")); Loc(TEXT("HeadingSerifText"), TEXT("HeadingSerifTextBlock"));
	Loc(TEXT("Name"), TEXT("TextBlock_Name"));

	if (USizeBox* B = W<USizeBox>(TEXT("SizeBox_0")))
	{
		if (const float X = VarF(TEXT("In Width Override"))) B->SetWidthOverride(X);
		if (const float Y = VarF(TEXT("In Height Override"))) B->SetHeightOverride(Y);
	}
	UDGButton* NB = W<UDGButton>(TEXT("NavButton"));
	UTextBlock* NT = W<UTextBlock>(TEXT("NavText"));
	if (NB)
	{
		const TCHAR* Src = Var(TEXT("Button Style")) ? TEXT("Button Style") : VarB(TEXT("bOverride_Style")) ? TEXT("StyleOverride") : nullptr;
		if (Src)
		{
			FButtonStyle S; // class values first, then this copy's
			auto Put = [&](const FJObj& O) { const FJObj* V; if (O && O->TryGetObjectField(Src, V)) FDGData::Apply(FButtonStyle::StaticStruct(), &S, *V); };
			const FJObj D = FDGData::Screen(Name); const FJObj* Def;
			if (D->TryGetObjectField(TEXT("defaults"), Def)) Put(*Def);
			Put(Vars);
			NB->SetBase(S);
		}
		NB->SoundFocus = TEXT("FocusButton");
		if (NT && VarB(TEXT("bUseTextColor")))
		{
			auto Col = [&](const TCHAR* N, FLinearColor Dflt) { const TArray<FJVal>* L; FJVal V = Var(N); if (V && V->TryGetArray(L) && L->Num() == 4) return FLinearColor((*L)[0]->AsNumber(), (*L)[1]->AsNumber(), (*L)[2]->AsNumber(), (*L)[3]->AsNumber()); return Dflt; };
			const FLinearColor A = Col(TEXT("TextDefaultColor"), FLinearColor::White), B = Col(TEXT("TextNavigatedColor"), FLinearColor::White);
			NT->SetColorAndOpacity(A);
			NB->OnFocusGained = [NT, B] { NT->SetColorAndOpacity(B); }; NB->OnFocusLost = [NT, A] { NT->SetColorAndOpacity(A); };
		}
	}
	if (NT && VarB(TEXT("bOverride_Font"))) if (FJVal V = Var(TEXT("FontOverride")))
	{
		FSlateFontInfo F = NT->GetFont(); const FJObj* O;
		if (V->TryGetObject(O)) { if (!(*O)->HasField(TEXT("Size"))) F.Size = 24; if (FProperty* P = UTextBlock::StaticClass()->FindPropertyByName(TEXT("Font"))) FDGData::SetProp(P, &F, V); NT->SetFont(F); }
	}
	if (Name == TEXT("WB_Common_Frame"))
	{
		// the original only ever has 16:9 windows; here the frame follows whatever shape the window is given
		if (UWidget* Fr = W(TEXT("Frame"))) if (UOverlaySlot* O = Cast<UOverlaySlot>(Fr->Slot)) { O->SetHorizontalAlignment(HAlign_Fill); O->SetVerticalAlignment(VAlign_Fill); }
		const bool H = Var(TEXT("HeadingText")).IsValid(), S = Var(TEXT("HeadingSerifText")).IsValid();
		Show(TEXT("HeadingRoot"), H, ESlateVisibility::HitTestInvisible); // the plate is wider than it looks and would cover the buttons under it
		Show(TEXT("HeadingSerifTextBlock"), S);
		if (H) SetImage(TEXT("HeadingFrameImage"), FString(TEXT("/Game/Bacchus/Art/UI/Common/Texture/")) + (S ? TEXT("FRAME_HEADING_SERIF") : TEXT("FRAME_HEADING_NORMAL")));
		if (VarB(TEXT("bAutoPlayFadeIn"), true)) Play(TEXT("FadeIn"));
	}
}

// ---------------------------------------------------------------- access
void UDGScreen::SetText(const TCHAR* N, const FText& T)
{
	if (UTextBlock* B = W<UTextBlock>(N)) { Locs.RemoveAll([&](const FLoc& L) { return L.B == B; }); B->SetText(T); }
	else UE_LOG(LogTemp, Warning, TEXT("DG: %s has no text %s"), *Name, N);
}
void UDGScreen::SetLoc(UTextBlock* B, const FString& T, const FString& K)
{
	if (!B) return;
	Locs.RemoveAll([&](const FLoc& L) { return L.B == B; });
	B->SetText(FDGData::Text(T, K)); Locs.Add({ B, T, K });
}
void UDGScreen::Show(const TCHAR* N, bool b, ESlateVisibility On) { if (UWidget* X = W(N)) X->SetVisibility(b ? On : ESlateVisibility::Collapsed); }
void UDGScreen::SetImage(const TCHAR* N, const FString& A, bool bKeep)
{
	UImage* I = W<UImage>(N); if (!I) return;
	FSlateBrush B = I->GetBrush(); B.SetResourceObject(FDGData::Asset(A));
	if (!bKeep) if (UTexture2D* T = Cast<UTexture2D>(B.GetResourceObject())) B.ImageSize = FVector2f(T->GetSizeX(), T->GetSizeY());
	I->SetBrush(B);
}
UDGButton* UDGScreen::Btn(const TCHAR* N) const
{
	if (N) { if (UDGButton* B = W<UDGButton>(N)) return B; UDGScreen* S = Sub(N); return S ? S->Btn() : nullptr; }
	if (UDGButton* B = W<UDGButton>(TEXT("NavButton"))) return B;
	for (const auto& KV : ByName) if (UDGButton* B = Cast<UDGButton>(KV.Value)) return B;
	for (UDGScreen* S : Children) if (UDGButton* B = S->Btn()) return B;
	return nullptr;
}
void UDGScreen::OnClick(const TCHAR* N, TFunction<void()> Fn)
{
	if (UDGButton* B = Btn(N)) B->OnPress = MoveTemp(Fn); else UE_LOG(LogTemp, Warning, TEXT("DG: %s has no button %s"), *Name, N);
}
UDGUI* UDGScreen::UI() const { UGameInstance* G = GetGameInstance(); return G ? G->GetSubsystem<UDGUI>() : nullptr; }
UDGScreen* UDGScreen::Top() { UDGScreen* S = this; while (UDGScreen* P = S->GetTypedOuter<UDGScreen>()) S = P; return S; }
void UDGScreen::RefreshTexts()
{
	for (const FLoc& L : Locs) if (UTextBlock* B = L.B.Get()) B->SetText(FDGData::Text(L.T, L.K));
	for (auto& F : Fits) if (F.IsValid() && F->FullSize > 0) { FSlateFontInfo I = F->GetFont(); I.Size = F->FullSize; F->SetFont(I); }
	LanguageChanged();
	for (UDGScreen* S : Children) if (S) S->RefreshTexts();
}

// ---------------------------------------------------------------- keyboard / pad
static bool Reachable(const UWidget* X, const UWidget* Stop)
{
	for (const UWidget* P = X; P; )
	{
		if (!P->IsVisible() && P->GetVisibility() != ESlateVisibility::HitTestInvisible && P->GetVisibility() != ESlateVisibility::SelfHitTestInvisible) return false;
		if (!P->GetIsEnabled() || P->GetRenderOpacity() <= .01f) return false;
		if (P == Stop) return true;
		if (const UPanelWidget* Pa = P->GetParent())
		{
			if (const UWidgetSwitcher* Sw = Cast<UWidgetSwitcher>(Pa)) if (Sw->GetActiveWidget() != P) return false;
			P = Pa;
		}
		else P = P->GetTypedOuter<UUserWidget>();
	}
	return true;
}
void UDGScreen::Buttons(TArray<UDGButton*>& Out) const
{
	for (const auto& KV : ByName) if (UDGButton* B = Cast<UDGButton>(KV.Value)) if (B->bNavigable && B->OnPress && Reachable(B, const_cast<UDGScreen*>(this)->Top())) Out.Add(B);
	for (const UDGScreen* S : Children) if (S) S->Buttons(Out);
}
void UDGScreen::Focus(UDGButton* B, bool bQuiet)
{
	UDGButton* Old = Current.Get();
	if (Old == B) return;
	if (Old) Old->SetNavigated(false);
	Current = B;
	if (B)
	{
		B->SetNavigated(true);
		if (!bQuiet) if (UDGUI* U = UI()) U->SE(B->SoundFocus.IsEmpty() ? TEXT("FocusButton") : *B->SoundFocus);
	}
}
void UDGScreen::Navigate(int32 DX, int32 DY)
{
	TArray<UDGButton*> L; Buttons(L);
	if (!L.Num()) return;
	UDGButton* Cur = Current.Get();
	if (Cur && !L.Contains(Cur)) { Focus(nullptr, true); Cur = nullptr; }
	if (Cur && DX && Cur->OnStep && Cur->OnStep(DX)) return;
	if (!Cur) { UDGButton* F = FirstFocus(); Focus(F && L.Contains(F) ? F : L[0]); return; }
	auto Mid = [](UDGButton* B) { const FGeometry& G = B->GetCachedGeometry(); return FVector2D(G.LocalToAbsolute(G.GetLocalSize() * .5f)); };
	const FVector2D C = Mid(Cur); UDGButton* Best = nullptr; double BestD = 1e18;
	for (UDGButton* B : L)
	{
		if (B == Cur) continue;
		const FVector2D V = Mid(B) - C; const double Along = V.X * DX + V.Y * DY, Across = FMath::Abs(V.X * DY) + FMath::Abs(V.Y * DX);
		if (Along < 4) continue;
		const double S = Along + Across * 2.5; if (S < BestD) { BestD = S; Best = B; }
	}
	if (!Best && DY) // past the end: come round to the other side of the same column
	{
		BestD = -1;
		for (UDGButton* B : L) { const FVector2D V = Mid(B) - C; const double Al = -V.Y * DY, Ac = FMath::Abs(V.X); if (B != Cur && Al > 4 && Ac < 60 && Al > BestD) { BestD = Al; Best = B; } }
	}
	if (Best) Focus(Best);
}

// ---------------------------------------------------------------- animations
static float Curve(const TArray<FJVal>& K, float T)
{
	auto Key = [&](int32 I, int32 F) { return (float)K[I]->AsArray()[F]->AsNumber(); };
	const int32 N = K.Num();
	if (T <= Key(0, 0)) return Key(0, 1);
	if (T >= Key(N - 1, 0)) return Key(N - 1, 1);
	int32 I = 0; while (I < N - 2 && T >= Key(I + 1, 0)) ++I;
	const float T0 = Key(I, 0), T1 = Key(I + 1, 0), V0 = Key(I, 1), V1 = Key(I + 1, 1), D = T1 - T0, A = D > 0 ? (T - T0) / D : 1;
	switch ((int32)Key(I, 2))
	{
	case 1: return V0;
	case 2: { const float P1 = V0 + Key(I, 4) * D / 3, P2 = V1 - Key(I + 1, 3) * D / 3, B = 1 - A; return V0 * B * B * B + 3 * P1 * B * B * A + 3 * P2 * B * A * A + V1 * A * A * A; }
	default: return FMath::Lerp(V0, V1, A);
	}
}
void UDGScreen::Pose(const FString& Anim, float T)
{
	const FJObj* A = Anims.Find(Anim); if (!A) return;
	for (const FJVal& V : (*A)->GetArrayField(TEXT("tracks")))
	{
		const FJObj Tr = V->AsObject(); const FJObj Ch = Tr->GetObjectField(TEXT("ch"));
		const FString WN = Tr->GetStringField(TEXT("w"));
		UWidget* X = W(*WN); if (!X) { if (WN.IsEmpty() || !ByName.Contains(WN)) X = WN.IsEmpty() ? this : nullptr; if (!X) continue; }
		const FString Prop = Tr->GetStringField(TEXT("prop"));
		auto Get = [&](const TCHAR* C, auto Set) { const FJObj* O; const TArray<FJVal>* K; if (Ch->TryGetObjectField(C, O)) { double D; if ((*O)->TryGetArrayField(TEXT("k"), K) && K->Num()) Set(Curve(*K, T)); else if ((*O)->TryGetNumberField(TEXT("d"), D)) Set((float)D); } };
		if (Prop == TEXT("RenderOpacity")) Get(TEXT("FloatCurve"), [&](float F) { X->SetRenderOpacity(F); });
		else if (Prop == TEXT("BlurStrength")) Get(TEXT("FloatCurve"), [&](float F) { if (UBackgroundBlur* B = Cast<UBackgroundBlur>(X)) B->SetBlurStrength(F); });
		else if (Prop == TEXT("RenderTransform"))
		{
			FWidgetTransform R = X->GetRenderTransform();
			Get(TEXT("Translation"), [&](float F) { R.Translation.X = F; }); Get(TEXT("Translation@1"), [&](float F) { R.Translation.Y = F; });
			Get(TEXT("Rotation"), [&](float F) { R.Angle = F; });
			if (WN != TEXT("Hand_L") && WN != TEXT("Hand_R")) { Get(TEXT("Scale"), [&](float F) { R.Scale.X = F; }); Get(TEXT("Scale@1"), [&](float F) { R.Scale.Y = F; }); } // the tracks of the two hands leave their scale out: it would turn the mirrored left hand into a right one
			Get(TEXT("Shear"), [&](float F) { R.Shear.X = F; }); Get(TEXT("Shear@1"), [&](float F) { R.Shear.Y = F; });
			X->SetRenderTransform(R);
		}
	}
}
void UDGScreen::Play(const FString& Anim, TFunction<void()> Done, float Speed, bool bReverse, int32 Loops)
{
	const FJObj* A = Anims.Find(Anim);
	if (!A) { UE_LOG(LogTemp, Warning, TEXT("DG: %s has no animation %s"), *Name, *Anim); if (Done) Done(); return; }
	Stop(Anim);
	const float Len = (*A)->GetNumberField(TEXT("len"));
	Playing.Add({ Anim, 0, Len, Speed, bReverse, Loops, MoveTemp(Done) });
	Pose(Anim, bReverse ? Len : 0);
}
void UDGScreen::Stop(const FString& Anim) { Playing.RemoveAll([&](const FPlay& P) { return P.Name == Anim; }); }

void UDGScreen::NativeTick(const FGeometry& G, float Dt)
{
	Super::NativeTick(G, Dt);
	Dt = FMath::Min(Dt, .1f); Age += Dt;
	TArray<TFunction<void()>> Dones;
	for (int32 I = 0; I < Playing.Num(); ++I)
	{
		FPlay& P = Playing[I]; P.T += Dt * P.Speed;
		const bool bEnd = P.T >= P.Len;
		if (bEnd && P.Loops != 1) { if (P.Loops > 1) --P.Loops; P.T = P.Len > 0 ? FMath::Fmod(P.T, P.Len) : 0; }
		const bool bOver = bEnd && P.Loops == 1 && P.T >= P.Len;
		Pose(P.Name, FMath::Clamp(P.bRev ? P.Len - P.T : P.T, 0.f, P.Len));
		if (bOver) { if (P.Done) Dones.Add(MoveTemp(P.Done)); Playing.RemoveAt(I--); }
	}
	for (auto& F : Fits) if (F.IsValid()) F->Fit();
	for (FDGMovie& M : Movies)
		if (const float Len = M.Player && !M.bEnded && !M.Player->IsLooping() ? float(M.Player->GetDuration().GetTotalSeconds()) : 0.f; Len > 0)
		{
			// The player may jump back to the start at the end, so the clock counts too.
			const float At = M.Player->GetTime().GetTotalSeconds(); if (M.Player->IsPlaying() || M.Age > 0) M.Age += Dt; M.Age = FMath::Max(M.Age, At); if (M.Age < Len - .06f) continue;
			 M.bEnded = true; if (M.OnEnd) Dones.Add(M.OnEnd); }
	Tick1(Dt);
	for (auto& D : Dones) D();
}

// ---------------------------------------------------------------- movies
FDGMovie* UDGScreen::Movie(const TCHAR* N, const FString& File, bool bLoop, bool bChroma, TFunction<void()> OnEnd)
{
	UImage* I = W<UImage>(N); if (!I) return nullptr;
	FDGMovie* M = Movies.FindByPredicate([&](const FDGMovie& X) { return X.Image == I; });
	if (!M)
	{
		M = &Movies.AddDefaulted_GetRef(); M->Image = I;
		M->Player = NewObject<UMediaPlayer>(this); M->Player->PlayOnOpen = true;
		M->Texture = NewObject<UMediaTexture>(this); M->Texture->AutoClear = true; M->Texture->ClearColor = bChroma ? FLinearColor(0, 1, 0, 1) : FLinearColor::Black; M->Texture->NewStyleOutput = true;
		M->Texture->SetMediaPlayer(M->Player); M->Texture->UpdateResource();
		UMaterialInterface* Base = FDGAssets::Mat(bChroma ? TEXT("/Game/DG/Materials/M_DG_ChromaUI.M_DG_ChromaUI") : TEXT("/Game/DG/Materials/M_DG_MovieUI.M_DG_MovieUI"));
		M->Mat = FDGAssets::Dyn(Base, this); M->Mat->SetTextureParameterValue(TEXT("Movie"), M->Texture);
		FSlateBrush B = I->GetBrush(); B.SetResourceObject(M->Mat); B.TintColor = FLinearColor::White; I->SetBrush(B);
	}
	M->bEnded = false; M->Age = 0; M->OnEnd = MoveTemp(OnEnd);
	M->Player->SetLooping(bLoop);
	const FString F = FPaths::ConvertRelativePathToFull(FDGAssets::MovieFile(File + TEXT(".mp4")));
	if (!M->Player->OpenFile(F)) UE_LOG(LogTemp, Error, TEXT("DG: cannot open movie %s"), *F);
	if (UDGUI* U = UI()) U->MovieSound(M->Player, File.StartsWith(TEXT("Logo/"))); // all the other films have a silent track: their sounds are played by the scripts
	return M;
}
void UDGScreen::StopMovies() { for (FDGMovie& M : Movies) if (M.Player) M.Player->Close(); Movies.Reset(); }
void UDGScreen::NativeDestruct() { Super::NativeDestruct(); }
