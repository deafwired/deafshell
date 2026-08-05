#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

#define INPUT_SIZE 256
#define MAX_ARGS (INPUT_SIZE / 2 + 1)
#define PATH_MAX 256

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

typedef struct {
    char* name;
    int (*fn)(char** args);
} Builtin;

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

Builtin builtins[] = {
    {"cd", builtin_cd},
    {"..", builtin_updir},
    {"exit", builtin_exit},
    {NULL, NULL}
};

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

int execute(char** args) {
    pid_t pid = fork();
    if (pid == -1) {
        perror("fork");
        return -1;
    } else if (pid == 0) {
        execvp(args[0], args);
        perror(args[0]);
        exit(1);
    }

    int status;
    waitpid(pid, &status, 0);
    return status;
}

int main() {
    char input[INPUT_SIZE];
    char* args[MAX_ARGS];
    char expanded[MAX_ARGS][PATH_MAX];
    char* tok;
    Builtin* b;
    int handled;
    int i, j;
    do {
        prompt();
        if (fgets(input, INPUT_SIZE, stdin) == NULL) {
            break;
        }

        i = 0;
        args[i++] = strtok(input, " \t\n");

        if (args[0] == NULL) {
            continue;
        }

        while (i < MAX_ARGS - 1 && (tok = strtok(NULL, " \t\n")) != NULL) {
            args[i++] = tok;
        }
        args[i] = NULL;

        for (j = 1; j < i; j++) {
            args[j] = expand_tilde(args[j], expanded[j], PATH_MAX);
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
