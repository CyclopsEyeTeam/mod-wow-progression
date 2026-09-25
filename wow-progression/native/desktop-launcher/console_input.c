/* Do not echo piped console commands through readline into the service journal.
 * Interactive terminals retain readline's normal behavior. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <dlfcn.h>
char *readline(const char *prompt) {
    if (isatty(STDIN_FILENO)) {
        char *(*original)(const char *) = dlsym(RTLD_NEXT, "readline");
        return original ? original(prompt) : NULL;
    }
    char *line = NULL; size_t size = 0;
    ssize_t length = getline(&line, &size, stdin);
    if (length < 0) { free(line); return NULL; }
    while (length && (line[length-1]=='\n' || line[length-1]=='\r')) line[--length]=0;
    return line;
}
