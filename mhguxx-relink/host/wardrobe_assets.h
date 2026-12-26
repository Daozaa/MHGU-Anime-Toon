// SPDX-License-Identifier: MIT
#pragma once
#include "mod_native_resources.h"

#define HW_ASSET_PROVIDER "hunter-wardrobe"
#define HW_ASSET_INTERFACE "wardrobe.assets"
#define HW_ASSET_INTERFACE_ABI 1u

// Data is borrowed by the callback. The provider releases it on return.
typedef int (*HwVisitFn)(void *user,const void *bytes,uint32_t size);
typedef int (*HwVisitV2)(uint32_t index,const char *relative,HwVisitFn visit,void *user);
typedef int (*HwReadV1)(uint32_t index,const char *relative,void *dest,uint32_t capacity);
typedef struct {
    RmInterfaceHeader header;
    HwVisitV2 visit;
    HwReadV1 read;
} HwAssetService;
