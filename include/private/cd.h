// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "loader.h"

FILE* openCdFile(const char* device, const char* path, bool external);
bool prepareCdBoot(const char* device, struct Layout* layout);
