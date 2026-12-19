#include "mcp_http.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

bool mcp_token_valid(const char *s) {
    if (!s || strlen(s) != MCP_TOKEN_LEN) return false;
    for (size_t i = 0; i < MCP_TOKEN_LEN; i++) {
        bool digit = s[i] >= '0' && s[i] <= '9';
        if (!digit && !(s[i] >= 'a' && s[i] <= 'f')) return false;
    }
    return true;
}

static bool equal_media(const char *start, const char *end, const char *media) {
    size_t n = strlen(media);
    if ((size_t)(end - start) != n) return false;
    for (size_t i = 0; i < n; i++) if (tolower((unsigned char)start[i]) != (unsigned char)media[i]) return false;
    return true;
}

static bool quality_allowed(const char *start, const char *end) {
    while (start < end) {
        if (*start++ != ';') continue;
        while (start < end && (*start == ' ' || *start == '\t')) start++;
        if (end - start >= 2 && tolower((unsigned char)start[0]) == 'q' && start[1] == '=') {
            char *tail;
            double q = strtod(start + 2, &tail);
            return tail > start + 2 && tail <= end && q > 0 && q <= 1;
        }
    }
    return true;
}

static bool media_matches(const char *p, const char *end, const char *media) {
    const char *name_end = p;
    while (name_end < end && *name_end != ';') name_end++;
    const char *trim = name_end;
    while (trim > p && (trim[-1] == ' ' || trim[-1] == '\t')) trim--;
    return equal_media(p, trim, media) && quality_allowed(name_end, end);
}

bool mcp_media_contains(const char *header, const char *media) {
    if (!header || !media) return false;
    const char *p = header;
    while (*p) {
        while (*p == ' ' || *p == '\t') p++;
        const char *end = strchr(p, ',');
        if (!end) end = p + strlen(p);
        if (media_matches(p, end, media)) return true;
        p = *end ? end + 1 : end;
    }
    return false;
}
