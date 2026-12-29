/*
 * FaOChess - Lightweight UCI subprocess wrapper (Win32 & POSIX)
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "engine/fao_uci.h"

struct fao_uci {
#ifdef _WIN32
    PROCESS_INFORMATION pi;
    HANDLE in_write;
    HANDLE out_read;
#else
    pid_t pid;
    int in_fd;
    int out_fd;
#endif
    char rx_buf[4096];
    size_t rx_len;
    bool open;
};

static bool fao_file_exists_uci(const char *path) {
    FILE *fp = fopen(path, "rb");
    if (fp != NULL) {
        fclose(fp);
        return true;
    }
    return false;
}

static const char *fao_uci_find_binary(void) {
    static const char *const k_candidates[] = {
#ifdef _WIN32
        "stockfish/stockfish-windows-x86-64-universal.exe",
        "third_party/stockfish/stockfish-windows-x86-64-universal.exe",
        "../third_party/stockfish/stockfish-windows-x86-64-universal.exe",
        "stockfish.exe",
#elif defined(__APPLE__)
        "third_party/stockfish/stockfish-macos-universal",
        "../third_party/stockfish/stockfish-macos-universal",
        "/opt/homebrew/bin/stockfish", "/usr/local/bin/stockfish",
#else
        "third_party/stockfish/stockfish-linux-x86-64-universal",
        "../third_party/stockfish/stockfish-linux-x86-64-universal",
        "/usr/games/stockfish",
        "/usr/local/bin/stockfish",
        "/usr/bin/stockfish",
#endif
        NULL};
    int i;
    for (i = 0; k_candidates[i] != NULL; ++i) {
        if (fao_file_exists_uci(k_candidates[i])) {
            return k_candidates[i];
        }
    }
    return NULL;
}

static bool fao_uci_write_all(fao_uci_t *eng, const char *s, size_t len) {
#ifdef _WIN32
    size_t sent = 0;
    while (sent < len) {
        DWORD wr = 0;
        if (!WriteFile(eng->in_write, s + sent, (DWORD)(len - sent), &wr,
                       NULL) ||
            wr == 0) {
            return false;
        }
        sent += (size_t)wr;
    }
    return true;
#else
    size_t sent = 0;
    while (sent < len) {
        ssize_t wr = write(eng->in_fd, s + sent, len - sent);
        if (wr <= 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        sent += (size_t)wr;
    }
    return true;
#endif
}

static bool fao_uci_send(fao_uci_t *eng, const char *cmd) {
    char buf[4096];
    int n = snprintf(buf, sizeof(buf), "%s\n", cmd);
    if (n <= 0 || (size_t)n >= sizeof(buf)) {
        return false;
    }
    return fao_uci_write_all(eng, buf, (size_t)n);
}

/* Returns: 1 = got line, 0 = timeout/stop check, -1 = EOF/error */
static int fao_uci_read_line(fao_uci_t *eng, char *out, size_t cap,
                             const volatile int *stop_flag, bool *sent_stop) {
    for (;;) {
        char *nl = (char *)memchr(eng->rx_buf, '\n', eng->rx_len);
        if (nl != NULL) {
            size_t llen = (size_t)(nl - eng->rx_buf);
            size_t cpy = (llen < cap - 1u) ? llen : (cap - 1u);
            while (cpy > 0u && eng->rx_buf[cpy - 1u] == '\r') {
                cpy--;
            }
            memcpy(out, eng->rx_buf, cpy);
            out[cpy] = '\0';
            memmove(eng->rx_buf, nl + 1, eng->rx_len - (llen + 1u));
            eng->rx_len -= (llen + 1u);
            return 1;
        }

        if (eng->rx_len >= sizeof(eng->rx_buf) - 1u) {
            eng->rx_len = 0u;
        }

        if (stop_flag != NULL && *stop_flag && sent_stop != NULL &&
            !*sent_stop) {
            fao_uci_send(eng, "stop");
            *sent_stop = true;
        }

#ifdef _WIN32
        {
            DWORD avail = 0;
            DWORD rd = 0;
            if (!PeekNamedPipe(eng->out_read, NULL, 0, NULL, &avail, NULL)) {
                return -1;
            }
            if (avail == 0) {
                Sleep(2);
                continue;
            }
            if (!ReadFile(eng->out_read, eng->rx_buf + eng->rx_len,
                          (DWORD)(sizeof(eng->rx_buf) - 1u - eng->rx_len), &rd,
                          NULL) ||
                rd == 0) {
                return -1;
            }
            eng->rx_len += (size_t)rd;
        }
#else
        {
            struct pollfd pfd;
            ssize_t rd;
            pfd.fd = eng->out_fd;
            pfd.events = POLLIN;
            pfd.revents = 0;
            if (poll(&pfd, 1, 5) == 0) {
                continue;
            }
            rd = read(eng->out_fd, eng->rx_buf + eng->rx_len,
                      sizeof(eng->rx_buf) - 1u - eng->rx_len);
            if (rd <= 0) {
                if (rd < 0 && errno == EINTR) {
                    continue;
                }
                return -1;
            }
            eng->rx_len += (size_t)rd;
        }
#endif
    }
}

