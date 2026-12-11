#ifndef __SCENE_TABLE_H__
#define __SCENE_TABLE_H__

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "../lib/onedraw.h"

#define ODSCENE_MAX_NUMS (512)
#define ODSCENE_MAX_COLORS (2)
#define ODSCENE_MAX_STRINGS (2)

// Ink bounding box of a rendered scene, in canvas units (the header emit rewrites
// every position relative to its min corner so the drawing can be placed anywhere)
typedef struct odscene_bbox
{
    float min_x, min_y;
} odscene_bbox;

// Parsed arguments of one command, in the order the command's pattern lists them.
// nums points at packed storage owned by the scene memory, strings are NUL-terminated copies
// owned by the scene memory as well (released with it, never individually)
typedef struct odscene_args
{
    float* nums;
    uint32_t num_count;
    uint32_t color_count;
    uint32_t colors[ODSCENE_MAX_COLORS];
    uint32_t string_count;
    const char* strings[ODSCENE_MAX_STRINGS];
    uint32_t string_lens[ODSCENE_MAX_STRINGS];
    uint32_t bool_count;
    bool bools[1];
} odscene_args;

typedef struct odscene_cmddef
{
    const char* name;
    // argument types in order : n umber, c olor, s tring, f ont name, b ool,
    // V ertex run (a variable even run of numbers, polygon only : the number
    // following the run belongs to the next 'n' of the pattern)
    const char* pattern;
    void (*dispatch)(struct onedraw* r, const odscene_args* args);
    void (*emit)(FILE* f, const odscene_args* args, const odscene_bbox* bbox);
    const char* args_doc;
    const char* schema;
} odscene_cmddef;

extern const odscene_cmddef odscene_cmds[];
extern const uint32_t odscene_cmd_count;

// Returns NULL when the name is not a command
const odscene_cmddef* odscene_find_cmd(const char* name, uint32_t len);

// Returns false when the name is not one of regular/bold/italic/mono
bool odscene_font_from_name(const char* name, uint32_t len, od_font* font);

// Prints the JSON/command reference (the text to paste into an LLM prompt)
void odscene_print_schema(FILE* f);

#endif
