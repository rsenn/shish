#include "../parse.h"

void (*parse_prompt_hook)(void) = 0;
void (*parse_exit_hook)(int) = 0;
int parse_aborted;
unsigned parse_errtok, parse_errexp, parse_errline, parse_errcol;
