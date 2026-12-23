#include "../parse.h"

void (*parse_prompt_hook)(void) = 0;
void (*parse_comment_hook)(const struct location*, const char*, size_t) = 0;
size_t (*parse_list_begin_hook)(void) = 0;
void (*parse_list_item_hook)(const union node*, size_t) = 0;
void (*parse_list_end_hook)(const union node*, size_t) = 0;
void (*parse_exit_hook)(int) = 0;
int parse_aborted;
unsigned parse_errtok, parse_errexp, parse_errline, parse_errcol;
