#include "DGData.h"
#include "DGAssets.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/Culture.h"
#include "Fonts/CompositeFont.h"
#include "Styling/SlateBrush.h"
#include "UObject/UnrealType.h"
#include "UObject/EnumProperty.h"
#include "UObject/TextProperty.h"
#include "Layout/Margin.h"

static FString GLang = TEXT("en");
static TMap<FString, FJObj> GJson;

FJObj FDGData::LoadJson(const FString& Rel)
{
	if (FJObj* F = GJson.Find(Rel)) return *F;
	FString S; FJObj O;
	if (FFileHelper::LoadFileToString(S, *FDGAssets::DataFile(Rel)))
	{
		TSharedRef<TJsonReader<>> R = TJsonReaderFactory<>::Create(S);
		if (!FJsonSerializer::Deserialize(R, O)) UE_LOG(LogTemp, Error, TEXT("DG: bad data file %s"), *Rel);
	}
	GJson.Add(Rel, O);
	return O;
}
FJObj FDGData::Screen(const FString& Name) { return LoadJson(TEXT("UI/") + Name + TEXT(".json")); }

// ---------------------------------------------------------------- text
static const TArray<FJVal>* Row(const FString& InTable, const FString& Key, FJObj& Doc)
{
	FString T = InTable; T.RemoveFromStart(TEXT("DA_LocalizeTextData_"));
	Doc = FDGData::LoadJson(TEXT("Text/") + T + TEXT(".json"));
	if (!Doc) return nullptr;
	const TArray<FJVal>* A = nullptr;
	Doc->GetObjectField(TEXT("rows"))->TryGetArrayField(Key, A);
	return A;
}
static int32 LangIndex(const FJObj& Doc, const FString& Code)
{
	const TArray<FJVal>& L = Doc->GetArrayField(TEXT("langs"));
	for (int32 I = 0; I < L.Num(); ++I) if (L[I]->AsString().Equals(Code, ESearchCase::IgnoreCase)) return I;
	return -1;
}
bool FDGData::HasText(const FString& Table, const FString& Key) { FJObj D; return Row(Table, Key, D) != nullptr; }
FText FDGData::Text(const FString& Table, const FString& Key)
{
	FJObj D; const TArray<FJVal>* A = Row(Table, Key, D);
	if (!A) { UE_LOG(LogTemp, Warning, TEXT("DG: no text %s/%s"), *Table, *Key); return FText::FromString(Key); }
	for (const FString& C : { GLang, FString(TEXT("en")), FString(TEXT("ja")) })
	{
		const int32 I = LangIndex(D, C);
		if (A->IsValidIndex(I) && !(*A)[I]->AsString().IsEmpty()) return FText::FromString((*A)[I]->AsString().Replace(TEXT("\r"), TEXT("")).Replace(TEXT("\\n"), TEXT("\n")));
	}
	return FText::GetEmpty();
}
const FString& FDGData::Language() { return GLang; }
void FDGData::SetLanguage(const FString& Code)
{
	GLang = Code;
	FString C = Code; // the game's codes to ones the system knows
	if (C.Equals(TEXT("zh-hans"), ESearchCase::IgnoreCase)) C = TEXT("zh-Hans");
	else if (C.Equals(TEXT("zh-hant"), ESearchCase::IgnoreCase)) C = TEXT("zh-Hant");
	FInternationalization::Get().SetCurrentLanguageAndLocale(C); // also picks the right font per language
}