static bool fao_uci_wait_token(fao_uci_t *eng, const char *token) {
    char line[2048];
    for (;;) {
        int r = fao_uci_read_line(eng, line, sizeof(line), NULL, NULL);
        if (r < 0) {
            return false;
        }
        if (strcmp(line, token) == 0) {
            return true;
        }
    }
}

fao_uci_t *fao_uci_open(void) {
    const char *path = fao_uci_find_binary();
    fao_uci_t *eng;

    if (path == NULL) {
        return NULL;
    }

    eng = (fao_uci_t *)calloc(1u, sizeof(*eng));
    if (eng == NULL) {
        return NULL;
    }

#ifdef _WIN32
    {
        SECURITY_ATTRIBUTES sa;
        HANDLE in_r = NULL, in_w = NULL;
        HANDLE out_r = NULL, out_w = NULL;
        STARTUPINFOA si;
        char cmdline[512];

        memset(&sa, 0, sizeof(sa));
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;

        if (!CreatePipe(&out_r, &out_w, &sa, 0) ||
            !CreatePipe(&in_r, &in_w, &sa, 0)) {
            if (out_r)
                CloseHandle(out_r);
            if (out_w)
                CloseHandle(out_w);
            if (in_r)
                CloseHandle(in_r);
            if (in_w)
                CloseHandle(in_w);
            free(eng);
            return NULL;
        }
        SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(in_w, HANDLE_FLAG_INHERIT, 0);

        memset(&si, 0, sizeof(si));
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdInput = in_r;
        si.hStdOutput = out_w;
        si.hStdError = out_w;

        snprintf(cmdline, sizeof(cmdline), "\"%s\"", path);
        if (!CreateProcessA(NULL, cmdline, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                            NULL, NULL, &si, &eng->pi)) {
            CloseHandle(out_r);
            CloseHandle(out_w);
            CloseHandle(in_r);
            CloseHandle(in_w);
            free(eng);
            return NULL;
        }
        CloseHandle(in_r);
        CloseHandle(out_w);
        eng->in_write = in_w;
        eng->out_read = out_r;
    }
#else
    {
        int to_child[2];
        int from_child[2];
        pid_t pid;
        if (pipe(to_child) != 0 || pipe(from_child) != 0) {
            free(eng);
            return NULL;
        }
        pid = fork();
        if (pid < 0) {
            close(to_child[0]);
            close(to_child[1]);
            close(from_child[0]);
            close(from_child[1]);
            free(eng);
            return NULL;
        }
        if (pid == 0) {
            dup2(to_child[0], STDIN_FILENO);
            dup2(from_child[1], STDOUT_FILENO);
            dup2(from_child[1], STDERR_FILENO);
            close(to_child[0]);
            close(to_child[1]);
            close(from_child[0]);
            close(from_child[1]);
            execl(path, path, (char *)NULL);
            _exit(127);
        }
        close(to_child[0]);
        close(from_child[1]);
        eng->pid = pid;
        eng->in_fd = to_child[1];
        eng->out_fd = from_child[0];
    }
#endif

    eng->open = true;
    if (!fao_uci_send(eng, "uci") || !fao_uci_wait_token(eng, "uciok")) {
        fao_uci_close(eng);
        return NULL;
    }
    fao_uci_set_option(eng, "Threads", "2");
    fao_uci_set_option(eng, "Hash", "64");
    if (!fao_uci_send(eng, "isready") || !fao_uci_wait_token(eng, "readyok")) {
        fao_uci_close(eng);
        return NULL;
    }
    return eng;
}

void fao_uci_close(fao_uci_t *eng) {
    if (eng == NULL) {
        return;
    }
    if (eng->open) {
        fao_uci_send(eng, "quit");
#ifdef _WIN32
        if (WaitForSingleObject(eng->pi.hProcess, 400) == WAIT_TIMEOUT) {
            TerminateProcess(eng->pi.hProcess, 0);
        }
        CloseHandle(eng->pi.hThread);
        CloseHandle(eng->pi.hProcess);
        CloseHandle(eng->in_write);
        CloseHandle(eng->out_read);
#else
        close(eng->in_fd);
        close(eng->out_fd);
        kill(eng->pid, SIGTERM);
        waitpid(eng->pid, NULL, 0);
#endif
        eng->open = false;
    }
    free(eng);
}

