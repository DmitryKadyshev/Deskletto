#include "phrases.h"
#include <stdio.h>

static const phrase_entry_t entries[PH_COUNT]={
    {"WFLOS", "sad"},
    {"WFLOS", "sad"},
    {"WFBCK", "happy"},
    {"WFBCK", "joy"},
    {"TOKEN", "confused"},
    {"TOKEN", "thinking"},
    {"PASSW", "confused"},
    {"PASSW", "sad"},
    {"EMPTY", "confused"},
    {"EMPTY", "thinking"},
    {"STTNA", "sad"},
    {"STTNA", "confused"},
};

const phrase_entry_t *phrase_entry(unsigned slot) {
    return slot<PH_COUNT ? &entries[slot] : NULL;
}
bool phrase_name(unsigned slot, ui_language_t language, char name[13]) {
    const phrase_entry_t *entry = phrase_entry(slot);
    const char *code = ui_language_code(language);
    if (!entry || !code) return false;
    return snprintf(name, 13, "%s%c%c%c.KAC", entry->code,
                    code[0] - 'a' + 'A', code[1] - 'a' + 'A', 'A' + slot % 2) == 12;
}

int phrase_choose(phrase_event_t event,unsigned ready,int previous,unsigned random) {
    if ((unsigned)event>=PH_EVENTS) return -1;
    int first=event*2;
    unsigned variants=(ready>>first)&3;
    if (variants==1 || variants==2) return first+(variants==2);
    if (previous==first || previous==first+1) return previous^1;
    return first+(random&1);
}
