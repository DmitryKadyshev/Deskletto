#include "ui_text.h"
#include "phrases.h"
#include <stdatomic.h>
#include <string.h>

typedef struct {
    char code[3];
    const char *lines[STR_COUNT + PH_COUNT];
} catalog_t;

static const catalog_t catalogs[UI_LANG_COUNT] = {
    [UI_LANG_EN] = {"en", {
#include "locales/en.inc"
    }},
    [UI_LANG_RU] = {"ru", {
#include "locales/ru.inc"
    }}
};

static atomic_int language = UI_LANG_EN;

void ui_set_language(ui_language_t value) {
    atomic_store(&language, (unsigned)value < UI_LANG_COUNT ? value : UI_LANG_EN);
}
ui_language_t ui_language(void) {
    return (ui_language_t)atomic_load(&language);
}
const char *ui_language_code(ui_language_t value) {
    return (unsigned)value < UI_LANG_COUNT ? catalogs[value].code : NULL;
}
ui_language_t ui_language_parse(const char *code) {
    for (unsigned i = 0; code && i < UI_LANG_COUNT; i++)
        if (!strcmp(code, catalogs[i].code)) return (ui_language_t)i;
    return UI_LANG_COUNT;
}
const char *str(str_id_t id) {
    if ((unsigned)id >= STR_COUNT) return "";
    const char *line = catalogs[ui_language()].lines[id];
    return line ? line : "";
}
const char *phrase_text(unsigned slot, ui_language_t value) {
    if (slot >= PH_COUNT || (unsigned)value >= UI_LANG_COUNT) return NULL;
    return catalogs[value].lines[STR_COUNT + slot];
}
