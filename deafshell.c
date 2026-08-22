#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <setjmp.h>
#include <signal.h>

#define INPUT_SIZE 256
#define MAX_ARGS (INPUT_SIZE / 2 + 1)
#define MAX_CMDS (MAX_ARGS / 2 + 1)
#define PATH_MAX 256
#define EXPANDED_SIZE 4096

typedef struct {
    char* name;
    int (*fn)(char** args);
} Builtin;

typedef struct {
    char* name;
    char* definition;
} Alias;

int tokenize(char* input, char** args, int max_args);
char* meta_token(char* p, int* len);
void expand_aliases(char* input, char* out, size_t out_size);
char* expand_tilde(char* path, char* buf, size_t size);
int cd(char* directory);
int builtin_cd(char** args);
int builtin_updir(char** args);
int builtin_exit(char** args);
void shorten_pwd(char* pwd);
void prompt();
int redirect(char** args);
int execute(char** args);
void interrupt(int sig);

jmp_buf jbuf;

Builtin builtins[] = {
    {"cd", builtin_cd},
    {"..", builtin_updir},
    {"exit", builtin_exit},
    {NULL, NULL}
};

Alias aliases[] = {
    {"vi", "nvim"},
    {"lg", "lazygit"},
    {"nf", "fastfetch"},
    {"rebuild", "sudo nix flake update --flake ~/dotfiles && sudo nixos-rebuild switch --flake ~/dotfiles"},
    {NULL, NULL}
};

int main() {
    char input[INPUT_SIZE];
    char expanded_input[EXPANDED_SIZE];
    char* args[MAX_ARGS];
    char expanded[MAX_ARGS][PATH_MAX];
    char** cmds[MAX_CMDS];
    Builtin* b;
    int handled;
    int num_cmds;
    int status;
    int i, j, k;

    __sysv_signal(SIGINT, interrupt);
    do {
        if (setjmp(jbuf) != 0) {
            __sysv_signal(SIGINT, interrupt);
            printf("\n");
        }
        prompt();
        if (fgets(input, INPUT_SIZE, stdin) == NULL) {
            break;
        }

        expand_aliases(input, expanded_input, sizeof(expanded_input));
        i = tokenize(expanded_input, args, MAX_ARGS);

        if (args[0] == NULL) {
            continue;
        }

        for (j = 0; j < i; j++) {
            args[j] = expand_tilde(args[j], expanded[j], PATH_MAX);
        }

        num_cmds = 1;
        cmds[0] = args;
        for (j = 0; args[j] != NULL; j++) {
            if (strcmp(args[j], "&&") == 0) {
                args[j] = NULL;
                if (num_cmds < MAX_CMDS) {
                    cmds[num_cmds++] = &args[j + 1];
                }
            }
        }

        status = 0;
        for (k = 0; k < num_cmds && status == 0; k++) {
            if (cmds[k][0] == NULL) {
                continue;
            }

            handled = 0;
            for (b = builtins; b->name != NULL; b++) {
                if (strcmp(cmds[k][0], b->name) == 0) {
                    status = b->fn(cmds[k]);
                    handled = 1;
                    break;
                }
            }
            if (!handled) {
                status = execute(cmds[k]);
            }
        }
    } while (strlen(input) != 0);
}

char* meta_token(char* p, int* len) {
    if (p[0] == '&' && p[1] == '&') {
        *len = 2;
        return "&&";
    }
    if (p[0] == '<' || p[0] == '>' || p[0] == '|') {
        *len = 1;
        return p[0] == '<' ? "<" : p[0] == '>' ? ">" : "|";
    }
    *len = 0;
    return NULL;
}

int tokenize(char* input, char** args, int max_args) {
    int i = 0;
    int len;
    char* p = input;
    char* tok;

    while (i < max_args - 1) {
        while (*p == ' ' || *p == '\t' || *p == '\n') {
            p++;
        }
        if (*p == '\0') {
            break;
        }

        tok = meta_token(p, &len);
        if (tok != NULL) {
            args[i++] = tok;
            p += len;
            continue;
        }

        args[i++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n' &&
               meta_token(p, &len) == NULL) {
            p++;
        }

        if (*p == '\0') {
            break;
        }

        tok = meta_token(p, &len);
        *p = '\0';
        p += tok != NULL ? len : 1;

        if (tok != NULL && i < max_args - 1) {
            args[i++] = tok;
        }
    }

    args[i] = NULL;
    return i;
}

void expand_aliases(char* input, char* out, size_t out_size) {
    char* p = input;
    char* o = out;
    char* oend = out + out_size - 1;
    char word[PATH_MAX];
    int wlen;
    char* rep;
    Alias* a;

    while (*p != '\0' && o < oend) {
        if (*p == ' ' || *p == '\t' || *p == '\n' || strchr("<>|&", *p) != NULL) {
            *o++ = *p++;
            continue;
        }

        wlen = 0;
        while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n' &&
               strchr("<>|&", *p) == NULL && wlen < (int)sizeof(word) - 1) {
            word[wlen++] = *p++;
        }
        word[wlen] = '\0';

        rep = word;
        for (a = aliases; a->name != NULL; a++) {
            if (strcmp(word, a->name) == 0) {
                rep = a->definition;
                break;
            }
        }

        while (*rep != '\0' && o < oend) {
            *o++ = *rep++;
        }
    }
    *o = '\0';
}

