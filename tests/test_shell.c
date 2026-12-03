#include "shell.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t checks;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); \
} } while (0)

static ShPipeline pipeline;
static char error[256];
static void valid(const char *text) {
    CHECK(sh_parse(text, &pipeline, error, sizeof(error)) == 0);
}
static void invalid(const char *text) {
    CHECK(sh_parse(text, &pipeline, error, sizeof(error)) == -1);
    CHECK(error[0] != '\0');
}

int main(void) {
    valid(""); CHECK(pipeline.count == 0);
    valid(" \t\r\n"); CHECK(pipeline.count == 0);
    valid("echo alpha beta");
    CHECK(pipeline.count == 1); CHECK(pipeline.commands[0].argc == 3);
    CHECK(strcmp(pipeline.commands[0].argv[1], "alpha") == 0);
    CHECK(pipeline.commands[0].argv[3] == NULL);
    valid("echo 'a b' \"c d\" e\\ f");
    CHECK(strcmp(pipeline.commands[0].argv[1], "a b") == 0);
    CHECK(strcmp(pipeline.commands[0].argv[2], "c d") == 0);
    CHECK(strcmp(pipeline.commands[0].argv[3], "e f") == 0);
    valid("echo a' b'\"c\" '' \"\"");
    CHECK(strcmp(pipeline.commands[0].argv[1], "a bc") == 0);
    CHECK(pipeline.commands[0].argc == 4);
    CHECK(strcmp(pipeline.commands[0].argv[2], "") == 0);
    CHECK(strcmp(pipeline.commands[0].argv[3], "") == 0);
    valid("echo '\\x' \"a\\ b\" \\| \\< \\> '$HOME' '`x`'");
    CHECK(strcmp(pipeline.commands[0].argv[1], "\\x") == 0);
    CHECK(strcmp(pipeline.commands[0].argv[2], "a b") == 0);
    CHECK(strcmp(pipeline.commands[0].argv[3], "|") == 0);
    CHECK(strcmp(pipeline.commands[0].argv[6], "$HOME") == 0);
    valid("< 'input file' cat >\"output file\"|cat");
    CHECK(pipeline.count == 2);
    CHECK(strcmp(pipeline.commands[0].input, "input file") == 0);
    CHECK(strcmp(pipeline.commands[0].output, "output file") == 0);
    CHECK(pipeline.commands[1].input == NULL);
    CHECK(pipeline.commands[1].output == NULL);
    const char *bad[] = {"'", "\"", "a\\", "|cat", "cat|", "cat||cat",
        "cat >", "cat <", ">file", "cat >a >b", "cat <a <b", "cat >>a",
        "cat ; cat", "cat &", "echo $HOME", "echo `x`", "cat > | cat"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) invalid(bad[i]);

    char line[SH_MAX_LINE + 64];
    memset(line, 'a', SH_MAX_LINE); line[SH_MAX_LINE] = '\0';
    valid(line); CHECK(strlen(pipeline.commands[0].argv[0]) == SH_MAX_LINE);
    line[SH_MAX_LINE] = 'a'; line[SH_MAX_LINE + 1] = '\0'; invalid(line);
    /* At the raw line boundary, adjacent operators become string terminators. */
    memset(line, 'a', SH_MAX_LINE - 4);
    memcpy(line + SH_MAX_LINE - 4, "|b|c", 5);
    valid(line); CHECK(pipeline.count == 3);
    CHECK(strlen(pipeline.commands[0].argv[0]) == SH_MAX_LINE - 4);
    CHECK(strcmp(pipeline.commands[2].argv[0], "c") == 0);
    line[0] = '\0';
    for (size_t i = 0; i < SH_MAX_ARGS; ++i) strcat(line, "a ");
    valid(line); CHECK(pipeline.commands[0].argc == SH_MAX_ARGS);
    strcat(line, "a"); invalid(line);
    strcpy(line, "a");
    for (size_t i = 1; i < SH_MAX_COMMANDS; ++i) strcat(line, "|a");
    valid(line); CHECK(pipeline.count == SH_MAX_COMMANDS);
    strcat(line, "|a"); invalid(line);
    line[0] = '\0';
    for (size_t stage = 0; stage < 5; ++stage) {
        if (stage != 0) strcat(line, "|");
        for (size_t arg = 0; arg < SH_MAX_ARGS; ++arg) strcat(line, "a ");
    }
    invalid(line); /* Token bound can fail before the pipeline bound. */
    valid("pwd"); CHECK(pipeline.count == 1); /* Recovery after every rejected input. */
    printf("parser checks: %zu passed\n", checks);
    return 0;
}
