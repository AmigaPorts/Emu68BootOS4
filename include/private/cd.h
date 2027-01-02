// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "loader.h"

FILE* openCdLayout(const char* device, const char* path, bool* external);
FILE* openCdFile(const char* device, const char* path, bool external);
bool prepareCdBoot(const char* device, struct Layout* layout);

#ifdef ENABLE_PPC_HANDOFF
bool checkCdHardware(const struct Layout* layout);
#endif
