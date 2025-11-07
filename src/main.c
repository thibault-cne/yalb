#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define LISTEN_PORT 8081
#define BACKEND_PORT 8080
#define MAX_FDS 1024
#define BUF_SIZE 4096

int make_socket(int port, int listen_mode) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = INADDR_ANY;

    if (listen_mode) {
        if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) { perror("bind"); exit(1); }
        if (listen(fd, 16) < 0) { perror("listen"); exit(1); }
    }

    return fd;
}

int connect_backend(void) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in backend = {0};
    backend.sin_family = AF_INET;
    backend.sin_port = htons(BACKEND_PORT);
    inet_pton(AF_INET, "127.0.0.1", &backend.sin_addr);
    if (connect(fd, (struct sockaddr *)&backend, sizeof(backend)) < 0) {
        perror("connect backend");
        close(fd);
        return -1;
    }
    return fd;
}

int main(void) {
    int listenfd = make_socket(LISTEN_PORT, 1);
    printf("[INFO] Listening on port %d\n", LISTEN_PORT);

    struct pollfd fds[MAX_FDS];
    int fd_to_peer[MAX_FDS]; // maps each fd to its peer fd

    for (int i = 0; i < MAX_FDS; i++) {
        fds[i].fd = -1;
        fd_to_peer[i] = -1;
    }

    fds[0].fd = listenfd;
    fds[0].events = POLLIN;
    int nfds = 1;

    char buf[BUF_SIZE];

    while (1) {
        int ready = poll(fds, nfds, -1);
        if (ready < 0 && errno != EINTR) { perror("poll"); break; }

        for (int i = 0; i < nfds; i++) {
            if (fds[i].fd == -1) continue;

            // New connection
            if (fds[i].fd == listenfd && (fds[i].revents & POLLIN)) {
                int clientfd = accept(listenfd, NULL, NULL);
                if (clientfd < 0) continue;

                int backendfd = connect_backend();
                if (backendfd < 0) { close(clientfd); continue; }

                printf("[INFO] client=%d <-> backend=%d\n", clientfd, backendfd);

                // Add both to poll list
                fds[nfds].fd = clientfd;
                fds[nfds].events = POLLIN;
                fd_to_peer[clientfd] = backendfd;
                nfds++;

                fds[nfds].fd = backendfd;
                fds[nfds].events = POLLIN;
                fd_to_peer[backendfd] = clientfd;
                nfds++;
            }

            // Data available on a client/backend pair
            else if (fds[i].revents & POLLIN) {
                int from = fds[i].fd;
                int to   = fd_to_peer[from];
                if (to < 0) continue;

                ssize_t n = read(from, buf, sizeof(buf));
                if (n <= 0) {
                    close(from);
                    close(to);
                    fds[i].fd = -1;
                    continue;
                }
                ssize_t written = write(to, buf, n);
                if (written < 0) {
                    close(from);
                    close(to);
                    fds[i].fd = -1;
                }
            }
        }
    }

    close(listenfd);
    return 0;
}
