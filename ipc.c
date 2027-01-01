// Local IPC only. Blood's Net service exposes IP sockets, not user-private endpoints.
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int valid(const uint8_t *key, size_t n) {
    if (n != 40) return 0;
    for (size_t i = 0; i < n; i++)
        if (!((key[i] >= '0' && key[i] <= '9') || (key[i] >= 'a' && key[i] <= 'f'))) return 0;
    return 1;
}

#ifdef _WIN32
#include <windows.h>

// Windows already ties the frontend's lifetime to the daemon's Job Object.
int32_t flux_ipc_inherit_lock(int32_t fd) { (void)fd; return 0; }

static int same_user(ULONG pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return 0;
    HANDLE local = NULL, remote = NULL;
    DWORD len;
    union { TOKEN_USER user; BYTE bytes[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]; } a, b;
    int ok = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &local) &&
        OpenProcessToken(process, TOKEN_QUERY, &remote) &&
        GetTokenInformation(local, TokenUser, &a, sizeof(a), &len) &&
        GetTokenInformation(remote, TokenUser, &b, sizeof(b), &len) &&
        EqualSid(a.user.User.Sid, b.user.User.Sid);
    if (remote) CloseHandle(remote);
    if (local) CloseHandle(local);
    CloseHandle(process);
    return ok;
}

int64_t flux_ipc_open(const uint8_t *key, size_t n, int32_t server) {
    if (!valid(key, n)) return -1;
    char name[96];
    snprintf(name, sizeof(name), "\\\\.\\pipe\\flux-blood-%.*s", (int)n, key);
    if (server) return (intptr_t)CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_BYTE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 65536, 65536, 0, NULL);
    HANDLE pipe = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
                              SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, NULL);
    if (pipe == INVALID_HANDLE_VALUE) return -1;
    DWORD mode = PIPE_NOWAIT;
    ULONG pid;
    if (!GetNamedPipeServerProcessId(pipe, &pid) || !same_user(pid) ||
        !SetNamedPipeHandleState(pipe, &mode, NULL, NULL)) { CloseHandle(pipe); return -1; }
    return (intptr_t)pipe;
}
int64_t flux_ipc_accept(int64_t listener) {
    HANDLE pipe = (HANDLE)(intptr_t)listener;
    if (!ConnectNamedPipe(pipe, NULL) && GetLastError() != ERROR_PIPE_CONNECTED) return -1;
    ULONG pid;
    if (!GetNamedPipeClientProcessId(pipe, &pid) || !same_user(pid)) { DisconnectNamedPipe(pipe); return -1; }
    return listener;
}
int32_t flux_ipc_read(int64_t fd, uint8_t *out, size_t n) {
    HANDLE pipe = (HANDLE)(intptr_t)fd;
    DWORD bytes;
    if (!PeekNamedPipe(pipe, NULL, 0, NULL, &bytes, NULL)) return -1;
    if (!bytes) return 0;
    return ReadFile(pipe, out, (DWORD)n, &bytes, NULL) ? (int32_t)bytes : -1;
}
int32_t flux_ipc_write(int64_t fd, const uint8_t *data, size_t n) {
    DWORD bytes;
    return WriteFile((HANDLE)(intptr_t)fd, data, (DWORD)n, &bytes, NULL) ? (int32_t)bytes : -1;
}
void flux_ipc_close(int64_t fd, int32_t accepted) {
    HANDLE pipe = (HANDLE)(intptr_t)fd;
    if (accepted) DisconnectNamedPipe(pipe); else CloseHandle(pipe);
}
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

// Share the open file description so an orphaned frontend retains an active flock.
int32_t flux_ipc_inherit_lock(int32_t fd) {
    int flags = fcntl(fd, F_GETFD);
    return flags < 0 ? -1 : fcntl(fd, F_SETFD, flags & ~FD_CLOEXEC);
}

static int configure(int fd) {
#ifdef __APPLE__
    int one = 1;
    if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one))) return -1;
#endif
    return fcntl(fd, F_SETFD, FD_CLOEXEC) || fcntl(fd, F_SETFL, O_NONBLOCK) ? -1 : fd;
}
int64_t flux_ipc_open(const uint8_t *key, size_t n, int32_t server) {
    if (!valid(key, n)) return -1;
    char dir[48];
    snprintf(dir, sizeof(dir), "/tmp/flux-blood-%u", (unsigned)geteuid());
    if (server && mkdir(dir, 0700) && errno != EEXIST) return -1;
    struct stat stat;
    if (lstat(dir, &stat) || !S_ISDIR(stat.st_mode) || stat.st_uid != geteuid() || (stat.st_mode & 0777) != 0700) return -1;
    struct sockaddr_un address = {0};
    address.sun_family = AF_UNIX;
    snprintf(address.sun_path, sizeof(address.sun_path), "%s/%.*s", dir, (int)n, key);
    if (!lstat(address.sun_path, &stat)) {
        if (!S_ISSOCK(stat.st_mode) || stat.st_uid != geteuid()) return -1;
        if (server && unlink(address.sun_path)) return -1;
    } else if (!server || errno != ENOENT) return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (configure(fd) < 0 || (server ? bind(fd, (struct sockaddr *)&address, sizeof(address)) || listen(fd, 8)
                                   : connect(fd, (struct sockaddr *)&address, sizeof(address)))) {
        close(fd); return -1;
    }
    return fd;
}
int64_t flux_ipc_accept(int64_t listener) {
    int fd = accept((int)listener, NULL, NULL);
    if (fd >= 0 && configure(fd) < 0) { close(fd); return -1; }
    return fd;
}
static int32_t amount(ssize_t n) {
    if (n > 0) return (int32_t)n;
    return n < 0 && (errno == EWOULDBLOCK || errno == EINTR) ? 0 : -1;
}
int32_t flux_ipc_read(int64_t fd, uint8_t *out, size_t n) {
    return amount(recv((int)fd, out, n, 0));
}
int32_t flux_ipc_write(int64_t fd, const uint8_t *data, size_t n) {
#ifdef MSG_NOSIGNAL
    return amount(send((int)fd, data, n, MSG_NOSIGNAL));
#else
    return amount(send((int)fd, data, n, 0));
#endif
}
void flux_ipc_close(int64_t fd, int32_t accepted) {
    (void)accepted;
    struct sockaddr_un address;
    socklen_t len = sizeof(address);
    int listener = 0;
    socklen_t size = sizeof(listener);
    if (!getsockopt((int)fd, SOL_SOCKET, SO_ACCEPTCONN, &listener, &size) && listener &&
        !getsockname((int)fd, (struct sockaddr *)&address, &len)) unlink(address.sun_path);
    close((int)fd);
}
#endif
