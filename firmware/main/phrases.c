#include "phrases.h"
#include <stdio.h>

static const phrase_entry_t entries[PH_COUNT]={
    {"WFLOS","sad","Wi-Fi is gone. I'll try to reconnect.",
     "Ой, кажется, Wi-Fi пропал. Попробую подключиться снова."},
    {"WFLOS","sad","No Wi-Fi waves, no vibes!",
     "Не чувствую радиоволн. Без вайфая нет вайба!"},
    {"WFBCK","happy","Back online! Shall we continue?",
     "Снова в сети! Продолжим?"},
    {"WFBCK","joy","The signal is back. Wi-Fi is here!",
     "Волна на месте! Вайфай вернулся."},
    {"TOKEN","confused","Oops, that's not my token.",
     "Ой-ой, а это не мой токен."},
    {"TOKEN","thinking","That token didn't work. Check your agent settings.",
     "Токен не подошёл. Проверь его в настройках агента."},
    {"PASSW","confused","That password didn't work. Please try again.",
     "Этот пароль не подходит. Попробуй ещё раз."},
    {"PASSW","sad","Wrong password. If you forgot it, open the recovery instructions.",
     "Пароль не подошёл. Если пароль забыт, открой подсказку по восстановлению."},
    {"EMPTY","confused","I couldn't hear that. Please try again.",
     "Плохо слышно. Повтори, пожалуйста."},
    {"EMPTY","thinking","I missed a few words. Could you say that again?",
     "Пара слов потерялась. Скажешь ещё раз?"},
    {"STTNA","sad","I can't recognize speech right now. Try again later.",
     "Сейчас не могу распознать речь. Попробуй чуть позже."},
    {"STTNA","confused","Speech recognition isn't responding. Let's try later.",
     "Сервис распознавания не отвечает. Давай попробуем позже."}
};

const phrase_entry_t *phrase_entry(unsigned slot) {
    return slot<PH_COUNT ? &entries[slot] : NULL;
}
const char *phrase_text(unsigned slot,bool russian) {
    const phrase_entry_t *entry=phrase_entry(slot);
    return !entry ? NULL : russian ? entry->ru : entry->en;
}
bool phrase_name(unsigned slot,bool russian,char name[13]) {
    const phrase_entry_t *entry=phrase_entry(slot);
    return entry && snprintf(name,13,"%s%s%c.KAC",entry->code,russian?"RU":"EN",'A'+slot%2)==12;
}

int phrase_choose(phrase_event_t event,unsigned ready,int previous,unsigned random) {
    if ((unsigned)event>=PH_EVENTS) return -1;
    int first=event*2;
    unsigned variants=(ready>>first)&3;
    if (variants==1 || variants==2) return first+(variants==2);
    if (previous==first || previous==first+1) return previous^1;
    return first+(random&1);
}