char* expand_tilde(char* path, char* buf, size_t size) {
    if (path == NULL || path[0] != '~') {
        return path;
    }
    char* home = getenv("HOME");
    strcpy(buf, home);
    strcat(buf, path + 1);
    return buf;
}

int cd(char* directory) {
    char *home = getenv("HOME");
    if (directory == NULL) {
        return chdir(home);
    }

    if (chdir(directory) == -1) {
        fprintf(stderr, "cd: %s: No such directory found.\n", directory);
        return -1;
    }
    return 0;
}

int builtin_cd(char** args) {
    return cd(args[1]);
}

int builtin_updir(char** args) {
    return cd(args[0]);
}

int builtin_exit(char** args) {
    printf("\nbye bye o/\n");
    exit(0);
}

void shorten_pwd(char* pwd) {
    char buf[PATH_MAX];
    char* parts[PATH_MAX / 2];
    char* tok;
    int n = 0;

    if (strncmp(pwd, "/home/", 6) == 0) {
        strcpy(buf, "~/");
        strcat(buf, pwd + 6);
        strcpy(pwd, buf);
    }

    strncpy(buf, pwd, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    tok = strtok(buf, "/");
    while (tok != NULL && n < (int)(sizeof(parts) / sizeof(parts[0]))) {
        parts[n++] = tok;
        tok = strtok(NULL, "/");
    }

    if (n <= 3) {
        return;
    }

    strcpy(pwd, "…/");
    strcat(pwd, parts[n - 3]);
    strcat(pwd, "/");
    strcat(pwd, parts[n - 2]);
    strcat(pwd, "/");
    strcat(pwd, parts[n - 1]);
}

void prompt() {
    char* user = getenv("USER");
    char pwd[PATH_MAX];
    getcwd(pwd, sizeof(pwd));
    shorten_pwd(pwd);
    printf("\n╭╴%s @ %s\n╰─> ", user, pwd);
}

int redirect(char** args) {
    int i = 0;
    while (args[i] != NULL) {
        if (strcmp(args[i], "<") != 0 && strcmp(args[i], ">") != 0) {
            i++;
            continue;
        }

        int is_input = (args[i][0] == '<');
        char* path = args[i + 1];
        if (path == NULL) {
            fprintf(stderr, "syntax error: expected filename after '%s'\n", args[i]);
            return -1;
        }

        int fd;
        if (is_input) {
            fd = open(path, O_RDONLY);
        } else {
            fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        }
        if (fd == -1) {
            perror(path);
            return -1;
        }

        if (dup2(fd, is_input ? STDIN_FILENO : STDOUT_FILENO) == -1) {
            perror("dup2");
            close(fd);
            return -1;
        }
        close(fd);

        int j = i;
        while (args[j + 2] != NULL) {
            args[j] = args[j + 2];
            j++;
        }
        args[j] = NULL;
    }
    return 0;
}

int execute(char** args) {
    char** cmds[MAX_CMDS];
    pid_t pids[MAX_CMDS];
    int num_cmds = 1;
    int in_fd = STDIN_FILENO;
    int pipefd[2];
    int status = 0;
    int i;

    cmds[0] = args;
    for (i = 0; args[i] != NULL; i++) {
        if (strcmp(args[i], "|") == 0) {
            args[i] = NULL;
            if (num_cmds < MAX_CMDS) {
                cmds[num_cmds++] = &args[i + 1];
            }
        }
    }

    for (i = 0; i < num_cmds; i++) {
        int has_next = (i < num_cmds - 1);
        if (has_next && pipe(pipefd) == -1) {
            perror("pipe");
            return -1;
        }

        pid_t pid = fork();
        if (pid == -1) {
            perror("fork");
            return -1;
        }
        if (pid == 0) {
            signal(SIGINT, SIG_DFL);
            if (in_fd != STDIN_FILENO) {
                dup2(in_fd, STDIN_FILENO);
                close(in_fd);
            }
            if (has_next) {
                close(pipefd[0]);
                dup2(pipefd[1], STDOUT_FILENO);
                close(pipefd[1]);
            }
            if (redirect(cmds[i]) == -1) {
                exit(1);
            }
            execvp(cmds[i][0], cmds[i]);
            perror(cmds[i][0]);
            exit(1);
        }

        pids[i] = pid;
        if (in_fd != STDIN_FILENO) {
            close(in_fd);
        }
        if (has_next) {
            close(pipefd[1]);
            in_fd = pipefd[0];
        } else {
            in_fd = STDIN_FILENO;
        }
    }

    __sysv_signal(SIGINT, SIG_IGN);
    for (i = 0; i < num_cmds; i++) {
        waitpid(pids[i], &status, 0);
    }
    __sysv_signal(SIGINT, interrupt);
    return status;
}

void interrupt(int sig) {
    longjmp(jbuf, 1);
}
