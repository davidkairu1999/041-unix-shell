#include "shell.h"

#include <stdio.h>
#include <string.h>

typedef enum { WORD, PIPE, INPUT, OUTPUT } TokenKind;
typedef struct { TokenKind kind; char *word; } Token;

static int fail(char *error, size_t capacity, const char *message)
{
    if (capacity != 0) (void)snprintf(error, capacity, "%s", message);
    return -1;
}

static int whitespace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

int sh_parse(const char *line, ShPipeline *out, char *error, size_t error_size)
{
    Token tokens[SH_MAX_TOKENS];
    size_t length = 0, used = 0, count = 0, i = 0;
    memset(out, 0, sizeof(*out));
    if (error_size != 0) error[0] = '\0';
    while (length <= SH_MAX_LINE && line[length] != '\0') ++length;
    if (length > SH_MAX_LINE) return fail(error, error_size, "line too long");
    while (i < length) {
        if (whitespace(line[i])) { ++i; continue; }
        if (count == SH_MAX_TOKENS) return fail(error, error_size, "too many tokens");
        if (line[i] == '|' || line[i] == '<' || line[i] == '>') {
            tokens[count].kind = line[i] == '|' ? PIPE : line[i] == '<' ? INPUT : OUTPUT;
            tokens[count++].word = NULL;
            ++i;
            continue;
        }
        if (used >= sizeof(out->storage)) return fail(error, error_size, "token storage exhausted");
        tokens[count].kind = WORD;
        tokens[count++].word = out->storage + used;
        char quote = '\0';
        while (i < length) {
            char c = line[i];
            if (quote == '\0' && (whitespace(c) || c == '|' || c == '<' || c == '>')) break;
            if (c == '\\' && quote != '\'') {
                if (++i == length) return fail(error, error_size, "trailing escape");
                c = line[i++];
            } else if (c == '\'' || c == '"') {
                if (quote == '\0') { quote = c; ++i; continue; }
                if (quote == c) { quote = '\0'; ++i; continue; }
                ++i;
            } else {
                if (quote == '\0' && (c == ';' || c == '&' || c == '$' || c == '`'))
                    return fail(error, error_size, "unsupported operator or expansion");
                ++i;
            }
            if ((unsigned char)c < 32 && c != '\t' && c != '\r' && c != '\n')
                return fail(error, error_size, "unsupported control byte");
            if (used >= sizeof(out->storage) - 1) return fail(error, error_size, "token storage exhausted");
            out->storage[used++] = c;
        }
        if (quote != '\0') return fail(error, error_size, "unterminated quote");
        if (used >= sizeof(out->storage)) return fail(error, error_size, "token storage exhausted");
        out->storage[used++] = '\0';
    }
    if (count == 0) return 0;
    out->count = 1;
    for (i = 0; i < count; ++i) {
        ShCommand *command = &out->commands[out->count - 1];
        if (tokens[i].kind == WORD) {
            if (command->argc == SH_MAX_ARGS) return fail(error, error_size, "too many arguments");
            command->argv[command->argc++] = tokens[i].word;
        } else if (tokens[i].kind == PIPE) {
            if (command->argc == 0) return fail(error, error_size, "empty pipeline command");
            if (out->count == SH_MAX_COMMANDS) return fail(error, error_size, "too many pipeline commands");
            ++out->count;
        } else {
            char **target = tokens[i].kind == INPUT ? &command->input : &command->output;
            if (*target != NULL) return fail(error, error_size, "duplicate redirection");
            if (++i == count || tokens[i].kind != WORD || tokens[i].word[0] == '\0')
                return fail(error, error_size, "redirection requires a nonempty filename");
            *target = tokens[i].word;
        }
    }
    if (out->commands[out->count - 1].argc == 0) return fail(error, error_size, "empty pipeline command");
    return 0;
}
