#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>

#define INPUT_SIZE 256
#define MAX_ARGS (INPUT_SIZE / 2 + 1)
#define PATH_MAX 256

typedef struct {
    char* name;
    int (*fn)(char** args);
} Builtin;

typedef struct {
    char* name;
    char* definition;
} Alias;

int tokenize(char* input, char** args, int max_args);
char* substitute(char* part, char* buf, size_t size);
char* expand_tilde(char* path, char* buf, size_t size);
int cd(char* directory);
int builtin_cd(char** args);
int builtin_updir(char** args);
int builtin_exit(char** args);
void shorten_pwd(char* pwd);
void prompt();
int redirect(char** args);
int execute(char** args);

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
    char* args[MAX_ARGS];
    char expanded[MAX_ARGS][PATH_MAX];
    Builtin* b;
    int handled;
    int i, j;
    do {
        prompt();
        if (fgets(input, INPUT_SIZE, stdin) == NULL) {
            break;
        }

        i = tokenize(input, args, MAX_ARGS);

        if (args[0] == NULL) {
            continue;
        }

        for (j = 0; j < i; j++) {
            args[j] = substitute(args[j], expanded[j], PATH_MAX);
        }

        handled = 0;
        for (b = builtins; b->name != NULL; b++) {
            if (strcmp(args[0], b->name) == 0) {
                b->fn(args);
                handled = 1;
                break;
            }
        }
        if (!handled) {
            execute(args);
        }
    } while (strlen(input) != 0);
}

int tokenize(char* input, char** args, int max_args) {
    int i = 0;
    char* p = input;

    while (i < max_args - 1) {
        while (*p == ' ' || *p == '\t' || *p == '\n') {
            p++;
        }
        if (*p == '\0') {
            break;
        }

        if (*p == '<' || *p == '>') {
            args[i++] = (*p == '<') ? "<" : ">";
            p++;
            continue;
        }

        args[i++] = p;
        while (*p != '\0' && *p != ' ' && *p != '\t' && *p != '\n' &&
               *p != '<' && *p != '>') {
            p++;
        }

        if (*p == '\0') {
            break;
        }

        char op = *p;
        *p = '\0';
        p++;

        if ((op == '<' || op == '>') && i < max_args - 1) {
            args[i++] = (op == '<') ? "<" : ">";
        }
    }

    args[i] = NULL;
    return i;
}

char* substitute(char* part, char* buf, size_t size) {
    Alias* a;
    for (a = aliases; a->name != NULL; a++) {
        if (strcmp(part, a->name) == 0) {
            strncpy(buf, a->definition, size - 1);
            buf[size - 1] = '\0';
            return buf;
        }
    }
    return expand_tilde(part, buf, size);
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
        chdir(home);
        return 0;
    }

    if (chdir(directory) == -1) {
        fprintf(stderr, "cd: %s: No such directory found.\n", directory);
    }
}

int builtin_cd(char** args) {
    cd(args[1]);
    return 0;
}

int builtin_updir(char** args) {
    cd(args[0]);
    return 0;
}

int builtin_exit(char** args) {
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
    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return -1;
    } else if (pid == 0) {
        if (redirect(args) == -1) {
            exit(1);
        }
        execvp(args[0], args);
        perror(args[0]);
        exit(1);
    }

    int status;
    waitpid(pid, &status, 0);
    return status;
}
