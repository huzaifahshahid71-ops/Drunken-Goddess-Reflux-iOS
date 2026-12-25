#pragma once
#include "CoreMinimal.h"
#include "Sound/SoundWaveProcedural.h"
#include "DGAssets.generated.h"

class UTexture2D; class UStaticMesh; class UMaterialInterface; class UMaterialInstanceDynamic;

/** A sound made from samples in memory (from the player's own copy of the game): plays once or in a loop, and ends by itself. */
UCLASS()
class UDGPcmWave : public USoundWaveProcedural
{
	GENERATED_BODY()
public:
	TSharedPtr<TArray<int16>, ESPMode::ThreadSafe> Pcm; // interleaved, NumChannels per frame
	TSharedPtr<TArray<uint8>, ESPMode::ThreadSafe> Bink; // or the original's Bink Audio data, decoded while it plays
	TArray<FSoundWaveEnvelopeTimeData> Env; // a voice's loudness curve for Femme's mouth, worked out in the background after loading
	virtual ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& InParams) override;
	virtual bool IsPlayable() const override { return (Pcm.IsValid() && Pcm->Num() > 0) || (Bink.IsValid() && Bink->Num() > 0); }
};

/** The data pack: the original game's content, made by the importer from the player's own copy, in a folder outside the app.
    Content/Pack/Index.json (ours, shipped) says which assets come from the pack and how each is set up; a pack file is named
    after the asset's path: /Game/Bacchus/X/T_Y -> <pack>/Game/Bacchus/X/T_Y.png (.wav sounds, .glb models).
    Without a pack, everything comes from the app's own cooked content (the private build). Everything is kept once loaded. */
struct FDGAssets
{
	/** The pack folder; empty = no pack. Test switch: -DGPack=<folder>; the public app takes PackHome() when Check() finds it usable. */
	static const FString& Pack();
	static bool On() { return !Pack().IsEmpty(); }
	/** The public app (Content/Ours/public.json, written when it is packaged; test switch -DGPublic): plays only with a pack. */
	static bool Public();
	/** Where the importer puts the pack for this app: Mac ~/Library/Application Support/Reflux Player/Pack, phone <app files>/Pack. */
	static FString PackHome();
	enum class EPack : uint8 { Ok, Missing, Older, Newer, OtherDevice };
	/** Whether a folder holds a pack this app can use: made for the same asset index, with pictures for this graphics card. */
	static EPack Check(const FString& Dir);
	/** Looks for the pack again (after the player imported it while the app was open). */
	static void Refresh();
	/** An original asset from the pack (texture, sound, model, or one of our material instances with the pack's textures put in), or null when the path is not one of them. */
	static UObject* Resolve(const FString& Path);
	/** Folders of the tables and texts, and of the films: the pack's when there is one, else the app's own. */
	static FString DataDir();
	/** A file of the Data folder: this project's own copy (Content/Ours/Data) if it has one, else the pack's. */
	static FString DataFile(const FString& Rel);
	static FString MoviesDir();
	/** Mods: folders in ModsHome(), each laid out like a pack (Game/..., Data/..., Movies/...) with only the files it changes.
	    A mod file wins over the pack's. Priority: the order in Mods/order.txt (first line wins), then folder name (01_X before 02_Y);
	    a folder whose name starts with _ or . is off. Scanned once, so changing mods needs a restart. */
	static FString ModsHome();
	/** The mods that are on, by folder name, in priority order. */
	static TArray<FString> Mods();
	/** The highest-priority mod's copy of a pack-relative file, or empty when no mod has it. */
	static FString ModFile(const FString& Rel);
	/** A film by its Movies-relative path (with .mp4): a mod's copy when one has it, else the pack's. */
	static FString MovieFile(const FString& Rel);
	/** Puts the pack's models and textures into the placed models of a level (they are kept as places only in the public app). */
	static void ApplyLevel(UWorld* World);
	/** Logs what a public build would be missing (originals still taken from the app); -DGPackCheck runs it every few seconds. */
	static void CheckLeft(UWorld* World);
	/** A material with the pack's pictures put in (a filled copy, kept), or the material itself when it shows none of the original's. */
	static UMaterialInterface* Fix(UMaterialInterface* M);
	static UMaterialInterface* Mat(const TCHAR* Path);
	/** UMaterialInstanceDynamic::Create, with the pack's pictures put in. */
	static UMaterialInstanceDynamic* Dyn(UMaterialInterface* Parent, UObject* Outer, FName Name = NAME_None);
	/** Puts the pack's pictures into a dynamic material the game made (before it sets its own). */
	static UMaterialInstanceDynamic* Fill(UMaterialInstanceDynamic* D);
	/** The asset paths of one kind in the index ("tex", "snd", "mesh", "mi"). */
	static TArray<FString> Paths(const TCHAR* Kind);

	/** The low-memory mode: a phone with about 4 GB, or the choice in the test menu (0 by itself, 1 on, 2 off; -DGLow on the Mac).
	    Only LowKeep bytes of pictures are kept ready, the room's are loaded at half size, no light casts shadows. */
	static bool Low(); static int32 LowChoice;
	/** A change of scene (bAll: the phone is short of memory): lets go of pictures nothing shows any more. */
	static void Tidy(bool bAll = false);
	static FString PicturesSay();
	static UTexture2D* Texture(const FString& File, const TSharedPtr<class FJsonObject>& Setup = nullptr);
	/** A glTF model; its material slots are named as in the file. With bCollide, it can be walked on and hit (complex collision cooked here). */
	static UStaticMesh* Mesh(const FString& File, bool bCollide = true, const TArray<UMaterialInterface*>& Mats = {});
	/** A WAV file (16-bit PCM). */
	static USoundWave* Sound(const FString& File, bool bLoop = false);
};
