// SPDX-License-Identifier: MPL-2.0
#pragma once

// Host fixture for the resource calls used by the 68k loader.
typedef void* APTR;
typedef const unsigned char* CONST_STRPTR;

APTR DT_OpenKey(CONST_STRPTR path);
void DT_CloseKey(APTR key);
APTR DT_GetParent(APTR key);
#define DT_GetChild(key, previous) getChild(DeviceTreeBase, key, previous)
APTR getChild(APTR base, APTR key, APTR previous);
APTR DT_GetProperty(APTR key, APTR previous);
CONST_STRPTR DT_GetKeyName(APTR key);
CONST_STRPTR DT_GetPropName(APTR property);
const void* DT_GetPropValue(APTR property);
unsigned DT_GetPropLen(APTR property);