bool fao_uci_set_option(fao_uci_t *eng, const char *name, const char *value) {
    char cmd[256];
    if (eng == NULL || !eng->open) {
        return false;
    }
    snprintf(cmd, sizeof(cmd), "setoption name %s value %s", name, value);
    return fao_uci_send(eng, cmd);
}

bool fao_uci_set_multipv(fao_uci_t *eng, int multipv) {
    char v[16];
    snprintf(v, sizeof(v), "%d", multipv < 1 ? 1 : multipv);
    return fao_uci_set_option(eng, "MultiPV", v);
}

bool fao_uci_set_elo(fao_uci_t *eng, int elo) {
    if (elo >= 3200) {
        fao_uci_set_option(eng, "UCI_LimitStrength", "false");
        return fao_uci_set_option(eng, "Skill Level", "20");
    } else {
        char v[16];
        int clamped = (elo < 1320) ? 1320 : ((elo > 3190) ? 3190 : elo);
        snprintf(v, sizeof(v), "%d", clamped);
        fao_uci_set_option(eng, "UCI_LimitStrength", "true");
        return fao_uci_set_option(eng, "UCI_Elo", v);
    }
}

static void fao_uci_parse_info(const char *line, fao_uci_result_t *res) {
    const char *p;
    int depth = 0;
    int mpv = 1;
    int cp = 0;
    bool has_score = false;
    char pv_move[8];
    pv_move[0] = '\0';

    if (strncmp(line, "info ", 5) != 0) {
        return;
    }
    p = strstr(line, " depth ");
    if (p != NULL) {
        depth = atoi(p + 7);
    }
    p = strstr(line, " multipv ");
    if (p != NULL) {
        mpv = atoi(p + 9);
    }
    p = strstr(line, " score cp ");
    if (p != NULL) {
        cp = atoi(p + 10);
        has_score = true;
    } else {
        p = strstr(line, " score mate ");
        if (p != NULL) {
            int m = atoi(p + 12);
            if (m > 0) {
                cp = 25000 - m * 10;
            } else if (m < 0) {
                cp = -25000 - m * 10;
            } else {
                cp = -25000;
            }
            has_score = true;
        }
    }
    p = strstr(line, " pv ");
    if (p != NULL) {
        size_t k = 0;
        p += 4;
        while (*p != '\0' && *p != ' ' && k < sizeof(pv_move) - 1u) {
            pv_move[k++] = *p++;
        }
        pv_move[k] = '\0';
    }

    if (!has_score || pv_move[0] == '\0' || depth <= 0) {
        return;
    }
    if (mpv == 1) {
        if (depth >= res->depth) {
            if (depth > res->depth) {
                res->has_second = false;
                res->depth = depth;
            }
            res->has_best = true;
            res->best_cp = cp;
            snprintf(res->best_uci, sizeof(res->best_uci), "%s", pv_move);
        }
    } else if (mpv == 2 && depth == res->depth) {
        res->has_second = true;
        res->second_cp = cp;
        snprintf(res->second_uci, sizeof(res->second_uci), "%s", pv_move);
    }
}

bool fao_uci_analyze(fao_uci_t *eng, const char *moves_uci, int depth,
                     uint32_t movetime_ms, const volatile int *stop_flag,
                     fao_uci_result_t *out) {
    char cmd[3072];
    char line[2048];
    bool sent_stop = false;

    if (eng == NULL || !eng->open || out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));

    if (!fao_uci_send(eng, "isready") || !fao_uci_wait_token(eng, "readyok")) {
        return false;
    }

    if (moves_uci != NULL && moves_uci[0] != '\0') {
        snprintf(cmd, sizeof(cmd), "position startpos moves %s", moves_uci);
    } else {
        snprintf(cmd, sizeof(cmd), "position startpos");
    }
    if (!fao_uci_send(eng, cmd)) {
        return false;
    }

    if (depth > 0) {
        snprintf(cmd, sizeof(cmd), "go depth %d", depth);
    } else {
        snprintf(cmd, sizeof(cmd), "go movetime %u",
                 movetime_ms > 0u ? movetime_ms : 500u);
    }
    if (!fao_uci_send(eng, cmd)) {
        return false;
    }

    for (;;) {
        int r =
            fao_uci_read_line(eng, line, sizeof(line), stop_flag, &sent_stop);
        if (r < 0) {
            return false;
        }
        if (strncmp(line, "info ", 5) == 0) {
            fao_uci_parse_info(line, out);
        } else if (strncmp(line, "bestmove ", 9) == 0) {
            if (!out->has_best && line[9] != '(') {
                size_t k = 0;
                const char *p = line + 9;
                while (*p != '\0' && *p != ' ' &&
                       k < sizeof(out->best_uci) - 1u) {
                    out->best_uci[k++] = *p++;
                }
                out->best_uci[k] = '\0';
                out->has_best = (k >= 4);
            }
            break;
        }
    }

    return out->has_best && !sent_stop;
}
