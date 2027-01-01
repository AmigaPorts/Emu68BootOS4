// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "loader.h"

bool readLayoutRange(FILE* file, size_t bytes, const char* label, struct Layout* layout);
bool readIsoLayout(FILE* file, const char* path, const char* label, struct Layout* layout);
