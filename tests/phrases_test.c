#include "phrases.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    char names[PH_COUNT*2][13];
    for (unsigned i=0;i<PH_COUNT*2;i++) {
        unsigned slot=i%PH_COUNT;
        bool ru=i>=PH_COUNT;
        assert(phrase_name(slot,ru,names[i]));
        for (unsigned j=0;j<i;j++) assert(strcmp(names[i],names[j]));
        assert(strlen(phrase_text(slot,ru))<481);
        const char *e=phrase_entry(slot)->emotion;
        assert(!strcmp(e,"sad") || !strcmp(e,"happy") || !strcmp(e,"joy") ||
               !strcmp(e,"thinking") || !strcmp(e,"confused"));
        int event=slot/2;
        assert(phrase_choose(event,0,slot,0)==(int)(slot^1));
        assert(phrase_choose(event,1u<<slot,slot,1)==(int)slot);
        assert(phrase_choose(event,PH_ALL,slot,0)==(int)(slot^1));
        assert(phrase_choose(event,PH_ALL,-1,slot)==(int)slot);
    }
    assert(!phrase_entry(PH_COUNT) && !phrase_text(PH_COUNT,true));
    assert(!phrase_name(PH_COUNT,false,names[0]) && phrase_choose(PH_EVENTS,0,-1,0)<0);
    puts("Phrases: 24 localized entries, unique FAT names and variant selection passed");
}
