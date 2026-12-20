#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <getopt.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum Level { DEBUG, INFO, WARN, ERROR, CRITICAL, LEVEL_COUNT };
static const char *const LEVEL_NAMES[] = {"DEBUG", "INFO", "WARN", "ERROR", "CRITICAL"};

typedef struct {
    char timestamp[21];
    int level;
    char service[64];
} Record;

typedef struct {
    char name[64];
    uint64_t count;
} ServiceCount;

typedef struct {
    uint64_t total, invalid, matched, level[LEVEL_COUNT];
    ServiceCount *services;
    size_t count, capacity;
} Summary;

static int level_index(const char *value) {
    for (int i = 0; i < LEVEL_COUNT; ++i)
        if (strcmp(value, LEVEL_NAMES[i]) == 0) return i;
    return -1;
}

static bool digit(char c) { return c >= '0' && c <= '9'; }

static unsigned number(const char *s, size_t n) {
    unsigned result = 0;
    for (size_t i = 0; i < n; ++i) result = result * 10 + (unsigned)(s[i] - '0');
    return result;
}

/* Fixed, UTC-only timestamps can be compared lexicographically after validation. */
static bool valid_timestamp(const char *s) {
    if (strlen(s) != 20 || s[4] != '-' || s[7] != '-' || s[10] != 'T' ||
        s[13] != ':' || s[16] != ':' || s[19] != 'Z') return false;
    for (size_t i = 0; i < 20; ++i) {
        if (i == 4 || i == 7 || i == 10 || i == 13 || i == 16 || i == 19) continue;
        if (!digit(s[i])) return false;
    }
    const unsigned year = number(s, 4), month = number(s + 5, 2), day = number(s + 8, 2);
    const unsigned hour = number(s + 11, 2), minute = number(s + 14, 2), second = number(s + 17, 2);
    static const unsigned days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (!year || month < 1 || month > 12 || day < 1 || hour > 23 || minute > 59 || second > 59)
        return false;
    unsigned max_day = days[month - 1];
    if (month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) ++max_day;
    return day <= max_day;
}

static bool valid_service(const char *s) {
    size_t n = strlen(s);
    if (n < 1 || n >= 64) return false;
    for (size_t i = 0; i < n; ++i) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              digit(c) || c == '-' || c == '_' || c == '.')) return false;
    }
    return true;
}

static char *next_token(char **cursor) {
    char *p = *cursor;
    while (*p == ' ' || *p == '\t') ++p;
    if (!*p) { *cursor = p; return NULL; }
    char *start = p;
    while (*p && *p != ' ' && *p != '\t') ++p;
    if (*p) *p++ = '\0';
    *cursor = p;
    return start;
}

/* Messages are deliberately not retained or displayed in reports. */
static bool parse_record(char *line, Record *record) {
    char *cursor = line;
    char *timestamp = next_token(&cursor);
    char *level = next_token(&cursor);
    char *service = next_token(&cursor);
    while (*cursor == ' ' || *cursor == '\t') ++cursor;
    if (!timestamp || !level || !service || !*cursor || !valid_timestamp(timestamp) ||
        !valid_service(service)) return false;
    int severity = level_index(level);
    if (severity < 0) return false;
    strcpy(record->timestamp, timestamp);
    strcpy(record->service, service);
    record->level = severity;
    return true;
}

static bool add_service(Summary *summary, const char *name) {
    for (size_t i = 0; i < summary->count; ++i) {
        if (strcmp(summary->services[i].name, name) == 0) {
            ++summary->services[i].count;
            return true;
        }
    }
    if (summary->count == summary->capacity) {
        if (summary->capacity > SIZE_MAX / 2 / sizeof(ServiceCount)) return false;
        size_t capacity = summary->capacity ? summary->capacity * 2 : 16;
        ServiceCount *replacement = realloc(summary->services, capacity * sizeof(*replacement));
        if (!replacement) return false;
        summary->services = replacement;
        summary->capacity = capacity;
    }
    ServiceCount *entry = &summary->services[summary->count++];
    strcpy(entry->name, name);
    entry->count = 1;
    return true;
}

static int compare_services(const void *a, const void *b) {
    const ServiceCount *left = a, *right = b;
    if (left->count < right->count) return 1;
    if (left->count > right->count) return -1;
    return strcmp(left->name, right->name);
}