// ---------------------------------------------------------------- fonts
static FFontData Face(const TCHAR* File)
{
	return FFontData(FPaths::ConvertRelativePathToFull(FDGAssets::DataFile(FString(TEXT("Fonts/")) + File + TEXT(".ttf"))), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
}
static void Sub(FStandaloneCompositeFont& F, const TCHAR* File, const TCHAR* Cultures, std::initializer_list<TPair<int32, int32>> Ranges)
{
	FCompositeSubFont& S = F.SubTypefaces.AddDefaulted_GetRef();
	S.Typeface.Fonts.Add(FTypefaceEntry(TEXT("Main"))); S.Typeface.Fonts[0].Font = Face(File);
	S.Cultures = Cultures;
	for (const auto& R : Ranges) S.CharacterRanges.Add(FInt32Range(FInt32RangeBound::Inclusive(R.Key), FInt32RangeBound::Inclusive(R.Value)));
}
static TSharedRef<FStandaloneCompositeFont> Single(const TCHAR* File)
{
	TSharedRef<FStandaloneCompositeFont> F = MakeShared<FStandaloneCompositeFont>();
	F->DefaultTypeface.Fonts.Add(FTypefaceEntry(TEXT("Main"))); F->DefaultTypeface.Fonts[0].Font = Face(File);
	return F;
}
TSharedPtr<const FCompositeFont> FDGData::Font(const FString& Path)
{
	static TMap<FString, TSharedPtr<const FCompositeFont>> Cache;
	const FString N = FPaths::GetCleanFilename(Path);
	if (auto* F = Cache.Find(N)) return *F;
	TSharedPtr<const FCompositeFont> Out;
	if (N == TEXT("Font_Main") || N == TEXT("Font_Heading"))
	{
		// Same faces, languages and character ranges as the game's own two font assets.
		const bool H = N == TEXT("Font_Heading");
		const TCHAR* Latin = H ? TEXT("NotoSerif-Black") : TEXT("Oswald-Medium");
		const TCHAR* Jp = H ? TEXT("NotoSerifJP-Black") : TEXT("ShipporiAntiqueB1-Regular");
		TSharedRef<FStandaloneCompositeFont> F = Single(Latin);
		if (!H) Sub(*F, TEXT("MinSans-SemiBold"), TEXT(""), { {0x25B6,0x25B6},{0x25C0,0x25C0} }); // arrows the other faces lack
		Sub(*F, Jp, TEXT("ja"), { {0x2000,0x206F},{0x2150,0x218F},{0x2190,0x21FF},{0x2500,0x25FF},{0x2600,0x266F},{0x2672,0x26FF},{0x3000,0x303F},{0x3040,0x309F},{0x30A0,0x30FF},{0x31F0,0x31FF},{0x3400,0x4DBF},{0x4E00,0x9FFF},{0xF900,0xFAFF},{0xFF00,0xFFEF} });
		Sub(*F, H ? TEXT("NotoSerifSC-Black") : TEXT("MiSans-Demibold"), TEXT("zh-Hans"), { {0x2000,0x206F},{0x3000,0x303F},{0x4E00,0x9FFF},{0xFF00,0xFFEF} });
		Sub(*F, Latin, TEXT("en"), { {0x0000,0x00FF} });
		Sub(*F, H ? TEXT("NotoSerifTC-Black") : TEXT("MiSansTC-Demibold"), TEXT("zh-Hant"), { {0x2000,0x206F},{0x3000,0x303F},{0x4E00,0x9FFF},{0xFF00,0xFFEF} });
		Sub(*F, H ? TEXT("NotoSerifKR-Black") : TEXT("MinSans-SemiBold"), TEXT(""), { {0x1100,0x11FF},{0x3130,0x318F},{0xA960,0xA97F},{0xAC00,0xD7AF},{0xD7B0,0xD7FF} });
		Sub(*F, H ? TEXT("NotoSerifThai-Black") : TEXT("MiSansThai-Demibold"), TEXT(""), { {0x0E00,0x0E7F} });
		if (!H)
		{
			Sub(*F, TEXT("NotoSansSymbols"), TEXT(""), { {0x2670,0x2671} });
			Sub(*F, TEXT("NotoEmoji"), TEXT(""), { {0x1F300,0x1FAFF} });
			Sub(*F, TEXT("NotoSerifTibetan"), TEXT(""), { {0x0F00,0x0FFF} });
		}
		// Language names are shown in their own script whatever the language: fall back to the Japanese, then the Chinese face.
		Sub(*F, Jp, TEXT(""), { {0x2190,0x21FF},{0x2500,0x266F},{0x3000,0x30FF},{0x3400,0x4DBF},{0x4E00,0x9FFF},{0xFF00,0xFFEF} });
		F->FallbackTypeface.Typeface.Fonts.Add(FTypefaceEntry(TEXT("Main"))); F->FallbackTypeface.Typeface.Fonts[0].Font = Face(TEXT("MiSans-Demibold"));
		Out = F;
	}
	else
	{
		FString File = N; File.RemoveFromEnd(TEXT("_Font"));
		Out = Single(*File);
	}
	Cache.Add(N, Out);
	return Out;
}

// ---------------------------------------------------------------- assets
UObject* FDGData::Asset(const FString& In, bool bQuiet)
{
	FString P = In; int32 Dot; if (P.FindLastChar('.', Dot)) P.LeftInline(Dot);
	static TMap<FString, FString> Known;
	FString Safe; for (TCHAR C : P) Safe.AppendChar(FChar::IsAlnum(C) || C == '_' || C == '/' ? C : '_');
	auto Try = [](const FString& S) -> UObject* { if (FDGAssets::On()) if (UObject* O = FDGAssets::Resolve(S)) return O; UObject* O = LoadObject<UObject>(nullptr, *(S + TEXT(".") + FPaths::GetCleanFilename(S)), nullptr, LOAD_NoWarn | LOAD_Quiet); if (UMaterialInterface* M = Cast<UMaterialInterface>(O)) return FDGAssets::Fix(M); return O; }; // a material may show original pictures through its parent
	if (FString* K = Known.Find(Safe)) return K->IsEmpty() ? nullptr : Try(*K);
	FString NoSprite = Safe; NoSprite.RemoveFromEnd(TEXT("_Sprite"));
	for (const FString& S : { Safe, NoSprite, Safe + TEXT("_0"), Safe + TEXT("_20260416") })
		if (UObject* O = Try(S)) { Known.Add(Safe, S); return O; }
	Known.Add(Safe, FString());
	if (!bQuiet) UE_LOG(LogTemp, Warning, TEXT("DG: no asset %s"), *In);
	return nullptr;
}

// ---------------------------------------------------------------- properties from JSON
FText FDGData::TextOf(const FJVal& V, FString* Table, FString* Key)
{
	const FJObj* O;
	if (!V) return FText::GetEmpty();
	if (!V->TryGetObject(O)) { FString S; V->TryGetString(S); return FText::FromString(S); }
	FString T, K, S;
	if ((*O)->TryGetStringField(TEXT("table"), T) && (*O)->TryGetStringField(TEXT("key"), K))
	{
		T.RemoveFromStart(TEXT("DA_LocalizeTextData_"));
		if (Table) *Table = T; if (Key) *Key = K;
		return Text(T, K);
	}
	if ((*O)->TryGetStringField(TEXT("src"), S) || (*O)->TryGetStringField(TEXT("inv"), S)) return FText::FromString(S);
	return FText::GetEmpty();
}

void FDGData::SetProp(FProperty* P, void* D, const FJVal& V)
{
	if (!V.IsValid() || V->IsNull()) return;
	const bool bZero = V->Type == EJson::Number && V->AsNumber() == 0.0; // the files write "all zero" as 0
	if (FBoolProperty* B = CastField<FBoolProperty>(P)) { bool b = false; if (!V->TryGetBool(b)) b = V->AsNumber() != 0.0; B->SetPropertyValue(D, b); return; }
	if (FEnumProperty* E = CastField<FEnumProperty>(P)) { E->GetUnderlyingProperty()->SetIntPropertyValue(D, (int64)V->AsNumber()); return; }
	if (FNumericProperty* N = CastField<FNumericProperty>(P))
	{
		double X = 0; if (!V->TryGetNumber(X)) return;
		if (N->IsFloatingPoint()) N->SetFloatingPointPropertyValue(D, X); else N->SetIntPropertyValue(D, (int64)X);
		return;
	}
	if (FTextProperty* T = CastField<FTextProperty>(P)) { T->SetPropertyValue(D, TextOf(V)); return; }
	if (FStrProperty* S = CastField<FStrProperty>(P)) { FString X; if (V->TryGetString(X)) S->SetPropertyValue(D, X); return; }
	if (FNameProperty* NP = CastField<FNameProperty>(P)) { FString X; if (V->TryGetString(X)) NP->SetPropertyValue(D, FName(*X)); return; }
	if (FObjectPropertyBase* O = CastField<FObjectPropertyBase>(P))
	{
		if (CastField<FClassProperty>(P)) return;
		FString X;
		if (bZero) O->SetObjectPropertyValue(D, nullptr);
		else if (V->TryGetString(X) && X.StartsWith(TEXT("/Game/"))) if (UObject* A = Asset(X)) if (A->IsA(O->PropertyClass)) O->SetObjectPropertyValue(D, A);
		return;
	}
	if (FArrayProperty* A = CastField<FArrayProperty>(P))
	{
		const TArray<FJVal>* L; if (!V->TryGetArray(L)) return;
		FScriptArrayHelper H(A, D); H.Resize(L->Num());
		for (int32 I = 0; I < L->Num(); ++I) SetProp(A->Inner, H.GetRawPtr(I), (*L)[I]);
		return;
	}
	if (FStructProperty* S = CastField<FStructProperty>(P))
	{
		const FName N = S->Struct->GetFName();
		const FJObj* O; const TArray<FJVal>* L;
		if (V->TryGetObject(O))
		{
			Apply(S->Struct, D, *O);
			if (N == TEXT("SlateFontInfo"))
			{
				FString F; FSlateFontInfo& I = *(FSlateFontInfo*)D;
				if ((*O)->TryGetStringField(TEXT("FontObject"), F)) { I.FontObject = nullptr; I.CompositeFont = Font(F); }
				// The glow material of the original lettering, drawn as an outline of the same colour.
				if ((*O)->TryGetStringField(TEXT("FontMaterial"), F) && F.Contains(TEXT("FontGlow_Outline")))
				{
					const bool bBelt = F.EndsWith(TEXT("BlackBelt")); I.FontMaterial = nullptr; I.bMaterialIsStencil = false; I.OutlineSettings.OutlineMaterial = nullptr;
					I.OutlineSettings.OutlineSize = bBelt ? 3 : 4; I.OutlineSettings.OutlineColor = bBelt ? FLinearColor(.182f, .238f, .249f, .6f) : FLinearColor(0, 0, 0, .85f);
				}
				// The layouts ask for "Default" where the font has no such face; the game then shows the first one.
				if (I.CompositeFont && !I.CompositeFont->DefaultTypeface.Fonts.ContainsByPredicate([&](const FTypefaceEntry& E) { return E.Name == I.TypefaceFontName; })) I.TypefaceFontName = TEXT("Main");
			}
		}
		else if (V->TryGetArray(L))
		{
			auto X = [&](int32 I, double Def = 0) { return L->IsValidIndex(I) ? (*L)[I]->AsNumber() : Def; };
			if (N == NAME_Vector2D) *(FVector2D*)D = FVector2D(X(0), X(1));
			else if (N == TEXT("Vector2f") || N == TEXT("DeprecateSlateVector2D")) { ((float*)D)[0] = X(0); ((float*)D)[1] = X(1); }
			else if (N == NAME_Vector) *(FVector*)D = FVector(X(0), X(1), X(2));
			else if (N == NAME_Vector4) *(FVector4*)D = FVector4(X(0), X(1), X(2), X(3));
			else if (N == NAME_LinearColor) *(FLinearColor*)D = FLinearColor(X(0), X(1), X(2), X(3, 1));
			else if (N == NAME_IntPoint) *(FIntPoint*)D = FIntPoint(X(0), X(1));
			else UE_LOG(LogTemp, Warning, TEXT("DG: cannot set %s from a list"), *N.ToString());
		}
		else if (bZero)
		{
			S->Struct->DestroyStruct(D); S->Struct->InitializeStruct(D);
			for (TFieldIterator<FProperty> It(S->Struct); It; ++It) // zero its simple parts
				if (CastField<FNumericProperty>(*It) || CastField<FBoolProperty>(*It) || CastField<FEnumProperty>(*It) || CastField<FStructProperty>(*It)) SetProp(*It, It->ContainerPtrToValuePtr<void>(D), V);
			if (N == NAME_LinearColor) *(FLinearColor*)D = FLinearColor(0, 0, 0, 0);
			else if (N == NAME_Vector2D) *(FVector2D*)D = FVector2D::ZeroVector;
			else if (N == NAME_Vector4) *(FVector4*)D = FVector4(0, 0, 0, 0);
			else if (N == NAME_Vector) *(FVector*)D = FVector::ZeroVector;
		}
	}
}

void FDGData::Apply(UStruct* Type, void* Data, const FJObj& Props, const TSet<FString>* Skip)
{
	if (!Props) return;
	for (const auto& KV : Props->Values)
	{
		const FString Key(*KV.Key);
		if (Skip && Skip->Contains(Key)) continue;
		if (FProperty* P = Type->FindPropertyByName(FName(*Key))) SetProp(P, P->ContainerPtrToValuePtr<void>(Data), KV.Value);
	}
}
