#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"
#include "UObject/WeakObjectPtr.h"

class USPToggleGraphNode_Part;

// Details panel of a part node: lists the preview mesh's material slots as checkboxes so the
// user picks Material IDs by name instead of typing indices.
class FSPToggleGraphPartDetails : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:
	TWeakObjectPtr<USPToggleGraphNode_Part> Node;
};
