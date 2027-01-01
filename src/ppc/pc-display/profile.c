// SPDX-License-Identifier: MPL-2.0
// Diagnostic module selected explicitly by the PC-only KickLayout.
#include <stddef.h>
#include <exec/exec.h>
#include <expansion/expansion.h>
#include <interfaces/exec.h>
#include <interfaces/utility.h>
#include <interfaces/expansion.h>

static struct UtilityIFace* utility;
static ULONG (*previous)(struct ExpansionIFace*, const struct TagItem*);
static const char* original;
static char* filtered;

static int absent(const char* word, size_t length)
{
    static const char* const unavailable[] = {
        "classic.ocs", "classic.ecs", "classic.aga", "classic.customchips"
    };

    for (unsigned i = 0; i < sizeof(unavailable) / sizeof(*unavailable); ++i) {
        const char* token = unavailable[i];
        size_t n = 0;

        while (n < length && token[n] && word[n] == token[n]) {
            ++n;
        }

        if (n == length && !token[n]) {
            return 1;
        }
    }

    return 0;
}

static void filter(const char* input, char* output)
{
    char* start = output;

    while (*input) {
        if (*input == ' ') {
            ++input;
            continue;
        }

        const char* word = input;
        while (*input && *input != ' ') {
            ++input;
        }

        if (!absent(word, input - word)) {
            if (start != output) {
                *output++ = ' ';
            }
            while (word < input) {
                *output++ = *word++;
            }
        }
    }
    *output = 0;
}

static ULONG machineInfo(struct ExpansionIFace* self, const struct TagItem* tags)
{
    ULONG count = previous(self, tags);
    struct TagItem* cursor = (struct TagItem*)tags;
    struct TagItem* item;

    while ((item = utility->NextTagItem(&cursor))) {
        if (item->ti_Tag == GMIT_Extensions && item->ti_Data) {
            const char** result = (const char**)item->ti_Data;
            if (*result == original) {
                *result = filtered;
            }
        }
    }

    return count;
}

static APTR start(APTR base, BPTR seglist, struct ExecBase* sys)
{
    (void)base;
    (void)seglist;
    struct ExecIFace* exec = (struct ExecIFace*)sys->MainInterface;
    if (previous) {
        return filtered;
    }

    struct Library* expansion = exec->OpenLibrary("expansion.library", 50);
    if (!expansion) {
        return NULL;
    }

    struct ExpansionIFace* iface = (struct ExpansionIFace*)exec->GetInterface(expansion, "main", 1, NULL);
    if (iface && iface->GetMachineInfoTags(GMIT_Extensions, &original, TAG_DONE) && original) {
        struct Library* lib = exec->OpenLibrary("utility.library", 50);
        if (lib) {
            utility = (struct UtilityIFace*)exec->GetInterface(lib, "main", 1, NULL);
            if (utility) {
                size_t size = 1;
                while (original[size - 1]) {
                    ++size;
                }

                filtered = exec->AllocVecTags(size, TAG_DONE);
                if (filtered) {
                    filter(original, filtered);
                    previous = (void*)exec->SetMethod((struct Interface*)iface,
                        offsetof(struct ExpansionIFace, GetMachineInfo), (APTR)machineInfo);

                    if (previous) {
                        return filtered;
                    }

                    exec->FreeVec(filtered);
                }
                exec->DropInterface((struct Interface*)utility);
            }
            exec->CloseLibrary(lib);
        }
    }

    if (iface) {
        exec->DropInterface((struct Interface*)iface);
    }
    exec->CloseLibrary(expansion);
    return NULL;
}

const struct Resident profile = {
    RTC_MATCHWORD, (struct Resident*)&profile, (APTR)(&profile + 1),
    RTF_NATIVE | RTF_COLDSTART, 1, NT_UNKNOWN, 102,
    "PC display capabilities", "PC display capabilities 1.0", (APTR)start
};
