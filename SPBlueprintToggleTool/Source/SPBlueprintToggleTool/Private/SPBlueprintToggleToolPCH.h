#pragma once

// UE 5.4 probes Clang features when newer MSVC toolchains provide the ASan headers.
#if defined(_MSC_VER) && !defined(__clang__) && !defined(__has_feature)
#define __has_feature(Feature) 0
#endif

#include "CoreMinimal.h"
