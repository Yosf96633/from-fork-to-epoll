#include <iostream>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/epoll.h>
#include <fcntl.h>
#include <cerrno>
#include <cstring>

using namespace std;

int main()
{
    // 1. Create listening socket
    int socket_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_fd < 0)
    {
        perror("socket");
        return 1;
    }

    int opt = 1;
    setsockopt(socket_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    // 2. Build address
    sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(8080);
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);

    // 3. Bind
    if (bind(socket_fd, (struct sockaddr *)&address, sizeof(address)) < 0)
    {
        perror("bind");
        close(socket_fd);
        return 1;
    }

    // 4. Listen
    if (listen(socket_fd, 128) < 0)
    {
        perror("listen");
        close(socket_fd);
        return 1;
    }

    // 5. Create epoll instance
    int epfd = epoll_create1(0);  
    if (epfd < 0)
    {
        perror("epoll_create1");
        close(socket_fd);
        return 1;
    }

    // 6. Register listening socket in epoll
    struct epoll_event ev;
    ev.events = EPOLLIN;
    ev.data.fd = socket_fd;

    if (epoll_ctl(epfd, EPOLL_CTL_ADD, socket_fd, &ev) < 0)
    {
        perror("epoll_ctl listen");
        close(socket_fd);
        close(epfd);
        return 1;
    }

    cout << "Server listening on 127.0.0.1:8080 (epoll)\n";

    const int MAX_EVENTS = 64;
    struct epoll_event events[MAX_EVENTS];

    // 7. Event loop
    while (true)
    {
        int n = epoll_wait(epfd, events, MAX_EVENTS, -1);
        if (n < 0)
        {
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < n; i++)
        {
            int fd = events[i].data.fd;

            if (fd == socket_fd)
            {
                // New client connection
                sockaddr_in client_addr;
                socklen_t client_len = sizeof(client_addr);

                int client_fd = accept(socket_fd,
                                       (struct sockaddr *)&client_addr,
                                       &client_len);
                if (client_fd < 0)
                {
                    perror("accept");
                    continue;
                }

                // Make client socket non-blocking
                int flags = fcntl(client_fd, F_GETFL, 0);
                if (flags < 0 || fcntl(client_fd, F_SETFL, flags | O_NONBLOCK) < 0)
                {
                    perror("fcntl");
                    close(client_fd);
                    continue;
                }

                // Register client socket in epoll
                struct epoll_event cev;
                cev.events = EPOLLIN;
                cev.data.fd = client_fd;

                if (epoll_ctl(epfd, EPOLL_CTL_ADD, client_fd, &cev) < 0)
                {
                    perror("epoll_ctl client");
                    close(client_fd);
                    continue;
                }
            }
            else
            {
                // Existing client socket is readable
                char buffer[1024];
                ssize_t bytes = recv(fd, buffer, sizeof(buffer) - 1, 0);

                if (bytes > 0)
                {
                    buffer[bytes] = '\0';
                    cout << "[epoll] Client said: " << buffer << "\n";

                    const char *reply = "Got it\n";
                    send(fd, reply, strlen(reply), 0);

                    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, nullptr);
                    close(fd);
                }
                else if (bytes == 0)
                {
                    cout << "[epoll] Client disconnected\n";
                    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, nullptr);
                    close(fd);
                }
                else
                {
                    if (errno != EAGAIN && errno != EWOULDBLOCK)
                    {
                        perror("recv");
                    }
                    epoll_ctl(epfd, EPOLL_CTL_DEL, fd, nullptr);
                    close(fd);
                }
            }
        }
    }

    close(socket_fd);
    close(epfd);
    return 0;
}