#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>
#include "posix.h"

int posix_create(const char *path, uint64_t size)
{
    unlink(path);
    const int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd >= 0 && ftruncate(fd, (off_t)size) < 0)
    {
        close(fd);
        return -1;
    }
    return fd;
}

long posix_pwrite(int fd, const void *p, size_t n, uint64_t at)
{
    return pwrite(fd, p, n, (off_t)at);
}

void posix_close(int fd)
{
    close(fd);
}

int posix_in_child(int (*f)(int), int arg)
{
    fflush(stdout);
    const pid_t pid = fork();
    if (pid == 0)
    {
        const int rc = f(arg);
        fflush(stdout);
        _exit(rc > 100 ? 100 : rc);
    }
    int status;
    if (pid < 0 || waitpid(pid, &status, 0) < 0 || !WIFEXITED(status))
        return 101;
    return WEXITSTATUS(status);
}