static void print_summary(const Summary *summary, bool json) {
    if (json) {
        printf("{\"lines\":%" PRIu64 ",\"invalid\":%" PRIu64 ",\"matched\":%" PRIu64 ",\"levels\":{",
               summary->total, summary->invalid, summary->matched);
        for (int i = 0; i < LEVEL_COUNT; ++i)
            printf("%s\"%s\":%" PRIu64, i ? "," : "", LEVEL_NAMES[i], summary->level[i]);
        printf("},\"services\":[");
        for (size_t i = 0; i < summary->count; ++i)
            printf("%s{\"name\":\"%s\",\"count\":%" PRIu64 "}",
                   i ? "," : "", summary->services[i].name, summary->services[i].count);
        puts("]}");
        return;
    }
    printf("LOG SUMMARY\nLines read: %" PRIu64 "\nMalformed:  %" PRIu64 "\nMatched:    %" PRIu64 "\n\nBY LEVEL\n",
           summary->total, summary->invalid, summary->matched);
    for (int i = 0; i < LEVEL_COUNT; ++i)
        printf("%-8s %" PRIu64 "\n", LEVEL_NAMES[i], summary->level[i]);
    puts("\nBY SERVICE");
    if (!summary->count) puts("(no matching records)");
    for (size_t i = 0; i < summary->count; ++i)
        printf("%-24s %" PRIu64 "\n", summary->services[i].name, summary->services[i].count);
}

static void usage(FILE *stream) {
    fputs("Usage: log-inspector [--min-level LEVEL] [--service NAME]\n"
          "                     [--since UTC_TIMESTAMP] [--json] [--strict] [FILE|-]\n"
          "Summarize structured UTC logs. Input defaults to standard input.\n"
          "LEVEL: DEBUG, INFO, WARN, ERROR, CRITICAL\n", stream);
}

int main(int argc, char **argv) {
    int minimum = DEBUG;
    const char *service = NULL, *since = NULL;
    bool json = false, strict = false;
    const struct option options[] = {
        {"min-level", required_argument, NULL, 'l'}, {"service", required_argument, NULL, 's'},
        {"since", required_argument, NULL, 't'}, {"json", no_argument, NULL, 'j'},
        {"strict", no_argument, NULL, 'x'}, {"help", no_argument, NULL, 'h'}, {NULL, 0, NULL, 0}
    };
    int option;
    while ((option = getopt_long(argc, argv, "l:s:t:jxh", options, NULL)) != -1) {
        switch (option) {
        case 'l':
            minimum = level_index(optarg);
            if (minimum < 0) { fputs("Invalid minimum level.\n", stderr); return 1; }
            break;
        case 's':
            if (!valid_service(optarg)) { fputs("Invalid service name.\n", stderr); return 1; }
            service = optarg; break;
        case 't':
            if (!valid_timestamp(optarg)) { fputs("Invalid UTC timestamp.\n", stderr); return 1; }
            since = optarg; break;
        case 'j': json = true; break;
        case 'x': strict = true; break;
        case 'h': usage(stdout); return 0;
        default: usage(stderr); return 1;
        }
    }
    if (argc - optind > 1) { usage(stderr); return 1; }
    FILE *input = stdin;
    if (optind < argc && strcmp(argv[optind], "-") != 0) {
        input = fopen(argv[optind], "r");
        if (!input) { perror("Unable to open log"); return 1; }
    }

    Summary summary = {0};
    char *line = NULL;
    size_t allocated = 0;
    ssize_t length;
    int status = 0;
    errno = 0;
    while ((length = getline(&line, &allocated, input)) != -1) {
        ++summary.total;
        /* Reject embedded NUL bytes and excessively large records. */
        if (length > 65536 || memchr(line, '\0', (size_t)length)) { ++summary.invalid; continue; }
        while (length && (line[length - 1] == '\n' || line[length - 1] == '\r')) line[--length] = '\0';
        Record record;
        if (!parse_record(line, &record)) { ++summary.invalid; continue; }
        if (record.level < minimum || (service && strcmp(record.service, service) != 0) ||
            (since && strcmp(record.timestamp, since) < 0)) continue;
        if (!add_service(&summary, record.service)) {
            fputs("Could not allocate service statistics.\n", stderr); status = 1; break;
        }
        ++summary.matched;
        ++summary.level[record.level];
    }
    if (ferror(input) || (!feof(input) && status == 0)) {
        fputs("Error while reading log.\n", stderr); status = 1;
    }
    free(line);
    if (input != stdin) fclose(input);
    if (status == 0) {
        if (summary.count > 1) qsort(summary.services, summary.count, sizeof(*summary.services), compare_services);
        print_summary(&summary, json);
        if (fflush(stdout) == EOF) status = 1;
        else if (strict && summary.invalid) status = 2;
    }
    free(summary.services);
    return status;
}
