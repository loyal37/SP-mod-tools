#include "SPTextureParameterMenu.h"

#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "SPTextureParameterMenu"

namespace SPTextureParameterMenu
{
	const TArray<FString>& Presets()
	{
		// Keep the spelling and order shown in the material instance editor.
		static const TArray<FString> Names = {
			TEXT("BaseMap"), TEXT("Lighting Blend Mask"), TEXT("MRA Map"), TEXT("NormalMap"), TEXT("Wet Mask")
		};
		return Names;
	}

	TArray<FName> OtherShared(const TArray<FName>& Shared)
	{
		// Hide legacy suggestions without rewriting existing nodes or restricting manual input.
		TSet<FName> Seen = { TEXT("BaseColor"), TEXT("LightMap"), TEXT("ID_Tex") };
		for (const FString& Preset : Presets())
		{
			Seen.Add(FName(*Preset));
		}
		TArray<FName> Extras;
		for (const FName Name : Shared)
		{
			if (!Name.IsNone() && !Seen.Contains(Name))
			{
				Extras.Add(Name);
				Seen.Add(Name);
			}
		}
		return Extras;
	}

	TSharedRef<SWidget> Make(const TArray<FName>& Shared, const FString& Selected, TFunction<void(const FString&)> OnPicked)
	{
		FMenuBuilder Menu(true, nullptr, nullptr, false, &FAppStyle::Get(), false);
		const FName Current(*Selected);
		auto AddParameter = [&](const FString& Name)
		{
			const FName Parameter(*Name);
			const FText Hint = Shared.Contains(Parameter)
				? LOCTEXT("SharedHint", "Available on all connected target materials.")
				: LOCTEXT("PresetHint", "Check that every target material has this texture parameter.");
			Menu.AddMenuEntry(FText::FromString(Name), Hint, FSlateIcon(),
				FUIAction(
					FExecuteAction::CreateLambda([OnPicked, Name]() { OnPicked(Name); }),
					FCanExecuteAction(),
					FIsActionChecked::CreateLambda([Parameter, Current]() { return Parameter == Current; })),
				NAME_None, EUserInterfaceActionType::RadioButton);
		};

		Menu.BeginSection(TEXT("Presets"), LOCTEXT("Presets", "Common parameters"));
		for (const FString& Name : Presets())
		{
			AddParameter(Name);
		}
		Menu.EndSection();

		const TArray<FName> Extras = OtherShared(Shared);
		if (!Extras.IsEmpty())
		{
			Menu.BeginSection(TEXT("Shared"), LOCTEXT("Shared", "Other shared parameters"));
			for (const FName Name : Extras)
			{
				AddParameter(Name.ToString());
			}
			Menu.EndSection();
		}
		return Menu.MakeWidget();
	}
}

#undef LOCTEXT_NAMESPACE
