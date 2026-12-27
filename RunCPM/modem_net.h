#ifndef MODEM_NET_H
#define MODEM_NET_H

// modem::Net on BSD sockets: lwIP on the ESP32, the host's sockets on Linux.
// Non-blocking connect; name lookup (getaddrinfo) blocks, usually well
// under a second. MODEM_NET_UP() and MODEM_NET_DESCRIBE(buf, size) come
// from the platform glue (modem_port.h, modem_posix.cpp).

#include "modem_core.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#ifdef ARDUINO
#include <lwip/netdb.h>
#include <lwip/sockets.h>
#else
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace modem {

struct BsdNet : Net {
	int fd = -1;
	bool connected = false;
	char err[48] = "";

	// "error N: text" for the log
	void setError(int e) {
		const char *t = strerror(e);
		snprintf(err, sizeof err, "error %d: %s", e, t ? t : "?");
	}
	const char *lastError() override { return err; }

	bool up() override { return MODEM_NET_UP(); }

	int open(const char *host, uint16_t port) override {
		close();
		err[0] = 0;
		struct addrinfo hints, *res = nullptr;
		memset(&hints, 0, sizeof hints);
		hints.ai_family = AF_INET;
		hints.ai_socktype = SOCK_STREAM;
		char ps[8];
		snprintf(ps, sizeof ps, "%u", (unsigned)port);
		int g = getaddrinfo(host, ps, &hints, &res);
		if (g != 0 || !res) {
			snprintf(err, sizeof err, "DNS lookup error %d", g);
			return -1;
		}
		fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
		if (fd < 0) {
			setError(errno);
			freeaddrinfo(res);
			return -2;
		}
		int one = 1;
		setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
		setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
		fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
		int r = ::connect(fd, res->ai_addr, res->ai_addrlen);
		freeaddrinfo(res);
		if (r == 0) {
			connected = true;
			return 0;
		}
		if (errno == EINPROGRESS)
			return 0;
		setError(errno);
		close();
		return -2;
	}

	int pollOpen() override {
		if (fd < 0)
			return -3;
		if (connected)
			return 1;
		fd_set w;
		FD_ZERO(&w);
		FD_SET(fd, &w);
		struct timeval tv = {0, 0};
		int r = select(fd + 1, nullptr, &w, nullptr, &tv);
		if (r < 0) {
			setError(errno);
			return -3;
		}
		if (r == 0)
			return 0;
		int e = 0;
		socklen_t len = sizeof e;
		getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &len);
		if (e == 0) {
			connected = true;
			return 1;
		}
		setError(e);
		return e == ECONNREFUSED ? -2 : -3;
	}

	int send(const uint8_t *buf, size_t len) override {
		if (fd < 0 || !connected)
			return -1;
		int n = ::send(fd, buf, len, MSG_DONTWAIT);
		if (n >= 0)
			return n;
		if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOMEM || errno == ENOBUFS)
			return 0;
		return -1;
	}

	int recv(uint8_t *buf, size_t len) override {
		if (fd < 0 || !connected)
			return -1;
		int n = ::recv(fd, buf, len, MSG_DONTWAIT);
		if (n > 0)
			return n;
		if (n == 0)
			return -1; // closed by the remote side
		if (errno == EAGAIN || errno == EWOULDBLOCK)
			return 0;
		return -1;
	}

	void close() override {
		if (fd >= 0)
			::close(fd);
		fd = -1;
		connected = false;
	}

	void describe(char *buf, size_t size) override { MODEM_NET_DESCRIBE(buf, size); }
};

} // namespace modem

#endif // MODEM_NET_H
